// MeshGltf.cpp
#include "MeshGltf.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QtEndian>

#include <array>
#include <cmath>
#include <cstring>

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

// 0 以上の整数。無ければ missing、壊れていれば -2
qint64 whole(const QJsonObject &o, const char *key, qint64 missing)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined()) return missing;
    const double d = v.toDouble(-1.0);
    return d >= 0.0 && d < 9e15 && d == std::floor(d) ? qint64(d) : -2;
}

int componentBytes(qint64 type)
{
    switch (type) {
    case 5120: case 5121: return 1;
    case 5122: case 5123: return 2;
    case 5125: case 5126: return 4;
    }
    return 0;
}

// 整数の座標は normalized なら −1〜1 (符号なしは 0〜1) に直す
double component(const char *p, qint64 type, bool normalized)
{
    double v = 0.0, full = 1.0;
    switch (type) {
    case 5120: v = double(qint8(*p)); full = 127.0; break;
    case 5121: v = double(quint8(*p)); full = 255.0; break;
    case 5122: v = double(qFromLittleEndian<qint16>(p)); full = 32767.0; break;
    case 5123: v = double(qFromLittleEndian<quint16>(p)); full = 65535.0; break;
    case 5125: v = double(qFromLittleEndian<quint32>(p)); break;
    case 5126: {
        const quint32 bits = qFromLittleEndian<quint32>(p);
        float f;
        std::memcpy(&f, &bits, 4);
        v = double(f);
        break;
    }
    }
    return normalized ? std::max(v / full, -1.0) : v;
}

struct View { const char *at = nullptr; qint64 stride = 0, count = 0, type = 0; bool normalized = false; };

class Loader {
public:
    Loader(const QString &path, ImportedMesh &mesh) : m_dir(QFileInfo(path).absolutePath()), m_mesh(mesh) {}
    QString error;

    bool run(const QByteArray &data)
    {
        QByteArray json = data;
        if (data.startsWith("glTF") && !unpack(data, &json)) return false;
        QJsonParseError why;
        const QJsonDocument doc = QJsonDocument::fromJson(json, &why);
        if (!doc.isObject()) return fail(QStringLiteral("broken JSON (%1)").arg(why.errorString()));
        m_root = doc.object();
        const QString version = m_root.value(QLatin1String("asset")).toObject()
                                    .value(QLatin1String("version")).toString();
        if (!version.startsWith(QLatin1String("2.")))
            return fail(QStringLiteral("only version 2 is supported (this file: %1)")
                            .arg(version.isEmpty() ? QStringLiteral("-") : version));
        for (const QJsonValue &v : m_root.value(QLatin1String("extensionsRequired")).toArray()) {
            const QString e = v.toString();
            // 見た目だけの拡張は、無くても形は変わらない
            if (e != QLatin1String("KHR_mesh_quantization") && e != QLatin1String("KHR_texture_transform")
                && e != QLatin1String("KHR_texture_basisu") && e != QLatin1String("KHR_lights_punctual")
                && e != QLatin1String("EXT_texture_webp") && !e.startsWith(QLatin1String("KHR_materials_")))
                return fail(QStringLiteral("needs an unsupported extension: %1").arg(e));
        }
        m_nodes = m_root.value(QLatin1String("nodes")).toArray();
        m_meshes = m_root.value(QLatin1String("meshes")).toArray();
        m_accessors = m_root.value(QLatin1String("accessors")).toArray();
        m_views = m_root.value(QLatin1String("bufferViews")).toArray();
        m_materials = m_root.value(QLatin1String("materials")).toArray();
        if (!readBuffers()) return false;

        const QJsonArray scenes = m_root.value(QLatin1String("scenes")).toArray();
        QJsonArray roots;
        if (!scenes.isEmpty()) {
            const qint64 at = whole(m_root, "scene", 0);
            if (at < 0 || at >= scenes.size()) return fail(QStringLiteral("a missing scene"));
            roots = scenes[int(at)].toObject().value(QLatin1String("nodes")).toArray();
            if (scenes.size() > 1)
                m_mesh.notes << QStringLiteral("glTF: only the default scene was read (%1 scenes)").arg(scenes.size());
        } else {                                 // 場面が無ければ、親の無いノードを全部
            QVector<bool> child(m_nodes.size(), false);
            for (const QJsonValue &n : m_nodes)
                for (const QJsonValue &c : n.toObject().value(QLatin1String("children")).toArray())
                    if (c.toInt(-1) >= 0 && c.toInt() < child.size()) child[c.toInt()] = true;
            for (int i = 0; i < child.size(); ++i) if (!child[i]) roots << i;
        }
        // y 上向き → z 上向き
        const Xf up{ { 1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0 } };
        for (const QJsonValue &r : roots) if (!place(r.toInt(-1), up, 0)) return false;
        if (m_mesh.numTriangles == 0) return fail(QStringLiteral("no triangles to import"));
        m_mesh.inMetres = true;
        if (m_lines > 0) m_mesh.notes << QStringLiteral("glTF: skipped %1 point / line set(s)").arg(m_lines);
        if (m_moved > 0)
            m_mesh.notes << QStringLiteral("glTF: skins and morph targets are ignored (%1 object(s) are in their unposed shape)").arg(m_moved);
        if (m_copies > 0)
            m_mesh.notes << QStringLiteral("glTF: instanced copies are not placed (%1 object(s))").arg(m_copies);
        if (m_mesh.groupNames.size() < 2) {      // 1 部品なら「部品分けなし」(ほかの形式と同じ)
            m_mesh.groupNames.clear();
            m_mesh.triGroup.clear();
            m_mesh.groupColors.clear();
        }
        return true;
    }

private:
    bool fail(const QString &why)
    {
        if (error.isEmpty()) error = QStringLiteral("glTF: ") + why;
        return false;
    }

