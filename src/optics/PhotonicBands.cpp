// PhotonicBands.cpp
#include "PhotonicBands.h"

#include "../core/Bessel.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <thread>
#include <utility>

namespace ofd {
namespace optics {

namespace {

constexpr double kPi = 3.14159265358979323846;
const double kRoot3 = std::sqrt(3.0);

struct Vec { double x, y; };

// 逆格子の基本ベクトル [1/a]
void reciprocal(int lattice, Vec *b1, Vec *b2)
{
    if (lattice == 1) { *b1 = { 2.0 * kPi, 0.0 }; *b2 = { 0.0, 2.0 * kPi }; return; }
    *b1 = { 2.0 * kPi, -2.0 * kPi / kRoot3 };
    *b2 = { 0.0, 4.0 * kPi / kRoot3 };
}

struct Wave { int i, j; Vec g; };

// 単位セルを cx×cy 個並べた大きなセルでは、逆格子の間隔が 1/cx, 1/cy になる。stretch はセルの高さの倍率
std::vector<Wave> waves(int lattice, double cutoff, int cx = 1, int cy = 1, double stretch = 1.0)
{
    Vec b1, b2;
    reciprocal(lattice, &b1, &b2);
    const double limit = cutoff * std::hypot(b2.x, b2.y) * (1.0 + 1e-9);
    b1 = { b1.x / cx, b1.y / cx / stretch };
    b2 = { b2.x / cy, b2.y / cy / stretch };
    const int n = int(std::ceil(cutoff * cx * 1.2)) + 1, m = int(std::ceil(cutoff * cy * 1.2 * std::max(1.0, stretch))) + 1;   // 斜めの格子でも取りこぼさない
    std::vector<Wave> out;
    for (int i = -n; i <= n; ++i)
        for (int j = -m; j <= m; ++j) {
            const Vec g{ i * b1.x + j * b2.x, i * b1.y + j * b2.y };
            if (std::hypot(g.x, g.y) <= limit) out.push_back({ i, j, g });
        }
    return out;
}

// 円の並びのフーリエ係数。原点は反転の中心 (ハニカムは隣り合う 2 つの円の中点)
struct Circles {
    double r, touching, area, dy;
    int    count;
    explicit Circles(const PhotonicCrystal &c)
        : r(c.rOverA), touching(std::max(phcTouchingRadius(c.lattice), c.rOverA)),
          area(c.lattice == 1 ? 1.0 : 0.5 * kRoot3), dy(0.5 / kRoot3), count(c.lattice == 2 ? 2 : 1) {}
    // 円 1 つの係数 → 並び全体の係数
    double sum(const Vec &g) const { return count == 2 ? 2.0 * std::cos(g.y * dy) / area : 1.0 / area; }
    // 円の内側が in、外側が out の関数
    double step(const Vec &g, double in, double out) const
    {
        return (std::hypot(g.x, g.y) * r < 1e-9 ? out : 0.0) + (in - out) * disk(g) * sum(g);
    }
    double disk(const Vec &g) const        // 円 1 つ
    {
        const double q = std::hypot(g.x, g.y) * r;
        return kPi * r * r * (q < 1e-9 ? 1.0 : 2.0 * bessel::j1(q) / q);
    }
    // 円の境界の法線 n の n·nᵀ に、境界で 1、中心と隣の円との中間で 0 になる重みを掛けたもの。
    // 積分は g の長さだけで決まるので、長さごとに 1 回だけ計算する
    std::map<long long, std::pair<double, double>> radial;
    std::pair<double, double> integrals(double q) const
    {
        double s0 = 0.0, s2 = 0.0;
        const auto add = [&](double from, double to, bool inside) {
            if (!(to > from)) return;
            const int n = 2 * (16 + int(q * (to - from)));          // シンプソン則
            const double h = (to - from) / n;
            for (int i = 0; i <= n; ++i) {
                const double rho = from + i * h, t = double(i) / n, w = t * t * (3.0 - 2.0 * t);
                const double c = (i == 0 || i == n ? 1.0 : i % 2 ? 4.0 : 2.0) * h / 3.0 * rho * (inside ? w : 1.0 - w);
                s0 += c * bessel::jn(0, q * rho);
                s2 += c * bessel::jn(2, q * rho);
            }
        };
        add(0.0, r, true);
        add(r, touching, false);
        return { s0, s2 };
    }
    void normal(const Vec &g, double *xx, double *yy, double *xy)
    {
        const double q = std::hypot(g.x, g.y);
        const auto at = radial.try_emplace(std::llround(q * q * 1000.0));
        if (at.second) at.first->second = integrals(q);
        const auto [s0, s2] = at.first->second;
        const double cos2 = q > 0.0 ? (g.x * g.x - g.y * g.y) / (q * q) : 0.0;
        const double sin2 = q > 0.0 ? 2.0 * g.x * g.y / (q * q) : 0.0;
        const double f = kPi * sum(g);
        *xx = f * (s0 - cos2 * s2);
        *yy = f * (s0 + cos2 * s2);
        *xy = -f * sin2 * s2;
    }
};

template <class F> void parallel(int jobs, int threads, F f)
{
    std::atomic<int> next{ 0 };
    const auto work = [&] { for (int j = next++; j < jobs; j = next++) f(j); };
    std::vector<std::thread> pool;
    for (int t = 1; t < std::min(threads, jobs); ++t) pool.emplace_back(work);
    work();
    for (std::thread &t : pool) t.join();
}

// x 方向に並んだ円の列の間隔
double rowPitch(int lattice) { return lattice == 1 ? 1.0 : 0.5 * kRoot3; }

// 正定値の対称行列の逆行列 (コレスキー分解)
bool invert(std::vector<double> &a, int n)
{
    for (int j = 0; j < n; ++j) {
        double *rj = &a[size_t(j) * n];
        for (int k = 0; k < j; ++k) rj[j] -= rj[k] * rj[k];
        if (!(rj[j] > 0.0)) return false;
        rj[j] = std::sqrt(rj[j]);
        for (int i = j + 1; i < n; ++i) {
            double *ri = &a[size_t(i) * n];
            double s = ri[j];
            for (int k = 0; k < j; ++k) s -= ri[k] * rj[k];
            ri[j] = s / rj[j];
        }
    }
    // L の逆 (下三角、列ごとでなく行で持つ)
    std::vector<double> inv(size_t(n) * n, 0.0);
    for (int i = 0; i < n; ++i) {
        const double *li = &a[size_t(i) * n];
        double *vi = &inv[size_t(i) * n];
        for (int k = 0; k < i; ++k) {
            const double *vk = &inv[size_t(k) * n];
            for (int j = 0; j <= k; ++j) vi[j] -= li[k] * vk[j];
        }
        for (int j = 0; j < i; ++j) vi[j] /= li[i];
        vi[i] = 1.0 / li[i];
    }
    std::fill(a.begin(), a.end(), 0.0);
    for (int k = 0; k < n; ++k) {
        const double *vk = &inv[size_t(k) * n];
        for (int i = 0; i <= k; ++i)
            for (int j = 0; j <= i; ++j) a[size_t(i) * n + j] += vk[i] * vk[j];
    }
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < i; ++j) a[size_t(j) * n + i] = a[size_t(i) * n + j];
    return true;
}

} // namespace

double phcTouchingRadius(int lattice) { return lattice == 2 ? 0.5 / kRoot3 : 0.5; }

bool isValidCrystal(const PhotonicCrystal &c)
{
    return c.lattice >= 0 && c.lattice <= 2 && std::isfinite(c.epsCircle) && std::isfinite(c.epsBack)
        && c.epsCircle > 0.0 && c.epsBack > 0.0
        && c.rOverA > 0.0 && c.rOverA <= phcTouchingRadius(c.lattice) * (1.0 + 1e-9);
}

int phcPlaneWaves(int lattice, double cutoff) { return int(waves(lattice, cutoff).size()); }

PhcPath phcPath(int lattice, int perSegment)
{
    Vec p[4] = { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } };
    PhcPath out;
    if (lattice == 1) {
        p[1] = { kPi, 0.0 };
        p[2] = { kPi, kPi };
        out.name = { "Γ", "X", "M", "Γ" };
    } else {
        p[1] = { 0.0, 2.0 * kPi / kRoot3 };
        p[2] = { 2.0 * kPi / 3.0, 2.0 * kPi / kRoot3 };
        out.name = { "Γ", "M", "K", "Γ" };
    }
    // 点の間隔をほぼそろえる (最長の辺が perSegment 等分)
    double longest = 0.0;
    for (int s = 0; s < 3; ++s) longest = std::max(longest, std::hypot(p[s + 1].x - p[s].x, p[s + 1].y - p[s].y));
    double at = 0.0;
    for (int s = 0; s < 3; ++s) {
        const double len = std::hypot(p[s + 1].x - p[s].x, p[s + 1].y - p[s].y);
        const int n = std::max(1, int(std::ceil(perSegment * len / longest - 1e-9)));
        out.corner.push_back(int(out.x.size()));
        for (int i = 0; i < n; ++i) {
            const double t = double(i) / n;
            out.x.push_back(at + t * len);
            out.kx.push_back(p[s].x + t * (p[s + 1].x - p[s].x));
            out.ky.push_back(p[s].y + t * (p[s + 1].y - p[s].y));
        }
        at += len;
    }
    out.corner.push_back(int(out.x.size()));
    out.x.push_back(at);
    out.kx.push_back(0.0);
    out.ky.push_back(0.0);
    return out;
}

