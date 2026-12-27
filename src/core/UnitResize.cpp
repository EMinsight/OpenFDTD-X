// UnitResize.cpp — 仕様は UnitResize.h
#include "UnitResize.h"

#include "Geometry.h"
#include "Project.h"

#include <algorithm>
#include <cmath>

namespace ofd {

namespace {

// 面の番号 {小さい側, 大きい側} が入っている g[] の位置。持たなければ false
bool extentIndices(int shape, int axis, int *a, int *b)
{
    switch (shape) {
    case 1: case 2: case 11: case 12: case 13:
        *a = 2 * axis;
        *b = 2 * axis + 1;
        return true;
    case 31: case 32: case 33:
    case 41: case 42: case 43:
    case 51: case 52: case 53:
        if (axis != shape % 10 - 1) return false;   // 断面の向き
        *a = 0;
        *b = 1;
        return true;
    }
    return false;
}

} // namespace

bool unitExtent(const Geometry &g, int axis, double *lo, double *hi)
{
    int a = 0, b = 0;
    if (axis < 0 || axis > 2 || !extentIndices(g.shape, axis, &a, &b)) return false;
    const double l = std::min(g.g[a], g.g[b]);
    const double h = std::max(g.g[a], g.g[b]);
    if (!(h > l)) return false;
    if (lo) *lo = l;
    if (hi) *hi = h;
    return true;
}

ResizeResult resizeUnit(Project &p, int unit, int axis, double size_m,
                        ResizeAnchor anchor)
{
    ResizeResult r;
    const auto fail = [&r](ResizeError e) { r.error = e; return r; };

    if (unit < 0 || unit >= p.geometries().size() || axis < 0 || axis > 2)
        return fail(ResizeError::BadUnit);
    double lo = 0.0, hi = 0.0;
    if (!unitExtent(p.geometries()[unit], axis, &lo, &hi))
        return fail(ResizeError::NoExtent);
    if (!(size_m > 0.0) || !std::isfinite(size_m)) return fail(ResizeError::BadSize);

    double newLo = lo, newHi = hi;
    if (anchor == ResizeAnchor::Center) {
        newLo = 0.5 * (lo + hi) - 0.5 * size_m;
        newHi = 0.5 * (lo + hi) + 0.5 * size_m;
    } else if (anchor == ResizeAnchor::Low) {
        newHi = lo + size_m;
    } else {
        newLo = hi - size_m;
    }

    const MeshAxis &mesh = p.mesh(axis);
    if (!mesh.isValid()) return fail(ResizeError::NodeOrder);
    // 「同じ位置」の許容幅。ファイルの桁落ちを吸収し、セルより十分小さい
    const double tol = std::min(1e-4 * mesh.minSpacing(), 1e-3 * (hi - lo));
    const auto same = [tol](double u, double v) { return std::fabs(u - v) <= tol; };
    const bool movesLo = anchor != ResizeAnchor::Low;
    const bool movesHi = anchor != ResizeAnchor::High;
    for (const double edge : { mesh.min(), mesh.max() })
        if ((movesLo && same(lo, edge)) || (movesHi && same(hi, edge)))
            return fail(ResizeError::DomainEdge);
    // 元から領域の外にある面はそのまま扱う (本家も領域で切り取る)
    if ((movesLo && lo > mesh.min() && newLo <= mesh.min())
        || (movesHi && hi < mesh.max() && newHi >= mesh.max()))
        return fail(ResizeError::OutOfDomain);

    bool hitLo = false, hitHi = false;
    const auto moved = [&](double v) {
        if (movesLo && same(v, lo)) return newLo;
        if (movesHi && same(v, hi)) return newHi;
        return v;
    };

    MeshAxis m = mesh;
    for (double &x : m.nodes) {
        hitLo = hitLo || same(x, lo);
        hitHi = hitHi || same(x, hi);
        x = moved(x);
    }
    if (!m.isValid()) return fail(ResizeError::NodeOrder);
    r.offGrid = (movesLo && !hitLo) || (movesHi && !hitHi);

    QVector<Geometry> units = p.geometries();
    for (Geometry &g : units) {
        double l0 = 0.0, h0 = 0.0, l1 = 0.0, h1 = 0.0;
        const bool had = unitExtent(g, axis, &l0, &h0);
        int a = 0, b = 0;
        const bool pair = extentIndices(g.shape, axis, &a, &b);
        const bool ascending = pair && g.g[a] < g.g[b];
        int idx[3];
        const int n = Geometry::coordIndices(g.shape, axis, idx);
        for (int k = 0; k < n; ++k) g.g[idx[k]] = moved(g.g[idx[k]]);
        // 隣の物体がつぶれる・裏返る寸法は断る
        if (had && (!unitExtent(g, axis, &l1, &h1)
                    || (g.g[a] < g.g[b]) != ascending))
            return fail(ResizeError::NodeOrder);
    }

    p.mesh(axis) = m;
    p.geometries() = units;
    const auto shift = [&](double &x, double &y, double &z) {
        double &v = axis == 0 ? x : (axis == 1 ? y : z);
        v = moved(v);
    };
    for (Feed &f : p.feeds())   shift(f.x, f.y, f.z);
    for (Load &l : p.loads())   shift(l.x, l.y, l.z);
    for (Probe &q : p.probes()) shift(q.x, q.y, q.z);
    return r;
}

} // namespace ofd
