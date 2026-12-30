// test_sea_surface.cpp — 海面の形 (SeaSurface) と、その下の PE の解 (ParabolicEquation の surface)。
// 傾いた平らな面は鏡像の厳密解と、波打つ面は境界の積分方程式を直接解いた値と比べる。
#include "acoustics/core/ParabolicEquation.h"
#include "acoustics/core/SeaSurface.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace ofd::acoustics;

namespace {

const double kPi = 3.14159265358979323846;
typedef std::complex<double> cplx;

void state()
{
    CHECK_NEAR(sea::windSeaLength_m(2.0), 2.0 * kPi * 2.0 / 0.16, 1e-9);      // 2πg/ωp²、ωp² = 0.16 g/Hs
    sea::State s;
    s.height_m = 2.0;
    s.shortest_m = 40.0;
    const sea::Surface a = sea::make(s);
    // 境の波長より長い波の分は exp(−1.25 (ωp/ωc)⁴)、ωc² = 2πg/40
    const double part = std::exp(-1.25 * std::pow(0.16 / 2.0 * 40.0 / (2.0 * kPi), 2.0));
    CHECK_NEAR(a.sigma_m, 0.5 * std::sqrt(part), 1e-12);
    CHECK_NEAR(a.sigma_m * a.sigma_m + a.residual_m * a.residual_m, 0.25, 1e-12);
    double shortest = 1e9;
    for (const sea::Wave &w : a.waves) shortest = std::min(shortest, 2.0 * kPi / w.k);
    CHECK(shortest >= 40.0 && shortest < 45.0);
    // 長い距離で平均すると、分散は sigma²、平均は 0。波長ごとの分もスペクトルの積分になる
    double sum = 0.0, square = 0.0, longer = 0.0;
    const int n = 200000;
    for (int i = 0; i < n; ++i) { const double z = a.at(3.7 * i); sum += z; square += z * z; }
    CHECK_NEAR(sum / n, 0.0, 2e-3);
    CHECK_NEAR(std::sqrt(square / n) / a.sigma_m, 1.0, 0.02);
    for (const sea::Wave &w : a.waves)
        if (2.0 * kPi / w.k > 80.0) longer += 0.5 * w.amplitude_m * w.amplitude_m;
    CHECK_NEAR(longer / 0.25, std::exp(-1.25 * std::pow(0.16 / 2.0 * 80.0 / (2.0 * kPi), 2.0)), 0.01);
    // 番号が同じなら同じ海面、違えば別の海面
    CHECK(sea::make(s).at(123.0) == a.at(123.0));
    sea::State other = s;
    other.seed = 2;
    CHECK(std::fabs(sea::make(other).at(123.0) - a.at(123.0)) > 1e-3);
    // 全部が短い波なら形は無く、粗さだけが残る
    s.shortest_m = 5000.0;
    CHECK(sea::make(s).waves.empty() && std::fabs(sea::make(s).residual_m - 0.5) < 1e-12);
    // うねり: 山から谷までが波高
    s.swell_m = 120.0;
    const sea::Surface w = sea::make(s);
    double lo = 0.0, hi = 0.0;
    for (int i = 0; i < 1200; ++i) { lo = std::min(lo, w.at(0.1 * i)); hi = std::max(hi, w.at(0.1 * i)); }
    CHECK_NEAR(hi - lo, 2.0, 1e-4);
    CHECK_NEAR(w.at(30.0), w.at(150.0), 1e-9);
    CHECK(w.residual_m == 0.0 && std::fabs(w.sigma_m - 1.0 / std::sqrt(2.0)) < 1e-12);
    s.height_m = 0.0;
    CHECK(!sea::valid(s) && sea::make(s).waves.empty());
}

pe::Input openWater(double f, double source)
{
    pe::Input in;
    in.freq_Hz = f;
    in.sourceDepth_m = source;
    in.maxAngle_deg = 60.0;
    in.speed = { { 0.0, 1500.0 }, { 100.0, 1500.0 } };
    in.bottom = { { 0.0, 200.0 } };                // 水と同じ媒質の「海底」。反射しない
    in.bottomSpeed = 1500.0;
    in.bottomDensity = 1.0;
    in.bottomAttenuation = 0.0;
    return in;
}

double tilted(double slope, double quality)
{
    pe::Input in = openWater(300.0, 40.0);
    in.quality = quality;
    for (int i = 0; i <= 200; ++i) in.surface.push_back({ 5.0 * i, slope * (5.0 * i - 300.0) });
    for (int i = 1; i <= 24; ++i) in.depths.push_back(5.0 * i);
    for (int i = 0; i <= 12; ++i) in.ranges.push_back(300.0 + 50.0 * i);
    const pe::Result r = pe::solve(in);
    CHECK(r.valid);
    if (!r.valid) return 1.0;
    // 面についての音源の鏡像
    const double k = 2.0 * kPi * 300.0 / 1500.0, a = std::atan(slope), d = (40.0 + slope * 300.0) * std::cos(a);
    double error = 0.0, size = 0.0;
    for (std::size_t i = 0; i < in.depths.size(); ++i)
        for (std::size_t j = 0; j < in.ranges.size(); ++j) {
            const double x = in.ranges[j], z = in.depths[i];
            const cplx p = r.pressure[i * in.ranges.size() + j];
            if (z < slope * (x - 300.0) - 0.5) CHECK(p == cplx(0.0));          // 海面の上
            if (z < slope * (x - 300.0) + 3.0) continue;
            const double r1 = std::hypot(x, z - 40.0), r2 = std::hypot(x - 2.0 * d * std::sin(a), z - 40.0 + 2.0 * d * std::cos(a));
            const cplx want = std::exp(cplx(0.0, k * r1)) / r1 - std::exp(cplx(0.0, k * r2)) / r2;
            error += std::norm(p - want);
            size += std::norm(want);
        }
    return std::sqrt(error / size);
}

void tilt()
{
    // 平らな海面でも、初期場の角度を 60° で打ち切った分の 1.5 % が残る
    const double flat = tilted(0.0, 1.0), up = tilted(-0.05, 1.0), down = tilted(0.05, 1.0);
    const double rough = tilted(0.1, 1.0), fine = tilted(0.1, 2.0);
    std::printf("  tilt: flat %.4f, -5%% %.4f, +5%% %.4f, +10%% %.4f -> %.4f\n", flat, up, down, rough, fine);
    CHECK(flat < 0.017 && up < 0.017 && down < 0.02);
    CHECK(rough < 0.04 && fine < 0.03);
}

// 一定の深さに下げた海面。格子の目の途中に来ても、平らな問題を全体でずらしたものと同じになる
void offset()
{
    pe::Input flat = openWater(300.0, 40.0);
    for (int i = 1; i <= 24; ++i) flat.depths.push_back(5.0 * i);
    for (int i = 1; i <= 10; ++i) flat.ranges.push_back(80.0 * i);
    const pe::Result want = pe::solve(flat);
    CHECK(want.valid);
    double worst = 0.0;
    for (int n = 0; n < 9; ++n) {
        pe::Input in = flat;
        const double h = 2.0 + 0.0137 + n * want.grid.dz / 9.0;
        in.sourceDepth_m += h;
        in.bottom[0].second += h;
        for (double &d : in.depths) d += h;
        in.surface = { { 0.0, h }, { 1000.0, h } };
        const pe::Result r = pe::solve(in);
        CHECK(r.valid);
        double error = 0.0, size = 0.0;
        for (std::size_t i = 0; r.valid && i < r.pressure.size(); ++i) {
            error += std::norm(cplx(r.pressure[i]) - cplx(want.pressure[i]));
            size += std::norm(cplx(want.pressure[i]));
        }
        worst = std::max(worst, std::sqrt(error / size));
    }
    std::printf("  offset: %.6f\n", worst);
    CHECK(worst < 0.0075);         // 0.0047 は、海底と吸収層が格子の目とずれる分
    // 平均より高い海面: 全体を下げた平らな問題そのものになる
    pe::Input high = flat, same = flat;
    high.speed = { { -3.0, 1510.0 }, { 20.0, 1480.0 }, { 100.0, 1500.0 } };
    high.surface = { { 0.0, -3.0 }, { 1000.0, -3.0 } };
    same.speed = { { 0.0, 1510.0 }, { 23.0, 1480.0 }, { 103.0, 1500.0 } };
    same.sourceDepth_m += 3.0;
    same.bottom[0].second += 3.0;
    for (double &d : same.depths) d += 3.0;
    const pe::Result a = pe::solve(high), b = pe::solve(same);
    CHECK(a.valid && b.valid && a.pressure.size() == b.pressure.size() && a.grid.dz == b.grid.dz);
    double apart = 0.0;
    for (std::size_t i = 0; a.valid && b.valid && i < a.pressure.size(); ++i)
        apart = std::max(apart, double(std::abs(a.pressure[i] - b.pressure[i]) / std::abs(b.pressure[i])));
    CHECK(apart < 1e-4);
}

// H0⁽¹⁾(x) = (4/π) e^{ix} ∫₀^∞ e^{−x v²}/√(2i − v²) dv (台形則が指数関数的に収束する)
cplx hankel0(double x)
{
    const double h = std::min(0.12, 0.5 / std::sqrt(x));       // 遠くでは山が細いので刻みも細かく
    cplx sum = 0.5 / std::sqrt(cplx(0.0, 2.0));
    for (int i = 1; i * i * h * h * x < 36.0; ++i) sum += std::exp(-x * i * i * h * h) / std::sqrt(cplx(-i * i * h * h, 2.0));
    return 4.0 / kPi * h * std::exp(cplx(0.0, x)) * sum;
}

// 線音源と、圧力 0 の波打つ面。面の上の未知の強さ q を ∫G q ds = −G(音源) から解く
double againstIntegralEquation(const sea::Surface &shape, double *flatError)
{
    // 面は有限なので、両端を水から離れる向きに曲げて、端に音が当たらないようにする
    const auto height = [&shape](double r) {
        const double past = std::max(0.0, std::max(-60.0 - r, r - 560.0));
        return shape.at(r) + past * past / 200.0;
    };
    const double f = 150.0, k = 2.0 * kPi * f / 1500.0, zs = 30.0;
    CHECK(std::abs(hankel0(1.0) - cplx(0.765197686557967, 0.088256964215677)) < 1e-9);
    CHECK(std::abs(hankel0(50.0) - cplx(0.055812327669252, -0.098064995470770)) < 1e-9);
    const double from = -250.0, step = 1.0;
    const int n = 1000;
    std::vector<double> x(n), z(n), ds(n);
    for (int i = 0; i < n; ++i) {
        x[i] = from + step * (i + 0.5);
        z[i] = -height(x[i]);
        ds[i] = std::hypot(step, height(x[i] + 0.5 * step) - height(x[i] - 0.5 * step));
    }
    std::vector<cplx> a(std::size_t(n) * n), q(n);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) {
            const cplx g = cplx(0.0, 0.25) * hankel0(k * std::hypot(x[i] - x[j], z[i] - z[j]));
            a[std::size_t(i) * n + j] = g * ds[j];
            a[std::size_t(j) * n + i] = g * ds[i];
        }
        a[std::size_t(i) * n + i] = cplx(0.0, 0.25) * ds[i]                    // 自分自身の分は対数の積分
            * cplx(1.0, 2.0 / kPi * (std::log(0.25 * k * ds[i]) + 0.57721566490153286 - 1.0));
        q[i] = -cplx(0.0, 0.25) * hankel0(k * std::hypot(x[i], z[i] - zs));
    }
    for (int i = 0; i < n; ++i) {                  // 対角が大きいので、入れ替えなしの消去でよい
        const cplx d = 1.0 / a[std::size_t(i) * n + i];
        for (int r = i + 1; r < n; ++r) {
            const cplx w = a[std::size_t(r) * n + i] * d;
            const cplx *top = &a[std::size_t(i) * n];
            cplx *row = &a[std::size_t(r) * n];
            for (int c = i; c < n; ++c)
                row[c] -= cplx(w.real() * top[c].real() - w.imag() * top[c].imag(), w.real() * top[c].imag() + w.imag() * top[c].real());
            q[r] -= w * q[i];
        }
    }
    for (int i = n - 1; i >= 0; --i) {
        for (int c = i + 1; c < n; ++c) q[i] -= a[std::size_t(i) * n + c] * q[c];
        q[i] /= a[std::size_t(i) * n + i];
    }
    pe::Input in = openWater(f, zs);
    in.bottom[0].second = 400.0;
    in.pattern = [](double deg) { return 1.0 / std::sqrt(std::cos(deg * kPi / 180.0)); };     // 線音源の角度の重み
    for (int i = 0; i <= 240; ++i) in.surface.push_back({ 2.5 * i, -shape.at(2.5 * i) });
    for (int i = 1; i <= 12; ++i) in.depths.push_back(6.0 * i);
    for (int i = 0; i <= 10; ++i) in.ranges.push_back(200.0 + 25.0 * i);
    const pe::Result r = pe::solve(in);
    pe::Input level = in;
    for (auto &s : level.surface) s.second = 0.0;
    const pe::Result flat = pe::solve(level);
    CHECK(r.valid && flat.valid);
    if (!r.valid || !flat.valid) return 1.0;
    const cplx line = cplx(0.0, -4.0) * std::sqrt(0.5 * kPi * k) * std::exp(cplx(0.0, 0.25 * kPi));
    double error = 0.0, other = 0.0, size = 0.0;
    for (std::size_t i = 0; i < in.depths.size(); ++i)
        for (std::size_t j = 0; j < in.ranges.size(); ++j) {
            const double px = in.ranges[j], pz = in.depths[i];
            cplx want = cplx(0.0, 0.25) * hankel0(k * std::hypot(px, pz - zs));
            for (int m = 0; m < n; ++m) want += cplx(0.0, 0.25) * hankel0(k * std::hypot(px - x[m], pz - z[m])) * q[m] * ds[m];
            want *= line / std::sqrt(px);
            const std::size_t at = i * in.ranges.size() + j;
            error += std::norm(cplx(r.pressure[at]) - want);
            other += std::norm(cplx(flat.pressure[at]) - want);
            size += std::norm(want);
        }
    *flatError = std::sqrt(other / size);
    return std::sqrt(error / size);
}

