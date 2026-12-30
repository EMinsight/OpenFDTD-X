// UnderwaterPe.cpp
#include "UnderwaterPe.h"
#include "BellhopIO.h"
#include "../core/Project.h"

#include <algorithm>
#include <cmath>

namespace ofd {

namespace {
// 計測したパターン (角度の昇順)。BELLHOP の .sbp と同じく、表の間は振幅で線形
double measuredAmplitude(const QVector<BeamPatternPoint> &t, double floor_dB, double deg)
{
    const auto amp = [&](const BeamPatternPoint &p) { return std::pow(10.0, std::max(floor_dB, p.level_dB) / 20.0); };
    if (deg <= t.first().angle_deg) return amp(t.first());
    for (qsizetype i = 1; i < t.size(); ++i) {
        if (deg > t[i].angle_deg) continue;
        const double w = (deg - t[i - 1].angle_deg) / std::max(1e-12, t[i].angle_deg - t[i - 1].angle_deg);
        return amp(t[i - 1]) * (1.0 - w) + amp(t[i]) * w;
    }
    return amp(t.last());
}
} // namespace

acoustics::pe::Input underwaterPeInput(const UnderwaterOpts &u)
{
    acoustics::pe::Input in;
    in.freq_Hz = u.sonarFreq_kHz * 1000.0;
    in.sourceDepth_m = BellhopIO::sourceDepth(u);
    in.maxAngle_deg = u.peAngle_deg;
    in.quality = u.peFine ? 2.0 : 1.0;
    in.bottomSpeed = u.bottomC_mps;
    in.bottomDensity = u.bottomRho_kgm3 / 1000.0;
    in.bottomAttenuation = u.bottomAlpha_dBlambda;
    in.thorp = u.tlAbsorb;

    QVector<SSPPoint> ssp = u.ssp;
    std::sort(ssp.begin(), ssp.end(), [](const SSPPoint &a, const SSPPoint &b) { return a.depth_m < b.depth_m; });
    if (ssp.size() < 2) ssp = { { 0.0, 1500.0 }, { 100.0, 1500.0 } };
    for (const SSPPoint &s : ssp) {
        if (!in.speed.empty() && !(s.depth_m > in.speed.back().first)) in.speed.back().second = s.c_mps;
        else in.speed.push_back({ s.depth_m, s.c_mps });
    }
    const BellhopIO::SspField field = BellhopIO::sspField(u);
    if (field.isValid()) {
        in.speed.clear();
        for (qsizetype i = 0; i < field.depth_m.size(); ++i) in.speed.push_back({ field.depth_m[i], field.at(0, i) });
        for (qsizetype r = 1; r < field.range_km.size(); ++r) {
            acoustics::pe::Profile p;
            p.range_m = field.range_km[r] * 1000.0;
            for (qsizetype i = 0; i < field.depth_m.size(); ++i) p.speed.push_back(field.at(r, i));
            in.along.push_back(p);
        }
    }
    for (const BathyPoint &p : BellhopIO::surfaceTrack(u)) in.surface.push_back({ p.range_km * 1000.0, p.depth_m });
    const double deepest = BellhopIO::bottomDepth(u);
    const QVector<BathyPoint> track = BellhopIO::track(u);
    if (track.size() >= 2)
        for (const BathyPoint &b : track) in.bottom.push_back({ b.range_km * 1000.0, b.depth_m });
    else
        in.bottom.push_back({ 0.0, deepest });

    if (u.sbpPattern && !u.sbpMeasured.isEmpty()) {
        const QVector<BeamPatternPoint> table = u.sbpMeasured;
        const double floor = u.sbpFloor_dB;
        in.pattern = [table, floor](double deg) { return measuredAmplitude(table, floor, deg); };
    } else if (u.sonarDir != 0 && u.beamWidth_deg > 0.0) {
        const dir::Shape shape = BellhopIO::patternShape(u);
        const double width = u.beamWidth_deg;
        in.pattern = [shape, width](double deg) { return dir::amplitude(shape, width, deg); };
    }

    const int nz = std::max(2, u.numRcvDepth), nr = std::max(2, u.numRcvRange);
    for (int i = 0; i < nz; ++i) in.depths.push_back(deepest * i / (nz - 1));
    const double r1 = u.rangeMax_km * 1000.0, r0 = std::max(0.0, u.tlRangeMin_km * 1000.0);
    for (int i = 0; i < nr; ++i) in.ranges.push_back(r0 + (r1 - r0) * i / (nr - 1));
    return in;
}

PeIssue underwaterPeCheck(const acoustics::pe::Input &in)
{
    if (!in.bottom.empty() && in.sourceDepth_m >= acoustics::pe::seabedDepth(in, 0.0)) return PeIssue::SourceInSeabed;
    if (!acoustics::pe::valid(in)) return PeIssue::Invalid;
    const acoustics::pe::Grid g = acoustics::pe::plan(in);
    return g.cells > 2000000 || g.work() > 2.0e11 ? PeIssue::TooLarge : PeIssue::None;
}

ShdField underwaterPeField(const acoustics::pe::Input &in, const acoustics::pe::Result &r)
{
    ShdField f;
    if (!r.valid) return f;
    f.plotType = QStringLiteral("PE");
    f.nfreq = f.ntheta = f.nsx = f.nsy = f.nsz = 1;
    f.nrz = int(in.depths.size());
    f.nrr = int(in.ranges.size());
    f.tl_dB.fill(ShdField::kNoField, qsizetype(f.nrz) * f.nrr);
    f.minTL = 1e30;
    f.maxTL = -1e30;
    for (int j = 0; j < f.nrr; ++j) {
        const double floor = acoustics::pe::seabedDepth(in, in.ranges[std::size_t(j)]);
        for (int i = 0; i < f.nrz && in.depths[std::size_t(i)] <= floor; ++i) {
            const double p = std::abs(r.pressure[std::size_t(i) * std::size_t(f.nrr) + std::size_t(j)]);
            if (!(p > 1e-20)) continue;
            const double tl = -20.0 * std::log10(p);
            f.tl_dB[qsizetype(i) * f.nrr + j] = float(tl);
            f.minTL = std::min(f.minTL, tl);
            f.maxTL = std::max(f.maxTL, tl);
        }
    }
    if (f.minTL > f.maxTL) f.minTL = f.maxTL = 0.0;
    return f;
}

double seabedCriticalAngle(const acoustics::pe::Input &in)
{
    double slowest = in.speed.empty() ? 1500.0 : in.speed.front().second;
    for (const auto &s : in.speed) slowest = std::min(slowest, s.second);
    for (const acoustics::pe::Profile &p : in.along)
        for (const double c : p.speed) slowest = std::min(slowest, c);
    return in.bottomSpeed > slowest ? std::acos(slowest / in.bottomSpeed) * 180.0 / 3.14159265358979323846 : 0.0;
}

} // namespace ofd
