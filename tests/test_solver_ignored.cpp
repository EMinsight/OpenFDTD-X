// 音響ソルバーが読み飛ばした設定を見つけて画面に出す。
// 期待する metadata.json の形は OpenAcoustics の出力 (ga_json.c / jsonout.c) による。
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

#include "I18n.h"
#include "core/Project.h"
#include "kernel/AcousticRunner.h"
#include "tabs/AcousticSolverTab.h"

using namespace ofd;

static int g_checks = 0, g_failures = 0;
static void check(bool ok, const char *what)
{
    ++g_checks;
    if (!ok) ++g_failures;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

static QJsonObject obj(const char *json)
{
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(json, &e);
    if (e.error != QJsonParseError::NoError) check(false, "the test JSON is valid");
    return d.object();
}

static const auto GA = AcousticBackend::ExternalGeometric;
static const auto FDTD = AcousticBackend::ExternalFDTD;

static QString ign(const char *input, const char *meta, AcousticBackend b)
{
    return AcousticRunner::ignoredSettings(obj(input), obj(meta), b).join(' ');
}

static void compare()
{
    // 既定のまま、または効かない設定 : 何も言わない
    check(ign("{}", "{}", GA).isEmpty() && ign("{}", "{}", FDTD).isEmpty(),
          "default settings: nothing is reported");
    check(ign(R"({"ga":{"diffraction":false,"diffraction_order":3,"diffraction_absorption":true}})",
              "{}", GA).isEmpty(), "diffraction off: its other settings do not count");
    check(ign(R"({"ga":{"diffraction":true}, "frequency_dependent_impedance":true})", "{}", FDTD)
              == "acs_fdimp", "the FDTD solver is not blamed for geometric settings");
    check(ign(R"({"frequency_dependent_impedance":true})", "{}", GA).isEmpty(),
          "and the geometric solver not for FDTD settings");

    // 回折 : 版ごとの古いソルバー
    const char *full = R"({"room":{"mesh":{"parts":[]}},"ga":{"diffraction":true,
        "diffraction_order":3,"diffraction_between_obstacles":true,"diffraction_reflections":1,
        "diffraction_room_edges":true,"diffraction_absorption":true}})";
    check(ign(full, R"({"room_mesh":{},"diffraction":true,"diffraction_order":3,
        "diffraction_between_obstacles":true,"diffraction_reflections":1,
        "diffraction_room_edges":0,"diffraction_absorption":true})", GA).isEmpty(),
          "a new solver, even with no edge found: nothing is reported");
    check(ign(full, R"({"room_mesh":{},"diffraction":true,"diffraction_order":3,
        "diffraction_between_obstacles":true,"diffraction_reflections":1})", GA)
              == "acs_ga_diffrroom acs_ga_diffrabs", "only what is missing is named");
    check(ign(full, R"({"diffraction":true})", GA)
              == "acs_ga_difforder acs_ga_diffrgap acs_ga_diffrefl acs_ga_diffrroom acs_ga_diffrabs",
          "a first-order solver");
    check(ign(full, "{}", GA) == "acs_ga_diffr", "no diffraction at all: one name is enough");
    check(ign(R"({"ga":{"diffraction":true,"diffraction_order":1,"diffraction_reflections":1,
        "diffraction_between_obstacles":true,"diffraction_room_edges":true}})",
              R"({"diffraction":true})", GA).isEmpty(),
          "order 1 in a box room: order, gap, reflections and room corners have no effect");

    // 両ソルバーの設定
    for (const AcousticBackend b : { GA, FDTD }) {
        check(ign(R"({"multi_source":true,"angle_dependent_absorption":true})", "{}", b)
                  == "acs_multisrc acs_angledep"
              && ign(R"({"multi_source":true,"angle_dependent_absorption":true})",
                     R"({"multi_source":true,"angle_dependent_absorption":true})", b).isEmpty(),
              "all sources, angle-dependent absorption");
        check(ign(R"({"room":{"fill":[{"geometry":1,"role":2}]}})", "{}", b) == "acs_ign_fill"
              && ign(R"({"room":{"fill":[{"geometry":1,"role":2}]}})",
                     R"({"room_fill":[]})", b).isEmpty(), "a room shaped by geometry");
        const char *second = R"({"feeds":[{"gain":1,"delay_s":0},{"gain":2,"delay_s":0}]})";
        check(ign(second, R"({"sources":[{"pos_m":[0,0,0]}]})", b).isEmpty(),
              "the gain of a feed that is not used does not count");
        check(ign(R"({"feeds":[{"gain":1,"delay_s":0.01,"directivity":"cardioid"}]})",
                  R"({"sources":[{"pos_m":[0,0,0]}]})", b) == "acs_ign_feeds acs_feeds_col_dir",
              "feed delay and directivity");
        check(ign(R"({"feeds":[{"gain":1,"delay_s":0,"directivity":"omni"}]})", "{}", b).isEmpty(),
              "omni is the default");
    }
    check(ign(R"({"feeds":[{"gain":2,"directivity":[1,1,1,0.5,0.5,0.5]}]})",
              R"({"sources":[{"gain":2,"delay_s":0,"directivity":[1,1,1,0.5,0.5,0.5,0.5]}]})", GA)
              .isEmpty()
          && ign(R"({"feeds":[{"gain":2,"directivity":0.5}]})",
                 R"({"sources":[{"gain":2,"delay_s":0,"directivity_a":0.5}]})", FDTD).isEmpty(),
          "each solver has its own directivity key");
    const char *obs = R"({"obstacles":[{"geometry":1,"alpha":[0.5,0.5,0.5,0.5,0.5,0.5]}]})";
    check(ign(obs, "{}", GA) == "acs_ign_obstacles" && ign(obs, "{}", FDTD) == "acs_ign_obstacles"
          && ign(obs, R"({"obstacle_materials":[]})", GA).isEmpty()
          && ign(obs, R"({"geometry_voxels":[{"shape":1,"boundary_alpha":0.5}]})", FDTD).isEmpty(),
          "obstacle materials");
}

