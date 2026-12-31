// test_spatial.cpp — 直方体の室の鏡像法 (ImageSource)、剛な球の頭 (SphericalHead)、
// 向きを保った多チャネルの RIR (SpatialRir)。
//
// 期待値は実装と別に作る:
//   鏡像の和        剛壁の室の波動方程式のモードの和 (同じ解の別の表し方)
//   反射の回数と向き  壁の面で点と音源の向きを 1 回ずつ折り返して総当たり
//   頭              低い周波数と高い周波数の極限 (1 + 1.5 j ka cosθ、+6 dB、a/c)
//   球面調和関数     加法定理 Σ_m Y_lm(a) Y_lm(b) = P_l(a・b) と、方位の回し方
//   スピーカー       利得を掛けた向きの和が、元の向きに戻る
//   RIR の合成       経路ごとの伝達関数を周波数ごとに足した値
#include "../../src/acoustics/core/ImageSource.h"
#include "../../src/acoustics/core/SpatialRir.h"
#include "../../src/acoustics/core/SphericalHead.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

using namespace ofd::acoustics;

namespace {

const double kPi = 3.14159265358979323846;
typedef std::complex<double> C;

ShoeboxRoom room345()
{
    ShoeboxRoom r;
    r.size[0] = 3.1; r.size[1] = 4.3; r.size[2] = 2.6;
    r.soundSpeed = 340.0;
    return r;
}

double dot3(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// 1 点の周波数応答 Σ x[n] e^{-jωn/fs}
C transfer(const std::vector<double> &x, double f, double fs)
{
    C s(0, 0);
    for (std::size_t i = 0; i < x.size(); ++i) s += x[i] * std::polar(1.0, -2 * kPi * f * double(i) / fs);
    return s;
}

struct Point { double p[3], aim[3]; int hit[6]; int order; };

// 壁の面で 1 回ずつ折り返す。同じ位置は 1 つに
std::vector<Point> reflectAll(const ShoeboxRoom &r, const IsmSource &s, int order)
{
    std::vector<Point> all(1);
    for (int k = 0; k < 3; ++k) { all[0].p[k] = s.pos[k]; all[0].aim[k] = s.aim[k]; }
    std::fill(all[0].hit, all[0].hit + 6, 0);
    all[0].order = 0;
    std::size_t from = 0;
    for (int o = 1; o <= order; ++o) {
        const std::size_t to = all.size();
        for (std::size_t i = from; i < to; ++i) for (int w = 0; w < 6; ++w) {
            Point q = all[i];
            const int k = w / 2;
            const double wall = w % 2 ? r.size[k] : 0.0;
            q.p[k] = 2 * wall - q.p[k];
            q.aim[k] = -q.aim[k];
            ++q.hit[w];
            q.order = o;
            bool seen = false;
            for (const Point &e : all)
                if (std::fabs(e.p[0] - q.p[0]) + std::fabs(e.p[1] - q.p[1]) + std::fabs(e.p[2] - q.p[2]) < 1e-9) seen = true;
            if (!seen) all.push_back(q);
        }
        from = to;
    }
    return all;
}

void testModes()
{
    // 剛壁の室で、ガウス形の音源の音圧は、鏡像の和とモードの和のどちらでも厳密に書ける
    const ShoeboxRoom r = room345();
    IsmSource s;
    s.pos[0] = 0.7; s.pos[1] = 1.1; s.pos[2] = 1.9;
    const double at[3] = { 2.5, 3.6, 0.4 }, sigma = 4e-4;
    const double wmax = 7.0 / sigma, v = r.size[0] * r.size[1] * r.size[2];
    const double times[3] = { 0.021, 0.0247, 0.04 };
    double image[3] = { 0, 0, 0 }, mode[3] = { 0, 0, 0 };
    forEachImage(r, s, at, -1, 0.05 * r.soundSpeed, [&](const ImagePath &p) {
        for (int i = 0; i < 3; ++i) {
            const double u = (times[i] - p.delaySeconds) / sigma;
            image[i] += p.gain[0] * std::exp(-0.5 * u * u) / (sigma * std::sqrt(2 * kPi));
        }
        return true;
    });
    const double c = r.soundSpeed;
    for (int a = 0; a * kPi * c / r.size[0] < wmax; ++a) for (int b = 0; b * kPi * c / r.size[1] < wmax; ++b)
        for (int d = 0; d * kPi * c / r.size[2] < wmax; ++d) {
            const double k[3] = { a * kPi / r.size[0], b * kPi / r.size[1], d * kPi / r.size[2] };
            const double w = c * std::sqrt(dot3(k, k));
            if (w > wmax) continue;
            double e = (a ? 2.0 : 1.0) * (b ? 2.0 : 1.0) * (d ? 2.0 : 1.0);
            for (int q = 0; q < 3; ++q) e *= std::cos(k[q] * s.pos[q]) * std::cos(k[q] * at[q]);
            for (int i = 0; i < 3; ++i)
                mode[i] += 4 * kPi * c * c / v * e * std::exp(-0.5 * w * w * sigma * sigma)
                           * (w > 0 ? std::sin(w * times[i]) / w : times[i]);
        }
    double scale = 0;
    for (int i = 0; i < 3; ++i) scale = std::max(scale, std::fabs(mode[i]));
    for (int i = 0; i < 3; ++i) CHECK_NEAR(image[i] / scale, mode[i] / scale, 1e-8);
    // 数の見込み
    double count = 0;
    forEachImage(r, s, at, -1, 60.0, [&](const ImagePath &) { ++count; return true; });
    CHECK_REL(count, expectedImageCount(r, 60.0), 0.02);
}

void testReflections()
{
    ShoeboxRoom r = room345();
    IsmSource s;
    s.pos[0] = 0.7; s.pos[1] = 1.1; s.pos[2] = 1.9;
    s.aim[0] = 2.0; s.aim[1] = -1.0; s.aim[2] = 0.6;
    s.gain = 0.8;
    s.delaySeconds = 0.003;
    const double at[3] = { 2.5, 3.6, 0.4 }, aimLen = std::sqrt(dot3(s.aim, s.aim));
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = 0.05 + 0.09 * w + 0.03 * b;
    for (int b = 0; b < kIsmBands; ++b) { r.airDbPerM[b] = 0.02 * b; s.a[b] = 1.0 - 0.13 * b; }
    for (int mode = 0; mode < 2; ++mode) {
        r.angleDependent = mode == 1;
        const std::vector<Point> want = reflectAll(r, s, 4);
        std::size_t found = 0;
        double worst = 0;
        int count = 0;
        forEachImage(r, s, at, 4, 1000.0, [&](const ImagePath &p) {
            ++count;
            const double pos[3] = { at[0] + p.distance * p.from[0], at[1] + p.distance * p.from[1], at[2] + p.distance * p.from[2] };
            for (const Point &q : want) {
                if (std::fabs(q.p[0] - pos[0]) + std::fabs(q.p[1] - pos[1]) + std::fabs(q.p[2] - pos[2]) > 1e-9) continue;
                if (q.order != p.order) continue;
                ++found;
                worst = std::max(worst, std::fabs(p.delaySeconds - 0.003 - p.distance / 340.0));
                const double back[3] = { -p.from[0], -p.from[1], -p.from[2] };
                const double cosAim = dot3(q.aim, back) / aimLen;
                for (int b = 0; b < kIsmBands; ++b) {
                    double g = 0.8 / p.distance * std::pow(10.0, -0.02 * b * p.distance / 20) * (s.a[b] + (1 - s.a[b]) * cosAim);
                    for (int w = 0; w < 6; ++w) {
                        double R = std::sqrt(1 - r.alpha[w][b]);
                        if (mode == 1) {
                            const double z = zetaFromRandomIncidence(r.alpha[w][b]) * std::fabs(p.from[w / 2]);
                            R = (z - 1) / (z + 1);
                        }
                        g *= std::pow(R, q.hit[w]);
                    }
                    worst = std::max(worst, std::fabs(g - p.gain[b]));
                }
            }
            return true;
        });
        CHECK(want.size() == 129 && count == 129 && found == want.size());
        CHECK_NEAR(worst, 0.0, 1e-12);
    }
    // Paris の式: 反射率の角度の積分が、元の吸音率に戻る
    for (double a : { 0.02, 0.3, 0.8, 0.94 }) {
        const double z = zetaFromRandomIncidence(a);
        double sum = 0;
        for (int i = 0; i < 20000; ++i) {
            const double t = (i + 0.5) * kPi / 2 / 20000, R = (z * std::cos(t) - 1) / (z * std::cos(t) + 1);
            sum += (1 - R * R) * std::sin(2 * t) * kPi / 2 / 20000;
        }
        CHECK_NEAR(sum, a, 1e-6);
        CHECK(z > 1.56);
    }
    CHECK(randomIncidenceAbsorption(zetaFromRandomIncidence(1.0)) < 0.952);
    // 使えない入力
    const auto none = [](const ImagePath &) { return true; };
    double outside[3] = { 3.2, 1, 1 };
    CHECK(!forEachImage(r, s, outside, 1, 10, none));
    s.aim[0] = s.aim[1] = s.aim[2] = 0;
    CHECK(!forEachImage(r, s, at, 1, 10, none));
}

void testHead()
{
    SphericalHead h;
    const double ac = h.radius / h.soundSpeed;
    for (double mu : { 1.0, 0.5, 0.0, -0.7, -1.0 }) {
        // 低い周波数: 1 + 1.5 j ka cosθ (剛な球の双極子の項)
        const double f = 5.0, x = 2 * kPi * f * ac;
        const C v = h.response(f, mu);
        CHECK_NEAR(v.imag(), 1.5 * x * mu, 1e-4 * x + 2e-6);
        CHECK_NEAR(v.real(), 1.0, 2 * x * x);
    }
    CHECK_NEAR(std::abs(h.response(0, 1) - C(1, 0)), 0.0, 1e-15);
    // 高い周波数で正面から: 壁と同じ 2 倍。時刻は a/c だけ早い
    CHECK_NEAR(std::abs(h.response(20000, 1)), 2.0, 0.02);
    const auto delay = [&](double f, double mu) {
        return -std::arg(h.response(f + 5, mu) / h.response(f - 5, mu)) / (2 * kPi * 10);
    };
    CHECK_REL(delay(20000, 1), -ac, 0.01);
    CHECK_REL(delay(20000, 0.5), -ac * 0.5, 0.02);
    // 陰では、表面に沿って回り込む分だけ遅れる。波は光の速さより少し遅い (回折) ので、幾何の値より大きい
    const double shade = std::cos(150 * kPi / 180), creep = ac * kPi / 3;
    CHECK(delay(12000, shade) > creep && delay(12000, shade) < 1.15 * creep);
    CHECK_REL(h.arrival(shade), creep, 1e-12);
    CHECK_REL(h.arrival(1), -ac, 1e-12);
    // 真後ろは「明るい点」。同じ陰の側でも 150° より大きい
    CHECK(std::abs(h.response(4000, -1)) > 1.5 * std::abs(h.response(4000, shade)));
    double l[3], r[3];
    h.earDirection(0, l);
    h.earDirection(1, r);
    CHECK(l[1] > 0.9 && r[1] < -0.9 && l[0] < 0 && l[0] == r[0] && l[2] == 0);
}

// 近い点音源の、球の表面の音圧
void testNearHead()
{
    const SphericalHead h;
    const double a = h.radius;
    double worst = 0;
    // 遠ければ平面波
    for (double f : { 100.0, 1000.0, 8000.0, 20000.0 }) for (double mu : { 1.0, 0.3, -0.6, -1.0 })
        worst = std::max(worst, std::abs(h.response(f, mu, 5000.0) - h.response(f, mu)));
    CHECK(worst < 2e-3);
    // 0 Hz の極限は閉じた式 (t = a/r、s = √(1 − 2tμ + t²)): 2/s − ln((s + t − μ)/(1 − μ))/t
    worst = 0;
    for (double t : { 0.1, 0.5, 0.8, 0.95 }) for (double mu : { 0.99, 0.5, 0.0, -0.5, -1.0 }) {
        const double s = std::sqrt(1 - 2 * t * mu + t * t), want = 2 / s - std::log((s + t - mu) / (1 - mu)) / t;
        worst = std::max(worst, std::fabs(std::abs(h.response(0, mu, a / t)) / want - 1));
    }
    std::printf("near head, static: %.1e\n", worst);
    CHECK(worst < 1e-6);
    // 高い音で正面から: 距離 r − a の壁で 2 倍
    CHECK_REL(std::abs(h.response(40000, 1, 2 * a)), 2 * 2.0, 0.02);
    // 剛な表面の積分方程式: 球の中の点では、音源の音と表面の音圧が作る音が打ち消し合う。
    // 音源と点を z 軸に置く。∮ p ∂G/∂n dS = −(音源の音)、G = e^{−jkR}/(4πR)
    worst = 0;
    for (double f : { 200.0, 1500.0, 5000.0 }) for (double r : { 1.15 * a, 2 * a, 6 * a }) for (double y : { 0.0, 0.5 * a, -0.6 * a }) {
        const double k = 2 * kPi * f / h.soundSpeed;
        const int n = 6000;
        C sum(0, 0);
        for (int i = 0; i < n; ++i) {
            const double mu = -1 + (i + 0.5) * 2 / n, R = std::sqrt(a * a + y * y - 2 * a * y * mu);
            const C p = h.response(f, mu, r) * std::polar(1 / r, -k * r);
            const C slope = -(C(0, k) + 1 / R) * std::polar(1 / (4 * kPi * R), -k * R) * (a - y * mu) / R;
            sum += p * slope * 2.0 * kPi * a * a * 2.0 / double(n);
        }
        const C direct = std::polar(1 / (r - y), -k * (r - y));
        worst = std::max(worst, std::abs(sum + direct) / std::abs(direct));
    }
    std::printf("near head, null field inside: %.1e\n", worst);
    CHECK(worst < 1e-3);
    // 波面の時刻: 遠ければ平面波、見える所は直線、陰は接線と円弧。境目でつながる
    CHECK_NEAR(h.arrival(0.4, 1e5), h.arrival(0.4), 1e-9);
    CHECK_NEAR(h.arrival(-0.4, 1e5), h.arrival(-0.4), 1e-9);
    CHECK_REL(h.arrival(1, 0.2), -a / 343, 1e-12);
    CHECK_NEAR(h.arrival(a / 0.2 + 1e-9, 0.2), h.arrival(a / 0.2 - 1e-9, 0.2), 1e-10);
    CHECK_REL(h.arrival(-1, 0.2), (std::sqrt(0.04 - a * a) + a * (kPi - std::acos(a / 0.2)) - 0.2) / 343, 1e-12);
}

// 耳元の音源を室の計算に通す
void testNearRender()
{
    ShoeboxRoom dead;
    for (int k = 0; k < 3; ++k) dead.size[k] = 10;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) dead.alpha[w][b] = 1;
    const double mid[3] = { 5, 5, 5 };
    SpatialRirConfig q;
    q.format = SpatialFormat::Binaural;
    q.maxOrder = 0;
    q.durationSeconds = 0.03;
    q.facing_deg = 40;
    double ear[2][3];
    q.head.earDirection(0, ear[0]);
    q.head.earDirection(1, ear[1]);
    for (double r : { 0.095, 0.12, 0.2, 0.5, 1.5 }) for (double late : { 0.0, 0.002 }) {
        double worst = 0;
        for (double az = 0; az < 360; az += 30) {
            std::vector<IsmSource> one(1);
            const double rad = az * kPi / 180, turn = rad + 40 * kPi / 180, d[3] = { std::cos(rad) * 0.8, std::sin(rad) * 0.8, 0.6 };
            one[0].delaySeconds = late;
            one[0].pos[0] = 5 + r * 0.8 * std::cos(turn);
            one[0].pos[1] = 5 + r * 0.8 * std::sin(turn);
            one[0].pos[2] = 5 + r * 0.6;
            const AcousticResult<SpatialRir> x = renderSpatialRir(dead, one, mid, q);
            CHECK_NEAR(x.value().nearestMeters, r, 1e-9);
            for (std::size_t e = 0; e < 2; ++e) for (double hz : { 125.0, 1000.0, 4000.0, 10000.0 }) {
                const C want = q.head.response(hz, dot3(d, ear[e]), r) / r * std::polar(1.0, -2 * kPi * hz * (r / 343.0 + late));
                const C other = q.head.response(hz, dot3(d, ear[1 - e]), r) / r;
                worst = std::max(worst, std::abs(transfer(x.value().rir.channels[e], hz, 48000) - want) / std::max(std::abs(want), std::abs(other)));
            }
        }
        std::printf("near source at %.3f m, delay %g s: %.4f\n", r, late, worst);
        // 耳に数 cm では、時刻 0 より前にはみ出す波形の裾が切れる。発火を遅らせれば切れない
        CHECK(worst < (late > 0 ? 0.005 : r < 0.1 ? 0.15 : r < 0.15 ? 0.04 : 0.01));
    }
}

void testAmbisonics()
{
    unsigned seed = 5;
    double worst = 0, about = 0;
    for (int n = 0; n < 200; ++n) {
        double a[3], b[3];
        for (int k = 0; k < 3; ++k) { a[k] = testutil::lcgUniform(seed); b[k] = testutil::lcgUniform(seed); }
        const double la = std::sqrt(dot3(a, a)), lb = std::sqrt(dot3(b, b));
        for (int k = 0; k < 3; ++k) { a[k] /= la; b[k] /= lb; }
        double ya[16], yb[16];
        ambisonicGains(a, 3, ya);
        ambisonicGains(b, 3, yb);
        const double u = dot3(a, b), legendre[4] = { 1, u, 1.5 * u * u - 0.5, 2.5 * u * u * u - 1.5 * u };
        for (int l = 0; l <= 3; ++l) {
            double s = 0;
            for (int m = -l; m <= l; ++m) s += ya[l * l + l + m] * yb[l * l + l + m];
            worst = std::max(worst, std::fabs(s - legendre[l]));
        }
        // 方位 φ の関数は、φ = 0 の値に cos mφ (m ≥ 0)、sin |m|φ (m < 0)。符号は正から
        const double phi = std::atan2(a[1], a[0]), q = std::hypot(a[0], a[1]);
        const double flat[3] = { q, 0, a[2] };
        double y0[16];
        ambisonicGains(flat, 3, y0);
        for (int l = 1; l <= 3; ++l) for (int m = 0; m <= l; ++m) {
            about = std::max(about, std::fabs(ya[l * l + l + m] - y0[l * l + l + m] * std::cos(m * phi)));
            if (m) about = std::max(about, std::fabs(ya[l * l + l - m] - y0[l * l + l + m] * std::sin(m * phi)));
        }
    }
    CHECK_NEAR(worst, 0.0, 1e-13);
    CHECK_NEAR(about, 0.0, 1e-13);
    const double up[3] = { std::cos(1.2), 0, std::sin(1.2) };
    double y[16];
    ambisonicGains(up, 3, y);
    for (int l = 1; l <= 3; ++l) for (int m = 1; m <= l; ++m) CHECK(y[l * l + l + m] > 0);
}

void testSpeakers()
{
    unsigned seed = 9;
    for (SpatialFormat f : { SpatialFormat::Surround51, SpatialFormat::Surround222 }) {
        const bool flat = f == SpatialFormat::Surround51;
        const SpeakerPanner s(f);
        CHECK(s.size() == (flat ? 6u : 24u) && spatialChannelNames(f).size() == s.size());
        std::vector<double> g(s.size()), h(s.size());
        double power = 0, lost = 0, low = 0;
        int most = 0;
        for (int n = 0; n < 4000; ++n) {
            double d[3];
            for (int k = 0; k < 3; ++k) d[k] = testutil::lcgUniform(seed);
            if (flat) d[2] = 0;
            const double len = std::sqrt(dot3(d, d));
            for (int k = 0; k < 3; ++k) d[k] /= len;
            s.gains(d, g.data());
            double sum = 0, back[3] = { 0, 0, 0 };
            int on = 0;
            for (std::size_t i = 0; i < s.size(); ++i) {
                sum += g[i] * g[i];
                on += g[i] > 1e-12;
                low = std::min(low, s.isLfe(i) ? -std::fabs(g[i]) : g[i]);
                for (int k = 0; k < 3; ++k) back[k] += g[i] * s.direction(i)[k];
            }
            most = std::max(most, on);
            power = std::max(power, std::fabs(sum - 1));
            lost = std::max(lost, 1 - dot3(back, d) / std::sqrt(dot3(back, back)));
        }
        // 三角形の重なりやすき間があると、向きが少し動いただけで利得が飛ぶ
        double jump = 0;
        for (int path = 0; path < 60; ++path) for (int i = 0; i <= 6000; ++i) {
            const double az = 2 * kPi * i / 6000 + path, el = flat ? 0 : (path * 0.05 - 1.5) + 0.04 * std::sin(3 * az);
            const double d[3] = { std::cos(el) * std::cos(az), std::cos(el) * std::sin(az), std::sin(el) };
            g.swap(h);
            s.gains(d, g.data());
            for (std::size_t q = 0; i > 0 && q < s.size(); ++q) jump = std::max(jump, std::fabs(g[q] - h[q]));
        }
        CHECK_NEAR(power, 0.0, 1e-12);
        CHECK_NEAR(lost, 0.0, 1e-12);
        CHECK(most == (flat ? 2 : 3) && low >= 0);
        std::printf("largest step %.4f\n", jump);
        CHECK(jump < 0.01);
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s.isLfe(i)) continue;
            s.gains(s.direction(i), g.data());
            CHECK_NEAR(g[i], 1.0, 1e-9);
        }
    }
    // 上を向く音も、5.1 では水平に倒して鳴らす
    const double upLeft[3] = { std::cos(kPi / 6) * 0.2, 0.5 * 0.2, std::sqrt(1 - 0.04) };
    double q[6];
    SpeakerPanner(SpatialFormat::Surround51).gains(upLeft, q);
    CHECK_NEAR(q[0], 1.0, 1e-9);
}

