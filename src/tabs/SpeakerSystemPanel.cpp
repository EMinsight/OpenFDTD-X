// SpeakerSystemPanel.cpp — 拡声用スピーカーの表
#include "SpeakerSystemPanel.h"

#include "../I18n.h"
#include "../core/Project.h"
#include "TabHelpers.h"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using ofd::I18n;

namespace {

enum Column { On, Id, Kind, Position, Directivity, CoverageH, CoverageV, Q, Azimuth, Elevation, Gain, ColumnCount };

const bool s_i18n = [] {
    I18n::reg("pas_dir", "指向性", "Directivity");
    I18n::reg("pas_kind", "種別", "Kind");
    I18n::reg("pas_h", "水平 [°]", "Horiz. [deg]");
    I18n::reg("pas_v", "垂直 [°]", "Vert. [deg]");
    I18n::reg("pas_az", "方位 [°]", "Azimuth [deg]");
    I18n::reg("pas_el", "仰角 [°]", "Elevation [deg]");
    I18n::reg("pas_gain", "ゲイン [dB]", "Gain [dB]");
    I18n::reg("pas_omni", "無指向", "Omni");
    I18n::reg("pas_nominal", "指向角で指定", "Coverage angle");
    I18n::reg("pas_import", "📂 測定した指向性を読み込む…", "📂 Load measured directivity…");
    I18n::reg("pas_remove", "読み込んだ指向性を消す", "Remove the loaded directivity");
    I18n::reg("pas_aim", "🎯 自動エイミング", "🎯 Auto-aim");
    I18n::reg("pas_reset", "向きを既定に戻す", "Default aiming");
    I18n::reg("pas_gll", "GLL ライブラリ", "GLL library");
    I18n::reg("pas_gll_why",
        "GLL は仕様が公開されていない形式なので読めません。メーカーの公称の指向角を入れるか、測定値を CSV か FRD で読み込んでください",
        "The GLL format is not publicly documented, so it cannot be read. Enter the nominal coverage angles, or load measured "
        "data as CSV or FRD files");
    I18n::reg("pas_band", "評価する帯域", "Band");
    I18n::reg("pas_mid", "中音域 (500 Hz・1 kHz)", "Mid (500 Hz and 1 kHz)");
    I18n::reg("pas_hint",
        "位置はホールの寸法から決まります。指向角は、正面から 6 dB 下がる方向までの全幅です。向きは、方位は客席の奥が 0° で"
        "図の上が正、仰角は上が正。ゲインは正面のレベルで、指向性が鋭いほど残響へ入る音が減ります。Q は選んだ帯域の指向係数です。\n"
        "測定値は、1 行目が「angle, 125, 250, …」(水平だけ) か「plane, angle, 125, …」(plane は H か V) の CSV、または"
        "角度ごとの周波数特性 (FRD。ファイル名に「hor 30」「ver -10」のように面と角度) を、全部まとめて選んでください。"
        "水平面と垂直面の間の向きは、2 つの面の値から補います。",
        "Positions follow from the hall dimensions. The coverage angle is the full width between the directions 6 dB below the "
        "axis. Azimuth is 0 deg towards the back of the audience and positive upwards in the plan; elevation is positive upwards. "
        "The gain is the on-axis level, so a narrower speaker feeds less sound into the reverberation. Q is the directivity "
        "factor in the chosen band.\n"
        "Measured data: a CSV whose first line is “angle, 125, 250, …” (horizontal only) or “plane, angle, 125, …” (plane is H "
        "or V), or one frequency response per angle (FRD, with the plane and angle in the name, such as “hor 30” or “ver -10”), "
        "all selected together. Directions between the two planes are interpolated from both.");
    I18n::reg("pas_filter", "指向性の測定値 (*.csv *.txt *.frd);;すべてのファイル (*)",
              "Measured directivity (*.csv *.txt *.frd);;All files (*)");
    I18n::reg("pas_e_open", "%1 を開けません。", "Cannot open %1.");
    I18n::reg("pas_e_read", "読み込めませんでした: %1", "Could not be loaded: %1");
    I18n::reg("pas_loaded",
        "%1 を読み込み、%2 に割り当てました。水平 %3 方向、垂直 %4、%5〜%6 Hz。",
        "%1 loaded and assigned to %2. %3 horizontal directions, vertical: %4, %5 to %6 Hz.");
    I18n::reg("pas_v_n", "%1 方向", "%1 directions");
    I18n::reg("pas_v_none", "なし (正面の軸のまわりに対称とみなします)", "none (taken as symmetric about the axis)");
    I18n::reg("pas_aim_none",
        "指向性のあるスピーカーがありません。無指向のままでは、向きを変えても何も変わりません。指向角を入れるか、測定値を読み込んでください。",
        "No speaker has a directivity. An omnidirectional speaker sounds the same whichever way it points. Enter a coverage angle "
        "or load measured data.");
    I18n::reg("pas_aim_done",
        "向きを決めました (%1)。STI の低い 10 % の席の平均: %2 → %3、全席の平均: %4 → %5、直接音のばらつき (標準偏差): %6 → %7 dB。",
        "Aimed (%1). Mean STI of the worst 10 % of the seats: %2 to %3; mean of all seats: %4 to %5; spread of the direct sound "
        "(standard deviation): %6 to %7 dB.");
    I18n::reg("pas_aim_same", "今の向きより良い向きは見つかりませんでした (STI の低い 10 % の席の平均 %1)。",
              "No better aiming was found (mean STI of the worst 10 % of the seats %1).");
    return true;
}();

const char *const kBand[6] = { "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz" };

} // namespace

