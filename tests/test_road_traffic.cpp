// test_road_traffic.cpp — 交通量からの道路騒音 (コア・保存・屋外騒音タブ)。
// 期待値は閉形式と、点音源の式をその場で書いた単純な和 (実装の求積とは別) から出す。
// 係数 a・b は検算用に作った切りのよい数で、実在のモデルの値ではない。
#include "../src/I18n.h"
#include "../src/acoustics/core/EnvironmentalNoise.h"
#include "../src/acoustics/core/RoadTraffic.h"
#include "../src/core/Project.h"
#include "../src/tabs/OutdoorNoiseTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

using namespace ofd;
namespace od = ofd::acoustics::outdoor;
namespace rd = ofd::acoustics::road;

static int checks = 0, fails = 0;
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) { ++fails; std::printf("FAIL: %s\n", what); }
}
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
static double lg(double x) { return 10.0 * std::log10(x); }
static const double kPi = 3.14159265358979323846;

static void testSource()
{
    // 小型車だけ: a = 40, b = 30, V = 100 km/h, C = 1 → L_WA = 40 + 60 + 1 = 101 dB。
    // 3600 台/時・100 km/h = 27.78 m/s → 車間 27.78 m
    rd::Traffic t;
    t.perHour = 3600; t.speedKmh = 100; t.correctionDb = 1; t.light = { 40, 30 };
    rd::Source s = rd::roadSource(t);
    const double gap = 100.0 / 3.6;
    check(s.valid && near(s.lightDb, 101.0, 1e-12), "L_WA = a + b lg V + C");
    check(near(s.linePowerDb, 101.0 - lg(gap), 1e-12), "power per metre = one vehicle per spacing");
    check(near(s.levelAt1mDb, 101.0 - lg(gap) - lg(2.0), 1e-12), "1 m from an endless road over a reflecting plane");
    // 大型車 25 %: エネルギーで重み付け。1 台あたり 10^9 と 10^10 (100 dB と 90 dB)
    t.correctionDb = 0; t.heavyPct = 25; t.heavy = { 50, 20 };
    s = rd::roadSource(t);
    check(s.valid && near(s.heavyDb, 90.0, 1e-12)
              && near(s.linePowerDb, lg((0.75e10 + 0.25e9) / gap), 1e-12), "the classes add in energy");
    rd::Traffic u = t; u.heavy = rd::Coefficients();
    check(!rd::roadSource(u).valid, "a class that runs needs its coefficients");
    u.heavyPct = 0;  check(rd::roadSource(u).valid, "no heavy vehicles, no heavy coefficients");
    u = t; u.light = rd::Coefficients();
    check(!rd::roadSource(u).valid, "the same for light vehicles");
    u.heavyPct = 100; check(rd::roadSource(u).valid, "heavy vehicles only");
    u = t; u.speedKmh = 0;    check(!rd::roadSource(u).valid, "speed 0 is refused");
    u = t; u.perHour = 0;     check(!rd::roadSource(u).valid, "no traffic is refused");
    u = t; u.heavyPct = 101;  check(!rd::roadSource(u).valid, "a ratio above 100 % is refused");
    u = t; u.speedKmh = NAN;  check(!rd::roadSource(u).valid, "NaN is refused");
    check(near(rd::perHour(24000, 80, false), 1200, 1e-9) && near(rd::perHour(24000, 80, true), 600, 1e-9)
              && rd::perHour(24000, 120, false) == 0.0, "day 16 h, night 8 h");
}

// 道路に沿った単純な和 (中点則)。levelFn は水平距離ごとの点音源 1 m 分のレベル
template <class F> static double sumRoad(double r, double left, double right, double step, F energy)
{
    double sum = 0.0;
    for (double x = -left + 0.5 * step; x < right; x += step) sum += energy(std::sqrt(r * r + x * x)) * step;
    return lg(sum);
}

