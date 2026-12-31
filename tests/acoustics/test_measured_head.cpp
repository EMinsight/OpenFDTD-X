// test_measured_head.cpp — 測定した HRIR の補間 (MeasuredHead)。
// 剛な球の厳密解を「測定値」として粗い格子で与え、その間の向きを厳密解と比べる。
#include "acoustics/core/Fft.h"
#include "acoustics/core/MeasuredHead.h"
#include "acoustics/core/SpatialRir.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>
#include <vector>

using namespace ofd::acoustics;

namespace {
const double kPi = 3.14159265358979323846;
typedef std::complex<double> C;

double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void unit(double az_deg, double el_deg, double *d)
{
    const double a = az_deg * kPi / 180, e = el_deg * kPi / 180;
    d[0] = std::cos(e) * std::cos(a);
    d[1] = std::cos(e) * std::sin(a);
    d[2] = std::sin(e);
}

// 球の応答を、FIR の 40 サンプル目を頭の中心の時刻として書く。gain は「測定」の大きさの基準
// distance > 0 なら、その距離の点音源で測ったもの
HeadImpulses sphere(double fs, double step_deg, double lowest_deg, double gain, double distance = 0)
{
    HeadImpulses h;
    h.sampleRateHz = fs;
    h.taps = 256;
    h.distance_m = distance;
    const SphericalHead ball;
    double ear[2][3];
    ball.earDirection(0, ear[0]);
    ball.earDirection(1, ear[1]);
    const std::size_t n = 1024;
    std::vector<C> x(n);
    for (double el = lowest_deg; el < 90.01; el += step_deg)
        for (double az = 0; az < 359.99; az += step_deg) {
            double d[3];
            unit(az, el, d);
            h.direction.insert(h.direction.end(), d, d + 3);
            for (int e = 0; e < 2; ++e) {
                for (std::size_t i = 0; i <= n / 2; ++i) {
                    const double f = double(i) * fs / double(n), edge = f / (0.5 * fs);
                    const double taper = edge < 0.85 ? 1.0 : 0.5 + 0.5 * std::cos(kPi * (edge - 0.85) / 0.15);
                    x[i] = gain * taper * (distance > 0 ? ball.response(f, dot(d, ear[e]), distance) : ball.response(f, dot(d, ear[e]))) * std::polar(1.0, -2 * kPi * f * 40 / fs);
                    if (i > 0 && i < n / 2) x[n - i] = std::conj(x[i]);
                }
                x[n / 2] = x[n / 2].real();
                fftInverse(x);
                for (std::size_t i = 0; i < h.taps; ++i) h.impulse.push_back(float(x[i].real()));
            }
        }
    return h;
}

C heard(const MeasuredHead &m, const double *d, int ear, double hz, double phase)
{
    const MeasuredHead::Blend b = m.blend(d);
    std::vector<double> k(std::size_t(m.taps()));
    m.kernel(b, ear, phase, k.data());
    C sum = 0;
    for (std::size_t i = 0; i < k.size(); ++i) sum += k[i] * std::polar(1.0, -2 * kPi * hz * (double(i) - m.pre() - phase) / m.sampleRateHz());
    return sum * std::polar(1.0, -2 * kPi * hz * m.arrival(b, ear));
}

// 格子の間の向きでの、左右の応答の積の誤差 (全体の時刻の基準が消える)。小さい方から 95 % の値
double between(const MeasuredHead &m, double hz)
{
    const SphericalHead ball;
    double ear[2][3];
    ball.earDirection(0, ear[0]);
    ball.earDirection(1, ear[1]);
    std::mt19937 random(5);
    const auto u = [&random] { return (double(random()) + 0.5) / 4294967296.0; };
    std::vector<double> off;
    for (int n = 0; n < 1000; ++n) {
        double d[3];
        unit(360 * u(), 130 * u() - 40, d);
        off.push_back(std::abs(heard(m, d, 0, hz, u()) * std::conj(heard(m, d, 1, hz, u()))
                               - ball.response(hz, dot(d, ear[0])) * std::conj(ball.response(hz, dot(d, ear[1])))));
    }
    std::sort(off.begin(), off.end());
    return off[950];
}

void against(double measuredAt, double usedAt)
{
    const auto r = MeasuredHead::build(sphere(measuredAt, 10, -40, 0.02), usedAt);
    CHECK(r.success());
    if (!r.success()) return;
    const MeasuredHead &m = *r.value();
    CHECK(m.directions() == 13 * 36 + 1);                 // 天頂は 1 つにまとまる
    CHECK_NEAR(m.widestGap_deg(), 50.0, 2.0);             // 真下
    const SphericalHead ball;
    double ear[2][3];
    ball.earDirection(0, ear[0]);
    ball.earDirection(1, ear[1]);
    // 測った向きでは、左右の比が厳密解に一致する
    double exact = 0;
    for (int n = 0; n < 100; ++n) {
        double d[3];
        unit(10 * (7 * n % 36), 10 * (5 * n % 13) - 40, d);
        for (double hz : { 300.0, 1000.0, 3000.0, 6000.0 }) {
            const C got = heard(m, d, 0, hz, 0.013 * (n % 77)) / heard(m, d, 1, hz, 0.4);
            exact = std::max(exact, std::abs(got * ball.response(hz, dot(d, ear[1])) / ball.response(hz, dot(d, ear[0])) - 1.0));
        }
    }
    const double low = between(m, 1000), high = between(m, 6000);
    std::printf("  %g -> %g Hz: on the grid %.4f, between %.3f (1 kHz) %.3f (6 kHz)\n", measuredAt, usedAt, exact, low, high);
    CHECK(exact < 0.01);
    CHECK(low < 0.06 && high < 0.3);
}

// 格子を半分にすると、誤差は 1 次より速く減る (3 点が向きを囲んでいないか、時刻が揺れていると 1 次になる)
void converges()
{
    const auto a = MeasuredHead::build(sphere(48000, 10, -40, 1), 48000).value(), b = MeasuredHead::build(sphere(48000, 5, -40, 1), 48000).value();
    for (double hz : { 3000.0, 6000.0 }) {
        const double coarse = between(*a, hz), dense = between(*b, hz);
        std::printf("  %g Hz: 10 deg %.4f, 5 deg %.4f\n", hz, coarse, dense);
        CHECK(dense < coarse / 2.5);
    }
}

// 室の計算に差し込む。直接音だけの室で、向きと正面の回転が入る
void rendered()
{
    ShoeboxRoom dead;
    for (int k = 0; k < 3; ++k) dead.size[k] = 10;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) dead.alpha[w][b] = 1;
    const double mid[3] = { 5, 5, 5 };
    SpatialRirConfig c;
    c.format = SpatialFormat::Binaural;
    c.maxOrder = 0;
    c.durationSeconds = 0.03;
    c.facing_deg = 30;
    std::vector<IsmSource> one(1);
    double from[3];
    unit(90, 20, from);                                   // 頭から見ると方位 60°
    for (int k = 0; k < 3; ++k) one[0].pos[k] = 5 + 3 * from[k];
    c.measured = MeasuredHead::build(sphere(44100, 10, -40, 3), 48000).value();
    const auto x = renderSpatialRir(dead, one, mid, c);
    c.measured.reset();
    const auto y = renderSpatialRir(dead, one, mid, c);
    CHECK(x.success() && y.success());
    for (double hz : { 500.0, 2000.0, 5000.0 }) {
        C h[2][2];
        for (int e = 0; e < 2; ++e) for (std::size_t i = 0; i < x.value().rir.sampleCount(); ++i) {
            const C w = std::polar(1.0, -2 * kPi * hz * double(i) / 48000);
            h[0][e] += x.value().rir.channels[std::size_t(e)][i] * w;
            h[1][e] += y.value().rir.channels[std::size_t(e)][i] * w;
        }
        CHECK(std::abs(h[0][0] / h[0][1] / (h[1][0] / h[1][1]) - 1.0) < 0.02);
        CHECK_NEAR(std::abs(h[0][0]) / std::abs(h[1][0]), 1.0, 0.06);
        // 時刻の基準の違いは 30 µs まで
        std::printf("  rendered %g Hz: %.1f us from the sphere\n", hz, -1e6 * std::arg(h[0][0] / h[1][0]) / (2 * kPi * hz));
        CHECK(std::fabs(std::arg(h[0][0] / h[1][0])) < 2 * kPi * hz * 30e-6);
    }
    // 頭のすぐ左の音源。耳に着くのが中心より早くても、頭が欠けない
    for (int k = 0; k < 3; ++k) one[0].pos[k] = mid[k];
    one[0].pos[1] += 0.03;
    c.facing_deg = 0;
    c.measured = MeasuredHead::build(sphere(48000, 10, -40, 3), 48000).value();
    CHECK(c.measured->earliest() < -2e-4);
    const auto close = renderSpatialRir(dead, one, mid, c);
    CHECK(close.success());
    double sum = 0;
    for (double v : close.value().rir.channels[0]) sum += v * v;
    CHECK(sum > 1.0);
    c.measured = MeasuredHead::build(sphere(44100, 10, -40, 3), 44100).value();
    CHECK(!renderSpatialRir(dead, one, mid, c).success());                   // 別のサンプリング周波数の表
}