void testRender()
{
    ShoeboxRoom r = room345();
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = 0.1 + 0.05 * w + 0.04 * (b % 3);
    std::vector<IsmSource> two(2);
    two[0].pos[0] = 0.7; two[0].pos[1] = 1.1; two[0].pos[2] = 1.9;
    two[1].pos[0] = 2.2; two[1].pos[1] = 0.5; two[1].pos[2] = 0.8;
    two[1].gain = 0.6; two[1].delaySeconds = 0.0041;
    const double at[3] = { 2.5, 3.6, 0.4 };
    SpatialRirConfig c;
    c.maxOrder = 2;
    c.durationSeconds = 0.08;
    c.facing_deg = 25;
    SphericalHead head = c.head;
    head.soundSpeed = r.soundSpeed;
    double ear[2][3];
    head.earDirection(0, ear[0]);
    head.earDirection(1, ear[1]);
    const double rad = 25 * kPi / 180;
    const SpeakerPanner panner(SpatialFormat::Surround222);
    for (SpatialFormat f : { SpatialFormat::Mono, SpatialFormat::Binaural, SpatialFormat::Ambisonics2, SpatialFormat::Surround222 }) {
        c.format = f;
        const AcousticResult<SpatialRir> got = renderSpatialRir(r, two, at, c);
        CHECK(got.success());
        const AudioBuffer &x = got.value().rir;
        CHECK(x.channelCount() == spatialChannelNames(f).size() && got.value().paths == 50 && got.value().maxOrder == 2
              && !got.value().shortened);
        double worst = 0, scale = 0;
        // 帯域の中心では、その帯域の反射率だけが効く
        for (int b = 0; b < 7; ++b) {
            const double hz = kIsmBandHz[b];
            std::vector<C> want(x.channelCount(), C(0, 0));
            for (const IsmSource &s : two) forEachImage(r, s, at, 2, 1000, [&](const ImagePath &p) {
                const C v = p.gain[b] * std::polar(1.0, -2 * kPi * hz * p.delaySeconds);
                const double d[3] = { std::cos(rad) * p.from[0] + std::sin(rad) * p.from[1],
                                      std::cos(rad) * p.from[1] - std::sin(rad) * p.from[0], p.from[2] };
                double g[24];
                if (f == SpatialFormat::Ambisonics2) ambisonicGains(d, 2, g);
                if (f == SpatialFormat::Surround222) panner.gains(d, g);
                for (std::size_t ch = 0; ch < want.size(); ++ch)
                    want[ch] += f == SpatialFormat::Mono ? v
                              : f == SpatialFormat::Binaural ? v * head.response(hz, dot3(d, ear[ch])) : v * g[ch];
                return true;
            });
            for (std::size_t ch = 0; ch < want.size(); ++ch) {
                worst = std::max(worst, std::abs(transfer(x.channels[ch], hz, 48000) - want[ch]));
                scale = std::max(scale, std::abs(want[ch]));
            }
        }
        std::printf("format %d: worst %.2e of %.3f\n", int(f), worst, scale);
        CHECK(worst < (f == SpatialFormat::Binaural ? 1e-2 : 2e-3) * scale);
    }
    // 耳の応答の表 (1° ごと) の間も、4 kHz まで 0.6% で合う
    ShoeboxRoom dead;
    for (int k = 0; k < 3; ++k) dead.size[k] = 10;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) dead.alpha[w][b] = 1;
    const double mid[3] = { 5, 5, 5 };
    SpatialRirConfig q;
    q.format = SpatialFormat::Binaural;
    q.maxOrder = 0;
    q.durationSeconds = 0.03;
    double worst = 0;
    for (double az = 0.5; az < 360; az += 7.3) {
        std::vector<IsmSource> one(1);
        const double a = az * kPi / 180, d[3] = { std::cos(a), std::sin(a), 0 };
        for (int k = 0; k < 3; ++k) one[0].pos[k] = 5 + 3 * d[k];
        const AcousticResult<SpatialRir> x = renderSpatialRir(dead, one, mid, q);
        for (double hz : { 250.0, 1000.0, 4000.0 }) {
            const C want = q.head.response(hz, dot3(d, ear[1])) / 3.0 * std::polar(1.0, -2 * kPi * hz * 3 / 343.0);
            worst = std::max(worst, std::abs(transfer(x.value().rir.channels[1], hz, 48000) / want - 1.0));
        }
    }
    CHECK(worst < 0.006);
    // 頭の大きさかサンプリング周波数を変えたら、使い回しの表も作り直す
    for (int k = 0; k < 3; ++k) {
        SpatialRirConfig v = q;
        if (k == 1) v.head.radius = 0.06;
        if (k == 2) v.sampleRateHz = 96000;
        std::vector<IsmSource> one(1);
        one[0].pos[0] = 5; one[0].pos[1] = 8; one[0].pos[2] = 5;
        const AcousticResult<SpatialRir> x = renderSpatialRir(dead, one, mid, v);
        const C want = v.head.response(1000, std::cos(190 * kPi / 180)) / 3.0 * std::polar(1.0, -2 * kPi * 1000 * 3 / 343.0);
        CHECK(std::abs(transfer(x.value().rir.channels[1], 1000, v.sampleRateHz) / want - 1.0) < 0.006);
    }
    // 直接音の時刻。遅い方の音源の遅延も入る
    c.format = SpatialFormat::Mono;
    const AcousticResult<SpatialRir> got = renderSpatialRir(r, two, at, c);
    const double d0 = std::sqrt(1.8 * 1.8 + 2.5 * 2.5 + 1.5 * 1.5) / 340.0;
    CHECK_NEAR(got.value().directSeconds, d0, 1e-12);
    // 経路の上限で縮める。中止
    c.maxOrder = -1;
    c.durationSeconds = 1.0;
    c.maxPaths = 20000;
    const AcousticResult<SpatialRir> cut = renderSpatialRir(r, two, at, c);
    CHECK(cut.success() && cut.value().shortened && cut.value().paths < 24000 && cut.value().paths > 16000);
    CHECK(!renderSpatialRir(r, two, at, c, [](double) { return false; }).success());
    c.sampleRateHz = 8000;
    CHECK(!renderSpatialRir(r, two, at, c).success());
    // 長さを任せると、残響時間の見込みから決まる。Eyring: V = 34.658, S = 65.14
    ShoeboxRoom e = room345();
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) e.alpha[w][b] = 0.2;
    const double want = 24 * std::log(10.0) / 340.0 * 34.658 / (-65.14 * std::log(0.8));
    CHECK_REL(eyringTime(e, 3), want, 1e-9);
    ShoeboxRoom damp = e;
    damp.airDbPerM[3] = 0.1;
    CHECK_REL(eyringTime(damp, 3), 1 / (1 / want + 0.1 * 340 / 60), 1e-9);   // 空気だけなら 60 dB / (0.1 dB/m・c)
    // 鏡面反射だけの減衰。空気吸収だけなら 60 dB / (0.1 dB/m・c)。壁の吸音は、
    // 鏡像を 1 つずつ足したエネルギーの減り方と比べる
    ShoeboxRoom hard;
    hard.soundSpeed = 340.0;
    hard.airDbPerM[3] = 0.1;
    CHECK_REL(specularDecayTime(hard, 3, 60.0), 60 / (0.1 * 340), 1e-6);
    CHECK_REL(specularDecayTime(hard, 3, 30.0), 30 / (0.1 * 340), 1e-6);
    for (int angle = 0; angle < 2; ++angle) {
        ShoeboxRoom u = room345();
        const double face[6] = { 0.1, 0.3, 0.25, 0.25, 0.5, 0.15 };
        for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) u.alpha[w][b] = face[w];
        u.airDbPerM[3] = 0.005;
        u.angleDependent = angle == 1;
        const double t[2] = { specularDecayTime(u, 3, 10.0), specularDecayTime(u, 3, 35.0) };
        double late[2] = { 0.0, 0.0 };
        IsmSource s;
        for (int k = 0; k < 3; ++k) s.pos[k] = 0.4 * u.size[k];
        const double rc[3] = { 0.7 * u.size[0], 0.55 * u.size[1], 0.3 * u.size[2] };
        forEachImage(u, s, rc, -1, 340.0 * 2.0 * t[1], [&](const ImagePath &q) {
            for (int i = 0; i < 2; ++i) if (q.delaySeconds > t[i]) late[i] += q.gain[3] * q.gain[3];
            return true;
        });
        // 角度依存の壁では、すれすれの向きの少数の鏡像が残るので、ばらつきが大きい
        CHECK_NEAR(10 * std::log10(late[0] / late[1]), 25.0, angle ? 1.2 : 0.3);
    }
    c = SpatialRirConfig();
    c.maxPaths = 100000000;
    c.maxOrder = 1;
    const AcousticResult<SpatialRir> self = renderSpatialRir(e, std::vector<IsmSource>(1, two[0]), at, c);
    CHECK_NEAR(double(self.value().rir.sampleCount()) / 48000, specularDecayTime(e, 3, 60.0) + d0, 1e-4);
}

