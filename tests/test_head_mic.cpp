// test_head_mic.cpp — 両耳の可聴化を、ダミーヘッドのマイクで録った音にする設定と書き出し。
#include "I18n.h"
#include "acoustics/core/BandGain.h"
#include "acoustics/core/HeadMicrophone.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "kernel/SpatialRirJob.h"
#include "tabs/AcousticSourceTab.h"
#include "tabs/AuralRender.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

using namespace ofd;
using acoustics::AudioBuffer;

namespace {
const double kPi = 3.14159265358979323846;
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
double rms(const std::vector<double> &x)
{
    double s = 0;
    for (double v : x) s += v * v;
    return std::sqrt(s / double(x.size()));
}
std::complex<double> at(const std::vector<double> &x, double f)
{
    std::complex<double> s;
    for (std::size_t k = 0; k < x.size(); ++k) s += x[k] * std::polar(1.0, -2 * kPi * f / 48000 * double(k));
    return s;
}
QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    Project p;
    AcousticOpts &a = p.acoustic();
    for (int k = 0; k < 3; ++k) {
        p.mesh(k).nodes = { 0.0, k == 2 ? 3.0 : 6.0 };
        p.mesh(k).divs = { 10 };
    }
    AbsorptionRow wall;
    wall.role = AbsorptionRow::Other;
    wall.area = 144;
    wall.enabled = true;
    for (double &x : wall.alpha) x = 1.0;             // 直接音だけにして、式と比べる
    a.absorption = { wall };
    a.ga.scattering = 0.0;
    Probe r;
    r.x = 3; r.y = 3; r.z = 1.5;
    p.probes() = { r };
    a.imageSource.format = int(acoustics::SpatialFormat::Binaural);
    a.imageSource.faceSource = false;                 // 正面は +x
    const auto place = [&](double x, double y) {
        Feed f = p.feeds().isEmpty() ? Feed() : p.feeds()[0];
        f.x = x; f.y = y; f.z = 1.5;
        p.feeds() = { f };
    };

    AudioBuffer tone, click;
    tone.sampleRateHz = click.sampleRateHz = 48000;
    tone.channels.assign(1, std::vector<double>(48000));
    for (int i = 0; i < 48000; ++i)
        tone.channels[0][std::size_t(i)] = 0.01 * std::sin(2 * kPi * i / 48.0) * std::min(1.0, std::min(i, 47999 - i) / 2000.0);
    click.channels.assign(1, std::vector<double>(4000, 0.0));
    click.channels[0][0] = 0.3;
    const QString toneWav = dir.filePath("tone.wav"), clickWav = dir.filePath("click.wav");
    check(acoustics::writeWavFile(toneWav.toStdString(), tone, acoustics::WavSampleFormat::Float32).success()
              && acoustics::writeWavFile(clickWav.toStdString(), click, acoustics::WavSampleFormat::Float32).success(), "input files");

    AudioBuffer got;
    const auto render = [&](const QString &dry, const AcousticOpts::ImageSource::Microphone &mic, const char *name) {
        AuralRenderJob job;
        check(prepareSpatialRir(p, &job.spatial, true) == SpatialRirStatus::Ok, name);
        job.dryPath = dry;
        job.outPath = dir.filePath(QString::fromLatin1(name) + ".wav");
        job.format = acoustics::WavSampleFormat::Float32;
        job.mic = mic;
        const AuralRenderResult out = renderAural(job);
        check(out.ok, qPrintable(QString::fromLatin1(name) + " " + out.error));
        const auto w = QtAcousticAdapter::readWav(job.outPath);
        got = w.success() ? w.value() : AudioBuffer();
        return out;
    };
    typedef AcousticOpts::ImageSource::Microphone Mic;
    Mic off, on, bare;
    on.on = bare.on = true;
    bare.flat = false;
    bare.noise_dBA = 0;

