// test_waveguide_device.cpp — 断面から求めた導波路・リング・MZI の値と、光解析タブの表示。
#include "I18n.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "optics/FdeModeSolver.h"
#include "optics/WaveguideDevice.h"
#include "tabs/OpticalTab.h"
#include "tabs/WaveguideDevicePanel.h"
#include "widgets/MiniPlot.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

using namespace ofd;
using namespace ofd::optics;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
bool near(double a, double b, double rel) { return std::fabs(a - b) <= rel * std::fabs(b); }

QString runPanel(WaveguideDevicePanel &w)
{
    w.compute();
    QElapsedTimer t;
    t.start();
    while (w.running() && t.elapsed() < 120000) QApplication::processEvents(QEventLoop::AllEvents, 20);
    return w.findChild<QLabel *>("wgdStatus")->text();
}

// y に一様な 2 枚のスラブ (厚さ d、隙間 s) の TE 超モード。x は界面に垂直、電界は界面に平行
// 偶: κ tan(κd − φ)… を直接 2 分法で解く: コアの左端で E'/E = γ tanh(γs/2) (偶) / γ coth(γs/2) (奇)
double slabSupermode(double k0, double n1, double n2, double d, double s, bool even)
{
    double lo = n2 + 1e-9, hi = n1 - 1e-9;
    const auto f = [&](double n) {        // 基本モードでは n について単調
        const double kx = k0 * std::sqrt(n1 * n1 - n * n), g = k0 * std::sqrt(n * n - n2 * n2);
        const double left = even ? g * std::tanh(0.5 * g * s) : g / std::tanh(0.5 * g * s);
        return kx * d - std::atan(left / kx) - std::atan(g / kx);
    };
    for (int i = 0; i < 200; ++i) {
        const double mid = 0.5 * (lo + hi);
        (f(mid) > 0 ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

QByteArray sidecar(const Project &p, const QString &path)
{
    if (!OfdxIO::save(path, p)) return QByteArray();
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // ── 左端の対称面: 2 枚のスラブの偶・奇の超モードの厳密解 ──
    {
        const double lam = 1.55, n1 = 2.0, n2 = 1.45, d = 0.4, s = 0.4;
        const double k0 = 2 * 3.14159265358979323846 / lam;
        for (int mirror : { 1, -1 }) {
            double err[2] = { 0, 0 };
            for (int level = 0; level < 2; ++level) {
                const double h = 0.02 / (level + 1);
                CrossSection cs;
                cs.dx_um = h; cs.dy_um = 0.05;
                cs.nx = int(std::lround(3.0 / h)); cs.ny = 60;
                cs.n.assign(std::size_t(cs.nx) * cs.ny, n2);
                cs.core.assign(cs.n.size(), 0);
                const int a = int(std::lround(0.5 * s / h)), b = a + int(std::lround(d / h));
                for (int iy = 0; iy < cs.ny; ++iy)
                    for (int ix = a; ix < b; ++ix) { cs.n[iy * cs.nx + ix] = n1; cs.core[iy * cs.nx + ix] = 1; }
                SolveOptions o;
                o.modes = 1;
                o.leftMirror = mirror;
                const std::vector<ModeResult> r = solveModes(cs, lam, o);
                if (r.empty()) { check(false, "the half structure guides"); return 1; }
                // y の Dirichlet の窓の量子化を離散の閉形式で除く
                const double q = 2.0 / cs.dy_um * std::sin(3.14159265358979323846 / (2.0 * (cs.ny + 1))) / k0;
                err[level] = std::sqrt(r[0].neff * r[0].neff + q * q) - slabSupermode(k0, n1, n2, d, s, mirror > 0);
            }
            std::printf("mirror %d: %.3e %.3e\n", mirror, err[0], err[1]);
            check(std::fabs(err[1]) < 2e-4 && std::fabs(err[0] / err[1] - 4.0) < 0.6,
                  "a mirror plane gives the exact supermode, second order in the grid");
        }
    }

    // ── 導波路: 450 x 220 nm の Si / SiO2 ──
    StripGuide g;
    const std::vector<GuideMode> te = guideModes(g, true, 2), tm = guideModes(g, false, 2);
    check(te.size() == 1 && tm.size() == 1 && te[0].neff > tm[0].neff && te[0].gamma > tm[0].gamma, "one TE and one TM mode");
    const GuideIndex i = guideIndex(g, true);
    check(i.valid && i.neff == te[0].neff && i.ng > 3.9 && i.ng < 4.4, "the group index of a silicon wire");
    {
        // 温度係数 ≈ コアの dn/dT × (ng の寄与) — コア・クラッドの dn/dT の間には収まらない (強い閉じ込め) が、桁は決まる
        StripGuide hot = g;
        hot.temp_C += 20;
        const double diff = (guideModes(hot, true, 1)[0].neff - i.neff) / 20;
        check(near(i.dneffdT_perK, diff, 1e-9) && i.dneffdT_perK > 1.7e-4 && i.dneffdT_perK < 2.3e-4, "the temperature coefficient");
    }
    g.lambda_um = 1.2;
    check(!guideIndex(g, true).valid && guideModes(g, true, 1).empty(), "outside the material data there is no value");
    g.lambda_um = 1.55;

    // ── 結合: 隙間に対して指数、格子によらない ──
    const CouplingFit c1 = parallelCoupling(g, true, 0.2), c2 = parallelCoupling(g, true, 0.3);
    check(c1.valid && c2.valid && near(std::log(c1.c_per_um / c2.c_per_um) / 0.1, c1.decay_per_um, 0.03), "exponential in the gap");
    // 減衰は、クラッドの中の裾 √(neff² − n²)·k0 に近い
    check(near(c1.decay_per_um, 2 * 3.14159265358979323846 / 1.55 * std::sqrt(i.neff * i.neff - 1.444 * 1.444), 0.15),
          "with the decay of the evanescent tail");
    StripGuide fine = g;
    fine.grid_um = 0.01;
    check(near(parallelCoupling(fine, true, 0.2).c_per_um, c1.c_per_um, 0.01), "and independent of the grid");
    check(near(ringKappa(c1, 20) / ringKappa(c1, 5), 2.0, 0.03) && ringKappa(c1, 0) == 0.0, "kappa grows with the root of the radius");
    {
        // 結合の位相の閉形式と数値積分
        double phase = 0;
        for (int k = -20000; k < 20000; ++k) {
            const double z = (k + 0.5) * 5e-4;
            phase += c1.c_per_um * std::exp(-c1.decay_per_um * z * z / 10) * 5e-4;
        }
        check(near(ringKappa(c1, 5), std::sin(phase), 1e-6), "the phase is the integral along the bend");
    }

    // ── 共振器の閉形式と、掃引から読んだ値 ──
    RingResonator ring;
    ring.wg.ng = i.ng;
    ring.wg.neff = i.neff;
    ring.radius_um = 10;
    ring.kappa1 = ring.kappa2 = 0.2;
    const RingValues v = ringValues(ring);
    const ResonatorMetrics m = analyseSweep(sweepRing(ring, 1535, 1565, 60001));
    std::printf("fsr %.4f %.4f fwhm %.5f %.5f Q %.0f %.0f\n", v.fsr_nm, m.fsr_nm, v.fwhm_nm, m.fwhm_nm, v.qFactor, m.qFactor);
    check(v.valid && m.valid && near(v.fsr_nm, m.fsr_nm, 0.02) && near(v.fwhm_nm, m.fwhm_nm, 0.03) && near(v.finesse, v.fsr_nm / v.fwhm_nm, 1e-12),
          "FSR, width and Q agree with the swept spectrum");
    ring.kappa1 = ring.kappa2 = 0.99;
    check(!ringValues(ring).valid, "no width when the coupling is too strong");

    // ── 画面 ──
    Project p;
    QTemporaryDir dir;
    const QString file = dir.filePath("a.ofdx");
    const QByteArray before = sidecar(p, file);
    OpticalTab tab(&p);
    QList<WaveguideDevicePanel *> panels;
    for (const char *n : { "wgdModes", "wgdRing", "wgdMzi" })
        if (auto *w = tab.findChild<WaveguideDevicePanel *>(n)) panels << w;
    check(panels.size() == 3, "the three sections have a panel");
    if (panels.size() != 3) return 1;
    p.optical().wgTM1 = true;
    p.touch();
    const QString modes = runPanel(*panels[0]), rings = runPanel(*panels[1]), mzi = runPanel(*panels[2]);
    std::printf("%s\n---\n%s\n---\n%s\n", qPrintable(modes), qPrintable(rings), qPrintable(mzi));
    check(modes.contains("TE0: neff " + QString::number(i.neff, 'f', 4)) && modes.contains(I18n::tr("wgd_mode_no").arg("TM1")) && !modes.contains("TM0"),
          "the checked modes are listed");
    check(rings.contains(QString::number(std::pow(ringKappa(c1, 5), 2), 'g', 3)) && rings.contains(I18n::tr("wgd_two")), "the ring uses the gap");
    check(mzi.contains(QString::number(analyticFsr_nm(1550, i.ng, 50), 'g', 4)) && mzi.contains("K·mm"), "the interferometer uses the arm difference");
    p.optical().ringThruPort = false;
    p.touch();
    check(!panels[1]->findChild<MiniPlot *>()->isHidden() && panels[1]->findChild<QLabel *>("wgdStatus")->text() == rings, "the port choice only changes the plot");
    p.optical().ringGap_nm = 250;
    p.touch();
    check(panels[1]->findChild<MiniPlot *>()->isHidden() && panels[1]->findChild<QLabel *>("wgdStatus")->text() != rings
              && panels[2]->findChild<QLabel *>("wgdStatus")->text() == mzi, "another gap clears the ring only");
    p.optical().ringGap_nm = 0;
    check(runPanel(*panels[1]) == I18n::tr("wgd_e_device"), "a gap of zero is refused");
    p.optical().wgWidth_nm = 100;
    p.optical().wgHeight_nm = 60;
    check(runPanel(*panels[2]) == I18n::tr("wgd_e_mode").arg(1550), "a core that is too small guides nothing");

    // ── 保存 ──
    {
        Project q;
        check(!before.isEmpty() && sidecar(q, file) == before && !before.contains("width_nm"), "the default file is unchanged");
        p.optical().wgCore = "Si3N4";
        Project back;
        check(OfdxIO::save(file, p) && OfdxIO::load(file, back) && back.optical().wgWidth_nm == 100 && back.optical().wgHeight_nm == 60
                  && back.optical().wgCore == "Si3N4" && back.optical().wgClad == "SiO2", "the cross-section is saved");
    }

    // ── 波長範囲 → 周波数1 ──
    auto *button = tab.findChild<QPushButton *>("opticalLambdaToFreq");
    p.optical().lambdaMin = 1500; p.optical().lambdaMax = 1600; p.optical().lambdaDiv = 11;
    p.touch();
    check(button && button->isEnabled(), "the solver frequencies differ from the range");
    if (button) button->click();
    check(near(p.general().f1min, 299792458.0 / 1600e-9, 1e-12) && near(p.general().f1max, 299792458.0 / 1500e-9, 1e-12) && p.general().f1div == 10
              && !button->isEnabled(), "the button copies the range");
    p.optical().lambdaMin = 0;
    check(!OpticalTab::wavelengthsToFrequency(p) && p.general().f1div == 10, "an impossible range changes nothing");

    // ── 他のタブの変更を、古い表示で書き戻さない ──
    p.optical().lambdaMin = 1510;
    p.optical().ringGap_nm = 180;
    p.touch();
    p.optical().ringRadius_um = 7;       // touch していない変更は、次の changed で出る
    p.touch();
    for (QLineEdit *e : tab.findChildren<QLineEdit *>())
        if (e->text() == "7") { e->setText("8"); emit e->editingFinished(); break; }
    check(p.optical().ringRadius_um == 8 && p.optical().lambdaMin == 1510 && p.optical().ringGap_nm == 180, "an edit here keeps what other tabs changed");
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
