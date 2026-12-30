// CavityResponse.cpp — 吸音する壁を持つ直方体の空洞の周波数応答。式は CavityResponse.h。
#include "CavityResponse.h"
#include "Fft.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace ofd {
namespace acoustics {
namespace cavity {

namespace {
const double kPi = 3.14159265358979323846;
typedef std::complex<double> Cplx;

// ψ = cos κy + (a/κ) sin κy。ψ'(0) = aψ(0)、ψ'(L) = −bψ(L) となる κ の式 ×κ
Cplx mismatch(Cplx q, double L, Cplx a, Cplx b, Cplx *slope)
{
    const Cplx c = std::cos(q * L), s = std::sin(q * L);
    *slope = (a + b) * (c - q * L * s) - 2.0 * q * s - (q * q - a * b) * L * c;
    return (a + b) * q * c - (q * q - a * b) * s;
}

struct Axis {
    std::vector<Cplx> q;           // 固有値
    std::vector<Cplx> weight;      // ψ(音源) ψ(受音点) / ∫ψ²
};

// ψ の値。κ = 0 でも割り算にならない形
Cplx shape(Cplx q, Cplx a, double y)
{
    const Cplx x = q * y;
    const Cplx s = std::abs(x) < 1e-4 ? y * (1.0 - x * x / 6.0) : std::sin(x) / q;
    return std::cos(x) + a * s;
}

// ∫ψ²
Cplx squared(Cplx q, Cplx a, double L)
{
    if (std::abs(q * L) < 1e-4) return L + a * L * L + a * a * L * L * L / 3.0;
    const Cplx r = a / q, s = std::sin(q * L), c = std::cos(q * L);
    return 0.5 * L * (1.0 + r * r) + (1.0 - r * r) * s * c / (2.0 * q) + r * s * s / q;
}

bool expand(double L, Cplx a, Cplx b, double src, double rec, int n, Axis *out)
{
    out->q = eigenvalues(L, a, b, n);
    if (out->q.empty()) return false;
    for (const Cplx &q : out->q) out->weight.push_back(shape(q, a, src) * shape(q, a, rec) / squared(q, a, L));
    return true;
}
} // namespace

double absorption(double y)
{
    if (!(y > 0.0)) return 0.0;
    if (y < 1e-3) return 8.0 * y * (1.0 + y * (1.0 + 2.0 * std::log(y)));        // 桁落ちを避ける展開
    const double z = 1.0 / y;                          // Z/ρc
    return 8.0 / (z * z) * (1.0 + z - 1.0 / (1.0 + z) - 2.0 * std::log(1.0 + z));
}

double admittance(double alpha)
{
    const double best = 0.638;
    if (!(alpha > 0.0)) return 0.0;
    if (alpha >= absorption(best)) return best;
    double lo = 0.0, hi = best;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        (absorption(mid) < alpha ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

bool valid(const Box &b)
{
    for (int d = 0; d < 3; ++d) {
        if (!(b.size_m[d] > 0.0) || !(b.size_m[d] < 1e3)) return false;
        for (int e = 0; e < 2; ++e)
            if (!(b.admittance[d][e] >= 0.0) || !(b.admittance[d][e] <= 1.0)) return false;
    }
    return true;
}

std::vector<Cplx> eigenvalues(double L, Cplx a, Cplx b, int n)
{
    std::vector<Cplx> out;
    const double size = std::abs(a + b) * L;
    // 剛い壁の nπ/L から、吸音を少しずつ増やしながら追いかける (飛ぶと同じ固有値を 2 度拾う)
    const int steps = 4 + int(std::ceil(4.0 * size));
    for (int m = 0; m < n; ++m) {
        Cplx q = m * kPi / L;
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / steps;
            const Cplx a1 = a * t, b1 = b * t;
            if (std::abs(a1 + b1) * L < 1e-14) continue;
            if (m == 0 && i == 1) q = std::sqrt((a1 + b1) / L);
            bool done = false;
            for (int it = 0; it < 60 && !done; ++it) {
                Cplx slope;
                const Cplx f = mismatch(q, L, a1, b1, &slope), step = f / slope;
                q -= step;
                done = std::abs(step) * L < 1e-12 * (1.0 + std::abs(q) * L);
            }
            if (!done || !std::isfinite(q.real())) return {};
        }
        out.push_back(q.real() < 0.0 ? -q : q);
    }
    for (std::size_t i = 0; i < out.size(); ++i)       // 同じ値を拾っていないか
        for (std::size_t j = 0; j < i; ++j)
            if (std::abs(out[i] - out[j]) * L < 1e-6) return {};
    return out;
}

Cplx response(const Box &box, double k, const double src[3], const double rec[3], int axis)
{
    const Cplx none(std::numeric_limits<double>::quiet_NaN(), 0.0);
    if (!valid(box) || !(k > 0.0)) return none;
    for (int d = 0; d < 3; ++d)
        if (!(src[d] >= 0.0 && src[d] <= box.size_m[d] && rec[d] >= 0.0 && rec[d] <= box.size_m[d])) return none;
    if (axis < 0) {
        axis = 0;
        for (int d = 1; d < 3; ++d)
            if (std::fabs(src[d] - rec[d]) > std::fabs(src[axis] - rec[axis])) axis = d;
    }
    const double apart = std::fabs(src[axis] - rec[axis]), L = box.size_m[axis];
    if (!(apart >= 0.005 * L)) return none;
    const Cplx jk(0.0, k), a = jk * box.admittance[axis][0], b = jk * box.admittance[axis][1];
    // 届かない波は e^{−√(κ²−k²) 間隔} で消える。10⁻⁷ になるまで足す
    const double reach = std::hypot(k, 16.0 / apart);
    const int one = (axis + 1) % 3, two = (axis + 2) % 3;
    Axis side[2];
    const int dims[2] = { one, two };
    for (int s = 0; s < 2; ++s) {
        const int d = dims[s];
        const int n = 2 + int(std::ceil(reach * box.size_m[d] / kPi));
        if (!expand(box.size_m[d], jk * box.admittance[d][0], jk * box.admittance[d][1], src[d], rec[d], n, &side[s])) return none;
    }
    const double near0 = std::min(src[axis], rec[axis]), near1 = L - std::max(src[axis], rec[axis]);
    // cos(qx) + (w/q) sin(qx) に e^{−mx} を掛けた値 (m は q の虚部の大きさ)
    const auto wave = [](Cplx q, Cplx w, double m, double x) {
        const Cplx up = std::exp(Cplx(0.0, 1.0) * q * x - m * x), down = std::exp(Cplx(0.0, -1.0) * q * x - m * x);
        return 0.5 * (up + down) + w / q * Cplx(0.0, -0.5) * (up - down);
    };
    Cplx sum = 0.0;
    for (std::size_t i = 0; i < side[0].q.size(); ++i)
        for (std::size_t j = 0; j < side[1].q.size(); ++j) {
            const Cplx t = side[0].q[i] * side[0].q[i] + side[1].q[j] * side[1].q[j];
            Cplx q = std::sqrt(k * k - t);
            if (std::abs(q) * L < 1e-7) q = 1e-7 / L;
            const double m = std::fabs(q.imag());
            if (m * apart > 18.0) continue;
            const Cplx up = std::exp(Cplx(0.0, 1.0) * q * L - m * L), down = std::exp(Cplx(0.0, -1.0) * q * L - m * L);
            const Cplx d = (a + b) * 0.5 * (up + down) - (q - a * b / q) * Cplx(0.0, -0.5) * (up - down);
            sum += side[0].weight[i] * side[1].weight[j] * wave(q, a, m, near0) * wave(q, b, m, near1) / d * std::exp(-m * apart);
        }
    return 4.0 * kPi * sum;
}

double panelMode(const Panel &p, int m, int n)
{
    const double x = m * kPi / p.size_m[0], y = n * kPi / p.size_m[1];
    return std::sqrt(p.stiffness_Nm / p.mass_kg_m2) * (x * x + y * y) / (2.0 * kPi);
}

int panelModeCount(const Panel &p, double top)
{
    int count = 0;
    for (int m = 1; panelMode(p, m, 1) <= top; ++m)
        for (int n = 1; panelMode(p, m, n) <= top; ++n)
            if (++count > 1000) return count;
    return count;
}

namespace {
// ∫ ψ(y) sin(μ(y − from)) dy、板の幅 w にわたって。μ = mπ/w
Cplx overlap(Cplx q, Cplx a, double from, double w, int m)
{
    const double mu = m * kPi / w;
    if (std::abs(q) * w < 1e-5) q = 1e-5 / w;
    if (std::abs(q - mu) < 1e-5 * mu || std::abs(q + mu) < 1e-5 * mu)      // 分母が 0 になる所は両側の平均
        return 0.5 * (overlap(q * (1.0 + 1e-4), a, from, w, m) + overlap(q * (1.0 - 1e-4), a, from, w, m));
    const Cplx j(0.0, 1.0);
    const double sign = m % 2 ? -1.0 : 1.0;
    const auto half = [&](Cplx s) { return std::exp(j * s * from) * mu * (1.0 - sign * std::exp(j * s * w)) / (mu * mu - s * s); };
    const Cplx up = half(q), down = half(-q);
    return 0.5 * (up + down) + a / q * Cplx(0.0, -0.5) * (up - down);
}

// 連立 1 次方程式 (部分ピボット選択)。b を答えに書き換える
bool solve(std::vector<Cplx> &a, std::vector<Cplx> &b)
{
    const std::size_t n = b.size();
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = i;
        for (std::size_t r = i + 1; r < n; ++r)
            if (std::norm(a[r * n + i]) > std::norm(a[best * n + i])) best = r;
        if (!(std::norm(a[best * n + i]) > 0.0)) return false;
        if (best != i) {
            for (std::size_t c = i; c < n; ++c) std::swap(a[i * n + c], a[best * n + c]);
            std::swap(b[i], b[best]);
        }
        for (std::size_t r = i + 1; r < n; ++r) {
            const Cplx w = a[r * n + i] / a[i * n + i];
            for (std::size_t c = i + 1; c < n; ++c) a[r * n + c] -= w * a[i * n + c];
            b[r] -= w * b[i];
        }
    }
    for (std::size_t i = n; i-- > 0;) {
        for (std::size_t c = i + 1; c < n; ++c) b[i] -= a[i * n + c] * b[c];
        b[i] /= a[i * n + i];
    }
    return true;
}
} // namespace

Cplx responseWithPanel(const Box &box, const Panel &panel, double f, double c, double rho, const double src[3], const double rec[3], double top)
{
    const Cplx none(std::numeric_limits<double>::quiet_NaN(), 0.0);
    if (!(f > 0.0) || !(c > 0.0) || !(rho > 0.0) || !(panel.mass_kg_m2 > 0.0) || !(panel.stiffness_Nm > 0.0) || !(panel.loss >= 0.0)) return none;
    const double omega = 2.0 * kPi * f, k = omega / c;
    const Cplx direct = response(box, k, src, rec);
    if (!std::isfinite(direct.real())) return none;
    for (int d = 0; d < 2; ++d)
        if (!(panel.from_m[d] >= 0.0) || !(panel.size_m[d] > 0.0) || !(panel.from_m[d] + panel.size_m[d] <= box.size_m[d] * (1.0 + 1e-12))) return none;
    if (panelModeCount(panel, top) < 1 || panelModeCount(panel, top) > 400) return none;
    std::vector<std::pair<int, int>> modes;
    int most[2] = { 0, 0 };
    for (int m = 1; panelMode(panel, m, 1) <= top; ++m)
        for (int n = 1; panelMode(panel, m, n) <= top; ++n) {
            modes.push_back({ m, n });
            most[0] = std::max(most[0], m);
            most[1] = std::max(most[1], n);
        }
    const Cplx j(0.0, 1.0), jk = j * k;
    // 横の 2 方向: 固有関数と板のモードの重なり、音源・受音点での値 (どちらも √∫ψ² で割る)
    struct Side { std::vector<Cplx> q, src, rec, over; std::size_t modes = 0; } side[2];
    for (int d = 0; d < 2; ++d) {
        const Cplx a = jk * box.admittance[d][0], b = jk * box.admittance[d][1];
        const double L = box.size_m[d];
        // 重なりは κ が板の波数を超えると κ⁻² で小さくなる
        const double reach = std::max(k, 2.0 * most[d] * kPi / panel.size_m[d]);
        const int count = 12 + int(std::ceil(reach * L / kPi));
        side[d].q = eigenvalues(L, a, b, count);
        if (side[d].q.empty()) return none;
        side[d].modes = std::size_t(most[d]);
        for (const Cplx &q : side[d].q) {
            const Cplx root = std::sqrt(squared(q, a, L));
            side[d].src.push_back(shape(q, a, src[d]) / root);
            side[d].rec.push_back(shape(q, a, rec[d]) / root);
            for (int m = 1; m <= most[d]; ++m) side[d].over.push_back(overlap(q, a, panel.from_m[d], panel.size_m[d], m) / root);
        }
    }
    // 上下の方向: 板の面から z への 1 次元の応答 u(z)/d。u は床の条件を満たす解
    const Cplx a = jk * box.admittance[2][0], b = jk * box.admittance[2][1];
    const double H = box.size_m[2];
    const auto rise = [&](Cplx t, double z) {
        Cplx q = std::sqrt(k * k - t);
        if (std::abs(q) * H < 1e-7) q = 1e-7 / H;
        const double m = std::fabs(q.imag());
        const auto pair = [&](double x, Cplx *even, Cplx *odd) {
            const Cplx up = std::exp(j * q * x - m * x), down = std::exp(-j * q * x - m * x);
            *even = 0.5 * (up + down);
            *odd = Cplx(0.0, -0.5) * (up - down);
        };
        Cplx even, odd, eh, oh;
        pair(z, &even, &odd);
        pair(H, &eh, &oh);
        return (even + a / q * odd) * std::exp(-m * (H - z)) / ((a + b) * eh - (q - a * b / q) * oh);
    };
    const std::size_t nx = side[0].q.size(), ny = side[1].q.size(), M = side[0].modes, N = side[1].modes;
    std::vector<Cplx> atSrc(M * N), atRec(M * N), wall(nx * N * N);
    for (std::size_t x = 0; x < nx; ++x) {
        std::vector<Cplx> s(N), r(N);
        for (std::size_t y = 0; y < ny; ++y) {
            const Cplx t = side[0].q[x] * side[0].q[x] + side[1].q[y] * side[1].q[y], g = rise(t, H);
            // 届かない成分 (e^{−√(κ²−k²)(H−z)} が 10⁻⁹ 未満) は計算しない
            const double fade = std::fabs(std::sqrt(k * k - t).imag());
            const Cplx gs = fade * (H - src[2]) > 21.0 ? Cplx(0.0) : rise(t, src[2]) * side[0].src[x] * side[1].src[y];
            const Cplx gr = fade * (H - rec[2]) > 21.0 ? Cplx(0.0) : rise(t, rec[2]) * side[0].rec[x] * side[1].rec[y];
            const Cplx *o = &side[1].over[y * N];
            for (std::size_t n = 0; n < N; ++n) {
                s[n] += gs * o[n];
                r[n] += gr * o[n];
                for (std::size_t l = 0; l < N; ++l) wall[(x * N + n) * N + l] += g * o[n] * o[l];
            }
        }
        for (std::size_t m = 0; m < M; ++m)
            for (std::size_t n = 0; n < N; ++n) {
                atSrc[m * N + n] += side[0].over[x * M + m] * s[n];
                atRec[m * N + n] += side[0].over[x * M + m] * r[n];
            }
    }
    // 板の運動: Z v = ∫p ψ、p = 4πG(·, 音源) − jωρ ∫G v (v は外向き)
    const std::size_t size = modes.size();
    std::vector<Cplx> matrix(size * size), v(size);
    const double area = panel.size_m[0] * panel.size_m[1];
    for (std::size_t p = 0; p < size; ++p) {
        const std::size_t m = std::size_t(modes[p].first - 1), n = std::size_t(modes[p].second - 1);
        v[p] = 4.0 * kPi * atSrc[m * N + n];
        for (std::size_t q = 0; q <= p; ++q) {
            const std::size_t m2 = std::size_t(modes[q].first - 1), n2 = std::size_t(modes[q].second - 1);
            Cplx sum = 0.0;
            for (std::size_t x = 0; x < nx; ++x) sum += side[0].over[x * M + m] * side[0].over[x * M + m2] * wall[(x * N + n) * N + n2];
            matrix[p * size + q] = matrix[q * size + p] = j * omega * rho * sum;
        }
        const double own = 2.0 * kPi * panelMode(panel, modes[p].first, modes[p].second);
        matrix[p * size + p] += 0.25 * area * panel.mass_kg_m2 / (j * omega) * (own * own * Cplx(1.0, panel.loss) - omega * omega);
    }
    if (!solve(matrix, v)) return none;
    Cplx p = direct;
    for (std::size_t q = 0; q < size; ++q)
        p -= j * omega * rho * v[q] * atRec[std::size_t(modes[q].first - 1) * N + std::size_t(modes[q].second - 1)];
    return p;
}

std::vector<double> impulse(const std::function<std::complex<double>(double)> &h, double fs, std::size_t length, double low, double high,
                            std::size_t lead)
{
    std::vector<double> out;
    if (!isPowerOfTwo(length) || length < 4 || !(low > 0.0) || !(high > low + 10.0) || !(1.1 * high < 0.5 * fs) || lead >= length) return out;
    const auto ramp = [](double t) { return 0.5 - 0.5 * std::cos(3.14159265358979323846 * std::min(1.0, std::max(0.0, t))); };
    std::vector<std::complex<double>> x(length);
    for (std::size_t i = 1; i < length / 2; ++i) {
        const double f = fs * double(i) / double(length);
        const double pass = ramp((f - low) / 10.0) * ramp((high - f) / (0.1 * high));
        if (!(pass > 0.0)) continue;
        const std::complex<double> v = h(f);
        if (!std::isfinite(v.real()) || !std::isfinite(v.imag())) return out;
        x[i] = pass * v;
        x[length - i] = std::conj(x[i]);
    }
    if (!fftInverse(x)) return out;
    out.resize(length);
    for (std::size_t i = 0; i < length; ++i) out[(i + lead) % length] = x[i].real();
    return out;
}

} // namespace cavity
} // namespace acoustics
} // namespace ofd
