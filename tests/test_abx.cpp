// test_abx.cpp — ABX 聴取テスト。確率は二項係数の手計算、準備は RMS の手計算と比べる。
// 画面は、X の中身を A・B と見比べて答える「完全な聞き手」と、常に A と答える人で通す。
#include "../src/I18n.h"
#include "../src/acoustics/core/AbxTest.h"
#include "../src/acoustics/qt/QtAcousticAdapter.h"
#include "../src/core/Project.h"
#include "../src/tabs/AbxPanel.h"
#include "../src/tabs/AcousticSourceTab.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

using namespace ofd;
using namespace ofd::acoustics;

static int checks = 0, fails = 0;
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) { ++fails; std::printf("FAIL: %s\n", what); }
}
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

static AudioBuffer tone(double amp, int n, int ch = 1, double fs = 8000)
{
    AudioBuffer b;
    b.sampleRateHz = fs;
    b.channels.assign(size_t(ch), std::vector<double>(size_t(n)));
    for (auto &c : b.channels)
        for (int i = 0; i < n; ++i) c[size_t(i)] = i % 2 ? -amp : amp;   // RMS = ピーク = amp
    return b;
}

static void testCore()
{
    // C(16,12..16) = 1820 + 560 + 120 + 16 + 1 = 2517
    check(near(abx::chanceProbability(12, 16), 2517.0 / 65536.0, 1e-12), "12 of 16");
    check(near(abx::chanceProbability(5, 5), 1.0 / 32.0, 1e-14) && near(abx::chanceProbability(1, 2), 0.75, 1e-14), "small cases");
    check(abx::chanceProbability(0, 16) == 1.0 && abx::chanceProbability(17, 16) == 1.0 && abx::chanceProbability(1, 0) == 1.0, "edges");
    check(abx::requiredCorrect(16, 0.05) == 12 && abx::requiredCorrect(5, 0.05) == 5 && abx::requiredCorrect(4, 0.05) == -1, "required score");

    auto r = abx::prepare(tone(0.5, 100), tone(0.1, 160), true);
    check(r.success() && near(r.value().gainADb, 20 * std::log10(0.2), 1e-12) && r.value().gainBDb == 0.0, "the louder one is attenuated");
    check(near(r.value().a.channels[0][0], 0.1, 1e-15) && r.value().a.sampleCount() == 160 && r.value().a.channels[0][150] == 0.0,
          "same level, same length");
    r = abx::prepare(tone(0.1, 100), tone(0.5, 100), true);
    check(near(r.value().gainBDb, 20 * std::log10(0.2), 1e-12) && r.value().gainADb == 0.0, "either way round");
    r = abx::prepare(tone(0.5, 100), tone(0.1, 100), false);
    check(r.value().gainADb == 0.0 && r.value().a.channels[0][0] == 0.5, "matching is optional");
    r = abx::prepare(tone(2.0, 100), tone(0.5, 100), false);
    check(near(r.value().a.channels[0][0], 1.0, 1e-15) && near(r.value().b.channels[0][0], 0.25, 1e-15), "both are lowered when one would clip");
    check(!abx::prepare(tone(1, 10), tone(1, 10, 2), true).success() && !abx::prepare(tone(1, 10), tone(1, 10, 1, 9000), true).success()
              && !abx::prepare(tone(0, 10), tone(1, 10), true).success() && !abx::prepare(AudioBuffer(), tone(1, 10), true).success(),
          "different formats and silence are refused");
}

