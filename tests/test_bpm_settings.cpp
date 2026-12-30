// test_bpm_settings.cpp — BPM の画面の設定が、obpm のキーとして .ofd に出るか。
#include "I18n.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "kernel/Runner.h"
#include "tabs/PhotonicsSolversTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QTemporaryDir>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
// .ofd の中の、BPM の解き方の行
QStringList method(const Project &p)
{
    QStringList l;
    for (const QString &s : OfdIO::serialize(p).split('\n'))
        for (const char *k : { "wideangle", "polarization", "refindex", "launch", "evdamp", "# wideangle", "beam" })
            if (s.startsWith(QLatin1String(k) + QStringLiteral(" ="))) l << s;
    return l;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    const QString file = dir.filePath("a.ofd");
    {
        QFile f(file);
        f.open(QIODevice::WriteOnly);
        f.write("OpenBPM 2 2\ntitle = t\nxmesh = 0 10 1\nymesh = 0 10 1\nzmesh = 0 10 1\n"
                "beam = 0.2\nwideangle = 1\n# wideangle = 2\nrefindex = 1.444\nfrequency2 = 1e8 1e8 0\nsolver = 1 1 1e-3\nend\n");
    }
    const QStringList original = { "beam = 0.2", "wideangle = 1", "# wideangle = 2", "refindex = 1.444" };
    Project p;
    const bool read = p.load(file);
    std::printf("%s\n", qPrintable(method(p).join(" | ")));
    check(read && method(p) == original, "a file by hand comes back as it was");
    check(p.activeDomain() == Domain::Optical && Runner::kernelForProject(p) == Kernel::BPM, "an OpenBPM file is run with obpm");
    OpticalOpts &o = p.optical();
    o.bpmAlgorithm = 3;
    o.bpmPolarization = 1;
    check(method(p) == original, "nothing is written until asked");

    // ── 渡す ──
    o.bpmToKernel = true;
    o.bpmInputMode = 0;
    const QStringList kept = { "beam = 0.2", "# wideangle = 2" };
    check(method(p) == QStringList({ "wideangle = 2", "polarization = x", "launch = mode 0" }) + kept, "the settings replace the same keys only");
    o.bpmAlgorithm = 1; o.bpmPolarization = 3; o.bpmPolAngle_deg = 90; o.bpmEvdamp = 0.1; o.bpmAutoIndex = false; o.bpmRefIndex = 1.5; o.bpmInputMode = 1;
    check(method(p) == QStringList({ "polarization = full 90", "evdamp = 0.1", "refindex = 1.5", "launch = mode 1" }) + kept, "full vector");
    o.bpmAlgorithm = 2; o.bpmPolarization = 2; o.bpmInputMode = 3;
    check(method(p) == QStringList({ "wideangle = 1", "polarization = y", "refindex = 1.5", "launch = gauss" }) + kept,
          "the damping is left out where obpm would refuse it");
    o.solver = OpticalSolver::FDTD;
    check(method(p) == original, "another solver keeps the file");
    o.solver = OpticalSolver::BPM;

    // ── 保存して開き直し、切る ──
    const QString second = dir.filePath("b.ofd");
    check(p.save(second), "saved");
    Project q;
    check(q.load(second) && q.optical().bpmToKernel && !q.optical().bpmAutoIndex && q.optical().bpmPolarization == 2
              && q.optical().bpmPolAngle_deg == 90 && q.optical().bpmEvdamp == 0.1 && q.optical().bpmAlgorithm == 2 && method(q) == method(p),
          "the settings come back, and each line is there once");
    {
        const QString rcwa = dir.filePath("r.ofd");
        QFile f(rcwa);
        f.open(QIODevice::WriteOnly);
        f.write("OpenRCWA 4 2\nxmesh = 0 10 1\nymesh = 0 10 1\nzmesh = 0 10 1\nrcwa = 3 6e-7\nrcwalayer = 1 1 1 0\n"
                "rcwalayer = 2 1 0.5 1e-7\nrcwalayer = 1 1 1 0\nfrequency1 = 5e14 5e14 0\nend\n");
        f.close();
        Project r;
        check(r.load(rcwa) && Runner::kernelForProject(r) == Kernel::RCWA, "and an RCWA file with orcwa");
        QFile g(dir.filePath("e.ofd"));
        g.open(QIODevice::WriteOnly);
        g.write("OpenFDTD 4 2\nxmesh = 0 10 1\nymesh = 0 10 1\nzmesh = 0 10 1\nend\n");
        g.close();
        Project e;
        check(e.load(g.fileName()) && e.activeDomain() == Domain::EM && Runner::kernelForProject(e) == Kernel::FDTD, "a plain file changes no domain");
    }
    q.optical().bpmToKernel = false;
    check(method(q) == kept, "switching it off removes them");
    Project plain;
    plain.save(dir.filePath("c.ofd"));
    QFile side(dir.filePath("c.ofdx"));
    side.open(QIODevice::ReadOnly);
    const QByteArray bytes = side.readAll();
    check(!bytes.contains("to_kernel") && !bytes.contains("auto_index") && !bytes.contains("evdamp"), "the defaults write no key");

    // ── 画面 ──
    PhotonicsSolversTab tab(&q);
    auto *pass = tab.findChild<QCheckBox *>("bpmPass");
    auto *note = tab.findChild<QLabel *>("bpmNote");
    check(pass && note && !pass->isChecked() && note->text() == I18n::tr("psol_bpm_n_off"), "the screen says that nothing is passed");
    if (!pass || !note) return 1;
    pass->setChecked(true);
    check(q.optical().bpmToKernel && note->text().contains("wideangle = 1, polarization = y, refindex = 1.5, launch = gauss")
              && note->text().contains(I18n::tr("psol_bpm_n_evd")), "and then what is passed");
    q.optical().bpmAlgorithm = 3;                 // 光学タブでの変更
    q.touch();
    pass->setChecked(false);
    check(q.optical().bpmAlgorithm == 3 && !q.optical().bpmToKernel, "a change made in the other tab is not overwritten");
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
