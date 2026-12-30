// RoadTraffic.cpp — 詳細は RoadTraffic.h
#include "RoadTraffic.h"

#include <cmath>

namespace ofd {
namespace acoustics {
namespace road {

namespace {
bool isPositive(double v) { return v == v && v > 0.0 && v < 1e300; }
} // namespace

Source roadSource(const Traffic &t)
{
    Source s;
    if (!isPositive(t.perHour) || !isPositive(t.speedKmh)
        || !(t.heavyPct >= 0.0) || !(t.heavyPct <= 100.0)
        || !std::isfinite(t.correctionDb))
        return s;
    const double share[2] = { 1.0 - t.heavyPct / 100.0, t.heavyPct / 100.0 };
    const Coefficients *const c[2] = { &t.light, &t.heavy };
    double lw[2] = { 0.0, 0.0 };
    double sum = 0.0;
    for (int i = 0; i < 2; ++i) {
        if (!(share[i] > 0.0)) continue;
        if (!c[i]->has) return s;
        lw[i] = c[i]->a + c[i]->b * std::log10(t.speedKmh) + t.correctionDb;
        sum += share[i] * std::pow(10.0, lw[i] / 10.0);
    }
    const double vehPerM = t.perHour / 3600.0 / (t.speedKmh / 3.6);   // 1 m あたりの台数
    if (!isPositive(sum * vehPerM)) return s;
    s.valid = true;
    s.lightDb = lw[0];
    s.heavyDb = lw[1];
    s.linePowerDb = 10.0 * std::log10(sum * vehPerM);
    s.levelAt1mDb = s.linePowerDb - 10.0 * std::log10(2.0);
    return s;
}

double perHour(double perDay, double dayPct, bool night)
{
    if (!isPositive(perDay) || !(dayPct >= 0.0) || !(dayPct <= 100.0)) return 0.0;
    return night ? perDay * (1.0 - dayPct / 100.0) / 8.0 : perDay * dayPct / 100.0 / 16.0;
}

} // namespace road
} // namespace acoustics
} // namespace ofd
