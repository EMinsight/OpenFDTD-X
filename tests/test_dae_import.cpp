// test_dae_import.cpp — COLLADA (.dae) の取込
//
// hall_pycollada.dae と room_assimp.dae は別の実装が書いたもの (tests/data/cad/make_room_dae.py)。
// ほかはここで組み立てる。期待値は箱の寸法から決まる体積・面積・外接範囲。
#include "io/MeshDiagnostics.h"
#include "io/MeshImporter.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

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

QTemporaryDir *g_dir = nullptr;
bool load(const QByteArray &data, ImportedMesh *m, QString *err, const char *name = "a.dae")
{
    QFile f(g_dir->filePath(QLatin1String(name)));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    f.close();
    err->clear();
    return MeshImporter::load(f.fileName(), *m, err);
}
bool refused(const QByteArray &data, const char *why)
{
    ImportedMesh m;
    QString err;
    const bool ok = load(data, &m, &err);
    if (ok || !err.contains(QLatin1String(why))) std::printf("     got: %s\n", qPrintable(err));
    return !ok && err.contains(QLatin1String(why));
}

// 直角四面体 (原点と各軸の 1)。外向き。体積 1/6
const char kFaces[] = "<triangles count='4' material='M'><input semantic='VERTEX' source='#v' offset='0'/><p>0 2 1 0 1 3 0 3 2 1 2 3</p></triangles>";
const char kUse[] = "<instance_geometry url='#g'/>";
QByteArray doc(const QByteArray &node, const QByteArray &faces = kFaces, const QByteArray &asset = "<up_axis>Z_UP</up_axis>", const QByteArray &more = QByteArray())
{
    return "<?xml version='1.0'?><COLLADA xmlns='http://www.collada.org/2005/11/COLLADASchema' version='1.4.1'><asset>" + asset + "</asset>"
           "<library_geometries><geometry id='g' name='T'><mesh><source id='p'><float_array id='f' count='12'>0 0 0 1 0 0 0 1 0 0 0 1</float_array>"
           "<technique_common><accessor source='#f' count='4' stride='3'/></technique_common></source>"
           "<vertices id='v'><input semantic='POSITION' source='#p'/></vertices>" + faces + "</mesh></geometry></library_geometries>" + more +
           "<library_visual_scenes><visual_scene id='s'><node name='A'>" + node + "</node></visual_scene></library_visual_scenes>"
           "<scene><instance_visual_scene url='#s'/></scene></COLLADA>";
}
ImportedMesh part(const ImportedMesh &m, const char *name) { return subMeshOfGroup(m, int(m.groupNames.indexOf(QLatin1String(name)))); }

void files(const QString &data)
{
    ImportedMesh m, g;
    QString err;
    const double in = 0.0254;
    check(MeshImporter::load(data + QStringLiteral("/cad/hall_pycollada.dae"), m, &err) && m.inMetres && m.notes.isEmpty(), "pycollada: loads, in metres");
    QStringList names = m.groupNames;
    names.sort();
    check(names == QStringList({ "Chair", "Chair2", "Hall [Carpet]", "Hall [Wall]" }), "pycollada: one part per object and material");
    const ImportedMesh floor = part(m, "Hall [Carpet]"), wall = part(m, "Hall [Wall]"), turned = part(m, "Chair2");
    check(near(floor.surfaceArea, 40000 * in * in) && floor.numTriangles == 4, "pycollada: the L-shaped floor has its area");
    check(near(wall.surfaceArea, (40000 + 1000 * 120) * in * in, 1e-4) && m.groupColors[m.groupNames.indexOf("Hall [Wall]")] == qRgb(204, 204, 153), "pycollada: walls and ceiling, with the colour");
    check(box(wall, 0, 0, 0, 200 * in, 300 * in, 120 * in) && box(turned, 140 * in, 40 * in, 0, 160 * in, 60 * in, 40 * in), "pycollada: inches, z up, and the turned copy");
    const MeshDiagnostics d = analyzeMesh(m);
    check(d.watertight() && near(d.signedVolume, (40000 * 120 + 2 * 16000) * in * in * in, 1e-4), "pycollada: closed, facing outwards, with the volume");

    // glTF の見本を assimp で変換したもの。元のファイルと同じに読める
    check(MeshImporter::load(data + QStringLiteral("/cad/room_assimp.dae"), m, &err)
              && MeshImporter::load(data + QStringLiteral("/cad/room_blender.glb"), g, &err), "assimp: loads");
    QStringList other = g.groupNames;
    names = m.groupNames;
    names.sort();
    other.sort();
    bool same = names == other && m.numTriangles == g.numTriangles;
    for (const QString &n : names) {
        const ImportedMesh a = part(m, qPrintable(n)), b = part(g, qPrintable(n));
        same = same && box(a, b.bbox[0], b.bbox[1], b.bbox[2], b.bbox[3], b.bbox[4], b.bbox[5]) && near(a.surfaceArea, b.surfaceArea)
            && near(analyzeMesh(a).signedVolume, analyzeMesh(b).signedVolume);
    }
    check(same, "assimp: the same parts, sizes and volumes as the glTF file it came from");
}