// 壁の散乱。鏡面反射の音を減らし、同じだけを向きと時刻のばらついた音に移す
void testScattering()
{
    // 天井と床だけが吸う平たい室。鏡面反射だけだと、壁の間を往復する音が長く残る
    ShoeboxRoom r;
    r.size[0] = 9.7; r.size[1] = 7.1; r.size[2] = 4.3;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = w < 4 ? 0.05 : 0.5;
    for (int b = 0; b < kIsmBands; ++b) r.airDbPerM[b] = 0.002;
    std::vector<IsmSource> s(1);
    s[0].pos[0] = 2.3; s[0].pos[1] = 1.7; s[0].pos[2] = 1.4;
    const double at[3] = { 6.9, 4.4, 1.9 };
    SpatialRirConfig c;
    c.format = SpatialFormat::Ambisonics1;
    const double T = eyringTime(r, 3), direct = std::sqrt(4.6 * 4.6 + 2.7 * 2.7 + 0.5 * 0.5) / 343.0;
    const auto energy = [](const AudioBuffer &x, std::size_t ch, double from, double to) {
        double e = 0;
        for (std::size_t i = std::size_t(from * 48000); i < std::size_t(to * 48000) && i < x.sampleCount(); ++i)
            e += x.channels[ch][i] * x.channels[ch][i];
        return e;
    };
    // エネルギーの減り方から 60 dB の時間。from〜to を 2 つに割った比
    const auto decay = [&](const AudioBuffer &x, double from, double to) {
        const double h = 0.5 * (to - from);
        return 6.0 * h / std::log10(energy(x, 0, from, from + h) / energy(x, 0, from + h, to));
    };
    c.durationSeconds = 2.2 * T;
    const AcousticResult<SpatialRir> none = renderSpatialRir(r, s, at, c);
    const double t0 = decay(none.value().rir, 0.4 * T, 1.2 * T);
    ShoeboxRoom u = r;
    for (int b = 0; b < kIsmBands; ++b) u.setScatter(b, 0.4);
    const AcousticResult<SpatialRir> some = renderSpatialRir(u, s, at, c);
    const AudioBuffer &x = some.value().rir;
    const double t1 = decay(x, 0.6 * T, 1.6 * T);
    std::printf("Eyring %.3f, specular %.3f, scattered %.3f; paths %zu / %zu\n", T, t0, t1, none.value().paths, some.value().paths);
    CHECK(t0 > 1.4 * T);
    CHECK_REL(t1, T, 0.06);
    CHECK(some.value().paths < none.value().paths / 2);                            // 鏡像は途中まで
    // 後期は、どの向きからも同じだけ来る: 8 の字の 3 つのチャネルは W の 1/3 ずつ
    const double e0 = energy(x, 0, 0.6 * T, 1.6 * T);
    for (std::size_t ch = 1; ch < 4; ++ch) CHECK_REL(energy(x, ch, 0.6 * T, 1.6 * T) / e0, 1.0 / 3.0, 0.06);
    // 上下・左右・前後のどちらかに偏れば、W との積の和が 0 から離れる
    for (std::size_t ch = 1; ch < 4; ++ch) {
        double w = 0;
        for (std::size_t i = std::size_t(0.6 * T * 48000); i < std::size_t(1.6 * T * 48000); ++i) w += x.channels[0][i] * x.channels[ch][i];
        CHECK_NEAR(w / e0, 0.0, 0.04);
    }
    // 後期の強さは拡散音場の式 p² = 4πc/V・e^{−13.8 t/T} (1 m で 1 の音源) を、帯域の重みを
    // 除いて見る。全帯域が同じ吸音なので、白色のインパルスの列のエネルギーの和になる
    const double k = 6 * std::log(10.0) / T, V = 9.7 * 7.1 * 4.3;
    const auto field = [&](double from, double to) { return 4 * kPi * 343 / V / k * (std::exp(-k * from) - std::exp(-k * to)); };
    CHECK_REL(e0, field(0.6 * T, 1.6 * T), 0.10);
    // 鏡像を並べ終わる所 (0.4 では 0.96 T 付近) の前後で、強さが途切れない
    const double join = 4 * V / (2 * (9.7 * 7.1 + 7.1 * 4.3 + 9.7 * 4.3)) / 343 * std::log(1e-4) / std::log(0.6);
    const double before = energy(x, 0, join - 0.1, join) / field(join - 0.1, join), after = energy(x, 0, join, join + 0.1) / field(join, join + 0.1);
    std::printf("join at %.3f s: %.3f / %.3f\n", join, before, after);
    CHECK(std::fabs(before - 1) < 0.12 && std::fabs(after - 1) < 0.12);
    // 鏡像は、鏡面反射が 1e-4 に減るまで
    CHECK_REL(double(some.value().paths), 4 * kPi / 3 * std::pow(343 * join, 3) / V, 0.1);
    // カージオイドの音源が全方向に出すエネルギーは、無指向の 1/3
    std::vector<IsmSource> card = s;
    for (double &q : card[0].a) q = 0.5;
    card[0].aim[0] = 1;
    const AcousticResult<SpatialRir> half = renderSpatialRir(u, card, at, c);
    CHECK_REL(energy(half.value().rir, 0, 0.6 * T, 1.6 * T) / e0, 1.0 / 3.0, 0.05);
    // 経路の上限で鏡像をやめても、長さはそのままで、後期の強さも変わらない
    c.maxPaths = 2000;
    const AcousticResult<SpatialRir> few = renderSpatialRir(u, s, at, c);
    CHECK(!few.value().shortened && few.value().paths < 2400 && few.value().rir.sampleCount() == x.sampleCount());
    CHECK_REL(energy(few.value().rir, 0, 0.6 * T, 1.6 * T), field(0.6 * T, 1.6 * T), 0.10);
    c.maxPaths = SpatialRirConfig().maxPaths;
    // 回数で切ったら、後期は無音
    c.maxOrder = 1;
    const AcousticResult<SpatialRir> once = renderSpatialRir(u, s, at, c);
    CHECK(energy(once.value().rir, 0, 0.6 * T, 1.6 * T) < 1e-9 * e0);
    c.maxOrder = -1;
    // 直接音は変わらない
    const double d = energy(x, 0, direct - 0.0005, direct + 0.0005);
    CHECK_REL(energy(none.value().rir, 0, direct - 0.0005, direct + 0.0005), d, 1e-9);
    // 1 回目の反射だけで見る: 残る分 1 − s と移る分 s の和は、元と同じ
    ShoeboxRoom one = r;
    one.size[0] = 400; one.size[1] = 400; one.size[2] = 400;                       // 1 次の反射 6 本が離れる
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) one.alpha[w][b] = 0.2;
    for (int b = 0; b < kIsmBands; ++b) one.airDbPerM[b] = 0;
    s[0].pos[0] = 100; s[0].pos[1] = 140; s[0].pos[2] = 170;
    const double far[3] = { 210, 250, 260 };
    c.format = SpatialFormat::Mono;
    c.maxOrder = 1;
    c.durationSeconds = 4;
    const AcousticResult<SpatialRir> a = renderSpatialRir(one, s, far, c);
    for (int b = 0; b < kIsmBands; ++b) one.setScatter(b, 0.25);
    const AcousticResult<SpatialRir> q = renderSpatialRir(one, s, far, c);
    CHECK_REL(energy(q.value().rir, 0, 0, 4), energy(a.value().rir, 0, 0, 4), 0.01);
    double peak[2] = { 0, 0 };
    forEachImage(one, s[0], far, 1, 1e4, [&](const ImagePath &p) {
        if (p.order != 1 || peak[0] > 0) return true;
        const std::size_t i = std::size_t(std::floor(p.delaySeconds * 48000 + 0.5));
        for (std::size_t j = i - 3; j < i + 4; ++j) {
            peak[0] += a.value().rir.channels[0][j] * a.value().rir.channels[0][j];
            peak[1] += q.value().rir.channels[0][j] * q.value().rir.channels[0][j];
        }
        return true;
    });
    CHECK_REL(peak[1] / peak[0], 0.75, 0.01);
    // 全部散乱すると、鏡面反射は残らない。散乱係数の範囲
    for (int b = 0; b < kIsmBands; ++b) u.setScatter(b, 1.0);
    s[0].pos[0] = 2.3; s[0].pos[1] = 1.7; s[0].pos[2] = 1.4;
    c.maxOrder = -1;
    c.durationSeconds = 0;
    const AcousticResult<SpatialRir> full = renderSpatialRir(u, s, at, c);
    CHECK_REL(decay(full.value().rir, 0.2 * T, 1.0 * T), T, 0.08);
    CHECK_NEAR(double(full.value().rir.sampleCount()) / 48000, T + direct, 1e-4);  // 長さは Eyring の式
    // 同じ入力なら同じ結果。モノラルは W と同じ
    c.format = SpatialFormat::Ambisonics1;
    const AcousticResult<SpatialRir> again = renderSpatialRir(u, s, at, c);
    CHECK(again.value().rir.channels[0] == full.value().rir.channels[0]);
    u.setScatter(2, 1.2);
    CHECK(!renderSpatialRir(u, s, at, c).success());
    u.setScatter(2, -0.1);
    CHECK(!renderSpatialRir(u, s, at, c).success());
}

