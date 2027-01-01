// RoomTail.cpp — 部屋の響きと暗騒音
#include "RoomTail.h"

#include <cmath>
#include <random>
#include <utility>
#include <vector>

#include "BandGain.h"
#include "ConvolutionEngine.h"

namespace ofd {
namespace acoustics {

namespace {
// 標準ライブラリの分布は処理系で違うので、乱数の値から直接作る (-1〜1 の一様)
std::vector<double> white(std::size_t n, unsigned seed)
{
    std::mt19937 rng(seed);
    std::vector<double> x(n);
    for (double &v : x) v = double(rng()) / 2147483647.5 - 1.0;
    return x;
}
double energy(const AudioBuffer &x)
{
    double sum = 0.0;
    for (const std::vector<double> &c : x.channels)
        for (double v : c) sum += v * v;
    return sum;
}
} // namespace

AcousticResult<AudioBuffer> addRoomTail(const AudioBuffer &in, double reverbSeconds)
{
    typedef AcousticResult<AudioBuffer> Result;
    if (!(reverbSeconds > 0.0 && reverbSeconds <= kLongestTail)) return Result::error(AcousticErrorCode::InvalidArgument, "room tail: bad time");
    if (in.sampleCount() == 0 || !(in.sampleRateHz > 0.0)) return Result::error(AcousticErrorCode::EmptyInput, "room tail: empty");
    const std::size_t n = std::size_t(std::ceil(reverbSeconds * in.sampleRateHz)) + 1;
    AudioBuffer out;
    out.sampleRateHz = in.sampleRateHz;
    for (std::size_t c = 0; c < in.channelCount(); ++c) {
        AudioBuffer one, h;
        one.sampleRateHz = h.sampleRateHz = in.sampleRateHz;
        one.channels.assign(1, in.channels[c]);
        h.channels.assign(1, white(n, 1u + unsigned(c)));
        for (std::size_t i = 0; i < n; ++i) h.channels[0][i] *= std::pow(10.0, -3.0 * double(i) / (reverbSeconds * in.sampleRateHz));
        const double size = 1.0 / std::sqrt(energy(h));
        for (double &v : h.channels[0]) v *= size;
        AcousticResult<ConvolvedAudio> r = ConvolutionEngine().convolve(one, h);
        if (!r.success()) return Result::error(r.errorCode(), r.message());
        out.channels.push_back(std::move(r.value().audio.channels[0]));
    }
    const double before = energy(in), after = energy(out);
    if (after > 0.0) {
        const double k = std::sqrt(before / after);
        for (std::vector<double> &c : out.channels)
            for (double &v : c) v *= k;
    }
    return Result::ok(std::move(out));
}

AcousticResult<AudioBuffer> pinkNoise(double sampleRateHz, std::size_t samples, std::size_t channels)
{
    AudioBuffer x;
    x.sampleRateHz = sampleRateHz;
    for (std::size_t c = 0; c < channels; ++c) x.channels.push_back(white(samples, 1001u + unsigned(c)));
    // 20 Hz〜20 kHz で、周波数が 10 倍になるごとに 10 dB 下げる
    return applyBandGain(x, { 20.0, 20000.0 }, { 0.0, -30.0 });
}

} // namespace acoustics
} // namespace ofd
