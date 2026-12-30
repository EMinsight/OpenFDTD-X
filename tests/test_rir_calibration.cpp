// test_rir_calibration.cpp — 実測 RIR 分析タブの、校正器の録音からの校正。
// 録音 (WAV) → オフセット → 分析の絶対 SPL まで通し、使えない録音では設定が変わらないことを見る。
#include "acoustics/io/WavWriter.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "tabs/RirAnalysisTab.h"
#include "I18n.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
const double kFs = 48000, kPi = 3.14159265358979323846;
std::vector<double> tone(double f, double amplitude)
{
    std::vector<double> x(std::size_t(4 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = amplitude * std::sin(2 * kPi * f * double(i) / kFs);
    return x;
}
QString save(const QTemporaryDir &dir, const char *name, const std::vector<double> &left, const std::vector<double> &right)
{
    acoustics::AudioBuffer b;
    b.sampleRateHz = kFs;
    b.channels = { left, right };
    const QString path = dir.filePath(QString::fromUtf8(name));
    // 日本語の名前は Windows の std::ofstream では開けないので、書いてから付ける
    const QString plain = dir.filePath("plain.wav");
    check(acoustics::writeWavFile(plain.toUtf8().constData(), b, acoustics::WavSampleFormat::Float32).success() && QFile::rename(plain, path), "write");
    return path;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    Project p;
    RirAnalysisTab tab(&p);
    auto *state = tab.findChild<QComboBox *>("rir_calibration"), *freq = tab.findChild<QComboBox *>("rir_cal_freq");
    auto *channel = tab.findChild<QComboBox *>("rir_channel");
    auto *offset = tab.findChild<QDoubleSpinBox *>("rir_calib_offset"), *level = tab.findChild<QDoubleSpinBox *>("rir_cal_level");
    auto *said = tab.findChild<QLabel *>("rir_cal_result");
    const auto keep = [&] { return said->text().endsWith(I18n::tr("rir_cal_keep")); };
    state->setCurrentIndex(2);
    channel->setCurrentIndex(0);
    offset->setValue(12.0);

    // 使えない録音では何も変えない
    const QString quiet = save(dir, "quiet.wav", std::vector<double>(std::size_t(4 * kFs), 0.0), tone(1000, 0.1));
    tab.calibrateFrom(quiet);
    check(state->currentIndex() == 2 && offset->value() == 12.0 && keep() && !said->isHidden(), "silence leaves the settings");
    check(said->text().startsWith(I18n::tr("rir_cal_short")), "and says why");
    tab.calibrateFrom(dir.filePath("none.wav"));
    check(keep() && said->text().contains("none.wav"), "a missing file");
    tab.calibrateFrom(save(dir, "full.wav", tone(1000, 1.0), tone(1000, 0.1)));
    check(state->currentIndex() == 2 && said->text().startsWith(I18n::tr("rir_cal_full")), "full scale");
    const QString low = save(dir, "low.wav", tone(250, 0.1), tone(250, 0.05));
    tab.calibrateFrom(low);
    check(state->currentIndex() == 2 && said->text().contains("1000 Hz") && keep(), "the wrong frequency is selected");

    // 使える録音: 94 dB の音の実効値が −23.01 dBFS → 117.0 dB
    freq->setCurrentIndex(1);
    tab.calibrateFrom(low);
    const double db = 20 * std::log10(0.1 / std::sqrt(2.0));
    check(state->currentIndex() == 0 && std::fabs(offset->value() - (94 - db)) < 0.051, "250 Hz, 94 dB");
    check(p.operaAcoustic().calibrationState == 0 && p.operaAcoustic().calibrationOffsetDb == offset->value(), "the model is updated");
    check(said->text().contains("250.0 Hz") && said->text().contains("-23.01 dBFS") && !said->text().contains('\n'), "what was measured");
    channel->setCurrentIndex(1);
    tab.calibrateFrom(low);
    check(std::fabs(offset->value() - (94 - db + 6.02)) < 0.051, "the right channel is 6 dB lower");
    channel->setCurrentIndex(0);
    freq->setCurrentIndex(0);
    level->setValue(114);
    const QString good = save(dir, "校正.wav", tone(1000, 0.1), tone(1000, 0.1));
    tab.calibrateFrom(good);
    check(std::fabs(offset->value() - (114 - db)) < 0.051 && said->text().contains(QString::fromUtf8("校正.wav")), "1 kHz, 114 dB");

    // 校正した音そのものを分析に掛けると、ピークの音圧は 114 + 3.01 dB
    const std::vector<double> x = tone(1000, 0.1);
    acoustics::RirAnalyzerConfig cfg = QtAcousticAdapter::toAnalyzerConfig(p.operaAcoustic());
    std::vector<double> decay = x;
    for (std::size_t i = 0; i < decay.size(); ++i) decay[i] *= std::exp(-double(i) / (0.1 * kFs));
    decay[12] = 0.1;                                       // 1 kHz の最初の山 (48 標本の 1/4)
    const auto r = QtAcousticAdapter::analyze(decay, kFs, p.operaAcoustic());
    check(r.success() && r.value().absoluteSplDb.valid && std::fabs(r.value().absoluteSplDb.value - 117.01) < 0.06 && cfg.calibrationOffsetDb > 0,
          "the calibrated level reaches the analysis");

    // 疑わしい録音は使うが、知らせる
    std::vector<double> dirty = tone(1030, 0.1);
    const std::vector<double> third = tone(3090, 0.01);
    for (std::size_t i = 0; i < dirty.size(); ++i) dirty[i] += third[i];
    tab.calibrateFrom(save(dir, "dirty.wav", dirty, dirty));
    check(said->text().contains(I18n::tr("rir_cal_far").arg(3.0, 0, 'f', 1)) && said->text().contains(I18n::tr("rir_cal_noisy").arg(10)), "a doubtful recording");
    std::printf("rir_calibration: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
