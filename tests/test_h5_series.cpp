// test_h5_series.cpp — H5アニメタブの 3 次元の時系列。
// 値の分かっている HDF5 を書いて、タブを実際に動かして確かめる。
#include "core/Project.h"
#include "io/H5Reader.h"
#include "io/NodeImage.h"
#include "tabs/H5ViewerTab.h"
#include "widgets/Viewport3D.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef OFD_USE_HDF5
#include <hdf5.h>
#endif

using namespace ofd;

namespace {
int g_failures = 0, g_checks = 0;
void check(bool ok, const char *what)
{
    ++g_checks;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    if (!ok) ++g_failures;
}
bool isNear(double a, double b, double rel = 1e-5)
{
    return std::fabs(a - b) <= rel * std::max(1.0, std::fabs(b));
}

void testNodeImage()
{
    // 0..1 に 4 節点を寄せ、残りの 1..9 は 1 刻みの粗い格子
    const QVector<double> u = { 0.0, 0.25, 0.5, 0.75, 1.0, 5.0, 9.0 };
    const QVector<int> at = nodeOfPixel(u, 90);     // 1 画素 = 0.1
    check(at.size() == 90 && at[0] == 0 && at[89] == 6,
          "the ends of the axis are the end nodes");
    check(at[12] == 4 && at[29] == 4 && at[30] == 5,
          "a pixel takes the nearest node, not the n-th share");
    check(nodeOfPixel({ 0.0, 0.0, 1.0 }, 10).isEmpty(),
          "coordinates that do not increase are refused");
    QImage cells(2, 3, QImage::Format_RGB32);
    cells.fill(Qt::black);
    cells.setPixelColor(1, 0, Qt::red);             // 右上 (v の + 側)
    const QImage img = nodeImage(cells, { 0.0, 1.0 }, { 0.0, 1.0, 10.0 },
                                 QSize(20, 100));
    check(img.size() == QSize(20, 100)
              && img.pixelColor(19, 0) == QColor(Qt::red)
              && img.pixelColor(0, 0) == QColor(Qt::black)
              && img.pixelColor(19, 44) == QColor(Qt::red)
              && img.pixelColor(19, 46) == QColor(Qt::black),
          "the top row covers the upper cell half (5.5 to 10)");
    check(aspectFit(2.0, 1.0, QSize(100, 100)) == QSize(100, 50)
              && aspectFit(1000.0, 1.0, QSize(100, 100)) == QSize(100, 24),
          "the true aspect ratio is kept, with a minimum thickness");
}

#ifdef OFD_USE_HDF5
const int NX = 6, NY = 4, NZ = 3, NT = 4;           // セル数とコマ数
const double kAmp[NT] = { 1.0, 8.0, 4.0, 2.0 };

// Ex = A(t)(1+i), Ey = -A(t)(1+j), Ez = A(t)(1+k)·(-1)^t
double value(int t, int i, int j, int k, int c)
{
    if (c == 0) return kAmp[t] * (1 + i);
    if (c == 1) return -kAmp[t] * (1 + j);
    return kAmp[t] * (1 + k) * ((t % 2) ? -1.0 : 1.0);
}

void put(hid_t f, const char *name, const std::vector<hsize_t> &dims,
         const std::vector<double> &v)
{
    const hid_t s = dims.empty() ? H5Screate(H5S_SCALAR)
                                 : H5Screate_simple(int(dims.size()),
                                                    dims.data(), nullptr);
    const hid_t d = H5Dcreate2(f, name, H5T_NATIVE_DOUBLE, s, H5P_DEFAULT,
                               H5P_DEFAULT, H5P_DEFAULT);
    H5Dwrite(d, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, v.data());
    H5Dclose(d);
    H5Sclose(s);
}
void group(hid_t f, const char *name)
{
    H5Gclose(H5Gcreate2(f, name, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT));
}

const std::vector<double> kX = { 0.0, 0.1, 0.2, 0.3, 0.4, 2.0, 4.0 };
const std::vector<double> kY = { -1.0, -0.5, 0.0, 0.5, 1.0 };
const std::vector<double> kZ = { 0.0, 1.0, 2.0, 3.0 };

// いまの OpenFDTD の形 (座標は /geometry)
void writeNew(const QString &path)
{
    const hid_t f = H5Fcreate(path.toLocal8Bit().constData(), H5F_ACC_TRUNC,
                              H5P_DEFAULT, H5P_DEFAULT);
    group(f, "/geometry");
    put(f, "/geometry/Xn", { NX + 1 }, kX);
    put(f, "/geometry/Yn", { NY + 1 }, kY);
    put(f, "/geometry/Zn", { NZ + 1 }, kZ);
    group(f, "/timeseries");
    std::vector<double> e, t;
    for (int n = 0; n < NT; ++n) {
        t.push_back(1e-12 * n);
        for (int i = 0; i <= NX; ++i)
            for (int j = 0; j <= NY; ++j)
                for (int k = 0; k <= NZ; ++k)
                    for (int c = 0; c < 3; ++c) e.push_back(value(n, i, j, k, c));
    }
    put(f, "/timeseries/E", { NT, NX + 1, NY + 1, NZ + 1, 3 }, e);
    put(f, "/timeseries/time", { NT }, t);
    H5Fclose(f);
}

// OpenRCWA の FDTD の形 (/data%06d、2 周波数、周波数 2 は 10 倍)
void writeOld(const QString &path)
{
    const hid_t f = H5Fcreate(path.toLocal8Bit().constData(), H5F_ACC_TRUNC,
                              H5P_DEFAULT, H5P_DEFAULT);
    const int nn = (NX + 1) * (NY + 1) * (NZ + 1);
    const int ni = (NY + 1) * (NZ + 1), nj = NZ + 1;
    group(f, "/metadata");
    const auto num = [&](const char *n, double v) { put(f, n, {}, { v }); };
    num("/metadata/Nx", NX); num("/metadata/Ny", NY); num("/metadata/Nz", NZ);
    num("/metadata/Ni", ni); num("/metadata/Nj", nj); num("/metadata/Nk", 1);
    num("/metadata/N0", 0);  num("/metadata/NN", nn);
    put(f, "/metadata/Freq2", { 2 }, { 1e9, 2e9 });
    put(f, "/metadata/Xn", { NX + 1 }, kX);
    put(f, "/metadata/Yn", { NY + 1 }, kY);
    put(f, "/metadata/Zn", { NZ + 1 }, kZ);
    for (int n = 0; n < 2; ++n) {
        const QByteArray g = QStringLiteral("/data%1")
                                 .arg(n * 50, 6, 10, QLatin1Char('0')).toUtf8();
        group(f, g.constData());
        std::vector<double> e;
        for (int q = 0; q < 2; ++q)
            for (int i = 0; i <= NX; ++i)
                for (int j = 0; j <= NY; ++j)
                    for (int k = 0; k <= NZ; ++k) {
                        const double a = (q ? 10.0 : 1.0) * (n + 1);
                        // Ex = 3 + 4i (大きさ 5)、Ey = i 番号、Ez = 0
                        for (const double v : { 3.0, double(i), 0.0,
                                                4.0, 0.0, 0.0 })
                            e.push_back(a * v);
                    }
        put(f, (g + "/E").constData(), { 1, 2, hsize_t(nn), 6 }, e);
    }
    H5Fclose(f);
}

// OpenBPM の形 (z 方向のコマ)
void writeBpm(const QString &path)
{
    const hid_t f = H5Fcreate(path.toLocal8Bit().constData(), H5F_ACC_TRUNC,
                              H5P_DEFAULT, H5P_DEFAULT);
    group(f, "/field");
    group(f, "/metadata");
    std::vector<double> v;
    for (int n = 0; n < 3; ++n)
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 4; ++x) v.push_back((n + 1) * (10 * y + x));
    put(f, "/field/frames", { 3, 2, 4 }, v);
    put(f, "/field/Efinal_r", { 2, 4 }, std::vector<double>(8, 1.0));
    put(f, "/field/frames_z", { 3 }, { 0.0, 1e-5, 3e-5 });
    put(f, "/metadata/Xc", { 4 }, { 0.0, 1e-6, 2e-6, 3e-6 });
    put(f, "/metadata/Yc", { 2 }, { 0.0, 1e-6 });
    H5Fclose(f);
}

