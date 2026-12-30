// test_outdoor_sources.cpp — 屋外騒音の、道路以外の音源 (定義式・保存・屋外騒音タブ)。
// 期待値は手計算と、1 回ずつのエネルギーをその場で足した値。レベルは検算用の切りのよい数。
#include "../src/I18n.h"
#include "../src/acoustics/core/EnvironmentalNoise.h"
#include "../src/acoustics/core/NoiseEvents.h"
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
namespace ev = ofd::acoustics::events;

static int checks = 0, fails = 0;
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) { ++fails; std::printf("FAIL: %s\n", what); }
}
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
static double lg(double x) { return 10.0 * std::log10(x); }

static void testCore()
{
    // 90 dB の通過が 100 秒に 10 回 → 90 + 10 − 20 = 80 dB
    check(near(ev::equivalentLevel(90, 10, 100).db, 80.0, 1e-12), "L_Aeq from events");
    check(!ev::equivalentLevel(90, 0, 100).valid && !ev::equivalentLevel(90, 1, 0).valid
              && !ev::equivalentLevel(NAN, 1, 1).valid, "no events, no period, NaN are refused");
    // L_den: 時間帯ごとの L_Aeq に +0・+5・+10 dB して時間で重み付けする別の書き方と一致
    const double lae = 95, nd = 100, ne = 20, nn = 8;
    double e = 0;
    const double n[3] = { nd, ne, nn }, h[3] = { 12, 3, 9 }, add[3] = { 0, 5, 10 };
    for (int i = 0; i < 3; ++i)
        e += h[i] / 24.0 * std::pow(10.0, (ev::equivalentLevel(lae, n[i], h[i] * 3600).db + add[i]) / 10.0);
    check(near(ev::dayEveningNight(lae, nd, ne, nn).db, lg(e), 1e-9), "L_den");
    check(near(ev::dayEveningNight(lae, 0, 0, 1).db - ev::dayEveningNight(lae, 1, 0, 0).db, 10.0, 1e-9)
              && near(ev::dayEveningNight(lae, 0, 1, 0).db - ev::dayEveningNight(lae, 1, 0, 0).db, 5.0, 1e-9),
          "an evening flight weighs 5 dB, a night flight 10 dB");
    check(!ev::dayEveningNight(lae, 0, 0, 0).valid && !ev::dayEveningNight(lae, 10, -1, 0).valid, "no flights");
    check(near(ev::operatingTime(4, 16).db, lg(0.25), 1e-12) && ev::operatingTime(16, 16).db == 0.0
              && !ev::operatingTime(0, 16).valid && !ev::operatingTime(17, 16).valid, "operating time");
    check(near(ev::multipleSources(8).db, lg(8), 1e-12) && !ev::multipleSources(0.5).valid, "several units");

    // 高い音源: 斜距離 √(300² + 400²) = 500 m
    od::SiteModel m;
    m.refLevelDb = 100; m.srcHeightM = 401.2; m.slantDistance = true;
    od::PredictionResult r = od::predictLevel(m, 300, 1.2);
    check(near(r.aDivDb, 2 * lg(500), 1e-9), "divergence over the slant distance");
    m.atmEnabled = true;
    r = od::predictLevel(m, 300, 1.2);
    check(near(r.aAtmDb, 499 * od::airAbsorptionDbPerM(m.evalFreqHz, m.tempC, m.humidityPct), 1e-9),
          "air absorption over the slant distance");
    m.slantDistance = false;
    check(near(od::predictLevel(m, 300, 1.2).aDivDb, 2 * lg(300), 1e-9), "the default stays horizontal");
}

