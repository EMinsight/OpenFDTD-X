// test_sound_channel.cpp — SOFAR チャネルの計算 (core/SoundChannel) と画面の説明
#include "I18n.h"
#include "core/Project.h"
#include "core/SoundChannel.h"
#include "io/BellhopIO.h"
#include "tabs/UnderwaterTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace ofd;
using channel::Sample;

static int g_checks = 0, g_fail = 0;
static void check(bool ok, const char *what)
{
    ++g_checks;
    if (!ok) { ++g_fail; std::printf("FAIL: %s\n", what); }
}
static bool about(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

static double speed(const std::vector<Sample> &p, double z, double *slope)
{
    for (std::size_t i = 1; i < p.size(); ++i)
        if (z <= p[i].depth_m || i + 1 == p.size()) {
            *slope = (p[i].c_mps - p[i - 1].c_mps) / (p[i].depth_m - p[i - 1].depth_m);
            return p[i - 1].c_mps + *slope * (z - p[i - 1].depth_m);
        }
    return 0;
}

// Snell の法則を使わない独立な確かめ: 射線の微分方程式 dz/ds = sinθ、dθ/ds = −cosθ·c'/c を刻んで解く
static void trace(const std::vector<Sample> &p, double z, double deg, double *top, double *low)
{
    double a = deg * 3.14159265358979 / 180.0, g = 0;
    *top = *low = z;
    const double h = 2.0;
    for (int i = 0; i < 60000; ++i) {
        const double c = speed(p, z, &g);
        const double zm = z + 0.5 * h * std::sin(a), am = a - 0.5 * h * std::cos(a) * g / c;
        const double cm = speed(p, zm, &g);
        z += h * std::sin(am);
        a -= h * std::cos(am) * g / cm;
        *top = std::min(*top, z);
        *low = std::max(*low, z);
        if (z < -50 || z > 6000) return;
    }
}

// 自動 (0) のときの入力
static QString env0(UnderwaterOpts u) { u.srcDepth_m = 500; return BellhopIO::envText(u); }

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const std::vector<Sample> deep{ { 0, 1520 }, { 1000, 1480 }, { 5000, 1550 } };
    auto r = channel::analyse(deep, 5000, 1000);
    // 上は 1520、下は 1550 まで。acos(1480/1520) = 13.18°、1520 に戻る深さは 1000 + 40/70 × 4000
    check(r.valid && r.hasAxis && r.axisDepth_m == 1000 && r.axisSpeed_mps == 1480, "the axis");
    check(r.trapped && r.limitedBySurface && about(r.limitAngle_deg, 13.17355, 1e-3) && about(r.upperTurn_m, 0, 1e-9)
              && about(r.lowerTurn_m, 3285.714, 1e-2), "a source on the axis");
    check(r.hasCriticalDepth && about(r.criticalDepth_m, 3285.714, 1e-2) && about(r.depthExcess_m, 1714.286, 1e-2), "the critical depth");
    double top, low;
    trace(deep, 1000, r.limitAngle_deg - 0.1, &top, &low);
    check(top > 0 && top < 40 && low < 3285.8 && low > 3220, "a traced ray just inside the limit turns before both");
    trace(deep, 1000, r.limitAngle_deg + 0.1, &top, &low);
    check(top < 0, "a traced ray just outside reaches the surface");

    r = channel::analyse(deep, 5000, 3000);                 // c = 1515
    check(about(r.sourceSpeed_mps, 1515, 1e-9) && about(r.limitAngle_deg, 4.64858, 1e-3) && about(r.lowerTurn_m, 3285.714, 1e-2),
          "a source below the axis");
    trace(deep, 3000, -(r.limitAngle_deg - 0.05), &top, &low);
    check(top > 0 && low < 3286, "it is traced as well");
    r = channel::analyse(deep, 5000, 0);
    check(r.valid && r.hasAxis && !r.trapped, "a source at the surface has no such sound");
    r = channel::analyse(deep, 5000, 4000);                 // 上も下も 1532.5 を超えるが、上は 1520 どまり
    check(!r.trapped, "nor has one below the critical depth");
    r = channel::analyse(deep, 2000, 1000);                 // 海底で 1497.5
    check(r.trapped && !r.limitedBySurface && about(r.limitAngle_deg, 8.76793, 1e-3) && about(r.upperTurn_m, 562.5, 1e-6)
              && about(r.lowerTurn_m, 2000, 1e-9) && !r.hasCriticalDepth, "shallow water is limited by the bottom");
    r = channel::analyse({ { 0, 1500 }, { 1000, 1520 } }, 1000, 100);
    check(r.valid && !r.hasAxis && !r.trapped, "no channel when the speed only rises");
    r = channel::analyse(deep, 8000, 1000);
    check(about(r.lowerTurn_m, 3285.714, 1e-2) && about(r.depthExcess_m, 8000 - 3285.714, 1e-2), "the last speed holds below the table");
    check(!channel::analyse({ { 0, 1500 } }, 100, 10).valid && !channel::analyse({ { 0, 1500 }, { 0, 1510 } }, 100, 10).valid
              && !channel::analyse(deep, 100, 200).valid && !channel::analyse({ { 0, 1500 }, { 9, std::nan("") } }, 100, 10).valid,
          "bad input is refused");

    // 画面
    Project p;
    UnderwaterTab tab(&p);
    UnderwaterOpts &u = p.underwater();
    u.ssp = { { 0, 1520 }, { 1000, 1480 }, { 5000, 1550 } };
    u.srcDepth_m = 1000;
    p.touch();
    auto *hint = tab.findChild<QLabel *>("uwSofarHint");
    auto *box = tab.findChild<QCheckBox *>("uwSofar");
    const QString plain = I18n::tr("uwx_sofar_depth").arg(1000);
    check(hint && box && !box->isChecked() && hint->text() == plain, "screen: only the axis while the box is off");
    const QString env = BellhopIO::envText(u);
    box->setChecked(true);
    check(hint->text().contains(I18n::tr("uwx_sofar_trapped").arg("1000", "1480.0", "13.2", "0", "3286", I18n::tr("uwx_sofar_surface")))
              && hint->text().contains(I18n::tr("uwx_sofar_crit").arg("3286", "1714")), "screen: the range of angles and the critical depth");
    check(BellhopIO::envText(u) == env, "screen: the BELLHOP input does not change");
    u.srcDepth_m = 4000;
    p.touch();
    check(hint->text().contains(I18n::tr("uwx_sofar_open").arg("4000")), "screen: follows the source depth");
    check(!hint->text().contains(I18n::tr("uwx_sofar_flat")), "screen: no caveat for a flat bottom");
    u.bathymetry = { { 0, 5000 }, { 50, 4000 } };
    p.touch();
    check(hint->text().contains(I18n::tr("uwx_sofar_flat")), "screen: the caveat with a sloping bottom");
    u.ssp = { { 0, 1500 }, { 1000, 1520 } };
    p.touch();
    check(hint->text() == I18n::tr("uwx_sofar_none"), "screen: no channel");
    // 音源の深さの欄
    auto *depth = tab.findChild<QDoubleSpinBox *>("uwSrcDepth");
    u.ssp = { { 0, 1520 }, { 1000, 1480 }, { 5000, 1550 } };
    u.bathymetry.clear();
    u.srcDepth_m = 0;
    emit p.loaded();
    check(depth && depth->text() == I18n::tr("uwx_src_auto") && BellhopIO::envText(u) == env0(u), "depth: automatic at first");
    depth->setValue(1250.5);
    check(u.srcDepth_m == 1250.5 && BellhopIO::envText(u).contains("\n1250.5 /") && hint->text().contains("1250.5"),
          "depth: goes to the BELLHOP input and the explanation");
    u.srcDepth_m = 333.3333;
    emit p.loaded();
    box->setChecked(!box->isChecked());
    check(u.srcDepth_m == 333.3333, "depth: a finer value in the file is not rounded");
    std::printf("sound_channel: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
