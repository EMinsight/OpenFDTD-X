// test_acoustic_tools.cpp — 室内音響の、ほかのツールとの受け渡しと、ソルバーの場所の設定
//
// 期待値は形の公式 (体積) と、書いた値そのもの。Blender と pyroomacoustics は使わない
// (実物での確認は docs/status/2026-12-31-acoustic-tools.md)。
#include "I18n.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "core/RoomMesh.h"
#include "core/RoomTemplate.h"
#include "io/AcousticExport.h"
#include "io/ImpulseText.h"
#include "io/MeshDiagnostics.h"
#include "io/MeshImporter.h"
#include "kernel/AcousticRunner.h"
#include "kernel/ExternalTool.h"
#include "tabs/AcousticSolverTab.h"
#include "tabs/InteropTab.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtMath>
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
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

bool touchFile(const QString &path, const QByteArray &body = "#!/bin/sh\n")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(body);
    f.close();
    return f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

QString exe(const char *name)
{
#ifdef Q_OS_WIN
    return QLatin1String(name) + QStringLiteral(".exe");
#else
    return QLatin1String(name);
#endif
}

void setRoom(Project *p, double x0, double x1, double y0, double y1, double z0, double z1)
{
    const double at[3][2] = { { x0, x1 }, { y0, y1 }, { z0, z1 } };
    for (int k = 0; k < 3; ++k) {
        p->mesh(k).nodes = { at[k][0], at[k][1] };
        p->mesh(k).divs = { 10 };
    }
}

Geometry shape(int code, std::initializer_list<double> g, const QString &name = QString())
{
    Geometry q;
    q.shape = code;
    q.name = name;
    int i = 0;
    for (double v : g) q.g[i++] = v;
    return q;
}

ImportedMesh reload(const QString &dir, const QString &text)
{
    const QString path = QDir(dir).filePath(QStringLiteral("m.obj"));
    QFile f(path);
    ImportedMesh m;
    if (!f.open(QIODevice::WriteOnly)) return m;
    f.write(text.toUtf8());
    f.close();
    QString err;
    if (!MeshImporter::load(path, m, &err)) std::printf("# %s\n", qPrintable(err));
    return m;
}

// 台本の中の "NAME = 値" の値
QString value(const QString &script, const char *name)
{
    const QString head = QLatin1String(name) + QStringLiteral(" = ");
    for (const QString &line : script.split(QLatin1Char('\n')))
        if (line.startsWith(head)) return line.mid(head.size());
    return QString();
}