std::vector<double> symmetricEigenvalues(std::vector<double> &a, int n)
{
    // ハウスホルダー変換で 3 重対角にし (下三角だけを使う)、陰的 QL 法で固有値を求める
    std::vector<double> d(n, 0.0), e(n, 0.0), p(n, 0.0);
    for (int i = n - 1; i >= 1; --i) {
        double *v = &a[size_t(i) * n];
        double scale = 0.0;
        for (int k = 0; k < i; ++k) scale = std::max(scale, std::fabs(v[k]));
        d[i] = v[i];
        if (i == 1 || scale == 0.0) { e[i] = v[i - 1]; continue; }
        double h = 0.0;
        for (int k = 0; k < i; ++k) { v[k] /= scale; h += v[k] * v[k]; }
        const double f = v[i - 1], g = f >= 0.0 ? -std::sqrt(h) : std::sqrt(h);
        e[i] = scale * g;
        h -= f * g;
        v[i - 1] = f - g;
        std::fill(p.begin(), p.begin() + i, 0.0);
        for (int r = 0; r < i; ++r) {                  // p = A v (下三角から)
            const double *row = &a[size_t(r) * n];
            const double vr = v[r];
            double s = row[r] * vr;
            for (int k = 0; k < r; ++k) { s += row[k] * v[k]; p[k] += row[k] * vr; }
            p[r] += s;
        }
        double vp = 0.0;
        for (int k = 0; k < i; ++k) { p[k] /= h; vp += v[k] * p[k]; }
        const double half = 0.5 * vp / h;
        for (int k = 0; k < i; ++k) p[k] -= half * v[k];
        for (int r = 0; r < i; ++r) {
            double *row = &a[size_t(r) * n];
            const double vr = v[r], pr = p[r];
            for (int k = 0; k <= r; ++k) row[k] -= vr * p[k] + pr * v[k];
        }
    }
    if (n > 0) d[0] = a[0];
    for (int i = 1; i < n; ++i) e[i - 1] = e[i];
    if (n > 0) e[n - 1] = 0.0;
    for (int l = 0; l < n; ++l) {
        for (int iter = 0; iter < 60; ++iter) {
            int m = l;
            for (; m < n - 1; ++m) {
                const double dd = std::fabs(d[m]) + std::fabs(d[m + 1]);
                if (std::fabs(e[m]) <= 1e-16 * dd) break;
            }
            if (m == l) break;
            double g = (d[l + 1] - d[l]) / (2.0 * e[l]);
            double r = std::hypot(g, 1.0);
            g = d[m] - d[l] + e[l] / (g + std::copysign(r, g));
            double s = 1.0, c = 1.0, q = 0.0;
            int i = m - 1;
            for (; i >= l; --i) {
                double f = s * e[i];
                const double b = c * e[i];
                r = std::hypot(f, g);
                e[i + 1] = r;
                if (r == 0.0) { d[i + 1] -= q; e[m] = 0.0; break; }
                s = f / r;
                c = g / r;
                g = d[i + 1] - q;
                r = (d[i] - g) * s + 2.0 * c * b;
                q = s * r;
                d[i + 1] = g + q;
                g = c * r - b;
            }
            if (r == 0.0 && i >= l) continue;
            d[l] -= q;
            e[l] = g;
            e[m] = 0.0;
        }
    }
    std::sort(d.begin(), d.end());
    return d;
}

