// ArrivalChannel.cpp
#include "ArrivalChannel.h"
#include "Fft.h"
#include "ParabolicEquation.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace acoustics {

namespace {

typedef std::complex<double> Cplx;
const double kPi = 3.14159265358979323846;

bool usable(const ChannelPath &p)
{
    return std::isfinite(p.amplitude) && std::isfinite(p.phase_rad) && std::isfinite(p.delay_s) && std::isfinite(p.loss_np);
}

// 実行 b の重み。隣の実行との間は対数周波数の直線、端の外側は端の値のまま。合計は 1
double runWeight(const std::vector<ChannelRun> &runs, std::size_t b, double f)
{
    const double x = std::log(f), at = std::log(runs[b].freq_Hz);
    if (x < at) {
        if (b == 0) return 1.0;
        const double before = std::log(runs[b - 1].freq_Hz);
        return std::max(0.0, (x - before) / (at - before));
    }
    if (b + 1 == runs.size()) return 1.0;
    const double after = std::log(runs[b + 1].freq_Hz);
    return std::max(0.0, (after - x) / (after - at));
}

double absorptionRatio(double f, double run)
{
    return pe::thorpAttenuation_dBpkm(f) / pe::thorpAttenuation_dBpkm(run);
}

// 帯域の外側をなだらかに落とす幅
double lowerEdge(const ChannelInput &in) { return std::min(0.1 * (in.high_Hz - in.low_Hz), 0.5 * in.low_Hz); }
double upperEdge(const ChannelInput &in) { return 0.1 * (in.high_Hz - in.low_Hz); }

double bandWeight(const ChannelInput &in, double f)
{
    const double lo = lowerEdge(in), hi = upperEdge(in);
    if (f < in.low_Hz) return f <= in.low_Hz - lo ? 0.0 : 0.5 + 0.5 * std::cos(kPi * (in.low_Hz - f) / lo);
    if (f > in.high_Hz) return f >= in.high_Hz + hi ? 0.0 : 0.5 + 0.5 * std::cos(kPi * (f - in.high_Hz) / hi);
    return 1.0;
}

} // namespace

Cplx channelResponse(const std::vector<ChannelRun> &runs, double freq_Hz, double origin_s)
{
    Cplx h(0.0, 0.0);
    for (std::size_t b = 0; b < runs.size(); ++b) {
        const double w = runWeight(runs, b, freq_Hz);
        if (w <= 0.0) continue;
        const double ratio = absorptionRatio(freq_Hz, runs[b].freq_Hz);
        for (const ChannelPath &p : runs[b].paths)
            if (usable(p))
                h += std::polar(w * p.amplitude * std::exp(-p.loss_np * ratio),
                                p.phase_rad - 2.0 * kPi * freq_Hz * (p.delay_s - origin_s));
    }
    return h;
}

std::vector<double> channelPulse(const ChannelInput &in)
{
    if (in.pulse == ChannelPulse::Impulse) return std::vector<double>(1, 1.0);
    const std::size_t n = std::size_t(std::max(2.0, std::ceil(in.pulse_s * in.sampleRate_Hz)));
    std::vector<double> s(n);
    const double edge = 0.05 * in.pulse_s;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = double(i) / in.sampleRate_Hz, side = std::min(t, in.pulse_s - t);
        const double w = side <= 0.0 ? 0.0 : side < edge ? 0.5 - 0.5 * std::cos(kPi * side / edge) : 1.0;
        const double turns = in.pulse == ChannelPulse::Tone
            ? in.tone_Hz * t : in.low_Hz * t + 0.5 * (in.high_Hz - in.low_Hz) / in.pulse_s * t * t;
        s[i] = w * std::sin(2.0 * kPi * turns);
    }
    return s;
}

