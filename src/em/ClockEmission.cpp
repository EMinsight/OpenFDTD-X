// ClockEmission.cpp — ClockEmission.h の実装
#include "ClockEmission.h"

#include <algorithm>
#include <cmath>

#include "EmcStandards.h"

namespace ofd {
namespace em {

namespace {
const double kPi = 3.14159265358979323846;
// η₀/(2π) [Ω]。教科書の「60」
const double kSixty = emc::kZ0 / (2.0 * kPi);

double sinc(double x)
{
    const double a = kPi * x;
    return std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
}

bool positive(double v) { return std::isfinite(v) && v > 0.0; }
} // namespace

bool ClockSource::valid() const
{
    if (!positive(freq_Hz) || !positive(current_A) || !std::isfinite(rise_s) || rise_s < 0.0
        || !(duty > 0.0 && duty < 1.0)) return false;
    return rise_s * freq_Hz <= std::min(duty, 1.0 - duty) + 1e-12;
}

double clockHarmonic(const ClockSource &c, int n)
{
    if (n < 1 || !c.valid()) return 0.0;
    return 2.0 * c.current_A * c.duty
         * std::fabs(sinc(n * c.duty) * sinc(n * c.rise_s * c.freq_Hz));
}

double wireRadiationFactor(double length_m, double lambda_m)
{
    if (!positive(length_m) || !positive(lambda_m)) return 0.0;
    const double h = kPi * length_m / lambda_m;      // kL/2
    double peak = 1.0;
    if (h > 0.5 * kPi) {
        // 向きの刻みは、ローブの幅 (≈ 1/h) より十分に細かく取る
        const int steps = static_cast<int>(std::min(2.0e4, 200.0 + 40.0 * h));
        peak = 0.0;
        for (int i = 1; i <= steps; ++i) {
            const double th = 0.5 * kPi * i / steps;
            peak = std::max(peak, std::fabs(std::cos(h * std::cos(th)) - std::cos(h))
                                      / std::sin(th));
        }
    }
    return h <= 0.5 * kPi ? std::min(h, peak) : peak;
}

std::vector<HarmonicLevel> clockEmission(const ClockEmissionSetup &s, int count)
{
    std::vector<HarmonicLevel> out;
    if (!s.clock.valid() || !positive(s.distance_m) || count < 1) return out;
    if (s.board && (!positive(s.traceLength_m) || !positive(s.traceGap_m)
                    || (s.enclosure && (!positive(s.slitLength_m) || s.slitCount < 1)))) return out;
    if (s.cable && (!positive(s.cableLength_m) || !positive(s.cableCurrent_A))) return out;
    const double first = clockHarmonic(s.clock, 1);
    const double toField = kSixty / s.distance_m / std::sqrt(2.0) * 1e6;   // 波高値 A → 実効値 μV/m
    for (int n = 1; n <= count; ++n) {
        HarmonicLevel h;
        h.n = n;
        h.freq_Hz = n * s.clock.freq_Hz;
        const double lambda = emc::kC0 / h.freq_Hz;
        const double current = clockHarmonic(s.clock, n);
        if (s.board) {
            const double half = kPi * s.traceGap_m / lambda;
            h.board_uVm = toField * current * wireRadiationFactor(s.traceLength_m, lambda)
                        * (half < 0.5 * kPi ? 2.0 * std::sin(half) : 2.0);
            if (s.enclosure)
                h.board_uVm *= std::pow(10.0, -emc::apertureSE_dB(h.freq_Hz, s.slitLength_m,
                                                                  s.slitCount) / 20.0);
        }
        if (s.cable && first > 0.0)
            h.cable_uVm = toField * s.cableCurrent_A * current / first
                        * wireRadiationFactor(s.cableLength_m, lambda);
        h.total_uVm = h.board_uVm + h.cable_uVm;
        out.push_back(h);
    }
    return out;
}

} // namespace em
} // namespace ofd
