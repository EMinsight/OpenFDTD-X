// test_photonic_bands.cpp — フォトニック結晶のバンド構造 (平面波展開) と、光解析タブの表示。
#include "I18n.h"
#include "core/PhcScene.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "io/Touchstone.h"
#include "kernel/SweepRunner.h"
#include "optics/PhotonicBands.h"
#include "optics/Ringdown.h"
#include "tabs/OpticalTab.h"
#include "tabs/PhcBandPanel.h"
#include "tabs/PhcDefectPanel.h"
#include "tabs/PhcFdtdPanel.h"
#include "tabs/PhcGuidePanel.h"
#include "tabs/PhcSlabPanel.h"
#include "optics/SlabMode.h"
#include "widgets/FieldHeatmap.h"
#include "tabs/Worker.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#ifdef OFD_USE_HDF5
#include <hdf5.h>
#endif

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

double worst(const std::vector<double> &got, std::initializer_list<double> want)
{
    double w = got.size() >= want.size() ? 0.0 : 1.0;
    size_t i = 0;
    for (double x : want) if (i < got.size()) { w = std::max(w, std::fabs(got[i] / x - 1.0)); ++i; }
    return w;
}

template <class W> QString run(W &w, const char *status = "phbStatus")
{
    w.compute();
    QElapsedTimer t;
    t.start();
    while (w.running() && t.elapsed() < 120000) QApplication::processEvents(QEventLoop::AllEvents, 20);
    return w.template findChild<QLabel *>(status)->text();
}

