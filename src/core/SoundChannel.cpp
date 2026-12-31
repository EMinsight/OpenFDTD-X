// SoundChannel.cpp
#include "SoundChannel.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace channel {

namespace {
double speedAt(const std::vector<Sample> &p, double z)
{
    if (z <= p.front().depth_m) return p.front().c_mps;
    for (std::size_t i = 1; i < p.size(); ++i)
        if (z <= p[i].depth_m) {
            const double t = (z - p[i - 1].depth_m) / (p[i].depth_m - p[i - 1].depth_m);
            return p[i - 1].c_mps + t * (p[i].c_mps - p[i - 1].c_mps);
        }
    return p.back().c_mps;
}

// from から end へ進んで、音速が初めて c 以上になる深さ。無ければ false
bool firstReach(const std::vector<Sample> &nodes, double from, double end, double c, double *depth)
{
    std::vector<Sample> path;
    for (const Sample &s : nodes)
        if (s.depth_m >= std::min(from, end) && s.depth_m <= std::max(from, end)) path.push_back(s);
    if (end < from) std::reverse(path.begin(), path.end());
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (path[i].c_mps < c) continue;
        *depth = path[i].depth_m;
        if (i > 0) {
            const Sample &a = path[i - 1], &b = path[i];
            *depth = a.depth_m + (c - a.c_mps) / (b.c_mps - a.c_mps) * (b.depth_m - a.depth_m);
        }
        return true;
    }
    return false;
}

double highest(const std::vector<Sample> &nodes, double z0, double z1)
{
    double c = 0;
    for (const Sample &s : nodes)
        if (s.depth_m >= z0 && s.depth_m <= z1) c = std::max(c, s.c_mps);
    return c;
}
} // namespace

Result analyse(const std::vector<Sample> &profile, double bottom_m, double source_m)
{
    Result r;
    if (profile.size() < 2 || !(bottom_m > 0) || !(source_m >= 0) || source_m > bottom_m) return r;
    for (std::size_t i = 0; i < profile.size(); ++i)
        if (!std::isfinite(profile[i].depth_m) || !(profile[i].c_mps > 0) || !std::isfinite(profile[i].c_mps)
            || (i && !(profile[i].depth_m > profile[i - 1].depth_m)))
            return r;

    // 海面・音源・海底も節点に加えた、海の中だけの並び
    std::vector<double> z{ 0.0, source_m, bottom_m };
    for (const Sample &s : profile)
        if (s.depth_m > 0 && s.depth_m < bottom_m) z.push_back(s.depth_m);
    std::sort(z.begin(), z.end());
    z.erase(std::unique(z.begin(), z.end()), z.end());
    std::vector<Sample> nodes;
    for (double d : z) nodes.push_back({ d, speedAt(profile, d) });

    r.valid = true;
    r.sourceSpeed_mps = speedAt(profile, source_m);
    const auto low = std::min_element(nodes.begin(), nodes.end(),
                                      [](const Sample &a, const Sample &b) { return a.c_mps < b.c_mps; });
    r.axisDepth_m = low->depth_m;
    r.axisSpeed_mps = low->c_mps;
    const double above = highest(nodes, 0, r.axisDepth_m), below = highest(nodes, r.axisDepth_m, bottom_m);
    r.hasAxis = above > r.axisSpeed_mps && below > r.axisSpeed_mps;
    if (r.hasAxis && firstReach(nodes, r.axisDepth_m, bottom_m, above, &r.criticalDepth_m)) {
        r.hasCriticalDepth = true;
        r.depthExcess_m = bottom_m - r.criticalDepth_m;
    }

    const double up = highest(nodes, 0, source_m), down = highest(nodes, source_m, bottom_m);
    const double limit = std::min(up, down);
    if (limit > r.sourceSpeed_mps) {
        r.trapped = true;
        r.limitedBySurface = up <= down;
        r.limitAngle_deg = std::acos(r.sourceSpeed_mps / limit) * 180.0 / 3.14159265358979323846;
        firstReach(nodes, source_m, 0, limit, &r.upperTurn_m);
        firstReach(nodes, source_m, bottom_m, limit, &r.lowerTurn_m);
    }
    return r;
}

} // namespace channel
} // namespace ofd