    // .glb = 12 byte の見出し + (長さ・種類・中身) の並び
    bool unpack(const QByteArray &d, QByteArray *json)
    {
        const auto u32 = [&](qint64 at) { return qint64(qFromLittleEndian<quint32>(d.constData() + at)); };
        if (d.size() < 20) return fail(QStringLiteral("the file is cut short"));
        if (u32(4) != 2) return fail(QStringLiteral("only version 2 is supported (this file: %1)").arg(u32(4)));
        const qint64 total = u32(8);
        if (total > d.size() || total < 20) return fail(QStringLiteral("the file is cut short"));
        bool first = true;
        for (qint64 at = 12; at + 8 <= total; first = false) {
            const qint64 n = u32(at), kind = u32(at + 4);
            if (n > total - at - 8) return fail(QStringLiteral("the file is cut short"));
            if (first && kind != 0x4E4F534A) return fail(QStringLiteral("the JSON part is missing"));
            if (first) *json = d.mid(int(at + 8), int(n));
            else if (kind == 0x004E4942 && !m_hasBin) {
                m_bin = d.mid(int(at + 8), int(n));
                m_hasBin = true;
            }
            at += 8 + n;
        }
        return true;
    }

    bool readBuffers()
    {
        const QJsonArray list = m_root.value(QLatin1String("buffers")).toArray();
        for (int i = 0; i < list.size(); ++i) {
            const QJsonObject o = list[i].toObject();
            const QString uri = o.value(QLatin1String("uri")).toString();
            const qint64 need = whole(o, "byteLength", -2);
            QByteArray b;
            if (uri.isEmpty()) {
                if (i != 0 || !m_hasBin) return fail(QStringLiteral("buffer %1 has no data").arg(i));
                b = m_bin;
            } else if (uri.startsWith(QLatin1String("data:"))) {
                const int comma = uri.indexOf(QLatin1Char(','));
                if (comma < 0 || !uri.left(comma).endsWith(QLatin1String(";base64")))
                    return fail(QStringLiteral("buffer %1 has a broken data URI").arg(i));
                b = QByteArray::fromBase64(uri.mid(comma + 1).toLatin1());
            } else {
                // 同じフォルダーの下だけ。ファイルの中の指定で、ほかの場所を読まない
                const QString name = QDir::cleanPath(QUrl::fromPercentEncoding(uri.toUtf8()));
                if (QDir::isAbsolutePath(name) || name.contains(QLatin1Char(':'))
                    || name == QLatin1String("..") || name.startsWith(QLatin1String("../")))
                    return fail(QStringLiteral("a buffer outside the folder of the file: %1").arg(name));
                QFile f(QDir(m_dir).filePath(name));
                if (!f.open(QIODevice::ReadOnly))
                    return fail(QStringLiteral("cannot open %1 (keep it next to the .gltf file)").arg(name));
                b = f.readAll();
            }
            if (need < 0 || need > b.size()) return fail(QStringLiteral("buffer %1 is cut short").arg(i));
            m_buffers << b;
        }
        return true;
    }

