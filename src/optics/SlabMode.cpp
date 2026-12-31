// SlabMode.cpp
#include "SlabMode.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace optics {

namespace {

const double kPi = std::acos(-1.0);

bool usable(const Slab &s, double lambda)
{
    for (double v : { s.nCore, s.nTop, s.nBottom, s.thickness, lambda })
        if (!(v > 0.0) || !std::isfinite(v)) return false;
    return s.nCore > std::max(s.nTop, s.nBottom);
}

// 芯を横切る位相から、両側の境界での位相の戻りを引いたもの。n について単調に減り、
// order·π になる n が order 番目のモード
double phase(const Slab &s, double lambda, bool te, double n)
{
    const double k0 = 2.0 * kPi / lambda;
    const double kappa = std::sqrt(std::max(0.0, s.nCore * s.nCore - n * n));
    const auto back = [&](double clad) {
        const double gamma = std::sqrt(std::max(0.0, n * n - clad * clad));
        const double weight = te ? 1.0 : (s.nCore * s.nCore) / (clad * clad);
        return std::atan2(weight * gamma, kappa);
    };
    return kappa * k0 * s.thickness - back(s.nTop) - back(s.nBottom);
}

} // namespace

int slabModeCount(const Slab &s, double lambda, bool te)
{
    if (!usable(s, lambda)) return 0;
    const double most = phase(s, lambda, te, std::max(s.nTop, s.nBottom));
    return most > 0.0 ? int(std::ceil(most / kPi)) : 0;
}

double slabIndex(const Slab &s, double lambda, bool te, int order)
{
    if (order < 0 || order >= slabModeCount(s, lambda, te)) return 0.0;
    double lo = std::max(s.nTop, s.nBottom), hi = s.nCore;
    for (int i = 0; i < 100; ++i) {
        const double mid = 0.5 * (lo + hi);
        (phase(s, lambda, te, mid) > order * kPi ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

} // namespace optics
} // namespace ofd
