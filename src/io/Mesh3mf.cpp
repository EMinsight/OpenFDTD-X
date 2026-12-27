// Mesh3mf.cpp
#include "Mesh3mf.h"
#include "ZipReader.h"

#include <QHash>
#include <QXmlStreamReader>

#include <array>
#include <cmath>

namespace ofd {
namespace {

const char kCore[] = "http://schemas.microsoft.com/3dmanufacturing/core/2015/02";
const char kMat[] = "http://schemas.microsoft.com/3dmanufacturing/material/2015/02";
const char kProd[] = "http://schemas.microsoft.com/3dmanufacturing/production/2015/06";

const int kMaxDepth = 64;
const int kMaxTriangles = 50 * 1000 * 1000;      // 部品の入れ子で際限なく増えないように

// 行ベクトルに右から掛ける 4x3 の変換 (3MF の並び m00 m01 m02 m10 … m32)
using Xf = std::array<double, 12>;
const Xf kIdentity{ { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 } };

// a を掛けてから b を掛ける
Xf then(const Xf &a, const Xf &b)
{
    Xf r{};
    for (size_t i = 0; i < 4; ++i)
        for (size_t j = 0; j < 3; ++j) {
            double s = i == 3 ? b[9 + j] : 0.0;
            for (size_t k = 0; k < 3; ++k) s += a[3 * i + k] * b[3 * k + j];
            r[3 * i + j] = s;
        }
    return r;
}

double det(const Xf &m)
{
    return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6])
         + m[2] * (m[3] * m[7] - m[4] * m[6]);
}

struct Prop { int pid = -1, index = -1; };
struct Tri { int v[3]; Prop prop; };
struct Ref { QString path; int id = -1; Xf xf = kIdentity; };
struct Object {
    QString         name;
    bool            support = false;
    Prop            prop;
    QVector<double> xyz;
    QVector<Tri>    tris;
    QVector<Ref>    parts;
};
struct Model {
    double                       unit = 1e-3;     // 省略時は millimeter
    QHash<int, Object>           objects;
    QHash<int, QVector<QRgb>>    colors;          // 0 = 色なし
    QHash<int, QStringList>      colorNames;
    QVector<Ref>                 items;
};

double unitOf(const QString &u)
{
    if (u.isEmpty() || u == QLatin1String("millimeter")) return 1e-3;
    if (u == QLatin1String("micron"))     return 1e-6;
    if (u == QLatin1String("centimeter")) return 1e-2;
    if (u == QLatin1String("inch"))       return 0.0254;
    if (u == QLatin1String("foot"))       return 0.3048;
    if (u == QLatin1String("meter"))      return 1.0;
    return 0.0;
}

// "#RRGGBB" / "#RRGGBBAA" (透明度は見ない)
QRgb parseColor(QStringView s)
{
    bool ok = false;
    const quint32 v = (s.size() == 7 || s.size() == 9) && s.startsWith(QLatin1Char('#'))
                          ? s.mid(1, 6).toUInt(&ok, 16) : 0;
    return ok ? (0xff000000u | v) : 0;
}

QString normalized(QString p)
{
    while (p.startsWith(QLatin1Char('/'))) p.remove(0, 1);
    return p;
}

class Loader {
public:
    Loader(const ZipReader &zip, ImportedMesh &mesh) : m_zip(zip), m_mesh(mesh) {}
    QString error;

    bool run()
    {
        const QString root = rootModel();
        if (root.isEmpty()) return fail(QStringLiteral("no 3D model part in the package"));
        const Model *m = model(root);
        if (!m) return false;
        if (m->items.isEmpty()) return fail(QStringLiteral("the build section is empty"));
        const QVector<Ref> items = m->items;
        for (const Ref &r : items)
            if (!place(r, root, kIdentity, QString(), 0)) return false;
        if (m_mesh.numTriangles == 0) return fail(QStringLiteral("no triangles to import"));
        m_mesh.inMetres = true;
        if (m_supports > 0)
            m_mesh.notes << QStringLiteral("3MF: skipped %1 support object(s)").arg(m_supports);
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
        if (error.isEmpty()) error = QStringLiteral("3MF: ") + why;
        return false;
    }

    QString rootModel()
    {
        QByteArray xml;
        if (m_zip.contains(QStringLiteral("_rels/.rels"))
            && m_zip.read(QStringLiteral("_rels/.rels"), &xml)) {
            QXmlStreamReader r(xml);
            while (!r.atEnd())
                if (r.readNext() == QXmlStreamReader::StartElement
                    && r.name() == QLatin1String("Relationship")
                    && r.attributes().value(QLatin1String("Type"))
                           .endsWith(QLatin1String("/3dmodel")))
                    return normalized(r.attributes().value(QLatin1String("Target")).toString());
        }
        return QString();
    }

