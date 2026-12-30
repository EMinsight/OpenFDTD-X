// test_opto_link.cpp — 変調器 → 光回路 → 受光器の時間領域 (optics/OptoLink)
//
// 参照: PhotonicCircuit の静特性、周回ごとの場を直接進める漸化式、MZI の閉形式、
// 1 次 RC の閉じた解、ガウス雑音の誤り率 ½·erfc(Q/√2)。
#include "optics/OptoLink.h"
#include "core/Project.h"
#include "tabs/SchematicTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace ofd;
using namespace ofd::optics;
using C = std::complex<double>;

static int g_checks = 0, g_fail = 0;
static void check(bool ok, const char *what)
{
    ++g_checks;
    if (!ok) { ++g_fail; printf("FAIL: %s\n", what); }
}
static void near(double v, double ref, double tol, const char *what)
{
    ++g_checks;
    if (!(std::fabs(v - ref) <= tol)) {
        ++g_fail;
        printf("FAIL: %s: %.12g vs %.12g\n", what, v, ref);
    }
}
static const double kPi = 3.14159265358979323846;

static RingResonator criticalRing()
{
    RingResonator r;
    r.radius_um = 10.0;
    r.kappa1 = 0.2;
    r.kappa2 = 0.2;
    r.couplerLoss_dB = 0.05;
    return r;
}

static void testRing()
{
    const RingResonator r = criticalRing();
    // 位相を止めれば静特性 (結合器の過剰損失・ドロップ側の結合も込み)
    double worst = 0.0;
    OptoLinkConfig c;
    c.ring = r;
    for (int i = 0; i < 60; ++i) {
        c.lambda_nm = 1545.0 + 0.17 * i;
        const C h = r.through(c.lambda_nm);
        worst = std::max(worst, std::abs(ringThroughAt(r, c.lambda_nm, 0.0,
                                                       [](double) { return 0.0; }) - h));
        worst = std::max(worst, std::fabs(c.transmission(0.0) - std::norm(h)));
    }
    check(worst < 1e-7, "ring: a constant voltage gives the static response");

    // 位相の段差: 1 周ごとの場を直接進めた値と比べる (独立な計算)
    const double T = r.wg.ng * r.circumference_um() * 1e-6 / 299792458.0;
    const double lam = 1550.1, jump = 0.15;
    const double t1 = std::sqrt(1 - r.kappa1 * r.kappa1), t2 = std::sqrt(1 - r.kappa2 * r.kappa2);
    const double g = std::pow(10.0, -r.couplerLoss_dB / 20.0);
    const C a = r.wg.transfer(lam, r.circumference_um());
    C in = 0.0;                                     // 結合器 1 の直後のリング内の場
    const C j(0, 1);
    for (int k = 0; k < 4000; ++k)
        in = g * (t1 * (g * t2 * a * in) - j * r.kappa1);
    worst = 0.0;
    double moved = 0.0;
    for (int k = 0; k < 300; ++k) {                 // 段差のあと k 周目
        const C back = g * t2 * a * std::polar(1.0, -jump) * in;
        const C out = g * (t1 - j * r.kappa1 * back);
        in = g * (t1 * back - j * r.kappa1);
        const C got = ringThroughAt(r, lam, (k + 0.5) * T,
                                    [&](double t) { return t >= 0.0 ? jump : 0.0; });
        worst = std::max(worst, std::abs(got - out));
        moved = std::max(moved, std::abs(out - r.through(lam)));
    }
    check(worst < 1e-7 && moved > 0.03, "ring: a step matches the field stepped round by round");
}

static void testSeries()
{
    // Q の高いリングは場を 1 周ずつ進める経路に入る。1 点ずつの和と比べる
    RingResonator r;
    r.kappa1 = r.kappa2 = 0.04;
    r.wg.loss_dBcm = 0.1;
    r.radius_um = 10.0;
    const int n = 4064;
    const double dt = 3e-12;
    std::vector<double> phase(size_t(n), 0.0);
    for (int i = 0; i < n; ++i) phase[size_t(i)] = 2e-3 * std::sin(2 * kPi * 9 * i / n);
    const auto at = [&](double t) {
        double u = std::fmod(t / dt, double(n));
        if (u < 0) u += n;
        const int i = std::min(int(u), n - 1);
        return phase[size_t(i)] + (phase[size_t((i + 1) % n)] - phase[size_t(i)]) * (u - i);
    };
    double lam = 1550.0, low = 1e9;
    for (int i = 0; i < 20000; ++i) {
        const double l = 1545.0 + 10.0 * i / 20000, p = std::norm(r.through(l));
        if (p < low) { low = p; lam = l; }
    }
    lam += 0.005;                                   // 共振の肩 (場がいちばん動く)
    const std::vector<C> e = ringThroughSeries(r, lam, phase, dt);
    double worst = 0.0, lo = 1e9, hi = 0.0;
    for (int i = 0; i < n; i += 37) {
        worst = std::max(worst, std::abs(e[size_t(i)] - ringThroughAt(r, lam, i * dt, at)));
        lo = std::min(lo, std::norm(e[size_t(i)]));
        hi = std::max(hi, std::norm(e[size_t(i)]));
    }
    check(hi - lo > 0.05, "ring: the high-Q case really modulates");
    check(worst < 1e-4, "ring: stepping round by round equals the sum");
}