void shapes()
{
    ImportedMesh m;
    QString err;
    const double sixth = 1.0 / 6.0;
    const auto good = [&](const QByteArray &d, double volume) {
        const bool ok = load(d, &m, &err) && m.numTriangles == 4 && near(analyzeMesh(m).signedVolume, volume, 1e-5 * std::max(1.0, volume));
        if (!ok) std::printf("     got: %d %g %s\n", m.numTriangles, analyzeMesh(m).signedVolume, qPrintable(err));
        return ok;
    };
    check(good(doc(kUse), sixth) && !m.hasGroups() && box(m, 0, 0, 0, 1, 1, 1), "one part has no groups");
    check(load(doc(kUse), &m, &err, "noextension") && m.numTriangles == 4, "recognised without an extension");
    check(good(doc(kUse, kFaces, ""), sixth) && box(m, 0, -1, 0, 1, 0, 1), "y up and metres when nothing is said");
    check(good(doc(QByteArray("<translate>2 3 4</translate>") + kUse, kFaces, "<unit meter='0.01'/><up_axis>X_UP</up_axis>"), sixth * 1e-6)
              && box(m, -0.04, -0.05, 0.02, -0.03, -0.04, 0.03), "x up, in centimetres");
    // 平行移動・回転・拡大は書いてある順。(x, y, z) → (−2y, 2x, 2z) + (10, 20, 30)
    check(good(doc(QByteArray("<translate>10 20 30</translate><rotate>0 0 1 90</rotate><scale>2 2 2</scale>") + kUse), 8 * sixth) && box(m, 8, 20, 30, 10, 22, 32), "translate, rotate and scale");
    check(good(doc(QByteArray("<matrix>0 -2 0 10 2 0 0 20 0 0 2 30 0 0 0 1</matrix>") + kUse), 8 * sixth) && box(m, 8, 20, 30, 10, 22, 32), "a matrix, row by row");
    check(good(doc(QByteArray("<lookat>1 2 3 1 2 0 0 1 0</lookat>") + kUse), sixth) && box(m, 1, 2, 3, 2, 3, 4), "a look-at");
    check(good(doc(QByteArray("<scale>-1 1 1</scale>") + kUse), sixth) && box(m, -1, 0, 0, 0, 1, 1), "a mirrored copy still faces outwards");
    // 使い回しのノードと入れ子
    const QByteArray lib = "<library_nodes><node id='n' name='Seat'><instance_geometry url='#g'/></node></library_nodes>";
    check(load(doc("<instance_node url='#n'/><node name='B'><translate>5 0 0</translate><instance_node url='#n'/></node>", kFaces, "<up_axis>Z_UP</up_axis>", lib), &m, &err)
              && m.groupNames == QStringList({ "Seat", "Seat #2" }) && box(m, 0, 0, 0, 6, 1, 1), "a shared node, used twice");

    const QByteArray in = "<input semantic='VERTEX' source='#v' offset='1'/><input semantic='NORMAL' source='#x' offset='0'/>";
    check(good(doc(kUse, "<polylist count='4'>" + in + "<vcount>3 3 3 3</vcount><p>9 0 9 2 9 1 9 0 9 1 9 3 9 0 9 3 9 2 9 1 9 2 9 3</p></polylist>"), sixth), "polygons in one list, with normals");
    check(good(doc(kUse, "<polygons count='4'>" + in + "<p>9 0 9 2 9 1</p><p>9 0 9 1 9 3</p><p>9 0 9 3 9 2</p><p>9 1 9 2 9 3</p></polygons>"), sixth), "polygons one by one");
    // 帯 0 2 1 3 = (0 2 1) と (2 3 1)、扇 0 1 3 2 = (0 1 3) と (0 3 2)
    check(good(doc(kUse, "<tristrips count='1'>" + in + "<p>9 0 9 2 9 1 9 3</p></tristrips><trifans count='1'>" + in + "<p>9 0 9 1 9 3 9 2</p></trifans>"), sixth), "a strip and a fan");

    // 表と裏の 2 枚重ねは 1 枚に戻す。1 枚でも裏が無ければ、そのまま
    const QByteArray back = "<triangles material='N'><input semantic='VERTEX' source='#v' offset='0'/><p>1 2 0 3 1 0 2 3 0 3 2 1</p></triangles>";
    check(good(doc(kUse, kFaces + back), sixth) && m.notes.size() == 1, "faces drawn on both sides are kept once");
    check(load(doc(kUse, kFaces + back + "<triangles><input semantic='VERTEX' source='#v' offset='0'/><p>0 1 2</p></triangles>"), &m, &err) && m.numTriangles == 9, "but not when some have no back");

    const QByteArray skin = "<library_controllers><controller id='c'><skin source='#g'><bind_shape_matrix>1 0 0 7 0 1 0 0 0 0 1 0 0 0 0 1</bind_shape_matrix></skin></controller></library_controllers>";
    check(good(doc("<instance_controller url='#c'/>", kFaces + QByteArray("<lines count='1'><p>0 1</p></lines>"), "<up_axis>Z_UP</up_axis>", skin), sixth)
              && box(m, 7, 0, 0, 8, 1, 1) && m.notes.size() == 2, "lines and skins are reported");
}

