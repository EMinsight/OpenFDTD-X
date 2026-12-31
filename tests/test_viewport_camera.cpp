// test_viewport_camera.cpp — 3D 表示の視点。鏡像にならないこと、視点ボタンと数字キーが名前どおりの
// 平面を見せること、ドロップした位置とドラッグの向きが画面と合うこと。
//
// 位置は描かれた画素から測る。小さな箱を原点から 1 つの軸の + 側へ動かし、画面で動いた
// 量を見る。平面の向き (右・上がどの軸か) は手で書いた表、斜めの視点は、形状タブの
// プレビューが使う io/MeshProjection の式 (selftest で別に確かめてある) と比べる。
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QToolButton>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "CenterPane.h"
#include "core/Project.h"
#include "io/MeshProjection.h"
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

constexpr int W = 600, H = 450;
constexpr double kPxPerM = 0.55 * H / 2.0;        // 一辺 2 m のメッシュを描く縮尺

static void cube(Project &p)
{
    for (int a = 0; a < 3; ++a) {
        p.mesh(a).nodes = { -1.0, 1.0 };
        p.mesh(a).divs = { 10 };
    }
}

static QImage grab(Viewport3D &v)
{
    return v.grab().toImage().convertToFormat(QImage::Format_RGB32);
}

// (x, y, z) に置いた小さな箱が描かれる位置 (画素の重心)
static QPointF spot(Project &p, Viewport3D &v, const double (&c)[3])
{
    p.geometries().clear();
    const QImage empty = grab(v);
    Geometry g;
    g.shape = 1;
    g.name = " ";
    for (int a = 0; a < 3; ++a) {
        g.g[2 * a] = c[a] - 0.05;
        g.g[2 * a + 1] = c[a] + 0.05;
    }
    p.geometries() = { g };
    const QImage img = grab(v);
    p.geometries().clear();

    double n = 0, sx = 0, sy = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const QRgb a = img.pixel(x, y), b = empty.pixel(x, y);
            const double d = std::abs(qRed(a) - qRed(b)) + std::abs(qGreen(a) - qGreen(b))
                             + std::abs(qBlue(a) - qBlue(b));
            n += d;
            sx += d * x;
            sy += d * y;
        }
    return n > 0 ? QPointF(sx / n, sy / n) : QPointF(-1e6, -1e6);
}

// 原点から軸 a の + 側へ 0.5 m 動かしたとき、画面で (右, 上) へ動く量 [m]
static QPointF along(Project &p, Viewport3D &v, int a)
{
    double c[3] = { 0, 0, 0 };
    const QPointF o = spot(p, v, c);
    c[a] = 0.5;
    const QPointF d = spot(p, v, c) - o;
    return QPointF(d.x(), -d.y()) / (0.5 * kPxPerM);
}

static bool near(QPointF a, QPointF b, double tol = 0.03)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y()) < tol;
}