namespace ofd {

SpeakerSystemPanel::SpeakerSystemPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    m_table = new QTableWidget(0, ColumnCount, this);
    m_table->setObjectName(QStringLiteral("paTable"));
    m_table->setHorizontalHeaderLabels({ QString(), QStringLiteral("SP"), I18n::tr("pas_kind"), I18n::tr("rah_col_pos"), I18n::tr("pas_dir"),
        I18n::tr("pas_h"), I18n::tr("pas_v"), QStringLiteral("Q"), I18n::tr("pas_az"), I18n::tr("pas_el"), I18n::tr("pas_gain") });
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setMinimumHeight(5 * 30 + 48);
    v->addWidget(m_table);

    auto *row = new QHBoxLayout();
    row->addWidget(new QLabel(I18n::tr("pas_band"), this));
    m_band = new QComboBox(this);
    m_band->setObjectName(QStringLiteral("paBand"));
    m_band->addItem(I18n::tr("pas_mid"));
    for (const char *b : kBand) m_band->addItem(QString::fromLatin1(b));
    row->addWidget(m_band);
    m_aim = new QPushButton(I18n::tr("pas_aim"), this);
    m_aim->setObjectName(QStringLiteral("paAim"));
    m_reset = new QPushButton(I18n::tr("pas_reset"), this);
    m_reset->setObjectName(QStringLiteral("paReset"));
    row->addWidget(m_aim);
    row->addWidget(m_reset);
    row->addStretch(1);
    v->addLayout(row);
    auto *files = new QHBoxLayout();
    auto *load = new QPushButton(I18n::tr("pas_import"), this);
    m_remove = new QPushButton(I18n::tr("pas_remove"), this);
    m_remove->setObjectName(QStringLiteral("paRemove"));
    auto *gll = new QPushButton(I18n::tr("pas_gll"), this);
    tabhelp::markNotImplemented(gll, I18n::tr("pas_gll_why"));
    files->addWidget(load);
    files->addWidget(m_remove);
    files->addWidget(gll);
    files->addStretch(1);
    v->addLayout(files);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("paNote"));
    m_note->setWordWrap(true);
    m_note->hide();
    v->addWidget(m_note);
    auto *hint = new QLabel(I18n::tr("pas_hint"), this);
    hint->setWordWrap(true);
    hint->setStyleSheet("font-size:11px; color:palette(mid);");
    v->addWidget(hint);

    connect(m_table, &QTableWidget::cellChanged, this, &SpeakerSystemPanel::apply);
    connect(m_band, &QComboBox::currentIndexChanged, this, [this] { refresh(); emit edited(); });
    connect(m_aim, &QPushButton::clicked, this, &SpeakerSystemPanel::autoAim);
    connect(m_reset, &QPushButton::clicked, this, [this] {
        for (auto &s : m_p->acoustic().pa.speakers) { s.aimed = false; s.az = s.el = 0.0; }
        commit();
    });
    connect(load, &QPushButton::clicked, this, [this] {
        const QStringList f = QFileDialog::getOpenFileNames(this, I18n::tr("pas_import"), QString(), I18n::tr("pas_filter"));
        if (!f.isEmpty()) importFiles(f);
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        AcousticOpts::PaSettings &pa = m_p->acoustic().pa;
        for (auto &s : pa.speakers) s.model.clear();
        pa.models.clear();
        commit();
    });
    refresh();
}

int SpeakerSystemPanel::band() const { return m_band->currentIndex() - 1; }