    // ── 耳での音圧: 球の表面の厳密解 (近い点音源)。平均 40 dB (1 m) とみなす ──
    const acoustics::SphericalHead ball;
    for (double d : { 1.0, 0.2 }) {
        place(3, 3 + d);                              // 左の真横
        bare.source_dB = 40;
        const AuralRenderResult q = render(toneWav, bare, "level");
        const double h = std::abs(ball.response(1000, std::sin(ball.earAzimuth_deg * kPi / 180), d)) / d;
        const double want = 40 + 20 * std::log10(h * 0.01 / std::sqrt(2.0) / rms(tone.channels[0]));
        std::printf("%.1f m: %.2f dB at the ear, the formula gives %.2f dB\n", d, q.earPeak_dB, want);
        check(q.microphone && q.sourceLevel_dB == 40 && std::fabs(q.earPeak_dB - want) < 0.1, "the level at the ear");
    }

    // ── 雑音: 有り無しの差が、音源を基準に 16 dB(A) ──
    {
        render(toneWav, bare, "quiet");
        const AudioBuffer quiet = got;
        Mic m = bare;
        m.noise_dBA = 16;
        render(toneWav, m, "noisy");
        AudioBuffer d = got;
        check(d.sampleCount() == quiet.sampleCount() && d.channelCount() == 2, "the noise does not change the length");
        for (std::size_t c = 0; c < 2; ++c) for (std::size_t i = 0; i < d.sampleCount(); ++i) d.channels[c][i] -= quiet.channels[c][i];
        const double level = 40 + acoustics::meanLevel_dB(d, true) - 20 * std::log10(rms(tone.channels[0]));
        std::printf("noise: %.2f dB(A)\n", level);
        check(std::fabs(level - 16) < 0.2, "the noise is at the level asked for");
        const QByteArray first = bytes(dir.filePath("noisy.wav"));
        render(toneWav, m, "noisy");
        check(first == bytes(dir.filePath("noisy.wav")), "the same file every time");
    }

    // ── 平坦化: 両耳に同じ特性が掛かり、左右の差は変わらない ──
    {
        place(4.5, 4);
        render(clickWav, bare, "raw");
        const AudioBuffer raw = got;
        Mic m = bare;
        m.flat = true;
        render(clickWav, m, "flat");
        const auto fir = acoustics::diffuseFieldEqualizer(ball, nullptr, 48000);
        double gain = 0, pair = 0;
        for (double f = 120; f < 15000; f *= 1.3) {
            const std::complex<double> l = at(got.channels[0], f) / at(raw.channels[0], f), q = at(got.channels[1], f) / at(raw.channels[1], f);
            gain = std::max(gain, std::abs(l / at(fir.value(), f) - 1.0));
            pair = std::max(pair, std::abs(l / q - 1.0));
        }
        std::printf("flat: gain off by %.1e, between the ears %.1e\n", gain, pair);
        check(gain < 1e-3 && pair < 1e-3, "both ears get the same filter");
    }

    // ── 切っているとき・両耳でないときは、今までと同じ音 ──
    {
        Mic m = off;
        m.source_dB = 90;
        render(clickWav, off, "off");
        const QByteArray was = bytes(dir.filePath("off.wav"));
        check(!render(clickWav, m, "off").microphone && bytes(dir.filePath("off.wav")) == was, "off: as before");
        a.imageSource.format = int(acoustics::SpatialFormat::Ambisonics1);
        render(clickWav, off, "ambi");
        const QByteArray ambi = bytes(dir.filePath("ambi.wav"));
        check(!render(clickWav, on, "ambi").microphone && bytes(dir.filePath("ambi.wav")) == ambi, "only for two ears");
        a.imageSource.format = int(acoustics::SpatialFormat::Binaural);
    }