PhcBandSet phcBands(const PhotonicCrystal &c, const PhcPath &path, int bands, double cutoff, int threads)
{
    PhcBandSet out;
    const std::vector<Wave> g = waves(c.lattice, cutoff);
    const int n = int(g.size());
    if (!isValidCrystal(c) || bands < 1 || bands > n) return out;
    // 係数は逆格子点の差だけで決まるので、差ごとに 1 回だけ計算する
    int span = 0;
    for (const Wave &w : g) span = std::max({ span, std::abs(w.i), std::abs(w.j) });
    const int side = 4 * span + 1;
    struct Coefficient { bool known = false; double eps, inv, xx, yy, xy; };
    std::vector<Coefficient> table(size_t(side) * side);
    Circles circles(c);
    const size_t size = size_t(n) * n;
    std::vector<double> eta(size), diff(size), nxx(size), nyy(size), nxy(size);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
            Coefficient &f = table[size_t(g[i].i - g[j].i + 2 * span) * side + (g[i].j - g[j].j + 2 * span)];
            if (!f.known) {
                const Vec d{ g[i].g.x - g[j].g.x, g[i].g.y - g[j].g.y };
                f.known = true;
                f.eps = circles.step(d, c.epsCircle, c.epsBack);
                f.inv = circles.step(d, 1.0 / c.epsCircle, 1.0 / c.epsBack);
                circles.normal(d, &f.xx, &f.yy, &f.xy);
            }
            const size_t at = size_t(i) * n + j;
            eta[at] = f.eps;
            diff[at] = f.inv;
            nxx[at] = f.xx;
            nyy[at] = f.yy;
            nxy[at] = f.xy;
        }
    if (!invert(eta, n)) return out;
    // H 偏光の電場は、境界に沿う成分と、垂直な成分とで連続する量が違う (E と D)。沿う成分には
    // ε の行列の逆、垂直な成分には 1/ε の行列を使うと、少ない平面波で収束する (Li の規則)
    for (size_t i = 0; i < size; ++i) diff[i] -= eta[i];
    for (std::vector<double> *m : { &nxx, &nyy, &nxy }) {
        std::vector<double> t(size, 0.0);
        for (int i = 0; i < n; ++i)
            for (int k = 0; k < n; ++k) {
                const double v = 0.5 * diff[size_t(i) * n + k];
                const double *row = &(*m)[size_t(k) * n];
                for (int j = 0; j < n; ++j) t[size_t(i) * n + j] += v * row[j];
            }
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) (*m)[size_t(i) * n + j] = t[size_t(i) * n + j] + t[size_t(j) * n + i];
    }

    const int points = int(path.x.size());
    out.e.resize(points);
    out.h.resize(points);
    std::atomic<int> next{ 0 };
    const auto work = [&] {
        std::vector<double> m(size_t(n) * n);
        std::vector<Vec> k(n);
        std::vector<double> len(n);
        for (int job = next++; job < 2 * points; job = next++) {
            const int p = job / 2;
            const bool ePol = job % 2 == 0;
            for (int i = 0; i < n; ++i) {
                k[i] = { path.kx[p] + g[i].g.x, path.ky[p] + g[i].g.y };
                len[i] = std::hypot(k[i].x, k[i].y);
            }
            for (int i = 0; i < n; ++i)
                for (int j = 0; j <= i; ++j) {
                    const size_t at = size_t(i) * n + j;
                    if (ePol) { m[at] = len[i] * eta[at] * len[j]; continue; }
                    m[at] = eta[at] * (k[i].x * k[j].x + k[i].y * k[j].y)      // 電束は (ky, −kx) の向き
                          + nxx[at] * k[i].y * k[j].y + nyy[at] * k[i].x * k[j].x
                          - nxy[at] * (k[i].y * k[j].x + k[i].x * k[j].y);
                }
            std::vector<double> w = symmetricEigenvalues(m, n);
            w.resize(size_t(bands));
            for (double &v : w) v = std::sqrt(std::max(v, 0.0)) / (2.0 * kPi);
            (ePol ? out.e : out.h)[size_t(p)] = std::move(w);
        }
    };
    const int count = std::max(1, std::min(threads, 2 * points));
    std::vector<std::thread> pool;
    for (int t = 1; t < count; ++t) pool.emplace_back(work);
    work();
    for (std::thread &t : pool) t.join();
    return out;
}

std::vector<PhcGap> phcGaps(const std::vector<std::vector<double>> &bands, double minRatio)
{
    std::vector<PhcGap> out;
    if (bands.empty()) return out;
    for (size_t b = 0; b + 1 < bands.front().size(); ++b) {
        PhcGap g;
        g.below = int(b) + 1;
        g.hi = 1e300;
        for (const std::vector<double> &k : bands) {
            g.lo = std::max(g.lo, k[b]);
            g.hi = std::min(g.hi, k[b + 1]);
        }
        if (g.hi > g.lo && g.ratio() > minRatio) out.push_back(g);
    }
    return out;
}

