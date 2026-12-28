// test_seat_spatial.cpp — ホール解析タブの「席ごとに計算」(客席の BQI・LF・LFC の分布)。
#include "I18n.h"
#include "core/Project.h"
#include "core/RoomAcoustics.h"
#include "io/H5Reader.h"
#include "kernel/SpatialRirJob.h"
#include "tabs/RoomAcousticsTab.h"
#include "tabs/SeatSpatialPanel.h"

#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <cmath>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
QString two(double v) { return QString::number(v, 'f', 2); }
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    typedef SpatialRirStatus St;
    typedef std::array<double, 3> Point;

    Project p;
    AcousticOpts &a = p.acoustic();
    a.roomL = 30; a.roomW = 20; a.roomH = 12;
    a.volume = 7200; a.surface = 2400;
    a.absorption.clear();
    for (AbsorptionRow::Role role : { AbsorptionRow::Audience, AbsorptionRow::Ceiling, AbsorptionRow::SideWall, AbsorptionRow::RearWall }) {
        AbsorptionRow r;
        r.role = role;
        r.enabled = true;
        r.area = 600;
        for (double &v : r.alpha) v = role == AbsorptionRow::Audience ? 0.8 : 0.1;
        a.absorption << r;
    }

    // ── 入力 ──
    const double size[3] = { 30, 20, 12 }, src[3] = { 1.5, 10, 1.5 };
    const std::vector<Point> seats = { { { 12, 4, 1.2 } }, { { 12, 16, 1.2 } }, { { 25, 10, 1.2 } } };
    SeatMapJob job;
    const double flat[3] = { 30, 0, 12 }, low[3] = { 30, 20, 1.3 }, lower[3] = { 30, 20, 1.6 };
    const std::vector<Point> high = { { { 12, 4, 1.7 } } };
    check(prepareSeatMap(p, flat, src, seats, 9, &job) == St::NoMesh, "a room without a width");
    check(prepareSeatMap(p, low, src, seats, 9, &job) == St::SourceOutside, "a source above the ceiling");
    check(prepareSeatMap(p, lower, src, high, 9, &job) == St::ReceiverOutside, "a seat above the ceiling");
    const QVector<AbsorptionRow> rows = a.absorption;
    a.absorption.clear();
    check(prepareSeatMap(p, size, src, seats, 9, &job) == St::NoAbsorption, "no absorption");
    a.absorption = rows;

    // ── 席の値 ──
    a.ga.scattering = 0;
    check(prepareSeatMap(p, size, src, seats, 2, &job) == St::Ok && job.room.alpha[2][3] == 0.1 && job.room.alpha[4][3] > 0.6,
          "the faces take their rows");
    SeatMapResult r = runSeatMap(job);
    check(r.status == St::Ok && r.seats.size() == 3, "three seats");
    // 左右対称な室では、鏡の位置の席は同じ
    check(near(r.seats[0].lf, r.seats[1].lf, 1e-6) && near(r.seats[0].lfc, r.seats[1].lfc, 1e-6)
              && near(r.seats[0].iaccEarly, r.seats[1].iaccEarly, 1e-6) && r.seats[0].lf > 0.02,
          "mirrored seats are alike");
    check(r.seats[0].iaccLate == 0.0 && r.seats[1].iaccLate == 0.0 && r.seats[2].iaccLate > 0.0, "the late part only where asked");
    // 音源を向く (方位は手計算: 12−1.5 = 10.5 m 先、横 6 m)
    acoustics::SpatialRirConfig c;
    c.facing_deg = 180 - std::atan2(6.0, 10.5) * 180 / 3.14159265358979323846;
    const auto direct = acoustics::spatialMetrics(job.room, job.sources, seats[0].data(), c, 0.0);
    check(near(direct.value().iaccEarly, r.seats[0].iaccEarly, 1e-6) && near(direct.value().lf, r.seats[0].lf, 1e-6), "each seat faces the source");
    // 中心線の上では左右の反射が打ち消し合うので、8 の字は鳴らない
    check(r.seats[2].lf < 1e-9, "nothing lateral on the centre line without scattering");
    a.ga.scattering = 0.1;
    std::atomic<bool> no(true);
    check(runSeatMap(job, &no).status == St::Cancelled, "cancelling");

    // ── 画面 ──
    RoomAcousticsTab tab(&p);
    auto *panel = tab.findChild<SeatSpatialPanel *>();
    auto *run = tab.findChild<QPushButton *>("seatRun");
    auto *status = tab.findChild<QLabel *>("seatStatus");
    auto *what = tab.findChild<QComboBox *>("seatQuantity");
    QTableWidget *table = nullptr;
    for (QTableWidget *t : tab.findChildren<QTableWidget *>())
        if (t->rowCount() == 5 && t->item(2, 0) && t->item(2, 0)->text() == I18n::tr("rah_bqi_row")) table = t;
    check(panel && run && status && what && table, "the section is there");
    if (!panel || !table) return 1;
    check(!panel->receiver(0) && table->item(3, 1)->text() == QString::fromUtf8("—"), "nothing before the calculation");
    const QString first = table->item(0, 1)->text();
    const auto wait = [&] {
        QElapsedTimer t;
        t.start();
        while (panel->running() && t.elapsed() < 120000) app.processEvents(QEventLoop::AllEvents, 20);
        return t.elapsed();
    };
    run->click();
    check(panel->running() && run->text() == I18n::tr("ssp_stop"), "running");
    std::printf("%lld ms\n", (long long)wait());
    const acoustics::SpatialMetrics *m = panel->receiver(0);
    check(m && panel->seats().size() == 196 && !panel->receiver(4), "192 seats and P1 to P4");
    if (!m) return 1;
    // 公表値のあるホールが選ばれているときは「公表 / 計算」
    check(table->item(0, 1)->text() == two(m->lf) && table->item(1, 1)->text() == two(m->lfc)
              && table->item(2, 1)->text().contains(two(m->bqi())) && table->item(3, 1)->text() == two(m->iaccLate),
          "the table takes the values of the chosen receiver");
    double mean[2] = { 0, 0 };
    for (int i = 0; i < 192; ++i) {
        mean[0] += panel->seats()[std::size_t(i)].bqi() / 192;
        mean[1] += panel->seats()[std::size_t(i)].lf / 192;
    }
    check(status->text().contains(two(mean[0])), "the mean of BQI");
    what->setCurrentIndex(1);
    check(status->text().contains(two(mean[1])) && !status->text().contains(I18n::tr("ssp_head")), "the mean of LF");
    std::printf("BQI %.3f LF %.3f / P1 BQI %.3f LF %.3f IACC_L %.3f\n", mean[0], mean[1], m->bqi(), m->lf, m->iaccLate);
    // 測定した頭を選ぶと、結果を捨てて、その頭で計算し直す。1 席の計算と一致する
    const auto noteHas = [&](const char *key) {
        for (QLabel *l : tab.findChildren<QLabel *>()) if (l->text().contains(I18n::tr(key))) return true;
        return false;
    };
    check(noteHas("rah_head_sphere"), "the note names the sphere");
    auto *head = tab.findChild<QComboBox *>("seatHead");
    check(head && head->currentIndex() == 0, "a rigid sphere at first");
    if (!head) return 1;
    const std::vector<acoustics::SpatialMetrics> before = panel->seats();
    a.imageSource.hrtf = QStringLiteral(OFDX_TEST_DATA "/sofa/plain.sofa");
    p.touch();
    check(!panel->receiver(0) && head->currentIndex() == 1, "choosing a measured head drops the result");
    run->click();
    what->setCurrentIndex(0);
    std::printf("%lld ms with the measured head\n", (long long)wait());
    if (H5Reader::available()) {
        m = panel->receiver(1);
        double apart = 0, lfApart = 0;
        for (std::size_t i = 0; m && i < 192; ++i) {
            apart = std::max(apart, std::fabs(panel->seats()[i].bqi() - before[i].bqi()));
            lfApart = std::max(lfApart, std::fabs(panel->seats()[i].lf - before[i].lf));
        }
        std::printf("BQI changes by up to %.3f\n", apart);
        check(m && apart > 0.05 && lfApart < 1e-12, "BQI follows the head; LF does not depend on it");
        check(panel->measuredHead() && noteHas("rah_head_sofa") && !noteHas("rah_head_sphere")
                  && status->text().contains(I18n::tr("srir_h_used").arg(61)) && !status->text().contains(I18n::tr("ssp_head")), "and the screen says so");
    }
    a.imageSource.hrtf = QStringLiteral("none.sofa");
    p.touch();
    run->click();
    wait();
    check(!panel->receiver(0) && status->text() == I18n::tr(H5Reader::available() ? "srir_h_e2" : "srir_h_e1"), "a missing file is reported");
    a.imageSource.hrtf.clear();
    p.touch();
    run->click();
    wait();
    check(panel->receiver(0) && panel->seats()[5].bqi() == before[5].bqi() && !panel->measuredHead(), "the sphere again");
    what->setCurrentIndex(1);
    // 別の席を選ぶと、その席の値
    QComboBox *seat = nullptr;
    for (QComboBox *b : tab.findChildren<QComboBox *>())
        if (b->count() == 4 && b->itemText(0) == I18n::tr("ra_p1")) seat = b;
    if (!seat) return 1;
    seat->setCurrentIndex(3);
    check(table->item(0, 1)->text() == two(panel->receiver(3)->lf), "another receiver");
    const auto told = [&] {
        for (QLabel *l : tab.findChildren<QLabel *>()) if (l->text().contains(I18n::tr("rah_on_centre"))) return true;
        return false;
    };
    check(told(), "it is on the centre line");
    seat->setCurrentIndex(1);
    check(!told() && table->item(0, 1)->text() == two(panel->receiver(1)->lf), "and this one is not");
    p.materials() << Material();
    p.touch();
    check(panel->receiver(0) != nullptr, "an unrelated change keeps the result");
    a.roomW = 21;
    p.touch();
    check(!panel->receiver(0) && table->item(3, 1)->text() == QString::fromUtf8("—") && status->text() == I18n::tr("ssp_idle"),
          "another width drops it");
    run->click();
    run->click();
    check(!panel->running() && status->text() == I18n::tr("srir_e_cancel"), "a second click stops it");
    a.roomH = 1.4;
    p.touch();
    run->click();
    check(!panel->running() && status->text().contains("1.4"), "a room that is too low");
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