static void testFilter()
{
    // 矩形波 (各 1 標本で立ち上がる): 厳密な周期定常解と比べる
    const int n = 4000;
    std::vector<double> x(size_t(n), 0.0);
    for (int i = 0; i < n / 2; ++i) x[size_t(i)] = 1.0;
    const double dt = 1e-12, f3 = 0.5e9, tau = 1 / (2 * kPi * f3), half = n / 2 * dt;
    const std::vector<double> y = lowPassPeriodic(x, dt, f3);
    const double top = 1 / (1 + std::exp(-half / tau));
    near(y[size_t(n / 2 - 1)], top, 2e-3, "filter: square wave end value");
    near(y[size_t(n / 4)], 1 - top * std::exp(-(n / 4) * dt / tau), 2e-3, "filter: decay");
    // 正弦波の振幅は 1/√2 (標本の間が直線なので h² の誤差)
    for (int i = 0; i < n; ++i) x[size_t(i)] = std::sin(2 * kPi * i / n);
    const std::vector<double> z = lowPassPeriodic(x, dt, 1 / (n * dt));
    near(*std::max_element(z.begin(), z.end()), std::sqrt(0.5), 1e-5, "filter: 3 dB point");
    near(z[0], -0.5, 1e-5, "filter: 45 degrees of lag at the 3 dB point");
    check(lowPassPeriodic(x, dt, 0.0) == x, "filter: no bandwidth limit");
}

static OptoLinkConfig mziLink()
{
    OptoLinkConfig c;
    c.useRing = false;
    c.mzi.length1_um = c.mzi.length2_um = 100.0;
    c.mzi.wg.loss_dBcm = 0.0;
    c.mzi.phaseShift_rad = kPi / 2;                 // 直交点
    c.shifterLength_um = 2000.0;
    c.vpiL_Vcm = 2.0;                               // Vπ = 10 V
    c.swing_Vpp = 4.0;
    c.bitRate_bps = 1e9;
    c.rx.bandwidth_Hz = 20e9;
    return c;
}

static void testMzi()
{
    OptoLinkConfig c = mziLink();
    near(c.phase(10.0), kPi, 1e-12, "mzi: Vpi from VpiL");
    // 結合器 2 個の MZI のバー: P = sin²((π/2 + Δφ)/2) (Δφ = 0 で両腕が打ち消す)
    const auto closed = [&](double v) { return std::pow(std::sin(0.5 * (kPi / 2 + kPi * v / 10)), 2); };
    near(c.transmission(2.0), closed(2.0), 1e-12, "mzi: static curve");
    const OptoLinkResult r = simulateLink(c);
    check(r.valid && !r.inverted, "mzi: solved");
    // 1 UI が時定数の 126 倍なので、ビットの終わりは静特性に着く
    near(r.mean1_A, 0.9 * 1e-3 * closed(2.0), 1e-9, "mzi: one level");
    near(r.mean0_A, 0.9 * 1e-3 * closed(-2.0), 1e-9, "mzi: zero level");
    near(r.extinction_dB, r.staticExtinction_dB, 1e-4, "mzi: extinction ratio");
    near(r.opening_A, r.mean1_A - r.mean0_A, 1e-9, "mzi: open eye");
    // 動作点を反対側の直交点へ移すと、明暗が入れ替わる以外は同じ
    c.mzi.phaseShift_rad = -kPi / 2;
    const OptoLinkResult q = simulateLink(c);
    check(q.inverted, "mzi: other quadrature is inverted");
    near(q.opening_A, r.opening_A, 1e-12, "mzi: same opening on the other side");
}