// 面ごとに違う散乱係数
void testScatterPerWall()
{
    const double sc[6] = { 0.0, 0.1, 0.2, 0.3, 0.4, 0.5 };
    ShoeboxRoom r;
    r.size[0] = 400; r.size[1] = 370; r.size[2] = 330;                             // 反射が離れて届く
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = 0.2;
    std::vector<IsmSource> s(1);
    s[0].pos[0] = 100; s[0].pos[1] = 143; s[0].pos[2] = 177;   // 同じ時刻に届く反射が無い位置
    const double at[3] = { 210, 250, 260 };
    SpatialRirConfig c;
    c.format = SpatialFormat::Mono;
    c.maxOrder = 2;
    c.durationSeconds = 5;
    const AcousticResult<SpatialRir> a = renderSpatialRir(r, s, at, c);
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.scatter[w][b] = sc[w];
    const AcousticResult<SpatialRir> q = renderSpatialRir(r, s, at, c);
    // 鏡面反射として残るエネルギーは、当たった面の 1 − s の積
    int seen = 0, good = 0;
    forEachImage(r, s[0], at, 2, 1e4, [&](const ImagePath &p) {
        const std::size_t i = std::size_t(std::floor(p.delaySeconds * 48000 + 0.5));
        double e[2] = { 0, 0 }, want = 1;
        for (std::size_t j = i - 3; j < i + 4; ++j) {
            e[0] += std::pow(a.value().rir.channels[0][j], 2);
            e[1] += std::pow(q.value().rir.channels[0][j], 2);
        }
        int hits = 0;
        for (int w = 0; w < 6; ++w) { want *= std::pow(1 - sc[w], p.hit[w]); hits += p.hit[w]; }
        CHECK(hits == p.order);
        ++seen;
        if (std::fabs(e[1] / e[0] / want - 1) < 0.02) ++good;
        else std::printf("  order %d: %.3f, expected %.3f\n", p.order, e[1] / e[0], want);
        return true;
    });
    std::printf("per wall: %d of %d paths\n", good, seen);
    CHECK(seen == 25 && good == seen);

    // 鏡面反射だけの減り方では、散乱は同じ面の吸音と区別がつかない: 1 − α' = (1 − α)(1 − s)
    r.size[0] = 9.7; r.size[1] = 7.1; r.size[2] = 4.3;
    ShoeboxRoom same = r;
    for (int w = 0; w < 6; ++w) {
        for (int b = 0; b < kIsmBands; ++b) {
            same.alpha[w][b] = 1 - (1 - r.alpha[w][b]) * (1 - sc[w]);
            same.scatter[w][b] = 0;
        }
    }
    CHECK_REL(specularDecayTime(r, 3, 60), specularDecayTime(same, 3, 60), 1e-9);

    // 散乱した音の減り方は、面で違っても Eyring の式
    s[0].pos[0] = 2.3; s[0].pos[1] = 1.7; s[0].pos[2] = 1.4;
    const double in[3] = { 6.9, 4.4, 1.9 };
    for (int w = 0; w < 6; ++w) {
        for (int b = 0; b < kIsmBands; ++b) { r.alpha[w][b] = 0.12; r.scatter[w][b] = sc[w] + 0.2; }
    }
    const double T = eyringTime(r, 3);
    c.maxOrder = -1;
    c.durationSeconds = 2 * T;
    const AcousticResult<SpatialRir> t = renderSpatialRir(r, s, in, c);
    const auto energy = [&](double from, double to) {
        double e = 0;
        for (std::size_t i = std::size_t(from * 48000); i < std::size_t(to * 48000); ++i) e += std::pow(t.value().rir.channels[0][i], 2);
        return e;
    };
    CHECK_REL(6.0 * 0.5 * T / std::log10(energy(0.5 * T, T) / energy(T, 1.5 * T)), T, 0.06);
    r.scatter[4][0] = 1.5;
    CHECK(!renderSpatialRir(r, s, in, c).success());
}

