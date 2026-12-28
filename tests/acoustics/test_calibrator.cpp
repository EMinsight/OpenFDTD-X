// test_calibrator.cpp — 校正器の録音からのオフセット。期待値は、作った正弦波の振幅から決まる厳密な値。
#include "acoustics/core/CalibratorTone.h"
#include "test_common.h"

#include <algorithm>

using namespace ofd::acoustics;
using calibrator::Problem;

namespace {
const double kPi = 3.14159265358979323846;

std::vector<double> tone(double fs, double seconds, double f, double amplitude, double phase = 0.3)
{
    std::vector<double> x(std::size_t(fs * seconds));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = amplitude * std::sin(2 * kPi * f * double(i) / fs + phase);
    return x;
}
void addNoise(std::vector<double> &x, double amplitude, unsigned seed)
{
    for (double &v : x) v += amplitude * testutil::lcgUniform(seed);
}
double rmsDb(double amplitude) { return 20 * std::log10(amplitude / std::sqrt(2.0)); }

void exact()
{
    // 標本化周波数・校正器の周波数・ずれ・大きさをばらばらに
    const double cases[][4] = { { 48000, 1000, 1000, 0.1 }, { 44100, 1000, 1013.7, 0.03 }, { 96000, 250, 251.2, 0.5 },
                                { 16000, 1000, 972.0, 1e-3 }, { 192000, 1000, 1038.0, 0.9 }, { 44100, 250, 249.99, 0.2 },
                                { 22050, 1000, 1000, 0.1 } };      // 窓の送りが半端な標本化周波数
    for (const auto &c : cases) {
        const auto r = calibrator::measure(tone(c[0], 3.0, c[2], c[3]), c[0], 94.0, c[1]);
        CHECK(r.problem == Problem::None);
        CHECK_NEAR(r.levelDbfs, rmsDb(c[3]), 1e-4);
        CHECK_NEAR(r.offsetDb, 94.0 - rmsDb(c[3]), 1e-4);
        CHECK_NEAR(r.frequency_Hz, c[2], 1e-4 * c[2]);
        CHECK(r.spreadDb < 1e-3 && r.residualDb < -60);
    }
    const auto a = calibrator::measure(tone(48000, 3, 1000, 0.1), 48000, 94, 1000), b = calibrator::measure(tone(48000, 3, 1000, 0.1), 48000, 114, 1000);
    CHECK_NEAR(b.offsetDb - a.offsetDb, 20.0, 1e-12);
}

// 取り付けの物音 → 音 → 取り外し → 雑音。音の区間だけを使う
void around()
{
    const double fs = 48000;
    std::vector<double> x(std::size_t(4 * fs), 0.0);
    addNoise(x, 0.01, 7);
    for (std::size_t i = std::size_t(2.0 * fs); i < std::size_t(2.3 * fs); ++i) x[i] += 0.95 * std::sin(0.01 * double(i));
    std::vector<double> t = tone(fs, 5.0, 1002.0, 0.08);
    const std::size_t ramp = std::size_t(0.2 * fs);
    for (std::size_t i = 0; i < ramp; ++i) {
        t[i] *= double(i) / double(ramp);
        t[t.size() - 1 - i] *= double(i) / double(ramp);
    }
    x.insert(x.end(), t.begin(), t.end());
    std::vector<double> after(std::size_t(6 * fs), 0.0);
    addNoise(after, 0.02, 9);
    x.insert(x.end(), after.begin(), after.end());
    const auto r = calibrator::measure(x, fs, 94, 1000);
    CHECK(r.problem == Problem::None);
    CHECK(r.from_s > 4.15 && r.from_s < 4.4 && r.to_s > 8.6 && r.to_s < 8.85);
    CHECK_NEAR(r.levelDbfs, rmsDb(0.08), 0.01);
    CHECK_NEAR(r.frequency_Hz, 1002.0, 0.05);

    // 途中で 1 dB 変わったら、長いほうの区間
    std::vector<double> step = tone(fs, 2.0, 1000, 0.1), second = tone(fs, 4.0, 1000, 0.1 * std::pow(10.0, 1.0 / 20));
    step.insert(step.end(), second.begin(), second.end());
    const auto s = calibrator::measure(step, fs, 94, 1000);
    CHECK_NEAR(s.levelDbfs, rmsDb(0.1) + 1.0, 1e-3);
    CHECK(s.from_s > 1.99);

    // 順が逆: 長いほうの終わりに、次の大きさを混ぜない
    step = tone(fs, 4.0, 1000, 0.1);
    second = tone(fs, 2.0, 1000, 0.1 * std::pow(10.0, 0.9 / 20));     // 境目の窓は 0.5 dB の幅に入る
    step.insert(step.end(), second.begin(), second.end());
    const auto e = calibrator::measure(step, fs, 94, 1000);
    CHECK(e.to_s < 4.001 && e.to_s > 3.9);
    CHECK_NEAR(e.levelDbfs, rmsDb(0.1), 1e-4);
    // 大きい音 → 無音 (全部 0) → 小さい音
    step = tone(fs, 2.0, 1000, 0.5);
    step.resize(step.size() + std::size_t(fs), 0.0);
    second = tone(fs, 4.0, 1000, 0.05);
    step.insert(step.end(), second.begin(), second.end());
    const auto g = calibrator::measure(step, fs, 94, 1000);
    CHECK_NEAR(g.levelDbfs, rmsDb(0.05), 1e-4);
    CHECK(g.from_s > 2.99 && g.from_s < 3.06 && g.to_s > 6.9);

    // ゆっくり 0.4 dB 変わる音: ばらつきとして報告し、雑音とは数えない
    std::vector<double> drift = tone(fs, 10.0, 1000, 0.1);
    for (std::size_t i = 0; i < drift.size(); ++i) drift[i] *= std::pow(10.0, 0.02 * double(i) / double(drift.size()));
    const auto d = calibrator::measure(drift, fs, 94, 1000);
    CHECK_NEAR(d.spreadDb, 0.4, 0.01);
    CHECK_NEAR(d.levelDbfs, rmsDb(0.1) + 0.2, 0.01);
    CHECK(d.residualDb < -40);
    for (std::size_t i = 0; i < drift.size(); ++i)      // 中ほどだけ大きい
        drift[i] = 0.1 * std::pow(10.0, 0.02 * std::sin(kPi * double(i) / double(drift.size()))) * std::sin(2 * kPi * 1000 * double(i) / fs);
    CHECK(calibrator::measure(drift, fs, 94, 1000).residualDb < -30);
}

// 雑音・ひずみ・直流は音の大きさに足さず、比だけを報告する
void residual()
{
    const double fs = 48000;
    std::vector<double> x = tone(fs, 5, 1000, 0.1);
    const std::vector<double> third = tone(fs, 5, 3000, 0.1 * 0.05);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] += third[i] + 0.2;
    auto r = calibrator::measure(x, fs, 94, 1000);
    CHECK(r.problem == Problem::None);
    CHECK_NEAR(r.levelDbfs, rmsDb(0.1), 1e-3);
    CHECK_NEAR(r.residualDb, 20 * std::log10(0.05), 0.01);
    x = tone(fs, 5, 1000, 0.1);
    addNoise(x, 0.03, 3);                             // 一様な雑音の 2 乗平均は振幅² / 3
    r = calibrator::measure(x, fs, 94, 1000);
    CHECK_NEAR(r.residualDb, 10 * std::log10(0.03 * 0.03 / 3 / 0.005), 0.1);
    CHECK_NEAR(r.levelDbfs, rmsDb(0.1), 0.02);
    CHECK(r.spreadDb > 0.01 && r.spreadDb < 0.5);
}

