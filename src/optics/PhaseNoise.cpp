// PhaseNoise.cpp
#include "PhaseNoise.h"

#include <cmath>
#include <limits>

namespace ofd {
namespace optics {

// MSVC は <cmath> だけでは円周率のマクロを定義しない (_USE_MATH_DEFINES が
// 要る)。Qt を include しない optics/ のソースは自前の定数を置く流儀
// (PhotonicCircuit.cpp も同じ) — Windows CI で実際に踏んだ。
namespace { const double kPi = 3.14159265358979323846; }

double phaseVariance(double linewidth_Hz, double delay_s)
{
    if (!(linewidth_Hz > 0.0) || !(delay_s > 0.0)) return 0.0;
    // Wiener 過程 (白色周波数雑音の積分) の厳密解
    return 2.0 * kPi * linewidth_Hz * delay_s;
}

double visibility(double linewidth_Hz, double delay_s)
{
    // V = e^{−σ²/2} = e^{−π·Δν·τ}
    return std::exp(-0.5 * phaseVariance(linewidth_Hz, delay_s));
}

PhaseNoiseResult analyse(const PhaseNoiseInput &in)
{
    PhaseNoiseResult r;
    if (!in.valid()) return r;
    r.valid = true;

    const double s2 = phaseVariance(in.linewidth_Hz, in.delay_s);
    r.phaseVariance = s2;
    r.phaseRms_rad = std::sqrt(s2);
    r.coherenceTime_s = (in.linewidth_Hz > 0.0)
                            ? 1.0 / (kPi * in.linewidth_Hz)
                            : std::numeric_limits<double>::infinity();
    r.visibility = std::exp(-0.5 * s2);

    // P = (P₀/2)(1 + cos(φ₀ + Δφ))、Δφ ~ N(0, σ²)
    //   ⟨cos(φ₀+Δφ)⟩  = cos φ₀ · e^{−σ²/2}
    //   ⟨cos²(φ₀+Δφ)⟩ = 1/2 + (1/2)·cos 2φ₀ · e^{−2σ²}
    // (⟨sin Δφ⟩ = 0、正規分布の特性関数から。どちらも厳密)
    const double half = 0.5 * in.power_W;
    const double c1 = std::cos(in.bias_rad);
    const double c2 = std::cos(2.0 * in.bias_rad);
    const double mean = c1 * std::exp(-0.5 * s2);
    const double meanSq = 0.5 + 0.5 * c2 * std::exp(-2.0 * s2);
    double var = meanSq - mean * mean;
    if (var < 0.0) var = 0.0;          // 丸めで僅かに負になることがある

    r.meanPower_W = half * (1.0 + mean);
    r.rmsPower_W = half * std::sqrt(var);
    r.relativeIntensityNoise =
        (r.meanPower_W > 0.0) ? r.rmsPower_W / r.meanPower_W : 0.0;
    r.rin_dB = (r.relativeIntensityNoise > 0.0)
                   ? 20.0 * std::log10(r.relativeIntensityNoise)
                   : -std::numeric_limits<double>::infinity();
    return r;
}

double phaseDifferencePsd(double f, double linewidth_Hz, double corner_Hz,
                          double delay_s)
{
    if (!(f > 0.0) || !(linewidth_Hz >= 0.0) || !(corner_Hz >= 0.0)
        || !(delay_s >= 0.0))
        return 0.0;
    const double s = std::sin(kPi * f * delay_s) / f;
    return 4.0 * s * s * linewidth_Hz / kPi * (1.0 + corner_Hz / f);
}

double phaseVarianceInBand(double f1, double f2, double linewidth_Hz,
                           double corner_Hz, double delay_s)
{
    if (!(f1 > 0.0) || !(f2 > f1) || !std::isfinite(f2)
        || !(linewidth_Hz >= 0.0) || !(corner_Hz >= 0.0) || !(delay_s >= 0.0))
        return -1.0;
    if (delay_s == 0.0 || linewidth_Hz == 0.0) return 0.0;

    // 5 点 Gauss-Legendre を区間ごとに。x = f の対数で等分する区間と、
    // sin² の周期 1/τ で刻む区間に分ける
    static const double kX[5] = { 0.0, 0.5384693101056831, -0.5384693101056831,
                                  0.9061798459386640, -0.9061798459386640 };
    static const double kW[5] = { 0.5688888888888889, 0.4786286704993665,
                                  0.4786286704993665, 0.2369268850561891,
                                  0.2369268850561891 };
    const auto panel = [&](double a, double b) {
        double sum = 0.0;
        for (int i = 0; i < 5; ++i)
            sum += kW[i] * phaseDifferencePsd(0.5 * (a + b) + 0.5 * (b - a) * kX[i],
                                              linewidth_Hz, corner_Hz, delay_s);
        return 0.5 * (b - a) * sum;
    };
    const double period = 1.0 / delay_s;
    double sum = 0.0, a = f1;
    const double slowEnd = std::fmin(f2, 0.25 * period);   // sin² がまだ単調
    while (a < slowEnd) {
        const double b = std::fmin(1.25 * a, slowEnd);
        sum += panel(a, b);
        a = b;
    }
    const double fastEnd = std::fmin(f2, a + 2000.0 * period);
    while (a < fastEnd) {
        const double b = std::fmin(a + 0.125 * period, fastEnd);
        if (!(b > a)) break;
        sum += panel(a, b);
        a = b;
    }
    // その先は sin² を平均の 1/2 で置く (残りは全体の 1e-4 以下、
    // 置き換えの誤差はさらに 1 桁以上小さい)
    if (f2 > a)
        sum += 2.0 * linewidth_Hz / kPi
               * ((1.0 / a - 1.0 / f2)
                  + 0.5 * corner_Hz * (1.0 / (a * a) - 1.0 / (f2 * f2)));
    return sum;
}

} // namespace optics
} // namespace ofd