void waves()
{
    sea::State s;
    double flat = 0.0;
    s.height_m = 1e-6;
    s.swell_m = 90.0;
    const double calm = againstIntegralEquation(sea::make(s), &flat);
    std::printf("  calm: %.4f\n", calm);
    CHECK(calm < 0.01);
    s.height_m = 5.0;
    const double swell = againstIntegralEquation(sea::make(s), &flat);
    std::printf("  swell: %.4f (a flat surface would be off by %.2f)\n", swell, flat);
    CHECK(swell < 0.04 && flat > 0.35);
    s.height_m = 4.0;
    s.swell_m = 0.0;
    s.shortest_m = 25.0;
    s.seed = 7;
    const double wind = againstIntegralEquation(sea::make(s), &flat);
    std::printf("  wind sea: %.4f (flat %.2f)\n", wind, flat);
    CHECK(wind < 0.015 && flat > 0.14);
}

// 受波点を細かく並べると距離の 1 刻みが短くなる。係数が崩れると、刻みごとに解が膨らむ
void shortSteps()
{
    for (double sigma = 0.004; sigma < 40.0; sigma *= 1.17) {
        const std::vector<pe::Term> a = pe::stableTerms(sigma);
        double grow = 0.0, error = 0.0;
        for (double x = 0.0; x < 3.0e5; x = x < 9.0 ? x + 0.0013 : x * 1.013) grow = std::max(grow, std::abs(pe::propagator(a, -x)));
        for (double x = 0.0; x < 0.5; x += 0.01)
            error = std::max(error, std::abs(pe::propagator(a, -x) - std::exp(cplx(0.0, sigma * (std::sqrt(1.0 - x) - 1.0)))));
        CHECK(grow < 1.0 + 1e-5);
        CHECK(sigma > 3.0 || error < 1e-5);
    }
    pe::Input in = openWater(50.0, 20.0);
    in.bottom = { { 0.0, 100.0 }, { 1000.0, 60.0 } };
    in.bottomSpeed = 1650.0;
    in.bottomDensity = 1.9;
    in.depths = { 15.0, 30.0, 45.0 };
    std::vector<cplx> last[2];
    for (int n = 0; n < 2; ++n) {
        in.ranges.clear();
        for (int i = 1; i <= (n ? 1000 : 50); ++i) in.ranges.push_back(1000.0 * i / (n ? 1000 : 50));
        const pe::Result r = pe::solve(in);
        CHECK(r.valid);
        for (std::size_t i = 0; r.valid && i < 3; ++i) last[n].push_back(r.pressure[(i + 1) * in.ranges.size() - 1]);
    }
    for (std::size_t i = 0; i < last[0].size(); ++i) CHECK(std::abs(last[0][i] - last[1][i]) < 0.03 * std::abs(last[0][0]));
}

void rejected()
{
    pe::Input in = openWater(100.0, 5.0);
    in.depths = { 10.0 };
    in.ranges = { 100.0 };
    CHECK(pe::valid(in));
    in.surface = { { 0.0, 1.0 }, { 100.0, -1.0 } };
    CHECK(pe::valid(in));
    in.surface[0].second = 6.0;                    // 音源が海面の上に出る
    CHECK(!pe::valid(in));
    in.surface = { { 0.0, 1.0 }, { 100.0, 201.0 } };                          // 海底より深い谷
    CHECK(!pe::valid(in));
    in.surface = { { 100.0, 1.0 }, { 100.0, 0.0 } };
    CHECK(!pe::valid(in));
}

} // namespace

int main()
{
    state();
    tilt();
    offset();
    waves();
    shortSteps();
    rejected();
    return testutil::summary("sea_surface");
}
