// test_gltf_import.cpp — glTF (.glb / .gltf) の取込
//
// room_blender.glb は Blender が書いたもの (tests/data/cad/make_room_gltf.py)。
// ほかはここで組み立てる。期待値は箱の寸法から決まる体積・面積・外接範囲。
#include "io/MeshDiagnostics.h"
#include "io/MeshImporter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEndian>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
bool near(double a, double b, double tol = 1e-5) { return std::fabs(a - b) <= tol; }
bool box(const ImportedMesh &m, double a, double b, double c, double d, double e, double f)
{
    return near(m.bbox[0], a) && near(m.bbox[1], b) && near(m.bbox[2], c)
        && near(m.bbox[3], d) && near(m.bbox[4], e) && near(m.bbox[5], f);
}

void put(QByteArray *b, float v)
{
    quint32 u;
    std::memcpy(&u, &v, 4);
    u = qToLittleEndian(u);
    b->append(reinterpret_cast<const char *>(&u), 4);
}
template <class T> void putInt(QByteArray *b, T v)
{
    v = qToLittleEndian(v);
    b->append(reinterpret_cast<const char *>(&v), int(sizeof v));
}

QJsonObject parse(const char *s) { return QJsonDocument::fromJson(QByteArray(s)).object(); }

// 直角四面体 (原点と各軸の 1)。外向き。体積 1/6
QByteArray tetra()
{
    QByteArray b;
    for (float v : { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f }) put(&b, v);
    for (quint16 i : { 0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3 }) putInt(&b, i);
    return b;                                    // 48 + 24 byte
}
QJsonObject tetraDoc()
{
    return parse(R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],
      "meshes":[{"name":"T","primitives":[{"attributes":{"POSITION":0},"indices":1}]}],
      "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"},
                   {"bufferView":1,"componentType":5123,"count":12,"type":"SCALAR"}],
      "bufferViews":[{"buffer":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":24}],
      "buffers":[{"byteLength":72}]})");
}

QByteArray glb(const QJsonObject &doc, const QByteArray &bin)
{
    QByteArray j = QJsonDocument(doc).toJson(QJsonDocument::Compact), out("glTF");
    while (j.size() % 4) j.append(' ');
    putInt(&out, quint32(2));
    putInt(&out, quint32(12 + 8 + j.size() + 8 + bin.size()));
    putInt(&out, quint32(j.size()));
    out += "JSON" + j;
    putInt(&out, quint32(bin.size()));
    out += QByteArray("BIN\0", 4) + bin;
    return out;
}

QTemporaryDir *g_dir = nullptr;
bool load(const QByteArray &data, const char *name, ImportedMesh *m, QString *err)
{
    const QString path = g_dir->filePath(QLatin1String(name));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    f.close();
    err->clear();
    return MeshImporter::load(path, *m, err);
}
bool refused(const QByteArray &data, const char *word)
{
    ImportedMesh m;
    QString err;
    const bool ok = load(data, "bad.glb", &m, &err);
    if (ok || !err.contains(QLatin1String(word))) std::printf("     got: %d %s\n", int(ok), qPrintable(err));
    return !ok && err.contains(QLatin1String(word));
}
QJsonObject with(QJsonObject o, const char *key, const QJsonValue &v) { o[QLatin1String(key)] = v; return o; }
QJsonObject withItem(QJsonObject o, const char *list, int i, const char *key, const QJsonValue &v)
{
    QJsonArray a = o[QLatin1String(list)].toArray();
    QJsonObject e = a[i].toObject();
    e[QLatin1String(key)] = v;
    a[i] = e;
    o[QLatin1String(list)] = a;
    return o;
}

void blenderFile(const QString &data)
{
    ImportedMesh m;
    QString err;
    check(MeshImporter::load(data + QStringLiteral("/cad/room_blender.glb"), m, &err), "blender: loads");
    check(m.inMetres && m.numTriangles == 24, "blender: two boxes, in metres");
    check(box(m, 1, 0, 0, 5, 3, 2), "blender: z is up again and nothing is mirrored");
    QStringList names = m.groupNames;
    names.sort();
    check(names == QStringList({ "Hall [Carpet]", "Hall [Plaster]", "Stage" }), "blender: one part per object and material");
    for (int g = 0; g < m.groupNames.size(); ++g) {
        const ImportedMesh p = subMeshOfGroup(m, g);
        if (m.groupNames[g] == QLatin1String("Hall [Carpet]"))
            check(near(p.surfaceArea, 12.0) && box(p, 1, 0, 0, 5, 3, 0) && m.groupColors[g] == qRgb(255, 0, 0),
                  "blender: the carpet is the floor, in red");
        if (m.groupNames[g] == QLatin1String("Hall [Plaster]"))
            check(near(p.surfaceArea, 40.0) && qAbs(qRed(m.groupColors[g]) - 188) <= 1, "blender: walls and ceiling; linear 0.5 is sRGB 188");
        if (m.groupNames[g] == QLatin1String("Stage")) {
            const MeshDiagnostics d = analyzeMesh(p);
            check(box(p, 1.5, 0.5, 0, 2.5, 1, 0.25), "blender: the mirrored child is in place");
            check(d.watertight() && near(d.signedVolume, 0.125), "blender: the mirrored child still faces outwards");
        }
    }
}