void refusals()
{
    const double fs = 48000;
    CHECK(calibrator::measure(tone(fs, 5, 250, 0.1), fs, 94, 1000).problem == Problem::NoTone);      // 選び違い
    CHECK(calibrator::measure(tone(fs, 5, 1000, 0.1), fs, 94, 250).problem == Problem::NoTone);
    CHECK(calibrator::measure(tone(fs, 5, 1100, 0.1), fs, 94, 1000).problem == Problem::NoTone);
    CHECK(calibrator::measure(tone(fs, 5, 1045, 0.1), fs, 94, 1000).problem == Problem::NoTone);
    CHECK(calibrator::measure(tone(fs, 0.9, 1000, 0.1), fs, 94, 1000).problem == Problem::TooShort);
    CHECK(calibrator::measure(tone(fs, 1.2, 1000, 0.1), fs, 94, 1000).problem == Problem::None);
    CHECK(calibrator::measure(std::vector<double>(), fs, 94, 1000).problem == Problem::TooShort);
    CHECK(calibrator::measure(std::vector<double>(200000, 0.0), fs, 94, 1000).problem == Problem::TooShort);
    std::vector<double> noise(200000, 0.0);
    addNoise(noise, 0.1, 5);
    CHECK(calibrator::measure(noise, fs, 94, 1000).problem != Problem::None);
    std::vector<double> hum = tone(fs, 5, 200, 0.1);    // 1 kHz の音はあるが、主でない
    const std::vector<double> faint = tone(fs, 5, 1000, 0.02);
    for (std::size_t i = 0; i < hum.size(); ++i) hum[i] += faint[i];
    CHECK(calibrator::measure(hum, fs, 94, 1000).problem == Problem::NoTone);
    std::vector<double> loud = tone(fs, 5, 1000, 1.4);
    for (double &v : loud) v = std::max(-1.0, std::min(1.0, v));
    CHECK(calibrator::measure(loud, fs, 94, 1000).problem == Problem::FullScale);
    CHECK(calibrator::measure(tone(fs, 5, 1000, 0.99), fs, 94, 1000).problem == Problem::None);
    CHECK(calibrator::measure(tone(fs, 5, 1000, 0.1), 0, 94, 1000).problem == Problem::Input);
    CHECK(calibrator::measure(tone(fs, 5, 1000, 0.1), 3000, 94, 1000).problem == Problem::Input);
    CHECK(calibrator::measure(tone(fs, 5, 1000, 0.1), fs, std::nan(""), 1000).problem == Problem::Input);
    CHECK(calibrator::measure(tone(fs, 5, 1000, 0.1), fs, 94, 0).problem == Problem::Input);
}
} // namespace

int main()
{
    exact();
    around();
    residual();
    refusals();
    return testutil::summary("calibrator");
}