void testObj()
{
    QTemporaryDir dir;
    Project p;
    p.setActiveDomain(Domain::Acoustic);
    p.geometries().clear();
    setRoom(&p, 1, 11, 2, 10, 0, 5);
    // 円は 48 角形なので、面積は (n / 2π) sin(2π / n) 倍
    const double round = acexport::kRound / (2 * M_PI) * std::sin(2 * M_PI / acexport::kRound);
    const struct { Geometry g; double volume, tol; } kShapes[] = {
        { shape(1, { 2, 4, 3, 6, 0, 1.5 }), 9.0, 1e-6 },
        { shape(1, { 4, 2, 3, 6, 1.5, 0 }), 9.0, 1e-6 },                                    // 端の順が逆
        { shape(2, { 0, 2, 0, 3, 0, 4 }), M_PI / 6 * 24, M_PI / 6 * 24 * 0.01 },
        { shape(11, { 0, 5, 0, 2, 0, 3 }), M_PI / 4 * 6 * 5 * round, 1e-5 },
        { shape(12, { 0, 2, 0, 5, 0, 3 }), M_PI / 4 * 6 * 5 * round, 1e-5 },
        { shape(13, { 0, 2, 0, 3, 0, 5 }), M_PI / 4 * 6 * 5 * round, 1e-5 },
        { shape(31, { 0, 2, 0, 3, 0, 0, 0, 4 }), 12.0, 1e-6 },
        { shape(32, { 0, 2, 0, 0, 3, 0, 4, 0 }), 12.0, 1e-6 },                              // 回りが逆
        { shape(43, { 0, 3, 5, 6, 4, 4, 2, 2 }), 28.0, 1e-5 },
        { shape(41, { 3, 0, 5, 6, 4, 4, 0, 0 }), 16.0, 1e-5 },                              // 先がとがり、軸が逆
        { shape(53, { 0, 3, 5, 6, 4, 4, 2, 2 }), M_PI / 4 * 28.0 * round, 1e-4 },
        { shape(52, { 0, 3, 5, 6, 4, 4, 0, 0 }), M_PI / 4 * 16.0 * round, 1e-4 },
    };
    for (const auto &s : kShapes) p.geometries().push_back(s.g);
    p.geometries()[0].name = QStringLiteral("客席 A");
    const acexport::Text t = acexport::roomObj(p);
    check(t.problem == acexport::Problem::None && t.objects == p.geometries().size(), "obj: every shape is written");
    const ImportedMesh m = reload(dir.path(), t.text);
    check(m.groupNames.size() == 6 + t.objects, "obj: six room faces and one part per object");
    // Blender は材料で部位を分けるので、障害物は室の部位と別の材料でないと混ざる
    check(t.text.contains(QStringLiteral("o 客席_A\nusemtl 客席_A\n")), "obj: an object has its own material");
    ImportedMesh room;
    for (int i = 0; i < m.numTriangles; ++i)
        if (m.triGroup.value(i, 99) < 6) appendTriangle(room, m.vertices.constData() + 9 * i);
    const MeshDiagnostics d = analyzeMesh(room);
    check(d.watertight() && near(d.signedVolume, 400.0, 1e-3), "obj: the room box is closed, faces outward");
    bool closed = true, size = true;
    for (int i = 0; i < t.objects && 6 + i < m.groupNames.size(); ++i) {
        const MeshDiagnostics q = analyzeMesh(subMeshOfGroup(m, 6 + i));
        const bool ok = near(q.signedVolume, kShapes[i].volume, kShapes[i].tol + 2e-5 * kShapes[i].volume);
        if (!ok || !q.watertight()) std::printf("# shape %d: %g (%g)\n", kShapes[i].g.shape, q.signedVolume, kShapes[i].volume);
        closed = closed && q.watertight() && q.inconsistentEdges == 0;
        size = size && ok;
    }
    check(closed, "obj: every object is closed");
    check(size, "obj: every volume matches its formula and faces outward");

    // 三角形メッシュの室は、部位ごとに書かれ、読み直すと同じ室になる
    p.geometries().clear();
    roommesh::Template spec;
    spec.kind = roommesh::Template::Kind::Vault;
    spec.rise = 1.0;
    const double lo[3] = { 1, 2, 0 }, hi[3] = { 11, 10, 5 };
    p.acoustic().roomMesh = roommesh::fromTemplate(spec, lo, hi);
    const roommesh::Model model(p.acoustic().roomMesh);
    const roommesh::Built b = roommesh::build(reload(dir.path(), acexport::roomObj(p).text), roommesh::Split::Part);
    check(model.check().ok() && b.check.ok() && b.mesh.parts.size() == p.acoustic().roomMesh.parts.size()
              && near(b.check.volume, model.check().volume, 1e-3),
          "obj: a triangle-mesh room survives the round trip");
}

