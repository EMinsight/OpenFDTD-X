// LayeredTissue.cpp — LayeredTissue.h の実装
#include "LayeredTissue.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace em {

namespace {
typedef std::complex<double> Cplx;
const double kPi = 3.14159265358979323846;
const double kEps0 = 8.8541878128e-12;
const double kMu0 = 1.25663706212e-6;
const double kBlood = 1050.0 * 3617.0;       // 血液の ρc [J/(m³·K)]
const double kMuscleDepth = 0.15;            // 筋肉をここまで解く [m]。その先は体温のまま

struct ColeCole {
    double inf;
    double delta[4], tau[4], alpha[4];
    double sigma;
};
const ColeCole kTissue[3] = {
    { 4.0, { 32.0, 1100.0, 0.0, 0.0 }, { 7.234e-12, 32.481e-9, 0.0, 0.0 }, { 0.0, 0.2, 0.0, 0.0 }, 0.0002 },
    { 2.5, { 3.0, 15.0, 3.3e4, 1.0e7 }, { 7.958e-12, 15.915e-9, 159.155e-6, 7.958e-3 },
      { 0.2, 0.1, 0.05, 0.01 }, 0.01 },
    { 4.0, { 50.0, 7000.0, 1.2e6, 2.5e7 }, { 7.234e-12, 353.678e-9, 318.310e-6, 2.274e-3 },
      { 0.1, 0.1, 0.1, 0.0 }, 0.2 },
};

struct Medium { Cplx gamma, eta; };          // 伝搬定数と波動インピーダンス (e^{jωt})

// 三重対角の連立方程式。d に解を返す
void tridiagonal(const std::vector<double> &a, std::vector<double> b, const std::vector<double> &c,
                 std::vector<double> *d)
{
    const std::size_t n = b.size();
    for (std::size_t i = 1; i < n; ++i) {
        const double w = a[i] / b[i - 1];
        b[i] -= w * c[i - 1];
        (*d)[i] -= w * (*d)[i - 1];
    }
    (*d)[n - 1] /= b[n - 1];
    for (std::size_t i = n - 1; i-- > 0;) (*d)[i] = ((*d)[i] - c[i] * (*d)[i + 1]) / b[i];
}
} // namespace

Cplx tissuePermittivity(Tissue t, double freq_Hz)
{
    const ColeCole &m = kTissue[static_cast<int>(t)];
    const double w = 2.0 * kPi * freq_Hz;
    Cplx e = m.inf + m.sigma / Cplx(0.0, w * kEps0);
    for (int i = 0; i < 4; ++i)
        if (m.delta[i] > 0.0) e += m.delta[i] / (1.0 + std::pow(Cplx(0.0, w * m.tau[i]), 1.0 - m.alpha[i]));
    return e;
}

double tissueConductivity(Tissue t, double freq_Hz)
{
    return -tissuePermittivity(t, freq_Hz).imag() * 2.0 * kPi * freq_Hz * kEps0;
}

TissueThermal typicalThermal(Tissue t)
{
    TissueThermal r;
    switch (t) {
    case Tissue::Skin:   r.rho = 1109; r.heat = 3391; r.conductivity = 0.37; r.perfusion = 106; break;
    case Tissue::Fat:    r.rho = 911;  r.heat = 2348; r.conductivity = 0.21; r.perfusion = 33;  break;
    case Tissue::Muscle: r.rho = 1090; r.heat = 3421; r.conductivity = 0.49; r.perfusion = 37;  break;
    }
    return r;
}

LayeredExposure::LayeredExposure()
{
    for (int i = 0; i < 3; ++i) thermal[i] = typicalThermal(static_cast<Tissue>(i));
}

bool LayeredExposure::valid() const
{
    const auto in = [](double v, double lo, double hi) { return v >= lo && v <= hi; };
    for (const TissueThermal &t : thermal)
        if (!in(t.rho, 1.0, 1e5) || !in(t.heat, 1.0, 1e5) || !in(t.conductivity, 1e-3, 1e3)
            || !in(t.perfusion, 0.0, 1e5)) return false;
    return in(freq_Hz, 10e6, 100e9) && in(power_Wm2, 1e-300, 1e9) && in(skin_m, 0.0, 0.02)
        && in(fat_m, 0.0, 0.1) && in(surface_Wm2K, 0.0, 1e5) && in(time_s, 1e-3, 1e6);
}