std::vector<PhcGap> phcCommonGaps(const std::vector<PhcGap> &e, const std::vector<PhcGap> &h, double minRatio)
{
    std::vector<PhcGap> out;
    for (const PhcGap &a : e)
        for (const PhcGap &b : h) {
            const PhcGap g{ a.below, std::max(a.lo, b.lo), std::min(a.hi, b.hi) };
            if (g.hi > g.lo && g.ratio() > minRatio) out.push_back(g);
        }
    return out;
}

// ── 欠陥を入れた大きなセル ──
// 点欠陥 (中央の円) は x = 0 と y = 0 の鏡に対して対称なので、平面波を cos / sin の積に
// 組み直すと、行列は (x の偶奇) × (y の偶奇) の 4 つに分かれる。線欠陥 (x 方向の 1 列) は
// x 方向の波数を持つので、分かれるのは y の偶奇の 2 つだけ。

namespace {

using Matrix = std::vector<double>;      // 行優先

struct Folded {
    struct Rep { int i, j; Vec g; double norm; };       // gx ≥ 0, gy ≥ 0 の代表。norm = 1/√(動かさない鏡の数)
    std::vector<Rep> rep;
    std::vector<int> member[4];                         // 組 (x が奇 = 1、y が奇 = 2) に入る代表
};

int character(int set, int s) { return ((set & s & 1) ? -1 : 1) * ((set & s & 2) ? -1 : 1); }

// a·b (n×m と m×k)
Matrix multiply(const Matrix &a, const Matrix &b, size_t n, size_t m, size_t k)
{
    Matrix c(n * k, 0.0);
    for (size_t i = 0; i < n; ++i)
        for (size_t l = 0; l < m; ++l) {
            const double v = a[i * m + l];
            const double *from = &b[l * k];
            double *to = &c[i * k];
            for (size_t j = 0; j < k; ++j) to[j] += v * from[j];
        }
    return c;
}

// (a − shift) x = b を解く (部分ピボット選択)。a は壊れる
void solveShifted(Matrix &a, double shift, std::vector<double> &x)
{
    const size_t n = x.size();
    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; ++i) { a[i * n + i] -= shift; order[i] = i; }
    for (size_t c = 0; c < n; ++c) {
        size_t best = c;
        for (size_t i = c + 1; i < n; ++i)
            if (std::fabs(a[order[i] * n + c]) > std::fabs(a[order[best] * n + c])) best = i;
        std::swap(order[c], order[best]);
        double *pivot = &a[order[c] * n];
        if (std::fabs(pivot[c]) < 1e-13) pivot[c] = 1e-13;    // 固有値そのものなので 0 に近い
        for (size_t i = c + 1; i < n; ++i) {
            double *row = &a[order[i] * n];
            const double f = row[c] / pivot[c];
            row[c] = f;
            if (f != 0.0) for (size_t j = c + 1; j < n; ++j) row[j] -= f * pivot[j];
        }
    }
    // 2 回の反復で十分に収束する (最初の右辺は全成分が 0 でない)
    for (int round = 0; round < 2; ++round) {
        std::vector<double> y(n);
        for (size_t i = 0; i < n; ++i) {
            const double *row = &a[order[i] * n];
            double v = x[order[i]];
            for (size_t j = 0; j < i; ++j) v -= row[j] * y[j];
            y[i] = v;
        }
        for (size_t i = n; i-- > 0;) {
            const double *row = &a[order[i] * n];
            double v = y[i];
            for (size_t j = i + 1; j < n; ++j) v -= row[j] * x[j];
            x[i] = v / row[i];
        }
        double norm = 0.0;
        for (double v : x) norm = std::max(norm, std::fabs(v));
        for (double &v : x) v /= norm;
    }
}

// 円の並びのうち、大きなセルごとに原点の 1 つだけ半径が違う結晶。cx = 1 なら x 方向の 1 列
// になる。width は、その列を挟む両側の列の間隔の倍率 (cx = 1 のときだけ 1 以外にできる)
struct SuperCell {
    int cx, cy, mirrors;                 // mirrors: 使う鏡 (1 = x、2 = y の和)
    int lattice, count = 0;              // count = 平面波の数
    int si = 0, sj = 0;
    Folded f;
    Matrix eta[4], diff[4], xx[4], yy[4], xy[4];

