// Ringdown.cpp
#include "Ringdown.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace ofd {
namespace optics {

namespace {

using Cd = std::complex<double>;
const double kPi = 3.14159265358979323846;

struct Matrix {
    int r = 0, c = 0;
    std::vector<Cd> v;
    Matrix(int rows, int cols) : r(rows), c(cols), v(size_t(rows) * size_t(cols)) {}
    Cd &operator()(int i, int j) { return v[size_t(i) * size_t(c) + size_t(j)]; }
    const Cd &operator()(int i, int j) const { return v[size_t(i) * size_t(c) + size_t(j)]; }
};

// エルミート行列の固有値と固有ベクトル (列)。ヤコビ法
std::vector<double> hermitian(Matrix &a, Matrix &vec)
{
    const int n = a.r;
    for (int i = 0; i < n; ++i) vec(i, i) = 1.0;
    for (int sweep = 0; sweep < 60; ++sweep) {
        double off = 0.0, diag = 0.0;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) (i == j ? diag : off) += std::norm(a(i, j));
        if (off <= 1e-30 * diag) break;
        for (int p = 0; p < n; ++p)
            for (int q = p + 1; q < n; ++q) {
                const double m = std::abs(a(p, q));
                if (m == 0.0) continue;
                const Cd phase = a(p, q) / m;
                const double theta = (a(q, q).real() - a(p, p).real()) / (2.0 * m);
                const double t = (theta < 0.0 ? -1.0 : 1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0), s = t * c;
                for (int k = 0; k < n; ++k) {            // 列
                    const Cd x = a(k, p), y = a(k, q) * std::conj(phase);
                    a(k, p) = c * x - s * y;
                    a(k, q) = s * x + c * y;
                    const Cd u = vec(k, p), w = vec(k, q) * std::conj(phase);
                    vec(k, p) = c * u - s * w;
                    vec(k, q) = s * u + c * w;
                }
                for (int k = 0; k < n; ++k) {            // 行
                    const Cd x = a(p, k), y = a(q, k) * phase;
                    a(p, k) = c * x - s * y;
                    a(q, k) = s * x + c * y;
                }
            }
    }
    std::vector<double> w;
    for (int i = 0; i < n; ++i) w.push_back(a(i, i).real());
    return w;
}

// 一般の複素行列の固有値。ヘッセンベルグ形にしてから、ずらし付き QR 法
bool eigenvalues(Matrix a, std::vector<Cd> &out)
{
    const int n = a.r;
    const auto rotate = [&a](int i, int j, int col, Cd &c, Cd &s) {     // a(j, col) を消す回転
        const double h = std::sqrt(std::norm(a(i, col)) + std::norm(a(j, col)));
        c = h > 0.0 ? a(i, col) / h : Cd(1.0);
        s = h > 0.0 ? a(j, col) / h : Cd(0.0);
    };
    const auto left = [&a](int i, int j, Cd c, Cd s, int from, int to) {
        for (int k = from; k < to; ++k) {
            const Cd x = a(i, k), y = a(j, k);
            a(i, k) = std::conj(c) * x + std::conj(s) * y;
            a(j, k) = -s * x + c * y;
        }
    };
    const auto right = [&a](int i, int j, Cd c, Cd s, int to) {
        for (int k = 0; k < to; ++k) {
            const Cd x = a(k, i), y = a(k, j);
            a(k, i) = x * c + y * s;
            a(k, j) = -x * std::conj(s) + y * std::conj(c);
        }
    };
    for (int col = 0; col + 2 < n; ++col)
        for (int row = n - 1; row > col + 1; --row) {
            Cd c, s;
            rotate(row - 1, row, col, c, s);
            left(row - 1, row, c, s, 0, n);
            right(row - 1, row, c, s, n);
        }
    out.clear();
    for (int m = n, tries = 0; m > 0;) {
        if (m == 1) { out.push_back(a(0, 0)); break; }
        int l = m - 1;
        while (l > 0 && std::abs(a(l, l - 1)) > 1e-15 * (std::abs(a(l, l)) + std::abs(a(l - 1, l - 1)))) --l;
        if (l == m - 1) {
            out.push_back(a(m - 1, m - 1));
            --m;
            tries = 0;
            continue;
        }
        if (l > 0) a(l, l - 1) = 0.0;
        if (++tries > 200) return false;
        const Cd p = a(m - 2, m - 2), q = a(m - 1, m - 1), half = 0.5 * (p - q);
        const Cd root = std::sqrt(half * half + a(m - 2, m - 1) * a(m - 1, m - 2));
        const Cd e1 = q + half + root, e2 = q + half - root;
        Cd shift = std::abs(e1 - q) < std::abs(e2 - q) ? e1 : e2;
        if (tries % 20 == 0) shift += std::abs(a(m - 1, m - 2));         // 同じ所を回り続けないように
        for (int i = l; i < m; ++i) a(i, i) -= shift;
        std::vector<Cd> cs, sn;
        for (int i = l; i + 1 < m; ++i) {
            Cd c, s;
            rotate(i, i + 1, i, c, s);
            left(i, i + 1, c, s, i, m);
            cs.push_back(c);
            sn.push_back(s);
        }
        for (int i = l; i + 1 < m; ++i) right(i, i + 1, cs[size_t(i - l)], sn[size_t(i - l)], std::min(m, i + 2));
        for (int i = l; i < m; ++i) a(i, i) += shift;
    }
    return true;
}

// 最小二乗 a·x = b を修正グラム・シュミットで解く
std::vector<Cd> leastSquares(Matrix a, std::vector<Cd> b)
{
    const int n = a.c;
    Matrix r(n, n);
    std::vector<Cd> x(static_cast<size_t>(n));
    for (int j = 0; j < n; ++j) {
        double h = 0.0;
        for (int i = 0; i < a.r; ++i) h += std::norm(a(i, j));
        h = std::sqrt(h);
        r(j, j) = h;
        for (int i = 0; i < a.r && h > 0.0; ++i) a(i, j) /= h;
        for (int k = j + 1; k < n; ++k) {
            Cd d = 0.0;
            for (int i = 0; i < a.r; ++i) d += std::conj(a(i, j)) * a(i, k);
            r(j, k) = d;
            for (int i = 0; i < a.r; ++i) a(i, k) -= d * a(i, j);
        }
        Cd d = 0.0;
        for (int i = 0; i < a.r; ++i) d += std::conj(a(i, j)) * b[size_t(i)];
        x[size_t(j)] = d;
        for (int i = 0; i < a.r; ++i) b[size_t(i)] -= d * a(i, j);
    }
    for (int j = n - 1; j >= 0; --j) {
        for (int k = j + 1; k < n; ++k) x[size_t(j)] -= r(j, k) * x[size_t(k)];
        x[size_t(j)] = std::abs(r(j, j)) > 0.0 ? x[size_t(j)] / r(j, j) : Cd(0.0);
    }
    return x;
}

} // namespace

