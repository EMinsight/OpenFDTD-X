// SeatSpatialPanel.cpp — 客席の面の空間印象の分布
#include "SeatSpatialPanel.h"
#include "Worker.h"

#include "../I18n.h"
#include "../core/PaSystem.h"
#include "../core/Project.h"
#include "SeatMapView.h"
#include "SpatialRirPanel.h"

#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using ofd::I18n;

namespace {

using ofd::pa::kRows;                              // 奥行き x 幅 (12 x 16)
using ofd::pa::kColumns;

const bool s_i18n = [] {
    I18n::reg("ssp_run", "席ごとに計算", "Compute seat by seat");
    I18n::reg("ssp_stop", "中止", "Stop");
    I18n::reg("ssp_running", "計算中… %1 %", "Computing… %1 %");
    I18n::reg("ssp_idle", "まだ計算していません。客席の 192 点と P1〜P4 で計算します (数秒)。",
              "Not computed yet. It covers 192 points of the seating area and P1 to P4 (a few seconds).");
    I18n::reg("ssp_bqi", "BQI (1 − IACC_E3)", "BQI (1 - IACC_E3)");
    I18n::reg("ssp_lf", "LF (側方エネルギー比)", "LF (lateral energy fraction)");
    I18n::reg("ssp_lfc", "LFC (側方エネルギー比、余弦重み)", "LFC (lateral energy fraction, cosine weighted)");
    I18n::reg("ssp_stage", "舞台", "Stage");
    I18n::reg("ssp_done",
        "客席 192 点の平均 %1、範囲 %2〜%3。色は %4 (赤) 〜 %5 (緑)。\n"
        "室を %6 × %7 × %8 m の直方体とみなし、舞台の前の 1 点の音源から鏡像法で計算しました。壁の吸音率は吸音表から面ごとに"
        "決め、散乱係数は面ごとに選んだ値 (無ければ音響ソルバ連携タブの値) です。バルコニーや壁の傾きなど、直方体でない形の効果は入りません。",
        "Mean over 192 seats %1, range %2 to %3. Colours run from %4 (red) to %5 (green).\n"
        "The room is taken as a box of %6 × %7 × %8 m with one source at the front of the stage, and computed with image "
        "sources. The absorption of each face comes from the absorption table, the scattering is the one chosen per surface, or else that of the Acoustic Solver tab. "
        "Balconies, splayed walls and other departures from a box have no effect.");
    I18n::reg("ssp_head", "\n頭は剛な球で計算しているので、ダミーヘッドの測定値とは一致しません。",
              "\nThe head is a rigid sphere, so the values differ from dummy-head measurements.");
    I18n::reg("ssp_headbox", "頭 (BQI):", "Head (BQI):");
    I18n::reg("ssp_e_size", "室の寸法が 0 です。「残響計算」で室の寸法を入れてください。",
              "The room has no size. Enter its dimensions on the Reverberation tab.");
    I18n::reg("ssp_e_out", "音源 (高さ 1.5 m) か席 (高さ 1.2 m) が、室の高さ %1 m を超えています。",
              "The source (1.5 m high) or the seats (1.2 m) are above the room height of %1 m.");
    return true;
}();

QString keyOf(const ofd::SeatMapJob &j)
{
    return ofd::spatialInputKey(j.room, j.sources) + ofd::SpatialRirPanel::headKey(j.head.file);
}

double value(const ofd::acoustics::SpatialMetrics &m, int what)
{
    return what == 0 ? m.bqi() : what == 1 ? m.lf : m.lfc;
}
double scaleLow(int what) { return what == 0 ? 0.3 : 0.1; }
double scaleHigh(int what) { return what == 0 ? 0.7 : 0.35; }

} // namespace

namespace ofd {

SeatSpatialPanel::SeatSpatialPanel(Project *project, const Point &source, const std::vector<Point> &receivers, QWidget *parent)
    : QWidget(parent), m_p(project), m_source(source), m_receivers(receivers)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout();
    m_run = new QPushButton(I18n::tr("ssp_run"), this);
    m_run->setObjectName(QStringLiteral("seatRun"));
    m_what = new QComboBox(this);
    m_what->setObjectName(QStringLiteral("seatQuantity"));
    m_what->addItems({ I18n::tr("ssp_bqi"), I18n::tr("ssp_lf"), I18n::tr("ssp_lfc") });
    row->addWidget(m_run);
    row->addWidget(m_what);
    row->addWidget(new QLabel(I18n::tr("ssp_headbox"), this));
    QComboBox *head = SpatialRirPanel::headBox(m_p, this);
    head->setObjectName(QStringLiteral("seatHead"));
    row->addWidget(head);
    row->addStretch(1);
    v->addLayout(row);
    m_view = new SeatMapView(this);
    v->addWidget(m_view);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("seatStatus"));
    m_status->setWordWrap(true);
    v->addWidget(m_status);
    connect(m_run, &QPushButton::clicked, this, &SeatSpatialPanel::start);
    connect(m_what, &QComboBox::currentIndexChanged, this, &SeatSpatialPanel::showResult);
    connect(m_p, &Project::changed, this, &SeatSpatialPanel::refresh);
    connect(m_p, &Project::loaded, this, &SeatSpatialPanel::refresh);
    clear(I18n::tr("ssp_idle"));
}

SeatSpatialPanel::~SeatSpatialPanel()
{
    if (m_cancel) *m_cancel = true;                // スレッドは自分の写しだけを使うので、待たなくてよい
}