    double width, stretch;
    SuperCell(int lattice_, int cx_, int cy_, double cutoff, double width_ = 1.0)
        : cx(cx_), cy(cy_), mirrors(cx_ == cy_ ? 3 : 2), lattice(lattice_), width(width_), stretch(1.0 + 2.0 * (width_ - 1.0) / cy_)
    {
        const std::vector<Wave> all = waves(lattice, cutoff, cx, cy, stretch);
        count = int(all.size());
        for (const Wave &w : all) {
            si = std::max(si, std::abs(w.i));
            sj = std::max(sj, std::abs(w.j));
            const int gy = lattice == 1 ? w.j : 2 * w.j - w.i * (cy / cx);
            if (((mirrors & 1) && w.i < 0) || gy < 0) continue;
            const bool x0 = (mirrors & 1) && w.i == 0, y0 = gy == 0;
            for (int set = 0; set < 4; ++set)
                if (!(set & ~mirrors) && !(x0 && (set & 1)) && !(y0 && (set & 2))) f.member[set].push_back(int(f.rep.size()));
            f.rep.push_back({ w.i, w.j, w.g, 1.0 / std::sqrt((x0 ? 2.0 : 1.0) * (y0 ? 2.0 : 1.0)) });
        }
    }
    bool uses(int set) const { return !(set & ~mirrors); }
    size_t size(int set) const { return f.member[set].size(); }
    size_t at(int i, int j) const { return size_t(i + 2 * si) * size_t(4 * sj + 1) + size_t(j + 2 * sj); }
    // 鏡 s (1 = x を反転、2 = y を反転) で写した波
    void mirrored(int s, int i, int j, int *mi, int *mj) const
    {
        if (s & 1) { if (lattice != 1) j -= i; i = -i; }        // 点欠陥だけ (cx = cy)
        if (s & 2) j = lattice == 1 ? -j : i * (cy / cx) - j;
        *mi = i;
        *mj = j;
    }
    // 行は組 row、列は組 col の行列 (対称な量は row = col、xy は両方の偶奇が逆の組どうし)
    Matrix block(const std::vector<double> &t, int row, int col) const
    {
        const std::vector<int> &ra = f.member[row], &rb = f.member[col];
        Matrix m(ra.size() * rb.size());
        for (size_t b = 0; b < rb.size(); ++b)
            for (int s = 0; s < 4; ++s) {
                if (!uses(s)) continue;
                const Folded::Rep &q = f.rep[size_t(rb[b])];
                int mi, mj;
                mirrored(s, q.i, q.j, &mi, &mj);
                const double sign = character(col, s) * q.norm;
                for (size_t a = 0; a < ra.size(); ++a) {
                    const Folded::Rep &p = f.rep[size_t(ra[a])];
                    m[a * rb.size() + b] += sign * p.norm * t[at(p.i - mi, p.j - mj)];
                }
            }
        return m;
    }
    // 微分すると偶奇が入れ替わる: ∂x で組 dx、∂y で組 dy へ移る (x の鏡を使わなければ ∂x では移らない)
    int dx(int set) const { return set ^ (mirrors & 1); }
    int dy(int set) const { return set ^ 2; }

    // 波数によらない部分。needH = H 偏光も解く
    bool build(const PhotonicCrystal &c, double defectROverA, double cutoff, bool needH, int threads)
    {
        // 係数: 原点の円 + ほかの円すべて
        std::vector<double> table[5];        // ε, 1/ε, n·nᵀ の xx, yy, xy
        for (auto &t : table) t.assign(size_t(4 * si + 1) * size_t(4 * sj + 1), 0.0);
        Vec b1, b2;
        reciprocal(lattice, &b1, &b2);
        const double longest = 2.0 * cutoff * std::hypot(b2.x, b2.y) * (1.0 + 1e-6);
        Circles host(c), defect(c);
        defect.r = defectROverA;
        // 法線の重みが、いちばん近い隣の円の縁に届かないようにする
        const double skew = lattice == 1 ? 0.0 : 0.5, pitch = rowPitch(lattice);
        const double apart = std::min(1.0, std::hypot(skew, width * pitch));
        host.touching = std::max(host.r, std::min(host.touching, defect.r > 0.0 ? apart - defect.r : 2.0 * width * pitch - host.r));
        defect.touching = std::max(defect.r, std::min(defect.touching, apart - host.r));
        const double one = 1.0 / (double(cx) * cy * stretch);            // Circles::sum に 1/面積 が入っている
        const double deps = c.epsCircle - c.epsBack, dinv = 1.0 / c.epsCircle - 1.0 / c.epsBack;
        for (int i = -2 * si; i <= 2 * si; ++i)
            for (int j = -2 * sj; j <= 2 * sj; ++j) {
                const Vec g{ i * b1.x / cx + j * b2.x / cy, (i * b1.y / cx + j * b2.y / cy) / stretch };
                if (std::hypot(g.x, g.y) > longest) continue;
                const size_t k = at(i, j);
                // 原点以外の円の位置の和。幅を変えなければ、結晶全体 (cx, cy の倍数の波だけ残る) から原点を引いたもの
                double others = i % cx == 0 && j % cy == 0 ? double(cx) * cy - 1.0 : -1.0;
                if (width != 1.0) {
                    others = 0.0;
                    for (int row = 1; row < cy; ++row) others += std::cos(g.x * skew * row + g.y * pitch * (row + width - 1.0));
                }
                const double fill = one * host.sum(g) * (host.disk(g) * others + defect.disk(g));
                const bool zero = i == 0 && j == 0;
                table[0][k] = (zero ? c.epsBack : 0.0) + deps * fill;
                table[1][k] = (zero ? 1.0 / c.epsBack : 0.0) + dinv * fill;
                if (!needH) continue;
                double n[3], d[3] = { 0.0, 0.0, 0.0 };
                host.normal(g, &n[0], &n[1], &n[2]);
                if (defectROverA > 0.0) defect.normal(g, &d[0], &d[1], &d[2]);
                for (int q = 0; q < 3; ++q) table[2 + q][k] = one * (n[q] * others + d[q]);
            }
        std::atomic<bool> ok{ true };
        parallel(4, threads, [&](int set) {
            if (!uses(set)) return;
            eta[set] = block(table[0], set, set);
            if (!invert(eta[set], int(size(set)))) { ok = false; return; }
            if (!needH) return;
            diff[set] = block(table[1], set, set);
            for (size_t i = 0; i < diff[set].size(); ++i) diff[set][i] -= eta[set][i];
        });
        if (!ok || !needH) return ok;
        parallel(4, threads, [&](int set) {
            if (!uses(set)) return;
            const int sx = dx(set), sy = dy(set);
            const size_t nx = size(sx), ny = size(sy);
            xx[set] = multiply(diff[sy], block(table[2], sy, sy), ny, ny, ny);
            yy[set] = multiply(diff[sx], block(table[3], sx, sx), nx, nx, nx);
            const Matrix nxy = block(table[4], sy, sx);
            xy[set] = multiply(diff[sy], nxy, ny, ny, nx);
            const Matrix right = multiply(nxy, diff[sx], ny, nx, nx);
            for (size_t i = 0; i < right.size(); ++i) xy[set][i] = 0.5 * (xy[set][i] + right[i]);
        });
        return true;
    }

