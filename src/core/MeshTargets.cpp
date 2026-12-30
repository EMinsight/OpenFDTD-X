// MeshTargets.cpp — 仕様は MeshTargets.h
#include "MeshTargets.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace ofd {

namespace {

// [lo, hi] に掛かるセルの最大幅。掛からなければ 0
double widestCell(const MeshAxis &m, double lo, double hi)
{
    double w = 0.0;
    for (int i = 0; i < m.divs.size(); ++i) {
        const double d = (m.nodes[i + 1] - m.nodes[i]) / m.divs[i];
        // 面が節点に乗っているだけの隣の区間は数えない (丸めの余裕つき)
        const double eps = 1e-6 * d;
        if (hi > m.nodes[i] + eps && lo < m.nodes[i + 1] - eps) w = std::max(w, d);
    }
    return w;
}

// x の左右のセル幅 (領域の端では片側だけ 0)
void cellsBeside(const MeshAxis &m, double x, double *left, double *right)
{
    *left = *right = 0.0;
    for (int i = 0; i < m.divs.size(); ++i) {
        const double d = (m.nodes[i + 1] - m.nodes[i]) / m.divs[i];
        const double eps = 1e-6 * d;
        if (x > m.nodes[i] + eps && x <= m.nodes[i + 1] + eps) *left = d;
        if (x >= m.nodes[i] - eps && x < m.nodes[i + 1] - eps) *right = d;
    }
}

bool isRound(int shape, int axis)
{
    if (shape == 2) return true;
    if (shape >= 11 && shape <= 13) return axis != shape - 11;
    if (shape >= 51 && shape <= 53) return axis != shape - 51;
    return false;
}

bool validMesh(const MeshAxis mesh[3])
{
    return mesh[0].isValid() && mesh[1].isValid() && mesh[2].isValid();
}

} // namespace

bool unitBounds(const Geometry &g, int axis, double *lo, double *hi)
{
    if (axis < 0 || axis > 2) return false;
    double a = 0.0, b = 0.0;
    const int fam = g.shape / 10, own = g.shape % 10 - 1;
    if ((fam == 4 || fam == 5) && own >= 0 && own <= 2 && axis != own) {
        // 錐: 断面の中心 ± 両端の寸法の大きい方の半分
        const int k = (axis == (own + 1) % 3) ? 0 : 1;
        const double h = 0.5 * std::max(std::fabs(g.g[4 + k]), std::fabs(g.g[6 + k]));
        a = g.g[2 + k] - h;
        b = g.g[2 + k] + h;
    } else {
        int idx[3];
        const int n = Geometry::coordIndices(g.shape, axis, idx);
        if (n < 2) return false;
        a = b = g.g[idx[0]];
        for (int i = 1; i < n; ++i) {
            a = std::min(a, g.g[idx[i]]);
            b = std::max(b, g.g[idx[i]]);
        }
    }
    if (lo) *lo = a;
    if (hi) *hi = b;
    return true;
}

double relativeIndex(const QVector<Material> &mats, int materialId, double freqHz,
                     bool acoustic, double refSpeed)
{
    const int i = materialId - 2;                // 0 = 空気, 1 = 完全導体
    if (i < 0 || i >= mats.size()) return 1.0;
    const Material &m = mats[i];
    if (acoustic)
        return m.soundSpeed > 0.0 && refSpeed > 0.0 ? refSpeed / m.soundSpeed : 1.0;
    std::complex<double> eps(m.epsr, 0.0);
    double mu = m.amur;
    if (m.type == 2) {
        const std::complex<double> den(m.be, 2.0 * std::acos(-1.0) * freqHz * m.ce);
        eps = m.einf;
        if (std::abs(den) > 0.0) eps += m.ae / den;
        mu = 1.0;
    }
    if (!(eps.real() > 0.0) || !(mu > 0.0)) return 1.0;
    return std::sqrt(eps * mu).real();
}