void testScript()
{
    Project p;
    p.setActiveDomain(Domain::Acoustic);
    p.geometries().clear();
    p.feeds().clear();
    p.probes().clear();
    setRoom(&p, 1, 11, 2, 10, 0, 5);
    typedef acexport::Problem P;
    check(acexport::pyroomScript(p).problem == P::NoSource, "script: no source");
    Feed f;
    f.x = 3; f.y = 5; f.z = 1.5;
    p.feeds() << f;
    check(acexport::pyroomScript(p).problem == P::NoReceiver, "script: no receiver");
    Probe r;
    r.x = 8; r.y = 6; r.z = 1.25;
    p.probes() << r;
    p.acoustic().absorption.clear();
    check(acexport::pyroomScript(p).problem == P::NoAbsorption, "script: no absorption");
    const struct { int role; double alpha; } kRows[] = {
        { AbsorptionRow::Ceiling, 0.4 }, { AbsorptionRow::Floor, 0.3 },
        { AbsorptionRow::SideWall, 0.2 }, { AbsorptionRow::RearWall, 0.1 },
    };
    for (const auto &k : kRows) {
        AbsorptionRow q;
        q.role = k.role;
        q.area = 10;
        for (double &a : q.alpha) a = k.alpha;
        p.acoustic().absorption << q;
    }
    const acexport::Text t = acexport::pyroomScript(p);
    const QString same = QStringLiteral("[%1,%1,%1,%1,%1,%1]");
    check(t.problem == P::None && value(t.text, "BOX") == QLatin1String("[10,8,5]"), "script: room size");
    check(value(t.text, "ALPHA") == QStringLiteral("[") + QStringList{ same.arg(0.1), same.arg(0.1), same.arg(0.2),
              same.arg(0.2), same.arg(0.3), same.arg(0.4) }.join(QLatin1Char(',')) + QStringLiteral("]"),
          "script: absorption goes to the right walls");
    check(value(t.text, "RECEIVERS") == QLatin1String("[[7,4,1.25]]")
              && value(t.text, "SOURCES") == QLatin1String("[{\"a\":1,\"delay\":0,\"gain\":1,\"pos\":[2,3,1.5]}]"),
          "script: positions are measured from the corner");

    // 指向性: 帯域の平均と、向きが無いときの断り
    AcousticOpts::FeedDrive drive;
    drive.directivity = QJsonArray{ 0.75, 0.5, 0.25 };             // 足りない帯域は最後の値
    p.acoustic().feedDrives = { drive };
    const acexport::Text blind = acexport::pyroomScript(p);
    check(blind.problem == P::BadDirectivity && blind.number == 1, "script: a directional source needs a direction");
    p.acoustic().feedDrives[0].hasAim = true;
    p.acoustic().feedDrives[0].aim[1] = -2;
    check(value(acexport::pyroomScript(p).text, "SOURCES")
              == QLatin1String("[{\"a\":0.375,\"aim\":[0,-2,0],\"delay\":0,\"gain\":1,\"pos\":[2,3,1.5]}]"),
          "script: directivity is the mean of the bands");
    p.acoustic().feedDrives[0].directivity = QStringLiteral("trumpet");
    check(acexport::pyroomScript(p).problem == P::BadDirectivity, "script: an unknown directivity");
    p.acoustic().feedDrives.clear();

    // 障害物: 床に置いた箱 (室からはみ出す分は切る)、円柱、はみ出す球。室は (1, 2, 0) から 10 x 8 x 5 m
    p.geometries() << shape(1, { 4, 6, 3, 4, -1, 2 }) << shape(13, { 7, 8, 7, 8, 1, 3 }) << shape(2, { 0, 3, 3, 5, 1, 2 });
    AcousticOpts::ObstacleMaterial m;
    m.geometry = 2;
    for (double &v : m.alpha) v = 0.5;
    p.acoustic().obstacleMaterials << m;
    const acexport::Text solid = acexport::pyroomScript(p);
    check(solid.objects == 2 && solid.omitted == 1, "script: an object that sticks out is counted, not written");
    const QJsonArray obs = QJsonDocument::fromJson(value(solid.text, "OBSTACLES").toUtf8()).array();
    double volume[2] = { 0, 0 }, area[2] = { 0, 0 };
    for (int i = 0; i < 2 && obs.size() == 2; ++i)
        for (const QJsonValue &fv : obs[i].toObject()["faces"].toArray()) {
            const QJsonArray f = fv.toArray();
            const auto at = [&f](int j, int k) { return f[j].toArray()[k].toDouble(); };
            for (int j = 1; j + 1 < f.size(); ++j) {
                double u[3], w[3], n[3];
                for (int k = 0; k < 3; ++k) { u[k] = at(j, k) - at(0, k); w[k] = at(j + 1, k) - at(0, k); }
                for (int k = 0; k < 3; ++k) n[k] = u[(k + 1) % 3] * w[(k + 2) % 3] - u[(k + 2) % 3] * w[(k + 1) % 3];
                volume[i] += (at(0, 0) * n[0] + at(0, 1) * n[1] + at(0, 2) * n[2]) / 6.0;
                area[i] += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) / 2.0;
            }
        }
    check(near(volume[0], 4.0, 1e-9) && near(area[0], 14.0, 1e-9),
          "script: a box on the floor has five faces, all outwards");
    check(near(volume[1], 2.0 * 16 * 0.25 / 2 * std::sin(2 * M_PI / 16), 1e-9), "script: a cylinder is a 16-sided prism");
    check(obs.size() == 2 && obs[0].toObject()["alpha"].toArray() == QJsonArray({ 0, 0, 0, 0, 0, 0 })
              && obs[1].toObject()["alpha"].toArray()[3].toDouble() == 0.5, "script: rigid unless a material is given");
    p.geometries().clear();
    p.acoustic().obstacleMaterials.clear();

    p.probes()[0].z = 9;
    const acexport::Text out = acexport::pyroomScript(p);
    check(out.problem == P::ReceiverOutside && out.number == 1 && out.text.isEmpty(), "script: receiver outside");
    p.probes()[0].z = 1.25;
    AcousticOpts::RoomFill fill;
    p.acoustic().roomFills << fill;
    check(acexport::pyroomScript(p).problem == P::FilledRoom, "script: a filled room is refused");
}

