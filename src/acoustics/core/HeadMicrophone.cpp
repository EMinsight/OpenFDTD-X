// HeadMicrophone.cpp — ダミーヘッドのマイクの特性
#include "HeadMicrophone.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>

#include "Fft.h"
#include "SpatialRir.h"
#include "TransferPath.h"

namespace ofd {
namespace acoustics {

namespace {
const double kPi = 3.14159265358979323846;
typedef std::complex<double> C;
}

AcousticResult<std::vector<double>> diffuseFieldPower(const SphericalHead &head, const std::shared_ptr<const MeasuredHead> &measured,
                                                      double fs, std::size_t points)
{
    typedef AcousticResult<std::vector<double>> Result;
    const std::size_t n = 2 * points;
    if (!isPowerOfTwo(points) || !(fs >= 32000.0) || (measured && std::fabs(measured->sampleRateHz() - fs) > 1e-6 * fs))
        return Result::error(AcousticErrorCode::InvalidArgument, "diffuse field");
    const EarModel ears(head, measured, head.soundSpeed, fs, 0.0);
    if (std::size_t(ears.taps()) > n) return Result::error(AcousticErrorCode::InvalidArgument, "diffuse field: too few points");
    const int directions = 600;                                  // 球面にほぼ一様に置いた向き (フィボナッチ格子)
    std::vector<double> power(points + 1, 0.0), fir(std::size_t(ears.taps()));
    std::vector<C> x(n);
    for (int i = 0; i < directions; ++i) {
        const double z = 1.0 - (2.0 * i + 1.0) / directions, s = std::sqrt(1.0 - z * z), a = kPi * (3.0 - std::sqrt(5.0)) * i;
        const double from[3] = { s * std::cos(a), s * std::sin(a), z };
        for (int e = 0; e < 2; ++e) {
            ears.fir(e, from, 1e3, fir.data());                  // 十分に遠い音源
            std::fill(x.begin(), x.end(), C());
            for (std::size_t k = 0; k < fir.size(); ++k) x[k] = fir[k];
            fftForward(x);
            for (std::size_t k = 0; k <= points; ++k) power[k] += std::norm(x[k]) / (2.0 * directions);
        }
    }
    return Result::ok(std::move(power));
}

AcousticResult<std::vector<double>> diffuseFieldEqualizer(const SphericalHead &head, const std::shared_ptr<const MeasuredHead> &measured, double fs)
{
    typedef AcousticResult<std::vector<double>> Result;
    const std::size_t points = nextPowerOfTwo(std::size_t(std::max(0.08 * fs, measured ? double(measured->taps()) : 0.0)));
    const AcousticResult<std::vector<double>> r = diffuseFieldPower(head, measured, fs, points);
    if (!r.success()) return r;
    std::vector<double> sum(points + 2, 0.0);
    for (std::size_t k = 0; k <= points; ++k) sum[k + 1] = sum[k] + r.value()[k];
    const double step = fs / double(2 * points), third = std::pow(2.0, 1.0 / 6.0);
    std::vector<C> x(2 * points);
    for (std::size_t k = 0; k <= points; ++k) {
        const double f = std::min(std::max(double(k) * step, kDiffuseLow_Hz), std::min(kDiffuseHigh_Hz, 0.45 * fs));
        const std::size_t lo = std::size_t(f / third / step + 0.5), hi = std::min(points, std::size_t(f * third / step + 0.5));
        const double mean = (sum[hi + 1] - sum[lo]) / double(hi + 1 - lo);
        const double most = kDiffuseMost_dB * std::log(10.0) / 20.0;
        const double gain = mean > 0.0 ? -0.5 * std::log(mean) : most;
        x[k] = std::min(std::max(gain, -most), most);
        if (k > 0 && k < points) x[2 * points - k] = x[k];
    }
    // 実ケプストラムを因果側に折り返すと、同じ大きさの最小位相になる
    fftInverse(x);
    for (std::size_t k = 1; k < points; ++k) { x[k] = 2.0 * x[k].real(); x[2 * points - k] = 0.0; }
    fftForward(x);
    for (C &v : x) v = std::exp(v);
    fftInverse(x);
    std::vector<double> fir(points / 2);
    for (std::size_t k = 0; k < fir.size(); ++k) {
        const double t = 2.0 * double(k) / double(fir.size()) - 1.0;      // 後ろ半分をなだらかに 0 へ
        fir[k] = x[k].real() * (t > 0.0 ? 0.5 + 0.5 * std::cos(kPi * t) : 1.0);
    }
    return Result::ok(std::move(fir));
}

void addWhiteNoise(AudioBuffer *x, double rmsA)
{
    if (!(rmsA > 0.0) || !(x->sampleRateHz > 0.0)) return;
    // 白色雑音の強さのうち、A 特性を通って残る割合
    const int steps = 20000;
    double share = 0.0;
    for (int i = 0; i < steps; ++i) share += tpa::aWeight((i + 0.5) * 0.5 * x->sampleRateHz / steps) / steps;
    const double sigma = rmsA / std::sqrt(share);
    // 標準の正規分布は処理系で列が違うので、Box–Muller で作る
    for (std::size_t c = 0; c < x->channelCount(); ++c) {
        std::mt19937 random(1000003u * unsigned(c + 1));
        const auto uniform = [&random] { return (double(random()) + 0.5) / 4294967296.0; };
        std::vector<double> &y = x->channels[c];
        for (std::size_t i = 0; i < y.size(); i += 2) {
            const double u = uniform(), v = uniform(), r = sigma * std::sqrt(-2.0 * std::log(u));
            y[i] += r * std::cos(2.0 * kPi * v);
            if (i + 1 < y.size()) y[i + 1] += r * std::sin(2.0 * kPi * v);
        }
    }
}

} // namespace acoustics
} // namespace ofd
