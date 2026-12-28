// ConductedEmission.cpp — ConductedEmission.h の実装
#include "ConductedEmission.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace em {

namespace {
const double kPi = 3.14159265358979323846;
typedef std::complex<double> Cplx;

ClockSource wave(const ConverterNoise &s, double swing)
{
    ClockSource c;
    c.freq_Hz = s.freq_Hz;
    c.current_A = swing;
    c.rise_s = s.rise_s;
    c.duty = s.duty;
    return c;
}
} // namespace

bool ConverterNoise::valid() const
{
    for (double v : { current_A, voltage_V, strayC_F, esr_ohm, esl_H, ldm_H, lcm_H, cy_F })
        if (!std::isfinite(v) || v < 0.0) return false;
    return freq_Hz >= 10e3 && cx_F > 0.0 && std::isfinite(cx_F) && wave(*this, 1.0).valid();
}

Cplx amnImpedance(double freq_Hz)
{
    const Cplx zl(0.0, 2.0 * kPi * freq_Hz * 50e-6);
    return 50.0 * zl / (50.0 + zl);
}

std::vector<ConductedLevel> conductedEmission(const ConverterNoise &s, double fMin_Hz)
{
    std::vector<ConductedLevel> out;
    if (!s.valid() || !(fMin_Hz > 0.0)) return out;
    const double rms = std::sqrt(0.5) * 1e6;
    const int last = static_cast<int>(std::floor(30e6 / s.freq_Hz * (1.0 + 1e-12)));
    for (int n = std::max(1, static_cast<int>(std::ceil(fMin_Hz / s.freq_Hz * (1.0 - 1e-12)))); n <= last; ++n) {
        const Cplx jw(0.0, 2.0 * kPi * n * s.freq_Hz);
        const Cplx zl = amnImpedance(n * s.freq_Hz);
        ConductedLevel r;
        r.n = n;
        r.freq_Hz = n * s.freq_Hz;

        // ノーマル: 電流源 → (Cx ∥ Y コンデンサ 2 個の直列) → Ldm → AMN 2 個の直列
        const Cplx yShunt = 1.0 / (s.esr_ohm + jw * s.esl_H + 1.0 / (jw * s.cx_F)) + 0.5 * jw * s.cy_F;
        const Cplx zLoop = jw * s.ldm_H + 2.0 * zl;
        const Cplx iDm = clockHarmonic(wave(s, s.current_A), n) / (1.0 + yShunt * zLoop);
        r.dm_uV = std::abs(iDm * zl) * rms;

        // コモン: 電圧源 → Cp → (Y コンデンサ 2 個の並列) → Lcm (+ Ldm の 1/4) → AMN 2 個の並列
        const Cplx zCm = jw * (s.lcm_H + 0.25 * s.ldm_H) + 0.5 * zl;
        const Cplx iCp = jw * s.strayC_F * clockHarmonic(wave(s, s.voltage_V), n);
        const Cplx iCm = iCp / (1.0 + zCm * jw * (s.strayC_F + 2.0 * s.cy_F));
        r.cm_uV = std::abs(iCm * 0.5 * zl) * rms;
        r.cmCurrent_uA = std::abs(iCm) * rms;
        r.total_uV = r.dm_uV + r.cm_uV;
        out.push_back(r);
    }
    return out;
}

bool conductedLimits(emc::EmClass c, double f, double *qp, double *av)
{
    if (!(f >= 0.15 && f <= 30.0)) return false;
    if (c == emc::EmClass::A) {
        *qp = f < 0.5 ? 79.0 : 73.0;
        *av = f < 0.5 ? 66.0 : 60.0;
        return true;
    }
    // 0.15〜0.5 MHz は周波数の対数に対して 66 → 56 と直線で下がる
    *qp = f < 0.5 ? 66.0 - 10.0 * std::log(f / 0.15) / std::log(0.5 / 0.15) : f <= 5.0 ? 56.0 : 60.0;
    *av = *qp - 10.0;
    return true;
}

} // namespace em
} // namespace ofd
