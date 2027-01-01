// test_head_microphone.cpp — ダミーヘッドのマイク (HeadMicrophone)。
#include "acoustics/core/BandGain.h"
#include "acoustics/core/Fft.h"
#include "acoustics/core/HeadMicrophone.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

using namespace ofd::acoustics;

namespace {
const double kPi = 3.14159265358979323846;
const double kFs = 48000;
typedef std::complex<double> C;

// 剛な球の表面の |音圧|² を全方向で平均した閉じた式: (1/x⁴) Σ (2m+1) / |h_m'(x)|²
// (平面波の級数で、ルジャンドル多項式の直交性から交差項が消える)
double sphereMean(double f, double a, double c)
{
    const double x = 2 * kPi * f * a / c;
    C h0(std::sin(x) / x, -std::cos(x) / x), h1(std::sin(x) / (x * x) - std::cos(x) / x, -std::cos(x) / (x * x) - std::sin(x) / x);
    double sum = 1.0 / std::norm(h1);
    for (int m = 1; m < 60 + 2 * x; ++m) {
        const C d = h0 - (m + 1) / x * h1;
        sum += (2 * m + 1) / std::norm(d);
        const C h2 = (2 * m + 1) / x * h1 - h0;
        h0 = h1;
        h1 = h2;
        if (std::norm(h1) > 1e200) break;
    }
    return sum / (x * x * x * x);
}

double dB(double power) { return 10 * std::log10(power); }

C at(const std::vector<double> &h, double f)
{
    C s;
    for (std::size_t k = 0; k < h.size(); ++k) s += h[k] * std::polar(1.0, -2 * kPi * f / kFs * double(k));
    return s;
}

void sphere()
{
    const SphericalHead head;
    const std::size_t n = 4096;
    const auto p = diffuseFieldPower(head, nullptr, kFs, n);
    CHECK(p.success());
    const auto h = diffuseFieldEqualizer(head, nullptr, kFs);
    CHECK(h.success());
    double worst = 0, flat = 0;
    for (double f = 100; f < 16000; f *= 1.06) {
        const double exact = sphereMean(f, head.radius, head.soundSpeed);
        const std::size_t k = std::size_t(f / (kFs / 2) * n + 0.5);
        worst = std::max(worst, std::fabs(dB(p.value()[k] / sphereMean(k * kFs / 2 / n, head.radius, head.soundSpeed))));
        flat = std::max(flat, std::fabs(dB(exact * std::norm(at(h.value(), f)))));
    }
    std::printf("sphere: mean power off by %.3f dB, after the filter %.3f dB from flat (raw %.2f dB at 10 kHz)\n",
                worst, flat, dB(sphereMean(10000, head.radius, head.soundSpeed)));
    CHECK(worst < 0.1);
    CHECK(flat < 0.15);

    // 最小位相: 伝達関数の位相が 0 から半周期まで回っても、巻き数は 0
    double turn = 0;
    C last = at(h.value(), 0);
    for (int i = 1; i <= 24000; ++i) {
        const C now = at(h.value(), i);
        turn += std::arg(now / last);
        last = now;
    }
    CHECK(std::fabs(turn) < 0.01);
    CHECK(h.value()[0] > 0.3);
}

// 測定した頭: 向きごとの差に加えて、全方向に共通の色 (6 kHz の山と 1 つの反射) が付いたデータ
void measured()
{
    SphericalHead ball;
    HeadImpulses in;
    in.sampleRateHz = kFs;
    in.taps = 256;
    in.distance_m = 3.0;
    const auto colour = [](double f) { return 1.0 + 1.5 * std::exp(-std::pow(std::log2(f / 6000) / 0.5, 2)); };
    const int dirs = 400;
    for (int i = 0; i < dirs; ++i) {
        const double z = 1 - (2.0 * i + 1) / dirs, s = std::sqrt(1 - z * z), a = kPi * (3 - std::sqrt(5.0)) * i;
        const double d[3] = { s * std::cos(a), s * std::sin(a), z };
        in.direction.insert(in.direction.end(), d, d + 3);
        for (int e = 0; e < 2; ++e) {
            double ear[3];
            ball.earDirection(e, ear);
            std::vector<C> x(512);
            for (int k = 1; k < 256; ++k) {
                const double f = k * kFs / 512;
                const double fade = f < 18000 ? 1.0 : std::max(0.0, (24000 - f) / 6000);
                x[k] = fade * colour(f) * ball.response(f, d[0] * ear[0] + d[1] * ear[1] + d[2] * ear[2]) * std::polar(1.0, -2 * kPi * f * 100 / kFs);
                x[512 - k] = std::conj(x[k]);
            }
            x[0] = 1;
            fftInverse(x);
            for (int k = 0; k < 256; ++k) in.impulse.push_back(float(x[k].real()));
        }
    }
    const auto head = MeasuredHead::build(in, kFs);
    CHECK(head.success());
    const auto h = diffuseFieldEqualizer(ball, head.value(), kFs);
    CHECK(h.success());
    // 測定の大きさの基準は 500 Hz〜2 kHz で球にそろえるので、全体の高さは問わず形だけを見る
    double lo = 1e9, hi = -1e9, peak = -1e9;
    for (double f = 400; f < 14000; f *= 1.06) {
        const double exact = sphereMean(f, ball.radius, ball.soundSpeed) * colour(f) * colour(f);
        const double v = dB(exact * std::norm(at(h.value(), f)));
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        peak = std::max(peak, dB(exact));
    }
    std::printf("measured head: %.1f dB peak becomes flat within %.2f dB\n", peak, hi - lo);
    CHECK(peak > 10);
    CHECK(hi - lo < 1.0);
}

void noise()
{
    for (double fs : { 44100.0, 48000.0, 96000.0 }) {
        AudioBuffer x;
        x.sampleRateHz = fs;
        x.channels.assign(2, std::vector<double>(std::size_t(8 * fs), 0.0));
        AudioBuffer again = x;
        addWhiteNoise(&x, 1e-3);
        addWhiteNoise(&again, 1e-3);
        double ll = 0, rr = 0, lr = 0;
        for (std::size_t i = 0; i < x.sampleCount(); ++i) {
            ll += x.channels[0][i] * x.channels[0][i];
            rr += x.channels[1][i] * x.channels[1][i];
            lr += x.channels[0][i] * x.channels[1][i];
        }
        const double level = meanLevel_dB(x, true);
        std::printf("noise at %.0f Hz: %.2f dB(A), correlation %.4f\n", fs, level, lr / std::sqrt(ll * rr));
        CHECK(std::fabs(level + 60) < 0.1);
        CHECK(std::fabs(lr / std::sqrt(ll * rr)) < 0.01);
        CHECK(x.channels == again.channels);
    }
}
} // namespace

int main()
{
    sphere();
    measured();
    noise();
    return testutil::summary("head_microphone");
}