void testFinder()
{
    QTemporaryDir d;
    const auto at = [&d](const char *s) { return QDir(d.path()).filePath(QLatin1String(s)); };
    for (const char *f : { "Blender Foundation/Blender 3.6/blender.exe", "Blender Foundation/Blender 4.2/blender.exe",
                           "Blender Foundation/Blender 5.0/readme.txt", "vst/SPARTA/sparta_ambiBIN.vst3" })
        touchFile(at(f));
    check(exttool::findUnder({ at("none"), d.path() }, { QStringLiteral("Blender Foundation/Blender*/blender.exe") })
              == QDir::cleanPath(at("Blender Foundation/Blender 4.2/blender.exe")),
          "find: the newest version that has the program");
    check(!exttool::findUnder({ at("vst") }, { QStringLiteral("sparta_*"), QStringLiteral("SPARTA*/sparta_*") }).isEmpty()
              && exttool::findUnder({ d.path() }, { QStringLiteral("REW/roomeqwizard.exe") }).isEmpty(),
          "find: plug-in in a subfolder, nothing when absent");
}

void testSolverPlace()
{
    QTemporaryDir d;
    const QString build = QDir(d.path()).filePath(QStringLiteral("OpenFDTD-X/build/Release"));
    const QString bin = QDir(d.path()).filePath(QStringLiteral("OpenAcoustics/bin"));
    QDir().mkpath(build);
    check(AcousticRunner::nearbySolverDir(build).isEmpty(), "solver: nothing nearby");
    touchFile(bin + QLatin1Char('/') + exe("ofdx_acoustic_fdtd"));
    touchFile(bin + QLatin1Char('/') + exe("ofdx_acoustic_ga"));
    check(QFileInfo(AcousticRunner::nearbySolverDir(build)) == QFileInfo(bin), "solver: found next to the GUI folder");

    Project p;
    AcousticSolverTab tab(&p);
    check(!tab.useSolverDir(build) && AcousticRunner::solverPathSetting().isEmpty(),
          "solver: an empty folder is refused");
    p.operaAcoustic().solverExecutable = QDir(d.path()).filePath(QStringLiteral("gone"));
    emit p.loaded();
    check(tab.useSolverDir(bin) && p.operaAcoustic().solverExecutable.isEmpty(),
          "solver: a missing project path no longer blocks the setting");
    const auto name = [](AcousticBackend b, bool pair) {
        AcousticRunConfig cfg;
        cfg.backend = b;
        return QFileInfo(pair ? AcousticRunner::resolveSolverForHybrid(b) : AcousticRunner::resolveSolver(cfg)).fileName();
    };
    for (bool pair : { false, true })
        check(name(AcousticBackend::ExternalFDTD, pair) == exe("ofdx_acoustic_fdtd")
                  && name(AcousticBackend::ExternalGeometric, pair) == exe("ofdx_acoustic_ga"),
              pair ? "solver: the folder serves a hybrid run" : "solver: the folder serves both backends");
    AcousticRunner::setSolverPathSetting(QString());
}