QByteArray saved(const Project &p, const QString &dir)
{
    const QString path = dir + "/p.ofdx";
    if (!OfdxIO::save(path, p)) return QByteArray();
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    I18n::instance().setLanguage("ja");
    const double pi = std::acos(-1.0);
    clearVectorState();                  // Worker.h の説明を参照 (残っていると計算が遅い)

    {   // 固有値: 両端を固定した弦 (2, −1) の解析解と、回した対角行列
        const int n = 40;
        std::vector<double> a(size_t(n) * n, 0.0);
        for (int i = 0; i < n; ++i) {
            a[size_t(i) * n + i] = 2.0;
            if (i) a[size_t(i) * n + i - 1] = a[size_t(i - 1) * n + i] = -1.0;
        }
        const std::vector<double> w = symmetricEigenvalues(a, n);
        double off = 0.0;
        for (int i = 0; i < n; ++i) off = std::max(off, std::fabs(w[size_t(i)] - 2.0 + 2.0 * std::cos(pi * (i + 1) / (n + 1))));
        check(off < 1e-13, "eigenvalues of the discrete string");
        std::vector<double> u(size_t(n) * n), b(size_t(n) * n);     // I − 2vvᵀ/|v|² で回す
        double vv = 0.0;
        for (int i = 0; i < n; ++i) vv += (i + 1.0) * (i + 1.0);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) u[size_t(i) * n + j] = (i == j) - 2.0 * (i + 1.0) * (j + 1.0) / vv;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                for (int k = 0; k < n; ++k) b[size_t(i) * n + j] += u[size_t(i) * n + k] * double(k / 2) * u[size_t(j) * n + k];
        const std::vector<double> d = symmetricEigenvalues(b, n);
        off = 0.0;
        for (int i = 0; i < n; ++i) off = std::max(off, std::fabs(d[size_t(i)] - i / 2));
        check(off < 1e-12, "a full matrix with pairs of equal eigenvalues");
    }

    {   // 一様な媒質: 折り返した光の直線 |k+G|/(2πn)
        double off = 0.0;
        for (int lattice : { 0, 1, 2 }) {
            const PhcPath p = phcPath(lattice, 4);
            const PhcBandSet s = phcBands({ lattice, 0.2, 4.0, 4.0 }, p, 6, 5.0);
            for (size_t k = 0; k < p.x.size(); ++k) {
                std::vector<double> want;
                for (int i = -4; i <= 4; ++i)
                    for (int j = -4; j <= 4; ++j) {
                        const double gx = 2 * pi * i, gy = lattice == 1 ? 2 * pi * j : 2 * pi * (2 * j - i) / std::sqrt(3.0);
                        want.push_back(std::hypot(p.kx[k] + gx, p.ky[k] + gy) / (4 * pi));
                    }
                std::sort(want.begin(), want.end());
                for (size_t b = 0; b < 6; ++b)
                    off = std::max({ off, std::fabs(s.e[k][b] - want[b]), std::fabs(s.h[k][b] - want[b]) });
            }
        }
        check(off < 1e-7, "a uniform medium gives the folded light line for every lattice");
    }

    {   // 別の方法 (実空間の格子 128² の擬スペクトル、160² の有限差分) で解いた値
        const PhcPath t = phcPath(0, 2);
        const PhcBandSet rods = phcBands({ 0, 0.2, 12.0, 1.0 }, t, 4, 8.0, 2);
        check(worst(rods.e[size_t(t.corner[1])], { 0.26181, 0.44525, 0.54865, 0.74969 }) < 5e-4
              && worst(rods.e[size_t(t.corner[2])], { 0.27444, 0.48984, 0.48991, 0.79004 }) < 5e-4,
              "triangular rods, E polarisation: agrees with a real-space solution");
        const PhcPath q = phcPath(1, 2);
        const PhcBandSet holes = phcBands({ 1, 0.4, 1.0, 12.0 }, q, 6, 8.0, 2);
        check(worst(holes.h[size_t(q.corner[1])], { 0.17996, 0.28588, 0.46821, 0.50825, 0.52098, 0.59277 }) < 4e-3
              && worst(holes.h[size_t(q.corner[2])], { 0.26003, 0.30041, 0.41696, 0.41696, 0.57587, 0.61199 }) < 4e-3
              && worst(holes.h[size_t(q.corner[1])], { 0.17996, 0.28588 }) < 1e-3 && worst(holes.h[size_t(q.corner[2])], { 0.26003, 0.30041 }) < 1e-3,
              "square holes, H polarisation: agrees with a finite-difference solution");
        // K 点で 2 本が重なる (6 回対称)。k = 0 の最低のバンドは 0
        const std::vector<double> &k = rods.e[size_t(t.corner[2])];
        check(std::fabs(k[1] - k[2]) < 1e-5 && std::fabs(rods.e[0][0]) < 1e-6, "the symmetry of the lattice is kept");
    }

    {   // ギャップ。文献: 正方格子の円柱 (ε 8.9、r 0.2) の E 偏光は 0.32〜0.44、
        // 三角格子の空気孔 (ε 13、r 0.48) は両方の偏光に共通のギャップ (約 18 %) を持つ
        const PhcPath q = phcPath(1, 10), t = phcPath(0, 10);
        const PhcBandSet s = phcBands({ 1, 0.2, 8.9, 1.0 }, q, 4, 7.0, 2);
        const auto e = phcGaps(s.e, 0.005), h = phcGaps(s.h, 0.005);
        check(e.size() == 1 && e[0].below == 1 && near(e[0].lo, 0.322, 0.005) && near(e[0].hi, 0.443, 0.005) && h.empty(),
              "square rods: the known gap for one polarisation only");
        const PhcBandSet a = phcBands({ 0, 0.48, 1.0, 13.0 }, t, 6, 7.0, 2);
        const auto both = phcCommonGaps(phcGaps(a.e, 0.005), phcGaps(a.h, 0.005), 0.005);
        check(!both.empty() && near(both[0].lo, 0.430, 0.01) && near(both[0].hi, 0.520, 0.01), "triangular holes: the known complete gap");
        // 縮尺の法則: ε を 4 倍にすると周波数は半分
        const PhcBandSet x = phcBands({ 2, 0.2, 12.0, 2.0 }, phcPath(2, 2), 5, 5.0), y = phcBands({ 2, 0.2, 48.0, 8.0 }, phcPath(2, 2), 5, 5.0, 3);
        double off = 0.0;
        for (size_t k = 1; k + 1 < x.e.size(); ++k)
            for (size_t b = 0; b < 5; ++b) off = std::max({ off, std::fabs(2 * y.e[k][b] / x.e[k][b] - 1), std::fabs(2 * y.h[k][b] / x.h[k][b] - 1) });
        check(off < 1e-9, "four times the permittivity halves every frequency");
        check(phcBands({ 2, 0.3, 1.0, 12.0 }, t, 4, 5.0).e.empty() && phcBands({ 0, 0.3, -2.0, 12.0 }, t, 4, 5.0).e.empty()
              && !isValidCrystal({ 0, std::nan(""), 1.0, 12.0 }), "overlapping circles and metals are refused");
    }

    {   // 欠陥モード。比べる値は、独立に作った有限差分 (1a に 20 点と 40 点) を格子の極限へ外挿したもの
        clearVectorState();
        const PhcDefect gone = phcDefectModes({ 1, 0.2, 8.9, 1.0 }, 0.0, 5, 6.0, 4);
        check(gone.modes.size() == 1 && gone.modes[0].e && !gone.modes[0].oddX && !gone.modes[0].oddY && near(gone.modes[0].freq, 0.39294, 5e-4)
              && gone.modes[0].inside > 0.9, "a removed rod traps one monopole mode at the finite-difference frequency");
        const PhcDefect wide = phcDefectModes({ 1, 0.2, 8.9, 1.0 }, 0.3, 5, 6.0, 4);
        check(wide.modes.size() == 2 && near(wide.modes[0].freq, 0.40315, 1e-3) && near(wide.modes[1].freq, wide.modes[0].freq, 1e-9)
              && wide.modes[0].oddX != wide.modes[1].oddX && wide.modes[0].oddY != wide.modes[1].oddY, "a wider rod traps a pair of dipole modes");
        const PhcDefect hole = phcDefectModes({ 1, 0.48, 1.0, 12.0 }, 0.3, 3, 8.0, 4);
        std::vector<double> h;
        for (const PhcMode &m : hole.modes) if (!m.e) h.push_back(m.freq);
        check(h.size() == 4 && worst(h, { 0.46871, 0.46871, 0.49025, 0.49756 }) < 2e-3, "H polarisation: a smaller hole agrees with finite differences");
        // 三角格子の孔を 1 つ抜く。6 回対称なので 2 重に縮退する (2 つは鏡に対する偶奇が違う組で解いている)
        const PhcDefect tri = phcDefectModes({ 0, 0.3, 1.0, 11.56 }, 0.0, 5, 4.0, 1, 41, 2.0), again = phcDefectModes({ 0, 0.3, 1.0, 11.56 }, 0.0, 5, 4.0, 4);
        check(tri.modes.size() == 2 && !tri.modes[0].e && near(tri.modes[1].freq, tri.modes[0].freq, 1e-6), "triangular lattice: a removed hole traps a degenerate pair");
        check(again.modes.size() == 2 && again.modes[0].freq == tri.modes[0].freq, "the result does not depend on the number of threads");
        bool parity = true;
        for (const PhcMode &m : tri.modes)
            for (int j = 0; j < 41; ++j)
                for (int i = 0; i < 41; ++i)
                    parity = parity && m.field[size_t(j) * 41 + i] == (m.oddX ? -1 : 1) * m.field[size_t(j) * 41 + (40 - i)]
                          && std::fabs(m.field[size_t(j) * 41 + i]) <= 1.0;
        check(parity, "the field has the parity of its mode");
        check(phcDefectModes({ 0, 0.3, 1.0, 11.56 }, 0.3, 5, 3.0, 4).modes.empty(), "an unchanged circle traps nothing");
        check(!phcDefectModes({ 2, 0.2, 12.0, 1.0 }, 0.0, 5, 3.0).valid && !phcDefectModes({ 0, 0.3, 1.0, 12.0 }, 0.6, 5, 3.0).valid
              && !phcDefectModes({ 0, 0.3, 1.0, 12.0 }, -0.1, 5, 3.0).valid, "honeycomb and overlapping defects are refused");
    }

    {   // 線欠陥。比べる値は、独立に作った有限差分 (1a に 24 点と 48 点) を格子の極限へ外挿したもの
        clearVectorState();
        const auto at = [](const PhcWaveguide &w, bool e, bool odd, int k) {
            std::vector<double> f;
            for (const PhcGuide &g : w.guides) if (g.e == e && g.odd == odd && g.guided[size_t(k)]) f.push_back(g.freq[size_t(k)]);
            return f;
        };
        const PhcWaveguide rods = phcWaveguide({ 1, 0.2, 8.9, 1.0 }, 0.0, 6, 5.0, 11, 4);
        check(rods.guides.size() == 1 && worst(at(rods, true, false, 6), { 0.40566 }) < 5e-4, "a removed row of rods guides one even mode at the finite-difference frequency");
        const PhcWaveguide holes = phcWaveguide({ 1, 0.48, 1.0, 12.0 }, 0.3, 4, 6.0, 11, 4);
        check(worst(at(holes, false, false, 6), { 0.47592 }) < 2e-3 && worst(at(holes, false, true, 6), { 0.43653, 0.46927 }) < 2e-3,
              "H polarisation: a row of smaller holes agrees with finite differences");
        const PhcWaveguide w1 = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 6, 5.0, 21, 4), one = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 6, 5.0, 21, 1);
        check(worst(at(w1, false, false, 12), { 0.23196 }) < 1e-3 && worst(at(w1, false, true, 12), { 0.24923 }) < 1e-3
              && worst(at(w1, false, false, 18), { 0.21745 }) < 1e-3 && worst(at(w1, false, true, 18), { 0.23928 }) < 1e-3,
              "triangular lattice: the W1 waveguide agrees with finite differences");
        bool same = w1.guides.size() == one.guides.size();
        for (size_t i = 0; same && i < one.guides.size(); ++i) same = w1.guides[i].freq == one.guides[i].freq;
        check(same, "the waveguide does not depend on the number of threads");
        const PhcGuide &even = w1.guides.front();
        check(!even.odd && phcGroupIndex(w1, even, 0) == 0.0 && phcGroupIndex(w1, even, 20) == 0.0 && phcGroupIndex(w1, even, 10) < -2.0
              && std::fabs(phcGroupIndex(w1, even, 19)) > 5.0 * std::fabs(phcGroupIndex(w1, even, 10)), "light slows down towards the zone edge");
        // 両側の列の間隔を変える。比べる値は同じ作りの有限差分 (1a に 64 点。32 点との差は 1e-4 ほど)
        const PhcWaveguide narrow = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 6, 5.0, 21, 4, 0.8);
        check(worst(at(narrow, false, false, 12), { 0.22032, 0.25445 }) < 2e-3 && worst(at(narrow, false, true, 12), { 0.28646 }) < 2e-3, "a narrowed W0.8 waveguide agrees with finite differences");
        const PhcWaveguide small = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.2, 6, 5.0, 21, 4, 1.2);
        check(worst(at(small, false, false, 14), { 0.23457, 0.27919 }) < 2e-3 && worst(at(small, false, true, 14), { 0.23857, 0.26294 }) < 2e-3, "a widened guide with a row of small holes agrees with finite differences");
        const PhcWaveguide apart = phcWaveguide({ 1, 0.2, 8.9, 1.0 }, 0.0, 6, 5.0, 11, 4, 1.3);
        check(worst(at(apart, true, false, 4), { 0.31651 }) < 1e-3 && worst(at(apart, true, true, 4), { 0.43995 }) < 1e-3, "a widened guide between rods agrees with finite differences");
        // 場。両側の列の中心線の間にある割合を、有限差分 (1a に 48 点) の固有ベクトルと比べる
        const PhcWaveguide shapes = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 6, 5.0, 21, 4, 1.0, true);
        check(shapes.guides.size() == w1.guides.size() && shapes.guides[0].freq == w1.guides[0].freq, "asking for the field does not change the bands");
        std::vector<double> share;
        bool parity = true, scaled = true, bloch = true;
        for (const PhcGuide &g : shapes.guides) {
            if (!g.guided[12]) { check(phcGuideField(shapes, g, 12, 61).snapshot.empty(), "no field where the mode is not guided"); continue; }
            const PhcGuideField f = phcGuideField(shapes, g, 12, 61);     // 1a に 10 点
            share.push_back(f.inside);
            double top = 0.0;
            for (int j = 0; j < 61; ++j)
                for (int i = 0; i < 61; ++i) {
                    const size_t q = size_t(j) * 61 + size_t(i);
                    parity = parity && near(f.snapshot[q], (g.odd ? -1 : 1) * f.snapshot[size_t(60 - j) * 61 + size_t(i)], 1e-9);
                    if (i + 10 < 61) bloch = bloch && near(f.amplitude[q], f.amplitude[q + 10], 1e-9);
                    scaled = scaled && std::fabs(f.snapshot[q]) <= f.amplitude[q] + 1e-12;
                    top = std::max(top, f.amplitude[q]);
                }
            scaled = scaled && near(top, 1.0, 1e-12);
        }
        check(share.size() == 3 && near(share[0], 0.9781, 5e-3) && near(share[1], 0.7360, 5e-3) && near(share[2], 0.6420, 5e-3), "guide field: the share between the rows agrees with finite differences");
        check(parity && bloch && scaled, "guide field: parity, period and scale");
        const PhcWaveguide rodShapes = phcWaveguide({ 1, 0.2, 8.9, 1.0 }, 0.0, 6, 5.0, 11, 4, 1.3, true);
        const PhcGuideField rod = phcGuideField(rodShapes, rodShapes.guides.front(), 4, 61);
        check(near(rod.inside, 0.8718, 5e-3), "guide field: E polarisation agrees with finite differences");
        // 平面波を有限個で打ち切るので、残りの成分は厳密な 0 にならない (この数で 0.3 %、増やすと減る)
        const PhcGuideField edge = phcGuideField(shapes, shapes.guides.front(), 20, 61);
        bool standing = !edge.snapshot.empty();
        for (size_t q = 0; standing && q < edge.snapshot.size(); ++q) standing = std::fabs(std::fabs(edge.snapshot[q]) - edge.amplitude[q]) < 1e-2;
        check(standing, "guide field: a standing wave at the zone edge is shown at its largest instant");
        const PhcWaveguide nudged = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 6, 5.0, 21, 4, 1.0 + 1e-9);
        bool close = nudged.guides.size() == w1.guides.size();
        for (size_t i = 0; close && i < w1.guides.size(); ++i) for (size_t k = 0; k < w1.k.size(); ++k) close = close && near(nudged.guides[i].freq[k], w1.guides[i].freq[k], 1e-6);
        check(close, "the widened cell reduces to the plain one");
        check(near(phcMinWidth({ 0, 0.3, 1.0, 11.56 }, 0.0), 0.34641, 1e-4) && near(phcMinWidth({ 0, 0.3, 1.0, 11.56 }, 0.2), 0.34641, 1e-4)
              && near(phcMinWidth({ 0, 0.5, 1.0, 11.56 }, 0.5), 1.0, 1e-12) && near(phcMinWidth({ 1, 0.2, 8.9, 1.0 }, 0.3), 0.5, 1e-12)
              && !phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 5, 3.0, 11, 1, 0.3).valid && !phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 5, 3.0, 11, 1, 3.5).valid,
              "a spacing that makes circles overlap is refused");
        check(phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.3, 7, 4.0, 11, 4).guides.empty(), "an unchanged row guides nothing");
        check(!phcWaveguide({ 2, 0.2, 12.0, 1.0 }, 0.0, 5, 3.0, 11).valid && !phcWaveguide({ 0, 0.3, 1.0, 12.0 }, 0.6, 5, 3.0, 11).valid
              && !phcWaveguide({ 0, 0.3, 1.0, 12.0 }, 0.0, 5, 3.0, 2).valid, "honeycomb, overlap and too few points are refused");
    }

    {   // 導波路の画面
        Project p;
        PhcGuidePanel w(&p);
        auto *status = w.findChild<QLabel *>("phgStatus");
        auto *pol = w.findChild<QComboBox *>("phgPol");
        QTemporaryDir dir;
        check(!w.exportCsv(dir.filePath("none.csv"), nullptr), "waveguide panel: nothing to save before the calculation");
        const QString text = run(w, "phgStatus");
        clearVectorState();
        const PhcWaveguide d = phcWaveguide({ 0, 0.3, 1.0, 3.4 * 3.4 }, 0.0, 9, 4.0, 41, 4);
        double lo = 1e9;
        for (size_t k = 0; k < 41; ++k) if (d.guides[0].guided[k]) lo = std::min(lo, d.guides[0].freq[k]);
        check(text.contains(QString::number(430.0 / lo, 'f', 1)) && pol->count() == 1 && pol->currentText() == I18n::tr("phg_hpol"), "waveguide panel: the modes are shown in nm");
        auto *mode = w.findChild<QComboBox *>("phgMode");
        auto *what = w.findChild<QComboBox *>("phgWhat");
        auto *k = w.findChild<QSlider *>("phgK");
        auto *point = w.findChild<QLabel *>("phgPoint");
        auto *map = w.findChild<FieldHeatmap *>();
        check(mode->count() == int(d.guides.size()) && map->hasRealData() && k->maximum() > 10 && !point->text().isEmpty(), "waveguide panel: the field of each mode can be chosen");
        k->setValue(k->maximum());
        check(point->text().contains("0.5000") && point->text().contains(I18n::tr("phg_ng_stop")), "waveguide panel: the slider reaches the zone edge");
        mode->setCurrentIndex(1);
        k->setValue(3);
        what->setCurrentIndex(1);
        const QString shown = point->text();
        p.optical().phcA_nm = 860.0;
        p.touch();
        check(mode->currentIndex() == 1 && k->value() == 3 && point->text() != shown, "waveguide panel: a new lattice constant keeps the chosen point");
        p.optical().phcA_nm = 430.0;
        p.touch();
        check(point->text() == shown, "waveguide panel: the wavelength of the point follows the lattice constant");
        QString err;
        check(w.exportCsv(dir.filePath("w.csv"), &err), "waveguide panel: CSV is written");
        QFile f(dir.filePath("w.csv"));
        check(f.open(QIODevice::ReadOnly) && f.readLine().startsWith("polarization,parity,mode,k*a/2pi") && f.readLine().startsWith("H,even,1,"), "waveguide panel: CSV contents");
        p.optical().phcLineR = 0.2;
        p.touch();
        check(status->text() == I18n::tr("phg_idle"), "waveguide panel: a changed structure drops the old result");
        p.optical().phcLineR = 0.3;
        check(run(w, "phgStatus") == I18n::tr("phg_e_same"), "waveguide panel: an unchanged radius is explained");
        p.optical().phcLineW = 1.25;
        check(run(w, "phgStatus").contains("nm") && !status->text().contains(I18n::tr("phg_none")), "waveguide panel: spacing alone makes a waveguide");
        p.optical().phcLineR = 0.0;
        p.optical().phcLineW = 0.3;
        check(run(w, "phgStatus") == I18n::tr("phg_e_width").arg("0.347"), "waveguide panel: too narrow a spacing is explained");
        p.optical().phcLineW = 1.0;
        p.optical().phcLineR = 0.6;
        check(run(w, "phgStatus").contains("0.5"), "waveguide panel: overlap is explained");
        p.optical().phcLineR = 0.0;
        p.optical().phcNBack = 1.2;
        check(run(w, "phgStatus").startsWith(I18n::tr("phg_nogap")), "waveguide panel: a crystal without a gap");
        p.optical().phcLattice = 2;
        check(run(w, "phgStatus") == I18n::tr("phg_e_honey"), "waveguide panel: honeycomb is refused");
    }

    {   // 板の実効屈折率。比べる値は、独立に作った 1 次元の有限差分 (芯を 100 と 200 に分けて外挿)
        const struct { Slab s; std::vector<double> te, tm; } cases[] = {
            { { 3.476, 1.0, 1.0, 220.0 }, { 2.81304 }, { 1.61491 } },
            { { 3.476, 1.0, 1.444, 220.0 }, { 2.83088 }, { 1.89082 } },
            { { 3.476, 1.444, 1.0, 220.0 }, { 2.83088 }, { 1.89082 } },
            { { 3.4, 1.0, 1.0, 600.0 }, { 3.24112, 2.72831, 1.70212 }, { 3.15723, 2.30636, 1.04008 } },
            { { 2.0, 1.0, 1.444, 150.0 }, { 1.46187 }, {} },
        };
        bool ok = true;
        for (const auto &c : cases)
            for (bool te : { true, false }) {
                const std::vector<double> &want = te ? c.te : c.tm;
                ok = ok && slabModeCount(c.s, 1550.0, te) == int(want.size()) && slabIndex(c.s, 1550.0, te, int(want.size())) == 0.0;
                for (size_t m = 0; m < want.size(); ++m) ok = ok && near(slabIndex(c.s, 1550.0, te, int(m)), want[m], 2e-4);
            }
        check(ok, "slab modes agree with finite differences");
        check(slabIndex({ 1.4, 1.0, 1.5, 220.0 }, 1550.0, true) == 0.0 && slabIndex({ 3.4, 1.0, 1.0, 0.0 }, 1550.0, true) == 0.0
              && slabIndex({ 3.4, 1.0, 1.0, 220.0 }, 1550.0, true, -1) == 0.0, "unusable slabs give no index");
        check(near(slabIndex({ 3.4, 1.0, 1.0, 1e6 }, 1550.0, true), 3.4, 1e-5), "a very thick slab has the index of its material");
    }

    {   // 実効屈折率の画面
        Project p;
        PhcSlabPanel w(&p);
        auto *status = w.findChild<QLabel *>("phsStatus");
        auto *apply = w.findChild<QPushButton *>("phsApply");
        auto *pol = w.findChild<QComboBox *>("phsPol");
        check(status->text().contains("2.8130") && status->text().contains("1.6149"), "slab panel: both polarisations are shown");
        apply->click();
        check(p.optical().phcNBack == 2.813 && p.optical().phcNCircle == 1.0, "slab panel: holes take the index outside the circles");
        pol->setCurrentIndex(1);
        apply->click();
        check(p.optical().phcNBack == 1.6149 && p.optical().phcSlabPol == 1, "slab panel: E polarisation takes the TM mode");
        p.optical().phcNCircle = 3.4;
        p.optical().phcNBack = 1.0;
        p.touch();
        apply->click();
        check(p.optical().phcNCircle == 1.6149 && p.optical().phcNBack == 1.0 && apply->text() == I18n::tr("phs_apply_in"), "slab panel: rods take the index inside the circles");
        p.optical().phcSlabCore = 2.0;
        p.optical().phcSlabBottom = 1.444;
        p.optical().phcSlabThick_nm = 150.0;
        p.touch();
        check(!apply->isEnabled() && status->text().contains(I18n::tr("phs_cut")), "slab panel: a slab without a mode cannot be applied");
        p.optical().phcSlabCore = 1.2;
        p.touch();
        check(!apply->isEnabled() && status->text() == I18n::tr("phs_e_order"), "slab panel: a slab below its cladding is explained");
        p.optical().phcSlabCore = 3.4;
        p.optical().phcSlabThick_nm = 600.0;
        p.touch();
        check(status->text().contains(I18n::tr("phs_many").arg(I18n::tr("phs_pol_e")).arg(slabModeCount({ 3.4, 1.0, 1.444, 600.0 }, 1550.0, false))), "slab panel: several modes are reported");
    }

    {   // 導波路を FDTD の形状にする
        const double a = 430e-9;
        // 点 (x, y, z) [a] の材料。後の物が優先 (カーネルと同じ)。結晶の外側の余白も見る
        const auto at = [a](const PhcScene &s, double x, double y, double z) {
            int id = 0;
            for (const Geometry &g : s.units) {
                const double p[] = { x * a, y * a, z * a };
                bool in = true;
                for (int k = 0; k < 3; ++k) in = in && p[k] >= g.g[2 * k] && p[k] <= g.g[2 * k + 1];
                const double cx = 0.5 * (g.g[0] + g.g[1]), cy = 0.5 * (g.g[2] + g.g[3]), r = 0.5 * (g.g[1] - g.g[0]);
                if (g.shape == 13) in = in && std::hypot(p[0] - cx, p[1] - cy) <= r;
                if (in) id = g.materialId;
            }
            return id < 2 ? 1.0 : std::round(s.materials[id - 2].epsr * 1e6) / 1e6;
        };
        const double row = std::sqrt(3.0) / 2.0;
        OpticalOpts o;
        PhcScene s = phcScene(o);
        const PhcWaveguide w = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 6, 5.0, 3, 4);
        check(s.error == PhcScene::Error::None && s.circles == 5 * 17 * 2 - 3 * 2 && s.feed.dir == 'Y', "FDTD model: a triangular crystal with one row removed");
        check(near(s.fLo * a / 2.99792458e8, w.gap[1].lo, 1e-6) && near(s.fHi * a / 2.99792458e8, w.gap[1].hi, 1e-6), "FDTD model: the frequencies cover the lowest gap");
        check(at(s, 0, 0, 0) == 11.56 && at(s, 0.5, row, 0) == 1.0 && at(s, 0, row, 0) == 11.56 && at(s, 0, 2 * row, 0) == 1.0 && at(s, 0.5, -row, 0) == 1.0, "FDTD model: circles are on the lattice");
        bool grid = true, edges = true;
        for (const MeshAxis &m : s.mesh) grid = grid && m.isValid();
        for (int i = 0; i <= 40; ++i) {
            const double t = -1.0 + i / 20.0, X = s.mesh[0].max() / a, Y = s.mesh[1].max() / a;
            for (double d : { 0.0, 0.5 })
                for (int e : { -1, 1 })
                    edges = edges && at(s, e * (X - d), t * Y, 0) == 11.56 && at(s, t * X, e * (Y - d), 0) == 11.56;
        }
        check(grid && edges, "FDTD model: uniform material around the crystal");
        // 波源と観測点が、電場の成分のある場所 (Ey はセルの中央) に正確に乗るか
        const auto cell = [](const MeshAxis &m, double x) {
            double n = 0.0;
            for (int i = 0; i < m.divs.size(); ++i)
                n += m.divs[i] * std::min(1.0, std::max(0.0, (x - m.nodes[i]) / (m.nodes[i + 1] - m.nodes[i])));
            return n - std::floor(n + 1e-6);
        };
        check(near(cell(s.mesh[1], 0.0), 0.5, 1e-6) && std::fabs(cell(s.mesh[0], s.feed.x)) < 1e-5, "FDTD model: the source is on the centre line");
        bool period = s.probes.size() == 9 && s.probes[0].propagation == "+X";
        for (int i = 1; period && i < 7; ++i) period = near(s.probes[i + 1].x - s.probes[i].x, a, 1e-9);
        check(period, "FDTD model: seven observation points one period apart");

        o.phcLattice = 1;
        o.phcRoverA = 0.2;
        o.phcNCircle = 3.0;
        o.phcNBack = 1.0;
        o.phcSlabPol = 1;
        o.phcLineR = 0.1;
        o.phcLineW = 1.3;
        s = phcScene(o);
        check(s.error == PhcScene::Error::None && s.materials.size() == 1 && s.feed.dir == 'Z' && std::fabs(cell(s.mesh[1], 0.0)) < 1e-5, "FDTD model: rods in air");
        check(at(s, 1, 0.09, 0) == 9.0 && at(s, 1, 0.12, 0) == 1.0 && at(s, 1, 1.3, 0) == 9.0 && at(s, 1, 1.0, 0) == 1.0 && at(s, 1, -2.3, 0) == 9.0, "FDTD model: changed radius and spacing");

        o = OpticalOpts();
        o.phcFdtdSlab = true;
        o.phcSlabBottom = 1.444;
        s = phcScene(o);
        const double core = 12.082576, glass = 2.085136, half = 0.5 * 220.0 / 430.0;
        check(s.error == PhcScene::Error::None && at(s, 0, 0, 0) == core && at(s, 0.5, row, 0) == 1.0 && at(s, 0.5, row, -half - 0.1) == glass && at(s, 0, 0, half + 0.1) == 1.0, "FDTD model: a slab on glass");
        check(at(s, s.mesh[0].max() / a - 0.4, 0, 0) == 1.0 && at(s, s.mesh[0].max() / a - 0.6, 0, 0) == core, "FDTD model: the slab ends before the edge of the domain");
        check(std::fabs(cell(s.mesh[2], 0.0)) < 1e-5, "FDTD model: the source is at mid-height of the slab");

        const auto error = [](auto change) { OpticalOpts q; change(q); return phcScene(q).error; };
        using E = PhcScene::Error;
        check(error([](OpticalOpts &q) { q.phcA_nm = 0.0; }) == E::Input && error([](OpticalOpts &q) { q.phcLattice = 2; }) == E::Honeycomb
              && error([](OpticalOpts &q) { q.phcRoverA = 0.6; }) == E::Overlap && error([](OpticalOpts &q) { q.phcNCircle = 3.4; }) == E::SameIndex
              && error([](OpticalOpts &q) { q.phcLineW = 0.1; }) == E::Width && error([](OpticalOpts &q) { q.phcLineR = 0.3; }) == E::Same
              && error([](OpticalOpts &q) { q.phcFdtdSlab = true; q.phcSlabCore = 1.0; }) == E::NoSlabMode
              && error([](OpticalOpts &q) { q.phcSlabPol = 1; }) == E::NoGap, "FDTD model: unusable settings are told apart");

        // 画面: 置き換え、材料の再利用、保存したファイル
        QTemporaryDir dir;
        Project p;
        Material m;
        m.epsr = 11.56;
        p.materials() = { Material(), m };
        p.geometries().push_back(Geometry());
        p.planewave().enabled = true;
        p.loads().push_back(Load());
        p.optical().solver = OpticalSolver::RCWA;
        PhcFdtdPanel panel(&p);
        auto *status = panel.findChild<QLabel *>("phxStatus");
        panel.findChild<QSpinBox *>("phxLength")->setValue(13);
        check(p.optical().phcFdtdLength == 12 && panel.findChild<QSpinBox *>("phxLength")->value() == 12, "FDTD panel: the length stays even");
        int loaded = 0;
        QObject::connect(&p, &Project::loaded, &p, [&loaded] { ++loaded; });
        panel.build(false);
        check(loaded == 1 && p.geometries().size() == 1 + 5 * 13 * 2 - 3 * 2 && p.materials().size() == 2 && p.geometries()[0].materialId == 3, "FDTD panel: the model is replaced and the material reused");
        check(p.general().pbcZ && p.general().abc == 0 && !p.planewave().enabled && p.loads().isEmpty() && p.feeds().size() == 1 && p.optical().solver == OpticalSolver::FDTD, "FDTD panel: solver settings");
        check(!status->isHidden() && status->text().contains(I18n::tr("phx_stair")), "FDTD panel: the result is reported");
        panel.build(false);
        check(p.materials().size() == 2 && p.geometries().size() == 1 + 5 * 13 * 2 - 3 * 2, "FDTD panel: building again adds nothing");
        const QString file = dir.filePath("m.ofd");
        Project r;
        check(p.save(file) && r.load(file) && r.geometries().size() == p.geometries().size() && r.probes().size() == p.probes().size() && matchesPhcScene(r, phcScene(p.optical())) && r.general().pbcZ && r.mesh(1).totalCells() == p.mesh(1).totalCells(), "FDTD panel: the model survives save and load");
        panel.findChild<QComboBox *>("phxKind")->setCurrentIndex(1);
        panel.build(false);
        check(p.general().abc == 1 && !p.general().pbcZ && p.mesh(2).totalCells() > 10 && status->text().contains(I18n::tr("phx_approx")), "FDTD panel: a slab uses PML");
        const int objects = int(p.geometries().size());
        p.optical().phcLattice = 2;
        panel.build(false);
        check(status->text() == I18n::tr("phg_e_honey") && p.geometries().size() == objects, "FDTD panel: a refused crystal leaves the model alone");
    }

    {   // FDTD の結果から波数を読んで分散に重ねる
        const double a = 430e-9, pi = std::acos(-1.0);
        const auto wave = [&](double k, double n, double back) {
            const std::complex<double> i(0.0, 1.0);
            return std::exp(2.0 * pi * i * k * n) + back * std::exp(-2.0 * pi * i * (k * n + 0.13));
        };
        QTemporaryDir dir;
        Project p;
        p.optical().phcFdtdLength = 12;
        applyPhcScene(p, phcScene(p.optical()));
        check(p.save(dir.filePath("m.ofd")), "overlay: the input is saved");
        const QVector<Probe> probes = p.probes();
        // 進む波と、両端で反射して戻る波。2 つの k が混ざった周波数と、減衰するだけの周波数は捨てる
        TouchstoneData d;
        d.ports = int(probes.size());
        d.freqHz = { 1.0e14, 1.1e14, 1.2e14, 1.3e14 };
        for (int f = 0; f < 4; ++f) {
            QVector<std::complex<double>> m(d.ports * d.ports);
            for (int i = 0; i < d.ports; ++i) {
                const double n = probes[i].x / a;
                m[i * d.ports] = f == 0 ? wave(0.31, n, 0.0) : f == 1 ? wave(0.07, n, 0.9) : f == 2 ? wave(0.1, n, 0.0) + wave(0.4, n, 0.0) : std::exp(-0.8 * n);
            }
            m[0] = 5.0;                                          // S11 は電場の比ではない
            d.s.push_back(m);
        }
        PhcMeasured m = phcMeasure(d, probes, a);
        check(m.points.size() == 2 && m.dropped == 2 && near(m.points[0].x(), 0.31, 1e-9) && near(m.points[1].x(), 0.07, 1e-9)
              && near(m.points[0].y(), 1.0e14 * a / 2.99792458e8, 1e-9), "measured wavenumber: standing waves are read, mixed and decaying ones left out");
        d.ports = 3;
        check(phcMeasure(d, probes, a).points.isEmpty(), "measured wavenumber: a result with other points is refused");

        PhcGuidePanel w(&p);
        auto *note = w.findChild<QLabel *>("phgFdtdNote");
        run(w, "phgStatus");
        w.overlayFdtd();
        check(note->text() == I18n::tr("phx_f_none") && !note->isHidden(), "overlay: no result yet");
        // 偶モードの分散どおりの結果を作る
        const PhcWaveguide g = phcWaveguide({ 0, 0.3, 1.0, 11.56 }, 0.0, 9, 4.0, 41, 4);
        const PhcGuide &even = g.guides.front();
        const auto write = [&](double shift) {
            QFile f(dir.filePath("test.snp"));
            if (!f.open(QIODevice::WriteOnly)) return;
            f.write("# Hz S MA R 50\n");
            for (int i = 0; i <= p.general().f1div; ++i) {
                const double hz = p.general().f1min + (p.general().f1max - p.general().f1min) * i / p.general().f1div;
                const double want = hz * a / 2.99792458e8 / shift;
                double k = -1.0;
                for (size_t q = 0; q + 1 < even.freq.size(); ++q)
                    if (even.guided[q] && even.guided[q + 1] && (even.freq[q] - want) * (even.freq[q + 1] - want) <= 0.0 && even.freq[q] != even.freq[q + 1])
                        k = g.k[q] + (g.k[q + 1] - g.k[q]) * (want - even.freq[q]) / (even.freq[q + 1] - even.freq[q]);
                QByteArray line = QByteArray::number(hz, 'e', 6);
                for (const Probe &o : probes) {
                    const std::complex<double> u = k < 0.0 ? std::exp(-o.x / a) : wave(k, o.x / a, 0.3);
                    line += ' ' + QByteArray::number(std::abs(u), 'e', 6) + ' ' + QByteArray::number(std::arg(u) * 180.0 / pi, 'e', 6);
                }
                f.write(line + '\n');
            }
        };
        write(1.01);
        w.overlayFdtd();
        check(even.e == false && !even.odd && note->text().contains(I18n::tr("phg_f_diff").arg("1.00", "1.00").section('(', 0, 0)), "overlay: a 1 % shift of the frequency is reported");
        if (!note->text().contains("1.00")) std::printf("  %s\n", note->text().toUtf8().constData());
        p.general().f1max *= 1.1;
        w.overlayFdtd();
        check(note->text() == I18n::tr("phx_f_other").arg("test.snp"), "overlay: a result at other frequencies is refused");
        p.general().f1max /= 1.1;
        p.geometries()[5].g[0] += 1e-8;
        w.overlayFdtd();
        check(note->text() == I18n::tr("phx_f_shape"), "overlay: edited objects are noticed");
        p.geometries()[5].g[0] -= 1e-8;
        w.overlayFdtd();
        check(note->text().contains("1.00"), "overlay: the original objects are accepted again");
        p.optical().phcA_nm = 400.0;
        p.touch();
        check(note->isHidden(), "overlay: a new lattice constant drops the overlay");
        w.overlayFdtd();
        check(note->text() == I18n::tr("phx_f_shape"), "overlay: objects built for another lattice constant are noticed");

        // 厚みのある板: 分散を材料そのものの屈折率で計算していたら、差の理由を出す
        p.optical().phcA_nm = 430.0;
        p.optical().phcFdtdSlab = true;
        applyPhcScene(p, phcScene(p.optical()));
        write(1.0);
        run(w, "phgStatus");
        w.overlayFdtd();
        const QString hint = I18n::tr("phg_f_index").section("%1", 0, 0);
        check(note->text().contains(hint) && note->text().contains("2.813") && note->text().contains(I18n::tr("phs_apply_out")), "overlay: a dispersion calculated without the effective index is pointed out");
        p.optical().phcNBack = 2.813;
        p.touch();
        run(w, "phgStatus");
        w.overlayFdtd();
        check(!note->text().contains(hint) && note->text().contains(I18n::tr("phx_approx")), "overlay: the effective index is accepted");
    }

    {   // 曲がり: 形状と、反射・透過の読み取り
        const double a = 430e-9, pi = std::acos(-1.0);
        const auto has = [](const PhcScene &s, double x, double y) {
            return std::any_of(s.units.begin(), s.units.end(), [&](const Geometry &g) {
                return g.shape == 13 && std::fabs(0.5 * (g.g[0] + g.g[1]) - x) < 1e-12 && std::fabs(0.5 * (g.g[2] + g.g[3]) - y) < 1e-12; });
        };
        for (int lattice = 0; lattice < 2; ++lattice)
            for (int pol = 0; pol < 2; ++pol) {
                OpticalOpts o;
                o.phcLattice = lattice;
                o.phcSlabPol = pol;
                o.phcFdtdBend = true;
                o.phcFdtdLength = 12;
                if (pol == 1) { o.phcRoverA = 0.2; o.phcNCircle = 3.4; o.phcNBack = 1.0; }
                if (lattice == 1 && pol == 0) o.phcRoverA = 0.45;      // 四角格子の穴は、大きくないとギャップが無い
                PhcScene s = phcScene(o);
                const double ux = lattice ? 0.0 : 0.5, uy = lattice ? 1.0 : std::sqrt(0.75);
                bool open = s.error == PhcScene::Error::None, walls = true;
                for (int m = 0; m <= 12; ++m) open = open && !has(s, -m * a, 0.0) && !has(s, m * ux * a, m * uy * a);
                for (int m = 1; m <= 3; ++m) walls = walls && has(s, m * a, 0.0) && has(s, (m * ux - 1.0) * a, m * uy * a) && has(s, (m * ux + 1.0) * a, m * uy * a);
                check(open && walls, "bend: the row turns at the origin and the crystal goes on around it");
                // 波源と観測点は中心線の上。Ey はセルの中央、Ez は節点
                bool line = s.probes.size() == 13 && near(s.probes[1].x, -8 * a, 1e-12) && near(s.probes[7].x, 3 * ux * a, 1e-12) && near(s.probes[12].y, 8 * uy * a, 1e-12);
                std::vector<double> y;
                for (int q = 0; q < s.mesh[1].divs.size(); ++q)
                    for (int k = 0; k < s.mesh[1].divs[q]; ++k) y.push_back(s.mesh[1].nodes[q] + (s.mesh[1].nodes[q + 1] - s.mesh[1].nodes[q]) * k / s.mesh[1].divs[q]);
                double off = 1.0;
                for (size_t i = 0; i + 1 < y.size(); ++i) off = std::min(off, std::fabs(pol ? y[i] : 0.5 * (y[i] + y[i + 1])));
                check(line && off < 1e-13, "bend: the points lie on the centre line");

                // 角の円は、二つの腕の両方から等しく離れたまま外側へずれる
                o.phcFdtdCornerR = 0.1;
                o.phcFdtdCornerShift = 0.3;
                const PhcScene moved = phcScene(o);
                int extra = 0;
                bool balanced = true;
                for (const Geometry &g : moved.units) {
                    if (g.shape != 13 || g.g[1] - g.g[0] > 0.21 * a) continue;
                    const double x = 0.5 * (g.g[0] + g.g[1]), y = 0.5 * (g.g[2] + g.g[3]);
                    ++extra;
                    balanced = near(std::hypot(x, y), 0.3 * a, 1e-12) && near(-x, x * ux + y * uy, 1e-12) && x > 0.0 && y < 0.0;
                }
                check(extra == 1 && balanced && moved.circles == s.circles + 1, "bend: the corner circle moves along the bisector");

                // 反射 r、透過 t の曲がりを、腕の端の反射 (0.3 と 0.5) ごと作って読み戻す
                const std::complex<double> i(0.0, 1.0), r = 0.6 * std::exp(0.4 * i), t = 0.8 * i * std::exp(0.4 * i);
                TouchstoneData d;
                d.ports = int(s.probes.size());
                d.freqHz = { 1.0e14, 1.1e14, 1.2e14, 1.3e14 };
                for (int f = 0; f < 4; ++f) {
                    const double ka = 2.0 * pi * (f == 0 ? 0.31 : 0.12);
                    const std::complex<double> in0 = 1.0, in1 = 0.5 * std::exp(1.1 * i) * t / (1.0 - 0.5 * std::exp(1.1 * i) * r);
                    const std::complex<double> out0 = r * in0 + t * in1, out1 = t * in0 + r * in1;
                    QVector<std::complex<double>> m(d.ports * d.ports);
                    for (int q = 0; q < d.ports; ++q) {
                        const bool after = s.probes[q].y > 0.0;
                        const double n = std::hypot(s.probes[q].x, s.probes[q].y) / a;
                        std::complex<double> u = (after ? in1 : in0) * std::exp(i * ka * n) + (after ? out1 : out0) * std::exp(-i * ka * n);
                        if (f == 2) u += std::exp(-0.5 * n);     // 1 つのモードで表せない
                        if (f == 3 && after) u *= 1.5;             // 増える = 読み違い
                        m[q * d.ports] = u * (after && pol == 0 && lattice == 0 ? ux : 1.0);
                    }
                    d.s.push_back(m);
                }
                const PhcBend b = phcBend(d, s.probes, a);
                bool read = b.points.size() == 2 && b.dropped == 2;
                for (const PhcBend::Point &q : b.points) read = read && near(q.reflection, 0.36, 1e-9) && near(q.transmission, 0.64, 1e-9);
                check(read, "bend: reflection and transmission are read in spite of the reflecting ends");
                if (!read) for (const PhcBend::Point &q : b.points) std::printf("  R %.4f T %.4f\n", q.reflection, q.transmission);
                d.ports = 5;
                check(phcBend(d, s.probes, a).points.isEmpty(), "bend: a result with other points is refused");
            }
        const auto error = [](auto change) { OpticalOpts q; q.phcFdtdBend = true; change(q); return phcScene(q).error; };
        using E = PhcScene::Error;
        check(error([](OpticalOpts &q) { q.phcFdtdSlab = true; }) == E::BendSlab && error([](OpticalOpts &q) { q.phcLineW = 1.1; }) == E::BendWidth
              && error([](OpticalOpts &q) { q.phcFdtdLength = 8; }) == E::BendShort && error([](OpticalOpts &q) { q.phcFdtdLength = 10; }) == E::None
              && error([](OpticalOpts &q) { q.phcFdtdCornerR = 0.3; q.phcFdtdCornerShift = 0.5; }) == E::Corner && error([](OpticalOpts &q) { q.phcFdtdCornerR = 0.2; q.phcFdtdCornerShift = 0.4; }) == E::None, "bend: refused where it cannot be built");

        QTemporaryDir dir;
        Project p;
        PhcFdtdPanel panel(&p);
        auto *read = panel.findChild<QPushButton *>("phxBendRead");
        auto *note = panel.findChild<QLabel *>("phxBendNote");
        check(read->isHidden(), "bend panel: nothing to read for a straight waveguide");
        panel.findChild<QComboBox *>("phxBend")->setCurrentIndex(1);
        p.optical().phcFdtdLength = 10;
        p.touch();
        panel.build(false);
        check(p.optical().phcFdtdBend && !read->isHidden() && p.save(dir.filePath("m.ofd")), "bend panel: the model is built");
        Project again;
        check(again.load(dir.filePath("m.ofd")) && matchesPhcScene(again, phcScene(p.optical())), "bend panel: the model survives save and load");
        auto *shift = panel.findChild<QDoubleSpinBox *>("phxCornerShift");
        panel.findChild<QDoubleSpinBox *>("phxCornerR")->setValue(0.2);
        shift->setValue(0.4);
        check(p.optical().phcFdtdCornerR == 0.2 && p.optical().phcFdtdCornerShift == 0.4 && !matchesPhcScene(p, phcScene(p.optical())), "bend panel: a new corner needs a new model");
        panel.build(false);
        check(matchesPhcScene(p, phcScene(p.optical())) && p.save(dir.filePath("m.ofd")), "bend panel: the model is built with the corner circle");
        read->click();
        check(note->text() == I18n::tr("phx_f_none") && !note->isHidden(), "bend panel: no result yet");
        QFile f(dir.filePath("test.snp"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write("# Hz S MA R 50\n");
            for (int q = 0; q <= 100; ++q) {             // 反射 0.1、残りは透過。上ほどよく通る
                f.write(QByteArray::number(p.general().f1min + (p.general().f1max - p.general().f1min) * q / 100, 'e', 6));
                const double T = 0.5 + 0.004 * q;
                for (const Probe &o : p.probes()) {
                    const std::complex<double> i(0.0, 1.0), e = std::exp(i * 2.0 * pi * 0.3 * std::hypot(o.x, o.y) / a);
                    const std::complex<double> u = o.y > 0.0 ? 0.5 * i * std::sqrt(T) / e : e + std::sqrt(0.1) / e;
                    f.write(' ' + QByteArray::number(std::abs(u), 'e', 6) + ' ' + QByteArray::number(std::arg(u) * 180.0 / pi, 'e', 6));
                }
                f.write("\n");
            }
            f.close();
        }
        read->click();
        const QString best = QString::number(2.99792458e17 / p.general().f1max, 'f', 1);
        check(note->text().contains("90 %") && note->text().contains("10 %") && note->text().contains(best) && note->text().contains(I18n::tr("phx_bend_other").arg(75).section("75", 1, 1).left(10)), "bend panel: the best wavelength is reported");
        if (!note->text().contains(best)) std::printf("  %s\n", note->text().toUtf8().constData());
        p.optical().phcNBack = 3.3;
        p.touch();
        check(note->isHidden(), "bend panel: a new index drops the result");
        read->click();
        check(note->text() == I18n::tr("phx_f_shape"), "bend panel: objects built from other settings are noticed");
    }

    {   // 減衰する波から周波数と Q 値
        const double pi = std::acos(-1.0), dt = 0.02;
        struct Wave { double f, q, a, b; };                    // a, b = 2 つの観測点での振幅
        const auto signal = [&](const std::vector<Wave> &w, int n) {
            std::vector<std::vector<double>> v(2, std::vector<double>(size_t(n)));
            for (int i = 0; i < n; ++i)
                for (const Wave &x : w) {
                    const double t = i * dt, u = std::exp(-pi * x.f * t / x.q) * std::cos(2.0 * pi * x.f * t + 0.3);
                    v[0][size_t(i)] += x.a * u;
                    v[1][size_t(i)] += x.b * u;
                }
            return v;
        };
        // 縮退がわずかに分かれた 2 つ、弱いもの、帯域の外の強いもの
        const std::vector<Wave> w{ { 0.2416, 105, 1.0, 0.2 }, { 0.2424, 110, -0.3, 0.8 }, { 0.265, 900, 0.2, 0.1 }, { 0.40, 60, 2.0, 1.0 } };
        const std::vector<RingMode> m = ringdown(signal(w, 20000), dt, 0.21, 0.28, 30.0);
        bool ok = m.size() == 3;
        for (size_t i = 0; ok && i < 3; ++i) ok = near(m[i].freq, w[i].f, 1e-5) && near(m[i].q, w[i].q, 0.01) && !m[i].atLeast;
        check(ok, "ringdown: three resonances, two of them 0.3 % apart");
        if (!ok) for (const RingMode &x : m) std::printf("  f %.5f Q %.1f a %.3f\n", x.freq, x.q, x.amplitude);
        const std::vector<RingMode> edge = ringdown(signal({ { 0.245, 500, 1.0, 1.0 }, { 0.278, 1e5, 0.5, 0.5 } }, 20000), dt, 0.21, 0.28, 0.0);
        check(edge.size() == 2 && near(edge[1].amplitude, 0.5, 0.02) && edge[1].atLeast && edge[1].q < 1e5 && near(edge[0].q, 500, 0.01), "ringdown: strength near the band edge, and a lower bound for a wave that hardly decays");
        check(ringdown(signal({}, 20000), dt, 0.21, 0.28, 30.0).empty() && ringdown(signal(w, 2000), dt, 0.21, 0.28, 30.0).empty()
              && ringdown({}, dt, 0.21, 0.28, 0.0).empty(), "ringdown: nothing to read");
    }

    {   // 共振器: 形状と、Q 値の読み取り
        const double a = 430e-9, pi = std::acos(-1.0);
        const auto count = [](const PhcScene &s, double x, double y) {
            return std::count_if(s.units.begin(), s.units.end(), [&](const Geometry &g) {
                return g.shape == 13 && std::fabs(0.5 * (g.g[0] + g.g[1]) - x) < 1e-12 && std::fabs(0.5 * (g.g[2] + g.g[3]) - y) < 1e-12; });
        };
        OpticalOpts o;
        o.phcFdtdCavity = true;
        o.phcFdtdBend = true;                                  // 共振器が優先
        o.phcFdtdRows = 3;
        PhcScene s = phcScene(o);
        const double row = std::sqrt(0.75);
        check(s.error == PhcScene::Error::None && s.circles == 36 && s.ringing && s.probes.size() == 2 && !count(s, 0, 0) && count(s, 3 * a, 0) == 1 && count(s, 1.5 * a, 3 * row * a) == 1 && !count(s, 2.5 * a, 3 * row * a)
              && count(s, -0.5 * a, -row * a) == 1, "cavity: three hexagonal rings around a missing hole");
        const double edge = 3 * a + o.phcRoverA * a;
        check(s.mesh[0].max() > edge + 0.9 * a && s.mesh[1].max() > 3 * row * a + 0.9 * a && near(s.mesh[0].max(), -s.mesh[0].min(), 1e-12) && s.mesh[2].totalCells() == 1, "cavity: open space around the crystal");
        o.phcDefectR = 0.2;
        o.phcLattice = 1;
        o.phcNCircle = 3.0;
        o.phcNBack = 1.0;
        o.phcRoverA = 0.18;
        o.phcSlabPol = 1;
        s = phcScene(o);
        check(s.error == PhcScene::Error::None && s.circles == 49 && count(s, 0, 0) == 1 && count(s, 3 * a, -3 * a) == 1, "cavity: a square lattice with a changed centre");
        const auto error = [](auto change) { OpticalOpts q; q.phcFdtdCavity = true; change(q); return phcScene(q).error; };
        using E = PhcScene::Error;
        check(error([](OpticalOpts &q) { q.phcFdtdSlab = true; q.phcSlabCore = 1.0; }) == E::NoSlabMode && error([](OpticalOpts &q) { q.phcDefectR = q.phcRoverA; }) == E::Same
              && error([](OpticalOpts &q) { q.phcDefectR = 0.6; }) == E::Overlap && error([](OpticalOpts &q) { q.phcLineW = 0.3; }) == E::None, "cavity: refused where it cannot be built");

        OpticalOpts l;                                         // 一列に 3 つ抜き、両端の円を外へ 0.15a
        l.phcFdtdCavity = true;
        l.phcFdtdRows = 3;
        l.phcFdtdCavityCount = 3;
        l.phcFdtdCavityShift = 0.15;
        s = phcScene(l);
        check(s.error == PhcScene::Error::None && s.circles == 48 && !count(s, a, 0) && !count(s, -a, 0) && !count(s, 2 * a, 0) && count(s, 2.15 * a, 0) == 1 && count(s, -2.15 * a, 0) == 1 && count(s, 3 * a, 0) == 1
              && count(s, 4 * a, 0) == 1 && count(s, 2.5 * a, 3 * row * a) == 1 && s.mesh[0].max() > 5 * a, "cavity: three holes in a row with the end holes moved outwards");
        check(error([](OpticalOpts &q) { q.phcFdtdCavityCount = 3; q.phcFdtdCavityShift = 0.45; }) == E::CavityEnd && error([](OpticalOpts &q) { q.phcFdtdCavityCount = 2; }) == E::Input
              && error([](OpticalOpts &q) { q.phcDefectR = 0.25; q.phcFdtdCavityShift = -0.5; }) == E::CavityEnd, "cavity: end circles that overlap are refused");

        OpticalOpts t;                                         // 板: ガラスの上、円は板の厚みだけ
        t.phcFdtdCavity = t.phcFdtdSlab = true;
        t.phcFdtdRows = 2;
        t.phcSlabBottom = 1.444;
        s = phcScene(t);
        const double thick = 0.5 * t.phcSlabThick_nm * 1e-9;
        {
            bool ok = s.error == PhcScene::Error::None && s.circles == 18 && s.units.size() == 20 && s.mesh[2].totalCells() > 3 && s.mesh[2].max() > thick + 0.3 * a;
            for (const Geometry &g : s.units)
                if (g.shape == 13) ok = ok && near(g.g[4], -thick, 1e-9) && near(g.g[5], thick, 1e-9);
            ok = ok && near(s.units[0].g[0], s.mesh[0].min(), 1e-9) && near(s.units[0].g[3], s.mesh[1].max(), 1e-9) && near(s.units[0].g[5], -thick, 1e-9)   // 下の材料は領域いっぱい
                 && near(s.units[1].g[1], s.mesh[0].max() - 0.5 * a, 1e-9);                                                                                  // 板は端の手前まで
            check(ok, "cavity: a slab on glass");
        }

        QTemporaryDir dir;
        Project p;
        PhcFdtdPanel panel(&p);
        auto *read = panel.findChild<QPushButton *>("phxCavityRead");
        auto *note = panel.findChild<QLabel *>("phxBendNote");
        check(read->isHidden(), "cavity panel: nothing to read for a waveguide");
        auto *shape = panel.findChild<QComboBox *>("phxBend");
        shape->setCurrentIndex(1);
        shape->setCurrentIndex(2);
        check(p.optical().phcFdtdCavity && !p.optical().phcFdtdBend && !read->isHidden() && panel.findChild<QPushButton *>("phxBendRead")->isHidden() && !panel.findChild<QSpinBox *>("phxLength")->isEnabled(), "cavity panel: the cavity is chosen");
        auto *number = panel.findChild<QSpinBox *>("phxCavityCount");
        number->setValue(4);
        panel.findChild<QDoubleSpinBox *>("phxCavityShift")->setValue(0.1);
        check(p.optical().phcFdtdCavityCount == 5 && number->value() == 5 && p.optical().phcFdtdCavityShift == 0.1 && !number->parentWidget()->isHidden(), "cavity panel: the number of changed circles stays odd");
        panel.build(false);
        check(p.save(dir.filePath("m.ofd")) && p.general().converg < 1e-10, "cavity panel: the model is built");
        Project again;
        check(again.load(dir.filePath("m.ofd")) && matchesPhcScene(again, phcScene(p.optical())), "cavity panel: the model survives save and load");
#ifndef OFD_USE_HDF5
        read->click();
        check(note->text() == I18n::tr("phx_q_nohdf"), "cavity panel: a build without HDF5 says so");
#else
        read->click();
        check(note->text() == I18n::tr("phx_f_none"), "cavity panel: no result yet");
        const auto write = [&](int points, int used) {
            const GeneralOpts &g = p.general();
            const int n = g.maxiter + 1;
            const double dt = a / 2.99792458e8 / 40.0, f = 0.5 * (g.f1min + g.f1max);
            std::vector<double> v(size_t(points) * size_t(n)), freq;
            for (int i = 0; i < points; ++i)
                for (int k = 0; k < used; ++k) v[size_t(i) * size_t(n) + size_t(k)] = std::exp(-pi * f * k * dt / 250.0) * std::sin(2.0 * pi * f * k * dt);
            for (int k = 0; k <= g.f1div; ++k) freq.push_back(g.f1min + (g.f1max - g.f1min) * k / g.f1div);
            const hid_t file = H5Fcreate(dir.filePath("time_series_data.h5").toLocal8Bit().constData(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
            const hid_t group = H5Gcreate2(file, "metadata", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
            const auto put = [&](const char *name, const std::vector<double> &x) {
                const hsize_t size = x.size();
                const hid_t space = x.size() == 1 ? H5Screate(H5S_SCALAR) : H5Screate_simple(1, &size, nullptr);
                const hid_t set = H5Dcreate2(group, name, H5T_NATIVE_DOUBLE, space, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
                H5Dwrite(set, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, x.data());
                H5Dclose(set);
                H5Sclose(space);
            };
            put("NPoint", { double(points) });
            put("Ntime", { double(used) });
            put("Dt", { dt });
            put("Freq1", freq);
            put("VPoint", v);
            H5Gclose(group);
            H5Fclose(file);
            return 2.99792458e17 / f;
        };
        const int all = p.general().maxiter;
        const QString nm = QString::number(write(2, all), 'f', 1);
        read->click();
        check(note->text().contains("Q = 250") && note->text().contains(nm) && !note->text().contains(I18n::tr("phx_q_pair")), "cavity panel: wavelength and Q are reported");
        if (!note->text().contains("Q = 250")) std::printf("  %s\n", note->text().toUtf8().constData());
        check(note->text().contains(I18n::tr("phx_q_flat")), "cavity panel: a uniform model has no leakage up and down");
        write(2, all / 2);
        read->click();
        check(note->text().contains("Q = 250"), "cavity panel: a run stopped half way");
        write(9, all);
        read->click();
        check(note->text() == I18n::tr("phx_f_other").arg("time_series_data.h5"), "cavity panel: a result with other points is refused");
#endif
#ifdef OFD_USE_HDF5
        p.optical().phcFdtdSlab = true;
        panel.build(false);
        write(2, p.general().maxiter);
        read->click();
        check(p.general().abc == 1 && !p.general().pbcZ && note->text().contains("Q = 250") && note->text().contains(I18n::tr("phx_q_slab")), "cavity panel: Q of a slab includes the leakage up and down");
#endif
        p.optical().phcDefectR = 0.1;
        p.touch();
        check(note->isHidden(), "cavity panel: a new radius drops the result");
    }

    {   // 曲がりの角の円を探す
        OpticalOpts o;
        o.phcFdtdBend = true;
        o.phcFdtdLength = 10;
        const QVector<PhcCorner> c = phcCorners(o);
        bool ok = c.size() == 13 && c[0].r == 0.0 && c[0].shift == 0.0;
        for (const PhcCorner &q : c) {
            OpticalOpts x = o;
            x.phcFdtdCornerR = q.r;
            x.phcFdtdCornerShift = q.shift;
            ok = ok && phcScene(x).error == PhcScene::Error::None;
        }
        check(ok, "corner search: every candidate can be built, the plain bend first");
        o.phcRoverA = 0.42;
        check(phcCorners(o).size() < 13, "corner search: overlapping candidates are left out");

        PhcBend b;
        b.points = { { 0.20, 0.9, 0.1 }, { 0.22, 0.4, 0.6 }, { 0.24, 0.2, 0.8 }, { 0.26, 1.0, 0.0 } };
        const PhcBendMean m = phcBendMean(b, 0.21, 0.25);
        check(m.count == 2 && near(m.transmission, 0.7, 1e-12) && near(m.reflection, 0.3, 1e-12) && phcBendMean(b, 0.3, 0.4).count == 0, "corner search: only the target wavelengths are averaged");
        // 0: 普通  1: よく通る  2: 読めた点が少ない  3: 読めない  4: 0 と同点
        const QVector<PhcBendMean> all{ { 0.5, 0.5, 20 }, { 0.1, 0.9, 14 }, { 0.0, 1.0, 13 }, {}, { 0.4, 0.5, 20 } };
        check(phcRank(all) == QVector<int>({ 1, 0, 4 }), "corner search: candidates read at few wavelengths are not ranked");

        Project p;
        p.optical().phcFdtdBend = true;
        p.optical().phcFdtdLength = 10;
        SweepColumn r, shift;
        r.param = SweepParam::PhcCornerR;
        shift.param = SweepParam::PhcCornerShift;
        check(SweepRunner::applySample(p, { r, shift }, { 0.2, 0.4 }) && p.optical().phcFdtdCornerR == 0.2 && matchesPhcScene(p, phcScene(p.optical())), "corner search: a sample builds its model");
        const int before = int(p.geometries().size());
        check(!SweepRunner::applySample(p, { r, shift }, { 0.3, 0.8 }) && p.geometries().size() == before, "corner search: an impossible sample is refused");

        Project q;
        PhcFdtdPanel panel(&q);
        q.optical().phcFdtdBend = true;
        q.optical().phcFdtdLength = 8;
        q.touch();
        panel.searchCorner();
        auto *note = panel.findChild<QLabel *>("phxSearchNote");
        check(!panel.searching() && note->text() == I18n::tr("phx_e_bend_short") && !panel.findChild<QPushButton *>("phxUse")->isEnabled(), "corner search: the reason is shown when no bend can be built");
        q.optical().phcFdtdLength = 10;
        q.touch();
        check(note->isHidden(), "corner search: new settings drop the result");
    }

    {   // 欠陥モードの画面
        Project p;
        PhcDefectPanel w(&p);
        auto *status = w.findChild<QLabel *>("phdStatus");
        auto *pick = w.findChild<QComboBox *>("phdPick");
        auto *map = w.findChild<FieldHeatmap *>();
        const QString text = run(w, "phdStatus");
        clearVectorState();
        const PhcDefect d = phcDefectModes({ 0, 0.3, 1.0, 3.4 * 3.4 }, 0.0, 7, 4.0, 4);
        check(d.modes.size() == 2 && text.contains(QString::number(430.0 / d.modes[0].freq, 'f', 1)) && text.contains(I18n::tr("phd_pair"))
              && text.count(QString::fromUtf8("　λ =")) == 1 && !text.contains(I18n::tr("phd_unknown")), "defect panel: the pair is shown once, in nm");
        check(pick->count() == 2 && map->hasRealData() && !map->isHidden(), "defect panel: the field of each mode can be chosen");
        p.optical().phcA_nm = 860.0;
        p.touch();
        check(status->text().contains(QString::number(860.0 / d.modes[0].freq, 'f', 1)), "defect panel: a new lattice constant only rescales");
        p.optical().phcDefectR = 0.2;
        p.touch();
        check(status->text() == I18n::tr("phd_idle") && map->isHidden(), "defect panel: a changed structure drops the old result");
        p.optical().phcDefectR = 0.3;
        check(run(w, "phdStatus") == I18n::tr("phd_e_same"), "defect panel: an unchanged radius is explained");
        p.optical().phcDefectR = 0.6;
        check(run(w, "phdStatus").contains("0.5"), "defect panel: overlap is explained");
        p.optical().phcDefectR = 0.1;
        p.optical().phcNBack = 1.2;
        check(run(w, "phdStatus").startsWith(I18n::tr("phd_nogap")) && map->isHidden(), "defect panel: a crystal without a gap");
        p.optical().phcLattice = 2;
        check(run(w, "phdStatus") == I18n::tr("phd_e_honey"), "defect panel: honeycomb is refused");
    }

    {   // 画面
        QTemporaryDir dir;
        Project p;
        const QByteArray before = saved(p, dir.path());
        check(!before.isEmpty() && !before.contains("n_circle") && !before.contains("n_back") && !before.contains("defect_r") && !before.contains("line_r") && !before.contains("line_width") && !before.contains("\"slab\"") && !before.contains("\"fdtd\""), "default project file is unchanged");
        PhcBandPanel w(&p);
        auto *status = w.findChild<QLabel *>("phbStatus");
        const QString text = run(w);
        // 三角格子・r/a 0.30・屈折率 3.4 の空気孔: H 偏光に大きなギャップ、E 偏光には無い
        clearVectorState();
        const PhcBandSet s = phcBands({ 0, 0.3, 1.0, 3.4 * 3.4 }, phcPath(0, 20), 8, 8.0, 4);
        const auto h = phcGaps(s.h, 0.005);
        check(!h.empty() && h[0].below == 1 && text.contains(QString::number(h[0].lo, 'f', 4)) && text.contains(QString::number(430.0 / h[0].lo, 'f', 1)),
              "panel: the gap is shown in a/lambda and nm");
        check(text.contains(QString::fromUtf8("ギャップなし")) && text.contains(QString::fromUtf8("共通のギャップはありません")), "panel: says which polarisation has no gap");
        p.optical().phcA_nm = 860.0;
        p.touch();
        check(status->text().contains(QString::number(860.0 / h[0].lo, 'f', 1)), "panel: a new lattice constant only rescales");
        QString err;
        check(w.exportCsv(dir.path() + "/b.csv", &err), "panel: CSV is written");
        QFile csv(dir.path() + "/b.csv");
        const int lines = csv.open(QIODevice::ReadOnly) ? int(csv.readAll().count('\n')) : 0;
        check(lines == 1 + 2 * int(phcPath(0, 20).x.size()), "panel: CSV has one line for each k point and polarisation");
        p.optical().phcRoverA = 0.25;
        p.touch();
        check(!status->text().contains("a/λ =") && !w.exportCsv(dir.path() + "/c.csv", &err), "panel: a changed structure drops the old result");

        p.optical().phcLattice = 2;
        p.optical().phcRoverA = 0.30;
        p.touch();
        check(run(w).contains("0.2886"), "panel: overlapping circles are explained");

        w.takeLayer();
        check(status->text().contains(QString::fromUtf8("3 層以上")), "panel: no layer table");
        p.optical().rcwaLayerList = { RcwaLayer{ 1, 1, 1.0, 0 }, RcwaLayer{ 2.25, 9.0, 0.5, 200 }, RcwaLayer{ 2.25, 2.25, 1.0, 0 } };
        w.takeLayer();
        check(p.optical().phcNCircle == 1.5 && p.optical().phcNBack == 3.0 && w.findChild<QLineEdit *>("phbCircle")->text() == "1.5",
              "panel: indices are taken from the RCWA layer");
        p.optical().rcwaLayerList[1].eps2i = 0.1;
        p.optical().phcNBack = 3.4;
        w.takeLayer();
        check(p.optical().phcNBack == 3.4 && status->text().contains(QString::fromUtf8("損失")), "panel: a lossy layer is refused");

        p.optical().phcNBack = 2.9;
        p.optical().phcDefectR = 0.15;
        p.optical().phcLineR = 0.12;
        p.optical().phcLineW = 0.9;
        p.optical().phcSlabThick_nm = 250.0;
        p.optical().phcSlabPol = 1;
        p.optical().phcFdtdSlab = true;
        p.optical().phcFdtdLength = 24;
        p.optical().phcFdtdRows = 4;
        p.optical().phcFdtdBend = true;
        p.optical().phcFdtdCavity = true;
        p.optical().phcFdtdCavityCount = 3;
        p.optical().phcFdtdCavityShift = 0.15;
        p.optical().phcFdtdCornerR = 0.2;
        p.optical().phcFdtdCornerShift = -0.15;
        p.optical().phcFdtdCells = 16;
        saved(p, dir.path());
        Project r;
        check(OfdxIO::load(dir.path() + "/p.ofdx", r, &err) && r.optical().phcNCircle == 1.5 && r.optical().phcNBack == 2.9 && r.optical().phcDefectR == 0.15 && r.optical().phcLineR == 0.12 && r.optical().phcLineW == 0.9 && r.optical().phcSlabThick_nm == 250.0 && r.optical().phcSlabPol == 1 && r.optical().phcSlabCore == 3.476 && r.optical().phcFdtdSlab && r.optical().phcFdtdBend && r.optical().phcFdtdCavity && r.optical().phcFdtdCavityCount == 3 && r.optical().phcFdtdCavityShift == 0.15 && r.optical().phcFdtdCornerR == 0.2 && r.optical().phcFdtdCornerShift == -0.15 && r.optical().phcFdtdLength == 24 && r.optical().phcFdtdRows == 4 && r.optical().phcFdtdCells == 16, "indices survive save and load");
        OpticalTab tab(&p);
        check(tab.findChild<PhcBandPanel *>() && tab.findChild<PhcDefectPanel *>() && tab.findChild<PhcGuidePanel *>() && tab.findChild<PhcSlabPanel *>() && tab.findChild<PhcFdtdPanel *>(), "the panels are on the optical tab");
    }
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
