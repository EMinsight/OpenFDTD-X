// MeshDae.cpp
#include "MeshDae.h"

#include <QHash>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace ofd {
namespace {

const int kMaxDepth = 64;
const int kMaxNodes = 1000 * 1000;               // 使い回しの入れ子で際限なく増えないように
const int kMaxTriangles = 50 * 1000 * 1000;

// 列ベクトルに左から掛ける 3x4 の変換 (行ごと)
using Xf = std::array<double, 12>;
const Xf kIdentity{ { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 } };

// b を掛けてから a を掛ける
Xf then(const Xf &a, const Xf &b)
{
    Xf r{};
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = 0; j < 4; ++j) {
            double s = j == 3 ? a[4 * i + 3] : 0.0;
            for (size_t k = 0; k < 3; ++k) s += a[4 * i + k] * b[4 * k + j];
            r[4 * i + j] = s;
        }
    return r;
}

double det(const Xf &m)
{
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8])
         + m[2] * (m[4] * m[9] - m[5] * m[8]);
}

using Vec = std::array<double, 3>;
Vec cross(const Vec &a, const Vec &b)
{
    return { { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] } };
}
bool unit(Vec *v)
{
    const double n = std::sqrt((*v)[0] * (*v)[0] + (*v)[1] * (*v)[1] + (*v)[2] * (*v)[2]);
    if (!(n > 1e-12)) return false;
    for (double &c : *v) c /= n;
    return true;
}

// XML の要素
struct El {
    QString name, text;
    QXmlStreamAttributes attr;
    qint64 line = 0;
    std::vector<std::unique_ptr<El>> kids;

    QString at(const char *key) const { return attr.value(QLatin1String(key)).toString(); }
    const El *child(const char *n) const
    {
        for (const auto &k : kids) if (k->name == QLatin1String(n)) return k.get();
        return nullptr;
    }
};

// 空白で区切った数の並び
template <class T, class Read> bool list(const QString &s, std::vector<T> *out, Read read)
{
    const QStringView all(s);
    for (qsizetype i = 0; i < all.size();) {
        if (all[i].isSpace()) { ++i; continue; }
        qsizetype e = i;
        while (e < all.size() && !all[e].isSpace()) ++e;
        T v{};
        if (!read(all.mid(i, e - i), &v)) return false;
        out->push_back(v);
        i = e;
    }
    return true;
}
bool reals(const QString &s, std::vector<double> *out)
{
    return list(s, out, [](QStringView w, double *v) { bool ok = false; *v = w.toDouble(&ok); return ok && std::isfinite(*v); });
}
bool wholes(const QString &s, std::vector<int> *out)
{
    return list(s, out, [](QStringView w, int *v) { bool ok = false; *v = w.toInt(&ok); return ok && *v >= 0; });
}

struct Shape {
    QVector<float>      xyz;                     // 多角形を分けるのに使う
    std::vector<double> at;
    struct Tri { int v[3]; int part; };
    std::vector<Tri>    tris;
    QStringList         symbols;                 // 材質の記号 (部品ごと)
};

class Loader {
public:
    explicit Loader(ImportedMesh &mesh) : m_mesh(mesh) {}
    QString error;

    bool run(const QByteArray &data)
    {
        if (!parse(data)) return false;
        if (m_root->name != QLatin1String("COLLADA")) return fail(QStringLiteral("this is not a COLLADA file"));
        Xf world = kIdentity;
        if (!asset(&world)) return false;
        const El *scene = nullptr;
        if (const El *s = m_root->child("scene"))
            if (const El *v = s->child("instance_visual_scene")) {
                scene = target(v, "url", "visual_scene");
                if (!scene) return false;
            }
        if (!scene) {                            // 場面の指定が無ければ、1 つだけのときに限って読む
            int n = 0;
            for (const auto &lib : m_root->kids)
                if (lib->name == QLatin1String("library_visual_scenes"))
                    for (const auto &v : lib->kids)
                        if (v->name == QLatin1String("visual_scene")) { scene = v.get(); ++n; }
            if (n != 1) return fail(QStringLiteral("the file does not say which scene to read"));
        }
        for (const auto &k : scene->kids)
            if (k->name == QLatin1String("node") && !place(*k, world, 0)) return false;
        if (m_mesh.numTriangles == 0) return fail(QStringLiteral("no triangles to import"));
        m_mesh.inMetres = true;
        if (m_lines > 0) m_mesh.notes << QStringLiteral("COLLADA: skipped %1 line set(s)").arg(m_lines);
        if (m_moved > 0)
            m_mesh.notes << QStringLiteral("COLLADA: skins and morphs are ignored (%1 object(s) are in their unposed shape)").arg(m_moved);
        if (m_curved > 0) m_mesh.notes << QStringLiteral("COLLADA: skipped %1 object(s) that are not meshes").arg(m_curved);
        if (m_doubled > 0)
            m_mesh.notes << QStringLiteral("COLLADA: %1 object(s) were drawn on both sides; one side was kept").arg(m_doubled);
        // 1 部品しか無いときは「部品分けなし」(ほかの形式と同じ)
        if (m_mesh.groupNames.size() < 2) {
            m_mesh.groupNames.clear();
            m_mesh.triGroup.clear();
            m_mesh.groupColors.clear();
        }
        return true;
    }

private:
    bool fail(const QString &why)
    {
        if (error.isEmpty()) error = QStringLiteral("COLLADA: ") + why;
        return false;
    }
    bool bad(const El &e, const QString &why) { return fail(QStringLiteral("%1 (line %2)").arg(why).arg(e.line)); }