static void testNoise()
{
    // 符号間干渉なし・熱雑音だけ → ½·erfc(Q/√2), Q = (I₁ − I₀)/(2σ)
    OptoLinkConfig c = mziLink();
    c.laser_W = 60e-6;
    c.bitRate_bps = 0.5e9;
    c.rx.shot = c.rx.rin = false;
    const OptoLinkResult r = simulateLink(c);
    const double sigma = std::sqrt(4 * 1.380649e-23 * 298.15 / 50 * kPi / 2 * 20e9);
    const double q = (r.mean1_A - r.mean0_A) / (2 * sigma);
    check(r.berValid && q > 2 && q < 8, "noise: a usable operating point");
    // 1 と 0 の数は 64 : 63 なので、しきい値の最適化はほとんど効かない
    near(r.ber / (0.5 * std::erfc(q / std::sqrt(2.0))), 1.0, 2e-3, "noise: Gaussian error rate");
    c.rx.thermal = false;
    check(!simulateLink(c).berValid, "noise: no noise term, no error rate");
}

static void testDynamics()
{
    // 光子寿命の長いリング: ビットを速くすると開口が縮む。遅ければ静特性に着く
    OptoLinkConfig c;
    c.ring = criticalRing();
    c.ring.kappa1 = c.ring.kappa2 = 0.08;
    c.ring.couplerLoss_dB = 0.0;
    c.swing_Vpp = 2.0;
    c.vpiL_Vcm = 1.0;
    c.rx.bandwidth_Hz = 200e9;
    c.lambda_nm = bestWavelength_nm(c, 1550.0, 10.0);
    // 走査で選んだ波長の周りに、もっとよい波長は無い
    const auto gain = [c](double lam) {
        OptoLinkConfig q = c;
        q.lambda_nm = lam;
        return std::fabs(q.transmission(1.0) - q.transmission(-1.0));
    };
    double top = 0.0;
    for (int i = 0; i <= 200000; ++i) top = std::max(top, gain(1545.0 + 10.0 * i / 200000));
    check(gain(c.lambda_nm) >= top * (1 - 1e-9), "ring: best wavelength");
    c.bitRate_bps = 0.5e9;
    const OptoLinkResult slow = simulateLink(c);
    near(slow.extinction_dB, slow.staticExtinction_dB, 0.02, "ring: slow bits reach the static levels");
    // 寿命 = 1 周の時間 / (−2 ln(1 周の振幅))
    const double T = 4.2 * 2 * kPi * 10e-6 / 299792458.0;
    const double keep = (1 - 0.0064) * std::pow(10.0, -2.0 * 2 * kPi * 10e-4 / 20.0);
    near(slow.photonLifetime_s, -0.5 * T / std::log(keep), 1e-18, "ring: photon lifetime");
    c.bitRate_bps = 25e9;
    const OptoLinkResult fast = simulateLink(c);
    check(fast.opening_A < 0.8 * slow.opening_A, "ring: fast bits close the eye");
    // 電極の帯域でも縮む
    c.bitRate_bps = 10e9;
    const double open = simulateLink(c).opening_A;
    c.driveBandwidth_Hz = 3e9;
    check(simulateLink(c).opening_A < 0.9 * open, "drive: electrode bandwidth closes the eye");
    c.swing_Vpp = 0;
    check(!simulateLink(c).valid, "link: bad input is refused");
}

static void testTab()
{
    Project p;
    SchematicTab tab(&p);
    auto *mode = tab.findChild<QComboBox *>("sch_mode");
    auto *result = tab.findChild<QLabel *>("sch_sim_result");
    auto *box = tab.findChild<QWidget *>("sch_mx_box");
    auto *lam = tab.findChild<QDoubleSpinBox *>("sch_mx_lam");
    auto *autoLam = tab.findChild<QCheckBox *>("sch_mx_auto");
    check(mode && result && box && lam && autoLam, "tab: widgets");
    if (!mode || !result || !box || !lam || !autoLam) return;
    const QString freq = result->text();
    check(!box->isVisibleTo(&tab), "tab: settings hidden in the frequency mode");
    mode->setCurrentIndex(2);
    const QString mixed = result->text();
    check(box->isVisibleTo(&tab) && mixed != freq && !mixed.contains('%'), "tab: mixed mode runs");
    check(autoLam->isChecked() && !lam->isEnabled() && lam->value() != 1550.0,
          "tab: wavelength is chosen automatically");
    autoLam->setChecked(false);
    lam->setValue(lam->value() + 2.0);
    check(lam->isEnabled() && result->text() != mixed, "tab: manual wavelength is used");
    mode->setCurrentIndex(0);
    check(result->text() == freq, "tab: back to the frequency mode");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testRing();
    testSeries();
    testFilter();
    testMzi();
    testNoise();
    testDynamics();
    testTab();
    printf("opto_link: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
