// SeaSurface.cpp — 伝搬の計算に入れる海面の形
#include "SeaSurface.h"

#include <cmath>
#include <cstdint>
#include <random>

namespace ofd {
namespace acoustics {
namespace sea {

namespace {
const double kPi = 3.14159265358979323846;
const double kG = 9.80665;
const int kWaves = 256;

double peakFrequency(double height) { return 0.40 * std::sqrt(kG / height); }
} // namespace

double windSeaLength_m(double height)
{
    const double w = peakFrequency(height);
    return 2.0 * kPi * kG / (w * w);
}

bool valid(const State &s)
{
    return s.height_m > 0.0 && s.height_m <= 40.0 && s.swell_m >= 0.0 && s.swell_m <= 5000.0
        && s.shortest_m > 0.0 && s.shortest_m <= 1.0e5;
}

double Surface::at(double r) const
{
    double sum = 0.0;
    for (const Wave &w : waves) sum += w.amplitude_m * std::cos(w.k * r + w.phase);
    return sum;
}

Surface make(const State &s)
{
    Surface out;
    if (!valid(s)) return out;
    std::mt19937 random(s.seed);
    // 標準の分布は処理系で値が違うので、乱数はそのまま 0〜1 に直す
    const auto uniform = [&random] { return (double(random()) + 0.5) / 4294967296.0; };
    if (s.swell_m > 0.0) {
        out.waves.push_back(Wave{ 0.5 * s.height_m, 2.0 * kPi / s.swell_m, 2.0 * kPi * uniform() });
        out.sigma_m = 0.5 * s.height_m / std::sqrt(2.0);
        out.peakLength_m = s.swell_m;
        return out;
    }
    const double wp = peakFrequency(s.height_m), total = s.height_m / 4.0;
    const double wc2 = 2.0 * kPi * kG / s.shortest_m;              // 境の波長の ω²
    const double part = std::exp(-1.25 * std::pow(wp * wp / wc2, 2.0));
    out.sigma_m = total * std::sqrt(part);
    out.residual_m = total * std::sqrt(-std::expm1(-1.25 * std::pow(wp * wp / wc2, 2.0)));
    out.peakLength_m = windSeaLength_m(s.height_m);
    if (!(part > 1e-12)) { out.sigma_m = 0.0; return out; }
    // エネルギーを等分した区間から 1 つずつ波を選ぶ。どの波も同じ振幅になる
    const double amplitude = out.sigma_m * std::sqrt(2.0 / kWaves);
    for (int i = 0; i < kWaves; ++i) {
        const double fraction = part * (i + uniform()) / kWaves;   // 選んだ波より長い波の分
        const double w2 = wp * wp * std::sqrt(1.25 / -std::log(fraction));
        out.waves.push_back(Wave{ amplitude, w2 / kG, 2.0 * kPi * uniform() });
    }
    return out;
}

} // namespace sea
} // namespace acoustics
} // namespace ofd