    // 中身がバッファーの中に収まっているかを確かめてから渡す
    bool view(qint64 index, int parts, View *out)
    {
        if (index < 0 || index >= m_accessors.size()) return fail(QStringLiteral("a missing accessor"));
        const QJsonObject a = m_accessors[int(index)].toObject();
        if (a.contains(QLatin1String("sparse")))
            return fail(QStringLiteral("sparse accessors are not supported"));
        const qint64 v = whole(a, "bufferView", -1);
        if (v < 0 || v >= m_views.size()) return fail(QStringLiteral("accessor %1 has no data").arg(index));
        const QJsonObject bv = m_views[int(v)].toObject();
        out->type = whole(a, "componentType", -2);
        out->count = whole(a, "count", -2);
        out->normalized = a.value(QLatin1String("normalized")).toBool();
        const int bytes = componentBytes(out->type);
        const QString shape = a.value(QLatin1String("type")).toString();
        if (bytes == 0 || out->count < 1 || shape != QLatin1String(parts == 3 ? "VEC3" : "SCALAR"))
            return fail(QStringLiteral("accessor %1 has an unexpected type").arg(index));
        out->stride = whole(bv, "byteStride", qint64(bytes) * parts);
        const qint64 buffer = whole(bv, "buffer", -2), from = whole(bv, "byteOffset", 0);
        const qint64 length = whole(bv, "byteLength", -2), inner = whole(a, "byteOffset", 0);
        if (buffer < 0 || buffer >= m_buffers.size() || from < 0 || length < 0 || inner < 0
            || out->stride < qint64(bytes) * parts || out->stride > 252
            || from > m_buffers[int(buffer)].size() || length > m_buffers[int(buffer)].size() - from
            || out->count > length || inner > length
            || (out->count - 1) * out->stride + qint64(bytes) * parts > length - inner)
            return fail(QStringLiteral("accessor %1 is outside its buffer").arg(index));
        out->at = m_buffers[int(buffer)].constData() + from + inner;
        return true;
    }

    static bool numbers(const QJsonObject &o, const char *key, int n, double *out)
    {
        const QJsonValue v = o.value(QLatin1String(key));
        if (v.isUndefined()) return true;
        const QJsonArray a = v.toArray();
        if (a.size() != n) return false;
        for (int i = 0; i < n; ++i) {
            if (!a[i].isDouble() || !std::isfinite(a[i].toDouble())) return false;
            out[i] = a[i].toDouble();
        }
        return true;
    }

