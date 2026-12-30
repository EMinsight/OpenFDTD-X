// AirAbsorption.cpp — 詳細は AirAbsorption.h
#include "AirAbsorption.h"

#include <cmath>

namespace ofd {
namespace acoustics {
namespace air {

namespace {
bool isPositive(double v) { return v == v && v > 0.0 && v < 1e300; }
} // namespace

double absorptionDbPerM(double freqHz, double tempC, double humidityPct,
                        double pressureKPa)
{
    if (!isPositive(freqHz) || !isPositive(pressureKPa)) return 0.0;
    if (!(humidityPct >= 0.0) || !(humidityPct <= 100.0)) return 0.0;
    const double T = tempC + 273.15;
    if (!isPositive(T)) return 0.0;

    const double T0  = 293.15;     // 基準温度 [K]
    const double T01 = 273.16;     // 水の三重点 [K]
    const double p   = pressureKPa / 101.325;   // 基準気圧との比
    const double tr  = T / T0;

    // 水蒸気のモル濃度 h [%]
    const double psat = std::pow(10.0,
        -6.8346 * std::pow(T01 / T, 1.261) + 4.6151);
    const double h = humidityPct * psat / p;

    // 酸素・窒素の緩和周波数 [Hz]
    const double frO = p * (24.0 + 4.04e4 * h * (0.02 + h) / (0.391 + h));
    const double frN = p * std::pow(tr, -0.5)
        * (9.0 + 280.0 * h
                 * std::exp(-4.170 * (std::pow(tr, -1.0 / 3.0) - 1.0)));

    const double f2 = freqHz * freqHz;
    const double relax = std::pow(tr, -2.5)
        * (0.01275 * std::exp(-2239.1 / T) / (frO + f2 / frO)
           + 0.1068 * std::exp(-3352.0 / T) / (frN + f2 / frN));
    return 8.686 * f2 * (1.84e-11 / p * std::sqrt(tr) + relax);
}

} // namespace air
} // namespace acoustics
} // namespace ofd
