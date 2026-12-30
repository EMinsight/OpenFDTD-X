// MeshSdf.cpp — MeshSdf.h の実装
#include "MeshSdf.h"
#include "MeshImporter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

namespace ofd {

namespace {
typedef std::array<float, 3> Key;
const int kLeaf = 4;
}

MeshSdf::MeshSdf(const ImportedMesh &mesh)
{
    const float *V = mesh.vertices.constData();
    const int count = std::min(mesh.numTriangles, int(mesh.vertices.size() / 9));
    const auto cross = [](const Vec &a, const Vec &b) {
        return Vec{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    };
    const auto sub = [](const Vec &a, const Vec &b) { return Vec{ a.x - b.x, a.y - b.y, a.z - b.z }; };
    const auto dot = [](const Vec &a, const Vec &b) { return a.x * b.x + a.y * b.y + a.z * b.z; };

    // 座標が一致する頂点を 1 つとみなして、頂点と辺の法線を集める
    std::map<Key, int> ids;
    std::vector<Vec> vertex;
    std::map<std::pair<int, int>, Vec> edge;
    std::vector<std::array<int, 3>> tid;
    double volume = 0.0;
    const auto add = [](Vec *to, const Vec &n, double w) {
        to->x += w * n.x;
        to->y += w * n.y;
        to->z += w * n.z;
    };
    const auto ekey = [](int a, int b) { return std::make_pair(std::min(a, b), std::max(a, b)); };
    for (int t = 0; t < count; ++t) {
        const float *q = V + 9 * t;
        Tri tri = Tri();
        for (int c = 0; c < 3; ++c) tri.v[c] = Vec{ q[3 * c], q[3 * c + 1], q[3 * c + 2] };
        Vec n = cross(sub(tri.v[1], tri.v[0]), sub(tri.v[2], tri.v[0]));
        const double len = std::sqrt(dot(n, n));
        if (!(len > 0.0) || !std::isfinite(len)) continue;       // 潰れた三角形
        n = Vec{ n.x / len, n.y / len, n.z / len };
        tri.n[0] = n;
        volume += dot(tri.v[0], cross(tri.v[1], tri.v[2]));
        std::array<int, 3> id;
        for (int c = 0; c < 3; ++c) {
            const Key k = { { q[3 * c] + 0.0f, q[3 * c + 1] + 0.0f, q[3 * c + 2] + 0.0f } };  // −0 → 0
            const auto it = ids.insert(std::make_pair(k, int(vertex.size())));
            if (it.second) vertex.push_back(Vec{ 0, 0, 0 });
            id[c] = it.first->second;
        }
        for (int c = 0; c < 3; ++c) {
            const Vec a = sub(tri.v[(c + 1) % 3], tri.v[c]), b = sub(tri.v[(c + 2) % 3], tri.v[c]);
            const Vec x = cross(a, b);
            add(&vertex[id[c]], n, std::atan2(std::sqrt(dot(x, x)), dot(a, b)));
            const auto it = edge.insert(std::make_pair(ekey(id[c], id[(c + 1) % 3]), Vec{ 0, 0, 0 }));
            add(&it.first->second, n, 1.0);
        }
        m_tri.push_back(tri);
        tid.push_back(id);
    }
    for (std::size_t t = 0; t < m_tri.size(); ++t)
        for (int c = 0; c < 3; ++c) {
            m_tri[t].n[1 + c] = edge[ekey(tid[t][c], tid[t][(c + 1) % 3])];
            m_tri[t].n[4 + c] = vertex[tid[t][c]];
        }
    m_flip = volume < 0.0 ? -1.0 : 1.0;
    if (!m_tri.empty()) build(0, int(m_tri.size()));
}

void MeshSdf::build(int first, int count)
{
    Node node = Node();
    double clo[3], chi[3];
    for (int a = 0; a < 3; ++a) {
        node.lo[a] = clo[a] = 1e300;
        node.hi[a] = chi[a] = -1e300;
    }
    const auto at = [](const Vec &v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; };
    const auto mid = [&at](const Tri &t, int a) { return at(t.v[0], a) + at(t.v[1], a) + at(t.v[2], a); };
    for (int i = first; i < first + count; ++i)
        for (int a = 0; a < 3; ++a) {
            for (const Vec &v : m_tri[i].v) {
                node.lo[a] = std::min(node.lo[a], at(v, a));
                node.hi[a] = std::max(node.hi[a], at(v, a));
            }
            clo[a] = std::min(clo[a], mid(m_tri[i], a));
            chi[a] = std::max(chi[a], mid(m_tri[i], a));
        }
    const std::size_t self = m_node.size();
    node.first = first;
    node.count = count <= kLeaf ? count : 0;
    m_node.push_back(node);
    if (count <= kLeaf) return;
    int axis = 0;
    for (int a = 1; a < 3; ++a)
        if (chi[a] - clo[a] > chi[axis] - clo[axis]) axis = a;
    const int half = count / 2;
    std::nth_element(m_tri.begin() + first, m_tri.begin() + first + half, m_tri.begin() + first + count,
                     [&](const Tri &p, const Tri &q) { return mid(p, axis) < mid(q, axis); });
    build(first, half);                              // 左の子は self + 1
    m_node[self].first = int(m_node.size());
    build(first + half, count - half);
}

void MeshSdf::nearest(const Tri &t, const Vec &p, double *best, double *side)
{
    const auto dot = [](const Vec &a, const Vec &b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    const auto sub = [](const Vec &a, const Vec &b) { return Vec{ a.x - b.x, a.y - b.y, a.z - b.z }; };
    // 面の上に落ちるか: 3 辺の内側にあるか
    const Vec &n = t.n[0];
    const double h = dot(sub(p, t.v[0]), n);
    bool in = true;
    for (int c = 0; c < 3 && in; ++c) {
        const Vec e = sub(t.v[(c + 1) % 3], t.v[c]), r = sub(p, t.v[c]);
        const Vec x = { e.y * r.z - e.z * r.y, e.z * r.x - e.x * r.z, e.x * r.y - e.y * r.x };
        in = dot(x, n) >= 0.0;
    }
    if (in) {
        if (h * h < *best) {
            *best = h * h;
            *side = h;
        }
        return;
    }
    for (int c = 0; c < 3; ++c) {
        const Vec &a = t.v[c], &b = t.v[(c + 1) % 3];
        const Vec e = sub(b, a), r = sub(p, a);
        const double s = dot(r, e) / dot(e, e);
        const int feature = s <= 0.0 ? 4 + c : s >= 1.0 ? 4 + (c + 1) % 3 : 1 + c;
        const double u = std::min(1.0, std::max(0.0, s));
        const Vec d = { r.x - u * e.x, r.y - u * e.y, r.z - u * e.z };
        const double d2 = dot(d, d);
        if (d2 < *best) {
            *best = d2;
            *side = dot(d, t.n[feature]);
        }
    }
}

double MeshSdf::distance(double x, double y, double z) const
{
    if (m_tri.empty()) return 1e300;
    const Vec p = { x, y, z };
    const auto gap = [&](const Node &n) {
        const double q[3] = { x, y, z };
        double s = 0.0;
        for (int a = 0; a < 3; ++a) {
            const double d = std::max(0.0, std::max(n.lo[a] - q[a], q[a] - n.hi[a]));
            s += d * d;
        }
        return s;
    };
    double best = 1e300, side = 1.0;
    int stack[64], top = 0;                          // 深さは log2(三角形数) 程度
    stack[top++] = 0;
    while (top > 0) {
        const int i = stack[--top];
        const Node &n = m_node[i];
        if (gap(n) >= best) continue;
        if (n.count > 0) {
            for (int t = n.first; t < n.first + n.count; ++t) nearest(m_tri[t], p, &best, &side);
            continue;
        }
        const int left = i + 1, right = n.first;
        const bool leftFirst = gap(m_node[left]) <= gap(m_node[right]);
        stack[top++] = leftFirst ? right : left;     // 近い方を先に見る
        stack[top++] = leftFirst ? left : right;
    }
    return side * m_flip < 0.0 ? -std::sqrt(best) : std::sqrt(best);
}

} // namespace ofd