    static bool transform(const QJsonObject &node, Xf *xf)
    {
        double m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };        // 列ごと
        if (node.contains(QLatin1String("matrix"))) {
            if (!numbers(node, "matrix", 16, m)) return false;
            for (size_t i = 0; i < 3; ++i)
                for (size_t j = 0; j < 4; ++j) (*xf)[4 * i + j] = m[4 * j + i];
            return true;
        }
        double t[3] = { 0, 0, 0 }, q[4] = { 0, 0, 0, 1 }, s[3] = { 1, 1, 1 };
        if (!numbers(node, "translation", 3, t) || !numbers(node, "rotation", 4, q)
            || !numbers(node, "scale", 3, s)) return false;
        const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (!(n > 1e-6)) return false;
        const double x = q[0] / n, y = q[1] / n, z = q[2] / n, w = q[3] / n;
        const double r[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
                              2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                              2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) };
        for (size_t i = 0; i < 3; ++i) {
            for (size_t j = 0; j < 3; ++j) (*xf)[4 * i + j] = r[3 * i + j] * s[j];
            (*xf)[4 * i + 3] = t[i];
        }
        return true;
    }

    // 材質の色 (線形 → sRGB)。画像を貼った材質は 1 色で表せないので色なし
    QRgb colorOf(qint64 material) const
    {
        if (material < 0) return 0;
        const QJsonObject pbr = m_materials[int(material)].toObject()
                                    .value(QLatin1String("pbrMetallicRoughness")).toObject();
        if (pbr.contains(QLatin1String("baseColorTexture"))) return 0;
        double c[4] = { 1, 1, 1, 1 };
        if (!numbers(pbr, "baseColorFactor", 4, c)) return 0;
        int v[3];
        for (int i = 0; i < 3; ++i) {
            const double l = std::min(1.0, std::max(0.0, c[i]));
            v[i] = int(std::lround(255.0 * (l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055)));
        }
        return qRgb(v[0], v[1], v[2]);
    }

    bool place(int index, const Xf &outer, int depth)
    {
        if (depth > kMaxDepth) return fail(QStringLiteral("nodes are nested too deeply"));
        if (++m_placed > kMaxNodes) return fail(QStringLiteral("too many nodes"));
        if (index < 0 || index >= m_nodes.size()) return fail(QStringLiteral("a missing node"));
        const QJsonObject node = m_nodes[index].toObject();
        Xf own = kIdentity;
        if (!transform(node, &own)) return fail(QStringLiteral("node %1 has a broken transform").arg(index));
        const Xf xf = then(outer, own);
        if (node.contains(QLatin1String("mesh")) && !addMesh(node, xf)) return false;
        for (const QJsonValue &c : node.value(QLatin1String("children")).toArray())
            if (!place(c.toInt(-1), xf, depth + 1)) return false;
        return true;
    }

    bool addMesh(const QJsonObject &node, const Xf &xf)
    {
        const qint64 at = whole(node, "mesh", -2);
        if (at < 0 || at >= m_meshes.size()) return fail(QStringLiteral("a missing mesh"));
        const QJsonObject mesh = m_meshes[int(at)].toObject();
        QString name = node.value(QLatin1String("name")).toString().trimmed();
        if (name.isEmpty()) name = mesh.value(QLatin1String("name")).toString().trimmed();
        if (name.isEmpty()) name = QStringLiteral("mesh %1").arg(at);
        if (node.value(QLatin1String("extensions")).toObject().contains(QLatin1String("EXT_mesh_gpu_instancing")))
            ++m_copies;

        QHash<qint64, int> groupOf;
        const int first = m_mesh.groupNames.size();
        const bool flip = det(xf) < 0.0;         // 鏡像では面の向きが裏返る
        bool moved = node.contains(QLatin1String("skin"));
        for (const QJsonValue &v : mesh.value(QLatin1String("primitives")).toArray()) {
            const QJsonObject p = v.toObject();
            const qint64 mode = whole(p, "mode", 4);
            if (mode >= 0 && mode < 4) { ++m_lines; continue; }
            if (mode < 0 || mode > 6) return fail(QStringLiteral("an unknown primitive mode"));
            moved = moved || p.contains(QLatin1String("targets"));
            const qint64 material = whole(p, "material", -1);
            if (material < -1 || material >= m_materials.size()) return fail(QStringLiteral("a missing material"));
            View pos, idx;
            if (!view(whole(p.value(QLatin1String("attributes")).toObject(), "POSITION", -2), 3, &pos)) return false;
            const bool indexed = p.contains(QLatin1String("indices"));
            if (indexed) {
                if (!view(whole(p, "indices", -2), 1, &idx)) return false;
                if (idx.type != 5121 && idx.type != 5123 && idx.type != 5125)
                    return fail(QStringLiteral("the indices have an unexpected type"));
            }
            const qint64 n = indexed ? idx.count : pos.count;
            const qint64 tris = mode == 4 ? n / 3 : std::max<qint64>(0, n - 2);
            if (tris > kMaxTriangles - m_mesh.numTriangles) return fail(QStringLiteral("too many triangles"));
            if (tris == 0) continue;

            int g = groupOf.value(material, -1);
            if (g < 0) {
                g = m_mesh.groupNames.size();
                groupOf.insert(material, g);
                QString label;
                if (material >= 0) {
                    label = m_materials[int(material)].toObject().value(QLatin1String("name")).toString().trimmed();
                    if (label.isEmpty()) label = QStringLiteral("material %1").arg(material);
                }
                m_mesh.groupNames << label;
                m_mesh.groupColors << colorOf(material);
            }
            const int bytes = componentBytes(pos.type);
            for (qint64 t = 0; t < tris; ++t) {
                // 帯は 1 枚おきに向きが入れ替わる
                qint64 c[3] = { 3 * t, 3 * t + 1, 3 * t + 2 };
                if (mode == 5) { c[0] = t; c[1] = t + 1 + t % 2; c[2] = t + 2 - t % 2; }
                if (mode == 6) { c[0] = t + 1; c[1] = t + 2; c[2] = 0; }
                float out[9];
                for (int k = 0; k < 3; ++k) {
                    qint64 i = c[flip ? 2 - k : k];
                    if (indexed) i = qint64(component(idx.at + i * idx.stride, idx.type, false));
                    if (i >= pos.count) return fail(QStringLiteral("a triangle refers to a missing vertex"));
                    double q[3];
                    for (int d = 0; d < 3; ++d) {
                        q[d] = component(pos.at + i * pos.stride + d * bytes, pos.type, pos.normalized);
                        if (!std::isfinite(q[d])) return fail(QStringLiteral("a broken vertex"));
                    }
                    for (size_t d = 0; d < 3; ++d)
                        out[size_t(3 * k) + d] = float(xf[4 * d] * q[0] + xf[4 * d + 1] * q[1]
                                                       + xf[4 * d + 2] * q[2] + xf[4 * d + 3]);
                }
                appendTriangle(m_mesh, out);
                m_mesh.triGroup << g;
            }
        }
        if (moved) ++m_moved;
        const int parts = m_mesh.groupNames.size() - first;
        if (parts == 0) return true;
        // 部品はノードごと。同じ名前には番号を付ける。材質が 2 つ以上なら材質でも分ける
        const int serial = ++m_used[name];
        if (serial > 1) name += QStringLiteral(" #%1").arg(serial);
        for (int g = first; g < first + parts; ++g) {
            const QString c = m_mesh.groupNames[g];
            m_mesh.groupNames[g] = parts == 1 ? name
                : name + QStringLiteral(" [%1]").arg(c.isEmpty() ? QStringLiteral("-") : c);
        }
        return true;
    }

    const QString       m_dir;
    ImportedMesh       &m_mesh;
    QJsonObject         m_root;
    QJsonArray          m_nodes, m_meshes, m_accessors, m_views, m_materials;
    QByteArray          m_bin;
    bool                m_hasBin = false;
    QVector<QByteArray> m_buffers;
    QHash<QString, int> m_used;
    int                 m_placed = 0, m_lines = 0, m_moved = 0, m_copies = 0;
};

} // namespace

bool loadGltf(const QByteArray &data, const QString &path, ImportedMesh &mesh, QString *err)
{
    Loader l(path, mesh);
    if (l.run(data)) return true;
    if (err) *err = l.error;
    return false;
}

} // namespace ofd
