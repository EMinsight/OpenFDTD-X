// WaveguideDevice.cpp — 矩形の導波路の断面から素子の値を求める (式はヘッダを参照)。
#include "WaveguideDevice.h"

#include "FdeModeSolver.h"
#include "MaterialDispersion.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace optics {

namespace {

const double kPi = 3.14159265358979323846;

bool section(const StripGuide &g, CrossSection &cs, double &nClad)
{
    double nCore = 0.0;
    bool applied = false;
    if (!(g.width_um > 0.0) || !(g.height_um > 0.0) || !(g.grid_um > 0.0)) return false;
    if (!refractiveIndexAt(g.coreId.c_str(), g.lambda_um, g.temp_C, nCore, applied)) return false;
    if (!refractiveIndexAt(g.cladId.c_str(), g.lambda_um, g.temp_C, nClad, applied)) return false;
    cs = makeRectangularCore(g.width_um, g.height_um, 0.0, nCore, nClad, nClad, g.grid_um);
    return cs.nx > 0;
}

double fundamental(const CrossSection &cs, const StripGuide &g, bool te, int mirror)
{
    SolveOptions o;
    o.pol = te ? Polarization::SemiVecTE : Polarization::SemiVecTM;
    o.modes = 1;
    o.leftMirror = mirror;
    const std::vector<ModeResult> r = solveModes(cs, g.lambda_um, o);
    return r.empty() ? 0.0 : r[0].neff;
}

double neffOf(StripGuide g, bool te, double lambda_um, double temp_C)
{
    g.lambda_um = lambda_um;
    g.temp_C = temp_C;
    CrossSection cs;
    double nClad = 0.0;
    return section(g, cs, nClad) ? fundamental(cs, g, te, 0) : 0.0;
}

// 隙間の半分が half セルの、対称な 2 本の導波路の右半分
CrossSection rightHalf(const CrossSection &one, double nClad, int half)
{
    int first = one.nx;
    for (int iy = 0; iy < one.ny; ++iy)
        for (int ix = 0; ix < first; ++ix)
            if (one.core[static_cast<size_t>(iy) * one.nx + ix]) first = ix;
    CrossSection cs;
    cs.nx = one.nx - first + half;
    cs.ny = one.ny;
    cs.dx_um = one.dx_um;
    cs.dy_um = one.dy_um;
    cs.n.assign(static_cast<size_t>(cs.nx) * cs.ny, nClad);
    cs.core.assign(cs.n.size(), 0);
    for (int iy = 0; iy < cs.ny; ++iy)
        for (int ix = half; ix < cs.nx; ++ix) {
            const size_t from = static_cast<size_t>(iy) * one.nx + (ix - half + first);
            const size_t to = static_cast<size_t>(iy) * cs.nx + ix;
            cs.n[to] = one.n[from];
            cs.core[to] = one.core[from];
        }
    return cs;
}

} // namespace

std::vector<GuideMode> guideModes(const StripGuide &g, bool te, int count)
{
    std::vector<GuideMode> out;
    CrossSection cs;
    double nClad = 0.0;
    if (!section(g, cs, nClad)) return out;
    SolveOptions o;
    o.pol = te ? Polarization::SemiVecTE : Polarization::SemiVecTM;
    o.modes = count;
    const std::vector<ModeResult> r = solveModes(cs, g.lambda_um, o);
    for (size_t i = 0; i < r.size(); ++i) {
        GuideMode m;
        m.te = te;
        m.order = static_cast<int>(i);
        m.neff = r[i].neff;
        m.gamma = r[i].gamma;
        m.aeff_um2 = r[i].aeff_um2;
        out.push_back(m);
    }
    return out;
}

GuideIndex guideIndex(const StripGuide &g, bool te)
{
    GuideIndex r;
    const double dl = 0.01, dT = 20.0;
    const double mid = neffOf(g, te, g.lambda_um, g.temp_C);
    const double lo = neffOf(g, te, g.lambda_um - dl, g.temp_C), hi = neffOf(g, te, g.lambda_um + dl, g.temp_C);
    const double hot = neffOf(g, te, g.lambda_um, g.temp_C + dT);
    if (mid <= 0.0 || lo <= 0.0 || hi <= 0.0 || hot <= 0.0) return r;
    r.valid = true;
    r.neff = mid;
    r.ng = mid - g.lambda_um * (hi - lo) / (2.0 * dl);
    r.dneffdT_perK = (hot - mid) / dT;
    return r;
}

CouplingFit parallelCoupling(const StripGuide &g, bool te, double gap_um)
{
    CouplingFit r;
    CrossSection one;
    double nClad = 0.0;
    if (!(gap_um > 0.0) || !section(g, one, nClad)) return r;
    const int k1 = std::max(1, static_cast<int>(std::floor(0.5 * gap_um / one.dx_um)));
    const int k2 = k1 + std::max(1, static_cast<int>(std::lround(0.04 / one.dx_um)));
    double c[2] = { 0.0, 0.0 };
    const int k[2] = { k1, k2 };
    for (int i = 0; i < 2; ++i) {
        const CrossSection half = rightHalf(one, nClad, k[i]);
        const double even = fundamental(half, g, te, +1), odd = fundamental(half, g, te, -1);
        if (even <= 0.0 || odd <= 0.0 || !(even > odd)) return r;
        c[i] = kPi * (even - odd) / g.lambda_um;
    }
    r.decay_per_um = std::log(c[0] / c[1]) / (2.0 * (k2 - k1) * one.dx_um);
    if (!(r.decay_per_um > 0.0)) return r;
    r.c_per_um = c[0] * std::exp(-r.decay_per_um * (gap_um - 2.0 * k1 * one.dx_um));
    r.valid = true;
    return r;
}

double ringKappa(const CouplingFit &c, double radius_um)
{
    if (!c.valid || !(radius_um > 0.0)) return 0.0;
    return std::fabs(std::sin(c.c_per_um * std::sqrt(2.0 * kPi * radius_um / c.decay_per_um)));
}

RingValues ringValues(const RingResonator &ring)
{
    RingValues v;
    const double L = ring.circumference_um(), lam = ring.wg.lambda0_nm;
    const double a = std::pow(10.0, -ring.wg.loss_dBcm * L * 1e-4 / 20.0);
    const double r = std::sqrt(std::max(0.0, 1.0 - ring.kappa1 * ring.kappa1))
                   * std::sqrt(std::max(0.0, 1.0 - ring.kappa2 * ring.kappa2)) * a;
    if (!(L > 0.0) || !(ring.wg.ng > 0.0) || !(r > 0.0) || !(r < 1.0)) return v;
    v.fsr_nm = analyticFsr_nm(lam, ring.wg.ng, L);
    // 強度が半分になる位相 cos δ = 1 − (1−r)²/(2r)。r が小さいと半値が無い
    const double x = (1.0 - r) / (2.0 * std::sqrt(r));
    if (x >= 1.0) return v;
    v.fwhm_nm = v.fsr_nm * 2.0 * std::asin(x) / kPi;
    v.finesse = v.fsr_nm / v.fwhm_nm;
    v.qFactor = lam / v.fwhm_nm;
    v.valid = true;
    return v;
}

} // namespace optics
} // namespace ofd