void SpeakerSystemPanel::refresh()
{
    const AcousticOpts &a = m_p->acoustic();
    m_sp = pa::layout(a, band());
    m_updating = true;
    m_table->setRowCount(int(m_sp.size()));
    const auto cell = [&](int r, int c, const QString &text, bool edit) {
        auto *it = new QTableWidgetItem(text);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (edit ? Qt::ItemIsEditable : Qt::NoItemFlags));
        if (c >= CoverageH) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(r, c, it);
    };
    for (int r = 0; r < m_sp.size(); ++r) {
        const PaSpeaker &s = m_sp[r];
        const AcousticOpts::PaSettings::Speaker set = a.pa.speakers.value(s.id);
        const bool measured = s.directional && a.pa.models.contains(set.model);
        auto *on = new QTableWidgetItem;
        on->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        on->setCheckState(s.on ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(r, On, on);
        cell(r, Id, s.id, false);
        cell(r, Kind, I18n::tr(s.kindKey), false);
        cell(r, Position, QStringLiteral("%1, %2, %3").arg(s.pos[0], 0, 'f', 1).arg(s.pos[1], 0, 'f', 1).arg(s.pos[2], 0, 'f', 1), false);
        auto *dir = qobject_cast<QComboBox *>(m_table->cellWidget(r, Directivity));
        if (!dir) {
            dir = new QComboBox(m_table);
            m_table->setCellWidget(r, Directivity, dir);
            connect(dir, &QComboBox::activated, this, [this, r](int i) { chooseDirectivity(r, i); });
        }
        dir->clear();
        dir->addItems(QStringList{ I18n::tr("pas_omni"), I18n::tr("pas_nominal") } + a.pa.models.keys());
        dir->setCurrentIndex(measured ? 2 + int(a.pa.models.keys().indexOf(set.model)) : s.directional ? 1 : 0);
        // 測定値を使っているときは、選んだ帯域の −6 dB の全幅を見せる
        const auto width = [&](bool vertical) {
            return !s.directional ? QString::fromUtf8("—")
                                  : QString::number(measured ? s.band.coverage_deg(vertical) : vertical ? set.coverageV : set.coverageH, 'f', 0);
        };
        cell(r, CoverageH, width(false), !measured);
        cell(r, CoverageV, width(true), !measured);
        cell(r, Q, QString::number(s.band.q, 'f', 1), false);
        cell(r, Azimuth, QString::number(s.az, 'f', 0), true);
        cell(r, Elevation, QString::number(s.el, 'f', 0), true);
        cell(r, Gain, QString::number(s.gainDb, 'g', 4), true);
    }
    m_reset->setEnabled(std::any_of(a.pa.speakers.begin(), a.pa.speakers.end(), [](const AcousticOpts::PaSettings::Speaker &s) { return s.aimed; }));
    m_remove->setEnabled(!a.pa.models.isEmpty());
    m_updating = false;
}

void SpeakerSystemPanel::commit(const QString &note)
{
    // 既定に戻ったスピーカーの行は残さない
    auto &all = m_p->acoustic().pa.speakers;
    for (auto it = all.begin(); it != all.end();) {
        if (it.value() == AcousticOpts::PaSettings::Speaker()) it = all.erase(it);
        else ++it;
    }
    m_note->setText(note);
    m_note->setVisible(!note.isEmpty());
    refresh();
    m_p->touch();
    emit edited();
}

void SpeakerSystemPanel::apply(int row, int column)
{
    if (m_updating || row < 0 || row >= m_sp.size()) return;
    const PaSpeaker &s = m_sp[row];
    AcousticOpts::PaSettings::Speaker set = m_p->acoustic().pa.speakers.value(s.id);
    const QTableWidgetItem *it = m_table->item(row, column);
    if (!it) return;
    bool ok = false;
    const double v = it->text().trimmed().toDouble(&ok);
    ok = ok && std::isfinite(v);
    switch (column) {
    case On: set.on = it->checkState() == Qt::Checked; break;
    case CoverageH:
    case CoverageV:
        if (ok && v >= 0.0 && v <= 360.0) {
            (column == CoverageH ? set.coverageH : set.coverageV) = v;
            // 片方だけでは決まらないので、もう片方が空なら同じ値にする。0 は無指向
            double &other = column == CoverageH ? set.coverageV : set.coverageH;
            if (v == 0.0) other = 0.0;
            else if (other == 0.0) other = v;
        }
        break;
    case Azimuth: if (ok && std::fabs(v) <= 180.0) { set.aimed = true; set.az = v; set.el = std::round(s.el); } break;
    case Elevation: if (ok && std::fabs(v) <= 90.0) { set.aimed = true; set.el = v; set.az = std::round(s.az); } break;
    case Gain: if (ok && std::fabs(v) <= 60.0) set.gainDb = v; break;
    default: return;
    }
    // 自動の設定と同じ入切は書かない
    if (column == On) {
        AcousticOpts plain = m_p->acoustic();
        plain.pa = AcousticOpts::PaSettings();
        if (pa::layout(plain)[row].on == (set.on > 0)) set.on = -1;
    }
    m_p->acoustic().pa.speakers[s.id] = set;
    commit();
}