    double length(int set, size_t a, double kx) const
    {
        const Vec &g = f.rep[size_t(f.member[set][a])].g;
        return std::hypot(g.x + kx, g.y);
    }
    // 固有値が (ωa/c)² の対称行列。kx は x の鏡を使わないときだけ 0 以外にできる
    Matrix matrix(bool e, int set, double kx = 0.0) const
    {
        const std::vector<int> &mine = f.member[set];
        const size_t n = mine.size();
        Matrix m(n * n, 0.0);
        if (e) {
            std::vector<double> len(n);
            for (size_t a = 0; a < n; ++a) len[a] = length(set, a, kx);
            for (size_t a = 0; a < n; ++a)
                for (size_t b = 0; b < n; ++b) m[a * n + b] = len[a] * eta[set][a * n + b] * len[b];
            return m;
        }
        const int sx = dx(set), sy = dy(set);
        const size_t nx = size(sx), ny = size(sy);
        const Matrix &mx = xx[set], &my = yy[set], &mc = xy[set];
        std::vector<int> ax(f.rep.size(), -1), ay(f.rep.size(), -1);
        for (size_t i = 0; i < nx; ++i) ax[size_t(f.member[sx][i])] = int(i);
        for (size_t i = 0; i < ny; ++i) ay[size_t(f.member[sy][i])] = int(i);
        for (size_t a = 0; a < n; ++a)
            for (size_t b = 0; b < n; ++b) {
                Vec p = f.rep[size_t(mine[a])].g, q = f.rep[size_t(mine[b])].g;
                p.x += kx;
                q.x += kx;
                const int pa = ax[size_t(mine[a])], pb = ax[size_t(mine[b])], qa = ay[size_t(mine[a])], qb = ay[size_t(mine[b])];
                double v = 0.0;
                if (qa >= 0 && qb >= 0)
                    v += p.y * q.y * (eta[sy][qa * ny + qb] + 0.5 * (mx[qa * ny + qb] + mx[qb * ny + qa]));
                if (pa >= 0 && pb >= 0)
                    v += p.x * q.x * (eta[sx][pa * nx + pb] + 0.5 * (my[pa * nx + pb] + my[pb * nx + pa]));
                if (qa >= 0 && pb >= 0) v -= p.y * q.x * mc[qa * nx + pb];
                if (pa >= 0 && qb >= 0) v -= p.x * q.y * mc[qb * nx + pa];
                m[a * n + b] = v;
            }
        return m;
    }
};

double toFrequency(double eigenvalue) { return std::sqrt(std::max(eigenvalue, 0.0)) / (2.0 * kPi); }

bool usable(const PhotonicCrystal &c, double defectROverA, int cells, double cutoff)
{
    return isValidCrystal(c) && c.lattice != 2 && cells >= 2 && cutoff >= 1.0
        && defectROverA >= 0.0 && defectROverA <= phcTouchingRadius(c.lattice) * (1.0 + 1e-9);
}

// 欠陥が無いときの最も低いギャップ
void lowestGaps(const PhotonicCrystal &c, double cutoff, int threads, PhcGap *gapE, PhcGap *gapH)
{
    const int bands = std::min(8, phcPlaneWaves(c.lattice, cutoff));
    const PhcBandSet bulk = phcBands(c, phcPath(c.lattice, 12), bands, cutoff, threads);
    const auto e = phcGaps(bulk.e, 0.02), h = phcGaps(bulk.h, 0.02);   // 狭いギャップは平面波の数で動く
    if (!e.empty()) *gapE = e.front();
    if (!h.empty()) *gapH = h.front();
}

} // namespace

