// GeometryInside.cpp — 点が geometry の中にあるか、その点の材料は何か
#include "GeometryInside.h"

#include "Project.h"

#include <algorithm>
#include <cmath>

namespace ofd {

namespace {

// a と b の間 (幅 eps の余裕つき)
bool between(double v, double a, double b, double eps)
{
    return v >= std::min(a, b) - eps && v <= std::max(a, b) + eps;
}

double sq(double v) { return v * v; }

// 軸 d に沿った外接直方体。inside が中に入り得る範囲
void bounds(const Geometry &g, int d, double *lo, double *hi)
{
    const double *q = g.g;
    if (g.shape < 31) { *lo = q[2 * d]; *hi = q[2 * d + 1]; }
    else {
        const int own = (g.shape % 10) - 1;
        const int s = (d - own + 3) % 3;             // 0 = 柱・錐の軸、1・2 = 断面の軸
        if (s == 0) { *lo = q[0]; *hi = q[1]; }
        else if (g.shape < 41) {
            const double *t = q + (s == 1 ? 2 : 5);
            *lo = std::min({ t[0], t[1], t[2] });
            *hi = std::max({ t[0], t[1], t[2] });
        } else {
            const double h = std::max(std::fabs(q[3 + s]), std::fabs(q[5 + s])) / 2;
            *lo = q[1 + s] - h;
            *hi = q[1 + s] + h;
        }
    }
    if (*lo > *hi) std::swap(*lo, *hi);
}

} // namespace

bool insideGeometry(const Geometry &g, const double p[3], double eps)
{
    const double *q = g.g;
    if (g.shape == 1)
        return between(p[0], q[0], q[1], eps) && between(p[1], q[2], q[3], eps) && between(p[2], q[4], q[5], eps);
    if (g.shape == 2 || (g.shape >= 11 && g.shape <= 13)) {
        const int own = g.shape == 2 ? -1 : g.shape - 11;        // 円柱の軸
        double r2 = 0.0;
        for (int d = 0; d < 3; ++d) {
            const double a = q[2 * d], b = q[2 * d + 1];
            if (d == own) { if (!between(p[d], a, b, eps)) return false; continue; }
            const double r = std::fabs(b - a) / 2 + eps;
            if (!(r > 0.0)) return false;
            r2 += sq((p[d] - (a + b) / 2) / r);
        }
        return r2 <= 1.0;
    }
    const int own = (g.shape % 10) - 1;
    if (g.shape < 31 || g.shape > 53 || own < 0 || own > 2) return false;
    const double w = p[own], u = p[(own + 1) % 3], v = p[(own + 2) % 3];
    if (!between(w, q[0], q[1], eps)) return false;
    if (g.shape < 41) {                                          // 三角柱
        double sign = 0.0;
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            const double du = q[2 + j] - q[2 + i], dv = q[5 + j] - q[5 + i];
            const double len = std::hypot(du, dv);
            if (!(len > 0.0)) return false;
            const double away = (du * (v - q[5 + i]) - dv * (u - q[2 + i])) / len;   // 辺からの距離
            if (std::fabs(away) <= eps) continue;
            if (sign * away < 0.0) return false;
            sign = away;
        }
        double lo[2], hi[2];                                     // 辺の延長線の上を除く
        bounds(g, (own + 1) % 3, &lo[0], &hi[0]);
        bounds(g, (own + 2) % 3, &lo[1], &hi[1]);
        return between(u, lo[0], hi[0], eps) && between(v, lo[1], hi[1], eps);
    }
    // 角錐台・円錐台。厚さ 0 なら底面の寸法
    const double f = std::fabs(q[1] - q[0]) > eps ? std::min(std::max((w - q[0]) / (q[1] - q[0]), 0.0), 1.0) : 0.0;
    const double hu = std::fabs(q[4] + f * (q[6] - q[4])) / 2 + eps, hv = std::fabs(q[5] + f * (q[7] - q[5])) / 2 + eps;
    if (g.shape < 51) return std::fabs(u - q[2]) <= hu && std::fabs(v - q[3]) <= hv;
    return hu > 0.0 && hv > 0.0 && sq((u - q[2]) / hu) + sq((v - q[3]) / hv) <= 1.0;
}

std::vector<int> cellMaterials(const Project &p, const std::vector<double> &x, const std::vector<double> &y,
                               const std::vector<double> &z)
{
    if (x.size() < 2 || y.size() < 2 || z.size() < 2) return {};
    const std::vector<double> *ax[3] = { &x, &y, &z };
    const std::size_t n[3] = { x.size() - 1, y.size() - 1, z.size() - 1 };
    const double eps = 1e-9 * (std::fabs(x.back() - x.front()) + std::fabs(y.back() - y.front())
                             + std::fabs(z.back() - z.front()));
    std::vector<int> out(n[0] * n[1] * n[2], 0);
    for (const Geometry &g : p.geometries()) {
        std::size_t lo[3], hi[3];                                // 中心が外接直方体に入るセル
        for (int d = 0; d < 3; ++d) {
            double a, b;
            bounds(g, d, &a, &b);
            const std::vector<double> &c = *ax[d];
            lo[d] = 0;
            while (lo[d] < n[d] && (c[lo[d]] + c[lo[d] + 1]) / 2 < a - eps) ++lo[d];
            hi[d] = lo[d];
            while (hi[d] < n[d] && (c[hi[d]] + c[hi[d] + 1]) / 2 <= b + eps) ++hi[d];
        }
        for (std::size_t i = lo[0]; i < hi[0]; ++i) for (std::size_t j = lo[1]; j < hi[1]; ++j)
            for (std::size_t k = lo[2]; k < hi[2]; ++k) {
                const double c[3] = { (x[i] + x[i + 1]) / 2, (y[j] + y[j + 1]) / 2, (z[k] + z[k + 1]) / 2 };
                if (insideGeometry(g, c, eps)) out[(i * n[1] + j) * n[2] + k] = g.materialId;
            }
    }
    return out;
}

} // namespace ofd