void shapes()
{
    ImportedMesh m;
    QString err;
    check(load(glb(tetraDoc(), tetra()), "a.glb", &m, &err) && !m.hasGroups() && m.groupNames.isEmpty(), "one part has no groups");
    check(box(m, 0, -1, 0, 1, 0, 1), "y up becomes z up: (x, y, z) -> (x, -z, y)");
    check(near(analyzeMesh(m).signedVolume, 1.0 / 6.0), "tetrahedron volume, facing outwards");
    check(load(glb(tetraDoc(), tetra()), "noextension", &m, &err) && m.numTriangles == 4, "recognised without an extension");

    // 行列は列ごと。z 軸 (glTF の座標) まわりに 90 度回して 2 倍、(10, 20, 30) へ
    QJsonObject d = withItem(tetraDoc(), "nodes", 0, "matrix", QJsonArray{ 0, 2, 0, 0, -2, 0, 0, 0, 0, 0, 2, 0, 10, 20, 30, 1 });
    check(load(glb(d, tetra()), "a.glb", &m, &err) && box(m, 8, -32, 20, 10, -30, 22), "matrix");
    // 同じ変換を 移動・回転・拡大 で
    d = withItem(tetraDoc(), "nodes", 0, "translation", QJsonArray{ 10, 20, 30 });
    d = withItem(d, "nodes", 0, "rotation", QJsonArray{ 0, 0, std::sqrt(0.5), std::sqrt(0.5) });
    d = withItem(d, "nodes", 0, "scale", QJsonArray{ 2, 2, 2 });
    check(load(glb(d, tetra()), "a.glb", &m, &err) && box(m, 8, -32, 20, 10, -30, 22), "translation, rotation and scale");

    // 同じメッシュを 2 回置く
    d = with(tetraDoc(), "nodes", QJsonArray{ parse(R"({"name":"A","mesh":0})"), parse(R"({"name":"A","mesh":0,"translation":[5,0,0]})") });
    d = with(d, "scenes", QJsonArray{ parse(R"({"nodes":[0,1]})") });
    check(load(glb(d, tetra()), "a.glb", &m, &err) && m.groupNames == QStringList({ "A", "A #2" }) && box(m, 0, -1, 0, 6, 0, 1), "a mesh used twice");
    d.remove(QStringLiteral("scenes"));
    d.remove(QStringLiteral("scene"));
    check(load(glb(d, tetra()), "a.glb", &m, &err) && m.numTriangles == 8, "without a scene, all root nodes");

    // 帯と扇。z = 0 の正方形 (面積 1、法線は glTF の +z = こちらの −y)
    for (int mode : { 5, 6 }) {
        QByteArray b;
        for (float v : { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f }) put(&b, v);
        if (mode == 5) for (float v : { 0.f, 1.f, 0.f, 1.f, 1.f, 0.f }) put(&b, v);
        else for (float v : { 1.f, 1.f, 0.f, 0.f, 1.f, 0.f }) put(&b, v);
        d = with(tetraDoc(), "buffers", QJsonArray{ parse(R"({"byteLength":48})") });
        d = with(d, "meshes", QJsonArray{ QJsonObject{ { "primitives", QJsonArray{ QJsonObject{
                { "attributes", QJsonObject{ { "POSITION", 0 } } }, { "mode", mode } } } } } });
        bool same = load(glb(d, b), "a.glb", &m, &err) && m.numTriangles == 2 && near(m.surfaceArea, 1.0);
        for (int t = 0; same && t < 2; ++t) {
            const float *v = m.vertices.constData() + 9 * t;
            same = (v[5] - v[2]) * (v[6] - v[0]) - (v[3] - v[0]) * (v[8] - v[2]) < 0.f;       // 法線の y
        }
        check(same, mode == 5 ? "triangle strip" : "triangle fan");
    }

    // 整数の座標 (KHR_mesh_quantization)、間を空けた並び
    QByteArray q;
    for (int i = 0; i < 4; ++i) {
        for (int c = 0; c < 3; ++c) putInt(&q, qint16(i == c + 1 ? 32767 : 0));
        putInt(&q, qint16(-1));
    }
    q += tetra().mid(48);
    d = with(tetraDoc(), "extensionsRequired", QJsonArray{ "KHR_mesh_quantization" });
    d = with(d, "accessors", QJsonArray{ parse(R"({"bufferView":0,"componentType":5122,"normalized":true,"count":4,"type":"VEC3"})"),
                                        d["accessors"].toArray()[1] });
    d = with(d, "bufferViews", QJsonArray{ parse(R"({"buffer":0,"byteLength":32,"byteStride":8})"), parse(R"({"buffer":0,"byteOffset":32,"byteLength":24})") });
    d = with(d, "buffers", QJsonArray{ parse(R"({"byteLength":56})") });
    check(load(glb(d, q), "a.glb", &m, &err) && box(m, 0, -1, 0, 1, 0, 1) && near(analyzeMesh(m).signedVolume, 1.0 / 6.0), "integer coordinates with a stride");

    // 読み飛ばしたものは notes に書く
    d = with(tetraDoc(), "meshes", QJsonArray{ parse(R"({"primitives":[{"attributes":{"POSITION":0},"indices":1},{"attributes":{"POSITION":0},"mode":1}]})") });
    d = withItem(d, "nodes", 0, "skin", 0);
    check(load(glb(d, tetra()), "a.glb", &m, &err) && m.numTriangles == 4 && m.notes.size() == 2, "lines and skins are reported");
}