LayeredResult solveLayeredTissue(const LayeredExposure &s, bool thermal)
{
    LayeredResult r;
    if (!s.valid()) return r;
    r.valid = true;
    const double w = 2.0 * kPi * s.freq_Hz;
    Medium med[3];
    for (int i = 0; i < 3; ++i) {
        const Cplx e = tissuePermittivity(static_cast<Tissue>(i), s.freq_Hz) * kEps0;
        med[i].gamma = Cplx(0.0, w) * std::sqrt(kMu0 * e);
        med[i].eta = std::sqrt(kMu0 / e);
    }

    // 筋肉の表面で E = 1 として上へたどり、最後に入射波の振幅へ合わせる
    const double top[3] = { 0.0, s.skin_m, s.skin_m + s.fat_m };
    const double bottom[3] = { top[1], top[2], top[2] + kMuscleDepth };
    Cplx e[3], h[3];                         // 層の下端 (筋肉だけ上端) の電界と磁界
    e[2] = 1.0;
    h[2] = 1.0 / med[2].eta;
    const auto field = [&](int i, double z, Cplx *ez, Cplx *hz) {
        if (i == 2) {
            const Cplx a = std::exp(-med[2].gamma * (z - top[2]));
            *ez = e[2] * a;
            *hz = h[2] * a;
            return;
        }
        const Cplx g = med[i].gamma * (bottom[i] - z), c = std::cosh(g), sh = std::sinh(g);
        *ez = e[i] * c + med[i].eta * h[i] * sh;
        *hz = h[i] * c + e[i] / med[i].eta * sh;
    };
    e[1] = e[2];
    h[1] = h[2];
    field(1, top[1], &e[0], &h[0]);
    Cplx e0, h0;
    field(0, 0.0, &e0, &h0);
    const double z0 = std::sqrt(kMu0 / kEps0);
    const Cplx refl = (e0 / h0 - z0) / (e0 / h0 + z0);
    const Cplx scale = std::sqrt(2.0 * z0 * s.power_Wm2) * (1.0 + refl) / e0;
    for (int i = 0; i < 3; ++i) {
        e[i] *= scale;
        h[i] *= scale;
    }
    const auto layerAt = [&](double z) { return z < top[1] ? 0 : z < top[2] ? 1 : 2; };
    const auto flux = [&](int i, double z) {
        Cplx ez, hz;
        field(i, z, &ez, &hz);
        return 0.5 * (ez * std::conj(hz)).real();
    };
    r.reflection = std::norm(refl);
    r.absorbed_Wm2 = flux(layerAt(0.0), 0.0);
    for (int i = 0; i < 3; ++i)
        r.layer_Wm2[i] = flux(i, top[i]) - (i == 2 ? 0.0 : flux(i, bottom[i]));

    // 表面から切り出した立方体の平均。深さ方向に密度が変わるので辺の長さを 2 分法で決める
    const auto cube = [&](double mass) {
        const auto perArea = [&](double d) {
            double m = 0.0;
            for (int i = 0; i < 3; ++i)
                m += s.thermal[i].rho * std::max(0.0, std::min(d, i == 2 ? d : bottom[i]) - top[i]);
            return m;
        };
        double lo = 0.0, hi = 1.0;
        for (int k = 0; k < 80; ++k) {
            const double d = 0.5 * (lo + hi);
            (d * d * perArea(d) < mass ? lo : hi) = d;
        }
        return (r.absorbed_Wm2 - flux(layerAt(lo), lo)) / perArea(lo);
    };
    r.sar10g = cube(10e-3);
    r.sar1g = cube(1e-3);

    // 区間: 表面で細かく、深くなるほど粗く
    std::vector<double> dz, heat;
    std::vector<int> layer;
    double step = 5e-6;
    for (int i = 0; i < 3; ++i) {
        double z = top[i];
        while (bottom[i] - z > 1e-12) {
            double d = std::min(step, bottom[i] - z);
            if (bottom[i] - z - d < 0.5 * d) d = bottom[i] - z;
            r.z.push_back(z + 0.5 * d);
            dz.push_back(d);
            layer.push_back(i);
            heat.push_back((flux(i, z) - flux(i, z + d)) / d);
            r.sar.push_back(heat.back() / s.thermal[i].rho);
            z += d;
            step = std::min(step * 1.05, 0.25e-3);
        }
    }
    if (!thermal) return r;

    // 温度の上昇分: C dT/dt = −K T + q (有限体積)
    const std::size_t n = dz.size();
    std::vector<double> a(n, 0.0), b(n), c(n, 0.0), cap(n), q(n);
    const auto half = [&](std::size_t i) { return 0.5 * dz[i] / s.thermal[layer[i]].conductivity; };
    for (std::size_t i = 0; i < n; ++i) {
        const TissueThermal &t = s.thermal[layer[i]];
        b[i] = t.rho * t.perfusion * 1e-6 / 60.0 * kBlood * dz[i];
        cap[i] = t.rho * t.heat * dz[i];
        q[i] = heat[i] * dz[i];
    }
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const double g = 1.0 / (half(i) + half(i + 1));
        b[i] += g;
        b[i + 1] += g;
        c[i] = a[i + 1] = -g;
    }
    if (s.surface_Wm2K > 0.0) b[0] += 1.0 / (1.0 / s.surface_Wm2K + half(0));
    b[n - 1] += 1.0 / half(n - 1);
    r.riseSteady = q;
    tridiagonal(a, b, c, &r.riseSteady);

    // 時間発展: 最初の 4 段だけ後退 Euler (半分の刻み)、あとは Crank-Nicolson
    const int steps = 400;
    const double dt = s.time_s / steps;
    std::vector<double> x(n, 0.0), rhs(n), aa(n), bb(n), cc(n);
    const auto advance = [&](double h1, double theta) {
        for (std::size_t i = 0; i < n; ++i) {
            double kx = b[i] * x[i];
            if (i > 0) kx += a[i] * x[i - 1];
            if (i + 1 < n) kx += c[i] * x[i + 1];
            rhs[i] = cap[i] / h1 * x[i] + q[i] - (1.0 - theta) * kx;
            aa[i] = theta * a[i];
            bb[i] = cap[i] / h1 + theta * b[i];
            cc[i] = theta * c[i];
        }
        tridiagonal(aa, bb, cc, &rhs);
        x = rhs;
    };
    for (int i = 0; i < 4; ++i) advance(0.5 * dt, 1.0);
    for (int i = 2; i < steps; ++i) advance(dt, 0.5);
    r.riseTime = x;
    r.maxRiseTime = *std::max_element(x.begin(), x.end());
    const std::size_t peak = std::max_element(r.riseSteady.begin(), r.riseSteady.end()) - r.riseSteady.begin();
    r.maxRiseSteady = r.riseSteady[peak];
    r.depthSteady_m = r.z[peak];
    return r;
}

} // namespace em
} // namespace ofd
