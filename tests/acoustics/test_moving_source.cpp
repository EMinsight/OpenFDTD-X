// test_moving_source.cpp — 動く音源 (MovingSource)。
#include "acoustics/core/ConvolutionEngine.h"
#include "acoustics/core/MovingSource.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>
#include <vector>

using namespace ofd::acoustics;

namespace {
const double kPi = 3.14159265358979323846;
const double kFs = 48000;
typedef std::complex<double> C;

ShoeboxRoom box(double x, double y, double z, double alpha)
{
    ShoeboxRoom r;
    r.size[0] = x; r.size[1] = y; r.size[2] = z;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = alpha;
    return r;
}

std::vector<double> noise(std::size_t n)
{
    std::mt19937 random(7);
    std::vector<double> x(n);
    for (double &v : x) v = double(random()) / 2147483648.0 - 1.0;
    // 端と高い音 (標本化の半分に近い所) は、丸めの影響を見るだけになるので弱める
    std::vector<double> y(n, 0.0);
    for (std::size_t i = 2; i + 2 < n; ++i) y[i] = (x[i - 2] + 2 * x[i - 1] + 3 * x[i] + 2 * x[i + 1] + x[i + 2]) / 9;
    return y;
}

// 止まっていれば、RIR の畳み込みと同じ
void still()
{
    ShoeboxRoom r = box(3.1, 4.2, 2.6, 0.3);
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) { r.alpha[w][b] = 0.1 + 0.05 * w + 0.03 * b; r.scatter[w][b] = 0.05 * w; }
    IsmSource s;
    for (double &a : s.a) a = 0.6;
    s.aim[0] = -1; s.aim[1] = -0.4;
    s.gain = 0.7;
    s.delaySeconds = 0.0037;
    const double at[3] = { 1.4, 2.0, 1.2 };
    const std::vector<double> x = noise(40000);
    AudioBuffer dry;
    dry.sampleRateHz = kFs;
    dry.channels.assign(1, x);
    for (SpatialFormat f : { SpatialFormat::Mono, SpatialFormat::Binaural, SpatialFormat::Ambisonics1, SpatialFormat::Surround222 }) {
        for (double near : { 0.16, 1.3 }) {
            if (f != SpatialFormat::Binaural && near < 1) continue;
            s.pos[0] = at[0] + 0.3 * near; s.pos[1] = at[1] + 0.9 * near; s.pos[2] = at[2] + 0.2 * near;
            MovingConfig c;
            c.rir.format = f;
            c.rir.facing_deg = 35;
            c.rir.durationSeconds = 0.3;
            const auto want = ConvolutionEngine().convolve(dry, renderSpatialRir(r, { s }, at, c.rir).value().rir);
            const auto got = renderMovingSource(r, s, [&](double, double *p) { std::copy(s.pos, s.pos + 3, p); }, at, x, c);
            CHECK(got.success() && got.value().points == 1);
            if (!got.success()) return;
            double off = 0, all = 0;
            for (std::size_t ch = 0; ch < want.value().audio.channelCount(); ++ch)
                for (std::size_t i = 0; i < want.value().audio.channels[ch].size(); ++i) {
                    const double v = want.value().audio.channels[ch][i];
                    off += std::pow(got.value().audio.channels[ch][i] - v, 2);
                    all += v * v;
                }
            std::printf("still, format %d at %.2f m: %.1f dB\n", int(f), near, 10 * std::log10(off / all));
            CHECK(off < 1e-4 * all);
        }
    }
}