    const Model *model(const QString &path)
    {
        const QString key = path.toLower();
        const auto it = m_models.constFind(key);
        if (it != m_models.constEnd()) return &it.value();
        QByteArray xml;
        QString why;
        if (!m_zip.read(path, &xml, &why)) { fail(why); return nullptr; }
        Model m;
        if (!parse(xml, &m)) return nullptr;
        return &m_models.insert(key, m).value();
    }

    static bool transform(const QXmlStreamAttributes &a, Xf *xf)
    {
        const QString s = a.value(QLatin1String("transform")).toString().simplified();
        if (s.isEmpty()) return true;
        const QStringList t = s.split(QLatin1Char(' '));
        if (t.size() != 12) return false;
        for (int i = 0; i < 12; ++i) {
            bool ok = false;
            const double v = t[i].toDouble(&ok);
            if (!ok || !std::isfinite(v)) return false;
            (*xf)[size_t(i)] = v;
        }
        return true;
    }

    bool parse(const QByteArray &xml, Model *out)
    {
        QXmlStreamReader r(xml);
        Object *obj = nullptr;
        int objId = -1, group = -1;
        bool inBuild = false;
        const auto bad = [&](const QString &what) {
            return fail(QStringLiteral("%1 (line %2)").arg(what).arg(r.lineNumber()));
        };
        // 整数の属性。無ければ missing、壊れていれば *ok = false
        const auto num = [&](const QXmlStreamAttributes &a, const char *n, int missing, bool *ok) {
            const auto v = a.value(QLatin1String(n));
            if (v.isEmpty()) return missing;
            bool good = false;
            const int i = v.toInt(&good);
            if (!good || i < 0) *ok = false;
            return i;
        };
        while (!r.atEnd()) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::DTD) return bad(QStringLiteral("a DTD is not allowed"));
            const auto n = r.name();
            const auto ns = r.namespaceUri();
            if (t == QXmlStreamReader::EndElement) {
                if (ns == QLatin1String(kCore) && n == QLatin1String("object")) obj = nullptr;
                if (n == QLatin1String("basematerials") || n == QLatin1String("colorgroup")) group = -1;
                if (n == QLatin1String("build")) inBuild = false;
                continue;
            }
            if (t != QXmlStreamReader::StartElement) continue;
            const QXmlStreamAttributes a = r.attributes();
            bool ok = true;
            if (ns == QLatin1String(kMat)) {
                if (n == QLatin1String("colorgroup")) group = num(a, "id", -1, &ok);
                else if (n == QLatin1String("color") && group >= 0) {
                    const QString c = a.value(QLatin1String("color")).toString();
                    out->colors[group] << parseColor(c);
                    out->colorNames[group] << c;
                }
                if (!ok) return bad(QStringLiteral("a broken number"));
                continue;
            }
            if (ns != QLatin1String(kCore)) continue;
            if (n == QLatin1String("model")) {
                out->unit = unitOf(a.value(QLatin1String("unit")).toString());
                if (!(out->unit > 0.0)) return bad(QStringLiteral("an unknown unit"));
                // 必須の拡張は接頭辞で書いてある。形が欠けるものは断る
                const QString need = a.value(QLatin1String("requiredextensions")).toString();
                for (const QString &p : need.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    QString uri;
                    for (const auto &d : r.namespaceDeclarations())
                        if (d.prefix() == p) uri = d.namespaceUri().toString();
                    if (uri != QLatin1String(kMat) && uri != QLatin1String(kProd)
                        && uri != QLatin1String(kCore))
                        return bad(QStringLiteral("needs an unsupported extension: %1")
                                       .arg(uri.isEmpty() ? p : uri));
                }
            } else if (n == QLatin1String("basematerials")) {
                group = num(a, "id", -1, &ok);
            } else if (n == QLatin1String("base") && group >= 0) {
                out->colors[group] << parseColor(a.value(QLatin1String("displaycolor")));
                out->colorNames[group] << a.value(QLatin1String("name")).toString();
            } else if (n == QLatin1String("object")) {
                objId = num(a, "id", -1, &ok);
                if (objId < 0 || out->objects.contains(objId))
                    return bad(QStringLiteral("a missing or repeated object id"));
                obj = &out->objects[objId];
                obj->name = a.value(QLatin1String("name")).toString().trimmed();
                const auto type = a.value(QLatin1String("type"));
                obj->support = type == QLatin1String("support")
                            || type == QLatin1String("solidsupport");
                obj->prop.pid = num(a, "pid", -1, &ok);
                obj->prop.index = num(a, "pindex", -1, &ok);
            } else if (n == QLatin1String("vertex") && obj) {
                for (const char *c : { "x", "y", "z" }) {
                    bool good = false;
                    const double v = a.value(QLatin1String(c)).toDouble(&good);
                    if (!good || !std::isfinite(v)) return bad(QStringLiteral("a broken vertex"));
                    obj->xyz << v;
                }
            } else if (n == QLatin1String("triangle") && obj) {
                Tri tri;
                const char *const names[3] = { "v1", "v2", "v3" };
                for (int i = 0; i < 3; ++i) tri.v[i] = num(a, names[i], -1, &ok);
                tri.prop.index = num(a, "p1", -1, &ok);
                tri.prop.pid = tri.prop.index < 0 ? -1 : num(a, "pid", obj->prop.pid, &ok);
                const int nv = obj->xyz.size() / 3;
                for (const int v : tri.v)
                    if (v < 0 || v >= nv)
                        return bad(QStringLiteral("a triangle refers to a missing vertex"));
                obj->tris << tri;
            } else if (n == QLatin1String("build")) {
                inBuild = true;
            } else if ((n == QLatin1String("item") && inBuild)
                       || (n == QLatin1String("component") && obj)) {
                Ref ref;
                ref.id = num(a, "objectid", -1, &ok);
                ref.path = normalized(a.value(QLatin1String(kProd), QLatin1String("path")).toString());
                if (ref.id < 0 || !transform(a, &ref.xf))
                    return bad(QStringLiteral("a broken object reference"));
                if (inBuild) out->items << ref; else obj->parts << ref;
            }
            if (!ok) return bad(QStringLiteral("a broken number"));
        }
        return r.hasError() ? bad(r.errorString()) : true;
    }

    bool place(const Ref &ref, const QString &from, const Xf &outer, const QString &parent, int depth)
    {
        if (depth > kMaxDepth) return fail(QStringLiteral("components are nested too deeply"));
        const QString path = ref.path.isEmpty() ? from : ref.path;
        const Model *m = model(path);
        if (!m) return false;
        const auto it = m->objects.constFind(ref.id);
        if (it == m->objects.constEnd())
            return fail(QStringLiteral("object %1 does not exist").arg(ref.id));
        const Object obj = it.value();           // model() の追加で参照が動くので写す
        const double unit = m->unit;
        if (obj.support) { ++m_supports; return true; }
        const Xf xf = then(ref.xf, outer);
        QString name = obj.name.isEmpty() ? QStringLiteral("object %1").arg(ref.id) : obj.name;
        if (!parent.isEmpty()) name = parent + QLatin1Char('/') + name;
        for (const Ref &c : obj.parts)
            if (!place(c, path, xf, name, depth + 1)) return false;
        if (obj.tris.isEmpty()) return true;
        if (obj.tris.size() > kMaxTriangles - m_mesh.numTriangles)
            return fail(QStringLiteral("too many triangles"));

        // 部品は置いた物体ごと。同じ名前には番号を付ける。色が 2 つ以上なら色でも分ける
        const int serial = ++m_used[name];
        if (serial > 1) name += QStringLiteral(" #%1").arg(serial);
        const QHash<int, QVector<QRgb>> colors = m_models.value(path.toLower()).colors;
        const QHash<int, QStringList> colorNames = m_models.value(path.toLower()).colorNames;
        QHash<quint64, int> groupOf;
        const bool flip = det(xf) < 0.0;         // 鏡像では面の向きが裏返る
        const int first = m_mesh.groupNames.size();
        for (const Tri &t : obj.tris) {
            const Prop p = t.prop.pid >= 0 ? t.prop : obj.prop;
            const QRgb rgb = colors.value(p.pid).value(p.index, 0);
            const quint64 key = rgb ? (quint64(quint32(p.pid)) << 32 | quint32(p.index)) : ~quint64(0);
            int g = groupOf.value(key, -1);
            if (g < 0) {
                g = m_mesh.groupNames.size();
                groupOf.insert(key, g);
                m_mesh.groupNames << (rgb ? colorNames.value(p.pid).value(p.index) : QString());
                m_mesh.groupColors << rgb;
            }
            float v[9];
            for (int k = 0; k < 3; ++k) {
                const double *q = obj.xyz.constData() + 3 * t.v[flip ? 2 - k : k];
                for (int c = 0; c < 3; ++c)
                    v[3 * k + c] = float(unit * (q[0] * xf[size_t(c)] + q[1] * xf[size_t(3 + c)]
                                                 + q[2] * xf[size_t(6 + c)] + xf[size_t(9 + c)]));
            }
            appendTriangle(m_mesh, v);
            m_mesh.triGroup << g;
        }
        const bool split = m_mesh.groupNames.size() - first > 1;
        for (int g = first; g < m_mesh.groupNames.size(); ++g) {
            const QString c = m_mesh.groupNames[g];
            m_mesh.groupNames[g] = !split ? name
                : name + QStringLiteral(" [%1]").arg(c.isEmpty() ? QStringLiteral("-") : c);
        }
        return true;
    }

    const ZipReader      &m_zip;
    ImportedMesh         &m_mesh;
    QHash<QString, Model> m_models;
    QHash<QString, int>   m_used;
    int                   m_supports = 0;
};

} // namespace

bool load3mf(const QByteArray &data, ImportedMesh &mesh, QString *err)
{
    ZipReader zip;
    if (!zip.open(data, err)) return false;
    Loader l(zip, mesh);
    if (l.run()) return true;
    if (err) *err = l.error;
    return false;
}

} // namespace ofd
