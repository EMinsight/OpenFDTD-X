// test_arrival_channel.cpp — 到達から受信波形を作る計算の検証。
#include "../../src/acoustics/core/ArrivalChannel.h"
#include "test_common.h"

#include <algorithm>
#include <cmath>
#include <complex>

using namespace ofd::acoustics;

namespace {
const double kPi = 3.14159265358979323846;
typedef std::complex<double> Cplx;

ChannelPath path(double a, double phase, double delay, double loss = 0.0)
{
    ChannelPath p;
    p.amplitude = a; p.phase_rad = phase; p.delay_s = delay; p.loss_np = loss;
    return p;
}
std::size_t peak(const std::vector<double> &v, std::size_t from, std::size_t to)
{
    return std::size_t(std::max_element(v.begin() + long(from), v.begin() + long(to)) - v.begin());
}
} // namespace

int main()
{
    // ── 周波数領域の式と、作った波形のフーリエ変換が一致する (経路ごとの漸化式・吸収・帯域ごとの補間) ──
    {
        ChannelInput in;
        in.sampleRate_Hz = 8000;
        in.low_Hz = 500; in.high_Hz = 3000;
        ChannelRun a, b;
        a.freq_Hz = 800; b.freq_Hz = 2000;
        unsigned seed = 1;
        const auto rnd = [&] { seed = seed * 1103515245u + 12345u; return double((seed >> 16) & 0x7fff) / 32767.0; };
        for (int i = 0; i < 25; ++i) {
            a.paths.push_back(path(0.1 + rnd(), 6.0 * rnd(), 3.0 + 0.2 * rnd(), 2.0 * rnd()));
            b.paths.push_back(path(0.1 + rnd(), 6.0 * rnd(), 3.0 + 0.2 * rnd(), 2.0 * rnd()));
        }
        in.runs = { a, b };
        const AcousticResult<ChannelOutput> r = synthesizeChannel(in);
        CHECK(r.success());
        const ChannelOutput &o = r.value();
        double first = 9, size = 0;
        for (const ChannelRun &q : in.runs)
            for (const ChannelPath &p : q.paths) { first = std::min(first, p.delay_s); size += 0.5 * p.amplitude * p.amplitude; }
        CHECK(o.start_s < first && o.received.empty() && o.envelope.size() == o.impulse.size());
        for (double f : { 520.0, 801.7, 1234.5, 1999.0, 2990.0 }) {
            Cplx sum(0, 0);
            for (std::size_t i = 0; i < o.impulse.size(); ++i) sum += o.impulse[i] * std::polar(1.0, -2 * kPi * f * double(i) / 8000.0);
            const Cplx want = channelResponse(in.runs, f, o.start_s);
            CHECK_NEAR(std::abs(sum - want) / std::sqrt(size), 0.0, 2e-3);
        }
        for (double f : { 200.0, 3400.0 }) {           // 帯域の外
            Cplx sum(0, 0);
            for (std::size_t i = 0; i < o.impulse.size(); ++i) sum += o.impulse[i] * std::polar(1.0, -2 * kPi * f * double(i) / 8000.0);
            CHECK(std::abs(sum) < 2e-3);
        }
        // 実行した周波数では、その実行の値だけ。間は対数周波数で半分ずつ
        CHECK_NEAR(std::abs(channelResponse(in.runs, 800) - channelResponse({ a }, 800)), 0.0, 1e-9);
        CHECK_NEAR(std::abs(channelResponse(in.runs, 2000) - channelResponse({ b }, 2000)), 0.0, 1e-9);
        const double mid = std::sqrt(800.0 * 2000.0);
        CHECK_NEAR(std::abs(channelResponse(in.runs, mid) - 0.5 * (channelResponse({ a }, mid) + channelResponse({ b }, mid))), 0.0, 1e-9);
        // 端の外側は端の実行のまま
        CHECK_NEAR(std::abs(channelResponse(in.runs, 600) - channelResponse({ a }, 600)), 0.0, 1e-12);
        CHECK_NEAR(std::abs(channelResponse(in.runs, 2900) - channelResponse({ b }, 2900)), 0.0, 1e-12);
    }

    // ── 位相は全部の周波数に付く。90° の経路も消えない ──
    for (double phase : { 0.0, 0.5 * kPi, kPi, -0.7 }) {
        ChannelInput in;
        in.sampleRate_Hz = 48000;
        in.low_Hz = 2000; in.high_Hz = 5000;
        in.pulse = ChannelPulse::Tone;
        in.tone_Hz = 3500; in.pulse_s = 0.050;
        ChannelRun run;
        run.freq_Hz = 3500;
        run.paths = { path(0.25, phase, 2.0) };
        in.runs = { run };
        const AcousticResult<ChannelOutput> r = synthesizeChannel(in);
        CHECK(r.success());
        const ChannelOutput &o = r.value();
        double worst = 0, level = 0;
        for (std::size_t i = 0; i < o.received.size(); ++i) {
            const double t = o.start_s + double(i) / 48000 - 2.0;
            if (t < 0.02 || t > 0.03) continue;        // パルスの中ほど
            worst = std::max(worst, std::fabs(o.received[i] - 0.25 * std::sin(2 * kPi * 3500 * t + phase)));
            level = std::max(level, std::fabs(o.envelope[i] - 0.25));
        }
        CHECK(worst < 1e-3);
        CHECK(level < 1e-3);
        // パルスの前と後ろ
        for (std::size_t i = 0; i < o.received.size(); ++i) {
            const double t = o.start_s + double(i) / 48000 - 2.0;
            if (t < -0.004 || t > 0.054) CHECK(std::fabs(o.received[i]) < 0.01);
        }
    }

    // ── インパルス応答の包絡の頂点は、経路の振幅 ──
    {
        ChannelInput in;
        in.sampleRate_Hz = 48000;
        in.low_Hz = 2000; in.high_Hz = 5000;
        ChannelRun run;
        run.freq_Hz = 3500;
        run.paths = { path(0.25, 0.5 * kPi, 2.0) };
        in.runs = { run };
        const AcousticResult<ChannelOutput> r = synthesizeChannel(in);
        CHECK(r.success());
        const std::vector<double> &e = r.value().envelope;
        const std::size_t top = peak(e, 0, e.size());
        CHECK_NEAR(e[top], 0.25, 1e-3);
        CHECK_NEAR(r.value().start_s + double(top) / 48000, 2.0, 1.1e-5);
    }

    // ── 海面で反射した像 (Lloyd の鏡): 直接波 1/r1、海面反射 −1/r2 ──
    {
        const double c = 1500, range = 200, zs = 30, zr = 50;
        const double r1 = std::hypot(range, zr - zs), r2 = std::hypot(range, zr + zs);
        ChannelRun run;
        run.freq_Hz = 10000;
        run.paths = { path(1 / r1, 0, r1 / c), path(1 / r2, kPi, r2 / c) };
        run.paths[1].surface = 1;
        for (double f : { 3000.0, 10000.0 }) {
            const Cplx want = std::polar(1 / r1, -2 * kPi * f * r1 / c) - std::polar(1 / r2, -2 * kPi * f * r2 / c);
            CHECK_NEAR(std::abs(channelResponse({ run }, f) - want), 0.0, 1e-12);
        }
        ChannelInput in;
        in.runs = { run };
        in.sampleRate_Hz = 96000;
        in.low_Hz = 5000; in.high_Hz = 15000;
        in.pulse = ChannelPulse::Chirp; in.pulse_s = 0.020;
        const AcousticResult<ChannelOutput> r = synthesizeChannel(in);
        CHECK(r.success());
        const std::vector<double> &m = r.value().compressed;
        const double start = r.value().start_s, gap = (r2 - r1) / c;
        const std::size_t p1 = peak(m, 0, std::size_t((r1 / c + gap / 2 - start) * 96000));
        const std::size_t p2 = peak(m, std::size_t((r1 / c + gap / 2 - start) * 96000), m.size());
        CHECK_NEAR(start + double(p1) / 96000, r1 / c, 1.1e-5);
        CHECK_NEAR(start + double(p2) / 96000, r2 / c, 1.1e-5);
        CHECK_NEAR(m[p1] * r1, 1.0, 0.03);              // 隣の副極が重なる分だけずれる
        CHECK_NEAR(m[p2] * r2, 1.0, 0.03);
        // パルス圧縮をしない包絡は、2 つの到達が重なって分かれない
        CHECK(gap < in.pulse_s);

        const ChannelSummary s = summarizeChannel(run);
        const double e1 = 1 / (r1 * r1), e2 = 1 / (r2 * r2);
        CHECK(s.paths.size() == 2 && s.paths[1].surface == 1);
        CHECK_NEAR(s.first_s, r1 / c, 1e-12);
        CHECK_NEAR(s.meanExcess_s, gap * e2 / (e1 + e2), 1e-12);
        CHECK_NEAR(s.rmsSpread_s, gap * std::sqrt(e1 * e2) / (e1 + e2), 1e-12);
        CHECK_NEAR(s.tlIncoherent_dB, -10 * std::log10(e1 + e2), 1e-9);
        CHECK_NEAR(s.tlCoherent_dB, -20 * std::log10(std::abs(channelResponse({ run }, 10000))), 1e-9);
    }

    // ── 海水の吸収: 3.5 kHz で実行した値を 10 kHz へ延ばす。係数は Thorp の式を手で計算した値 [dB/km] ──
    {
        const double at35 = 0.0033 + 0.11 * 12.25 / 13.25 + 44 * 12.25 / 4112.25 + 0.003675;
        const double at10 = 0.0033 + 11.0 / 101.0 + 4400.0 / 4200.0 + 0.03;
        const double km = 5.0;
        ChannelRun run;
        run.freq_Hz = 3500;
        run.paths = { path(1e-3, 0, km / 1.5, at35 * km / 8.685889638) };
        CHECK_NEAR(20 * std::log10(std::abs(channelResponse({ run }, 3500)) / 1e-3), -at35 * km, 1e-6);
        CHECK_NEAR(20 * std::log10(std::abs(channelResponse({ run }, 10000)) / 1e-3), -at10 * km, 1e-6);
        CHECK_NEAR(summarizeChannel(run).tlIncoherent_dB, 60 + at35 * km, 1e-6);
    }

    // ── 受波点を挟む 2 本の射線は 1 つの経路 ──
    {
        ChannelRun run;
        run.freq_Hz = 3500;
        run.paths = { path(0.3, 1.0, 2.0000002), path(0.7, 1.0, 2.0000001), path(0.5, 1.0, 2.0000001), path(0.4, 1.0, 2.01) };
        run.paths[0].launch_deg = 10; run.paths[1].launch_deg = 20;
        run.paths[2].bottom = 1;                       // 反射の回数が違えば別の経路
        const ChannelSummary s = summarizeChannel(run);
        CHECK(s.paths.size() == 3);
        double most = 0, launch = 0;
        for (const ChannelPath &p : s.paths)
            if (p.amplitude > most) { most = p.amplitude; launch = p.launch_deg; }
        CHECK_NEAR(most, 1.0, 1e-5);
        CHECK_NEAR(launch, 17.0, 1e-9);
    }

    // ── 使えない設定 ──
    {
        ChannelInput in;
        CHECK(!synthesizeChannel(in).success());
        ChannelRun run;
        run.freq_Hz = 1000;
        in.runs = { run };
        in.low_Hz = 800; in.high_Hz = 1200;
        CHECK(synthesizeChannel(in).errorCode() == AcousticErrorCode::EmptyInput);
        in.runs[0].paths = { path(1, 0, 1.0) };
        CHECK(synthesizeChannel(in).success());
        ChannelInput bad = in;
        bad.high_Hz = 23000;                           // 傾きまで含めて標本化周波数の半分に入らない
        CHECK(!synthesizeChannel(bad).success());
        bad = in; bad.runs.push_back(in.runs[0]);      // 同じ周波数が 2 つ
        CHECK(!synthesizeChannel(bad).success());
        bad = in; bad.pulse = ChannelPulse::Tone; bad.tone_Hz = 2000;
        CHECK(!synthesizeChannel(bad).success());
        bad = in; bad.runs[0].paths.push_back(path(1, 0, 1000.0));
        CHECK(!synthesizeChannel(bad).success());
        bad = in; bad.runs[0].paths.push_back(path(std::nan(""), 0, 1.0));
        CHECK(synthesizeChannel(bad).success());       // 数でない到達は除く
        CHECK(summarizeChannel(run).paths.empty());
    }
    return testutil::summary("arrival_channel");
}