MeshTargets detectMeshTargets(const QVector<Geometry> &units,
                              const QVector<Material> &mats,
                              const MeshAxis mesh[3], const MeshTargetOptions &o)
{
    MeshTargets t;
    if (!validMesh(mesh)) return t;
    const auto add = [&t](int a, double lo, double hi, double ratio) {
        RefineSpan s;
        s.lo = lo;
        s.hi = hi;
        s.ratio = ratio;
        t.spans[a].push_back(s);
    };
    for (const Geometry &g : units) {
        double lo[3], hi[3];
        bool ok = true;
        for (int a = 0; a < 3; ++a) ok = ok && unitBounds(g, a, &lo[a], &hi[a]);
        if (!ok) continue;

        if (o.edges && g.shape != 2) {
            bool hit = false;
            for (int a = 0; a < 3; ++a) {
                if (isRound(g.shape, a)) continue;
                for (const double x : { lo[a], hi[a] }) {
                    double l = 0.0, r = 0.0;
                    cellsBeside(mesh[a], x, &l, &r);
                    // 解析領域の端にある面は、そこで切れているだけで縁ではない
                    if (!(l > 0.0) || !(r > 0.0)) continue;
                    add(a, x - l, x + r, o.ratio);
                    hit = true;
                    if (lo[a] == hi[a]) break;
                }
            }
            if (hit) ++t.edges;
        }
        if (o.curves) {
            bool hit = false;
            for (int a = 0; a < 3; ++a)
                if (isRound(g.shape, a) && hi[a] > lo[a]) {
                    add(a, lo[a], hi[a], o.ratio);
                    hit = true;
                }
            if (hit) ++t.curves;
        }
        if (o.thin && g.shape == 1) {
            bool hit = false;
            for (int a = 0; a < 3; ++a) {
                const double d = hi[a] - lo[a], w = widestCell(mesh[a], lo[a], hi[a]);
                if (d > 0.0 && d < 2.0 * w * (1.0 - 1e-6)) {
                    add(a, lo[a], hi[a], o.ratio);
                    hit = true;
                }
            }
            if (hit) ++t.thin;
        }
        if (o.highIndex && o.freqHz > 0.0 && o.lambdaDiv > 0) {
            const double n = relativeIndex(mats, g.materialId, o.freqHz, o.acoustic,
                                           o.speed);
            if (n > 1.0 + 1e-9) {
                const double want = o.speed / (o.freqHz * n * o.lambdaDiv);
                bool hit = false;
                for (int a = 0; a < 3; ++a) {
                    const double r = widestCell(mesh[a], lo[a], hi[a]) / want;
                    if (r > 1.0 + 1e-6) {
                        add(a, lo[a], hi[a], std::ceil(r - 1e-6));
                        hit = true;
                    }
                }
                if (hit) ++t.highIndex;
            }
        }
    }
    return t;
}

QVector<MeshViolation> meshViolations(const QVector<Geometry> &units,
                                      const QVector<Material> &mats,
                                      const MeshAxis mesh[3],
                                      const MeshTargetOptions &o)
{
    QVector<MeshViolation> out;
    if (!validMesh(mesh) || !(o.freqHz > 0.0) || o.lambdaDiv <= 0) return out;
    const double lambda = o.speed / o.freqHz;
    const auto judge = [&](int unit, double cell, double n) {
        if (!(cell > 0.0)) return;
        MeshViolation v;
        v.unit = unit;
        v.cellsPerLambda = lambda / n / cell;
        if (v.cellsPerLambda < o.lambdaDiv * (1.0 - 1e-6)) out.push_back(v);
    };
    double cell = 0.0;
    for (int a = 0; a < 3; ++a)
        cell = std::max(cell, widestCell(mesh[a], mesh[a].min(), mesh[a].max()));
    judge(-1, cell, 1.0);
    for (int u = 0; u < units.size(); ++u) {
        const double n = relativeIndex(mats, units[u].materialId, o.freqHz,
                                       o.acoustic, o.speed);
        if (!(n > 1.0 + 1e-9)) continue;         // 背景と同じ以下なら背景で見ている
        double c = 0.0;
        for (int a = 0; a < 3; ++a) {
            double lo = 0.0, hi = 0.0;
            if (unitBounds(units[u], a, &lo, &hi) && hi > lo)
                c = std::max(c, widestCell(mesh[a], lo, hi));
        }
        judge(u, c, n);
    }
    return out;
}

} // namespace ofd
