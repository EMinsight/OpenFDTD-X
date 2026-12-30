// test_array_coverage.cpp — ラインアレイが客席の並びへ届けるレベル (ArrayCoverage)。
// 期待値は閉形式 (1 台の逆二乗と空気吸収、線音源の −3 dB/倍距離)、遠方界の和 (ArrayDirectivity)、
// 軸と客席の交点の幾何、総当たり。
#include "../../src/acoustics/core/AirAbsorption.h"
#include "../../src/acoustics/core/ArrayCoverage.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace ofd::acoustics;

namespace {
const double kPi = 3.14159265358979323846;
const std::vector<double> kNone;

AudienceLine line(double top, double x0, double x1, double e0, double e1)
{
    AudienceLine l;
    l.topHeight_m = top; l.near_m = x0; l.far_m = x1; l.earNear_m = e0; l.earFar_m = e1;
    return l;
}
// 箱の軸が席 (x, z) を通るか: 向きと、箱から席を見た角度の差 [°]
double off(const ArrayElement &e, double top, double x, double z)
{
    return std::atan2(top + e.z - z, x - e.x) * 180.0 / kPi - e.tiltDeg;
}
} // namespace

int main()
{
    ArrayAir air;

    // ── 1) 無指向の箱 1 台: −20 log10 d − α d ──
    {
        const std::vector<ArrayElement> one(1);
        const AudienceLine l = line(6.2, 4.0, 44.0, 1.2, 3.2);
        const AudienceLevels a = audienceLevels(one, 0.0, l, air, 4000.0, kNone, 41, 1);
        CHECK(a.valid && a.db.size() == 41);
        const double alpha = air::absorptionDbPerM(4000.0, 20.0, 50.0);
        CHECK(alpha > 0.02 && alpha < 0.04);
        for (std::size_t i = 0; i < a.db.size(); ++i) {
            const double x = 4.0 + double(i), z = 6.2 - (1.2 + 2.0 * (x - 4.0) / 40.0), d = std::sqrt(x * x + z * z);
            CHECK_NEAR(a.x_m[i], x, 1e-12);
            CHECK_NEAR(a.db[i], -20.0 * std::log10(d) - alpha * d, 1e-9);
        }
        CHECK_NEAR(a.spreadDb(), 0.5 * (a.maxDb - a.minDb), 1e-12);
        CHECK_NEAR(a.farMinusNearDb(), a.db[40] - a.db[0], 1e-12);
        // 箱のゲインはそのまま足される
        const AudienceLevels b = audienceLevels(one, 0.0, l, air, 4000.0, std::vector<double>(1, 2.5), 41, 1);
        CHECK_NEAR(b.db[7] - a.db[7], 2.5, 1e-9);
    }

    // ── 2) 遠い席では、遠方界の形 + 距離の減衰に一致する (傾きと遅延のある 8 台) ──
    {
        const double h = 0.035, f = 6000.0, c = air.soundSpeed();
        CHECK_NEAR(c, 343.0, 1e-12);
        const std::vector<ArrayElement> els = buildLineArray(8, h, { 20, 1, 2, 3 }, 25.0, c);
        const AudienceLine l = line(600.0, 500.0, 1000.0, 0.0, 0.0);
        const AudienceLevels a = audienceLevels(els, h, l, air, f, kNone, 26, 1);
        const double alpha = air.absorption(f);
        const ArrayPattern p = beamPattern(els, f, c, h, -90.0, 90.0, 180001);
        std::vector<double> diff;
        for (std::size_t i = 0; i < a.db.size(); ++i) {
            const double x = a.x_m[i], d = std::sqrt(x * x + 360000.0), th = std::atan2(600.0, x) * 180.0 / kPi;
            diff.push_back(a.db[i] + 20.0 * std::log10(d) + alpha * d - p.db[std::size_t((th + 90.0) * 1000.0 + 0.5)]);
        }
        CHECK(*std::max_element(diff.begin(), diff.end()) - *std::min_element(diff.begin(), diff.end()) < 0.1);
        CHECK(a.maxDb - a.minDb > 6.0);      // 判定が自明でない (形が変わる範囲を見ている)
    }

    // ── 3) 長い線音源の近くは、距離が 2 倍で −3 dB (1 台なら −6 dB) ──
    {
        ArrayAir dry;
        const std::vector<ArrayElement> els = buildLineArray(400, 0.1, kNone, 0.0, 343.0);
        const AudienceLine l = line(20.0, 1.5, 6.0, 0.05, 0.05);       // 耳は 40 m の列の中央の高さ
        const AudienceLevels a = audienceLevels(els, 0.1, l, dry, 1000.0, kNone, 4, 48);
        CHECK_NEAR(a.db[1] - a.db[0], -3.01, 0.25);                    // 1.5 → 3 m
        CHECK_NEAR(a.db[3] - a.db[1], -3.01, 0.25);                    // 3 → 6 m
    }

    // ── 4) 狙う距離と空気吸収の補償 ──
    {
        const AudienceLine l = line(5.0, 5.0, 40.0, 1.0, 1.0);
        std::vector<ArrayElement> els(5);
        const double tilt[5] = { 0.0, 10.0, 30.0, 80.0, -20.0 };
        for (int k = 0; k < 5; ++k) els[std::size_t(k)].tiltDeg = tilt[k];
        const double far = std::sqrt(40.0 * 40.0 + 16.0);
        CHECK_NEAR(boxThrow(els, 0, l), far, 1e-9);                                 // 水平 = 奥の席まで
        CHECK_NEAR(boxThrow(els, 1, l), 4.0 / std::sin(10.0 * kPi / 180.0), 1e-9);
        CHECK_NEAR(boxThrow(els, 2, l), 4.0 / std::sin(30.0 * kPi / 180.0), 1e-9);
        CHECK_NEAR(boxThrow(els, 3, l), std::sqrt(41.0), 1e-9);                     // 手前すぎる
        CHECK_NEAR(boxThrow(els, 4, l), far, 1e-9);                                 // 上向き
        // 勾配のある客席: 10° 下向きの軸と、1 m から 6 m へ上がる線の交点を代入して確かめる
        const AudienceLine rake = line(9.0, 5.0, 40.0, 1.0, 6.0);
        const double r = boxThrow(els, 1, rake), x = r * std::cos(10.0 * kPi / 180.0);
        CHECK(x > 5.0 && x < 40.0);
        CHECK_NEAR(9.0 - r * std::sin(10.0 * kPi / 180.0), 1.0 + 5.0 * (x - 5.0) / 35.0, 1e-9);

        const std::vector<double> g = airCompensationDb(els, l, air, 8000.0);
        const double alpha = air::absorptionDbPerM(8000.0, 20.0, 50.0);
        CHECK(alpha > 0.07);
        CHECK_NEAR(g[3], 0.0, 1e-12);                                               // いちばん近い箱が基準
        CHECK_NEAR(g[0], alpha * (far - std::sqrt(41.0)), 1e-9);
        CHECK_NEAR(g[2], alpha * (8.0 - std::sqrt(41.0)), 1e-9);
    }

    double spread[2] = { 0.0, 0.0 };
    // ── 5) 傾きの設計: 最上段の軸が奥の席、最下段の軸が手前の席を通る ──
    for (int j = 0; j < 2; ++j) {
        const AudienceLine l = line(9.0, 6.0, 45.0, 1.2, 4.0);
        const std::vector<double> s = fitSplay(12, 0.35, l, j == 1);
        CHECK(s.size() == 12);
        if (s.size() != 12) continue;
        const std::vector<ArrayElement> els = buildLineArray(12, 0.35, s, 0.0, 343.0);
        CHECK_NEAR(off(els.front(), 9.0, 45.0, 4.0), 0.0, 1e-6);
        CHECK_NEAR(off(els.back(), 9.0, 6.0, 1.2), 0.0, 1e-6);
        for (int k = 2; k < 12; ++k)
            CHECK_NEAR(s[std::size_t(k)] / s[1], j ? double(k) : 1.0, 1e-9);        // J = 1:2:3…、等間隔 = 1
        // 水平に向けて積んだままより、いちばん小さい席が大きくなる
        const AudienceLevels a = audienceLevels(els, 0.35, l, air, 2000.0, kNone);
        const AudienceLevels flat = audienceLevels(buildLineArray(12, 0.35, kNone, 0.0, 343.0), 0.35, l, air, 2000.0, kNone);
        CHECK(a.minDb > flat.minDb + 6.0);
        spread[j] = a.spreadDb();
        // 曲げたアレイの遅延なしは、どの箱も同時に鳴る
        for (const ArrayElement &e : els) CHECK_NEAR(e.delay_s, 0.0, 0.0);
        // 奥と手前の差は帯域でほとんど変わらない (250 Hz〜4 kHz)
        for (double f = 250.0; f < 5000.0; f *= 2.0)
            CHECK_NEAR(audienceLevels(els, 0.35, l, air, f, kNone).farMinusNearDb(), a.farMinusNearDb(), 2.0);
    }
    CHECK(spread[1] < spread[0] - 1.5);          // J カーブは、遠い席へ多くの箱を向ける

    // ── 6) 向きの自動算出: 総当たりで、これより良い角度が無い ──
    for (int comp = 0; comp < 2; ++comp) {
        const AudienceLine l = line(7.0, 8.0, 35.0, 1.2, 1.2);
        const std::vector<ArrayElement> base = buildLineArray(6, 0.3, kNone, 0.0, 343.0);
        const auto score = [&](double deg) {
            const std::vector<ArrayElement> e = buildLineArray(6, 0.3, kNone, deg, 343.0);
            double sum = 0.0;
            for (double f = 250.0; f < 9000.0; f *= 2.0)
                sum += audienceLevels(e, 0.3, l, air, f, comp ? airCompensationDb(e, l, air, f) : kNone, 26, 12).minDb;
            return sum;
        };
        const double best = bestSteering(base, 0.3, l, air, comp == 1);
        CHECK(best > 3.0 && best < 30.0);              // 高い所から見下ろすので下向き
        double top = -1e9;
        for (int d = -30; d <= 30; ++d) top = std::max(top, score(double(d)));
        CHECK(score(best) >= top - 1e-6);
        CHECK(score(best) > score(0.0) + 5.0);
        CHECK(score(best) >= score(best + 0.1) - 1e-6 && score(best) >= score(best - 0.1) - 1e-6);
    }

    // ── 7) 使えない入力 ──
    {
        const std::vector<ArrayElement> els = buildLineArray(4, 0.35, kNone, 0.0, 343.0);
        const AudienceLine ok, back = line(8.0, 30.0, 5.0, 1.2, 1.2);
        CHECK(audienceLevels(els, 0.35, ok, air, 1000.0, kNone).valid);
        CHECK(!audienceLevels(els, 0.35, back, air, 1000.0, kNone).valid);
        CHECK(!audienceLevels(std::vector<ArrayElement>(), 0.35, ok, air, 1000.0, kNone).valid);
        CHECK(!audienceLevels(els, 0.35, ok, air, 0.0, kNone).valid);
        CHECK(!audienceLevels(els, 0.35, ok, air, 1000.0, std::vector<double>(3, 0.0)).valid);
        CHECK(fitSplay(4, 0.35, back, true).empty() && fitSplay(0, 0.35, ok, true).empty());
        CHECK(fitSplay(4, 0.35, line(1.0, 5.0, 30.0, 6.0, 1.0), true).empty());     // 手前の席の方が上にある
        CHECK_NEAR(bestSteering(els, 0.35, back, air, false), 0.0, 0.0);
    }

    return testutil::summary("test_array_coverage");
}