// モックは設定を何も反映しないので、「古いソルバー」として振る舞う
static void onScreen(const QString &mock)
{
    QTemporaryDir tmp;
    Project p;
    for (int a = 0; a < 3; ++a) {
        p.mesh(a).nodes = { 0.0, 4.0 };
        p.mesh(a).divs = { 20 };
    }
    Feed f;
    f.x = f.y = f.z = 1.1;
    Probe r;
    r.x = r.y = r.z = 3.1;
    p.feeds() = { f };
    p.probes() = { r };
    p.operaAcoustic().solverBackend = int(GA);
    p.operaAcoustic().solverExecutable = mock;
    QString err;
    check(p.save(tmp.filePath("hall.ofd"), &err), "the project is saved");
    AcousticSolverTab tab(&p);
    const auto run = [&](const char *key) {
        QPushButton *b = nullptr;
        for (auto *q : tab.findChildren<QPushButton *>())
            if (q->text() == I18n::tr(key)) b = q;
        if (!b || !b->isEnabled()) return false;
        b->click();
        QElapsedTimer t;
        t.start();
        QApplication::processEvents();
        while (!b->isEnabled() && t.elapsed() < 30000) {
            QThread::msleep(5);
            QApplication::processEvents();
        }
        return b->isEnabled();
    };
    // 欄 (状態・ハイブリッドの結果) に出ている数と、ログに出ているか
    const QString head = I18n::tr("acs_ignored").section('%', 0, 0);
    const auto labels = [&](const QString &part) {
        int n = 0;
        for (auto *l : tab.findChildren<QLabel *>()) n += l->text().contains(part) ? 1 : 0;
        return n;
    };
    const auto logged = [&](const QString &part) {
        for (auto *l : tab.findChildren<QPlainTextEdit *>())
            if (l->toPlainText().contains(part)) return true;
        return false;
    };

    check(run("acs_run") && labels(head) == 0 && !logged(head), "default settings: no notice");
    p.acoustic().ga.hasDiffraction = p.acoustic().ga.diffraction = true;
    p.acoustic().angleDependentAbsorption = true;
    p.operaAcoustic().rirPath.clear();
    p.touch();
    const QString names = I18n::tr("acs_angledep") + " / " + I18n::tr("acs_ga_diffr");
    check(run("acs_run") && labels(head + names) == 1 && logged(head + names)
          && !p.operaAcoustic().rirPath.isEmpty(),
          "ignored settings are named, and the result is kept");

    // 一括 : 2 本ぶんの説明が、合成の結果の下に残る
    QTemporaryDir home;
    const QString ext = QFileInfo(mock).suffix().isEmpty()
        ? QString() : "." + QFileInfo(mock).suffix();
    check(QFile::copy(mock, home.filePath("ofdx_acoustic_fdtd" + ext))
          && QFile::copy(mock, home.filePath("ofdx_acoustic_ga" + ext)), "solvers copied");
    qputenv("OPENFDTD_ACOUSTICS_HOME", home.path().toLocal8Bit());
    p.operaAcoustic().solverExecutable.clear();
    p.touch();
    if (auto *cross = tab.findChild<QLineEdit *>("hyCross")) cross->setText("500");
    check(run("acs_hy_runlow") && labels(head + I18n::tr("acs_angledep")) == 2
          && labels(head + names) == 0, "low band only");
    check(run("acs_hy_runall"), "both bands ran");
    const QString done = I18n::tr("acs_hy_done").section('%', 0, 0);
    bool both = false;
    for (auto *l : tab.findChildren<QLabel *>())
        both |= !done.isEmpty() && l->text().startsWith(done)
             && l->text().count(head) == 2 && l->text().contains("ofdx_acoustic_fdtd")
             && l->text().contains("ofdx_acoustic_ga");
    check(both, "both bands: each solver is named under the combined result");
    p.acoustic().ga = AcousticOpts::GaParams();
    p.acoustic().angleDependentAbsorption = false;
    p.touch();
    check(run("acs_hy_runall") && labels(head) == 0, "settings back to default: the notice goes");
    qunsetenv("OPENFDTD_ACOUSTICS_HOME");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    compare();
    if (argc > 1) onScreen(QString::fromLocal8Bit(argv[1]));
    else check(false, "usage: ofdx_test_solver_ignored <mock solver>");
    std::printf("solver-ignored: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
