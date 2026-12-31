#include "MaterialAssign.h"

#include "../I18n.h"
#include "../core/Project.h"
#include "../core/RoomAcoustics.h"
#include "TabHelpers.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ofd {

namespace {
void loadStrings()
{
    static bool done = false;
    if (done) return;
    done = true;
    I18n::reg("mas_hint",
              "▸ 面ごとに材質を選ぶと、上の表の吸音率 (6 帯域) を残響計算の吸音バジェットへ入れます。天井・側壁・"
              "後壁・床の値は、音響ソルバと鏡像法の計算にも使います。面の名前と面積は変えません。\n"
              "▸ 散乱係数は、幾何音響と鏡像法の計算に使います (残響時間の式と FDTD には入りません)。客席や凹凸のある面を"
              "大きくすると、残響が Eyring の式に近づきます。外部の幾何音響ソルバは、天井・側壁・後壁・床のそれぞれ最初の行だけを見ます。",
              "▸ Choosing a material copies its six absorption coefficients into the absorption budget of the "
              "reverberation page. The acoustic solvers and the image-source method use those of the ceiling, "
              "side walls, rear wall and floor. The name and area of the surface stay as they are.\n"
              "▸ Scattering is used by geometrical acoustics and the image-source method (not by the reverberation formulas "
              "or FDTD). Larger values on seats and uneven surfaces bring the decay closer to Eyring. The external "
              "geometric solver reads only the first ceiling, side-wall, rear-wall and floor row.");
    I18n::reg("mas_col_s", "散乱係数", "Scattering");
    I18n::reg("mas_col_sv", "s (6 帯域の平均)", "s (mean of 6 bands)");
    I18n::reg("mas_s_default", "室の既定", "Room default");
    I18n::reg("mas_s_number", "数値 (全帯域で同じ)", "Number (same in all bands)");
    I18n::reg("mas_s_bands", "帯域別の値 (ファイル)", "Per-band values (from the file)");
    I18n::reg("mas_s_bad", "読めない値 (0〜1 の数か配列)", "Unreadable (a number or list from 0 to 1)");
    I18n::reg("mas_s_tip", "125 Hz〜4 kHz: %1", "125 Hz to 4 kHz: %1");
    I18n::reg("mas_col_mat", "材質", "Material");
    I18n::reg("mas_none", "— (材質表に無い値)", "— (not in the material table)");
    I18n::reg("mas_off", "%1 (計算に入れない)", "%1 (excluded)");
    I18n::reg("mas_rt", "残響時間 (500 Hz と 1 kHz の平均): %1 s", "Reverberation time (mean of 500 Hz and 1 kHz): %1 s");
    I18n::reg("mas_capped", "%1 は α が 1 を超える帯域があるので、1 にして入れました。",
              "%1 has α above 1 in some bands; 1 was used there.");
}
// 測定値の α は 1 を超えることがあるが、計算に使えるのは 1 まで
double usable(double a) { return std::min(a, 1.0); }
bool same(const AbsorptionMaterial &m, const AbsorptionRow &r)
{
    for (int b = 0; b < 6; ++b)
        if (std::fabs(usable(m.alpha[b]) - r.alpha[b]) > 1e-9) return false;
    return true;
}
// 散乱係数の欄の選択肢の並び。1〜kScatterPresets は目安の表
enum { RoomDefault = 0, Number = roomac::kScatterPresets + 1, FromFile };
int scatteringChoice(const AbsorptionRow &r)
{
    const QJsonValue v = r.extra.value(QLatin1String("scattering"));
    double s[6], q[6];
    if (v.isUndefined()) return RoomDefault;
    if (!roomac::rowScattering(r, s)) return FromFile;
    if (v.isDouble()) return Number;
    for (int k = 0; k < roomac::kScatterPresets; ++k) {
        roomac::presetScattering(k, q);
        if (std::equal(s, s + 6, q, [](double a, double b) { return std::fabs(a - b) < 1e-9; })) return k + 1;
    }
    return FromFile;
}
} // namespace

MaterialAssign::MaterialAssign(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    loadStrings();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("mas_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);
    m_table = new QTableWidget(0, 9, this);
    m_table->setObjectName(QStringLiteral("mas_table"));
    m_table->setHorizontalHeaderLabels({ I18n::tr("ra_element"), I18n::tr("ra_area"), I18n::tr("mas_col_mat"),
                                         "α 125", "α 1k", "α 4k", "NRC", I18n::tr("mas_col_s"), I18n::tr("mas_col_sv") });
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    v->addWidget(m_table);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("mas_note"));
    m_note->setWordWrap(true);
    v->addWidget(m_note);
}

bool MaterialAssign::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::Wheel) { e->ignore(); return true; }
    return QWidget::eventFilter(o, e);
}

void MaterialAssign::setMaterials(const std::vector<AbsorptionMaterial> &m)
{
    m_materials = m;
    refresh();
}

