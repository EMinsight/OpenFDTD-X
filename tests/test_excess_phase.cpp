// test_excess_phase.cpp — 直接音の過剰群遅延と最小位相への補正。
// 期待値は、全域通過フィルタの群遅延の閉形式と、零点を単位円の内外に置いた FIR の対。
#include "../src/I18n.h"
#include "../src/acoustics/core/ExcessPhase.h"
#include "../src/acoustics/core/Fft.h"
#include "../src/acoustics/qt/QtAcousticAdapter.h"
#include "../src/core/Project.h"
#include "../src/tabs/AcousticSourceTab.h"
#include "../src/tabs/RirPhase.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cmath>
#include <complex>
#include <cstdio>

using namespace ofd;
using namespace ofd::acoustics;
typedef std::vector<double> Vec;

static int checks = 0, fails = 0;
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) { ++fails; std::printf("FAIL: %s\n", what); }
}
static const double kPi = 3.14159265358979323846, kFs = 48000;
static ArrayView<const double> view(const Vec &v) { return ArrayView<const double>(v.data(), v.size()); }

// 2 次の全域通過 (極 r e^{±jθ}) を掛ける
static Vec allpass(const Vec &x, double r, double th)
{
    const double a1 = -2 * r * std::cos(th), a2 = r * r;
    Vec y(x.size());
    for (size_t n = 0; n < x.size(); ++n)
        y[n] = a2 * x[n] + a1 * (n > 0 ? x[n - 1] : 0) + (n > 1 ? x[n - 2] : 0)
             - a1 * (n > 0 ? y[n - 1] : 0) - a2 * (n > 1 ? y[n - 2] : 0);
    return y;
}
// その群遅延 [標本] の閉形式
static double allpassDelay(double r, double th, double w)
{
    return (1 - r * r) / (1 - 2 * r * std::cos(w - th) + r * r)
         + (1 - r * r) / (1 - 2 * r * std::cos(w + th) + r * r);
}
static double bandMean(double r, double th, double fc)
{
    double s = 0;
    const int n = 20000;
    for (int i = 0; i < n; ++i) {
        const double f = fc / std::sqrt(2.0) * (1 + (i + 0.5) / n);   // 1 オクターブ: 幅 = 下端
        s += allpassDelay(r, th, 2 * kPi * f / kFs);
    }
    return s / n / kFs;
}

static void testAnalysis()
{
    Vec x(4800, 0.0);
    x[1000] = 0.7;
    ExcessPhaseConfig c;
    c.postSeconds = 0.030;
    auto r = analyzeExcessPhase(view(x), kFs, 1000, c);
    check(r.success() && r.value().belowThreshold && r.value().worst >= 0, "an impulse has no excess phase");
    for (const auto &b : r.value().bands) check(b.valid && std::fabs(b.delaySeconds) < 1e-9, "impulse: every band is 0");

    // 2 kHz に 1 個: 帯域平均の群遅延が閉形式と一致
    const double pr = 0.96, th = 2 * kPi * 2000 / kFs;
    const Vec y = allpass(x, pr, th);
    r = analyzeExcessPhase(view(y), kFs, 1000, c);
    double first = 1;
    for (int b = 0; b < 5; ++b) first = std::min(first, bandMean(pr, th, 500 << b));
    for (int b = 0; b < 5; ++b)
        check(std::fabs(r.value().bands[b].delaySeconds - (bandMean(pr, th, 500 << b) - first)) < 2e-6,
              "all-pass: the band delay matches the closed form");
    check(r.value().worst == 2 && r.value().belowThreshold, "all-pass: 2 kHz is the worst band");
    // しきい値を越える
    r = analyzeExcessPhase(view(allpass(allpass(y, pr, th), pr, th)), kFs, 1000, c);
    check(r.value().worst == 2 && !r.value().belowThreshold && r.value().bands[2].delaySeconds > 1e-3, "three of them exceed 1 ms");

    // 最小位相の応答は、振幅に山谷があっても 0
    Vec m(4800, 0.0);
    m[1000] = 1; m[1001] = -0.6; m[1005] = 0.3;
    r = analyzeExcessPhase(view(m), kFs, 1000, c);
    for (const auto &b : r.value().bands) check(std::fabs(b.delaySeconds) < 1e-7, "a minimum-phase FIR has none");

    // 区間が短いと低い帯域は出さない。2 ms: 帯域幅 707 Hz 以上 = 1 kHz 以上
    c.postSeconds = 0.002;
    r = analyzeExcessPhase(view(x), kFs, 1000, c);
    check(!r.value().bands[0].valid && r.value().bands[1].valid, "a 2 ms window cannot resolve 500 Hz");
    c.postSeconds = 0.0001;
    r = analyzeExcessPhase(view(x), kFs, 1000, c);
    check(r.success() && r.value().worst == -1 && !r.value().belowThreshold, "no verdict without bands");
    r = analyzeExcessPhase(view(x), 16000, 1000);
    check(!r.value().bands[4].valid && r.value().bands[3].valid, "the band must fit below fs/2");
    check(!analyzeExcessPhase(view(x), kFs, 9999).success() && !analyzeExcessPhase(view(Vec(500, 0.0)), kFs, 10).success()
              && !analyzeExcessPhase(view(Vec(500, NAN)), kFs, 10).success(), "bad input is refused");
}

