#include "ExcessPhase.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "Fft.h"

namespace ofd {
namespace acoustics {
namespace {

const double kPi = 3.14159265358979323846;
typedef std::vector<std::complex<double>> Spectrum;

struct Window {
    std::vector<double> x;
    std::size_t post;    // 直接音から後ろの標本数
    Window() : x(), post(0) {}
};

// 直接音の区間を取り出す。前 1/5・後ろ 1/4 を余弦で 0 へ滑らかに落とす
bool cutWindow(ArrayView<const double> rir, double fs, std::size_t direct,
               const ExcessPhaseConfig &c, Window *w)
{
    if (!(fs > 0.0) || direct >= rir.size() || !(c.preSeconds >= 0.0) || !(c.postSeconds > 0.0)
        || !(c.preSeconds <= 1.0) || !(c.postSeconds <= 1.0))
        return false;
    const std::size_t pre = std::min(direct, static_cast<std::size_t>(c.preSeconds * fs));
    const std::size_t post = std::min(rir.size() - direct, static_cast<std::size_t>(c.postSeconds * fs) + 1);
    w->post = post;
    w->x.assign(rir.begin() + (direct - pre), rir.begin() + direct + post);
    double energy = 0.0;
    for (std::size_t i = 0; i < w->x.size(); ++i) {
        if (!std::isfinite(w->x[i])) return false;
        energy += w->x[i] * w->x[i];
    }
    if (!(energy > 0.0)) return false;
    const std::size_t in = pre / 5, out = post / 4;
    for (std::size_t i = 0; i < in; ++i)
        w->x[i] *= 0.5 - 0.5 * std::cos(kPi * (i + 0.5) / in);
    for (std::size_t i = 0; i < out; ++i)
        w->x[w->x.size() - 1 - i] *= 0.5 - 0.5 * std::cos(kPi * (i + 0.5) / out);
    return true;
}

// 振幅 |X| の最小位相スペクトル。深い谷の対数は −200 dB で止める
Spectrum minimumPhase(const Spectrum &X)
{
    const std::size_t n = X.size();
    double peak = 0.0;
    for (std::size_t k = 0; k < n; ++k) peak = std::max(peak, std::abs(X[k]));
    Spectrum c(n);
    for (std::size_t k = 0; k < n; ++k)
        c[k] = std::log(std::max(std::abs(X[k]), peak * 1e-10));
    fftInverse(c);
    for (std::size_t i = 0; i < n; ++i) {
        const double fold = (i == 0 || i == n / 2) ? 1.0 : (i < n / 2 ? 2.0 : 0.0);
        c[i] = fold * c[i].real();
    }
    fftForward(c);
    for (std::size_t k = 0; k < n; ++k) c[k] = std::exp(c[k]);
    return c;
}

Spectrum forward(const std::vector<double> &x, std::size_t n)
{
    Spectrum X(n);
    for (std::size_t i = 0; i < x.size() && i < n; ++i) X[i] = x[i];
    fftForward(X);
    return X;
}

// τ|X|² [標本] の列。時間信号を作り直して n を掛ける
std::vector<double> weightedDelay(const Spectrum &X)
{
    const std::size_t n = X.size();
    Spectrum y = X;
    fftInverse(y);
    for (std::size_t i = 0; i < n; ++i)   // 後半は負の時刻
        y[i] = y[i].real() * (i < n / 2 ? double(i) : double(i) - double(n));
    fftForward(y);
    std::vector<double> t(n);
    for (std::size_t k = 0; k < n; ++k) t[k] = (y[k] * std::conj(X[k])).real();
    return t;
}

// ケプストラムの折り返しと、谷での長い響きを避けるための最小の長さ
const std::size_t kMinFft = 65536;

} // namespace

AcousticResult<ExcessPhaseResult>
analyzeExcessPhase(ArrayView<const double> rir, double fs, std::size_t directIndex,
                   const ExcessPhaseConfig &config)
{
    typedef AcousticResult<ExcessPhaseResult> Result;
    Window w;
    if (!cutWindow(rir, fs, directIndex, config, &w))
        return Result::error(AcousticErrorCode::InvalidArgument, "no usable direct sound window");
    const std::size_t n = nextPowerOfTwo(std::max(kMinFft, 4 * w.x.size()));
    const Spectrum X = forward(w.x, n);
    const std::vector<double> tx = weightedDelay(X), tm = weightedDelay(minimumPhase(X));

    double total = 0.0;
    for (std::size_t k = 0; k <= n / 2; ++k) total += std::norm(X[k]);

    // J. Blauert, P. Laws, "Group delay distortions in electroacoustical systems",
    // JASA 63(5), 1478-1483 (1978) の値として二次資料が載せている表。
    static const double kBand[5][2] = {
        { 500, 3.2e-3 }, { 1000, 2.0e-3 }, { 2000, 1.0e-3 }, { 4000, 1.5e-3 }, { 8000, 2.0e-3 } };
    ExcessPhaseResult r;
    r.windowSeconds = w.x.size() / fs;
    double first = 0.0;
    int valid = 0;
    for (int b = 0; b < 5; ++b) {
        ExcessPhaseBand e;
        e.centerHz = kBand[b][0];
        e.thresholdSeconds = kBand[b][1];
        const double lo = e.centerHz / std::sqrt(2.0), hi = e.centerHz * std::sqrt(2.0);
        double s = 0.0, d = 0.0;
        for (std::size_t k = static_cast<std::size_t>(std::ceil(lo * n / fs)); k < n / 2 && k * fs / n < hi; ++k) {
            s += std::norm(X[k]);
            d += tx[k] - tm[k];
        }
        // 時間分解能 1/帯域幅 が区間より長い帯域、成分がほとんど無い帯域は出さない
        e.valid = hi <= 0.5 * fs && (hi - lo) * w.post >= fs && s > 1e-6 * total;
        if (e.valid) {
            e.delaySeconds = d / s / fs;
            first = valid ? std::min(first, e.delaySeconds) : e.delaySeconds;
            ++valid;
        }
        r.bands.push_back(e);
    }
    if (valid < 2) return Result::ok(r);
    r.belowThreshold = true;
    double worst = -1.0;
    for (int b = 0; b < 5; ++b) {
        ExcessPhaseBand &e = r.bands[b];
        if (!e.valid) continue;
        e.delaySeconds -= first;
        const double ratio = e.delaySeconds / e.thresholdSeconds;
        if (ratio > worst) { worst = ratio; r.worst = b; }
        if (ratio > 1.0) r.belowThreshold = false;
    }
    return Result::ok(r);
}

AcousticResult<std::vector<std::vector<double>>>
correctExcessPhase(ArrayView<const double> reference,
                   const std::vector<std::vector<double>> &channels, double fs,
                   std::size_t directIndex, const ExcessPhaseConfig &config)
{
    typedef AcousticResult<std::vector<std::vector<double>>> Result;
    Window w;
    if (!cutWindow(reference, fs, directIndex, config, &w) || channels.empty())
        return Result::error(AcousticErrorCode::InvalidArgument, "no usable direct sound window");
    for (std::size_t c = 0; c < channels.size(); ++c)
        if (channels[c].size() != reference.size())
            return Result::error(AcousticErrorCode::InvalidArgument, "channel lengths differ");
    const std::size_t len = reference.size();
    const std::size_t n = nextPowerOfTwo(std::max(kMinFft, 2 * len));
    const Spectrum X = forward(w.x, n), M = minimumPhase(X);
    const std::vector<double> tx = weightedDelay(X), tm = weightedDelay(M);
    double s = 0.0, d = 0.0;
    for (std::size_t k = 0; k < n; ++k) { s += std::norm(X[k]); d += tx[k] - tm[k]; }
    const std::size_t shift = static_cast<std::size_t>(std::max(0.0, std::floor(d / s + 0.5)));

    Spectrum A(n);   // 振幅 1: Hmin X* / |Hmin X| を shift 標本遅らせたもの
    for (std::size_t k = 0; k < n; ++k) {
        const std::complex<double> p = M[k] * std::conj(X[k]);
        const double a = std::abs(p);
        A[k] = (a > 0.0 ? p / a : std::complex<double>(1.0, 0.0))
             * std::polar(1.0, -2.0 * kPi * double((k * shift) % n) / double(n));
    }
    std::vector<std::vector<double>> out;
    for (std::size_t c = 0; c < channels.size(); ++c) {
        Spectrum Y = forward(channels[c], n);
        for (std::size_t k = 0; k < n; ++k) Y[k] *= A[k];
        fftInverse(Y);
        std::vector<double> y(len);
        for (std::size_t i = 0; i < len; ++i) y[i] = Y[i].real();
        out.push_back(y);
    }
    return Result::ok(out);
}

} // namespace acoustics
} // namespace ofd