void testMetrics()
{
    // 完全に吸う室では直接音だけ
    ShoeboxRoom r;
    r.size[0] = 20; r.size[1] = 16; r.size[2] = 10;
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = 1.0;
    std::vector<IsmSource> s(1);
    s[0].pos[0] = 15; s[0].pos[1] = 8; s[0].pos[2] = 5;
    const double at[3] = { 10, 8, 5 };
    SpatialRirConfig c;
    AcousticResult<SpatialMetrics> m = spatialMetrics(r, s, at, c, 0.1);
    CHECK(m.success() && m.value().valid);
    CHECK_NEAR(m.value().strength_dB, 20 * std::log10(10.0 / 5.0), 0.02);
    CHECK_NEAR(m.value().lf, 0.0, 1e-9);
    CHECK_NEAR(m.value().iaccEarly, 1.0, 1e-9);
    c.facing_deg = 90;                    // 直接音が横から来ても、5 ms より前は側方に数えない
    m = spatialMetrics(r, s, at, c, 0.0);
    CHECK_NEAR(m.value().lf, 0.0, 1e-9);
    CHECK_NEAR(m.value().lfc, 0.0, 1e-9);
    c.facing_deg = 0;
    // 左の壁だけ反射する: 1 次の反射 1 本。距離 √(25 + 256)、横の成分 16/√281
    for (int b = 0; b < kIsmBands; ++b) r.alpha[3][b] = 0.19;
    m = spatialMetrics(r, s, at, c, 0.0);
    const double e1 = 0.81 / 281, y2 = 256.0 / 281, e0 = 1.0 / 25;
    CHECK_REL(m.value().lf, e1 * y2 / (e0 + e1), 0.02);
    CHECK_REL(m.value().lfc, e1 * std::sqrt(y2) / (e0 + e1), 0.02);
    CHECK(m.value().iaccEarly < 0.99 && m.value().iaccLate == 0.0);
    // 響く室の後期は、両耳の相関が低い
    for (int w = 0; w < 6; ++w) for (int b = 0; b < kIsmBands; ++b) r.alpha[w][b] = 0.15;
    const double off[3] = { 6.3, 5.1, 3.7 };
    m = spatialMetrics(r, s, off, c, 0.4);
    std::printf("late: IACC %.3f / %.3f  LF %.3f LFC %.3f G %.2f\n", m.value().iaccEarly, m.value().iaccLate, m.value().lf,
                m.value().lfc, m.value().strength_dB);
    CHECK(m.value().iaccLate < 0.35 && m.value().iaccEarly > m.value().iaccLate);
    // 拡散音場の強さ: G = 10 log10(100·16π·(1−α)·e^{…}/A + …)。Barron の式と 1.5 dB 以内
    const double v = 3200, surf = 1360, A = -surf * std::log(0.85), T = 24 * std::log(10.0) / 343 * v / A;
    const double rr = std::sqrt(8.7 * 8.7 + 2.9 * 2.9 + 1.3 * 1.3);
    const double barron = 10 * std::log10(100 / (rr * rr) + 31200 * T / v * std::exp(-0.04 * rr / T));
    std::printf("G %.2f, Barron %.2f\n", m.value().strength_dB, barron);
    CHECK_NEAR(m.value().strength_dB, barron, 1.5);
    // 相互相関: 0.5 ms ずれた同じ信号は 1、1 ms を越えるずれは見ない
    std::vector<double> a(4800, 0.0), b(4800, 0.0), far(4800, 0.0);
    unsigned seed = 3;
    for (int i = 1000; i < 3000; ++i) { a[i] = testutil::lcgUniform(seed); b[i + 24] = -2 * a[i]; far[i + 60] = a[i]; }
    CHECK_NEAR(interauralCorrelation(a, b, 48000, 0, 4800), 1.0, 1e-12);
    CHECK(interauralCorrelation(a, far, 48000, 0, 4800) < 0.1);
}

} // namespace

int main()
{
    testModes();
    testReflections();
    testHead();
    testNearHead();
    testNearRender();
    testAmbisonics();
    testSpeakers();
    testRender();
    testScattering();
    testScatterPerWall();
    testMetrics();
    return testutil::summary("spatial");
}