void refusals()
{
    ImportedMesh m;
    QString err;
    const QByteArray good = doc(kUse);
    int accepted = 0;
    for (int n = 1; n < good.size(); ++n)
        if (load(good.left(n), &m, &err) || err.isEmpty()) ++accepted;
    check(accepted == 0, "a file cut anywhere is refused with a reason");
    const auto with = [&](const char *a, const char *b) { QByteArray d = good; d.replace(a, b); return d; };
    check(refused(with("<?xml version='1.0'?>", "<?xml version='1.0'?><!DOCTYPE a [<!ENTITY b 'c'>]>"), "DTD"), "a DTD");
    check(refused(with("0 2 1 0", "0 2 4 0"), "missing vertex"), "an index past the end");
    check(refused(with("0 2 1 0", "0 2 -1 0"), "broken number"), "a negative index");
    check(refused(with("1 2 3</p>", "1 2</p>"), "cut short"), "two corners left over");
    check(refused(with("0 0 0 1 0 0", "0 0 nan 1 0 0"), "broken vertex"), "a vertex that is not a number");
    check(refused(with("count='4' stride", "count='5' stride"), "do not fit"), "too many vertices");
    check(refused(with("count='4' stride='3'", "count='9000000000000000000' stride='9000000000000000000'"), "do not fit"), "huge numbers");
    check(refused(with("url='#g'", "url='other.dae#g'"), "another file"), "a shape in another file");
    check(refused(with("url='#g'", "url='#h'"), "does not exist"), "a missing shape");
    check(refused(doc("<skew>1 2 3 4 5 6 7</skew>"), "skew"), "a skew");
    check(refused(doc("<matrix>1 2</matrix>"), "broken transform"), "a short matrix");
    check(refused(doc(kUse, kFaces, "<unit meter='0'/>"), "unit"), "a unit of zero");
    check(refused(doc("<instance_node url='#n'/>", kFaces, "", "<library_nodes><node id='n'><instance_node url='#n'/></node></library_nodes>"), "nested too deeply"), "a node inside itself");
    check(refused(doc(kUse, "<polygons><input semantic='VERTEX' source='#v' offset='0'/><ph><p>0 1 2</p><h>0 1 3</h></ph></polygons>"), "hole"), "a polygon with a hole");
    check(refused(doc(kUse, "<polylist><input semantic='VERTEX' source='#v' offset='0'/><vcount>3 3</vcount><p>0 1 2</p></polylist>"), "cut short"), "faces without corners");
    check(refused(doc(""), "no triangles"), "nothing to import");
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    g_dir = &dir;
    files(QStringLiteral(OFDX_TEST_DATA));
    shapes();
    refusals();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
