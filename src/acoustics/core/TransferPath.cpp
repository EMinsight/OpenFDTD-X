// TransferPath.cpp — 経路ごとの寄与。
#include "TransferPath.h"

#include <cmath>

namespace ofd {
namespace acoustics {
namespace tpa {

Result split(const std::vector<std::vector<std::complex<double>>> &pressure, std::size_t first, std::size_t last,
             const std::vector<double> &weight)
{
    Result r;
    if (pressure.empty() || first >= last || (!weight.empty() && weight.size() < last)) return r;
    for (const auto &path : pressure)
        if (path.size() < last) return r;
    r.parts.resize(pressure.size());
    for (std::size_t line = first; line < last; ++line) {
        const double w = weight.empty() ? 1.0 : weight[line];
        std::complex<double> all(0.0, 0.0);
        for (const auto &path : pressure) all += path[line];
        r.total_Pa2 += w * std::norm(all);
        for (std::size_t i = 0; i < pressure.size(); ++i) {
            const std::complex<double> own = pressure[i][line];
            r.parts[i].own_Pa2 += w * std::norm(own);
            r.parts[i].share += w * (own * std::conj(all)).real();
            r.parts[i].without_Pa2 += w * std::norm(all - own);
        }
    }
    for (Part &p : r.parts) {                        // 1 つでも有限でなければ、合成も使えない
        if (!std::isfinite(p.own_Pa2) || !std::isfinite(p.without_Pa2)) return Result();
        p.share = r.total_Pa2 > 0.0 ? p.share / r.total_Pa2 : 0.0;
    }
    r.valid = true;
    return r;
}

double aWeight(double f)
{
    const auto gain = [](double at) {                // IEC 61672-1 の A 特性の極
        const double s = at * at;
        return 12194.217 * 12194.217 * s * s
               / ((s + 20.598997 * 20.598997) * std::sqrt((s + 107.65265 * 107.65265) * (s + 737.86223 * 737.86223))
                  * (s + 12194.217 * 12194.217));
    };
    const double g = gain(f) / gain(1000.0);
    return g * g;
}

} // namespace tpa
} // namespace acoustics
} // namespace ofd
