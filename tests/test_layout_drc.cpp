// test_layout_drc.cpp — レイアウトの最小線幅・最小間隔 (io/LayoutDrc)
//
// 期待値は図形の作り方から決まる寸法。実際の設計ツールの出力 (mzi.gds) は、
// KLayout 0.30 の width_check / space_check で測った値と比べる。
#include "I18n.h"
#include "core/Project.h"
#include "io/GdsGeometry.h"
#include "io/LayoutDrc.h"
#include "tabs/LayoutGDSTab.h"

#include <QApplication>
#include <QPushButton>
#include <QTableWidget>

#include <cmath>
#include <cstdio>

using namespace ofd;

static int g_checks = 0, g_failures = 0;
static void check(bool ok, const QString &what)
{
    ++g_checks;
    if (!ok) { ++g_failures; std::printf("FAIL: %s\n", qPrintable(what)); }
}

static constexpr double kPi = 3.14159265358979323846;
static constexpr double kW = 80e-9, kS = 100e-9;      // 画面と同じしきい値

struct Layout {
    QVector<DrcRect> r;
    double step = 0.02;                               // [μm]

    // 座標は μm。画面の取り込みと同じ分解で階段にする
    Layout &poly(const QVector<QPointF> &pts)
    {
        GdsPolygon p;
        for (const QPointF &q : pts) { p.x_m << q.x() * 1e-6; p.y_m << q.y() * 1e-6; }
        for (const GdsRect &q : decomposePolygon(p, step * 1e-6).rects)
            r.push_back({ q.x0, q.x1, q.y0, q.y1, 0, 0.22e-6, 2 });
        return *this;
    }
    Layout &box(double x0, double y0, double x1, double y1, double z0 = 0,
                double z1 = 0.22, int mat = 2)
    {
        r.push_back({ x0 * 1e-6, x1 * 1e-6, y0 * 1e-6, y1 * 1e-6, z0 * 1e-6, z1 * 1e-6,
                      mat });
        return *this;
    }
    // 中心 (cx, cy)、長さ 6・幅 w の帯を deg だけ傾ける
    Layout &bar(double w, double deg, double cx = 0, double cy = 0)
    {
        const double c = std::cos(deg * kPi / 180), s = std::sin(deg * kPi / 180);
        QVector<QPointF> p;
        for (const QPointF &q : { QPointF(-3, -w / 2), QPointF(3, -w / 2),
                                  QPointF(3, w / 2), QPointF(-3, w / 2) })
            p << QPointF(cx + c * q.x() - s * q.y(), cy + s * q.x() + c * q.y());
        return poly(p);
    }
    // 半径 radius (中心線)・幅 w の輪。穴は切れ目でつなぐ (GDS の表し方)
    Layout &ring(double radius, double w)
    {
        QVector<QPointF> p;
        for (int side = 0; side < 2; ++side)
            for (int k = 0; k <= 256; ++k) {
                const double t = 2 * kPi * (side ? 256 - k : k) / 256;
                const double a = radius + (side ? -w / 2 : w / 2);
                p << QPointF(a * std::cos(t), a * std::sin(t));
            }
        return poly(p);
    }
    DrcResult run() const { return layoutDrc(r, kW, kS); }
};

// 違反の数と、最小値が want [nm] から tol 以内か (want < 0 = 測るものが無い)
static void expect(const DrcMeasure &m, int violations, double want, double tol,
                   const QString &what)
{
    const double got = m.valid ? m.min_m * 1e9 : -1;
    check(m.violations == violations && std::fabs(got - want) <= tol,
          QStringLiteral("%1: %2 violations (want %3), min %4 nm (want %5)")
              .arg(what).arg(m.violations).arg(violations).arg(got).arg(want));
}

static void testStraight()
{
    DrcResult d = Layout().box(0, 0, 5, 0.05).run();
    expect(d.width, 1, 50, 1e-3, "thin line");
    expect(d.spacing, 0, -1, 0, "one figure has no spacing");
    expect(Layout().box(0, 0, 5, 0.08).run().width, 0, 80, 1e-3, "exactly the limit");
    expect(Layout().box(0, 0, 0.06, 0.06).run().width, 1, 60, 1e-3, "small dot");

    // 並んだ 2 本: すき間 50 / 100 (ちょうど) / 400 nm
    expect(Layout().box(0, 0, 5, 1).box(0, 1.05, 5, 2).run().spacing, 1, 50, 1e-3, "gap 50");
    expect(Layout().box(0, 0, 5, 1).box(0, 1.1, 5, 2).run().spacing, 0, 100, 1e-3, "gap 100");
    expect(Layout().box(0, 0, 5, 1).box(0, 1.4, 5, 2).run().spacing, 0, 400, 1e-3, "gap 400");
    // 角どうし: 30 / 40 / 50 の直角三角形
    expect(Layout().box(0, 0, 1, 1).box(1.03, 1.04, 2, 2).run().spacing, 1, 50, 1e-3,
           "corner to corner");

    // 触れ合う形状は 1 つの図形。20 nm の短いつなぎも、その両側の距離も数えない
    d = Layout().box(0, 0, 3, 0.5).box(3, 0, 3.02, 0.5).box(3.02, 0, 6, 0.5).run();
    check(d.figures == 1, "touching boxes are one figure");
    expect(d.width, 0, 500, 1e-3, "short link");
    expect(d.spacing, 0, -1, 0, "short link");
    // 1 つの図形の切れ込みは間隔として数える
    d = Layout().box(0, 0, 2, 1).box(0, 1, 1, 3).box(1.05, 1, 2, 3).run();
    expect(d.spacing, 1, 50, 1e-3, "slit in one figure");
    expect(d.width, 0, 950, 1e-3, "slit in one figure");
}