static void testCorrection()
{
    // 最大位相 [0.5, 1] → 最小位相 [1, 0.5]。同じ振幅特性
    Vec x(4800, 0.0);
    x[1000] = 0.5; x[1001] = 1.0;
    auto r = correctExcessPhase(view(x), { x }, kFs, 1001);
    check(r.success(), "correction");
    const Vec &y = r.value()[0];
    // 重心は 0.8 → 0.2 標本。差 0.6 を丸めて 1 標本遅らせるので、先頭は 1001
    check(std::fabs(y[1001] - 1.0) < 1e-9 && std::fabs(y[1002] - 0.5) < 1e-9 && std::fabs(y[1000]) < 1e-9
              && std::fabs(y[1003]) < 1e-9, "the maximum-phase pair becomes its minimum-phase twin");

    // 全域通過を通した直接音 + 反射 (別チャンネルは 7 標本遅れ)
    Vec d(9600, 0.0);
    d[1000] = 1.0; d[4000] = -0.4;
    const Vec a = allpass(d, 0.95, 2 * kPi * 1000 / kFs);
    Vec b(a.size(), 0.0);
    for (size_t i = 7; i < b.size(); ++i) b[i] = a[i - 7];
    ExcessPhaseConfig c;
    c.postSeconds = 0.030;
    r = correctExcessPhase(view(a), { a, b }, kFs, 1000, c);
    const Vec &p = r.value()[0], &q = r.value()[1];
    size_t at = 0;
    for (size_t i = 0; i < p.size(); ++i) if (std::fabs(p[i]) > std::fabs(p[at])) at = i;
    check(std::fabs(p[at] - 1.0) < 1e-3 && std::fabs(p[at + 3000] + 0.4) < 1e-3, "direct sound and reflection are both restored");
    check(std::fabs(q[at + 7] - 1.0) < 1e-3, "the delay between the channels is kept");
    double rest = 0;
    for (size_t i = 0; i < p.size(); ++i) if (i != at && i != at + 3000) rest += p[i] * p[i];
    check(rest < 1e-5, "nothing else is left");
    // 平均の時刻を保つ: 全域通過の平均の遅れは次数 = 2 標本
    check(at == 1002, "the mean arrival time is kept");
    auto e = analyzeExcessPhase(view(p), kFs, at, c);
    for (const auto &band : e.value().bands) check(std::fabs(band.delaySeconds) < 1e-5, "no excess phase after the correction");
    check(!correctExcessPhase(view(a), {}, kFs, 1000).success()
              && !correctExcessPhase(view(a), { Vec(3) }, kFs, 1000).success(), "bad channels are refused");
}