const acoustics::SpatialMetrics *SeatSpatialPanel::receiver(int i) const
{
    const std::size_t at = std::size_t(kRows * kColumns + i);
    return i >= 0 && at < m_seats.size() ? &m_seats[at] : nullptr;
}

SpatialRirStatus SeatSpatialPanel::prepare(SeatMapJob *job) const
{
    const AcousticOpts &a = m_p->acoustic();
    const double size[3] = { a.roomL, a.roomW, a.roomH };
    const auto place = [&](const Point &q) { return Point{ { q[0] * size[0], q[1] * size[1], q[2] } }; };
    std::vector<Point> seats;
    for (int r = 0; r < kRows; ++r) for (int c = 0; c < kColumns; ++c)
        seats.push_back(place({ { 0.10 + 0.85 * (r + 0.5) / kRows, 0.08 + 0.84 * (c + 0.5) / kColumns, 1.2 } }));
    for (const Point &q : m_receivers) seats.push_back(place(q));
    const Point s = place(m_source);
    return prepareSeatMap(*m_p, size, s.data(), seats, std::size_t(kRows * kColumns), job);
}

void SeatSpatialPanel::refresh()
{
    if (m_key.isEmpty()) return;
    SeatMapJob job;
    if (prepare(&job) != SpatialRirStatus::Ok || keyOf(job) != m_key) clear(I18n::tr("ssp_idle"));
}

void SeatSpatialPanel::clear(const QString &status)
{
    if (m_cancel) { *m_cancel = true; m_cancel.reset(); }
    m_run->setText(I18n::tr("ssp_run"));
    m_key.clear();
    m_seats.clear();
    m_used = HeadChoice();
    showResult();
    m_status->setText(status);
    emit resultChanged();
}

void SeatSpatialPanel::start()
{
    if (m_cancel) { clear(I18n::tr("srir_e_cancel")); return; }
    SeatMapJob job;
    const SpatialRirStatus s = prepare(&job);
    if (s != SpatialRirStatus::Ok) {
        clear(s == SpatialRirStatus::NoMesh ? I18n::tr("ssp_e_size")
              : s == SpatialRirStatus::SourceOutside || s == SpatialRirStatus::ReceiverOutside
                  ? I18n::tr("ssp_e_out").arg(m_p->acoustic().roomH) : SpatialRirPanel::statusText(s, 0));
        return;
    }
    clear(I18n::tr("ssp_running").arg(0));
    m_key = keyOf(job);
    auto out = std::make_shared<SeatMapResult>();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_cancel = cancel;
    m_run->setText(I18n::tr("ssp_stop"));
    const QPointer<SeatSpatialPanel> self(this);
    QThread *th = createWorker([job, out, cancel, self] {
        int shown = 0;
        const auto progress = [&](double q) {
            const int pct = int(100.0 * q);
            if (pct < shown + 5) return;
            shown = pct;
            QMetaObject::invokeMethod(qApp, [self, cancel, pct] {
                if (self && self->m_cancel == cancel) self->m_status->setText(I18n::tr("ssp_running").arg(pct));
            }, Qt::QueuedConnection);
        };
        // 例外 (メモリ不足など) をスレッドの外へ漏らさない
        try { *out = runSeatMap(job, cancel.get(), progress); } catch (...) { out->status = SpatialRirStatus::Failed; }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, out, cancel] {
        if (m_cancel != cancel) return;            // 中止したか、設定が変わった
        m_cancel.reset();
        m_run->setText(I18n::tr("ssp_run"));
        if (out->status != SpatialRirStatus::Ok) { clear(SpatialRirPanel::statusText(out->status, out->number)); return; }
        m_seats = out->seats;
        m_used = out->head;
        showResult();
        emit resultChanged();
    });
    th->start();
}

void SeatSpatialPanel::showResult()
{
    m_view->setVisible(!m_seats.empty());
    if (m_seats.empty()) return;
    const int what = m_what->currentIndex();
    const AcousticOpts &a = m_p->acoustic();
    std::vector<SeatMapView::Mark> cells, marks;
    double sum = 0.0, low = 1e300, high = -1e300;
    for (int r = 0; r < kRows; ++r) for (int c = 0; c < kColumns; ++c) {
        const double v = value(m_seats[std::size_t(r * kColumns + c)], what);
        cells.push_back({ 0.10 + 0.85 * (r + 0.5) / kRows, 0.08 + 0.84 * (c + 0.5) / kColumns, v, QString(), false });
        sum += v;
        low = std::min(low, v);
        high = std::max(high, v);
    }
    marks.push_back({ m_source[0], m_source[1], 0.0, I18n::tr("ssp_stage"), true });
    for (std::size_t i = 0; i < m_receivers.size(); ++i)
        marks.push_back({ m_receivers[i][0], m_receivers[i][1], value(m_seats[cells.size() + i], what), QStringLiteral("P%1").arg(i + 1), false });
    m_view->set(a.roomL, a.roomW, cells, marks, scaleLow(what), scaleHigh(what));
    const auto num = [](double v) { return QString::number(v, 'f', 2); };
    m_status->setText(I18n::tr("ssp_done")
        .arg(num(sum / double(cells.size())), num(low), num(high), num(scaleLow(what)), num(scaleHigh(what)))
        .arg(a.roomL).arg(a.roomW).arg(a.roomH) + (what != 0 ? QString()
            : measuredHead() ? QLatin1Char('\n') + SpatialRirPanel::headNotes(m_used).join(QLatin1Char('\n')) : I18n::tr("ssp_head")));
}

} // namespace ofd