static QByteArray bytes(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

static void testPanel(const QString &dir)
{
    I18n::instance().setLanguage(QStringLiteral("ja"));
    const QString a = dir + QStringLiteral("/原音.wav"), b = dir + QStringLiteral("/補正.wav"), c = dir + "/stereo.wav";
    QtAcousticAdapter::writeWav(a, tone(0.5, 400));
    QtAcousticAdapter::writeWav(b, tone(0.2, 300));
    QtAcousticAdapter::writeWav(c, tone(0.2, 300, 2));
    Project p;
    AbxPanel panel(&p);
    auto *status = panel.findChild<QLabel *>("abx_status");
    const auto btn = [&](const char *n) { return panel.findChild<QPushButton *>(QString::fromLatin1(n)); };
    const auto begin = [&](const QString &x, const QString &y, int trials) {
        panel.setFiles(x, y);
        panel.findChild<QSpinBox *>("abx_trials")->setValue(trials);
        panel.start();
        QElapsedTimer t;
        t.start();
        while (status->text() == I18n::tr("abx_busy") && t.elapsed() < 20000) QApplication::processEvents(QEventLoop::AllEvents, 20);
    };
    QString heard;
    panel.player = [&](const QString &f) { heard = f; return true; };

    check(!btn("abx_play_2")->isEnabled() && !btn("abx_answer_0")->isEnabled() && !btn("abx_save")->isEnabled(), "nothing to do before the start");
    begin(a, a, 16);
    check(!panel.running(), "the same file twice is refused");
    begin(a, c, 16);
    check(!panel.running() && status->text().contains(QStringLiteral("チャンネル数")), "different channel counts are explained");
    begin(a, dir + "/none.wav", 16);
    check(!panel.running() && status->text().contains("none.wav"), "an unreadable file is named");

    // 完全な聞き手。40 回なら A・B の両方が出る (出ない確率 2^-39)
    begin(a, b, 40);
    check(panel.running() && !btn("abx_save")->isEnabled(), "started");
    int nB = 0;
    bool same = true, hidden = true;
    QString folder;
    for (int i = 0; i < 40; ++i) {
        btn("abx_play_0")->click(); const QByteArray wa = bytes(heard);
        btn("abx_play_1")->click(); const QByteArray wb = bytes(heard);
        btn("abx_play_2")->click(); const QByteArray wx = bytes(heard);
        folder = QFileInfo(heard).absolutePath();
        same = same && wa.size() == wb.size() && wa != wb && (wx == wa || wx == wb) && !wx.isEmpty();
        hidden = hidden && status->text().contains(QStringLiteral("%1 / 40").arg(i + 1)) && !status->text().contains(QStringLiteral("正解"));
        nB += wx == wb;
        btn(wx == wb ? "abx_answer_1" : "abx_answer_0")->click();
    }
    check(same, "X is always A or B, and the files have the same size");
    check(hidden, "the score stays hidden");
    check(nB > 0 && nB < 40, "X changes between A and B");
    check(!panel.running() && status->text().contains(QStringLiteral("40 回中 40 回正解")) && status->text().contains(QStringLiteral("言えます")), "a perfect score");
    check(status->text().contains(QStringLiteral("<0.01 %")), "a tiny probability is readable");
    const QString csv = dir + "/r.csv";
    check(panel.saveCsv(csv), "save");
    const QString text = QString::fromUtf8(bytes(csv));
    check(text.contains("correct,40") && text.contains(QStringLiteral("原音.wav")) && text.count(QLatin1Char('\n')) == 46
              && text.count("B,B,1") == nB, "the CSV has every trial");

    // 常に A: 正解数は X が A だった回数。確率 1/2 付近なので「言えない」がほとんど — 数の整合だけを見る
    begin(a, b, 20);
    int nA = 0;
    for (int i = 0; i < 20; ++i) {
        btn("abx_play_0")->click(); const QByteArray wa = bytes(heard);
        btn("abx_play_2")->click(); nA += bytes(heard) == wa;
        panel.answer(false);
    }
    check(status->text().contains(QStringLiteral("20 回中 %1 回正解").arg(nA)), "the score counts the matches");
    const bool significant = nA >= abx::requiredCorrect(20, 0.05);
    check(status->text().contains(QStringLiteral("言えません")) == !significant
              && status->text().contains(QStringLiteral("15 回以上")) == !significant, "the verdict follows the probability");

    begin(a, b, 5);   // 全問不正解 → 確率 100 %
    for (int i = 0; i < 5; ++i) {
        btn("abx_play_0")->click(); const QByteArray wa = bytes(heard);
        btn("abx_play_2")->click();
        panel.answer(bytes(heard) == wa);
    }
    check(status->text().contains(QStringLiteral("5 回中 0 回正解")) && status->text().contains(QStringLiteral(": 100 %")), "all wrong");

    begin(a, b, 10);
    panel.answer(true);
    btn("abx_play_0")->click();
    folder = QFileInfo(heard).absolutePath();
    btn("abx_start")->click();   // やめる
    check(!panel.running() && status->text().contains(QStringLiteral("判定はありません")) && !panel.saveCsv(csv), "stopping gives no verdict");
    check(!QDir(folder).exists(), "the temporary files are removed");
    check(!p.isModified(), "the test does not touch the project");

    AcousticSourceTab tab(&p);
    check(tab.findChild<AbxPanel *>() != nullptr, "the panel is on the auralization page");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    testCore();
    testPanel(dir.path());
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