void MaterialAssign::refresh()
{
    const AcousticOpts &a = m_p->acoustic();
    m_table->setRowCount(0);
    for (int i = 0; i < a.absorption.size(); ++i) {
        const AbsorptionRow &w = a.absorption[i];
        if (w.role == AbsorptionRow::Air) continue;   // 空気の吸音は面ではない
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        m_table->setItem(r, 0, tabhelp::roItem(w.enabled ? w.name : I18n::tr("mas_off").arg(w.name)));
        m_table->setItem(r, 1, tabhelp::roItem(QString::number(w.area, 'g', 5)));
        auto *c = new QComboBox(m_table);
        c->addItem(I18n::tr("mas_none"));
        for (const AbsorptionMaterial &m : m_materials) c->addItem(m.name);
        for (std::size_t k = 0; k < m_materials.size(); ++k)
            if (same(m_materials[k], w)) { c->setCurrentIndex(int(k) + 1); break; }
        c->installEventFilter(this);
        // 書き換えると表を作り直す。選んだコンボ自身が処理の途中で消えないように後で行う
        connect(c, &QComboBox::activated, this, [this, i](int k) {
            QTimer::singleShot(0, this, [this, i, k] { assign(i, k - 1); });
        });
        m_table->setCellWidget(r, 2, c);
        const int band[3] = { 0, 3, 5 };
        for (int b = 0; b < 3; ++b)
            m_table->setItem(r, 3 + b, tabhelp::roItem(QString::number(w.alpha[band[b]], 'f', 2)));
        m_table->setItem(r, 6, tabhelp::roItem(QString::number(nrcFromAlpha(w.alpha), 'f', 2)));
        addScattering(r, i);
    }
    m_table->setMinimumHeight(m_table->rowCount() * 30 + 42);
    m_note->setText(I18n::tr("mas_rt").arg(0.5 * (roomac::rt60(a, 2) + roomac::rt60(a, 3)), 0, 'f', 2));
}

void MaterialAssign::addScattering(int r, int i)
{
    const AcousticOpts &a = m_p->acoustic();
    const AbsorptionRow &w = a.absorption[i];
    double s[6] = { 0, 0, 0, 0, 0, 0 };
    const bool readable = roomac::rowScattering(w, s);
    const int now = scatteringChoice(w);
    auto *c = new QComboBox(m_table);
    c->addItem(I18n::tr("mas_s_default"));
    for (int k = 0; k < roomac::kScatterPresets; ++k) c->addItem(I18n::tr(roomac::kScatterPreset[k].key));
    c->addItem(I18n::tr("mas_s_number"));
    if (now == FromFile) c->addItem(I18n::tr(readable ? "mas_s_bands" : "mas_s_bad"));
    c->setCurrentIndex(now);
    c->installEventFilter(this);
    connect(c, &QComboBox::activated, this, [this, i](int k) {
        QTimer::singleShot(0, this, [this, i, k] { chooseScattering(i, k); });
    });
    m_table->setCellWidget(r, 7, c);

    auto *q = new QDoubleSpinBox(m_table);
    q->setRange(0.0, 1.0);
    q->setDecimals(3);
    q->setSingleStep(0.05);
    // 室の既定が帯域別のときは、音響ソルバ連携タブと同じくここには値を出さない
    const bool known = readable || (now == RoomDefault && !a.ga.scatteringIsArray);
    if (known) q->setValue(readable ? (s[0] + s[1] + s[2] + s[3] + s[4] + s[5]) / 6.0 : a.ga.scattering);
    else { q->setSpecialValueText(QString::fromUtf8("—")); q->setValue(0.0); }
    q->setEnabled(now == Number);
    if (readable && now != Number) {
        QStringList bands;
        for (double v : s) bands << QString::number(v, 'g', 3);
        const QString tip = I18n::tr("mas_s_tip").arg(bands.join(QStringLiteral(" / ")));
        c->setToolTip(tip);
        q->setToolTip(tip);
    }
    q->installEventFilter(this);
    connect(q, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
        AcousticOpts &o = m_p->acoustic();
        if (i >= o.absorption.size()) return;
        o.absorption[i].extra[QStringLiteral("scattering")] = v;
        emit scatteringChanged();
    });
    m_table->setCellWidget(r, 8, q);
}

void MaterialAssign::chooseScattering(int row, int choice)
{
    AcousticOpts &a = m_p->acoustic();
    if (row >= a.absorption.size()) return;
    AbsorptionRow &w = a.absorption[row];
    const QString key = QStringLiteral("scattering");
    if (choice != scatteringChoice(w)) {
        double s[6];
        if (choice == RoomDefault) w.extra.remove(key);
        else if (choice == Number) {
            // 今の値 (帯域別なら平均) から始める
            const double v = roomac::rowScattering(w, s) ? (s[0] + s[1] + s[2] + s[3] + s[4] + s[5]) / 6.0 : a.ga.scattering;
            w.extra[key] = std::round(v * 100.0) / 100.0;
        } else if (choice <= roomac::kScatterPresets) {
            roomac::presetScattering(choice - 1, s);
            QJsonArray list;
            for (double v : s) list.append(v);
            w.extra[key] = list;
        }
        emit scatteringChanged();
    }
    refresh();
}

void MaterialAssign::assign(int row, int material)
{
    AcousticOpts &a = m_p->acoustic();
    if (row >= a.absorption.size() || material >= int(m_materials.size())) return;
    if (material < 0) { refresh(); return; }   // 「—」は選んでも変えない
    const AbsorptionMaterial m = m_materials[std::size_t(material)];
    bool capped = false;
    for (int b = 0; b < 6; ++b) {
        capped = capped || m.alpha[b] > 1.0;
        a.absorption[row].alpha[b] = usable(m.alpha[b]);
    }
    refresh();
    emit assigned();
    if (capped) m_note->setText(m_note->text() + QLatin1Char('\n') + I18n::tr("mas_capped").arg(m.name));
}

} // namespace ofd