int main(int argc, char **argv)
{
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    QApplication::setOrganizationName("ofdx-test");
    QApplication::setApplicationName("viewport-camera");
    QSettings().clear();

    Project p;
    cube(p);
    Viewport3D view(&p);
    view.resize(W, H);
    view.setGridVisible(false);
    view.setViewStyle(ViewStyle::Wireframe);

    // 1) 視点ボタン : 右と上に来る軸。残りの軸は奥行きで、画面では動かない
    struct Plane { const char *name; int right, up; };
    const Plane planes[3] = { { "XY", 0, 1 }, { "YZ", 1, 2 }, { "ZX", 0, 2 } };
    const auto shows = [](Project &q, Viewport3D &v, const Plane &pl, const QString &when) {
        for (int a = 0; a < 3; ++a) {
            const QPointF want(a == pl.right ? 1 : 0, a == pl.up ? 1 : 0);
            check(near(along(q, v, a), want, 0.01),
                  when + QString("%1 view, axis %2").arg(pl.name).arg(QLatin1Char("xyz"[a])));
        }
    };
    for (int i = 0; i < 3; ++i) {
        view.setViewPlane(i);
        shows(p, view, planes[i], "");
    }

    // 2) 斜めの視点 : 形状タブのプレビューと同じ向きに見える (既定の視点も)
    Viewport3D fresh(&p);
    const double def[2] = { fresh.azimuth(), fresh.elevation() };
    for (const auto &c : { std::pair(def[0], def[1]), std::pair(30.0, 40.0),
                           std::pair(125.0, 70.0), std::pair(-150.0, -35.0) }) {
        view.setAzimuth(c.first);
        view.setElevation(c.second);
        const QString at = QString("az %1 el %2: ").arg(c.first).arg(c.second);
        QPointF e[3];
        for (int a = 0; a < 3; ++a) {
            double u = 0, v = 0;
            projectPoint(a == 0, a == 1, a == 2, c.first, c.second, &u, &v, nullptr);
            e[a] = along(p, view, a);
            check(near(e[a], QPointF(u, v)), at + QString("axis %1").arg(QLatin1Char("xyz"[a])));
        }
        // 右手系 : 上から見れば x から y へは左回り、下から見れば右回り
        const double turn = e[0].x() * e[1].y() - e[0].y() * e[1].x();
        check(turn * c.second > 0, at + "the scene is not mirrored");
        check(e[2].y() > 0 && std::abs(e[2].x()) < 0.03, at + "z points up");
    }

    // 3) 床へのドロップ : 画面で狙った床の点に置かれる
    for (const auto &c : { std::pair(def[0], def[1]), std::pair(30.0, 40.0),
                           std::pair(-90.0, 90.0) }) {
        view.setDomain(Domain::Acoustic);
        view.setAzimuth(c.first);
        view.setElevation(c.second);
        const double want[2] = { 0.4, -0.3 };
        double u = 0, v = 0;
        projectPoint(want[0], want[1], -1.0, c.first, c.second, &u, &v, nullptr);
        const QPointF px(W / 2.0 + u * kPxPerM, H / 2.0 - v * kPxPerM);
        QMimeData mime;
        mime.setData(ComponentDrop::mimeType(), ComponentDrop::encode("acoustic", "Microphone"));
        QDragEnterEvent enter(px.toPoint(), Qt::CopyAction, &mime, Qt::LeftButton,
                              Qt::NoModifier);
        QDropEvent drop(px, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        p.probes().clear();
        QApplication::sendEvent(&view, &enter);    // これが先に無いと Qt が捨てる
        QApplication::sendEvent(&view, &drop);
        check(p.probes().size() == 1 && std::abs(p.probes()[0].x - want[0]) < 1e-6
                  && std::abs(p.probes()[0].y - want[1]) < 1e-6,
              QString("az %1 el %2: a drop lands where it was aimed").arg(c.first).arg(c.second));
        p.probes().clear();
    }

    // 4) 左ドラッグ : 手前の点が、マウスと同じ向きへ動く
    view.setAzimuth(def[0]);
    view.setElevation(def[1]);
    const double az = def[0] * M_PI / 180, el = def[1] * M_PI / 180;
    const double front[3] = { 0.8 * std::cos(az) * std::cos(el),
                              0.8 * std::sin(az) * std::cos(el), 0.8 * std::sin(el) };
    const auto drag = [&view](QPointF by) {
        const QPointF a(200, 200), b = a + by;
        QMouseEvent press(QEvent::MouseButtonPress, a, a, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, b, b, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &press);
        QApplication::sendEvent(&view, &move);
    };
    const QPointF p0 = spot(p, view, front);
    drag({ 20, 0 });
    const QPointF p1 = spot(p, view, front);
    check(p1.x() > p0.x() + 5, "dragging right turns the near side to the right");
    drag({ -20, 20 });
    const QPointF p2 = spot(p, view, front);
    check(p2.y() > p0.y() + 5, "dragging down turns the near side down");

    // 5) 中央ペインのボタン : 絵と、スライダーと数字がそろう
    CenterPane pane(&p);
    pane.resize(1000, 700);
    pane.show();
    QApplication::processEvents();
    Viewport3D *own = pane.viewport();
    own->setFixedSize(W, H);
    own->setGridVisible(false);
    own->setViewStyle(ViewStyle::Wireframe);
    for (const Plane &pl : planes) {
        QToolButton *b = nullptr;
        for (auto *t : pane.findChildren<QToolButton *>())
            if (t->text() == QLatin1String(pl.name)) b = t;
        check(b != nullptr, QString("the %1 button exists").arg(pl.name));
        if (!b) continue;
        b->click();
        shows(p, *own, pl, "button: ");
        int hits = 0;
        for (auto *s : pane.findChildren<QSlider *>())
            hits += (s->maximum() == 180 && s->value() == qRound(own->azimuth()))
                    || (s->maximum() < 180 && s->minimum() < 0
                        && s->value() == qRound(own->elevation()));
        check(hits == 2, QString("%1: the sliders show the view").arg(pl.name));
    }

    // 6) 数字キー : 3D 表示をクリックすると、1 / 3 / 7 で YZ / ZX / XY。スライダーも動く
    pane.activateWindow();
    QApplication::processEvents();
    check(own->focusPolicy() & Qt::ClickFocus, "clicking the 3D view gives it the keyboard");
    const auto press = [](QWidget *to, int key, Qt::KeyboardModifiers mods) {
        QKeyEvent e(QEvent::KeyPress, key, mods, QString(QChar(key)));
        QApplication::sendEvent(to, &e);
    };
    const struct { int key; const Plane *plane; } keys[3] = {
        { Qt::Key_1, &planes[1] }, { Qt::Key_3, &planes[2] }, { Qt::Key_7, &planes[0] } };
    for (Qt::KeyboardModifiers mods : { Qt::KeyboardModifiers(Qt::NoModifier),
                                        Qt::KeyboardModifiers(Qt::KeypadModifier) })
        for (const auto &k : keys) {
            own->setAzimuth(12);
            own->setElevation(34);
            press(own, k.key, mods);
            shows(p, *own, *k.plane, QString("key %1: ").arg(QChar(k.key)));
        }
    own->setAzimuth(12);
    own->setElevation(34);
    press(own, Qt::Key_1, Qt::ControlModifier);
    press(own, Qt::Key_5, Qt::NoModifier);
    QLineEdit field(&pane);
    press(&field, Qt::Key_7, Qt::NoModifier);
    check(own->azimuth() == 12 && own->elevation() == 34 && field.text() == "7",
          "other keys, and digits typed in a field, leave the view alone");

    // 7) 水中音響に入ったときの視点 : 距離 x が右、深さ (−z) が下
    Project sea;
    Viewport3D under(&sea);
    under.setDomain(Domain::Underwater);
    Viewport3D zx(&sea);
    zx.setViewPlane(2);
    check(under.azimuth() == zx.azimuth() && under.elevation() == zx.elevation(),
          "the sea is shown with range to the right and depth downwards");

    std::printf("viewport_camera: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
