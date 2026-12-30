#include "MaterialAssign.h"

#include "../I18n.h"
#include "../core/Project.h"
#include "../core/RoomAcoustics.h"
#include "TabHelpers.h"

#include <QComboBox>
#include <QEvent>
#include <QHeaderView>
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
              "後壁・床の値は、音響ソルバと鏡像法の計算にも使います。面の名前と面積は変えません。",
              "▸ Choosing a material copies its six absorption coefficients into the absorption budget of the "
              "reverberation page. The acoustic solvers and the image-source method use those of the ceiling, "
              "side walls, rear wall and floor. The name and area of the surface stay as they are.");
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
} // namespace

MaterialAssign::MaterialAssign(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    loadStrings();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("mas_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);
    m_table = new QTableWidget(0, 7, this);
    m_table->setObjectName(QStringLiteral("mas_table"));
    m_table->setHorizontalHeaderLabels({ I18n::tr("ra_element"), I18n::tr("ra_area"), I18n::tr("mas_col_mat"),
                                         "α 125", "α 1k", "α 4k", "NRC" });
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
    }
    m_table->setMinimumHeight(m_table->rowCount() * 30 + 42);
    m_note->setText(I18n::tr("mas_rt").arg(0.5 * (roomac::rt60(a, 2) + roomac::rt60(a, 3)), 0, 'f', 2));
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