// 受音点の近くをまっすぐ通り過ぎる音源の、点音源の厳密解 p(t) = x(τ)/(r (1 − M_r))、t = τ + r(τ)/c。
// mirror = 床 (z = 0) の鏡像も足す
void passing(bool mirror)
{
    ShoeboxRoom r = box(60, 20, 20, 1.0);
    if (mirror) for (int b = 0; b < kIsmBands; ++b) r.alpha[4][b] = 0.36;             // 反射率 0.8
    const double v = 25, at[3] = { 30, 10, 2 };
    const auto where = [&](double t, double *p) { p[0] = 12 + v * t; p[1] = 12; p[2] = 3; };
    const double hz = 1000;                                                            // 帯域の中心
    std::vector<double> x(std::size_t(1.4 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = std::sin(2 * kPi * hz * double(i) / kFs);
    MovingConfig c;
    c.rir.durationSeconds = 0.4;
    c.rir.maxOrder = 1;
    const auto got = renderMovingSource(r, IsmSource(), where, at, x, c);
    CHECK(got.success());
    if (!got.success()) return;
    CHECK_NEAR(got.value().motion.fastest, v, 1e-6);
    CHECK_NEAR(got.value().motion.nearest, std::sqrt(5.0), 1e-3);
    double worst = 0;
    for (std::size_t i = std::size_t(0.15 * kFs); i < std::size_t(1.35 * kFs); i += 7) {
        const double t = double(i) / kFs;
        double want = 0;
        for (int m = 0; m < (mirror ? 2 : 1); ++m) {
            double tau = t, q = 0, toward = 0;
            for (int k = 0; k < 60; ++k) {
                const double dx = at[0] - (12 + v * tau), dz = at[2] - (m ? -3 : 3);
                q = std::sqrt(dx * dx + 4 + dz * dz);
                toward = v * dx / q;
                tau = t - q / 343.0;
            }
            want += (m ? 0.8 : 1.0) * std::sin(2 * kPi * hz * tau) / (q * (1 - toward / 343.0));
        }
        worst = std::max(worst, std::fabs(got.value().audio.channels[0][i] - want));
    }
    std::printf("passing at %g m/s%s: worst %.5f (peak about 0.45)\n", v, mirror ? " over a floor" : "", worst);
    CHECK(worst < 0.003);
}

// 頭のまわりを回る音源。1 kHz の両耳の大きさが、その瞬間の向きでの点音源の応答になる
void around(bool measured)
{
    const ShoeboxRoom r = box(6, 6, 6, 1.0);
    const double at[3] = { 3, 3, 3 }, radius = 0.15, turn = 2 * kPi / 2.0;              // 2 秒で 1 周
    MovingConfig c;
    c.rir.format = SpatialFormat::Binaural;
    c.rir.durationSeconds = 0.05;
    if (measured) {
        // 球を 15° おきに「測定」したもの
        HeadImpulses h;
        h.sampleRateHz = kFs;
        h.taps = 128;
        MovingConfig m;
        m.rir.format = SpatialFormat::Binaural;
        m.rir.maxOrder = 0;
        m.rir.durationSeconds = 0.03;
        const ShoeboxRoom big = box(10, 10, 10, 1.0);
        const double mid[3] = { 5, 5, 5 };
        for (int el = -90; el <= 90; el += 15) for (int az = 0; az < 360; az += 15) {
            const double a = az * kPi / 180, e = el * kPi / 180, d[3] = { std::cos(e) * std::cos(a), std::cos(e) * std::sin(a), std::sin(e) };
            IsmSource s;
            for (int k = 0; k < 3; ++k) s.pos[k] = 5 + 3.43 * d[k];                     // 480 標本
            const auto q = renderSpatialRir(big, { s }, mid, m.rir);
            h.direction.insert(h.direction.end(), d, d + 3);
            for (std::size_t ch = 0; ch < 2; ++ch) for (int i = 0; i < 128; ++i) h.impulse.push_back(float(q.value().rir.channels[ch][std::size_t(440 + i)]));
        }
        c.rir.measured = MeasuredHead::build(h, kFs).value();
    }
    std::vector<double> x(std::size_t(2.0 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = std::sin(2 * kPi * 1000 * double(i) / kFs);
    const auto where = [&](double t, double *p) { p[0] = 3 + radius * std::cos(turn * t); p[1] = 3 + radius * std::sin(turn * t); p[2] = 3; };
    const auto got = renderMovingSource(r, IsmSource(), where, at, x, c);
    CHECK(got.success());
    if (!got.success()) return;
    double ear[2][3], worst = 0, jump = 0;
    c.rir.head.earDirection(0, ear[0]);
    c.rir.head.earDirection(1, ear[1]);
    for (int e = 0; e < 2; ++e) {
        double was = 0;
        for (double t = 0.1; t < 1.9; t += 0.004) {
            // 4 周期の窓での振幅
            C sum = 0;
            const std::size_t i0 = std::size_t(t * kFs);
            for (std::size_t i = 0; i < 192; ++i) sum += got.value().audio.channels[std::size_t(e)][i0 + i] * std::polar(1.0, -2 * kPi * 1000 * double(i0 + i) / kFs);
            const double have = std::abs(sum) / 96, a = turn * (t + 0.002 - radius / 343);
            const double want = std::abs(c.rir.head.response(1000, std::cos(a) * ear[e][0] + std::sin(a) * ear[e][1], radius)) / radius;
            worst = std::max(worst, std::fabs(20 * std::log10(have / want)));
            if (was > 0) jump = std::max(jump, std::fabs(20 * std::log10(have / was)));
            was = have;
        }
    }
    std::printf("around the head%s: worst %.2f dB, largest change in 4 ms %.2f dB\n", measured ? ", measured" : "", worst, jump);
    CHECK(worst < (measured ? 0.6 : 0.15));
    CHECK(jump < 1.0);
}

// 頭を回す。止まった音源の左右の大きさが、その瞬間の向きの厳密解になる。頭の向きを止めた関数なら、向きの設定と同じ
void turning()
{
    const ShoeboxRoom r = box(8, 8, 8, 1.0);
    const double at[3] = { 4, 4, 4 };
    MovingConfig c;
    c.rir.format = SpatialFormat::Binaural;
    c.rir.durationSeconds = 0.05;
    std::vector<double> x(std::size_t(1.5 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = std::sin(2 * kPi * 1000 * double(i) / kFs);
    double ear[2][3];
    c.rir.head.earDirection(0, ear[0]);
    c.rir.head.earDirection(1, ear[1]);
    for (double dist : { 0.2, 3.0 }) {
        const auto still = [&](double, double *p) { p[0] = 4 + dist; p[1] = 4; p[2] = 4; };
        c.facing = [](double t) { return 40 + 70 * std::sin(4 * t); };
        const auto got = renderMovingSource(r, IsmSource(), still, at, x, c);
        CHECK(got.success());
        if (!got.success()) return;
        double worst = 0;
        for (int e = 0; e < 2; ++e) for (double t = 0.1; t < 1.4; t += 0.01) {
            C sum = 0;
            const std::size_t i0 = std::size_t(t * kFs);
            for (std::size_t i = 0; i < 192; ++i) sum += got.value().audio.channels[std::size_t(e)][i0 + i] * std::polar(1.0, -2 * kPi * 1000 * double(i0 + i) / kFs);
            // 頭から見た音源の方位 = −(音が届いた時の正面)
            const double a = -c.facing(t + 0.002) * kPi / 180, mu = std::cos(a) * ear[e][0] + std::sin(a) * ear[e][1];
            const double want = std::abs(dist < kNearMeters ? c.rir.head.response(1000, mu, dist) : c.rir.head.response(1000, mu)) / dist;
            worst = std::max(worst, std::fabs(20 * std::log10(std::abs(sum) / 96 / want)));
        }
        std::printf("turning head, source at %g m: worst %.2f dB\n", dist, worst);
        CHECK(worst < 0.5);
    }
    // 響きのある室で、どの形式でも
    const ShoeboxRoom live = box(3.1, 4.2, 2.6, 0.3);
    const double seat[3] = { 1.4, 2.0, 1.2 };
    const std::vector<double> y = noise(24000);
    for (SpatialFormat f : { SpatialFormat::Binaural, SpatialFormat::Ambisonics2, SpatialFormat::Surround51 }) {
        MovingConfig a, b;
        a.rir.format = b.rir.format = f;
        a.rir.durationSeconds = b.rir.durationSeconds = 0.3;
        a.rir.facing_deg = 75;
        b.facing = [](double) { return 75.0; };
        const auto where = [](double t, double *p) { p[0] = 2.2 - t; p[1] = 3.1; p[2] = 1.4; };
        const auto p = renderMovingSource(live, IsmSource(), where, seat, y, a), q = renderMovingSource(live, IsmSource(), where, seat, y, b);
        CHECK(p.success() && q.success() && p.value().points == q.value().points);
        double off = 0, all = 0;
        for (std::size_t ch = 0; ch < p.value().audio.channelCount(); ++ch) for (std::size_t i = 0; i < p.value().audio.channels[ch].size(); ++i) {
            off += std::pow(p.value().audio.channels[ch][i] - q.value().audio.channels[ch][i], 2);
            all += std::pow(p.value().audio.channels[ch][i], 2);
        }
        CHECK(off < 1e-12 * all);
        // 1 周すると、残りの響きは 30° おきほどの向きで計算する
        b.facing = [](double t) { return 720 * t; };
        const auto w = renderMovingSource(live, IsmSource(), [](double, double *v) { v[0] = 2.2; v[1] = 3.1; v[2] = 1.4; }, seat, y, b);
        CHECK(w.success() && w.value().points >= 9 && w.value().points <= 13);
    }
    c.facing = [](double t) { return t > 0.5 ? std::nan("") : 0.0; };
    CHECK(!renderMovingSource(r, IsmSource(), [](double, double *p) { p[0] = p[1] = 2; p[2] = 4; }, at, x, c).success());
}

// 指向性のある音源を回す。いつも受音点を向けば無指向と同じ大きさ、向きを変えなければ a + (1 − a) cosθ
void aiming()
{
    const ShoeboxRoom r = box(6, 6, 6, 1.0);
    const double at[3] = { 3, 3, 3 };
    MovingConfig c;
    c.rir.durationSeconds = 0.05;
    std::vector<double> x(std::size_t(1.0 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = std::sin(2 * kPi * 1000 * double(i) / kFs);
    const auto where = [](double t, double *p) { p[0] = 3 + std::cos(2 * kPi * t); p[1] = 3 + std::sin(2 * kPi * t); p[2] = 3; };
    IsmSource s;
    for (double &a : s.a) a = 0.5;
    s.aim[0] = -1;                                                     // はじめは受音点を向いている
    for (bool follow : { false, true }) {
        c.aimAtReceiver = follow;
        const auto got = renderMovingSource(r, s, where, at, x, c);
        CHECK(got.success());
        if (!got.success()) return;
        double worst = 0;
        for (double t = 0.05; t < 0.95; t += 0.01) {
            C sum = 0;
            const std::size_t i0 = std::size_t(t * kFs);
            for (std::size_t i = 0; i < 96; ++i) sum += got.value().audio.channels[0][i0 + i] * std::polar(1.0, -2 * kPi * 1000 * double(i0 + i) / kFs);
            const double want = follow ? 1.0 : 0.5 + 0.5 * std::cos(2 * kPi * (t + 0.001 - 1 / 343.0));
            worst = std::max(worst, std::fabs(std::abs(sum) / 48 - want));
        }
        std::printf("cardioid circling, %s: worst %.4f\n", follow ? "facing the receiver" : "keeping its direction", worst);
        CHECK(worst < 0.01);
    }
}

// 近い音源の式と遠い音源の式の境 (2.5 m) を、雑音の出ない滑らかさで越える
void crossing()
{
    const ShoeboxRoom r = box(12, 6, 6, 1.0);
    const double at[3] = { 3, 3, 3 };
    MovingConfig c;
    c.rir.format = SpatialFormat::Binaural;
    c.rir.durationSeconds = 0.05;
    std::vector<double> x(std::size_t(1.0 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = std::sin(2 * kPi * 500 * double(i) / kFs);
    const auto got = renderMovingSource(r, IsmSource(), [](double t, double *p) { p[0] = 3.1; p[1] = 3; p[2] = 3; p[0] += 2 + t; }, at, x, c);
    CHECK(got.success());
    if (!got.success()) return;
    // 500 Hz の成分を 2 回の差分でほぼ消した残り。音量が自然に変わる分は残るが、境 (0.40 s + 遅れ 7 ms) で跳ね上がらない
    const std::vector<double> &y = got.value().audio.channels[0];
    const double w = 2 * std::cos(2 * kPi * 500 * (1 - 1 / 343.0) / kFs);
    const auto residue = [&](double t0, double t1) {
        double m = 0;
        for (std::size_t i = std::size_t(t0 * kFs); i < std::size_t(t1 * kFs); ++i) m = std::max(m, std::fabs(y[i + 1] - w * y[i] + y[i - 1]));
        return m;
    };
    const double before = residue(0.15, 0.38), there = residue(0.38, 0.45), after = residue(0.5, 0.9);
    std::printf("crossing 2.5 m: residue %.2e, %.2e, %.2e (tone 0.4)\n", before, there, after);
    CHECK(there < 1.1 * std::max(before, after) && there < 2e-4);
}

void refused()
{
    const ShoeboxRoom r = box(4, 4, 3, 0.3);
    const double at[3] = { 2, 2, 1.5 };
    const auto line = [](double speed) { return [speed](double t, double *p) { p[0] = 1 + speed * t; p[1] = 2; p[2] = 1.5; }; };
    CHECK(checkMotion(r, at, line(0.5), 1.0, 0.0875).problem == MotionProblem::None);
    const MotionCheck head = checkMotion(r, at, line(0.5), 3.0, 0.0875), out = checkMotion(r, at, line(0.5), 7.0, 0.0);
    CHECK(head.problem == MotionProblem::InsideHead);
    CHECK_NEAR(head.seconds, (1 - 0.0875 * 1.05) / 0.5, 0.002);
    CHECK(out.problem == MotionProblem::OutsideRoom);
    CHECK_NEAR(out.seconds, 6.0, 0.002);
    CHECK(checkMotion(r, at, [](double t, double *p) { p[0] = t < 0.5 ? 1 : 2; p[1] = 1; p[2] = 1; }, 1.0, 0.0).problem == MotionProblem::TooFast);
    CHECK(checkMotion(r, at, [](double, double *p) { p[0] = p[1] = p[2] = std::nan(""); }, 1.0, 0.0).problem == MotionProblem::NotFinite);
    MovingConfig c;
    c.rir.durationSeconds = 0.1;
    CHECK(!renderMovingSource(r, IsmSource(), line(0.5), at, {}, c).success());
    CHECK(!renderMovingSource(r, IsmSource(), line(5), at, std::vector<double>(48000, 0.1), c).success());
    CHECK(!renderMovingSource(r, IsmSource(), line(0.5), at, std::vector<double>(4800, 0.1), c, [](double) { return false; }).success());
    // 何度計算しても同じ
    c.rir.format = SpatialFormat::Binaural;
    const std::vector<double> x = noise(30000);
    const auto a = renderMovingSource(r, IsmSource(), line(0.8), at, x, c), b = renderMovingSource(r, IsmSource(), line(0.8), at, x, c);
    CHECK(a.success() && b.success() && a.value().audio.channels == b.value().audio.channels);
}
} // namespace

int main()
{
    still();
    passing(false);
    passing(true);
    around(false);
    around(true);
    crossing();
    turning();
    aiming();
    refused();
    return testutil::summary("moving_source");
}