PhcDefect phcDefectModes(const PhotonicCrystal &c, double defectROverA, int cells, double cutoff,
                         int threads, int grid, double half)
{
    PhcDefect out;
    if (!usable(c, defectROverA, cells, cutoff)) return out;
    lowestGaps(c, cutoff, threads, &out.gapE, &out.gapH);
    SuperCell cell(c.lattice, cells, cells, cutoff);
    const Folded &f = cell.f;
    out.waves = cell.count;
    out.valid = true;
    if (!out.gapE.below && !out.gapH.below) return out;
    if (!cell.build(c, defectROverA, cutoff, out.gapH.below > 0, threads)) { out.valid = false; return out; }

    std::vector<PhcMode> found[8];
    parallel(8, threads, [&](int job) {
        const int set = job % 4;
        const bool e = job < 4;
        const PhcGap &gap = e ? out.gapE : out.gapH;
        const std::vector<int> &mine = f.member[set];
        const size_t n = mine.size();
        if (!gap.below || n == 0) return;
        const Matrix m = cell.matrix(e, set);
        Matrix work = m;
        const double margin = 0.02 * (gap.hi - gap.lo);
        for (double w : symmetricEigenvalues(work, int(n))) {
            const double freq = toFrequency(w);
            if (freq < gap.lo + margin || freq > gap.hi - margin) continue;
            PhcMode mode;
            mode.e = e;
            mode.oddX = set & 1;
            mode.oddY = set & 2;
            mode.freq = freq;
            std::vector<double> x(n);
            for (size_t i = 0; i < n; ++i) x[i] = 1.0 / (1.0 + double(i % 7));
            work = m;
            solveShifted(work, w, x);
            if (e) {                                            // E = η |K| F / ω²
                std::vector<double> y(n, 0.0);
                for (size_t a = 0; a < n; ++a)
                    for (size_t b = 0; b < n; ++b) y[a] += cell.eta[set][a * n + b] * cell.length(set, b, 0.0) * x[b];
                x = y;
            }
            double norm = 0.0;
            for (double v : x) norm += v * v;
            // 位置 (x, y) の場。平均の |場|² が 1 になる大きさ
            const auto at = [&](double px, double py) {
                double v = 0.0;
                for (size_t a = 0; a < n; ++a) {
                    const Folded::Rep &p = f.rep[size_t(mine[a])];
                    v += x[a] * p.norm * (mode.oddX ? std::sin(p.g.x * px) : std::cos(p.g.x * px)) * (mode.oddY ? std::sin(p.g.y * py) : std::cos(p.g.y * py));
                }
                return 2.0 * v / std::sqrt(norm);
            };
            const int steps = 48;                               // 1/4 の円を中点則で
            const double h = 1.5 / steps;
            double sum = 0.0;
            for (int i = 0; i < steps; ++i)
                for (int j = 0; j < steps; ++j) {
                    const double px = (i + 0.5) * h, py = (j + 0.5) * h;
                    if (px * px + py * py < 2.25) { const double v = at(px, py); sum += v * v; }
                }
            mode.inside = 4.0 * sum * h * h / (double(cells) * cells * (c.lattice == 1 ? 1.0 : 0.5 * kRoot3));
            if (grid > 1) {
                mode.field.assign(size_t(grid) * grid, 0.0);
                double top = 0.0;
                for (int j = 0; j <= (grid - 1) / 2; ++j)        // 残りは偶奇から写す
                    for (int i = 0; i <= (grid - 1) / 2; ++i) {
                        const double v = at(-half + 2.0 * half * i / (grid - 1), -half + 2.0 * half * j / (grid - 1));
                        const int ri = grid - 1 - i, rj = grid - 1 - j;
                        const double fx = mode.oddX ? -1.0 : 1.0, fy = mode.oddY ? -1.0 : 1.0;
                        mode.field[size_t(rj) * grid + ri] = fx * fy * v;
                        mode.field[size_t(rj) * grid + i] = fy * v;
                        mode.field[size_t(j) * grid + ri] = fx * v;
                        mode.field[size_t(j) * grid + i] = v;
                        top = std::max(top, std::fabs(v));
                    }
                if (top > 0.0) for (double &v : mode.field) v /= top;
            }
            found[job].push_back(std::move(mode));
        }
    });
    for (auto &list : found)
        for (PhcMode &mode : list) out.modes.push_back(std::move(mode));
    std::stable_sort(out.modes.begin(), out.modes.end(), [](const PhcMode &a, const PhcMode &b) { return a.freq < b.freq; });
    return out;
}

double phcMinWidth(const PhotonicCrystal &c, double rowROverA)
{
    const double pitch = rowPitch(c.lattice), skew = c.lattice == 1 ? 0.0 : 0.5;
    const double facing = c.rOverA / pitch;                      // 向かい合う両側の円が触れる
    const double reach = c.rOverA + rowROverA;                   // 間の列の円に触れる
    if (!(rowROverA > 0.0) || reach <= skew) return facing;
    return std::max(facing, std::sqrt(reach * reach - skew * skew) / pitch);
}

PhcWaveguide phcWaveguide(const PhotonicCrystal &c, double rowROverA, int rows, double cutoff, int points, int threads, double width,
                          bool fields)
{
    PhcWaveguide out;
    if (!usable(c, rowROverA, rows, cutoff) || points < 3 || !(width > 0.0 && width <= 3.0)
        || width < std::min(1.0, phcMinWidth(c, rowROverA)) * (1.0 - 1e-9)) return out;
    lowestGaps(c, cutoff, threads, &out.gap[0], &out.gap[1]);
    SuperCell cell(c.lattice, 1, rows, cutoff, width);
    out.waves = cell.count;
    out.valid = true;
    out.height = rowPitch(c.lattice) * rows * cell.stretch;
    out.between = 2.0 * width * rowPitch(c.lattice);
    for (int k = 0; k < points; ++k) out.k.push_back(0.5 * k / (points - 1));
    if (!out.gap[0].below && !out.gap[1].below) return out;
    if (!cell.build(c, rowROverA, cutoff, out.gap[1].below > 0, threads)) { out.valid = false; return out; }

    // 結晶そのものの波が居る範囲 (列に沿った波数ごと)。列に垂直な波数は、大きなセルが取る値を含む刻みで
    const int bands = std::max(out.gap[0].below, out.gap[1].below) + 1;
    const double period = c.lattice == 1 ? 2.0 * kPi : 4.0 * kPi / kRoot3;
    PhcPath path;
    for (double k : out.k)
        for (int q = 0; q <= rows; ++q) {
            path.kx.push_back(2.0 * kPi * k);
            path.ky.push_back(0.5 * period * q / rows);
            path.x.push_back(0.0);
        }
    const PhcBandSet bulk = phcBands(c, path, bands, cutoff, threads);
    for (int pol = 0; pol < 2; ++pol) {
        const int below = out.gap[pol].below;
        if (!below) continue;
        const auto &all = pol == 0 ? bulk.e : bulk.h;
        for (int k = 0; k < points; ++k) {
            double lo = 0.0, hi = 1e300;
            for (int q = 0; q <= rows; ++q) {
                const std::vector<double> &b = all[size_t(k) * size_t(rows + 1) + size_t(q)];
                lo = std::max(lo, b[size_t(below) - 1]);
                hi = std::min(hi, b[size_t(below)]);
            }
            out.lo[pol].push_back(lo);
            out.hi[pol].push_back(hi);
        }
    }

    // 同じ偶奇のバンドは交わらないので、低い方からの番号で k をまたいでつながる
    std::vector<std::vector<double>> values(size_t(4 * points));
    parallel(4 * points, threads, [&](int job) {
        const int kind = job / points, pol = kind / 2, set = (kind % 2) * 2;
        if (!out.gap[pol].below) return;
        Matrix m = cell.matrix(pol == 0, set, 2.0 * kPi * out.k[size_t(job % points)]);
        std::vector<double> w = symmetricEigenvalues(m, int(cell.size(set)));
        w.resize(std::min(w.size(), size_t(bands + 1) * size_t(rows)));     // ギャップより上は要らない
        for (double &v : w) v = toFrequency(v);
        values[size_t(job)] = std::move(w);
    });
    for (int kind = 0; kind < 4; ++kind) {
        const int pol = kind / 2;
        if (!out.gap[pol].below) continue;
        const auto *v = &values[size_t(kind * points)];
        for (size_t b = 0; b < v[0].size(); ++b) {
            PhcGuide g;
            g.e = pol == 0;
            g.odd = kind % 2;
            bool any = false;
            for (int k = 0; k < points; ++k) {
                const double lo = out.lo[pol][size_t(k)], hi = out.hi[pol][size_t(k)], margin = 0.02 * (hi - lo);
                g.freq.push_back(v[k][b]);
                g.guided.push_back(g.freq.back() > lo + margin && g.freq.back() < hi - margin);
                any = any || g.guided.back();
            }
            if (any) out.guides.push_back(std::move(g));
        }
    }
    if (!fields) return out;
    for (int odd = 0; odd < 2; ++odd)
        for (int a : cell.f.member[2 * odd]) {
            out.gx[odd].push_back(cell.f.rep[size_t(a)].g.x);
            out.gy[odd].push_back(cell.f.rep[size_t(a)].g.y);
        }
    for (PhcGuide &g : out.guides) g.wave.resize(size_t(points));
    parallel(int(out.guides.size()) * points, threads, [&](int job) {
        PhcGuide &g = out.guides[size_t(job / points)];
        const size_t k = size_t(job % points);
        if (!g.guided[k]) return;
        const int set = g.odd ? 2 : 0;
        const size_t n = cell.size(set);
        const double kx = 2.0 * kPi * out.k[k], w = 2.0 * kPi * g.freq[k];
        Matrix m = cell.matrix(g.e, set, kx);
        std::vector<double> x(n);
        for (size_t i = 0; i < n; ++i) x[i] = 1.0 / (1.0 + double(i % 7));
        solveShifted(m, w * w, x);
        if (g.e) {                                              // E = η |K| F / ω²
            std::vector<double> y(n, 0.0);
            for (size_t a = 0; a < n; ++a)
                for (size_t b = 0; b < n; ++b) y[a] += cell.eta[set][a * n + b] * cell.length(set, b, kx) * x[b];
            x = y;
        }
        for (size_t a = 0; a < n; ++a) x[a] *= cell.f.rep[size_t(cell.f.member[set][a])].norm;
        g.wave[k] = std::move(x);
    });
    return out;
}

