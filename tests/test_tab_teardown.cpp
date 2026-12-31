// test_tab_teardown.cpp — 外部プロセスの実行中にタブを消しても安全なことの回帰テスト。
//
// タブが起動するプロセスと同じ形 (タブの直接の子の QProcess で、finished をタブを
// 受け手にして受ける) を外から付けて、実行中にタブを消す。消える途中で finished が
// 届けば、本物の処理は消えたメンバーに触って落ちる (kernel/ChildProcess.h)。
// 子プロセスはこの実行ファイル自身を --sleep で使うので、どの OS でも動く。
#include <QApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QThread>

#include <cstdio>
#include <cstring>

#include "core/Project.h"
#include "tabs/AnalysisGroupsTab.h"
#include "tabs/CircuitSolversTab.h"
#include "tabs/GeometryTab.h"
#include "tabs/H5ViewerTab.h"
#include "tabs/PhotonicsSolversTab.h"
#include "tabs/ReceivedSoundPanel.h"
#include "tabs/ScriptsTab.h"
#include "tabs/ThinFilmTab.h"

static int g_checks = 0;
static int g_failures = 0;

static void check(bool cond, const char *tab, const char *what)
{
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s: %s\n", tab, what);
    }
}

template <class Tab, class... Args>
static void teardown(const char *name, Args... args)
{
    ofd::Project project;
    auto *tab = new Tab(&project, args...);
    auto *proc = new QProcess(tab);
    bool delivered = false;
    QObject::connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
                     tab, [&delivered] { delivered = true; });
    proc->start(QCoreApplication::applicationFilePath(), { QStringLiteral("--sleep") });
    check(proc->waitForStarted(10000), name, "child process starts");
    QElapsedTimer t;
    t.start();
    delete tab;
    check(!delivered, name, "finished must not reach a tab being destroyed");
    check(t.elapsed() < 10000, name, "the child process is stopped, not waited for");
}

int main(int argc, char **argv)
{
    if (argc > 1 && !std::strcmp(argv[1], "--sleep")) {
        QThread::sleep(20);
        return 0;
    }
    QApplication app(argc, argv);
    teardown<ofd::CircuitSolversTab>("CircuitSolversTab");
    teardown<ofd::PhotonicsSolversTab>("PhotonicsSolversTab");
    teardown<ofd::GeometryTab>("GeometryTab");
    teardown<ofd::AnalysisGroupsTab>("AnalysisGroupsTab");
    teardown<ofd::ScriptsTab>("ScriptsTab");
    teardown<ofd::H5ViewerTab>("H5ViewerTab");
    teardown<ofd::ThinFilmTab>("ThinFilmTab");
    teardown<ofd::ReceivedSoundPanel>("ReceivedSoundPanel", [] { return ofd::SoundDrop(); });
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
