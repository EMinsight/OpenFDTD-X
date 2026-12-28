// CavityResponse.cpp — 吸音する壁を持つ直方体の空洞の周波数応答。式は CavityResponse.h。
#include "CavityResponse.h"
#include "Fft.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

bool expand(double L, Cplx a, Cplx b, double src, double rec, int n, Axis *out)
{
    out->q = eigenvalues(L, a, b, n);
    if (out->q.empty()) return false;
    for (const Cplx &q : out->q) {
        Cplx square;
        if (std::abs(q * L) < 1e-4) {
            square = L + a * L * L + a * a * L * L * L / 3.0;
        } else {
            const Cplx r = a / q, s = std::sin(q * L), c = std::cos(q * L);
            square = 0.5 * L * (1.0 + r * r) + (1.0 - r * r) * s * c / (2.0 * q) + r * s * s / q;
        }
        out->weight.push_back(shape(q, a, src) * shape(q, a, rec) / square);
    }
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