void textForm()
{
    ImportedMesh m;
    QString err;
    QFile bin(g_dir->filePath(QStringLiteral("my data.bin")));
    if (bin.open(QIODevice::WriteOnly)) { bin.write(tetra()); bin.close(); }
    const auto text = [](const QString &uri) {
        return QJsonDocument(withItem(tetraDoc(), "buffers", 0, "uri", uri)).toJson();
    };
    check(load(text("my%20data.bin"), "a.gltf", &m, &err) && m.numTriangles == 4, "gltf with a .bin beside it");
    check(load(text("data:application/octet-stream;base64," + QString::fromLatin1(tetra().toBase64())), "a.gltf", &m, &err)
          && m.numTriangles == 4, "gltf with the data inside");
    check(!load(text("gone.bin"), "a.gltf", &m, &err) && err.contains(QLatin1String("gone.bin")), "a missing .bin is named");
    QDir(g_dir->path()).mkdir(QStringLiteral("sub"));
    for (const char *uri : { "../my%20data.bin", "x/../../my%20data.bin", "/etc/hostname", "file:///etc/hostname", "https://example.com/a.bin" })
        check(!load(text(QLatin1String(uri)), "sub/a.gltf", &m, &err) && err.contains(QLatin1String("outside the folder")), "a buffer elsewhere is refused");
}

void broken()
{
    const QByteArray good = glb(tetraDoc(), tetra());
    int accepted = 0;
    for (int n = 1; n < good.size(); ++n) {
        ImportedMesh m;
        QString err;
        if (load(good.left(n), "cut.glb", &m, &err) || err.isEmpty()) ++accepted;
    }
    check(accepted == 0, "a file cut at any byte is refused with a reason");
    check(refused(glb(with(tetraDoc(), "extensionsRequired", QJsonArray{ "KHR_draco_mesh_compression" }), tetra()), "KHR_draco_mesh_compression"), "compressed geometry is refused by name");
    check(refused(glb(with(tetraDoc(), "asset", parse(R"({"version":"1.0"})")), tetra()), "version 2"), "version 1");
    check(refused(glb(withItem(tetraDoc(), "accessors", 0, "count", 5), tetra()), "outside its buffer"), "too many vertices");
    check(refused(glb(withItem(tetraDoc(), "accessors", 0, "count", 9e15), tetra()), "accessor 0"), "a huge count");
    check(refused(glb(withItem(tetraDoc(), "accessors", 0, "byteOffset", 8e15), tetra()), "outside its buffer"), "a huge offset");
    check(refused(glb(withItem(tetraDoc(), "accessors", 0, "count", 3), tetra()), "missing vertex"), "an index past the end");
    check(refused(glb(withItem(tetraDoc(), "nodes", 0, "children", QJsonArray{ 0 }), tetra()), "nested too deeply"), "a node inside itself");
    check(refused(glb(withItem(tetraDoc(), "nodes", 0, "children", QJsonArray{ 7 }), tetra()), "missing node"), "a missing child");
    check(refused(glb(withItem(tetraDoc(), "nodes", 0, "matrix", QJsonArray{ 1 }), tetra()), "broken transform"), "a short matrix");
    check(refused(glb(withItem(tetraDoc(), "accessors", 0, "sparse", QJsonObject()), tetra()), "sparse"), "sparse accessors");
    QByteArray nan = tetra();
    nan.replace(0, 4, QByteArray("\0\0\xc0\x7f", 4));
    check(refused(glb(tetraDoc(), nan), "broken vertex"), "a vertex that is not a number");
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    g_dir = &dir;
    blenderFile(QStringLiteral(OFDX_TEST_DATA));
    shapes();
    textForm();
    broken();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