// 遠くで測った頭で、耳元の音源を計算する。球を「測定」したものなら、近い点音源の厳密解になるはず
void nearby()
{
    ShoeboxRoom dead;
    for (int k = 0; k < 3; ++k) dead.size[k] = 10;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) dead.alpha[w][b] = 1;
    const double mid[3] = { 5, 5, 5 };
    SpatialRirConfig c;
    c.format = SpatialFormat::Binaural;
    c.maxOrder = 0;
    c.durationSeconds = 0.03;
    const SphericalHead ball;
    double ear[2][3];
    ball.earDirection(0, ear[0]);
    ball.earDirection(1, ear[1]);
    for (double measuredAt : { 0.0, 1.0 }) {
        c.measured = MeasuredHead::build(sphere(48000, 10, -40, 0.3, measuredAt), 48000).value();
        CHECK(c.measured->distance_m() == measuredAt);
        double level = 0, time = 0;
        for (double r : { 0.12, 0.3 }) for (int az = 0; az < 360; az += 30) {
            double d[3];
            unit(az, 20, d);
            std::vector<IsmSource> one(1);
            for (int k = 0; k < 3; ++k) one[0].pos[k] = 5 + r * d[k];
            const auto x = renderSpatialRir(dead, one, mid, c);
            for (double hz : { 250.0, 1000.0, 4000.0 }) {
                C got[2];
                for (int e = 0; e < 2; ++e) for (std::size_t i = 0; i < x.value().rir.sampleCount(); ++i)
                    got[e] += x.value().rir.channels[std::size_t(e)][i] * std::polar(1.0, -2 * kPi * hz * double(i) / 48000);
                const C q = got[0] / got[1] * ball.response(hz, dot(d, ear[1]), r) / ball.response(hz, dot(d, ear[0]), r);
                level = std::max(level, std::fabs(20 * std::log10(std::abs(q))));
                time = std::max(time, std::fabs(std::arg(q)) / (2 * kPi * hz) * 1e6);
            }
        }
        std::printf("  near source, head measured at %g m: ILD %.2f dB, ITD %.1f us\n", measuredAt, level, time);
        CHECK(level < 0.5 && time < 5);
    }
}