    // ── 画面: 耳元の音の設定をまとめて入れて、書き出す ──
    p.operaAcoustic().auralizationDryFile = toneWav;
    const QByteArray before = OfdxIO::serialize(p);
    check(!before.contains("microphone"), "no new key unless it is used");
    AcousticSourceTab tab(&p);
    p.touch();                                        // 画面は、設定の変更を受けて埋まる
    app.processEvents();
    auto *use = tab.findChild<QCheckBox *>("headMic"), *flat = tab.findChild<QCheckBox *>("headMicFlat");
    auto *level = tab.findChild<QDoubleSpinBox *>("headMicLevel"), *noise = tab.findChild<QDoubleSpinBox *>("headMicNoise");
    auto *most = tab.findChild<QDoubleSpinBox *>("headMicMost");
    auto *preset = tab.findChild<QPushButton *>("headMicNear"), *go = tab.findChild<QPushButton *>("auralRender");
    auto *format = tab.findChild<QComboBox *>("auralChannels"), *kind = tab.findChild<QComboBox *>("motionKind");
    auto *said = tab.findChild<QLabel *>("auralStatus");
    check(!use->isChecked() && use->isEnabled() && level->parentWidget()->isHidden() && OfdxIO::serialize(p) == before,
          "off by default; opening the page changes nothing");
    format->setCurrentIndex(int(acoustics::SpatialFormat::Mono));
    app.processEvents();
    check(!use->isEnabled() && use->toolTip() == I18n::tr("hmic_why") && preset->isEnabled(), "not for one channel, with the reason");
    preset->click();
    app.processEvents();
    const AcousticOpts::ImageSource &s = a.imageSource;
    check(format->currentIndex() == int(acoustics::SpatialFormat::Binaural) && kind->currentIndex() == SourceMotion::Swing && use->isChecked() && flat->isChecked()
              && level->value() == 40 && noise->value() == 16 && most->value() == 135 && !level->parentWidget()->isHidden() && s.motion.radius_m == 0.2 && !s.faceSource,
          "one button sets up sound close to the ears");
    tab.findChild<QComboBox *>("auralBits")->setCurrentIndex(2);
    tab.findChild<QLineEdit *>("auralOutput")->setText("asmr.wav");
    const auto run = [&] {
        go->click();
        QElapsedTimer t;
        t.start();
        while (go->text() == I18n::tr("asrc_r_stop") && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20);
        std::printf("%s\n", qPrintable(said->text()));
        return said->text();
    };
    check(run().contains(I18n::tr("hmic_done_noise").arg("16.0")) && !said->text().contains(I18n::tr("hmic_over").arg("135.0")), "it is rendered, with the noise stated");
    level->setValue(130);
    check(run().contains(I18n::tr("hmic_over").arg("135.0")), "too loud for the microphones: reported");
    noise->setValue(0);
    flat->setChecked(false);
    most->setValue(150);
    check(s.microphone.source_dB == 130 && s.microphone.noise_dBA == 0 && !s.microphone.flat && s.microphone.most_dB == 150 && !run().contains("dB(A)"), "every value can be changed");
    {
        Project q;
        QString err;
        const QString file = dir.filePath("mic.ofdx");
        check(OfdxIO::save(file, p, &err) && OfdxIO::load(file, q, &err) && q.acoustic().imageSource == s && OfdxIO::serialize(q) == OfdxIO::serialize(p), "saved and read back");
    }

    // ── 混ぜて鳴らすとき: 基準は、最も大きい音源のレベル ──
    {
        AcousticSourceRow row;
        row.name = "voice";
        row.x_m = 3; row.y_m = 4; row.z_m = 1.5;
        row.signal = toneWav;
        row.level_dB = 52;
        a.sources = { row };
        a.imageSource.motion = SourceMotion();
        a.imageSource.microphone = bare;
        a.imageSource.mixSources = true;
        p.touch();
        app.processEvents();
        check(!level->isEnabled() && !preset->isEnabled() && preset->toolTip() == I18n::tr("hmic_near_mix"), "mixed sources have their own levels");
        const double h = std::abs(ball.response(1000, std::sin(ball.earAzimuth_deg * kPi / 180), 1.0));
        const double want = 52 + 20 * std::log10(h * 0.01 / std::sqrt(2.0) / rms(tone.channels[0]));
        check(run().contains(I18n::tr("hmic_done").arg(QString::number(want, 'f', 1), "52.0")), "the level comes from the list");
    }
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