    bool parse(const QByteArray &data)
    {
        QXmlStreamReader r(data);
        std::vector<El *> open;
        while (!r.atEnd()) {
            switch (r.readNext()) {
            case QXmlStreamReader::DTD: return fail(QStringLiteral("a DTD is not allowed"));
            case QXmlStreamReader::StartElement: {
                if (open.size() > 256) return fail(QStringLiteral("elements are nested too deeply"));
                auto e = std::make_unique<El>();
                e->name = r.name().toString();
                e->attr = r.attributes();
                e->line = r.lineNumber();
                El *at = e.get();
                const QString id = at->at("id");
                if (!id.isEmpty() && !m_ids.contains(id)) m_ids.insert(id, at);
                if (open.empty()) m_root = std::move(e); else open.back()->kids.push_back(std::move(e));
                open.push_back(at);
                break;
            }
            case QXmlStreamReader::EndElement: open.pop_back(); break;
            case QXmlStreamReader::Characters: if (!open.empty()) open.back()->text += r.text(); break;
            default: break;
            }
        }
        if (r.hasError()) return fail(QStringLiteral("%1 (line %2)").arg(r.errorString()).arg(r.lineNumber()));
        return true;
    }

    // "#id" の指す要素。kind が合わなければ失敗
    const El *target(const El *from, const char *key, const char *kind)
    {
        const QString url = from->at(key);
        if (!url.startsWith(QLatin1Char('#'))) {
            bad(*from, QStringLiteral("it refers to another file (%1)").arg(url));
            return nullptr;
        }
        const El *e = m_ids.value(url.mid(1));
        if (e && e->name == QLatin1String(kind)) return e;
        bad(*from, QStringLiteral("%1 %2 does not exist").arg(QLatin1String(kind), url));
        return nullptr;
    }

