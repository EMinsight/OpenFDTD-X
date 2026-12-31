// test_received_sound.cpp — 壁や囲いを通った音の可聴化 (acoustics/core/BandGain・tabs/ReceivedSoundPanel)
#include "I18n.h"
#include "acoustics/core/BandGain.h"
#include "acoustics/core/RoomTail.h"
#include "acoustics/core/SoundInsulation.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "tabs/AcousticTab.h"
#include "tabs/ReceivedSoundPanel.h"
#include "tabs/SoundproofTab.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace ofd;
using acoustics::AudioBuffer;
namespace ins = ofd::acoustics;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
const double kPi = 3.14159265358979323846;

AudioBuffer tone(const std::vector<double> &hz, double amp, int channels = 1, double fs = 48000, int n = 48000)
{
    AudioBuffer b;
    b.sampleRateHz = fs;
    b.channels.assign(std::size_t(channels), std::vector<double>(std::size_t(n), 0.0));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < n; ++i)
            for (double f : hz) b.channels[std::size_t(c)][std::size_t(i)] += amp / (c + 1) * std::sin(2 * kPi * f * i / fs);
    return b;
}
// 端を除いた区間での、周波数 f の正弦の成分 (同相と直交)
void part(const std::vector<double> &x, double f, double fs, double *in, double *quad)
{
    *in = *quad = 0;
    const int from = 12000, to = 36000;                 // 24000 サンプル = 0.5 秒。2 Hz の倍数なら直交する
    for (int i = from; i < to; ++i) {
        *in += x[std::size_t(i)] * std::sin(2 * kPi * f * i / fs) * 2 / (to - from);
        *quad += x[std::size_t(i)] * std::cos(2 * kPi * f * i / fs) * 2 / (to - from);
    }
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    using acoustics::applyBandGain;

    // ── 帯域ごとの増減 ──
    const std::vector<double> hz = { 100, 1000, 10000 }, g = { -10, -40, -60 };
    check(near(ins::bandGainAt(hz, g, 50), -10, 1e-12) && near(ins::bandGainAt(hz, g, 100), -10, 1e-12)
              && near(ins::bandGainAt(hz, g, std::sqrt(100.0 * 1000)), -25, 1e-9) && near(ins::bandGainAt(hz, g, 1000), -40, 1e-12)
              && near(ins::bandGainAt(hz, g, 20000), -60, 1e-12), "straight lines over log frequency, flat outside the bands");
    {
        const AudioBuffer x = tone({ 60, 316, 1000, 3162, 14000 }, 0.1, 2);
        const auto y = applyBandGain(x, hz, g);
        double worst = 0, turn = 0;
        for (double f : { 60.0, 316.0, 1000.0, 3162.0, 14000.0 })
            for (std::size_t c = 0; c < 2; ++c) {
                double a, b;
                part(y.value().channels[c], f, 48000, &a, &b);
                const double amp = 0.1 / double(c + 1);
                worst = std::max(worst, std::fabs(20 * std::log10(a / amp) - ins::bandGainAt(hz, g, f)));
                turn = std::max(turn, std::fabs(b / a));
            }
        std::printf("tones: %.4f dB, phase %.1e\n", worst, turn);
        check(y.success() && y.value().channelCount() == 2 && y.value().sampleCount() == x.sampleCount() && worst < 0.05 && turn < 2e-3,
              "each tone of each channel falls by its own amount, without a shift in time");
        check(near(ins::meanLevel_dB(tone({ 1000 }, 1.0), false), -3.0103, 1e-3), "the level of a sine");
        // A 特性 (IEC 61672-1 の表): 100 Hz で -19.1 dB、1 kHz で 0 dB。1 秒の音なので端の影響は小さい
        check(near(ins::meanLevel_dB(tone({ 100 }, 1.0), true) - ins::meanLevel_dB(tone({ 1000 }, 1.0), true), -19.1, 0.1), "the A-weighted level");
        const auto same = applyBandGain(x, { 1000 }, { 0 });
        double d = 0;
        for (std::size_t i = 0; i < x.sampleCount(); ++i) d = std::max(d, std::fabs(same.value().channels[0][i] - x.channels[0][i]));
        check(d < 1e-12, "0 dB changes nothing");
        check(!applyBandGain(x, {}, {}).success() && !applyBandGain(x, { 100, 100 }, { 0, 0 }).success() && !applyBandGain(x, { 100 }, { 0, 1 }).success()
                  && !applyBandGain(x, { 100 }, { std::nan("") }).success() && !applyBandGain(AudioBuffer(), { 100 }, { 0 }).success(),
              "bad bands and an empty sound are refused");
    }

    // ── 部屋の響きと暗騒音 ──
    {
        AudioBuffer x;
        x.sampleRateHz = 48000;
        x.channels = { std::vector<double>(100, 0.0), std::vector<double>(100, 0.0) };
        x.channels[0][0] = 0.6;
        x.channels[1][0] = 0.8;
        const auto y = ins::addRoomTail(x, 1.5);
        const auto sum = [](const std::vector<double> &v, std::size_t from, std::size_t to) {
            double e = 0;
            for (std::size_t i = from; i < to && i < v.size(); ++i) e += v[i] * v[i];
            return e;
        };
        const std::vector<double> &l = y.value().channels[0], &r = y.value().channels[1];
        // 1.5 秒で 60 dB: 0.6 秒離れた 0.2 秒ずつの区間は 24 dB 違う
        const double fall = 10 * std::log10(sum(l, 4800, 14400) / sum(l, 33600, 43200));
        double cross = 0;
        for (std::size_t i = 0; i < l.size(); ++i) cross += l[i] * r[i];
        const double el = sum(l, 0, l.size()), er = sum(r, 0, r.size());
        std::printf("tail: %.2f dB in 0.6 s, energy %.6f, correlation %.3f\n", fall, el + er, cross / std::sqrt(el * er));
        check(near(fall, 24, 0.3) && l.size() == 100 + 72000, "a tail of 1.5 s falls 60 dB in 1.5 s");
        check(near(el + er, 1.0, 1e-9) && near(er / el, 16.0 / 9, 1e-6), "the energy stays, in each channel");
        check(std::fabs(cross) / std::sqrt(el * er) < 0.02 && ins::addRoomTail(x, 1.5).value().channels == y.value().channels, "the channels differ; the same input gives the same sound");
        check(!ins::addRoomTail(x, 0).success() && !ins::addRoomTail(x, 21).success() && !ins::addRoomTail(x, std::nan("")).success()
                  && !ins::addRoomTail(AudioBuffer(), 1).success(), "times that cannot be used are refused");
        // ピンクノイズ: どのオクターブも同じ強さ
        const auto hiss = ins::pinkNoise(48000, 480000, 1);
        const auto octave = [&](double f) {
            return ins::meanLevel_dB(applyBandGain(hiss.value(), { f, f * 1.0001, f * 2, f * 2.0002 }, { -120, 0, 0, -120 }).value(), false);
        };
        const double low = octave(125), mid = octave(1000), high = octave(8000);
        std::printf("pink: %.2f / %.2f / %.2f dB\n", low, mid, high);
        check(near(low, mid, 0.4) && near(high, mid, 0.2), "the noise has the same strength in every octave");
    }

    // ── 画面 ──
    Project p;
    SoundproofTab tab(&p);
    auto *panel = tab.findChild<ReceivedSoundPanel *>();
    auto *in = tab.findChild<QLineEdit *>("rcs_in");
    auto *out = tab.findChild<QLineEdit *>("rcs_out");
    auto *run = tab.findChild<QPushButton *>("rcs_run");
    auto *playOut = tab.findChild<QPushButton *>("rcs_play_out");
    auto *said = tab.findChild<QLabel *>("rcs_status");
    auto *gain = tab.findChild<QDoubleSpinBox *>("rcs_gain");
    auto *pages = tab.findChild<QStackedWidget *>();
    const auto render = [&] {
        run->click();
        QElapsedTimer t;
        t.start();
        while (panel->running() && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20);
    };
    render();
    check(said->text() == I18n::tr("rcs_e_in") && !playOut->isEnabled(), "a sound is needed first");
    const QString wav = dir.filePath("in.wav");
    AudioBuffer soft = tone({ 500 }, 0.5);              // 急に始まる音は低い成分を持ち、壁を通りやすい。なめらかに始めて終える
    for (int i = 0; i < 9600; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kPi * i / 9600);
        soft.channels[0][std::size_t(i)] *= w;
        soft.channels[0][std::size_t(47999 - i)] *= w;
    }
    check(QtAcousticAdapter::writeWav(wav, soft).success(), "a WAV for the test");
    in->setText(wav);
    render();
    check(said->text() == I18n::tr("rcs_e_out"), "and a name");
    out->setText("in.wav");
    render();
    check(said->text() == I18n::tr("rcs_e_same"), "the original is not overwritten");
    out->setText("out.wav");
    render();
    std::printf("%s\n", qPrintable(said->text()));

    // 既定の壁 (石膏ボード 2 枚ずつの二重壁) は、ソルバーの式で別に計算する
    const auto measured = [&](const QString &file, double f) {
        const auto r = QtAcousticAdapter::readWav(file);
        double a = 0, b = 0;
        if (r.success()) part(r.value().channels[0], f, 48000, &a, &b);
        return 20 * std::log10(0.5 / a);
    };
    const double first = measured(dir.filePath("out.wav"), 500);
    check(playOut->isEnabled() && said->text().contains(I18n::tr("sp_drop_dnt")) && said->text().contains(QString::number(first, 'f', 1)),
          "the received sound is written and the drop is on the screen");
    // 壁の面積を半分にすると、入る音は 3 dB 減る
    QLineEdit *area = nullptr;
    for (QLineEdit *e : pages->widget(0)->findChildren<QLineEdit *>()) if (e->text() == "12.15") area = e;
    area->setText("6.075");
    render();
    check(near(measured(dir.filePath("out.wav"), 500) - first, 10 * std::log10(2.0), 0.01), "half the wall area, 3 dB less; our own file may be written again");
    area->setText("");
    render();
    check(said->text() == I18n::tr("rcs_e_drop"), "without the wall area there is no level difference");
    area->setText("12.15");
    gain->setValue(20);
    render();
    check(near(measured(dir.filePath("out.wav"), 500) - first, -20, 0.01) && said->text().contains(I18n::tr("rcs_done_gain").arg(20))
              && said->text().contains(QString::number(first, 'f', 1)), "the amplification is applied and does not change the drop reported");
    gain->setValue(80);
    render();
    check(said->text().contains(QString::fromUtf8("⚠")) || first > 80 - 6, "clipping is reported");
    gain->setValue(0);

    // ── 受音室の響きと暗騒音 ──
    {
        auto *room = tab.findChild<QDoubleSpinBox *>("rcs_room"), *noise = tab.findChild<QDoubleSpinBox *>("rcs_noise");
        const auto sound = [&] {
            render();
            const auto w = QtAcousticAdapter::readWav(dir.filePath("out.wav"));
            return w.success() ? w.value() : AudioBuffer();
        };
        const auto energy = [](const AudioBuffer &b) { return ins::meanLevel_dB(b, false) + 10 * std::log10(double(b.sampleCount())); };
        const AudioBuffer dry = sound();
        check(room->value() == 0 && noise->value() == 0 && said->text().contains(I18n::tr("rcs_no_room") + I18n::tr("rcs_and") + I18n::tr("rcs_no_flank")
                  + I18n::tr("rcs_and") + I18n::tr("rcs_no_noise")), "neither by default, and the screen says so");
        room->setValue(2);
        const AudioBuffer wet = sound();
        std::printf("%s\n", qPrintable(said->text()));
        // DnT は残響 0.5 秒の値。2 秒なら 10 log 4 = 6.0 dB 大きく聞こえる
        check(wet.sampleCount() > dry.sampleCount() + 95999 && near(energy(wet) - energy(dry), 10 * std::log10(4.0), 0.01)
                  && said->text().contains(I18n::tr("rcs_done_louder").arg(0.5).arg(2).arg("6.0")) && said->text().contains(QString::number(first - 10 * std::log10(4.0), 'f', 1)),
              "two seconds: a longer sound, 6 dB louder than in the 0.5 s room");
        room->setValue(0);
        noise->setValue(30);
        AudioBuffer busy = sound();
        const double drop = ins::meanLevel_dB(soft, true) - ins::meanLevel_dB(dry, true);
        check(said->text().contains(I18n::tr("rcs_under").arg(QString::number(drop - 30, 'f', 1))) && !said->text().contains(I18n::tr("rcs_no_noise") + "。"),
              "the screen tells how far below the background it is");
        for (std::size_t i = 0; i < busy.sampleCount(); ++i) busy.channels[0][i] -= dry.channels[0][i];
        check(near(ins::meanLevel_dB(soft, true) - ins::meanLevel_dB(busy, true), 30, 0.05), "the noise is 30 dB(A) below the original");
        noise->setValue(100);
        render();
        check(said->text().contains(I18n::tr("rcs_over").arg(QString::number(100 - drop, 'f', 1))), "or how far above");
        noise->setValue(0);
        check(sound().channels == dry.channels, "without them, the sound is as before");
        // 囲いの挿入損失は、部屋の響きに依らない
        pages->setCurrentIndex(5);
        const double plain = energy(sound());
        room->setValue(2);
        check(near(energy(sound()), plain, 0.01) && !said->text().contains(I18n::tr("rcs_done_louder").section("%1", 0, 0)), "the enclosure lowers the sound as much in any room");
        room->setValue(0);
        pages->setCurrentIndex(0);
    }

    // ── 囲い: 鋼板 1.6 mm (制振)、1.5 x 1.5 x 1.2 m、開口 2 x 0.04 m²、内部 α = 0.5 ──
    pages->setCurrentIndex(5);
    render();
    ins::insulation::Layer steel;
    steel.thicknessM = 0.0016;
    steel.densityKgM3 = 7850;
    steel.youngsPa = 210e9;
    steel.poisson = 0.3;
    steel.lossFactor = 0.05;
    const auto tl = ins::insulation::transmissionLoss({ steel }, false);
    const double il = ins::insulation::enclosureInsertionLoss(tl.R[10], 11.7 - 0.08, 0.08, 0.5);      // 10 番目 = 500 Hz
    check(near(measured(dir.filePath("out.wav"), 500), il, 0.05) && said->text().contains(I18n::tr("sp_drop_il")), "the enclosure lowers the sound by its insertion loss");
    // ── ダクト (角形 400 x 250 mm、12 m、内貼り α、エルボ 3、消音器 15 dB) と会話 ──
    pages->setCurrentIndex(4);
    render();
    {
        double alpha = 0;                                   // 内貼りの吸音率は、画面の表の 500 Hz の行から
        for (QTableWidget *t : pages->widget(4)->findChildren<QTableWidget *>())
            for (int r = 0; r < t->rowCount(); ++r) if (t->item(r, 0) && t->item(r, 0)->text() == "500") alpha = t->item(r, 2)->text().toDouble();
        const double att = std::min(40.0, ins::insulation::linedDuctAttenuation(alpha, 1.3, 0.1) * 12)
                         + 3 * ins::insulation::elbowAttenuation(500, 0.4, true) + ins::insulation::endReflectionLoss(500, 0.1, true) + 15;
        std::printf("duct %.2f dB (%.2f)\n", measured(dir.filePath("out.wav"), 500), att);
        check(alpha > 0 && near(measured(dir.filePath("out.wav"), 500), att, 0.1) && said->text().contains(I18n::tr("sp_drop_duct")), "the duct lowers the sound by its attenuation");
    }
    pages->setCurrentIndex(7);
    render();
    check(near(measured(dir.filePath("out.wav"), 500), 20 * std::log10(5.0), 0.01) && said->text().contains(I18n::tr("sp_drop_open")), "the open office: 5 m against 1 m");
    tab.findChild<QComboBox *>("speechScenario")->setCurrentIndex(1);
    render();
    {
        // 壁の画面の下がり方との差は、2 つの部屋だけで決まる (受聴室 0.6 秒、話者の部屋 0.5 秒)
        const double rooms = measured(dir.filePath("out.wav"), 500) - first;
        const QString size = I18n::tr("sp_src_room_def");
        std::printf("rooms %.2f dB (%s)\n", rooms, qPrintable(size));
        const double absorption = 16 * kPi * std::pow(10.0, (rooms + 10 * std::log10(0.6 / 0.5)) / 10);
        check(near(absorption, 0.161 * (6.0 * 4.5 * 2.7) / 0.5, 0.2), "speech behind the wall is lower by the talker's room too");
    }
    tab.findChild<QComboBox *>("speechScenario")->setCurrentIndex(0);
    pages->setCurrentIndex(1);
    render();
    check(said->text() == I18n::tr("rcs_e_drop"), "a page without a curve is refused");
    pages->setCurrentIndex(0);

    // ── ほかのファイル ──
    QFile other(dir.filePath("mine.wav"));
    check(other.open(QIODevice::WriteOnly) && other.write("keep") == 4, "another file");
    other.close();
    out->setText("mine.wav");
    render();
    check(said->text() == I18n::tr("rcs_e_exists").arg(other.fileName()) && other.size() == 4, "is not overwritten");
    panel->allowOverwrite(other.fileName());
    render();
    check(QtAcousticAdapter::readWav(other.fileName()).success(), "unless it was picked in the save dialog");
    out->setText("new.wav");
    QtAcousticAdapter::writeWav(dir.filePath("zero.wav"), tone({}, 0));
    in->setText(dir.filePath("zero.wav"));
    render();
    check(said->text() == I18n::tr("rcs_e_fail").arg(I18n::tr("rcs_e_silent")) && !QFile::exists(dir.filePath("new.wav")), "silence is reported, nothing is written");
    in->setText(dir.filePath("none.wav"));
    render();
    check(said->text() == I18n::tr("rcs_nofile").arg(dir.filePath("none.wav")), "a missing WAV is reported");

    // ── 音響タブの再生 ──
    AcousticTab room(&p);
    auto *note = room.findChild<QLabel *>("ac2_play_note");
    p.operaAcoustic().auralizationOutputFile = dir.filePath("none.wav");
    room.findChild<QPushButton *>("ac2_play")->click();
    check(note->text() == I18n::tr("ac2_play_none"), "nothing to play before the convolution");
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