void settle(H5ViewerTab &tab)
{
    auto *note = tab.findChild<QLabel *>("h5ScaleNote");
    QElapsedTimer t;
    t.start();
    do {
        for (int i = 0; i < 20; ++i) QApplication::processEvents();
    } while (note->text().contains(QStringLiteral("調べています"))
             && t.elapsed() < 20000);
}

QCheckBox *checkbox(H5ViewerTab &tab, const QString &text)
{
    for (QCheckBox *b : tab.findChildren<QCheckBox *>())
        if (b->text() == text) return b;
    return nullptr;
}

void testNew(const QString &path)
{
    // ── 読み取り ──
    QVector<double> c, lo[3], hi[3];
    int rows = 0, cols = 0;
    check(H5Reader::readOfdSeriesFrame(path, "E", 1, 1, 2, c, rows, cols,
                                       nullptr, nullptr, 1)
              && rows == NZ + 1 && cols == NX + 1
              && isNear(c[0], value(1, 0, 2, NZ, 1)),
          "a component keeps its sign");
    check(H5Reader::ofdFramePlaneRange(path, "E", 1, 0, 0, lo, hi)
              && isNear(lo[0][3], 32.0) && isNear(hi[0][3], 32.0)
              && isNear(lo[2][0], 8.0) && isNear(hi[2][0], 56.0),
          "the range is taken plane by plane");
    QVector<double> h[3];
    const int node[3] = { 5, 1, 2 };
    bool same = H5Reader::readOfdNodeSeries(path, "E", node, h);
    for (int t = 0; same && t < NT; ++t)
        for (int k = 0; k < 3; ++k)
            same = same && isNear(h[k][t], value(t, 5, 1, 2, k));
    check(same, "the history of one node has the right component and frame");

    // ── 画面 ──
    Project p;
    H5ViewerTab tab(&p);
    tab.resize(900, 1600);
    tab.show();
    QVector<H5SliceForScene> got;
    QObject::connect(&tab, &H5ViewerTab::sceneSlicesReady, &tab,
                     [&](const QVector<H5SliceForScene> &s) { got = s; });
    tab.openFile(path);
    settle(tab);
    auto *scene = checkbox(tab, QStringLiteral("3D シーンに重ねる"));
    check(scene && scene->isEnabled(),
          "coordinates in /geometry allow the 3-D overlay");
    if (!scene) return;
    scene->setChecked(true);
    check(got.size() == 1 && got[0].axis == 2 && isNear(got[0].pos_m, 1.0)
              && got[0].uNodes == QVector<double>(kX.begin(), kX.end()),
          "the slice carries its position and the node coordinates");
    // z 中央 (k = 1) の |E| の最大: コマ 1、i = 6, j = 4
    const double top = 8.0 * std::sqrt(49.0 + 25.0 + 4.0);
    check(got.size() == 1 && isNear(got[0].scaleMax, top),
          "all frames share the maximum of the loudest frame");
    check(tab.findChild<QLabel *>("h5ScaleNote")->text().contains("12.5 %"),
          "the note says how strong this frame is against the range");
    auto *common = tab.findChild<QCheckBox *>("h5CommonScale");
    common->setChecked(false);
    check(got.size() == 1 && got[0].scaleMax == 0.0,
          "without the common scale each frame is normalised on its own");
    common->setChecked(true);
    settle(tab);

    auto *part = tab.findChild<QComboBox *>("h5Part");
    check(part->count() == 4 && !got[0].signedValues,
          "magnitude and three components are offered");
    part->setCurrentIndex(2);                       // Ey
    settle(tab);
    check(got[0].signedValues && isNear(got[0].scaleMax, 40.0)
              && isNear(got[0].cells[0], -5.0)
              && got[0].label.contains("Ey"),
          "Ey is passed on signed, with a range symmetric about zero");
    part->setCurrentIndex(0);

    // 3 面表示でコマを進めたとき、3D の凡例の時刻も進む
    auto *multi = checkbox(tab, QStringLiteral("複数断面同時表示 (3面ビュー)"));
    multi->setChecked(true);
    settle(tab);
    for (QPushButton *b : tab.findChildren<QPushButton *>())
        if (b->isEnabled() && b->text().contains(QStringLiteral("⏭")))
            b->click();
    check(got.size() == 3 && got[0].frame == NT - 1
              && got[0].label.contains("3e-12"),
          "the 3-D legend shows the time of the frame in 3-plane view");
    for (QComboBox *b : tab.findChildren<QComboBox *>())
        if (b->count() == 3 && b->itemText(2).contains("YZ"))
            b->setCurrentIndex(2);
    check(isNear(got[0].scaleMax, top),
          "the common scale covers the three planes");
    multi->setChecked(false);
    check(got.size() == 1 && got[0].axis == 0
              && isNear(got[0].scaleMax, 8.0 * std::sqrt(16.0 + 25.0 + 16.0)),
          "a single plane uses the maximum of that plane");
    for (QComboBox *b : tab.findChildren<QComboBox *>())
        if (b->count() == 3 && b->itemText(2).contains("YZ"))
            b->setCurrentIndex(0);

    // 点を選ぶ: 絵の上の位置と節点の対応
    FieldCanvas *cv = nullptr;
    for (FieldCanvas *f : tab.findChildren<FieldCanvas *>())
        if (f->isVisible()) cv = f;
    check(cv != nullptr, "the single canvas is shown again");
    if (!cv) return;
    const QRect fr = cv->fieldRect();
    check(std::abs(fr.width() - 2 * fr.height()) <= 2,
          "a 4 m x 2 m slice is drawn two to one");
    const QPointF at(fr.x() + fr.width() * 0.5, fr.y() + 1);  // x = 2, y = +1
    QMouseEvent ev(QEvent::MouseButtonPress, at, cv->mapToGlobal(at),
                   Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(cv, &ev);
    auto *note = tab.findChild<QLabel *>("h5PickNote");
    check(note->text().contains("x = 2 m, y = 1 m, z = 1 m"),
          "a click finds the node drawn there");
    tab.findChild<QPushButton *>("h5PickHistory")->click();
    check(note->text().contains("1e-12")
              && note->text().contains(QString::number(
                     8.0 * std::sqrt(36.0 + 25.0 + 4.0), 'g', 4)),
          "its time history reports the peak and when it happens");
}

void testOld(const QString &path)
{
    H5OfdSeriesInfo info;
    check(H5Reader::ofdSeriesInfo(path, "E", info) && info.freqs == 2
              && !info.instantaneous,
          "the legacy layout reports its frequencies");
    QVector<double> c;
    int rows = 0, cols = 0;
    check(H5Reader::readOfdSeriesFrame(path, "E", 1, 2, 0, c, rows, cols,
                                       nullptr, nullptr, 0, 1)
              && isNear(c[3], 100.0),
          "a complex component is shown as its magnitude, at that frequency");
    check(!H5Reader::readOfdSeriesFrame(path, "E", 1, 2, 0, c, rows, cols,
                                        nullptr, nullptr, 0, 2),
          "a frequency that is not there is refused");
    Project p;
    H5ViewerTab tab(&p);
    tab.show();
    tab.openFile(path);
    settle(tab);
    auto *freq = tab.findChild<QComboBox *>("h5Freq");
    check(freq->count() == 2 && freq->itemText(1) == "2 GHz"
              && !freq->isHidden(),
          "the frequency can be chosen");
    bool said = false;
    for (QLabel *l : tab.findChildren<QLabel *>())
        said = said || l->text().contains(QStringLiteral("途中経過"));
    check(said, "the frames are not presented as successive times");
    check(tab.findChild<QPushButton *>("h5PickHistory")->isHidden(),
          "no time history is offered without times");
}

void testBpm(const QString &path)
{
    Project p;
    H5ViewerTab tab(&p);
    tab.show();
    QVector<H5SliceForScene> got;
    QObject::connect(&tab, &H5ViewerTab::sceneSlicesReady, &tab,
                     [&](const QVector<H5SliceForScene> &s) { got = s; });
    tab.openFile(path);
    settle(tab);
    auto *scene = checkbox(tab, QStringLiteral("3D シーンに重ねる"));
    check(scene->isEnabled(), "BPM frames can be placed in 3-D");
    scene->setChecked(true);
    for (QPushButton *b : tab.findChildren<QPushButton *>())
        if (b->isEnabled() && b->text().contains(QStringLiteral("⏭")))
            b->click();
    check(got.size() == 1 && isNear(got[0].pos_m * 1e5, 3.0)
              && got[0].cells[0] == 30.0 && got[0].cells[4] == 0.0,
          "the last frame sits at its z, with +y on top");
    check(got.size() == 1 && isNear(got[0].scaleMax, 39.0),
          "the frames share one scale");
    for (FieldCanvas *cv : tab.findChildren<FieldCanvas *>()) {
        if (!cv->isVisible()) continue;
        const QRect fr = cv->fieldRect();
        check(std::abs(fr.width() - 3 * fr.height()) <= 3,
              "the 2-D view keeps 3 um x 1 um");
        QImage img(cv->size(), QImage::Format_RGB32);
        cv->render(&img);
        // jet: 0 = 青、最大 (x も y も大きい所) = 赤
        const QColor top = img.pixelColor(fr.right() - 4, fr.top() + 4),
                     low = img.pixelColor(fr.right() - 4, fr.bottom() - 30);
        check(top.red() > 100 && top.blue() < 50 && low.blue() > 100
                  && low.red() < 50,
              "+y is up in the 2-D view as well");
    }
}
#endif

void testViewport()
{
    // 刻みが一様でない断面が、実際の位置に描かれること
    Project p;
    Viewport3D vp(&p);
    vp.resize(400, 400);
    vp.setViewStyle(ViewStyle::Field);
    vp.setElevation(90.0);
    vp.setAzimuth(0.0);
    const auto shot = [&](bool nodes, bool neg) {
        Viewport3D::SliceSpec s;
        s.rows = 2; s.cols = 3;
        s.cells = neg ? QVector<double>{ -1, 0, 0, -1, 0, 0 }
                      : QVector<double>{ 1, 0, 0, 1, 0, 0 };
        s.axis = 2;
        s.u0 = s.v0 = 0.0; s.u1 = s.v1 = 0.05;
        if (nodes) { s.uNodes = { 0.0, 0.04, 0.05 }; s.vNodes = { 0.0, 0.05 }; }
        s.signedValues = neg;
        vp.setResultSlices({ s });
        QImage img(vp.size(), QImage::Format_RGB32);    // 画面の倍率に依らない
        vp.render(&img);
        return img;
    };
    const auto count = [](const QImage &i, bool red) {
        int n = 0;
        for (int y = 200; y < i.height(); ++y)
            for (int x = 0; x < i.width() - 60; ++x) {
                const QColor c = i.pixelColor(x, y);
                if (red ? c.red() > c.blue() + 50 : c.blue() > c.red() + 50) ++n;
            }
        return n;
    };
    const QImage even = shot(false, false), real = shot(true, false);
    const int a = count(even, true), b = count(real, true);
    std::printf("     red area %d -> %d\n", a, b);
    check(a > 0 && b > a * 1.1 && b < a * 1.3,
          "the strong node covers 40 % of the width instead of a third");
    const QImage neg = shot(true, true);
    check(count(neg, false) > count(neg, true),
          "a negative value is blue");
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testNodeImage();
    testViewport();
#ifdef OFD_USE_HDF5
    QTemporaryDir dir;
    const QString a = dir.filePath("new.h5"), b = dir.filePath("old.h5"),
                  c = dir.filePath("bpm.h5");
    writeNew(a);
    writeOld(b);
    writeBpm(c);
    testNew(a);
    testOld(b);
    testBpm(c);
#endif
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