static QByteArray bytes(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

static void testIo(const QString &dir)
{
    using O = AcousticOpts::OutdoorSources;
    const QString ofd = dir + "/a.ofd", side = dir + "/a.ofdx";
    QString err;
    Project p;
    check(p.save(ofd, &err) && !bytes(side).contains("outdoor_sources"), "the defaults write no key");
    O s;
    s.kind = 3; s.railUse = true; s.railLae = 0.0; s.railDist_m = 25; s.trainsPerDay = 12; s.railDayPct = 80;
    s.plantPwl_dB = 98.5; s.plantDay_h = 7.5; s.plantNight_h = 0; s.plantLoss_dB = 20; s.plantDi_dB = -3;
    s.windUse = true; s.windLwa = 104.5; s.turbines = 3; s.hub_m = 78;
    s.flightsDay = 1; s.flightsEvening = 2; s.flightsNight = 3;          // flightLae は空のまま
    p.acoustic().outdoorSources = s;
    Project q;
    check(p.save(ofd, &err) && q.load(ofd, &err) && q.acoustic().outdoorSources == s, "the settings survive a round trip");
    check(q.acoustic().outdoorSources.railLae && !q.acoustic().outdoorSources.flightLae, "0 is a value, empty stays empty");
    s = O(); s.flightLae = 88.0; q.acoustic().outdoorSources = s;
    check(q.save(ofd, &err) && p.load(ofd, &err) && p.acoustic().outdoorSources == s, "the flight level too");
}

static void testTab(const QString &dir)
{
    I18n::instance().setLanguage(QStringLiteral("ja"));
    Project p;
    OutdoorNoiseTab tab(&p);
    const auto set = [&](const char *n, const char *v) {
        auto *e = tab.findChild<QLineEdit *>(QString::fromLatin1(n));
        check(e != nullptr, n);
        if (e) e->setText(QString::fromUtf8(v));
    };
    const auto label = [&](const char *n) { return tab.findChild<QLabel *>(QString::fromLatin1(n))->text(); };
    auto *type = tab.findChild<QComboBox *>("onz_src_type");
    auto *ref = tab.findChild<QLineEdit *>("onz_ref_level");
    auto *period = tab.findChild<QComboBox *>("onz_period_sel");
    check(type, "type"); check(ref, "ref"); check(period, "period");
    if (!type || !ref || !period) return;
    const auto isRef = [&](double v) { return ref->text() == QString::number(v, 'f', 1); };
    check(!p.isModified(), "opening the page changes nothing");
    const QString uncalc = QStringLiteral("未計算");

    // 工場: 既定 (終日稼働・補正なし) は PWL − 11 dB のまま
    type->setCurrentIndex(2);
    const double free = od::pointSourceLevelAt1m(105);
    check(isRef(free) && p.acoustic().outdoorSources.kind == 2, "plant: the defaults keep the old result");
    set("onz_plant_day", "4"); set("onz_plant_loss", "20"); set("onz_plant_di", "3");
    check(isRef(free + lg(0.25) - 17), "plant: hours, building and directivity");
    period->setCurrentIndex(1);
    check(isRef(free - 17), "plant: the night has its own hours");
    set("onz_plant_night", "0");
    check(ref->text().isEmpty() && label("onz_pred_level").contains(uncalc), "plant: silent at night, no number");
    period->setCurrentIndex(0);
    set("onz_plant_day", "20");
    check(ref->text().isEmpty() && p.acoustic().outdoorSources.plantDay_h == 4, "plant: 20 h in 16 is refused");

    // 鉄道
    type->setCurrentIndex(1);
    check(ref->text() == "75" && ref->isEnabled(), "rail: off by default, the entered level comes back");
    check(!label("onz_std_note").contains("LAeq") && label("onz_judge") == QStringLiteral("判定なし"),
          "rail: the general noise standard is not applied");
    tab.findChild<QCheckBox *>("onz_rail_use")->setChecked(true);
    check(ref->text().isEmpty() && label("onz_rail_result").contains(uncalc), "rail: needs L_AE");
    set("onz_rail_lae", "90"); set("onz_rail_count", "200"); set("onz_rail_day", "80"); set("onz_rail_dist", "25");
    check(isRef(90 + lg(160.0 / 57600)) && label("onz_rail_result").contains("160"), "rail: daytime");
    // 測った距離と同じ 25 m で、減衰項を外すと基準レベルそのもの
    for (QCheckBox *c : tab.findChildren<QCheckBox *>())
        if (c->text() == I18n::tr("onz_a_atm") || c->text() == I18n::tr("onz_a_gr") || c->text() == I18n::tr("onz_a_bar"))
            c->setChecked(false);
    check(label("onz_pred_level").contains(QStringLiteral("予測 ") + QString::number(90 + lg(160.0 / 57600), 'f', 1)),
          "rail: the measured distance is the reference distance");
    period->setCurrentIndex(1);
    check(isRef(90 + lg(40.0 / 28800)), "rail: night");
    period->setCurrentIndex(0);

    // 風車: 受音点 25 m・高さ 1.2 m、ハブ 61.2 m → 斜距離 65 m
    type->setCurrentIndex(3);
    check(ref->text() == "75", "wind: off by default");
    tab.findChild<QCheckBox *>("onz_wind_use")->setChecked(true);
    check(label("onz_wind_result").contains(uncalc), "wind: needs L_WA");
    set("onz_wind_lwa", "105"); set("onz_wind_count", "4"); set("onz_wind_hub", "61.2");
    const double ref1 = od::pointSourceLevelAt1m(105) + lg(4);
    check(isRef(ref1), "wind: 4 units");
    check(label("onz_pred_level").contains(QStringLiteral("予測 ") + QString::number(ref1 - 2 * lg(65), 'f', 1)),
          "wind: over the slant distance from the hub");
    // 音響パワーは地面の影響を含まない: 硬い地面の反射 3 dB を全量数える (差にすると 0)
    for (QCheckBox *c : tab.findChildren<QCheckBox *>()) if (c->text() == I18n::tr("onz_a_gr")) c->setChecked(true);
    tab.findChild<QComboBox *>("onz_gr_method")->setCurrentIndex(1);
    set("onz_gr_g", "0");
    check(label("onz_pred_level").contains("A_gr = -3.0 dB"), "wind: the full ground effect");
    set("onz_wind_hub", "x");
    check(ref->text().isEmpty(), "wind: a bad height stops the result");
    set("onz_wind_hub", "61.2");

    // 航空機
    type->setCurrentIndex(4);
    check(label("onz_air_result").contains(uncalc) && ref->text() == "75", "aircraft: needs L_AE");
    set("onz_air_lae", "95"); set("onz_air_day", "100"); set("onz_air_eve", "20"); set("onz_air_night", "8");
    const double lden = ev::dayEveningNight(95, 100, 20, 8).db;          // 69 dB 台
    check(label("onz_air_result").contains(QString::number(lden, 'f', 1))
              && label("onz_air_result").count(QStringLiteral("を超過")) == 2, "aircraft: L_den against both limits");
    set("onz_air_lae", "85");                                            // 59 dB 台: I は超過、II は適合
    check(label("onz_air_result").count(QStringLiteral("を超過")) == 1, "aircraft: between the two limits");
    check(label("onz_judge") == QStringLiteral("判定なし"), "aircraft: the general noise standard is not applied");

    QString err;
    const QString path = dir + "/t.ofd";
    type->setCurrentIndex(3);
    check(p.save(path, &err), "save");
    p.clear();
    emit p.loaded();
    check(type->currentIndex() == 0 && ref->text() == "75", "a new project starts over");
    check(p.load(path, &err) && type->currentIndex() == 3 && isRef(ref1), "reopening restores the source");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    testCore();
    testIo(dir.path());
    testTab(dir.path());
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