    // 単位と上向き。既定は m と y 上向き
    bool asset(Xf *world)
    {
        double scale = 1.0;
        QString up;
        if (const El *a = m_root->child("asset")) {
            const El *u = a->child("unit");
            if (u && u->attr.hasAttribute(QLatin1String("meter"))) {
                bool ok = false;
                scale = u->at("meter").toDouble(&ok);
                if (!ok || !(scale > 0.0) || !std::isfinite(scale)) return bad(*u, QStringLiteral("an unknown unit"));
            }
            if (const El *x = a->child("up_axis")) up = x->text.trimmed();
        }
        if (up == QLatin1String("Z_UP")) *world = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 } };
        else if (up.isEmpty() || up == QLatin1String("Y_UP")) *world = { { 1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0 } };
        else if (up == QLatin1String("X_UP")) *world = { { 0, -1, 0, 0, 0, 0, -1, 0, 1, 0, 0, 0 } };   // 右が −y、手前が z
        else return fail(QStringLiteral("an unknown up axis"));
        for (double &v : *world) v *= scale;
        return true;
    }

    // ノードの変換は、書いてある順に左から掛ける
    bool transform(const El &node, Xf *xf)
    {
        for (const auto &k : node.kids) {
            const QString &n = k->name;
            const size_t want = n == QLatin1String("matrix") ? 16 : n == QLatin1String("lookat") ? 9 : n == QLatin1String("skew") ? 7
                              : n == QLatin1String("rotate") ? 4 : n == QLatin1String("translate") || n == QLatin1String("scale") ? 3 : 0;
            if (want == 0) continue;
            std::vector<double> v;
            if (!reals(k->text, &v) || v.size() != want) return bad(*k, QStringLiteral("a broken transform"));
            Xf m = kIdentity;
            if (want == 16) {
                if (v[12] != 0.0 || v[13] != 0.0 || v[14] != 0.0 || v[15] != 1.0) return bad(*k, QStringLiteral("a broken transform"));
                std::copy(v.begin(), v.begin() + 12, m.begin());
            } else if (want == 9) {                                       // 目の位置・見る点・上向き
                Vec back{ { v[0] - v[3], v[1] - v[4], v[2] - v[5] } }, up{ { v[6], v[7], v[8] } };
                if (!unit(&back)) return bad(*k, QStringLiteral("a broken transform"));
                Vec right = cross(up, back);
                if (!unit(&right)) return bad(*k, QStringLiteral("a broken transform"));
                up = cross(back, right);
                for (size_t i = 0; i < 3; ++i) { m[4 * i] = right[i]; m[4 * i + 1] = up[i]; m[4 * i + 2] = back[i]; m[4 * i + 3] = v[i]; }
            } else if (want == 7) {
                return bad(*k, QStringLiteral("a skew transform is not supported"));
            } else if (want == 4) {
                Vec a{ { v[0], v[1], v[2] } };
                if (v[3] == 0.0) continue;                                // 軸が 0 でも、回さないなら構わない
                if (!unit(&a)) return bad(*k, QStringLiteral("a broken transform"));
                const double t = v[3] * 3.14159265358979323846 / 180.0, c = std::cos(t), s = std::sin(t), d = 1.0 - c;
                m = { { c + d * a[0] * a[0], d * a[0] * a[1] - s * a[2], d * a[0] * a[2] + s * a[1], 0,
                        d * a[1] * a[0] + s * a[2], c + d * a[1] * a[1], d * a[1] * a[2] - s * a[0], 0,
                        d * a[2] * a[0] - s * a[1], d * a[2] * a[1] + s * a[0], c + d * a[2] * a[2], 0 } };
            } else {
                const bool move = n == QLatin1String("translate");
                for (size_t i = 0; i < 3; ++i) m[move ? 4 * i + 3 : 5 * i] = v[i];
            }
            *xf = then(*xf, m);
        }
        return true;
    }

    bool place(const El &node, const Xf &outer, int depth)
    {
        if (depth > kMaxDepth) return fail(QStringLiteral("nodes are nested too deeply"));
        if (++m_placed > kMaxNodes) return fail(QStringLiteral("too many nodes"));
        Xf xf = outer;
        if (!transform(node, &xf)) return false;
        // 形を先に置く。材質ごとに形を分けて書くソフトもあるので、1 つのノードの中はまとめて材質で分ける
        const int first = int(m_mesh.groupNames.size());
        QString name = title(node);
        m_group.clear();
        for (const auto &k : node.kids) {
            const El *t = nullptr;
            if (k->name == QLatin1String("instance_geometry")) {
                t = target(k.get(), "url", "geometry");
                if (!t || !addGeometry(*k, *t, xf)) return false;
            } else if (k->name == QLatin1String("instance_controller")) {
                t = target(k.get(), "url", "controller");
                if (!t || !addController(*k, *t, xf, 0)) return false;
            }
            if (t && name.isEmpty()) name = title(*t);
        }
        nameParts(first, name.isEmpty() ? QStringLiteral("mesh") : name);
        for (const auto &k : node.kids) {
            if (k->name == QLatin1String("node") && !place(*k, xf, depth + 1)) return false;
            if (k->name == QLatin1String("instance_node")) {
                const El *t = target(k.get(), "url", "node");
                if (!t || !place(*t, xf, depth + 1)) return false;
            }
        }
        return true;
    }

    // 同じ名前のノードには番号を付ける。材質が 2 つ以上なら材質の名前も付ける
    void nameParts(int first, QString name)
    {
        const int end = int(m_mesh.groupNames.size());
        if (end == first) return;
        const int serial = ++m_used[name];
        if (serial > 1) name += QStringLiteral(" #%1").arg(serial);
        for (int g = first; g < end; ++g) {
            const QString c = m_mesh.groupNames[g];
            m_mesh.groupNames[g] = end - first == 1 ? name : name + QStringLiteral(" [%1]").arg(c.isEmpty() ? QStringLiteral("-") : c);
        }
    }

    // 骨格・変形は、動かす前の形を置く
    bool addController(const El &use, const El &control, Xf xf, int depth)
    {
        const El *skin = control.child("skin"), *from = skin ? skin : control.child("morph");
        if (!from || depth > 8) return bad(control, QStringLiteral("a broken controller"));
        const El *bind = skin ? skin->child("bind_shape_matrix") : nullptr;
        if (bind) {
            std::vector<double> v;
            if (!reals(bind->text, &v) || v.size() != 16) return bad(*bind, QStringLiteral("a broken transform"));
            Xf m{};
            std::copy(v.begin(), v.begin() + 12, m.begin());
            xf = then(xf, m);
        }
        const El *next = m_ids.value(from->at("source").mid(1));
        if (next && next->name == QLatin1String("controller")) return addController(use, *next, xf, depth + 1);
        const El *g = target(from, "source", "geometry");
        if (!g) return false;
        ++m_moved;
        return addGeometry(use, *g, xf);
    }

    // 頂点の座標
    bool positions(const El &mesh, const El &vertices, Shape *s)
    {
        const El *source = nullptr;
        for (const auto &k : vertices.kids)
            if (k->name == QLatin1String("input") && k->at("semantic") == QLatin1String("POSITION")) {
                source = target(k.get(), "source", "source");
                if (!source) return false;
            }
        const El *numbers = source ? source->child("float_array") : nullptr;
        const El *tech = source ? source->child("technique_common") : nullptr;
        const El *acc = tech ? tech->child("accessor") : nullptr;
        if (!numbers || !acc) return bad(mesh, QStringLiteral("a mesh without positions"));
        std::vector<double> v;
        if (!reals(numbers->text, &v)) return bad(*numbers, QStringLiteral("a broken vertex"));
        bool ok[3] = { false, true, true };
        const qint64 count = acc->at("count").toLongLong(&ok[0]);
        const qint64 offset = acc->attr.hasAttribute(QLatin1String("offset")) ? acc->at("offset").toLongLong(&ok[1]) : 0;
        const qint64 stride = acc->attr.hasAttribute(QLatin1String("stride")) ? acc->at("stride").toLongLong(&ok[2]) : 1;
        const qint64 size = qint64(v.size());
        if (!ok[0] || !ok[1] || !ok[2] || count < 0 || offset < 0 || stride < 3 || count > size || stride > size + 3 || offset > size
            || (count > 0 && offset + (count - 1) * stride + 3 > size))
            return bad(*acc, QStringLiteral("the positions do not fit their array"));
        s->at.resize(size_t(3 * count));
        for (size_t i = 0; i < size_t(count); ++i)
            for (size_t d = 0; d < 3; ++d) s->at[3 * i + d] = v[size_t(offset) + i * size_t(stride) + d];
        s->xyz.resize(int(s->at.size()));
        std::transform(s->at.begin(), s->at.end(), s->xyz.begin(), [](double x) { return float(x); });
        return true;
    }

    const Shape *shape(const El &geometry)
    {
        const auto found = m_shapes.find(&geometry);
        if (found != m_shapes.end()) return found.value().get();
        auto s = std::make_shared<Shape>();
        const El *mesh = geometry.child("mesh");
        if (!mesh) { m_shapes.insert(&geometry, s); return s.get(); }
        for (const auto &p : mesh->kids) {
            const QString &kind = p->name;
            if (kind == QLatin1String("lines") || kind == QLatin1String("linestrips")) { ++m_lines; continue; }
            const bool tri = kind == QLatin1String("triangles"), many = kind == QLatin1String("polylist"), poly = kind == QLatin1String("polygons");
            const bool strip = kind == QLatin1String("tristrips"), fan = kind == QLatin1String("trifans");
            if (!tri && !many && !poly && !strip && !fan) continue;
            size_t stride = 1, offset = 0;
            const El *vertices = nullptr;
            for (const auto &k : p->kids) {
                if (k->name != QLatin1String("input")) continue;
                bool ok = false;
                const uint o = k->at("offset").toUInt(&ok);
                if (!ok || o > 1000) return stop(*k, QStringLiteral("a broken input"));
                stride = std::max(stride, size_t(o) + 1);
                if (k->at("semantic") != QLatin1String("VERTEX")) continue;
                offset = o;
                vertices = target(k.get(), "source", "vertices");
                if (!vertices) return nullptr;
            }
            const int part = partOf(s.get(), p->at("material"));
            std::vector<int> sizes;
            if (many) {
                const El *c = p->child("vcount");
                if (c && !wholes(c->text, &sizes)) return stop(*c, QStringLiteral("a broken number"));
            }
            for (const auto &k : p->kids) {
                if (k->name == QLatin1String("ph"))
                    return stop(*k, QStringLiteral("a polygon with a hole; export with the faces split into triangles"));
                if (k->name != QLatin1String("p")) continue;
                if (!vertices) return stop(*p, QStringLiteral("a mesh without positions"));
                if (s->at.empty() && !positions(*mesh, *vertices, s.get())) return nullptr;
                std::vector<int> raw, idx;
                if (!wholes(k->text, &raw)) return stop(*k, QStringLiteral("a broken number"));
                if (raw.size() % stride != 0) return stop(*k, QStringLiteral("the list of indices is cut short"));
                const int count = int(s->at.size() / 3);
                for (size_t i = offset; i < raw.size(); i += stride) {
                    if (raw[i] >= count) return stop(*k, QStringLiteral("a face refers to a missing vertex"));
                    idx.push_back(raw[i]);
                }
                if (tri && idx.size() % 3 != 0) return stop(*k, QStringLiteral("the list of indices is cut short"));
                if (idx.size() > size_t(kMaxTriangles) || s->tris.size() > size_t(kMaxTriangles)) return stop(*k, QStringLiteral("too many triangles"));
                if (tri) for (size_t i = 0; i < idx.size(); i += 3) s->tris.push_back({ { idx[i], idx[i + 1], idx[i + 2] }, part });
                if (strip || fan)
                    for (size_t i = 0; i + 2 < idx.size(); ++i) {       // 帯は 1 枚おきに向きが入れ替わる
                        if (fan) s->tris.push_back({ { idx[0], idx[i + 1], idx[i + 2] }, part });
                        else s->tris.push_back({ { idx[i], idx[i + 1 + i % 2], idx[i + 2 - i % 2] }, part });
                    }
                if (poly) sizes.assign(1, int(idx.size()));
                if (!many && !poly) continue;
                size_t from = 0;
                for (const int n : sizes) {
                    if (size_t(n) > idx.size() - from) return stop(*k, QStringLiteral("the list of indices is cut short"));
                    const QVector<int> face(idx.begin() + std::ptrdiff_t(from), idx.begin() + std::ptrdiff_t(from) + n);
                    from += size_t(n);
                    if (n < 3) continue;
                    const QVector<int> cut = splitPolygon(s->xyz, face);
                    for (int i = 0; i + 2 < cut.size(); i += 3)
                        s->tris.push_back({ { face[cut[i]], face[cut[i + 1]], face[cut[i + 2]] }, part });
                }
                if (from != idx.size()) return stop(*k, QStringLiteral("the list of indices does not match the faces"));
            }
        }
        oneSide(s.get());
        m_shapes.insert(&geometry, s);
        return s.get();
    }
    const Shape *stop(const El &e, const QString &why) { bad(e, why); return nullptr; }

    static int partOf(Shape *s, const QString &symbol)
    {
        int i = int(s->symbols.indexOf(symbol));
        if (i < 0) { i = int(s->symbols.size()); s->symbols << symbol; }
        return i;
    }

    // すべての三角形が、同じ 3 点の逆向きと 1 枚ずつ組になっていれば、先に出てきた方だけを残す
    void oneSide(Shape *s)
    {
        if (s->tris.empty() || s->tris.size() % 2 != 0) return;
        using Key = std::array<double, 9>;
        struct Item { Key key; bool odd; size_t at; };
        std::vector<Item> all(s->tris.size());
        for (size_t i = 0; i < all.size(); ++i) {
            std::array<Vec, 3> p;
            for (size_t k = 0; k < 3; ++k)
                for (size_t d = 0; d < 3; ++d) p[k][d] = s->at[size_t(3 * s->tris[i].v[k]) + d] + 0.0;      // −0 を 0 に
            bool odd = false;
            for (const auto &c : { std::pair<size_t, size_t>{ 0, 1 }, { 1, 2 }, { 0, 1 } })
                if (p[c.second] < p[c.first]) { std::swap(p[c.first], p[c.second]); odd = !odd; }
            for (size_t k = 0; k < 9; ++k) all[i].key[k] = p[k / 3][k % 3];
            all[i].odd = odd;
            all[i].at = i;
        }
        std::sort(all.begin(), all.end(), [](const Item &a, const Item &b) { return a.key != b.key ? a.key < b.key : a.at < b.at; });
        std::vector<char> keep(all.size(), 0);
        for (size_t i = 0; i < all.size(); i += 2) {
            if (all[i].key != all[i + 1].key || all[i].odd == all[i + 1].odd) return;
            if (i >= 2 && all[i].key == all[i - 1].key) return;
            keep[all[i].at] = 1;
        }
        std::vector<Shape::Tri> one;
        for (size_t i = 0; i < keep.size(); ++i) if (keep[i]) one.push_back(s->tris[i]);
        s->tris.swap(one);
        ++m_doubled;
    }

    const El *material(const El &use, const QString &symbol) const
    {
        const El *b = use.child("bind_material"), *t = b ? b->child("technique_common") : nullptr;
        if (t)
            for (const auto &k : t->kids)
                if (k->name == QLatin1String("instance_material") && k->at("symbol") == symbol) {
                    const El *m = m_ids.value(k->at("target").mid(1));
                    return m && m->name == QLatin1String("material") ? m : nullptr;
                }
        return nullptr;
    }

    // 材質の拡散色。画像を貼った材質は 1 色で表せないので色なし
    QRgb colorOf(const El *material) const
    {
        const El *use = material ? material->child("instance_effect") : nullptr;
        const El *e = use ? m_ids.value(use->at("url").mid(1)) : nullptr;
        for (const char *n : { "profile_COMMON", "technique" }) e = e ? e->child(n) : nullptr;
        if (!e) return 0;
        for (const char *n : { "lambert", "phong", "blinn" })
            if (const El *model = e->child(n)) {
                const El *d = model->child("diffuse"), *c = d ? d->child("color") : nullptr;
                std::vector<double> v;
                if (!c || !reals(c->text, &v) || v.size() < 3) return 0;
                int q[3];
                for (size_t i = 0; i < 3; ++i) q[i] = int(std::lround(255.0 * std::min(1.0, std::max(0.0, v[i]))));
                return qRgb(q[0], q[1], q[2]);
            }
        return 0;
    }

    static QString title(const El &e)
    {
        const QString n = e.at("name").trimmed();
        return n.isEmpty() ? e.at("id").trimmed() : n;
    }

    bool addGeometry(const El &use, const El &geometry, const Xf &xf)
    {
        const Shape *s = shape(geometry);
        if (!s) return false;
        if (!geometry.child("mesh")) { ++m_curved; return true; }
        if (s->tris.size() > size_t(kMaxTriangles - m_mesh.numTriangles)) return fail(QStringLiteral("too many triangles"));
        if (s->tris.empty()) return true;
        QVector<int> group(s->symbols.size(), -1);
        const bool flip = det(xf) < 0.0;         // 鏡像では面の向きが裏返る
        for (const Shape::Tri &t : s->tris) {
            if (group[t.part] < 0) {
                const QString symbol = s->symbols[t.part];
                const El *m = symbol.isEmpty() ? nullptr : material(use, symbol);
                const QPair<const El *, QString> key(m, m ? QString() : symbol);
                group[t.part] = m_group.value(key, int(m_mesh.groupNames.size()));
                if (!m_group.contains(key)) {
                    m_group.insert(key, group[t.part]);
                    m_mesh.groupNames << (m ? title(*m) : symbol);
                    m_mesh.groupColors << colorOf(m);
                }
            }
            float out[9];
            for (size_t k = 0; k < 3; ++k) {
                const double *q = s->at.data() + 3 * size_t(t.v[flip ? 2 - k : k]);
                for (size_t d = 0; d < 3; ++d) {
                    const double v = xf[4 * d] * q[0] + xf[4 * d + 1] * q[1] + xf[4 * d + 2] * q[2] + xf[4 * d + 3];
                    if (!(std::fabs(v) < 1e30)) return fail(QStringLiteral("a broken vertex"));
                    out[3 * k + d] = float(v);
                }
            }
            appendTriangle(m_mesh, out);
            m_mesh.triGroup << group[t.part];
        }
        return true;
    }

    ImportedMesh &m_mesh;
    std::unique_ptr<El> m_root;
    QHash<QString, const El *> m_ids;
    QHash<const El *, std::shared_ptr<Shape>> m_shapes;
    QHash<QString, int> m_used;
    QHash<QPair<const El *, QString>, int> m_group;      // 今のノードの、材質ごとの部品
    int m_placed = 0, m_lines = 0, m_moved = 0, m_curved = 0, m_doubled = 0;
};

} // namespace

bool loadDae(const QByteArray &data, ImportedMesh &mesh, QString *err)
{
    Loader l(mesh);
    if (l.run(data)) return true;
    if (err) *err = l.error;
    return false;
}

} // namespace ofd