AcousticResult<ChannelOutput> synthesizeChannel(const ChannelInput &in)
{
    typedef AcousticResult<ChannelOutput> R;
    const double fs = in.sampleRate_Hz;
    if (in.runs.empty()) return R::error(AcousticErrorCode::EmptyInput, "no arrivals");
    for (std::size_t b = 0; b < in.runs.size(); ++b)
        if (!(in.runs[b].freq_Hz > 0.0) || (b > 0 && !(in.runs[b].freq_Hz > in.runs[b - 1].freq_Hz)))
            return R::error(AcousticErrorCode::InvalidArgument, "the runs must be in increasing order of frequency");
    if (!(fs > 0.0) || !(in.low_Hz > 0.0) || !(in.high_Hz > in.low_Hz))
        return R::error(AcousticErrorCode::InvalidArgument, "invalid band or sample rate");
    if (in.high_Hz + upperEdge(in) > 0.5 * fs)
        return R::error(AcousticErrorCode::InvalidArgument, "the band is too high for the sample rate");
    if (in.pulse != ChannelPulse::Impulse && !(in.pulse_s > 0.0))
        return R::error(AcousticErrorCode::InvalidArgument, "invalid pulse length");
    if (in.pulse == ChannelPulse::Tone && !(in.tone_Hz >= in.low_Hz && in.tone_Hz <= in.high_Hz))
        return R::error(AcousticErrorCode::InvalidArgument, "the tone is outside the band");

    double first = 1e300, last = -1e300;
    std::size_t paths = 0;
    for (const ChannelRun &r : in.runs)
        for (const ChannelPath &p : r.paths)
            if (usable(p) && p.amplitude != 0.0) {
                first = std::min(first, p.delay_s);
                last = std::max(last, p.delay_s);
                ++paths;
            }
    if (paths == 0) return R::error(AcousticErrorCode::EmptyInput, "no arrivals");

    // 帯域を絞った応答は到達の前後に尾を引く。長さは端の傾きの幅の逆数で決まる
    const double ring = 3.0 / std::min(lowerEdge(in), upperEdge(in));
    const double pulse = in.pulse == ChannelPulse::Impulse ? 0.0 : in.pulse_s;
    const double lead = ring + pulse;                  // 相関の前側の尾はパルスの長さだけ伸びる
    const double span = lead + (last - first) + pulse + ring;
    if (!(span * fs < 1.6e7)) return R::error(AcousticErrorCode::InvalidArgument, "the time range is too long");
    const std::size_t want = std::size_t(std::ceil(span * fs));
    const std::size_t n = nextPowerOfTwo(want + 1);
    const double df = fs / double(n);
    const std::size_t k0 = std::size_t(std::max(1.0, std::ceil((in.low_Hz - lowerEdge(in)) / df)));
    const std::size_t k1 = std::min(n / 2 - 1, std::size_t(std::floor((in.high_Hz + upperEdge(in)) / df)));
    if (double(paths) * double(k1 - k0 + 1) > 4.0e9)
        return R::error(AcousticErrorCode::InvalidArgument, "the time range is too long for this many arrivals");

    ChannelOutput out;
    out.start_s = first - lead;
    // H(f)。16 点ごとに正確に求め、間は等比で進める (経路と周波数の数の積だけ回るので)
    std::vector<Cplx> h(k1 + 1, Cplx(0.0, 0.0));
    const std::size_t kBlock = 16;
    for (std::size_t b = 0; b < in.runs.size(); ++b)
        for (std::size_t k = k0; k <= k1; k += kBlock) {
            const std::size_t m = std::min(kBlock, k1 - k + 1);
            const double f = double(k) * df, g = double(k + m) * df;
            double w[16], most = 0.0;
            for (std::size_t i = 0; i < m; ++i) most = std::max(most, w[i] = runWeight(in.runs, b, double(k + i) * df));
            if (most <= 0.0) continue;
            const double r0 = absorptionRatio(f, in.runs[b].freq_Hz), r1 = absorptionRatio(g, in.runs[b].freq_Hz);
            for (const ChannelPath &p : in.runs[b].paths) {
                if (!usable(p) || p.amplitude == 0.0) continue;
                const double t = p.delay_s - out.start_s;
                Cplx x = std::polar(p.amplitude * std::exp(-p.loss_np * r0), p.phase_rad - 2.0 * kPi * f * t);
                const Cplx step = std::polar(std::exp(-p.loss_np * (r1 - r0) / double(m)), -2.0 * kPi * df * t);
                for (std::size_t i = 0; i < m; ++i, x *= step) h[k + i] += w[i] * x;
            }
        }
    for (std::size_t k = k0; k <= k1; ++k) h[k] *= bandWeight(in, double(k) * df);

    // 正の周波数だけの逆変換は解析信号になるので、実部が波形、大きさが包絡になる
    const auto analytic = [&](const std::vector<Cplx> &spectrum) {
        std::vector<Cplx> x(n, Cplx(0.0, 0.0));
        for (std::size_t k = k0; k <= k1; ++k) x[k] = 2.0 * spectrum[k];
        fftInverse(x);
        x.resize(want);
        return x;
    };
    const auto real = [](const std::vector<Cplx> &x) {
        std::vector<double> y(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) y[i] = x[i].real();
        return y;
    };
    const auto magnitude = [](const std::vector<Cplx> &x) {
        std::vector<double> y(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) y[i] = std::abs(x[i]);
        return y;
    };
    const std::vector<Cplx> ir = analytic(h);
    out.impulse = real(ir);
    if (in.pulse == ChannelPulse::Impulse) {
        out.envelope = magnitude(ir);
        double peak = 0.0;                             // 振幅 1 の経路の頂点
        for (std::size_t k = k0; k <= k1; ++k) peak += 2.0 * bandWeight(in, double(k) * df) / double(n);
        for (double &v : out.envelope) v /= peak;
        return R::ok(std::move(out));
    }
    const std::vector<double> s = channelPulse(in);
    std::vector<Cplx> S(n, Cplx(0.0, 0.0));
    for (std::size_t i = 0; i < s.size(); ++i) S[i] = s[i];
    fftForward(S);
    double energy = 0.0;                               // 帯域の中の、解析信号での頂点の高さ
    for (std::size_t k = k0; k <= k1; ++k) energy += 2.0 * std::norm(S[k]) * bandWeight(in, double(k) * df) / double(n);
    if (!(energy > 0.0)) return R::error(AcousticErrorCode::InvalidArgument, "the pulse has no energy in the band");
    std::vector<Cplx> y(k1 + 1), m(k1 + 1);
    for (std::size_t k = k0; k <= k1; ++k) {
        y[k] = h[k] * S[k];
        m[k] = y[k] * std::conj(S[k]) / energy;
    }
    const std::vector<Cplx> rx = analytic(y);
    out.received = real(rx);
    out.envelope = magnitude(rx);
    out.compressed = magnitude(analytic(m));
    return R::ok(std::move(out));
}

