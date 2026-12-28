// test_cabin_response_panel.cpp — 車内音響タブの「車室の周波数応答」。
// 表の値と内装のチェックが計算に届くこと、値が acoustics/core/CavityResponse と合うことを見る。
#include "acoustics/core/CavityResponse.h"
#include "acoustics/core/RoomModes.h"
#include "core/Project.h"
#include "acoustics/io/WavWriter.h"
#include "tabs/CabinAcousticsTab.h"
#include "tabs/CabinResponsePanel.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace ofd;
namespace cv = ofd::acoustics::cavity;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    CabinAcousticsTab tab(&p);
    auto *peaks = tab.findChild<QTableWidget *>("cfr_peaks");
    auto *trim = tab.findChild<QTableWidget *>("cfr_trim");
    auto *said = tab.findChild<QLabel *>("cfr_summary");
    auto *length = tab.findChild<QLineEdit *>("cab_dim_l");
    auto *top = tab.findChild<QLineEdit *>("cab_fmax");
    const auto box = [&](const char *name) { return tab.findChild<QCheckBox *>(name); };
    const auto spin = [&](const char *name) { return tab.findChild<QDoubleSpinBox *>(name); };
    const auto num = [&](int r, int c) { return peaks->item(r, c)->text().toDouble(); };
    const double c = acoustics::roommodes::soundSpeed(20.0), pi = 3.14159265358979323846;

    // 表の値から自分で組んだ条件と、いちばん高い山の値が合う
    const double src[3] = { 0.10, 0.70, 0.20 }, ear[3] = { 1.20, 1.05, 0.95 };
    const auto between = [](double f, double lo, double hi, double a, double b) { return a + (b - a) * std::log(f / lo) / std::log(hi / lo); };
    const auto expect = [&](double f, bool roof, bool floor, bool door, bool seat) {
        const double bare = cv::admittance(0.02);      // どの山も 125〜250 Hz にある
        cv::Box b = { { 2.40, 1.45, 1.15 }, { { bare, bare }, { bare, bare }, { bare, bare } } };
        if (door) b.admittance[1][0] = b.admittance[1][1] = cv::admittance(between(f, 125, 250, 0.10, 0.20));
        if (floor) b.admittance[2][0] = cv::admittance(between(f, 125, 250, 0.08, 0.25));
        if (roof) b.admittance[2][1] = cv::admittance(between(f, 125, 250, 0.10, 0.25));
        if (seat) b.admittance[2][0] += cv::admittance(between(f, 125, 250, 0.40, 0.80) / (2.40 * 1.45));
        return 20.0 * std::log10(std::abs(cv::response(b, 2.0 * pi * f / c, src, ear)));
    };
    const double first = num(0, 0), high = num(0, 1);
    // 表の周波数は 0.1 Hz に丸めてある。20 Hz からの刻みに戻す
    const auto exact = [](double f) { return 20.0 + 0.375 * std::round((f - 20.0) / 0.375); };
    check(peaks->rowCount() >= 3 && first > 125 && first < 250 && high >= num(1, 1), "peaks from the highest");
    check(std::fabs(high - expect(exact(first), true, true, true, true)) < 0.06, "the level is that of the box with the trim");
    check(std::fabs(num(0, 2) - (expect(exact(first), false, false, false, false) - high)) < 0.12, "compared with bare walls");
    check(said->text().contains(I18n::tr("cfr_no_boom")), "no booming peak in a short cabin");
    // 内装のチェック 1 つずつ
    const struct { const char *name; bool roof, floor, door, seat; } one[4] = {
        { "cab_abs_roof", false, true, true, true }, { "cab_abs_carpet", true, false, true, true },
        { "cab_abs_door", true, true, false, true }, { "cab_abs_seat", true, true, true, false } };
    for (const auto &q : one) {
        box(q.name)->setChecked(false);
        check(std::fabs(num(0, 1) - high) > 0.05 && std::fabs(num(0, 1) - expect(exact(num(0, 0)), q.roof, q.floor, q.door, q.seat)) < 0.06, q.name);
        box(q.name)->setChecked(true);
    }
    for (const auto &q : one) box(q.name)->setChecked(false);
    check(num(0, 2) == 0.0 && num(0, 1) > high + 5, "without any trim both are the same");
    const double hard = num(0, 1);
    spin("cfr_bare")->setValue(0.10);
    check(num(0, 1) < hard - 3, "the bare walls absorb");
    spin("cfr_bare")->setValue(0.02);
    for (const auto &q : one) box(q.name)->setChecked(true);
    check(num(0, 1) == high, "back to the start");

    // 入力の誤りと、直したあと
    trim->item(0, 2)->setText("1.2");
    check(peaks->rowCount() == 0 && said->text() == I18n::tr("cfr_numbers"), "a coefficient above 1");
    trim->item(0, 2)->setText("abc");
    check(said->text() == I18n::tr("cfr_numbers"), "not a number");
    trim->item(0, 2)->setText("0.10");
    trim->item(3, 2)->setText("1.5");
    check(peaks->rowCount() > 0 && num(0, 1) < high, "an area may exceed 1");
    trim->item(3, 2)->setText("0.40");
    spin("cfr_ear0")->setValue(2.5);
    check(peaks->rowCount() == 0 && said->text() == I18n::tr("cfr_place"), "the ear is outside");
    spin("cfr_ear0")->setValue(0.2);
    spin("cfr_ear1")->setValue(0.7);
    spin("cfr_ear2")->setValue(0.3);
    check(said->text() == I18n::tr("cfr_place"), "too close to the source");
    spin("cfr_ear0")->setValue(1.2);
    spin("cfr_ear1")->setValue(1.05);
    spin("cfr_ear2")->setValue(0.95);
    length->setText("0");
    check(said->text() == I18n::tr("cfr_bad"), "a size of zero");
    // 長い車室: 最低次のモード 57 Hz がこもり音の帯域に来る
    length->setText("3.0");
    check(said->text().contains(I18n::tr("cfr_boom").section("%2", 1)) && said->text().contains("57 Hz"), "a booming peak");
    length->setText("2.40");
    top->setText("120");
    check(peaks->rowCount() >= 1 && num(0, 0) <= 120, "the upper frequency is respected");
    top->setText("200");

    // 天井の板: 入れると山が変わり、値は計算と合い、外すと元に戻る
    const double still = num(0, 1);
    auto *on = tab.findChild<QCheckBox *>("cfr_panel");
    QElapsedTimer clock;
    clock.start();
    on->setChecked(true);
    std::printf("  with the panel: %.2f s, peak %.1f Hz %.1f dB (fixed %.1f dB)\n", 1e-3 * double(clock.elapsed()), num(0, 0), num(0, 1), still);
    CabinSetup q;
    q.room.size_m[0] = 2.40; q.room.size_m[1] = 1.45; q.room.size_m[2] = 1.15;
    q.room.c_mps = c;
    q.bare = 0.02;
    const double absorb[4][4] = { { .05, .10, .25, .50 }, { .03, .08, .25, .45 }, { .05, .10, .20, .30 }, { .2, .4, .8, 1.2 } };
    for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k) q.value[r][k] = absorb[r][k];
    for (int d = 0; d < 3; ++d) { q.source[d] = src[d]; q.ear[d] = ear[d]; }
    q.panelOn = true;
    q.panelModes_Hz = 400;
    q.panel.from_m[0] = 0.60; q.panel.from_m[1] = 0.50;
    q.panel.size_m[0] = 1.20; q.panel.size_m[1] = 0.45;
    q.panel.mass_kg_m2 = 6.28; q.panel.stiffness_Nm = 9.6586; q.panel.loss = 0.02;
    const double level = 20 * std::log10(std::abs(q.response(exact(num(0, 0)), true)));
    check(std::fabs(num(0, 1) - level) < 0.06, "the level with a steel panel");
    q.panelModes_Hz = 800;
    check(std::fabs(20 * std::log10(std::abs(q.response(exact(num(0, 0)), true))) - level) < 0.1, "enough panel modes");
    check(said->text().contains(I18n::tr("cfr_p_first").arg(11.0, 0, 'f', 1)), "the lowest panel mode");
    tab.findChild<QComboBox *>("cfr_p_metal")->setCurrentIndex(1);
    check(std::fabs(num(0, 1) - level) > 0.1, "aluminium is lighter, so the peak changes");
    tab.findChild<QComboBox *>("cfr_p_metal")->setCurrentIndex(0);
    spin("cfr_p_y")->setValue(1.5);
    check(said->text() == I18n::tr("cfr_p_big"), "wider than the cabin");
    spin("cfr_p_y")->setValue(1.4);
    check(said->text() == I18n::tr("cfr_p_many"), "too many modes");
    spin("cfr_p_y")->setValue(0.45);
    on->setChecked(false);
    check(num(0, 1) == still, "the panel off is as before");

    // 聞こえ方の書き出し: 143 Hz の音の大きさの変化が、応答の比になる
    CabinSetup s;
    s.room.size_m[0] = 2.40; s.room.size_m[1] = 1.45; s.room.size_m[2] = 1.15;
    s.room.c_mps = c;
    s.bare = 0.02;
    const double v[4][4] = { { .05, .10, .25, .50 }, { .03, .08, .25, .45 }, { .05, .10, .20, .30 }, { .2, .4, .8, 1.2 } };
    for (int r = 0; r < 4; ++r) for (int q = 0; q < 4; ++q) s.value[r][q] = v[r][q];
    for (int d = 0; d < 3; ++d) { s.source[d] = src[d]; s.ear[d] = ear[d]; }
    acoustics::AudioBuffer tone;
    tone.sampleRateHz = 44100;
    tone.channels.emplace_back(std::size_t(8 * 44100));
    for (std::size_t i = 0; i < tone.channels[0].size(); ++i) tone.channels[0][i] = 0.1 * std::sin(2 * pi * 143 * double(i) / 44100);
    const CabinAudio a = renderCabin(s, tone);
    check(a.problem == CabinAudio::None && std::fabs(a.second_s - 10.0) < 1e-3 && a.audio.sampleRateHz == 48000 && std::fabs(a.audio.durationSeconds() - 19.0) < 1e-3, "without, a pause, with");
    const auto amp = [&](double from) {               // 定常になった 2 秒ぶんの 143 Hz
        std::complex<double> z(0, 0);
        const std::size_t n0 = std::size_t(from * 48000), n = 96000;
        for (std::size_t i = 0; i < n; ++i) z += a.audio.channels[0][n0 + i] * std::polar(1.0, -2 * pi * 143 * double(i) / 48000);
        return std::abs(z) * 2 / double(n);
    };
    const double want = std::abs(s.response(143, true)) / std::abs(s.response(143, false));
    check(std::fabs(amp(10.0 + 5.5) / amp(5.5) / want - 1) < 0.01, "the ratio of the two levels is that of the responses");
    double peak = 0;
    for (double q : a.audio.channels[0]) peak = std::max(peak, std::fabs(q));
    check(std::fabs(20 * std::log10(peak) + 1) < 1e-6, "the peak is at -1 dBFS");
    check(std::fabs(20 * std::log10(a.rms[0] / (0.1 / std::sqrt(2.0) * std::abs(s.response(143, false))))) < 1.5, "the scale is that of the response");
    s.bare = 0;
    s.room.roof = false;
    check(renderCabin(s, tone).problem == CabinAudio::Rings, "a cabin that does not decay");
    s.bare = 0.02;
    acoustics::AudioBuffer none = tone;
    std::fill(none.channels[0].begin(), none.channels[0].end(), 0.0);
    check(renderCabin(s, none).problem == CabinAudio::Silent && renderCabin(s, acoustics::AudioBuffer()).problem == CabinAudio::Input, "no sound");

    // 画面から、裏で書き出す
    auto *panel = tab.findChild<CabinResponsePanel *>();
    auto *status = tab.findChild<QLabel *>("cfr_a_status");
    auto *btn = tab.findChild<QPushButton *>("cfr_a_btn");
    const auto wait = [&] { QElapsedTimer t; t.start(); while (!btn->isEnabled() && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20); };
    QTemporaryDir dir;
    const QString in = dir.filePath("in.wav"), out = dir.filePath("out.wav");
    tone.channels[0].resize(44100);
    acoustics::writeWavFile(in.toStdString(), tone, acoustics::WavSampleFormat::Float32);
    panel->render(in, out);
    check(!btn->isEnabled(), "runs in the background");
    wait();
    check(QFileInfo(out).size() > 48000 * 3 * 4 && status->text().contains("out.wav"), "the WAV is written");
    panel->render(dir.filePath("missing.wav"), out);
    wait();
    check(status->text() == I18n::tr("cfr_a_read"), "a missing source");
    std::printf("cabin_response_panel: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
