// BandGain.cpp — 帯域ごとの増減を音にかける
#include "BandGain.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>

#include "ConvolutionEngine.h"
#include "Fft.h"
#include "TransferPath.h"

namespace ofd {
namespace acoustics {

double bandGainAt(const std::vector<double> &bandHz, const std::vector<double> &gain_dB, double hz)
{
    if (hz <= bandHz.front()) return gain_dB.front();
    if (hz >= bandHz.back()) return gain_dB.back();
    const std::size_t i = std::size_t(std::upper_bound(bandHz.begin(), bandHz.end(), hz) - bandHz.begin());
    const double t = std::log(hz / bandHz[i - 1]) / std::log(bandHz[i] / bandHz[i - 1]);
    return gain_dB[i - 1] + t * (gain_dB[i] - gain_dB[i - 1]);
}

AcousticResult<AudioBuffer> applyBandGain(const AudioBuffer &in, const std::vector<double> &bandHz,
                                          const std::vector<double> &gain_dB)
{
    typedef AcousticResult<AudioBuffer> Result;
    bool good = !bandHz.empty() && bandHz.size() == gain_dB.size() && bandHz[0] > 0.0;
    for (std::size_t i = 0; good && i < bandHz.size(); ++i)
        good = std::isfinite(bandHz[i]) && std::isfinite(gain_dB[i]) && (i == 0 || bandHz[i] > bandHz[i - 1]);
    if (!good) return Result::error(AcousticErrorCode::InvalidArgument, "band gain: bad bands");
    if (in.sampleCount() == 0 || !(in.sampleRateHz > 0.0)) return Result::error(AcousticErrorCode::EmptyInput, "band gain: empty");

    // 0.34 秒以上の FIR。1/3 オクターブで変わる増減には十分に細かい
    const double pi = 3.14159265358979323846;
    const std::size_t n = nextPowerOfTwo(std::size_t(std::ceil(in.sampleRateHz / 3.0)));
    std::vector<std::complex<double>> h(n);
    for (std::size_t k = 0; k <= n / 2; ++k) {
        const double g = std::pow(10.0, bandGainAt(bandHz, gain_dB, double(k) * in.sampleRateHz / double(n)) / 20.0);
        h[k] = g;
        h[(n - k) % n] = g;
    }
    fftInverse(h);
    AudioBuffer fir;
    fir.sampleRateHz = in.sampleRateHz;
    fir.channels.assign(1, std::vector<double>(n, 0.0));
    const std::size_t mid = n / 2;
    for (std::size_t i = 0; i < n; ++i)            // 中央が時刻 0。両端はハン窓で 0 にする
        fir.channels[0][i] = h[(i + mid) % n].real() * (0.5 - 0.5 * std::cos(2.0 * pi * double(i) / double(n)));

    AudioBuffer out;
    out.sampleRateHz = in.sampleRateHz;
    for (const std::vector<double> &c : in.channels) {
        AudioBuffer one;
        one.sampleRateHz = in.sampleRateHz;
        one.channels.assign(1, c);
        const AcousticResult<ConvolvedAudio> r = ConvolutionEngine().convolve(one, fir);
        if (!r.success()) return Result::error(r.errorCode(), r.message());
        const std::vector<double> &y = r.value().audio.channels[0];
        out.channels.emplace_back(y.begin() + std::ptrdiff_t(mid), y.begin() + std::ptrdiff_t(mid + c.size()));
    }
    return Result::ok(std::move(out));
}

double meanLevel_dB(const AudioBuffer &x, bool aWeighted)
{
    if (aWeighted) {
        std::vector<double> hz, g;
        for (double f = 10.0; f < 0.5 * x.sampleRateHz; f *= 1.05946309435929526) {     // 1/12 オクターブ
            hz.push_back(f);
            g.push_back(10.0 * std::log10(tpa::aWeight(f)));
        }
        const AcousticResult<AudioBuffer> r = applyBandGain(x, hz, g);
        return r.success() ? meanLevel_dB(r.value(), false) : -std::numeric_limits<double>::infinity();
    }
    double sum = 0.0;
    std::size_t n = 0;
    for (const std::vector<double> &c : x.channels) {
        for (double v : c) sum += v * v;
        n += c.size();
    }
    return sum > 0.0 ? 10.0 * std::log10(sum / double(n)) : -std::numeric_limits<double>::infinity();
}

} // namespace acoustics
} // namespace ofd