static void testTab(const QString &dir)
{
    // 直接音 (2 kHz で遅れる) + 25 ms の反射 + 減衰する尾
    Vec d(24000, 0.0);
    d[2400] = 0.8; d[3600] = 0.3;
    unsigned seed = 1;
    for (size_t i = 3600; i < d.size(); ++i) {
        seed = seed * 1103515245u + 12345u;
        d[i] += 0.02 * (double((seed >> 16) & 0x7fff) / 16384.0 - 1.0) * std::exp(-double(i - 3600) / 3000.0);
    }
    Vec y = d;
    for (int i = 0; i < 3; ++i) y = allpass(y, 0.96, 2 * kPi * 2000 / kFs);
    AudioBuffer buf;
    buf.sampleRateHz = kFs;
    buf.channels = { y, y };
    const QString in = dir + QStringLiteral("/室.wav"), out = dir + QStringLiteral("/室_補正.wav");
    check(QtAcousticAdapter::writeWav(in, buf).success(), "write the RIR");
    const auto original = [&] { QFile f(in); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
    const QByteArray before = original();

    I18n::instance().setLanguage(QStringLiteral("ja"));
    Project p;

    p.operaAcoustic().rirPath = in;
    AcousticSourceTab tab(&p);
    auto *btn = tab.findChild<QPushButton *>("asrc_q_btn");
    auto *table = tab.findChild<QTableWidget *>("asrc_q_table");
    auto *note = tab.findChild<QLabel *>("asrc_q_note");
    check(btn && table && note && tab.findChild<QPushButton *>("asrc_ph_btn"), "the widgets are there");
    if (!btn || !table || !note) return;
    const auto run = [&] {
        btn->click();
        QElapsedTimer t;
        t.start();
        while (note->text() == I18n::tr("asrc_q_busy") && t.elapsed() < 20000) QApplication::processEvents(QEventLoop::AllEvents, 20);
    };
    check(table->item(4, 1)->text() == QStringLiteral("—"), "nothing before the analysis");
    run();
    check(table->item(4, 1)->text().contains("2000 Hz") && table->item(4, 2)->text().contains(QStringLiteral("超過")),
          "the table shows the late 2 kHz band");
    check(note->text().contains("500 Hz") && note->text().contains("8000 Hz"), "the note lists every band");

    check(note->text().contains(QStringLiteral("⚠")), "a peak inside the window is pointed out");
    auto *window = tab.findChild<QLineEdit *>("asrc_ph_window");
    check(window && window->text() == "5", "the default window");
    window->setText("500"); emit window->editingFinished();
    check(window->text() == "5" && !p.isModified(), "an out-of-range window is put back");
    window->setText("8"); emit window->editingFinished();
    check(p.operaAcoustic().phaseWindowMs == 8 && table->item(4, 1)->text() == QStringLiteral("—"),
          "a new window clears the old result");
    int ch = 0;
    QString err;
    const QString ofd = dir + "/p.ofd";
    Project q;
    check(p.save(ofd, &err) && q.load(ofd, &err) && q.operaAcoustic().phaseWindowMs == 8, "the window is saved");
    q.operaAcoustic().phaseWindowMs = 5;
    check(q.save(ofd, &err), "save");
    QFile side(dir + "/p.ofdx");
    check(side.open(QIODevice::ReadOnly) && !side.readAll().contains("phase_window"), "the default writes no key");
    check(writeCorrectedRir(p.operaAcoustic(), out, &ch, &err) && ch == 2, "write the corrected RIR");
    check(original() == before, "the original file is untouched");
    p.operaAcoustic().rirPath = out;
    run();
    check(table->item(4, 2)->text().contains(QStringLiteral("以下")), "the corrected file is within the guide");
    p.operaAcoustic().rirPath = dir + "/none.wav";
    check(!writeCorrectedRir(p.operaAcoustic(), out, &ch, &err) && !err.isEmpty(), "a missing file is reported");
    run();   // ダイアログで止まらない
    check(note->text().contains("none.wav"), "a missing file is reported on the page");
    check(QFile::exists(out) && !QtAcousticAdapter::writeWav(dir + "/none/x.wav", buf).success(),
          "a Japanese file name is written; an unwritable path is reported");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    testAnalysis();
    testCorrection();
    testTab(dir.path());
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