PhcGuideField phcGuideField(const PhcWaveguide &w, const PhcGuide &g, int at, int grid, double half)
{
    PhcGuideField out;
    if (at < 0 || size_t(at) >= g.wave.size() || g.wave[size_t(at)].empty() || grid < 2) return out;
    const std::vector<double> &c = g.wave[size_t(at)], &gx = w.gx[g.odd], &gy = w.gy[g.odd];
    // x 方向の波数はごく少ないので、y ごとに先にまとめる
    std::map<long, std::vector<size_t>> columns;
    for (size_t a = 0; a < c.size(); ++a) columns[std::lround(gx[a] / (2.0 * kPi))].push_back(a);
    const auto collect = [&](double y) {
        std::vector<std::pair<double, double>> f;               // x 方向の波数と係数
        for (const auto &[i, list] : columns) {
            double v = 0.0;
            for (size_t a : list) v += c[a] * (g.odd ? std::sin(gy[a] * y) : std::cos(gy[a] * y));
            f.push_back({ 2.0 * kPi * (w.k[size_t(at)] + double(i)), v });
        }
        return f;
    };
    // 列に沿った 1 周期の |場|² の平均は、係数の 2 乗の和
    const auto power = [&](double to) {
        const int n = 200;
        double sum = 0.0;
        for (int j = 0; j < n; ++j)
            for (const auto &q : collect((j + 0.5) * to / n)) sum += q.second * q.second;
        return sum * to / n;
    };
    out.inside = power(0.5 * w.between) / power(0.5 * w.height);
    const size_t n = size_t(grid);
    std::vector<double> re(n * n), im(n * n);
    double top = 0.0, sumRe = 0.0, sumIm = 0.0;
    for (size_t j = 0; j < n; ++j) {
        const auto f = collect(-half + 2.0 * half * double(j) / double(n - 1));
        for (size_t i = 0; i < n; ++i) {
            const double x = -half + 2.0 * half * double(i) / double(n - 1);
            double r = 0.0, m = 0.0;
            for (const auto &q : f) { r += q.second * std::cos(q.first * x); m += q.second * std::sin(q.first * x); }
            re[j * n + i] = r;
            im[j * n + i] = m;
            top = std::max(top, std::hypot(r, m));
            sumRe += r * r;
            sumIm += m * m;
        }
    }
    if (!(top > 0.0)) return {};
    // ゾーンの端では定在波になり、実部か虚部のどちらかが 0 になるので、大きいほうの瞬間を出す
    out.snapshot = sumRe >= sumIm ? re : im;
    out.amplitude.resize(n * n);
    for (size_t q = 0; q < n * n; ++q) {
        out.snapshot[q] /= top;
        out.amplitude[q] = std::hypot(re[q], im[q]) / top;
    }
    return out;
}

double phcGroupIndex(const PhcWaveguide &w, const PhcGuide &g, int at)
{
    if (at < 1 || at + 1 >= int(w.k.size())) return 0.0;             // 端では対称性から群速度が 0
    const double df = g.freq[size_t(at) + 1] - g.freq[size_t(at) - 1];
    return df == 0.0 ? 0.0 : (w.k[size_t(at) + 1] - w.k[size_t(at) - 1]) / df;
}

} // namespace optics
} // namespace ofd
