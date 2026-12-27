// RoomFill.cpp — 直方体でない室 (.ofdx acoustic.room.fill — ADR-0017)。
#include "RoomFill.h"

#include "Project.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace roomfill {

namespace {

// 三角柱 : 柱軸 own の a0..a1、断面 (第 1 軸 = own+1、第 2 軸 = own+2) の 3 点を
// (軸番号 au の座標, もう一方の座標) で受け取って並べる
Geometry prism(int own, double a0, double a1, int au, const double p[3][2])
{
    Geometry g;
    g.materialId = 1;
    g.shape = 31 + own;
    g.g[0] = a0;
    g.g[1] = a1;
    const bool first = (au == (own + 1) % 3);
    for (int i = 0; i < 3; ++i) {
        g.g[2 + i] = p[i][first ? 0 : 1];
        g.g[5 + i] = p[i][first ? 1 : 0];
    }
    return g;
}

const char *prefix() { return "room-"; }

} // namespace

double sizeLimit(const Spec &s, const double lo[3], const double hi[3])
{
    switch (s.shape) {
        case Shape::Fan: {
            const int w = s.axis == 0 ? 1 : 0;
            return hi[w] - lo[w];
        }
        case Shape::Gable:
        case Shape::Shed:
            return hi[2] - lo[2];
        case Shape::CornerCut:
            return 0.5 * std::min(hi[0] - lo[0], hi[1] - lo[1]);
    }
    return 0.0;
}

QVector<Part> build(const Spec &s, const double lo[3], const double hi[3])
{
    QVector<Part> out;
    if (!(s.size > 0.0) || !(s.size < sizeLimit(s, lo, hi))) return out;
    if (s.axis != 0 && s.axis != 1) return out;
    const int ax = s.axis, ow = 1 - ax;      // 奥行など / 水平のもう一方
    const auto add = [&out](const Geometry &g, int role, const char *name) {
        Part p;
        p.g = g;
        p.role = role;
        p.g.name = QString::fromLatin1(prefix()) + QLatin1String(name)
                 + QString::number(out.size() + 1);
        out.push_back(p);
    };

    switch (s.shape) {
        case Shape::Fan: {
            // 狭い側の端で両側から d ずつ、広い側の端で 0 に細る三角柱 2 本
            const double d = 0.5 * (hi[ow] - lo[ow] - s.size);
            const double n = s.flip ? hi[ax] : lo[ax];
            const double f = s.flip ? lo[ax] : hi[ax];
            const double a[3][2] = { {n, lo[ow]}, {f, lo[ow]}, {n, lo[ow] + d} };
            const double b[3][2] = { {n, hi[ow]}, {f, hi[ow]}, {n, hi[ow] - d} };
            const int role = (ow == 1) ? 2 : 3;   // 埋める壁と同じ吸音率
            add(prism(2, lo[2], hi[2], ax, a), role, "fan-");
            add(prism(2, lo[2], hi[2], ax, b), role, "fan-");
            break;
        }
        case Shape::Gable: {
            // 棟は ax の向き、断面は (ow, z)。棟の高さ = 室の上端
            const double m = 0.5 * (lo[ow] + hi[ow]), e = lo[2] + s.size;
            const double a[3][2] = { {lo[ow], e}, {lo[ow], hi[2]}, {m, hi[2]} };
            const double b[3][2] = { {hi[ow], e}, {hi[ow], hi[2]}, {m, hi[2]} };
            add(prism(ax, lo[ax], hi[ax], ow, a), 1, "gable-");
            add(prism(ax, lo[ax], hi[ax], ow, b), 1, "gable-");
            break;
        }
        case Shape::Shed: {
            // ax の向きに傾く : 低い側の端で size、反対の端で室の上端
            const double l = s.flip ? hi[ax] : lo[ax];
            const double h = s.flip ? lo[ax] : hi[ax];
            const double a[3][2] = { {l, lo[2] + s.size}, {l, hi[2]}, {h, hi[2]} };
            add(prism(ow, lo[ow], hi[ow], ax, a), 1, "shed-");
            break;
        }
        case Shape::CornerCut:
            for (int i = 0; i < 4; ++i) {
                const double x = (i & 1) ? hi[0] : lo[0];
                const double y = (i & 2) ? hi[1] : lo[1];
                const double dx = (i & 1) ? -s.size : s.size;
                const double dy = (i & 2) ? -s.size : s.size;
                const double a[3][2] = { {x, y}, {x + dx, y}, {x, y + dy} };
                add(prism(2, lo[2], hi[2], 0, a), 2, "corner-");
            }
            break;
    }
    return out;
}

int removeGenerated(Project &p)
{
    int n = 0;
    for (int i = p.geometries().size() - 1; i >= 0; --i) {
        if (!p.geometries()[i].name.startsWith(QLatin1String(prefix()))) continue;
        if (!p.acoustic().roomFillRow(i + 1)) continue;
        p.geometries().removeAt(i);
        p.geometryRemoved(i);
        ++n;
    }
    return n;
}

int apply(Project &p, const QVector<Part> &parts)
{
    removeGenerated(p);
    for (const Part &q : parts) {
        p.geometries().push_back(q.g);
        p.acoustic().setRoomFill(p.geometries().size(), q.role);
    }
    return parts.size();
}

bool shapeAllowed(int shape)
{
    return shape == 1 || (shape >= 31 && shape <= 33);
}

bool contains(const Geometry &g, double x, double y, double z)
{
    const double v[3] = { x, y, z };
    if (g.shape == 1) {
        for (int a = 0; a < 3; ++a) {
            const double l = std::min(g.g[2 * a], g.g[2 * a + 1]);
            const double h = std::max(g.g[2 * a], g.g[2 * a + 1]);
            if (!(v[a] > l && v[a] < h)) return false;
        }
        return true;
    }
    if (g.shape < 31 || g.shape > 33) return false;
    const int own = g.shape - 31, u = (own + 1) % 3, w = (own + 2) % 3;
    if (!(v[own] > std::min(g.g[0], g.g[1])
          && v[own] < std::max(g.g[0], g.g[1]))) return false;
    int pos = 0, neg = 0;
    for (int i = 0; i < 3; ++i) {
        const int j = (i + 1) % 3;
        const double c = (g.g[2 + j] - g.g[2 + i]) * (v[w] - g.g[5 + i])
                       - (g.g[5 + j] - g.g[5 + i]) * (v[u] - g.g[2 + i]);
        if (c > 0.0) ++pos;
        if (c < 0.0) ++neg;
    }
    return pos == 3 || neg == 3;
}

} // namespace roomfill
} // namespace ofd