static void testRoad()
{
    od::SiteModel m;
    m.roadEnabled = true;
    m.refLevelDb = 80.0;            // L_W' = 83.01
    m.srcHeightM = 1.2;
    const double lw = 80.0 + lg(2.0);
    od::PredictionResult r = od::predictLevel(m, 25.0, 1.2);
    check(r.valid && near(r.levelDb, 80.0 - lg(25.0), 1e-9), "an endless road falls by 10 lg r");
    check(near(r.aDivDb, lg(25.0), 1e-9) && r.aAtmDb == 0.0 && r.aGrDb == 0.0, "all of it is divergence");
    // 高さの差は斜距離で入る: √(3² + 4²) = 5
    m.srcHeightM = 0.0;
    check(near(od::predictLevel(m, 3.0, 4.0).levelDb, 80.0 - lg(5.0), 1e-9), "the slant distance counts");
    m.srcHeightM = 1.2;
    // 有限の長さ: 左右とも正面から 45°・60° → (45+60)/180
    m.roadLeftM = 25.0; m.roadRightM = 25.0 * std::sqrt(3.0);
    r = od::predictLevel(m, 25.0, 1.2);
    check(near(r.levelDb, 80.0 - lg(25.0) + lg(105.0 / 180.0), 1e-9), "a finite road by its angle");
    check(near(r.aDivDb, lg(25.0) - lg(105.0 / 180.0), 1e-9), "the divergence includes the missing length");
    const double both = r.levelDb;
    std::swap(m.roadLeftM, m.roadRightM);
    check(near(od::predictLevel(m, 25.0, 1.2).levelDb, both, 1e-12), "left and right are alike");

    // 空気吸収: 点音源ごとに exp。単純な和と比べる
    m.roadLeftM = m.roadRightM = 0.0;
    m.atmEnabled = true; m.evalFreqHz = 4000; m.tempC = 20; m.humidityPct = 50;
    const double alpha = od::airAbsorptionDbPerM(4000, 20, 50);   // 係数そのものの検証は test_outdoor_noise
    const auto air = [&](double d) {
        return std::pow(10.0, (lw - lg(2.0 * kPi * d * d) - alpha * (d - 1.0)) / 10.0);
    };
    const double sAir = sumRoad(100.0, 6000, 6000, 0.5, air);
    r = od::predictLevel(m, 100.0, 1.2);
    check(near(r.levelDb, sAir, 2e-3), "air absorption on every oblique path");
    check(r.aAtmDb > alpha * 99.0 + 0.3, "more than on the shortest path alone");
    check(near(r.levelDb, 80.0 - r.aDivDb - r.aAtmDb, 1e-9), "one term alone explains the whole difference");
    m.atmEnabled = false;

    // 障壁: 道路と平行。斜めの経路では壁までの距離も同じ割合で伸びる
    m.barrierEnabled = true; m.barDistM = 5.0; m.barHeightM = 4.0; m.evalFreqHz = 500;
    od::SiteModel pt = m; pt.roadEnabled = false; pt.divergenceEnabled = false; pt.refLevelDb = 0.0;
    const auto bar = [&](double d) {
        od::SiteModel q = pt; q.barDistM = 5.0 * d / 40.0;
        return std::pow(10.0, (lw - lg(2.0 * kPi * d * d) + od::predictLevel(q, d, 1.2).levelDb) / 10.0);
    };
    const double sBar = sumRoad(40.0, 500, 2000, 0.25, bar);
    m.roadLeftM = 500; m.roadRightM = 2000;
    r = od::predictLevel(m, 40.0, 1.2);
    m.roadLeftM = m.roadRightM = 0.0;
    check(near(r.levelDb, sBar, 2e-3), "a wall parallel to the road");
    check(r.aBarDb < r.barrier.attenDb - 1.0, "it screens an endless road less than a point source");
    // 受音点が高いとき: 広がりは斜距離、壁の幾何は水平距離
    const auto high = [&](double d) {
        od::SiteModel q = pt; q.barDistM = 5.0 * d / 15.0;
        return std::pow(10.0, (lw - lg(2.0 * kPi * (d * d + 81.0)) + od::predictLevel(q, d, 10.2).levelDb) / 10.0);
    };
    m.roadLeftM = m.roadRightM = 300.0; m.barHeightM = pt.barHeightM = 8.0;
    check(near(od::predictLevel(m, 15.0, 10.2).levelDb, sumRoad(15.0, 300, 300, 0.05, high), 2e-3), "a receiver high above the road");
    m.barHeightM = 4.0;
    // 壁の端は無い: 長い道路ほど回折減衰が小さい
    m.roadLeftM = m.roadRightM = 1.0;
    check(near(od::predictLevel(m, 40.0, 1.2).aBarDb, r.barrier.attenDb, 0.02), "a very short road is a point source");
    m.roadLeftM = m.roadRightM = 0.0;
    m.barrierEnabled = false;

    // 一般法の地面: 全空間への放射 (4π) + A_gr の全量。硬い地面 (G = 0) は近くで −3 dB、
    // 遠い点ほど中間域の反射が加わって大きくなる (ISO 9613-2 表 3)
    m.groundEnabled = true; m.groundGeneral = true; m.groundFactor = 0.0;
    m.roadLeftM = m.roadRightM = 1000.0;
    const auto hard = [&](double d) {
        const double q = d <= 72.0 ? 0.0 : 1.0 - 72.0 / d;       // 30 (h_s + h_r) = 72 m
        return std::pow(10.0, (lw - lg(4.0 * kPi * d * d) + 3.0 + 3.0 * q) / 10.0);
    };
    r = od::predictLevel(m, 20.0, 1.2);
    check(near(r.levelDb, sumRoad(20.0, 1000, 1000, 0.25, hard), 0.01), "hard ground on every oblique path");
    m.roadLeftM = m.roadRightM = 0.0;
    r = od::predictLevel(m, 20.0, 1.2);
    m.groundFactor = 1.0;
    const double soft = od::predictLevel(m, 20.0, 1.2).levelDb;
    check(soft < r.levelDb, "soft ground is quieter");
    // 簡易法: 点ごとに差
    m.groundGeneral = false;
    r = od::predictLevel(m, 100.0, 1.2);
    check(r.aGrDb > 0.5 && near(r.levelDb, 80.0 - lg(100.0) - r.aGrDb, 1e-9), "the simplified ground effect");
    m.groundEnabled = false;

    // 帯域ごと: 効果が無ければ合計は変わらない
    m.spectrumEnabled = true;
    for (int b = 0; b < od::kGroundBandCount; ++b) m.bandDb[b] = -3.0 * b;
    r = od::predictLevel(m, 25.0, 1.2);
    check(near(r.levelDb, 80.0 - lg(25.0), 1e-9), "bands add up to the same total");
    check(near(r.aDivDb, lg(25.0), 1e-9), "bands keep the divergence");
    m.barrierEnabled = true;
    r = od::predictLevel(m, 40.0, 1.2);
    check(r.aBarDb > 1.0 && r.bandLevelDb[0] > r.bandLevelDb[7], "the wall works better at high bands");
    m.barrierEnabled = false; m.spectrumEnabled = false;

    check(near(od::distanceForLevel(m, 60.0, 1.2, 1.0, 5000.0), 100.0, 0.01), "the distance for 60 dB");
    m.roadLeftM = -1.0; check(!od::predictLevel(m, 25.0, 1.2).valid, "a negative length is refused");
}

