// LineJunction.cpp — 1 点でつながった線路の S パラメータ (詳細は .h)
#include "LineJunction.h"

#include <cmath>
#include <utility>

namespace ofd {
namespace tline {

using cplx = std::complex<double>;

std::vector<cplx> junctionS(const std::vector<JunctionArm> &arms, double zRef,
                            double isolation_ohm)
{
    const size_t n = arms.size();
    if (n < 2 || !(zRef > 0.0) || !(isolation_ohm >= 0.0)) return {};
    const bool iso = isolation_ohm > 0.0;
    // 未知数: 接合点の電圧, 各線路が接合点へ流す電流 ×n, (共通点の電圧)
    const size_t m = n + 1 + (iso ? 1 : 0), w = m + n;
    std::vector<cplx> a(m * w);                 // 右側の n 列は端子ごとの励振
    std::vector<cplx> A(n), B(n);
    const auto at = [&](size_t r, size_t c) -> cplx & { return a[r * w + c]; };
    for (size_t i = 0; i < n; ++i) {
        if (!(std::abs(arms[i].z0) > 0.0)) return {};
        A[i] = std::cosh(arms[i].gammaL);
        const cplx sh = std::sinh(arms[i].gammaL);
        B[i] = arms[i].z0 * sh;
        const cplx C = sh / arms[i].z0;
        const double g = (iso && i > 0) ? 1.0 / isolation_ohm : 0.0;
        // 端子: V + zRef·(線路の電流 + 抵抗の電流) = 励振
        at(i, 0) = A[i] * (1.0 + zRef * g) + zRef * C;
        at(i, 1 + i) = B[i] * (1.0 + zRef * g) + zRef * A[i];
        at(i, m + i) = 1.0;
        at(n, 1 + i) = zRef;                    // 接合点の電流則 (大きさをそろえる)
        if (iso && i > 0) {
            at(i, n + 1) = -zRef * g;
            at(n + 1, 0) += A[i];
            at(n + 1, 1 + i) = B[i];
            at(n + 1, n + 1) -= 1.0;
        }
    }
    for (size_t k = 0; k < m; ++k) {
        size_t p = k;
        for (size_t r = k + 1; r < m; ++r)
            if (std::abs(at(r, k)) > std::abs(at(p, k))) p = r;
        if (!(std::abs(at(p, k)) > 1.0e-300)) return {};
        if (p != k)
            for (size_t c = k; c < w; ++c) std::swap(at(p, c), at(k, c));
        for (size_t r = 0; r < m; ++r) {
            if (r == k) continue;
            const cplx f = at(r, k) / at(k, k);
            for (size_t c = k; c < w; ++c) at(r, c) -= f * at(k, c);
        }
    }
    std::vector<cplx> s(n * n);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j) {
            const cplx v = A[i] * at(0, m + j) / at(0, 0)
                         + B[i] * at(1 + i, m + j) / at(1 + i, 1 + i);
            s[i * n + j] = 2.0 * v - (i == j ? 1.0 : 0.0);
            if (!std::isfinite(s[i * n + j].real()) || !std::isfinite(s[i * n + j].imag()))
                return {};
        }
    return s;
}

} // namespace tline
} // namespace ofd