std::vector<RingMode> ringdown(const std::vector<std::vector<double>> &v, double dt, double lo, double hi, double start, double floor)
{
    std::vector<RingMode> out;
    if (v.empty() || !(dt > 0.0) || !(lo > 0.0) || !(hi > lo) || !(start >= 0.0)) return out;
    const double fm = 0.5 * (lo + hi);
    // 帯域の 2.5 倍で間引く。前後 2 点ぶんのハン窓が、折り返す周波数を落とす
    const long step = std::max(1L, long(1.0 / (2.5 * (hi - lo)) / dt));
    std::vector<double> window(size_t(4 * step + 1));
    double sum = 0.0;
    for (size_t i = 0; i < window.size(); ++i) sum += window[i] = 0.5 * (1.0 - std::cos(2.0 * kPi * double(i) / double(4 * step)));
    const long total = long(v.front().size());
    long at = std::max(2 * step, long(std::ceil(start / dt)) + 2 * step);
    std::vector<std::vector<Cd>> z(v.size());
    for (; at + 2 * step < total; at += step)
        for (size_t p = 0; p < v.size(); ++p) {
            if (long(v[p].size()) != total) return {};
            Cd s = 0.0;
            for (long i = -2 * step; i <= 2 * step; ++i)
                s += v[p][size_t(at + i)] * window[size_t(i + 2 * step)] * std::polar(1.0, 2.0 * kPi * std::fmod(fm * dt * double(at + i), 1.0));
            z[p].push_back(s / sum);
        }
    if (z.front().size() > 400) for (auto &s : z) s.resize(400);           // これ以上は遅いだけで良くならない
    const int count = int(z.front().size()), len = std::min(80, count / 2);
    if (len < 6) return out;

    Matrix g(len, len), cross(len, len);                 // Y0^H Y0 と Y0^H Y1
    for (const auto &s : z)
        for (int i = 0; i + len < count; ++i)
            for (int x = 0; x < len; ++x)
                for (int y = 0; y < len; ++y) {
                    g(x, y) += std::conj(s[size_t(i + x)]) * s[size_t(i + y)];
                    cross(x, y) += std::conj(s[size_t(i + x)]) * s[size_t(i + y + 1)];
                }
    Matrix vec(len, len);
    const std::vector<double> w = hermitian(g, vec);
    const double most = *std::max_element(w.begin(), w.end());
    if (!(most > 0.0)) return out;
    std::vector<int> keep;
    for (int i = 0; i < len; ++i)
        if (w[size_t(i)] > 1e-8 * most) keep.push_back(i);                 // 特異値で 1e-4
    const int n = int(keep.size());
    Matrix a(n, n);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
            Cd s = 0.0;
            for (int x = 0; x < len; ++x) {
                Cd t = 0.0;
                for (int y = 0; y < len; ++y) t += cross(x, y) * vec(y, keep[size_t(j)]);
                s += std::conj(vec(x, keep[size_t(i)])) * t;
            }
            a(i, j) = s / w[size_t(keep[size_t(i)])];
        }
    std::vector<Cd> pole;
    if (!eigenvalues(a, pole)) return out;
    pole.erase(std::remove_if(pole.begin(), pole.end(), [](const Cd &p) { return !(std::abs(p) > 1e-3) || !(std::abs(p) < 1.2); }), pole.end());
    if (pole.empty()) return out;

    std::vector<double> power(pole.size());
    for (const auto &s : z) {
        Matrix m(count, int(pole.size()));
        for (int j = 0; j < m.c; ++j) {
            Cd x = 1.0;
            for (int i = 0; i < count; ++i, x *= pole[size_t(j)]) m(i, j) = x;
        }
        const std::vector<Cd> x = leastSquares(m, s);
        for (size_t j = 0; j < x.size(); ++j) power[j] += std::norm(x[j]);
    }
    const double gap = double(step) * dt, span = gap * double(count - 1);
    double top = 0.0;
    for (size_t j = 0; j < pole.size(); ++j) {
        RingMode r;
        r.freq = fm - std::arg(pole[j]) / (2.0 * kPi * gap);
        if (r.freq < lo || r.freq > hi) continue;
        const double rate = -std::log(std::abs(pole[j])) / gap;
        const double limit = 0.005 / span;               // 計算した時間で 0.5 % しか減らない
        if (rate < -limit) continue;                     // 増えていくものは共振ではない
        r.atLeast = rate < limit;
        r.q = kPi * r.freq / std::max(rate, limit);
        double pass = 0.0;                               // 窓が帯域の端ほど弱めるぶんを戻す
        for (long i = -2 * step; i <= 2 * step; ++i) pass += window[size_t(i + 2 * step)] * std::cos(2.0 * kPi * (r.freq - fm) * dt * double(i));
        r.amplitude = std::sqrt(power[j]) * sum / pass;
        top = std::max(top, r.amplitude);
        out.push_back(r);
    }
    for (RingMode &r : out) r.amplitude /= top;
    out.erase(std::remove_if(out.begin(), out.end(), [floor](const RingMode &r) { return !(r.amplitude >= floor); }), out.end());
    std::sort(out.begin(), out.end(), [](const RingMode &x, const RingMode &y) { return x.freq < y.freq; });
    return out;
}

} // namespace optics
} // namespace ofd
