// VoxelThermal.cpp — FDTD の格子の上の発熱密度・SAR の立方体平均・温度上昇
#include "VoxelThermal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ofd {
namespace em {
namespace voxel {

namespace {
const double kPi = 3.14159265358979323846;
const double kC0 = 2.99792458e8;
const double kEta0 = kC0 * 4e-7 * kPi;
const double kEps0 = 1.0 / (kEta0 * kC0);
const double kBlood = 1050.0 * 3617.0;               // 血液の ρc [J/(m³·K)]

bool stopped(const std::atomic<bool> *c) { return c && c->load(std::memory_order_relaxed); }

bool ascending(const std::vector<double> &a)
{
    if (a.size() < 2) return false;
    for (std::size_t i = 1; i < a.size(); ++i)
        if (!(a[i] > a[i - 1])) return false;
    return std::isfinite(a.front()) && std::isfinite(a.back());
}
} // namespace

bool Grid::valid() const { return ascending(x) && ascending(y) && ascending(z); }

// ── 発熱密度 ────────────────────────────────────────────────────────────────
Incident incidentWave(double theta_deg, double phi_deg, int polarization)
{
    const double t = theta_deg * kPi / 180.0, p = phi_deg * kPi / 180.0;
    const double r[3] = { std::sin(t) * std::cos(p), std::sin(t) * std::sin(p), std::cos(t) };
    const double th[3] = { std::cos(t) * std::cos(p), std::cos(t) * std::sin(p), -std::sin(t) };
    const double ph[3] = { -std::sin(p), std::cos(p), 0.0 };
    Incident w;
    w.on = true;
    for (int i = 0; i < 3; ++i) {
        w.dir[i] = -r[i];                            // 波は原点へ向かう
        w.e[i] = polarization == 2 ? ph[i] : -th[i];
    }
    for (int i = 0; i < 3; ++i) {                    // H = E × r (= 進む向き × E)
        const int a = (i + 1) % 3, b = (i + 2) % 3;
        w.h[i] = w.e[a] * r[b] - w.e[b] * r[a];
    }
    return w;
}

double dispersiveConductivity(double ae, double be, double ce, double freq_Hz)
{
    const double w = 2.0 * kPi * freq_Hz;
    return w > 0.0 ? kEps0 * (ae + be * w * w / (ce * ce + w * w)) : 0.0;
}

std::vector<double> lossDensity(const Grid &g, double freq_Hz, const std::vector<int> &material,
                                const std::vector<double> &sigma, const std::vector<double> &sigmaM,
                                const std::vector<float> &e, const std::vector<float> &h,
                                const Incident &wave)
{
    const std::size_t nx = g.nx(), ny = g.ny(), nz = g.nz();
    const bool magnetic = std::any_of(sigmaM.begin(), sigmaM.end(), [](double s) { return s != 0.0; });
    if (!g.valid() || material.size() != g.cells() || e.size() != g.nodes() * 6
        || (magnetic && h.size() != e.size()))
        return {};
    const std::size_t my = ny + 1, mz = nz + 1;
    const auto node = [&](std::size_t i, std::size_t j, std::size_t k) { return ((i * my + j) * mz + k) * 6; };
    const double c[3] = { (g.x.front() + g.x.back()) / 2, (g.y.front() + g.y.back()) / 2,
                          (g.z.front() + g.z.back()) / 2 };
    const double k0 = 2.0 * kPi * freq_Hz / kC0;

    std::vector<double> out(g.cells(), 0.0);
    for (std::size_t i = 0; i < nx; ++i) for (std::size_t j = 0; j < ny; ++j) for (std::size_t k = 0; k < nz; ++k) {
        const std::size_t cell = g.at(i, j, k);
        const int m = material[cell];
        if (m < 0) continue;
        const double se = std::size_t(m) < sigma.size() ? sigma[std::size_t(m)] : 0.0;
        const double sm = std::size_t(m) < sigmaM.size() ? sigmaM[std::size_t(m)] : 0.0;
        if (se == 0.0 && sm == 0.0) continue;

        double cr = 0.0, ci = 0.0;                   // 入射界の位相 (セルの中心)
        if (wave.on) {
            const double phase = k0 * (((g.x[i] + g.x[i + 1]) / 2 - c[0]) * wave.dir[0]
                                     + ((g.y[j] + g.y[j + 1]) / 2 - c[1]) * wave.dir[1]
                                     + ((g.z[k] + g.z[k + 1]) / 2 - c[2]) * wave.dir[2]);
            cr = std::cos(phase);
            ci = -std::sin(phase);
        }
        double e2 = 0.0, h2 = 0.0;
        for (int d = 0; d < 3; ++d) {
            // 成分 d の辺は d の向きにはこのセルの 1 本、残りの 2 方向に 2 本ずつ
            std::size_t n[4];
            for (int q = 0; q < 4; ++q) {
                const std::size_t a = std::size_t(q & 1), b = std::size_t(q >> 1);
                n[q] = d == 0 ? node(i, j + a, k + b) : d == 1 ? node(i + a, j, k + b) : node(i + a, j + b, k);
            }
            if (se != 0.0) {
                double re = wave.e[d] * cr, im = wave.e[d] * ci;
                for (std::size_t q : n) { re += 0.25 * e[q + d * 2]; im += 0.25 * e[q + d * 2 + 1]; }
                e2 += re * re + im * im;
            }
            if (sm != 0.0) {                         // 面は d の向きに 2 枚
                const std::size_t a = node(i, j, k);
                const std::size_t b = node(i + (d == 0), j + (d == 1), k + (d == 2));
                const double re = wave.h[d] * cr + 0.5 * (double(h[a + d * 2]) + h[b + d * 2]);
                const double im = wave.h[d] * ci + 0.5 * (double(h[a + d * 2 + 1]) + h[b + d * 2 + 1]);
                h2 += re * re + im * im;
            }
        }
        out[cell] = 0.5 * (se * e2 + sm * h2 / (kEta0 * kEta0));
    }
    return out;
}

// ── SAR の立方体平均 ────────────────────────────────────────────────────────
namespace {

// 直方体の中の質量・発熱・組織の体積。セルごとに一定の密度を積分した累積表を、節点の間で
// 3 重に線形補間する (密度が一定なので補間は厳密)。直方体はセルの途中で切れてよい
class BoxSum {
public:
    struct V { double m = 0, p = 0, v = 0; };
    BoxSum(const Grid &g, const std::vector<double> &rho, const std::vector<double> &loss) : m_g(g)
    {
        const std::size_t nx = g.nx(), ny = g.ny(), nz = g.nz();
        m_my = ny + 1; m_mz = nz + 1;
        m_f.assign(g.nodes(), V());
        for (std::size_t i = 0; i < nx; ++i) for (std::size_t j = 0; j < ny; ++j) {
            V line;
            for (std::size_t k = 0; k < nz; ++k) {
                const std::size_t c = g.at(i, j, k);
                if (rho[c] > 0.0) {
                    const double dv = g.volume(i, j, k);
                    line.m += rho[c] * dv; line.p += loss[c] * dv; line.v += dv;
                }
                V &f = m_f[at(i + 1, j + 1, k + 1)];
                const V &a = m_f[at(i, j + 1, k + 1)], &b = m_f[at(i + 1, j, k + 1)], &ab = m_f[at(i, j, k + 1)];
                f.m = line.m + a.m + b.m - ab.m;
                f.p = line.p + a.p + b.p - ab.p;
                f.v = line.v + a.v + b.v - ab.v;
            }
        }
    }
    V total() const { return m_f.back(); }
    V box(const double lo[3], const double hi[3]) const
    {
        std::size_t n[3][2];
        double t[3][2];
        const std::vector<double> *ax[3] = { &m_g.x, &m_g.y, &m_g.z };
        for (int d = 0; d < 3; ++d) for (int s = 0; s < 2; ++s) {
            const std::vector<double> &a = *ax[d];
            const double p = std::min(std::max(s ? hi[d] : lo[d], a.front()), a.back());
            std::size_t i = std::size_t(std::upper_bound(a.begin(), a.end(), p) - a.begin());
            i = std::min(std::max<std::size_t>(i, 1), a.size() - 1) - 1;
            n[d][s] = i;
            t[d][s] = (p - a[i]) / (a[i + 1] - a[i]);
        }
        V r;
        for (int s = 0; s < 8; ++s) {
            const int sx = s & 1, sy = (s >> 1) & 1, sz = s >> 2;
            const double sign = ((sx + sy + sz) & 1) ? 1.0 : -1.0;   // 上端が奇数個なら +
            for (int q = 0; q < 8; ++q) {
                const int qx = q & 1, qy = (q >> 1) & 1, qz = q >> 2;
                const double w = sign * (qx ? t[0][sx] : 1 - t[0][sx]) * (qy ? t[1][sy] : 1 - t[1][sy])
                               * (qz ? t[2][sz] : 1 - t[2][sz]);
                if (w == 0.0) continue;
                const V &f = m_f[at(n[0][sx] + std::size_t(qx), n[1][sy] + std::size_t(qy), n[2][sz] + std::size_t(qz))];
                r.m += w * f.m; r.p += w * f.p; r.v += w * f.v;
            }
        }
        return r;
    }

private:
    std::size_t at(std::size_t i, std::size_t j, std::size_t k) const { return (i * m_my + j) * m_mz + k; }
    const Grid &m_g;
    std::size_t m_my = 0, m_mz = 0;
    std::vector<V> m_f;
};

// 質量 mass になる立方体の 1 辺。box(side, lo, hi) が直方体を作る。side は [lo, hi] から探す。
// hi でも足りなければ 0
template <class Box>
double sideForMass(const BoxSum &sum, double mass, double lo, double hi, double guess, Box box)
{
    double a[3], b[3];
    const auto massAt = [&](double s) { box(s, a, b); return sum.box(a, b).m; };
    if (massAt(hi) < mass) return 0.0;
    double s = std::min(std::max(guess, lo), hi);
    for (int it = 0; it < 200 && hi - lo > 1e-12 * hi; ++it) {
        const double m = massAt(s);
        if (std::fabs(m - mass) <= 1e-9 * mass) return s;
        (m < mass ? lo : hi) = s;
        // 一様な媒質なら 1 回で合う更新。区間から出るか遅いときは二分する
        const double next = m > 0.0 ? s * std::cbrt(mass / m) : 0.0;
        s = (it % 4 != 3 && next > lo && next < hi) ? next : 0.5 * (lo + hi);
    }
    return 0.5 * (lo + hi);
}

} // namespace

SarMap averagedSar(const Grid &g, const std::vector<double> &density, const std::vector<double> &loss,
                   double mass_kg, const std::atomic<bool> *cancel)
{
    SarMap out;
    if (!g.valid() || density.size() != g.cells() || loss.size() != g.cells() || !(mass_kg > 0.0)) return out;
    const std::size_t nx = g.nx(), ny = g.ny(), nz = g.nz();
    double rhoMin = 0.0, rhoMax = 0.0;
    for (double r : density) if (r > 0.0) {
        rhoMin = rhoMin > 0.0 ? std::min(rhoMin, r) : r;
        rhoMax = std::max(rhoMax, r);
    }
    if (!(rhoMin > 0.0)) return out;
    const BoxSum sum(g, density, loss);
    if (sum.total().m < mass_kg * (1.0 + 1e-9)) return out;

    const double kAir = 0.1;                         // 立方体に許す空気の割合
    const double least = std::cbrt(mass_kg / rhoMax);
    const double most = std::cbrt(mass_kg / (rhoMin * (1.0 - kAir)));   // これより大きければ空気が 1 割超
    const auto centre = [&](std::size_t i, std::size_t j, std::size_t k, double *c) {
        c[0] = (g.x[i] + g.x[i + 1]) / 2; c[1] = (g.y[j] + g.y[j + 1]) / 2; c[2] = (g.z[k] + g.z[k + 1]) / 2;
    };

    // 1. セルを中心にした立方体
    out.value.assign(g.cells(), 0.0);
    std::vector<float> side(g.cells(), 0.0f);        // 使えた立方体の 1 辺。0 = 使えない
    double biggest = 0.0;
    for (std::size_t i = 0; i < nx; ++i) {
        if (stopped(cancel)) return SarMap();
        for (std::size_t j = 0; j < ny; ++j) for (std::size_t k = 0; k < nz; ++k) {
            const std::size_t cell = g.at(i, j, k);
            if (!(density[cell] > 0.0)) continue;
            double c[3], lo[3], hi[3];
            centre(i, j, k, c);
            const double s = sideForMass(sum, mass_kg, least * (1.0 - 1e-9), most, std::cbrt(mass_kg / density[cell]),
                [&](double w, double *a, double *b) { for (int d = 0; d < 3; ++d) { a[d] = c[d] - w / 2; b[d] = c[d] + w / 2; } });
            if (!(s > 0.0)) continue;
            for (int d = 0; d < 3; ++d) { lo[d] = c[d] - s / 2; hi[d] = c[d] + s / 2; }
            const BoxSum::V v = sum.box(lo, hi);
            if (v.v < (1.0 - kAir) * s * s * s) continue;
            bool open = false;                       // 丸ごと空気に出た面
            for (int d = 0; d < 3 && !open; ++d) for (int f = 0; f < 2 && !open; ++f) {
                double a[3] = { lo[0], lo[1], lo[2] }, b[3] = { hi[0], hi[1], hi[2] };
                (f ? a[d] : b[d]) = f ? hi[d] - 1e-3 * s : lo[d] + 1e-3 * s;
                open = sum.box(a, b).v <= 1e-9 * s * s * s;
            }
            if (open) continue;
            out.value[cell] = v.p / v.m;
            side[cell] = float(s);
            biggest = std::max(biggest, s);
        }
    }
    // 2. 表面に近いセル: 立方体が一部でも掛かっていれば、その中の最大。中心が入ることを
    //    条件にすると、平らな表面でも格子の位置しだいで 1 層だけ外れて、空気を半分含む 3. の
    //    立方体になり、値が 3 割ほど跳ねる。3. どれも掛からなければ、面の中心に置く
    const std::vector<double> *ax[3] = { &g.x, &g.y, &g.z };
    std::vector<float> placed(g.cells(), 0.0f);
    for (std::size_t i = 0; i < nx; ++i) {
        if (stopped(cancel)) return SarMap();
        for (std::size_t j = 0; j < ny; ++j) for (std::size_t k = 0; k < nz; ++k) {
            const std::size_t cell = g.at(i, j, k);
            if (!(density[cell] > 0.0) || side[cell] > 0.0f) continue;
            const std::size_t idx[3] = { i, j, k };
            double c[3], half[3];
            centre(i, j, k, c);
            std::size_t from[3], to[3];              // 届き得る中心の範囲
            for (int d = 0; d < 3; ++d) {
                const std::vector<double> &a = *ax[d];
                half[d] = (a[idx[d] + 1] - a[idx[d]]) / 2;
                const double reach = biggest / 2 + half[d];
                from[d] = std::size_t(std::max<std::ptrdiff_t>(std::upper_bound(a.begin(), a.end(), c[d] - reach) - a.begin() - 1, 0));
                to[d] = std::min(std::size_t(std::lower_bound(a.begin(), a.end(), c[d] + reach) - a.begin()), a.size() - 1);
            }
            double best = -1.0;
            for (std::size_t p = from[0]; p < to[0]; ++p) for (std::size_t q = from[1]; q < to[1]; ++q)
                for (std::size_t r = from[2]; r < to[2]; ++r) {
                    const std::size_t o = g.at(p, q, r);
                    if (!(side[o] > 0.0f) || out.value[o] <= best) continue;
                    double u[3];
                    centre(p, q, r, u);
                    const double reach = side[o] / 2 * (1.0 - 1e-6);
                    if (std::fabs(u[0] - c[0]) < reach + half[0] && std::fabs(u[1] - c[1]) < reach + half[1]
                        && std::fabs(u[2] - c[2]) < reach + half[2]) {
                        best = out.value[o];
                        placed[cell] = -side[o];
                    }
                }
            if (best >= 0.0) { out.value[cell] = best; continue; }

            double small = 0.0;
            const double far = 2.0 * std::max({ g.x.back() - g.x.front(), g.y.back() - g.y.front(), g.z.back() - g.z.front() });
            struct One { double s, sar; } one[6];
            int n = 0;
            for (int d = 0; d < 3; ++d) for (int f = 0; f < 2; ++f) {
                // セルの外側の面から、組織の中へ (f = 0: + の向き / 1: − の向き)
                const double base = (*ax[d])[idx[d] + std::size_t(f)];
                const auto box = [&](double w, double *a, double *b) {
                    for (int q = 0; q < 3; ++q) { a[q] = c[q] - w / 2; b[q] = c[q] + w / 2; }
                    a[d] = f ? base - w : base;
                    b[d] = f ? base : base + w;
                };
                const double s = sideForMass(sum, mass_kg, least * (1.0 - 1e-9), far, least, box);
                if (!(s > 0.0)) continue;
                double a[3], b[3];
                box(s, a, b);
                const BoxSum::V v = sum.box(a, b);
                one[n++] = { s, v.p / v.m };
                small = small > 0.0 ? std::min(small, s) : s;
            }
            // 体積が最小の立方体。5 % 以内で並ぶものは SAR の大きい方
            best = 0.0;
            for (int q = 0; q < n; ++q)
                if (one[q].s <= small * std::cbrt(1.05) && one[q].sar >= best) {
                    best = one[q].sar;
                    placed[cell] = float(one[q].s);
                }
            out.value[cell] = best;
        }
    }
    // 最大の値は、それを出した立方体の中のセルにも写っている。場所には立方体の中心を選ぶ
    for (const bool own : { true, false })
        for (std::size_t c = 0; c < out.value.size(); ++c)
            if ((side[c] > 0.0f) == own && out.value[c] > out.peak) {
                out.peak = out.value[c];
                out.cell = c;
            }
    out.side_m = side[out.cell] > 0.0f ? side[out.cell] : std::fabs(placed[out.cell]);
    out.valid = true;
    return out;
}

// ── 温度上昇 ────────────────────────────────────────────────────────────────
namespace {

// 解くセルだけを並べた、対称正定値の 7 点の行列
struct System {
    std::vector<std::size_t> cell;                   // 未知数 → セル
    std::vector<std::int32_t> next[3];               // +x +y +z の隣の未知数 (−1 = 無し)
    std::vector<double> g[3];                        // その隣との熱コンダクタンス [W/K]
    std::vector<double> diag, rhs;
    std::vector<double> mass;                        // c·V [J/K]
    std::vector<double> air, fixed, blood;           // 逃げ道ごとのコンダクタンス
    std::vector<double> fixedRhs;                    // 決めた温度から入る分 (g·θ)
    double source = 0.0;
    std::size_t size() const { return cell.size(); }
};

bool build(const HeatProblem &p, System &s)
{
    const Grid &g = p.grid;
    const std::size_t n = g.valid() ? g.cells() : 0;
    if (!n || p.conductivity.size() != n || p.heat.size() != n
        || (!p.capacity.empty() && p.capacity.size() != n) || (!p.perfusion.empty() && p.perfusion.size() != n)
        || (!p.fixed.empty() && p.fixed.size() != n) || !(p.film_Wm2K >= 0.0))
        return false;
    const auto solid = [&](std::size_t c) { return p.conductivity[c] > 0.0; };
    const auto held = [&](std::size_t c) { return !p.fixed.empty() && p.fixed[c]; };
    std::vector<std::int32_t> id(n, -1);
    for (std::size_t c = 0; c < n; ++c)
        if (solid(c) && !held(c)) { id[c] = std::int32_t(s.cell.size()); s.cell.push_back(c); }
    const std::size_t m = s.size();
    for (int d = 0; d < 3; ++d) { s.next[d].assign(m, -1); s.g[d].assign(m, 0.0); }
    for (auto *v : { &s.diag, &s.rhs, &s.mass, &s.air, &s.fixed, &s.blood, &s.fixedRhs }) v->assign(m, 0.0);

    const std::size_t nn[3] = { g.nx(), g.ny(), g.nz() };
    const std::size_t step[3] = { g.ny() * g.nz(), g.nz(), 1 };
    const std::vector<double> *ax[3] = { &g.x, &g.y, &g.z };
    for (std::size_t i = 0; i < nn[0]; ++i) for (std::size_t j = 0; j < nn[1]; ++j) for (std::size_t k = 0; k < nn[2]; ++k) {
        const std::size_t c = g.at(i, j, k);
        if (id[c] < 0) continue;
        const std::size_t u = std::size_t(id[c]);
        const std::size_t idx[3] = { i, j, k };
        const double dv = g.volume(i, j, k);
        s.rhs[u] += p.heat[c] * dv;
        s.source += p.heat[c] * dv;
        if (!p.capacity.empty()) s.mass[u] = p.capacity[c] * dv;
        if (!p.perfusion.empty()) s.blood[u] = p.perfusion[c] * dv;
        for (int d = 0; d < 3; ++d) {
            const double w = (*ax[d])[idx[d] + 1] - (*ax[d])[idx[d]];
            const double area = dv / w;
            const double half = w / (2.0 * p.conductivity[c]);      // 面までの熱抵抗 (面積あたり)
            for (int f = 0; f < 2; ++f) {
                const bool end = f ? idx[d] + 1 == nn[d] : idx[d] == 0;
                if (end) {
                    const Edge e = p.edge[d * 2 + f];
                    if (e == Edge::Convection && p.film_Wm2K > 0.0) s.air[u] += area / (half + 1.0 / p.film_Wm2K);
                    if (e == Edge::Fixed) { s.fixed[u] += area / half; s.fixedRhs[u] += area / half * p.edgeRise; }
                    continue;
                }
                const std::size_t o = f ? c + step[d] : c - step[d];
                if (!solid(o)) {
                    if (p.film_Wm2K > 0.0) s.air[u] += area / (half + 1.0 / p.film_Wm2K);
                    continue;
                }
                const std::size_t jo = f ? idx[d] + 1 : idx[d] - 1;
                const double wo = (*ax[d])[jo + 1] - (*ax[d])[jo];
                const double cond = area / (half + wo / (2.0 * p.conductivity[o]));
                if (held(o)) { s.fixed[u] += cond; s.fixedRhs[u] += cond * p.fixedRise; continue; }
                s.diag[u] += cond;
                if (f) { s.next[d][u] = id[o]; s.g[d][u] = cond; }
            }
        }
        s.diag[u] += s.air[u] + s.fixed[u] + s.blood[u];
        s.rhs[u] += s.fixedRhs[u];
    }
    return true;
}

void multiply(const System &s, const std::vector<double> &diag, double scale,
              const std::vector<double> &x, std::vector<double> &y)
{
    const std::size_t n = s.size();
    for (std::size_t u = 0; u < n; ++u) y[u] = diag[u] * x[u];
    for (int d = 0; d < 3; ++d)
        for (std::size_t u = 0; u < n; ++u) {
            const std::int32_t o = s.next[d][u];
            if (o < 0) continue;
            const double w = scale * s.g[d][u];
            y[u] -= w * x[std::size_t(o)];
            y[std::size_t(o)] -= w * x[u];
        }
}

// (diag − scale·隣) x = b を、対角だけを直した不完全コレスキー分解の前処理つき CG で解く
bool solve(const System &s, const std::vector<double> &diag, double scale, const std::vector<double> &b,
           std::vector<double> &x, const std::atomic<bool> *cancel)
{
    const std::size_t n = s.size();
    std::vector<double> rd(diag), r(n), z(n), p(n), q(n);
    for (std::size_t u = 0; u < n; ++u) {
        rd[u] = 1.0 / rd[u];
        for (int d = 0; d < 3; ++d) {
            const std::int32_t o = s.next[d][u];
            if (o < 0) continue;
            const double w = scale * s.g[d][u];
            rd[std::size_t(o)] -= w * w * rd[u];
        }
    }
    double bb = 0.0;
    for (double v : b) bb += v * v;
    if (x.size() != n) x.assign(n, 0.0);
    if (bb == 0.0) { std::fill(x.begin(), x.end(), 0.0); return true; }
    multiply(s, diag, scale, x, q);
    for (std::size_t u = 0; u < n; ++u) r[u] = b[u] - q[u];
    double rz = 0.0;
    const std::size_t most = 20000;
    for (std::size_t it = 0; it <= most; ++it) {
        double rr = 0.0;
        for (double v : r) rr += v * v;
        if (!std::isfinite(rr)) return false;
        if (rr <= 1e-20 * bb) return true;
        if (it == most || stopped(cancel)) return false;
        // 前処理: 前進・後退
        z = r;
        for (std::size_t u = 0; u < n; ++u) {
            z[u] *= rd[u];
            for (int d = 0; d < 3; ++d) {
                const std::int32_t o = s.next[d][u];
                if (o >= 0) z[std::size_t(o)] += scale * s.g[d][u] * z[u];
            }
        }
        for (std::size_t u = n; u-- > 0;)
            for (int d = 0; d < 3; ++d) {
                const std::int32_t o = s.next[d][u];
                if (o >= 0) z[u] += rd[u] * scale * s.g[d][u] * z[std::size_t(o)];
            }
        double now = 0.0;
        for (std::size_t u = 0; u < n; ++u) now += r[u] * z[u];
        const double beta = it ? now / rz : 0.0;
        rz = now;
        for (std::size_t u = 0; u < n; ++u) p[u] = z[u] + beta * p[u];
        multiply(s, diag, scale, p, q);
        double pq = 0.0;
        for (std::size_t u = 0; u < n; ++u) pq += p[u] * q[u];
        if (!(pq > 0.0)) return false;
        const double a = rz / pq;
        for (std::size_t u = 0; u < n; ++u) { x[u] += a * p[u]; r[u] -= a * q[u]; }
    }
    return false;
}

HeatField fieldOf(const HeatProblem &p, const System &s, const std::vector<double> &x)
{
    HeatField f;
    f.ok = true;
    f.source_W = s.source;
    f.rise.assign(p.grid.cells(), 0.0);
    if (!p.fixed.empty())
        for (std::size_t c = 0; c < p.fixed.size(); ++c)
            if (p.fixed[c] && p.conductivity[c] > 0.0) f.rise[c] = p.fixedRise;
    bool first = true;
    for (std::size_t u = 0; u < s.size(); ++u) {
        f.rise[s.cell[u]] = x[u];
        if (!std::isfinite(x[u])) { f.noSink = true; continue; }
        f.toAir_W += s.air[u] * x[u];
        f.toBlood_W += s.blood[u] * x[u];
        f.toFixed_W += s.fixed[u] * x[u] - s.fixedRhs[u];
        if (first || x[u] > f.peak) { f.peak = x[u]; f.cell = s.cell[u]; first = false; }
    }
    return f;
}

} // namespace

double perfusionCoefficient(double flow, double density)
{
    return flow * 1e-6 / 60.0 * density * kBlood;
}

HeatField steadyRise(const HeatProblem &p, const std::atomic<bool> *cancel)
{
    System s;
    if (!build(p, s)) return HeatField();
    const std::size_t n = s.size();
    // つながった物体ごとに、逃げ道と発熱を調べる。逃げ道が無ければ定常は決まらない
    std::vector<std::int32_t> root(n);
    for (std::size_t u = 0; u < n; ++u) root[u] = std::int32_t(u);
    const auto find = [&](std::int32_t a) {
        while (root[std::size_t(a)] != a) a = root[std::size_t(a)] = root[std::size_t(root[std::size_t(a)])];
        return a;
    };
    for (int d = 0; d < 3; ++d) for (std::size_t u = 0; u < n; ++u)
        if (s.next[d][u] >= 0) root[std::size_t(find(s.next[d][u]))] = find(std::int32_t(u));
    std::vector<double> sink(n, 0.0), heat(n, 0.0);
    for (std::size_t u = 0; u < n; ++u) {
        const std::size_t r = std::size_t(find(std::int32_t(u)));
        sink[r] += s.air[u] + s.fixed[u] + s.blood[u];
        heat[r] += std::fabs(p.heat[s.cell[u]]);
    }
    std::vector<double> diag(s.diag), rhs(s.rhs), x;
    for (std::size_t u = 0; u < n; ++u)
        if (sink[std::size_t(find(std::int32_t(u)))] == 0.0) {   // 解かずに 0 とする
            rhs[u] = 0.0;
            if (diag[u] == 0.0) diag[u] = 1.0;
        }
    // 逃げ道の無い物体は右辺が 0 なので、CG はそこを 0 のまま動かさない。前処理の対角だけ
    // 特異になり得るので、わずかに持ち上げる
    for (std::size_t u = 0; u < n; ++u)
        if (sink[std::size_t(find(std::int32_t(u)))] == 0.0) diag[u] *= 1.0 + 1e-6;
    if (!solve(s, diag, 1.0, rhs, x, cancel)) return HeatField();
    for (std::size_t u = 0; u < n; ++u) {
        const std::size_t r = std::size_t(find(std::int32_t(u)));
        if (sink[r] == 0.0 && heat[r] > 0.0) x[u] = std::numeric_limits<double>::quiet_NaN();
    }
    return fieldOf(p, s, x);
}

HeatHistory riseAfter(const HeatProblem &p, double time_s, int steps, const std::atomic<bool> *cancel)
{
    HeatHistory h;
    System s;
    if (!(time_s > 0.0) || steps < 1 || p.capacity.empty() || !build(p, s)) return h;
    const std::size_t n = s.size();
    for (double m : s.mass) if (!(m > 0.0)) return h;
    // L 安定で 2 次の 2 段 SDIRK。M θ' = b − Kθ
    const double gam = 1.0 - 1.0 / std::sqrt(2.0);
    std::vector<double> x(n, 0.0), diag(n), y(n), r(n), k1, k2;
    h.time.push_back(0.0);
    h.peak.push_back(0.0);
    double t = 0.0;
    for (int q = 1; q <= steps; ++q) {
        const double to = time_s * double(q) * q / (double(steps) * steps);
        const double dt = to - t, a = gam * dt;
        for (std::size_t u = 0; u < n; ++u) diag[u] = s.mass[u] + a * s.diag[u];
        multiply(s, s.diag, 1.0, x, r);
        for (std::size_t u = 0; u < n; ++u) r[u] = s.rhs[u] - r[u];
        if (!solve(s, diag, a, r, k1, cancel)) return HeatHistory();
        for (std::size_t u = 0; u < n; ++u) y[u] = x[u] + (1.0 - gam) * dt * k1[u];
        multiply(s, s.diag, 1.0, y, r);
        for (std::size_t u = 0; u < n; ++u) r[u] = s.rhs[u] - r[u];
        if (k2.empty()) k2 = k1;
        if (!solve(s, diag, a, r, k2, cancel)) return HeatHistory();
        for (std::size_t u = 0; u < n; ++u) x[u] += dt * ((1.0 - gam) * k1[u] + gam * k2[u]);
        t = to;
        h.time.push_back(t);
        h.peak.push_back(n ? *std::max_element(x.begin(), x.end()) : 0.0);
    }
    h.last = fieldOf(p, s, x);
    h.ok = true;
    return h;
}

} // namespace voxel
} // namespace em
} // namespace ofd