void refused()
{
    const HeadImpulses good = sphere(48000, 30, -30, 1);
    CHECK(MeasuredHead::build(good, 48000).success());
    // ファイルの遅延は、応答の中の時刻と足し合わさる
    HeadImpulses late = good;
    late.delaySamples.assign(late.direction.size() / 3 * 2, 100.0);
    for (std::size_t i = 0; i < late.delaySamples.size(); i += 2) late.delaySamples[i] += 9.6;
    const auto a = MeasuredHead::build(good, 48000).value(), b = MeasuredHead::build(late, 48000).value();
    const double d[3] = { 1, 0, 0 };
    CHECK_NEAR((b->arrival(b->blend(d), 0) - b->arrival(b->blend(d), 1)) - (a->arrival(a->blend(d), 0) - a->arrival(a->blend(d), 1)), 2e-4, 1e-9);
    HeadImpulses q = good;
    q.impulse[5] = std::nanf("");
    CHECK(!MeasuredHead::build(q, 48000).success());
    q = good;
    std::fill(q.impulse.begin(), q.impulse.begin() + 256, 0.0f);
    CHECK(!MeasuredHead::build(q, 48000).success());
    q = good;
    q.impulse.pop_back();
    CHECK(!MeasuredHead::build(q, 48000).success());
    q = good;
    q.direction[0] = q.direction[1] = q.direction[2] = 0;
    CHECK(!MeasuredHead::build(q, 48000).success());
    // 上半分だけの測定。測った側は囲む 3 点、下は最も近い点の側から
    const auto upper = MeasuredHead::build(sphere(48000, 15, 0, 1), 48000).value();
    double low[3];
    unit(45, -60, low);
    const MeasuredHead::Blend under = upper->blend(low);
    CHECK_NEAR(upper->widestGap_deg(), 90.0, 2.0);
    CHECK(under.at[0] == 3 && under.weight[0] > 0.0);
    // 水平面だけの測定 (3 点が 1 つの大円に並ぶ)
    q = HeadImpulses();
    q.sampleRateHz = 48000;
    q.taps = 64;
    for (int i = 0; i < 12; ++i) {
        double u[3];
        unit(30 * i, 0, u);
        q.direction.insert(q.direction.end(), u, u + 3);
        for (int e = 0; e < 2; ++e) for (int k = 0; k < 64; ++k) q.impulse.push_back(k == 10 ? 1.0f : 0.0f);
    }
    const auto flat = MeasuredHead::build(q, 48000);
    CHECK(flat.success());
    if (flat.success()) {
        CHECK_NEAR(flat.value()->widestGap_deg(), 88.5, 1.6);
        double u[3];
        unit(44, 70, u);
        const MeasuredHead::Blend w = flat.value()->blend(u);
        CHECK_NEAR(w.weight[0] + w.weight[1] + w.weight[2], 1.0, 1e-12);
        CHECK(w.at[0] == 1);
    }
}
} // namespace

int main()
{
    against(44100, 48000);
    against(48000, 48000);
    against(48000, 44100);
    converges();
    rendered();
    nearby();
    refused();
    return testutil::summary("measured_head");
}
