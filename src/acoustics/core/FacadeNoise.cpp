// FacadeNoise.cpp
#include "FacadeNoise.h"
#include "TransferPath.h"

#include <cmath>

namespace ofd {
namespace acoustics {
namespace insulation {

const double kFreeFieldToFacade_dB = 10.0 * std::log10(2.0);

namespace {
const double kSilent = -999.0;

double power(double dB) { return std::pow(10.0, dB / 10.0); }

bool usable(const std::vector<double> &v, std::size_t n)
{
    if (v.size() != n) return false;
    for (double x : v) if (!std::isfinite(x)) return false;
    return true;
}

// 曲線の高さを動かして、重み付け音響透過損失を rw にする
std::vector<double> toRating(std::vector<double> R, double rw)
{
    const RatingResult now = weightedReduction(R.data());
    if (!now.valid) return {};
    for (double &v : R) v += rw - now.value;
    return R;
}

int octaveOf(int band) { return (band - kFacadeFirst) / 3; }
} // namespace

std::vector<double> isoNoiseShape(int spectrumKind)
{
    std::vector<double> out(kNumBands, kSilent);
    const double *L = adaptationSpectrum(spectrumKind);
    for (int i = 0; i < kIsoCount; ++i) out[kIsoFirst + i] = L[i];
    return out;
}

std::vector<double> octaveNoiseShape(const std::vector<double> &octave)
{
    if (!usable(octave, kFacadeOctaves)) return {};
    std::vector<double> out(kNumBands, kSilent);
    for (int i = kFacadeFirst; i < kFacadeFirst + kFacadeCount; ++i)       // オクターブの中は 3 帯域に等分する
        out[i] = octave[octaveOf(i)] + 10.0 * std::log10(tpa::aWeight(kThirdOctaveHz[i]) / 3.0);
    return out;
}

std::vector<double> contourShape(double rw)
{
    if (!std::isfinite(rw)) return {};
    std::vector<double> R(kNumBands);
    for (int i = 0; i < kNumBands; ++i) {
        const int k = i - kIsoFirst;
        R[i] = airborneReference(k < 0 ? 0 : k >= kIsoCount ? kIsoCount - 1 : k);
    }
    return toRating(R, rw);
}

std::vector<double> glassShape(double paneMm, double gapMm, double pane2Mm, double rw)
{
    std::vector<Layer> layers;
    const auto pane = [&layers](double mm) {
        Layer g;                          // ソーダ石灰ガラス
        g.thicknessM = mm / 1000.0;
        g.densityKgM3 = 2500.0;
        g.youngsPa = 70e9;
        g.poisson = 0.22;
        layers.push_back(g);
    };
    pane(paneMm);
    if (gapMm > 0.0) {
        Layer a;
        a.thicknessM = gapMm / 1000.0;
        a.cavity = true;
        layers.push_back(a);
        pane(pane2Mm);
    }
    const TlResult tl = transmissionLoss(layers);
    if (!tl.valid || !std::isfinite(rw)) return {};
    return toRating(std::vector<double>(tl.R, tl.R + kNumBands), rw);
}

std::vector<double> octaveReduction(const std::vector<double> &octave)
{
    if (!usable(octave, kFacadeOctaves)) return {};
    std::vector<double> out(kNumBands);
    for (int i = 0; i < kNumBands; ++i) out[i] = octave[i < kFacadeFirst ? 0 : octaveOf(i)];
    return out;
}

FacadeResult facadeNoise(const std::vector<double> &shape, double level,
                         const std::vector<FacadeElement> &elements, double absorption)
{
    FacadeResult r;
    double area = 0.0, total = 0.0;
    for (const FacadeElement &e : elements) {
        if (!(e.area_m2 >= 0.0) || !usable(e.R, kNumBands)) return r;
        area += e.area_m2;
    }
    if (!usable(shape, kNumBands) || !std::isfinite(level) || !(area > 0.0) || !(absorption > 0.0)) return r;
    for (int i = kFacadeFirst; i < kFacadeFirst + kFacadeCount; ++i) total += power(shape[i]);
    if (!(total > 0.0)) return r;

    const double offset = level - 10.0 * std::log10(total);                // 合計を level にする
    const double room = 10.0 * std::log10(area / absorption);
    double in = 0.0;
    r.share.assign(elements.size(), 0.0);
    r.worst = kFacadeFirst;
    for (int i = 0; i < kNumBands; ++i) {
        double tau = 0.0;
        for (const FacadeElement &e : elements) tau += e.area_m2 / area * power(-e.R[i]);
        r.R[i] = -10.0 * std::log10(tau);
        const bool used = i >= kFacadeFirst && i < kFacadeFirst + kFacadeCount;
        r.outdoor[i] = used ? shape[i] + offset : kSilent;
        r.indoor[i] = r.outdoor[i] - r.R[i] + room;
        if (!used) continue;
        in += power(r.indoor[i]);
        if (r.indoor[i] > r.indoor[r.worst]) r.worst = i;
        for (std::size_t k = 0; k < elements.size(); ++k)
            r.share[k] += power(r.outdoor[i] + room - elements[k].R[i]) * elements[k].area_m2 / area;
    }
    for (double &s : r.share) s /= in;
    r.indoor_dBA = 10.0 * std::log10(in);
    r.R_A = level + room - r.indoor_dBA;
    r.valid = true;
    return r;
}

} // namespace insulation
} // namespace acoustics
} // namespace ofd