ChannelSummary summarizeChannel(const ChannelRun &run)
{
    ChannelSummary s;
    s.freq_Hz = run.freq_Hz;
    std::vector<ChannelPath> all;
    for (const ChannelPath &p : run.paths)
        if (usable(p) && p.amplitude > 0.0) all.push_back(p);
    if (all.empty() || !(run.freq_Hz > 0.0)) return s;
    std::stable_sort(all.begin(), all.end(), [](const ChannelPath &a, const ChannelPath &b) { return a.delay_s < b.delay_s; });
    const double omega = 2.0 * kPi * run.freq_Hz;

    // 受波点を挟む 2 本の射線は、1 つの経路を分け持っている。反射の回数が同じで、位相の差が
    // 0.2 rad より小さいものを 1 つにまとめる
    std::vector<Cplx> sums;
    std::vector<double> weights;
    for (const ChannelPath &p : all) {
        const double a = p.amplitude * std::exp(-p.loss_np);
        const Cplx z = std::polar(a, p.phase_rad - omega * (p.delay_s - all.front().delay_s));
        std::size_t at = s.paths.size();
        for (std::size_t i = s.paths.size(); i-- > 0 && omega * (p.delay_s - s.paths[i].delay_s) < 0.2;)
            if (s.paths[i].surface == p.surface && s.paths[i].bottom == p.bottom && std::abs(std::arg(z / sums[i])) < 0.2) { at = i; break; }
        if (at == s.paths.size()) {
            s.paths.push_back(p);
            sums.push_back(z);
            weights.push_back(a);
            continue;
        }
        ChannelPath &q = s.paths[at];
        const double w = weights[at];
        q.delay_s = (w * q.delay_s + a * p.delay_s) / (w + a);
        q.launch_deg = (w * q.launch_deg + a * p.launch_deg) / (w + a);
        q.arrival_deg = (w * q.arrival_deg + a * p.arrival_deg) / (w + a);
        sums[at] += z;
        weights[at] += a;
    }
    Cplx total(0.0, 0.0);
    double power = 0.0, mean = 0.0, square = 0.0;
    s.first_s = s.paths.front().delay_s;
    for (std::size_t i = 0; i < s.paths.size(); ++i) {
        ChannelPath &q = s.paths[i];
        q.amplitude = std::abs(sums[i]);
        q.loss_np = 0.0;
        const double e = q.amplitude * q.amplitude, t = q.delay_s - s.first_s;
        total += sums[i];
        power += e;
        mean += e * t;
        square += e * t * t;
    }
    s.meanExcess_s = mean / power;
    s.rmsSpread_s = std::sqrt(std::max(0.0, square / power - s.meanExcess_s * s.meanExcess_s));
    s.tlIncoherent_dB = -10.0 * std::log10(power);
    s.tlCoherent_dB = -20.0 * std::log10(std::max(std::abs(total), 1e-30));
    return s;
}

} // namespace acoustics
} // namespace ofd