void SpeakerSystemPanel::chooseDirectivity(int row, int index)
{
    if (row >= m_sp.size()) return;
    AcousticOpts::PaSettings &pa = m_p->acoustic().pa;
    AcousticOpts::PaSettings::Speaker &set = pa.speakers[m_sp[row].id];
    set.model = index >= 2 ? pa.models.keys().value(index - 2) : QString();
    if (index == 0) set.coverageH = set.coverageV = 0.0;
    if (index == 1 && !(set.coverageH > 0.0 && set.coverageV > 0.0)) { set.coverageH = 90.0; set.coverageV = 60.0; }
    commit();
}

QList<int> SpeakerSystemPanel::selectedRows() const
{
    QSet<int> rows;
    for (const QTableWidgetItem *it : m_table->selectedItems()) rows.insert(it->row());
    QList<int> out(rows.begin(), rows.end());
    if (out.isEmpty())                             // 選んでいなければ、有効なもの全部
        for (int r = 0; r < m_sp.size(); ++r) if (m_sp[r].on) out << r;
    std::sort(out.begin(), out.end());
    return out;
}

bool readSpeakerPolar(const QStringList &paths, QString *name, acoustics::SpeakerPolar *polar, QString *error)
{
    std::vector<acoustics::ResponseFile> files;
    for (const QString &path : paths) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 32 * 1024 * 1024) {
            *error = I18n::tr("pas_e_open").arg(QFileInfo(path).fileName());
            return false;
        }
        files.push_back({ QFileInfo(path).fileName().toStdString(), f.readAll().toStdString() });
    }
    if (files.empty()) return false;
    const acoustics::AcousticResult<acoustics::SpeakerPolar> r =
        files.size() == 1 ? acoustics::parsePolarTable(files[0].text) : acoustics::parsePolarResponses(files);
    if (!r.success()) {
        *error = I18n::tr("pas_e_read").arg(QString::fromStdString(r.message()));
        return false;
    }
    *polar = r.value();
    *name = files.size() == 1 ? QFileInfo(paths[0]).completeBaseName() : QFileInfo(paths[0]).dir().dirName();
    return true;
}

bool SpeakerSystemPanel::importFiles(const QStringList &paths)
{
    QString name, why;
    acoustics::SpeakerPolar m;
    if (!readSpeakerPolar(paths, &name, &m, &why)) {
        m_note->setText(why);
        m_note->setVisible(!why.isEmpty());
        return false;
    }
    AcousticOpts::PaSettings &pa = m_p->acoustic().pa;
    pa.models.insert(name, m);
    QStringList ids;
    for (int row : selectedRows()) {
        ids << m_sp[row].id;
        pa.speakers[m_sp[row].id].model = name;
    }
    commit(I18n::tr("pas_loaded").arg(name, ids.join(QStringLiteral(", "))).arg(m.horizontal.angle_deg.size())
        .arg(m.vertical.angle_deg.empty() ? I18n::tr("pas_v_none") : I18n::tr("pas_v_n").arg(m.vertical.angle_deg.size()))
        .arg(m.freqHz.front(), 0, 'f', 0).arg(m.freqHz.back(), 0, 'f', 0));
    return true;
}

void SpeakerSystemPanel::autoAim()
{
    const AcousticOpts &a = m_p->acoustic();
    QVector<PaSpeaker> sp = pa::layout(a, band());
    const pa::Seats before = pa::seats(a, sp, band());
    const int n = pa::optimiseAim(a, &sp, band());
    if (n == 0) {
        m_note->setText(I18n::tr("pas_aim_none"));
        m_note->show();
        return;
    }
    const pa::Seats after = pa::seats(a, sp, band());
    const auto num = [](double v) { return QString::number(v, 'f', 3); };
    if (!(after.score() > before.score())) {
        m_note->setText(I18n::tr("pas_aim_same").arg(num(before.stiLow)));
        m_note->show();
        return;
    }
    QStringList moved;
    for (const PaSpeaker &s : sp) {
        if (!s.on || !s.directional) continue;
        AcousticOpts::PaSettings::Speaker &set = m_p->acoustic().pa.speakers[s.id];
        set.aimed = true;
        set.az = s.az;
        set.el = s.el;
        moved << s.id;
    }
    commit(I18n::tr("pas_aim_done").arg(moved.join(QStringLiteral(", ")), num(before.stiLow), num(after.stiLow), num(before.stiMean),
        num(after.stiMean), QString::number(before.directStd, 'f', 1), QString::number(after.directStd, 'f', 1)));
}

} // namespace ofd
