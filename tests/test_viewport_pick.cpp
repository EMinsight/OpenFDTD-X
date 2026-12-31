// test_viewport_pick.cpp — 3D 表示のクリックでユニットを選ぶ。形ごとの当たり外れ、手前と奥、
// 回転・ダブルクリックとの区別、強調の描画、形状タブの表との連動。
//
// 期待する番号は、置いた形と視点から手で決める。画面の位置は、正面の視点での縮尺
// (一辺 2 m のメッシュを高さの 0.55 倍に描く) から計算し、描画の関数は使わない。
#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "MainWindow.h"
#include "core/Project.h"
#include "tabs/GeometryTab.h"
#include "widgets/UnitNav.h"
#include "widgets/Viewport3D.h"

using namespace ofd;

static int g_checks = 0, g_failures = 0;
static void check(bool ok, const QString &what)
{
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(what));
}
static void checkUnit(int got, int want, const QString &what)
{
    check(got == want, QStringLiteral("%1: got %2, want %3").arg(what).arg(got).arg(want));
}

constexpr int W = 600, H = 450;
constexpr double kPxPerM = 0.55 * H / 2.0;

static void cube(Project &p)
{
    for (int a = 0; a < 3; ++a) {
        p.mesh(a).nodes = { -1.0, 1.0 };
        p.mesh(a).divs = { 10 };
    }
}

static Geometry unit(int shape, std::initializer_list<double> v)
{
    Geometry g;
    g.shape = shape;
    int i = 0;
    for (double x : v) g.g[i++] = x;
    return g;
}

static void send(QWidget &v, QEvent::Type t, QPointF at,
                 Qt::KeyboardModifiers mod = Qt::NoModifier,
                 Qt::MouseButton button = Qt::LeftButton)
{
    const bool move = t == QEvent::MouseMove, up = t == QEvent::MouseButtonRelease;
    QMouseEvent e(t, at, v.mapToGlobal(at), move ? Qt::NoButton : button,
                  up ? Qt::NoButton : button, mod);
    QApplication::sendEvent(&v, &e);
}
static void click(QWidget &v, QPointF at, Qt::KeyboardModifiers mod = Qt::NoModifier,
                  Qt::MouseButton button = Qt::LeftButton)
{
    send(v, QEvent::MouseButtonPress, at, mod, button);
    send(v, QEvent::MouseButtonRelease, at, mod, button);
}

// 正面の視点で、画面の右へ r、上へ u [m] の点
static QPointF px(double r, double u)
{
    return QPointF(W / 2.0 + r * kPxPerM, H / 2.0 - u * kPxPerM);
}

static int whitePixels(QWidget &v)
{
    const QImage img = v.grab().toImage().convertToFormat(QImage::Format_RGB32);
    int n = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const QRgb c = img.pixel(x, y);
            if (qRed(c) > 215 && qGreen(c) > 215 && qBlue(c) > 215) ++n;
        }
    return n;
}