void testTab()
{
    QTemporaryDir d;
    Project p;
    p.setActiveDomain(Domain::Acoustic);
    InteropTab tab(&p);
    tab.resize(620, 900);
    tab.show();
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
    int live = 0, tall = 0, cut = 0, dumb = 0;
    const auto scan = [&] {
        for (QTableWidget *t : tab.findChildren<QTableWidget *>())
            for (int r = 0; r < t->rowCount(); ++r) {
                if (t->rowHeight(r) > 4 * t->fontMetrics().height() + 12) ++tall;
                for (int c = 0; c < t->columnCount(); ++c) {
                    if (auto *b = qobject_cast<QPushButton *>(t->cellWidget(r, c))) {
                        if (b->width() < b->sizeHint().width() || b->height() < b->sizeHint().height()) ++cut;
                        if (b->toolTip().isEmpty()) ++dumb;
                        if (b->isEnabled() && t->columnCount() == 5 && c == 4 && t->horizontalHeaderItem(4)->text().isEmpty()) ++live;
                    }
                }
            }
    };
    scan();
    check(live == 3, "tab: three imports are live");
    for (QPushButton *b : tab.findChildren<QPushButton *>()) if (b->text() == I18n::tr("iop_export")) b->click();
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
    live = 0;
    scan();
    check(live == 6, "tab: six exports are live");
    QString to;
    const auto hear = QObject::connect(&tab, &InteropTab::navigateRequested, [&to](const QString &key) { to = key; });
    for (QPushButton *b : tab.findChildren<QPushButton *>()) if (b->toolTip() == I18n::tr("iop_go_sofa")) b->click();
    QObject::disconnect(hear);
    check(to == QLatin1String("acoustic"), "tab: the SOFA row leads to the acoustics tab");
    check(tall == 0 && cut == 0, "tab: rows are not stretched and buttons are not cut");
    check(dumb == 0, "tab: every button says what it does or why it cannot");

    acoustics::AudioBuffer a;
    a.sampleRateHz = 48000;
    a.channels = { { 0.0, 0.25, -1.5, 0.125 } };
    const QString in = d.filePath(QStringLiteral("in.wav")), out = d.filePath(QStringLiteral("out.wav"));
    QtAcousticAdapter::writeWav(in, a, acoustics::WavSampleFormat::Float32);
    QString told, info;
    QObject::connect(&tab, &InteropTab::rirAssigned, [&told](const QString &s) { told = s; });
    check(tab.setRir(in, &info) && told == in && p.operaAcoustic().rirPath == in && !info.isEmpty(), "tab: RIR import");
    check(tab.saveRir(out, &info), "tab: RIR export");
    const auto back = QtAcousticAdapter::readWav(out);
    check(back.success() && back.value().channels == a.channels && back.value().sampleRateHz == 48000,
          "tab: the exported RIR keeps its level, even above 1");
    check(!tab.setRir(d.filePath(QStringLiteral("none.wav")), &info) && p.operaAcoustic().rirPath == in,
          "tab: a bad file changes nothing");

    // テキストへ書いて、読み直す
    const QString text = d.filePath(QStringLiteral("ir.txt")), wav = d.filePath(QStringLiteral("ir.wav"));
    check(tab.saveRirText(text, &info) && tab.setRirText(text, wav, 0, &info) && p.operaAcoustic().rirPath == wav, "tab: text export and import");
    const auto again = QtAcousticAdapter::readWav(wav);
    check(again.success() && again.value().channels == a.channels && again.value().sampleRateHz == 48000 && info.contains(I18n::tr("iop_txt_ms")),
          "tab: the text keeps every sample");
    bool needs = false;
    touchFile(text, "0\n1\n0.5\n");
    const QString other = d.filePath(QStringLiteral("one.wav"));
    check(!tab.setRirText(text, other, 0, &info, &needs) && needs && !QFileInfo::exists(other) && p.operaAcoustic().rirPath == wav,
          "tab: one column needs a sampling rate, and nothing is written before that");
    check(tab.setRirText(text, other, 44100, &info) && QtAcousticAdapter::readWav(other).value().sampleRateHz == 44100, "tab: then it is read");
}