static void testLayers()
{
    // 高さが違う層どうしの距離は間隔ではない
    expect(Layout().box(0, 0, 5, 1).box(0, 1.05, 5, 2, 1.0, 1.5, 1).run().spacing, 0, -1, 0,
           "metal above the core");
    // 同じ高さなら材料が違っても数える
    expect(Layout().box(0, 0, 5, 1).box(0, 1.05, 5, 2, 0, 0.22, 3).run().spacing, 1, 50,
           1e-3, "another material side by side");
    // 上の層が、下の層のすき間や細さを隠さない
    const DrcResult d = Layout().box(0, 0, 5, 0.05).box(0, 0.1, 5, 1)
                            .box(0, 0, 5, 1, 1.0, 1.5, 1).run();
    expect(d.width, 1, 50, 1e-3, "a layer above does not hide a thin line");
    expect(d.spacing, 1, 50, 1e-3, "a layer above does not hide a gap");
}

static void testSlanted()
{
    for (double step : { 0.05, 0.02 })
        for (double deg : { 10.0, 30.0, 45.0, 60.0, 80.0 }) {
            const QString id = QStringLiteral("%1 deg, step %2").arg(deg).arg(step);
            Layout wide, thin, near, far;
            wide.step = thin.step = near.step = far.step = step;
            const double c = std::cos(deg * kPi / 180), s = std::sin(deg * kPi / 180);
            const double tol = step * 1e3;            // 刻み 1 つぶん
            const DrcResult w = wide.bar(0.5, deg).run();
            check(w.figures == 1, id + ": one figure");
            expect(w.width, 0, 500, tol, id + ": 500 nm");
            expect(w.spacing, 0, -1, 0, id + ": no spacing inside a band");
            expect(thin.bar(0.05, deg).run().width, 1, 50, 25, id + ": 50 nm");
            expect(near.bar(0.5, deg).bar(0.5, deg, -0.55 * s, 0.55 * c).run().spacing, 1,
                   50, tol, id + ": gap 50");
            expect(far.bar(0.5, deg).bar(0.5, deg, -0.68 * s, 0.68 * c).run().spacing, 0,
                   180, tol, id + ": gap 180");
        }
    // 直角の角の先端は線幅ではない
    expect(Layout().poly({ { 0, 0 }, { 1, 1 }, { 0, 2 }, { -1, 1 } }).run().width, 0,
           2000, 40, "diamond");
}

static void testRing()
{
    DrcResult d = Layout().ring(5, 0.5).box(-8, -5.95, 8, -5.45).run();
    check(d.figures == 2, "ring and bus are two figures");
    expect(d.width, 0, 500, 20, "ring 500 nm");
    expect(d.spacing, 0, 200, 1e-3, "ring to bus 200 nm");
    d = Layout().ring(5, 0.5).box(-8, -5.8, 8, -5.3).run();
    expect(d.spacing, 1, 50, 1e-3, "ring to bus 50 nm");
    d = Layout().ring(5, 0.05).run();
    check(d.width.violations >= 1, "a 50 nm ring is too thin");
    check(Layout().ring(5, 0.12).run().width.violations == 0, "a 120 nm ring is fine");
}

static void testTab()
{
    Project p;
    LayoutGDSTab tab(&p);
    check(tab.loadLayout(QStringLiteral(OFDX_TEST_DATA "/photonic/mzi.gds")), "tab: loads");
    for (QPushButton *b : tab.findChildren<QPushButton *>())
        if (b->text() == I18n::tr("gds_convert")) b->click();
    check(p.geometries().size() > 1000, "tab: the bends become stairs");
    // KLayout: 図形 1 つ、最小線幅 498 nm、最小間隔 250 nm、違反なし
    int rows = 0;
    for (QTableWidget *t : tab.findChildren<QTableWidget *>()) {
        if (t->columnCount() != 4 || t->rowCount() != 5) continue;
        for (int r = 0; r < 2; ++r) {
            ++rows;
            check(t->item(r, 0)->text() == "OK" && t->item(r, 2)->text() == "0",
                  QStringLiteral("tab: MZI rule %1: %2 violations, %3").arg(r)
                      .arg(t->item(r, 2)->text(), t->item(r, 3)->text()));
        }
    }
    check(rows == 2, "tab: finds the DRC table");
    QVector<DrcRect> all;
    for (const Geometry &g : p.geometries())
        all.push_back({ g.g[0], g.g[1], g.g[2], g.g[3], g.g[4], g.g[5], g.materialId });
    const DrcResult d = layoutDrc(all, kW, kS);
    check(d.figures == 1, "MZI: one figure");
    expect(d.width, 0, 498, 25, "MZI width vs KLayout");
    expect(d.spacing, 0, 250, 50.001, "MZI spacing vs KLayout");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    check(layoutDrc({}, kW, kS).figures == 0, "no shapes");
    testStraight();
    testLayers();
    testSlanted();
    testRing();
    testTab();
    std::printf("layout_drc: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