int main(int argc, char **argv)
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir tmp;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, tmp.path());
    QApplication app(argc, argv);
    QApplication::setOrganizationName("ofdx-test");
    QApplication::setApplicationName("viewport-pick");

    Project p;
    cube(p);
    Viewport3D view(&p);
    view.resize(W, H);
    view.setViewStyle(ViewStyle::Solid);
    enum { XY, YZ, ZX };

    // 視点を決めて (右, 上) の点をクリックし、選ばれた番号を返す
    const auto pick = [&](int plane, double r, double u) {
        view.setSelectedUnit(-1);
        view.setViewPlane(plane);
        click(view, px(r, u));
        return view.selectedUnit();
    };

    // ── 離れた 2 つ ─────────────────────────────────────────────────────────
    p.geometries() = { unit(1, { -0.8, -0.4, -0.2, 0.2, -0.2, 0.2 }),
                       unit(1, { 0.4, 0.8, 0.3, 0.7, -0.2, 0.2 }) };
    checkUnit(pick(XY, -0.6, 0.0), 0, "two boxes, left one from above");
    checkUnit(pick(XY, 0.6, 0.5), 1, "two boxes, right one from above");
    checkUnit(pick(XY, 0.6, -0.5), -1, "mirrored place is empty");
    checkUnit(pick(ZX, 0.6, 0.0), 1, "right one from -y");
    checkUnit(pick(YZ, 0.5, 0.0), 1, "right one from +x");
    checkUnit(pick(XY, 0.0, 0.0), -1, "between the boxes");

    // ── 手前と奥 (表の順に依らない)。同じ場所の 2 回目は奥へ ────────────────
    p.geometries() = { unit(1, { -0.2, 0.2, -0.2, 0.2, 0.5, 0.7 }),       // 上
                       unit(1, { -0.2, 0.2, -0.2, 0.2, -0.7, -0.5 }),     // 下
                       unit(1, { -0.2, 0.2, 0.5, 0.7, -0.1, 0.1 }) };     // +y
    checkUnit(pick(XY, 0, 0), 0, "the upper box is in front from above");
    click(view, px(0, 0));
    checkUnit(view.selectedUnit(), 1, "second click goes behind");
    click(view, px(0, 0));
    checkUnit(view.selectedUnit(), 0, "then back to the front");
    view.setSelectedUnit(0);
    click(view, px(0.15, 0.15));
    checkUnit(view.selectedUnit(), 0, "another spot starts from the front");
    checkUnit(pick(ZX, 0, -0.6), 1, "the lower box from the side");
    std::swap(p.geometries()[0], p.geometries()[1]);
    checkUnit(pick(XY, 0, 0), 1, "depth decides, not the order in the table");

    // ── 大きい箱の中の小さい箱 : 奥として選べる ────────────────────────────
    p.geometries() = { unit(1, { -0.1, 0.1, -0.1, 0.1, -0.1, 0.1 }),
                       unit(1, { -0.9, 0.9, -0.9, 0.9, -0.9, 0.9 }) };
    checkUnit(pick(XY, 0, 0), 1, "the enclosing box first");
    click(view, px(0, 0));
    checkUnit(view.selectedUnit(), 0, "then the box inside");

    // ── 基板の上面と同じ高さの厚さ 0 の導体 : 重なりで優先される後のユニット ──
    p.geometries() = { unit(1, { -0.8, 0.8, -0.8, 0.8, -0.1, 0.1 }),
                       unit(1, { -0.3, 0.3, -0.3, 0.3, 0.1, 0.1 }) };
    checkUnit(pick(XY, 0, 0), 1, "patch on the substrate");
    checkUnit(pick(XY, 0.6, 0.6), 0, "substrate beside the patch");
    view.setSelectedUnit(-1);
    view.setAzimuth(-37);
    view.setElevation(33);
    click(view, px(0, 0.1 * std::cos(33 * M_PI / 180)));   // (0, 0, 0.1) の位置
    checkUnit(view.selectedUnit(), 1, "patch on the substrate, oblique view");

    // ── 太さの無い線・真横から見た板 : 近くなら当たる ──────────────────────
    p.geometries() = { unit(1, { 0, 0, 0, 0, -0.5, 0.5 }) };
    checkUnit(pick(ZX, 0, 0.3), 0, "on a wire");
    checkUnit(pick(ZX, 3.0 / kPxPerM, 0.3), 0, "3 px beside a wire");
    checkUnit(pick(ZX, 12.0 / kPxPerM, 0.3), -1, "12 px beside a wire");
    checkUnit(pick(ZX, 0, 0.6), -1, "beyond the end of a wire");
    checkUnit(pick(XY, 0, 0), 0, "a wire seen from its end");
    p.geometries() = { unit(1, { -0.5, 0.5, -0.5, 0.5, 0, 0 }) };
    checkUnit(pick(ZX, 0.2, 0), 0, "a sheet seen edge-on");
    checkUnit(pick(ZX, 0.2, 0.2), -1, "above a sheet seen edge-on");
    // 太い物は、外れたら当たらない (奥の物を選べるように)
    p.geometries() = { unit(1, { -0.2, 0.2, -0.2, 0.2, -0.2, 0.2 }) };
    checkUnit(pick(XY, 0.2 + 3.0 / kPxPerM, 0), -1, "3 px outside a box");

    // ── 8 パラメータの形 : 外接箱ではなく描かれた形で判定する ──────────────
    // z 軸の三角柱、断面 (0,0) (0.8,0) (0,0.8)
    p.geometries() = { unit(33, { -0.2, 0.2, 0, 0.8, 0, 0, 0, 0.8 }) };
    checkUnit(pick(XY, 0.2, 0.2), 0, "inside the triangle");
    checkUnit(pick(XY, 0.6, 0.6), -1, "in its bounding box only");
    checkUnit(pick(ZX, 0.6, 0.1), 0, "side of the prism");
    // z 軸の角錐台、下の幅 1.6 → 上の幅 0.4
    p.geometries() = { unit(43, { -0.5, 0.5, 0, 0, 1.6, 1.6, 0.4, 0.4 }) };
    checkUnit(pick(XY, 0.7, 0.7), 0, "corner of the pyramid base");
    checkUnit(pick(ZX, 0.7, -0.45), 0, "foot of the pyramid");
    checkUnit(pick(ZX, 0.7, 0.4), -1, "beside the top of the pyramid");
    p.geometries() = { unit(53, { -0.5, 0.5, 0, 0, 1.6, 1.6, 0.4, 0.4 }) };
    checkUnit(pick(XY, 0.7, 0.7), -1, "outside the round base of the cone");
    checkUnit(pick(XY, 0.5, 0.5), 0, "inside the round base of the cone");
    // x 軸の円錐台 : 下の幅が +x 側へ狭まる
    p.geometries() = { unit(51, { -0.5, 0.5, 0, 0, 1.6, 1.6, 0.4, 0.4 }) };
    checkUnit(pick(ZX, -0.45, 0.6), 0, "wide end of an x cone");
    checkUnit(pick(ZX, 0.45, 0.6), -1, "narrow end of an x cone");

    // ── クリックとほかの操作の区別 ──────────────────────────────────────────
    p.geometries() = { unit(1, { -0.2, 0.2, -0.2, 0.2, -0.2, 0.2 }) };
    view.setViewPlane(XY);
    view.setSelectedUnit(-1);
    int picked = 0;
    QObject::connect(&view, &Viewport3D::unitPicked, &view, [&] { ++picked; });
    const QPointF o = px(0, 0);
    const double az = view.azimuth();
    send(view, QEvent::MouseButtonPress, o);
    send(view, QEvent::MouseMove, o + QPointF(40, 0));
    send(view, QEvent::MouseMove, o);
    send(view, QEvent::MouseButtonRelease, o);
    check(picked == 0, "a drag that comes back does not select");
    send(view, QEvent::MouseButtonPress, o);
    send(view, QEvent::MouseMove, o + QPointF(40, 0));
    send(view, QEvent::MouseButtonRelease, o + QPointF(40, 0));
    check(picked == 0, "a drag does not select");
    check(std::abs(view.azimuth() - (az - 20.0)) < 1e-9, "a drag turns by its full length");
    view.setViewPlane(XY);
    send(view, QEvent::MouseButtonPress, o);
    send(view, QEvent::MouseMove, o + QPointF(2, 1));
    send(view, QEvent::MouseButtonRelease, o + QPointF(2, 1));
    checkUnit(view.selectedUnit(), 0, "a click with a small shake selects");
    check(view.azimuth() == az, "and does not turn the view");
    picked = 0;
    view.setSelectedUnit(-1);
    click(view, o, Qt::ControlModifier);
    click(view, o, Qt::NoModifier, Qt::RightButton);
    click(view, o, Qt::NoModifier, Qt::MiddleButton);
    check(picked == 0, "Ctrl, right and middle clicks do not select");
    click(view, o);
    send(view, QEvent::MouseButtonDblClick, o);
    send(view, QEvent::MouseButtonRelease, o);
    check(picked == 1, "a double click selects once");
    click(view, px(0.6, 0.6));
    checkUnit(view.selectedUnit(), -1, "an empty place clears the highlight");

    // ── 強調の描画。選ばなければ従来と同じ絵 ────────────────────────────────
    p.geometries()[0].name = " ";
    const QImage plain = view.grab().toImage();
    const int before = whitePixels(view);
    view.setSelectedUnit(0);
    const int after = whitePixels(view);
    // 真上から見た一辺 0.4 m の枠 = 4 辺 x 49.5 px x 太さ約 2 px
    check(after - before > 200, QStringLiteral("white outline: %1 -> %2 px")
                                    .arg(before).arg(after));
    view.setSelectedUnit(-1);
    check(view.grab().toImage() == plain, "cleared highlight leaves the same picture");
    view.setSelectedUnit(5);
    check(view.grab().toImage() == plain, "a number without a unit draws nothing");
    view.setSelectedUnit(0);
    emit p.loaded();
    checkUnit(view.selectedUnit(), -1, "opening a project clears the highlight");

    // ── 形状タブとの連動 ────────────────────────────────────────────────────
    MainWindow::setAutomation(true);
    MainWindow w;
    auto *project = w.findChild<Project *>();
    auto *tab = w.findChild<GeometryTab *>();
    auto *v3 = w.findChild<Viewport3D *>();
    auto *nav = tab ? tab->findChild<UnitNav *>() : nullptr;
    QTableWidget *table = nullptr;
    if (tab)
        for (auto *t : tab->findChildren<QTableWidget *>())
            if (t->columnCount() == 11) table = t;
    check(project && v3 && nav && table, "the window has the parts");
    if (project && v3 && nav && table) {
        cube(*project);
        project->geometries() = { unit(1, { -0.8, -0.4, -0.2, 0.2, -0.2, 0.2 }),
                                  unit(1, { -0.2, 0.2, -0.2, 0.2, -0.2, 0.2 }),
                                  unit(1, { 0.4, 0.8, -0.2, 0.2, -0.2, 0.2 }) };
        emit project->loaded();
        checkUnit(v3->selectedUnit(), -1, "nothing is highlighted after opening");
        v3->resize(W, H);
        v3->setViewPlane(XY);
        click(*v3, px(0.6, 0));
        checkUnit(v3->selectedUnit(), 2, "click in the window");
        checkUnit(table->currentRow(), 2, "the table follows the click");
        checkUnit(nav->current(), 2, "the number follows the click");
        click(*v3, px(0.6, 0.7));
        checkUnit(v3->selectedUnit(), -1, "empty place in the window");
        checkUnit(table->currentRow(), 2, "the table keeps its row");
        table->setCurrentCell(1, 0);
        checkUnit(v3->selectedUnit(), 1, "the 3D view follows the table");
        nav->setCurrent(0);
        emit nav->currentChanged(0);
        checkUnit(v3->selectedUnit(), 0, "the 3D view follows the number");
        // ほかの所で増えて、表へまだ出ていないユニット (3D 表示へのドロップなど)
        project->geometries().push_back(unit(1, { -0.2, 0.2, 0.5, 0.9, -0.2, 0.2 }));
        click(*v3, px(0, 0.7));
        checkUnit(v3->selectedUnit(), 3, "a unit the table does not show yet");
        checkUnit(table->currentRow(), 3, "the table catches up");
        checkUnit(nav->current(), 3, "the number catches up");
    }

    std::printf("viewport_pick: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