void testImpulseText()
{
    using irtext::Error;
    acoustics::AudioBuffer a;
    a.sampleRateHz = 44100;                           // 時刻が割り切れない
    a.channels.assign(2, std::vector<double>(100000));
    unsigned s = 1;
    for (auto &c : a.channels) for (double &v : c) { s = s * 1664525u + 1013904223u; v = double(float((s / 2147483648.0 - 1.0) * 1e-3)); }
    const QByteArray out = irtext::write(a);
    check(out.startsWith("% ") && out.count('\n') == 100001 && out.split('\n')[1].startsWith("0 "), "text: one comment line, then time in ms");
    irtext::Result r = irtext::parse(out);
    for (auto &c : r.ir.channels) for (double &v : c) v = double(float(v));      // WAV と同じ 32 bit で比べる
    check(r.error == Error::None && r.timed && !r.seconds && r.ir.sampleRateHz == 44100 && r.ir.channels == a.channels, "text: back bit for bit in 32-bit float");

    // REW の「Impulse Response as text」の並び。見出しの値は「数 // 名前」
    const QByteArray rew = "* Impulse Response data saved by REW V5.20\n* IR is normalised\n\n0.0231 // Peak value before normalisation\n"
                           "2 // Peak index\n4 // Response length\n2.0833333333333333E-5 // Sample interval (seconds)\n-0.25 // Start time (seconds)\n"
                           "0 0 4\n* Data start\n";
    r = irtext::parse(rew + "0.0\n-0.125\n1.0\n5.0E-1\n");
    check(r.error == Error::None && r.ir.sampleRateHz == 48000 && !r.timed && r.ir.channels == std::vector<std::vector<double>>{ { 0, -0.125, 1, 0.5 } },
          "text: the layout of REW");
    const auto same = [&](const QByteArray &t, double fs, bool seconds, const char *what) {
        r = irtext::parse(t);
        check(r.error == Error::None && r.ir.sampleRateHz == fs && r.seconds == seconds && r.ir.channels == std::vector<std::vector<double>>{ { 0.5, -1, 0.25 } }, what);
    };
    same("0 0.5\n2e-5 -1\n4e-5 0.25\n", 50000, true, "text: time in seconds");
    same("Time;Value\r\n0,00;0,5\r\n0,02;-1\r\n0,04;0,25\r\n", 50000, false, "text: decimal commas between semicolons");
    same("0.00,0.5\n0.02,-1\n0.04,0.25", 50000, false, "text: comma-separated, no line end");
    same("0.00, 0.5\n0.02, -1\n0.04, 0.25\n", 50000, false, "text: a comma and a space");
    same("\xEF\xBB\xBF% t\n-0.02\t0.5\n0\t-1\n0.02\t0.25\n", 50000, false, "text: a time that starts before zero");
    const auto bad = [&](const QByteArray &t, Error e, int line, const char *what) {
        r = irtext::parse(t);
        check(r.error == e && r.line == line && r.ir.channels.empty(), what);
    };
    bad("% a\n0 1\n0.02 1\n0.05 1\n0.06 1\n", Error::Time, 4, "text: uneven time is refused, with the line");
    bad("0 1\n0.02 x\n", Error::Number, 2, "text: not a number");
    bad("0 1\n0.02 nan\n", Error::Number, 2, "text: not finite");
    bad("0 1\n0.02 1 2\n", Error::Columns, 2, "text: a missing column");
    bad("0 1\n1 1\n2 1\n", Error::Rate, 0, "text: 1 kHz or 1 Hz is not an impulse response");
    bad("% only words\n", Error::Empty, 0, "text: nothing to read");
    bad("0\n1\n", Error::NeedRate, 0, "text: a rate is needed");
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    // 開発者の設定に触らず、左右もされない
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    for (QSettings::Scope s : { QSettings::UserScope, QSettings::SystemScope })
        QSettings::setPath(QSettings::IniFormat, s, settings.path());
    for (const char *v : { "OFDX_ACOUSTIC_SOLVER", "OPENFDTD_ACOUSTICS_HOME" }) qunsetenv(v);
    testObj();
    testScript();
    testFinder();
    testSolverPlace();
    testTab();
    testImpulseText();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