static QByteArray bytes(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

static void testIo(const QString &dir)
{
    using R = AcousticOpts::RoadTraffic;
    const QString ofd = dir + "/a.ofd", side = dir + "/a.ofdx";
    QString err;
    Project p;
    check(p.save(ofd, &err) && !bytes(side).contains("road_traffic"), "the defaults write no key");
    R s;
    s.use = true; s.perDay = 12345; s.heavyPct = 7.5; s.speed_kmh = 50; s.dayPct = 81;
    s.lightA = 40; s.lightB = 30; s.heavyA = 0.0;             // 0 は「入力済み」。heavyB は空のまま
    s.correction_dB = -2.5; s.left_m = 100; s.right_m = 200; s.source = QStringLiteral("検算用");
    p.acoustic().roadTraffic = s;
    Project q;
    check(p.save(ofd, &err) && q.load(ofd, &err) && q.acoustic().roadTraffic == s, "the settings survive a round trip");
    check(!q.acoustic().roadTraffic.heavyB && q.acoustic().roadTraffic.heavyA, "an empty coefficient stays empty, 0 stays 0");
    q.acoustic().roadTraffic = R();
    check(q.save(ofd, &err) && !bytes(side).contains("road_traffic"), "back to the defaults, no key");
}

static void testTab(const QString &dir)
{
    I18n::instance().setLanguage(QStringLiteral("ja"));
    Project p;
    OutdoorNoiseTab tab(&p);
    const auto edit = [&](const char *n) { return tab.findChild<QLineEdit *>(QString::fromLatin1(n)); };
    auto *use = tab.findChild<QCheckBox *>("onz_rt_use");
    auto *res = tab.findChild<QLabel *>("onz_rt_result");
    auto *ref = edit("onz_ref_level");
    auto *pred = tab.findChild<QLabel *>("onz_pred_level");
    check(use && res && ref && pred && edit("onz_rt_light_a"), "the widgets are there");
    if (!use || !res || !ref || !pred) return;
    check(!p.isModified() && !use->isChecked() && ref->text() == "75", "opening the page changes nothing");
    const QString before = pred->text();
    edit("onz_rt_volume")->setText("48000");
    check(pred->text() == before, "the traffic does nothing until it is switched on");
    use->setChecked(true);
    check(p.isModified() && res->text().contains(QStringLiteral("未計算")) && ref->text().isEmpty()
              && !pred->text().contains("dB"), "no number without coefficients");
    edit("onz_rt_light_a")->setText("40");  edit("onz_rt_light_b")->setText("30");
    check(res->text().contains(QStringLiteral("未計算")), "heavy vehicles still miss theirs");
    edit("onz_rt_ratio")->setText("0");
    edit("onz_rt_speed")->setText("100");
    edit("onz_rt_day")->setText("50");
    // 48000 × 50 % / 16 h = 1500 台/時、L_WA = 100 dB
    const double want = 100.0 + lg(1500.0 / 100000.0) - lg(2.0);
    check(ref->text() == QString::number(want, 'f', 1) && !ref->isEnabled(), "the reference level comes from the traffic");
    check(res->text().contains("1500") && res->text().contains("100.0"), "the result line shows the flow and L_WA");
    edit("onz_rt_speed")->setText("abc");
    check(res->text().contains(QStringLiteral("未計算")) && p.acoustic().roadTraffic.speed_kmh == 100,
          "a bad entry stops the result and keeps the stored value");
    edit("onz_rt_speed")->setText("100");
    edit("onz_rt_light_a")->setText("400");
    check(res->text().contains(QStringLiteral("⚠")), "an implausible power is flagged");
    edit("onz_rt_light_a")->setText("40");
    const QString shot = dir + "/t.ofd";
    QString err;
    check(p.save(shot, &err), "save");
    use->setChecked(false);
    check(ref->text() == "75" && ref->isEnabled(), "switching off brings the entered level back");
    check(p.load(shot, &err) && use->isChecked() && ref->text() == QString::number(want, 'f', 1),
          "reopening the project restores the page");
    p.clear();
    emit p.loaded();                 // MainWindow::newProject と同じ手順
    check(!use->isChecked() && edit("onz_rt_light_a")->text().isEmpty(), "a new project empties the coefficients");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    testSource();
    testRoad();
    testIo(dir.path());
    testTab(dir.path());
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
