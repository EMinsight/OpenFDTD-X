// test_reception_panel.cpp — 水中音響の受信波形パネル。
//
// BELLHOP の代わりに tests/mock_bellhop.c を起動し、1 点の計算・複数の周波数・中止・失敗と、
// 直前の計算の到達ファイルからの作成、WAV の保存を動かす。
#include "acoustics/io/WavReader.h"
#include "core/Project.h"
#include "tabs/ReceptionPanel.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    if (!ok) ++g_failures;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    QSettings::setPath(QSettings::defaultFormat(), QSettings::UserScope, dir.path());
    const QString kernel = QFileInfo(QString::fromLocal8Bit(argv[1])).absolutePath();

    Project p;
    UnderwaterOpts &u = p.underwater();
    u.ssp = { { 0, 1500 }, { 100, 1500 } };
    u.sonarFreq_kHz = 1.0;
    u.sonarSL_dB = 200.0;
    u.rangeMax_km = 3.0;
    u.srcDepth_m = 10.0;
    ReceptionPanel panel(&p);
    auto *run = panel.findChild<QPushButton *>("uwr_run");
    auto *status = panel.findChild<QLabel *>("uwr_status");
    auto *autoNote = panel.findChild<QLabel *>("uwr_auto_note");
    auto *saved = panel.findChild<QLabel *>("uwr_saved");
    auto *table = panel.findChild<QTableWidget *>("uwr_table");
    auto *source = panel.findChild<QComboBox *>("uwr_source");
    auto *pulse = panel.findChild<QComboBox *>("uwr_pulse");
    auto *runs = panel.findChild<QComboBox *>("uwr_runs");
    auto *saveRx = panel.findChild<QPushButton *>("uwr_save_rx");
    const auto box = [&](const char *name) { return panel.findChild<QDoubleSpinBox *>(name); };
    const auto wait = [&] {
        QElapsedTimer t;
        t.start();
        do app.processEvents(QEventLoop::AllEvents, 20);
        while (run->text().contains(QStringLiteral("中止")) && t.elapsed() < 30000);
    };

    // 自動の値
    ReceptionPanel::Settings s = panel.settings();
    check(s.receiver.depth_m == 10 && s.receiver.range_km == 3 && s.low_Hz == 750 && s.high_Hz == 1250 && s.sampleRate_Hz == 48000
              && s.runs == 1,
          "automatic: depth of the source, the longest range, 0.75 to 1.25 times the frequency");
    u.sonarFreq_kHz = 100;
    check(panel.settings().sampleRate_Hz == 384000, "automatic sample rate for 125 kHz");
    u.sonarFreq_kHz = 1;
    u.beamType = "gaussian";
    check(panel.settings().runs == 4, "four frequencies per octave when the amplitude depends on frequency");
    u.surfSpecular = false; u.surfBragg = true; u.beamType = "geometric";
    p.touch();
    check(panel.settings().runs == 4 && autoNote->text().contains(QStringLiteral("海面の粗さ")), "and for a rough surface");
    u.surfSpecular = true;
    p.touch();
    check(panel.settings().runs == 1 && !autoNote->text().contains(QStringLiteral("海面の粗さ")), "but not for a flat one");

    // カーネルが無い
    qputenv("BELLHOPCUDA_HOME", dir.path().toLocal8Bit());
    qputenv("PATH", dir.path().toLocal8Bit());
    panel.start();
    check(status->text().contains("bellhopcxx") && !panel.hasResult(), "a missing kernel is reported");
    qputenv("BELLHOPCUDA_HOME", kernel.toLocal8Bit());

    // 1 点を 1 つの周波数で
    panel.start();
    wait();
    check(panel.hasResult() && panel.summary().paths.size() == 2 && panel.summary().freq_Hz == 1000 && table->rowCount() == 2, "one run");
    // 1/3000 と、その 0.5 倍が 20 ms 後に届く
    const double e = 1.25 / 9.0e6;
    check(std::fabs(panel.summary().first_s - 2.0) < 1e-9 && std::fabs(panel.summary().tlIncoherent_dB + 10 * std::log10(e)) < 1e-6
              && std::fabs(panel.summary().meanExcess_s - 0.004) < 1e-9 && std::fabs(panel.summary().rmsSpread_s - 0.008) < 1e-9,
          "loss and delay spread");
    check(status->text().contains("68.6 dB") && status->text().contains("131.4 dB") && status->text().contains("8.00 ms")
              && status->text().contains(QStringLiteral("入っていません")),
          "and they are shown with the received level");
    check(table->item(1, 0)->text() == "20.000" && table->item(1, 1)->text() == "75.6" && table->item(1, 2)->text() == "-3.50"
              && table->item(1, 3)->text() == "4.50" && table->item(1, 4)->text() == "1" && table->item(0, 5)->text() == "0",
          "the paths are listed");
    check(!saveRx->isEnabled() && panel.output().received.empty(), "no pulse, no received waveform");

    // 送信波形: 計算し直さなくてよい
    pulse->setCurrentIndex(2);
    check(u.rxPulse == 2 && panel.hasResult() && saveRx->isEnabled(), "a pulse needs no new run");
    {
        const std::vector<double> &c = panel.output().compressed;
        const double at = double(std::max_element(c.begin(), c.end()) - c.begin()) / 48000 + panel.output().start_s;
        check(std::fabs(at - 2.0) < 3e-5 && std::fabs(*std::max_element(c.begin(), c.end()) * 3000 - 1) < 0.03, "matched filter peak");
    }
    u.sonarSL_dB = 210;
    p.touch();
    check(status->text().contains("141.4 dB"), "nor does the source level");
    box("uwr_high")->setValue(0.5);
    check(!panel.hasResult() && status->text().contains(QStringLiteral("下限")), "a reversed band is refused");
    box("uwr_high")->setValue(0);
    check(panel.hasResult(), "and recovers");

    // WAV
    QString exported;
    QObject::connect(&panel, &ReceptionPanel::wavExported, [&](const QString &f) { exported = f; });
    const QString wav = dir.filePath("ir.wav");
    check(panel.exportWav(wav, false) && exported == wav && saved->text().contains("ir.wav"), "the impulse response is saved");
    {
        const auto r = acoustics::readWavFile(wav.toStdString());
        check(r.success() && r.value().sampleRateHz == 48000, "and reads back");
        const std::vector<double> &x = r.value().channels[0];
        std::size_t top = 0;
        for (std::size_t i = 0; i < x.size(); ++i)
            if (std::fabs(x[i]) > std::fabs(x[top])) top = i;
        check(std::fabs(std::fabs(x[top]) - 1) < 1e-6, "scaled to a peak of 1");
        // 最初の到達の前には、帯域を絞った尾 3 / 50 Hz = 60 ms だけ
        check(std::fabs(double(top) / 48 - 60) < 0.1 && saved->text().contains(QStringLiteral("60.0")), "the lead before the first arrival");
    }
    check(panel.exportWav(dir.filePath("rx.wav"), true) && saved->text().contains(QStringLiteral("倍です")), "the received waveform is saved");
    check(!panel.exportWav(dir.filePath("none/rx.wav"), true) && saved->text().contains(QStringLiteral("保存できませんでした")),
          "a failure is reported");

    // 設定が変われば結果は捨てる
    box("uwr_depth")->setValue(20);
    check(!panel.hasResult() && status->text().contains(QStringLiteral("設定が変わりました")) && u.rxDepth_m == 20, "a new receiver needs a new run");

    // 複数の周波数。2 本目の振幅は 0.5 f/1 kHz 倍
    runs->setCurrentIndex(runs->findData(3));
    panel.start();
    check(run->text().contains(QStringLiteral("中止")), "the button stops the run");
    wait();
    check(panel.hasResult() && panel.summary().paths.size() == 2 && std::fabs(panel.summary().freq_Hz - std::sqrt(750.0 * 1250)) < 1e-3, "three runs");
    {
        // 帯域の端 (実行した周波数) での応答: 1/r (1 − 0.5 f/1000 e^{−iω 20 ms})
        for (double f : { 750.0, 1250.0 }) {
            std::complex<double> sum(0, 0);
            const std::vector<double> &x = panel.output().impulse;
            for (std::size_t i = 0; i < x.size(); ++i) sum += x[i] * std::polar(1.0, -2 * 3.14159265358979 * f * (panel.output().start_s + double(i) / 48000));
            const std::complex<double> want = std::polar(1.0, -2 * 3.14159265358979 * f * 2.0)
                                              * (1.0 - 0.5 * f / 1000 * std::polar(1.0, -2 * 3.14159265358979 * f * 0.02));
            check(std::abs(sum * 3000.0 - want) < 0.01, "each frequency has the amplitude of its own run");
        }
    }

    // 失敗・到達なし・中止
    box("uwr_depth")->setValue(13);
    panel.start();
    wait();
    check(!panel.hasResult() && status->text().contains("cannot trace"), "the reason given by the kernel is shown");
    box("uwr_depth")->setValue(14);
    panel.start();
    wait();
    check(!panel.hasResult() && status->text().contains(QStringLiteral("届いていません")), "no arrivals");
    box("uwr_depth")->setValue(15);
    panel.start();
    panel.start();
    check(!run->text().contains(QStringLiteral("中止")) && !panel.hasResult(), "a run can be stopped");
    panel.start();
    box("uwr_depth")->setValue(16);
    check(!run->text().contains(QStringLiteral("中止")) && status->text().contains(QStringLiteral("設定が変わりました")),
          "and a change of settings stops it");

    // 直前の計算の到達ファイル: いちばん近い受波器
    const QString arr = dir.filePath("case.arr");
    {
        QFile f(arr);
        f.open(QIODevice::WriteOnly | QIODevice::Text);
        f.write("'2D'\n2000\n1 10\n2 5 25\n2 1000 4000\n1\n1\n1 0 1 0 0 0 0 0\n1\n0.5 0 1 0 0 0 0 0\n1\n0.25 0 1 0 0 0 0 0\n1\n0.125 0 1 -1e-5 0 0 0 0\n");
    }
    u.rxDepth_m = 18;
    panel.setArrivals(arr);
    check(source->currentIndex() == 1 && panel.hasResult() && panel.settings().center_Hz == 2000 && !run->isVisibleTo(&panel), "the last run is used");
    // 18 m → 25 m、3 km → 4 km。吸収 ω·1e-5
    check(std::fabs(panel.summary().paths[0].amplitude - 0.125 * std::exp(-4e-2 * 3.14159265358979)) < 1e-12
              && status->text().contains("25 m") && status->text().contains("4 km") && status->text().contains(QStringLiteral("吸収を含みます")),
          "at the nearest receiver");
    box("uwr_depth")->setValue(6);
    check(std::fabs(panel.summary().paths[0].amplitude - 0.5) < 1e-12, "another receiver is read from the file");
    source->setCurrentIndex(0);
    check(!panel.hasResult() && run->isVisibleTo(&panel), "back to single runs");
    source->setCurrentIndex(1);
    check(panel.hasResult(), "and to the file again");
    panel.setArrivals(dir.filePath("gone.arr"));
    check(!panel.hasResult() && source->currentIndex() == 0, "a run without arrivals clears it");
    panel.setArrivals(arr);
    emit p.loaded();
    check(!panel.hasResult() && panel.arrivals().isEmpty(), "a new project starts empty");

    // 計算中に破棄しても落ちない
    {
        u.rxDepth_m = 15;
        ReceptionPanel other(&p);
        other.start();
    }
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
