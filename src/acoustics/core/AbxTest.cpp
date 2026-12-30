#include "AbxTest.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace acoustics {
namespace abx {

double chanceProbability(int correct, int trials)
{
    if (trials < 1 || correct < 1 || correct > trials) return 1.0;
    double sum = 0.0;
    for (int k = correct; k <= trials; ++k)
        sum += std::exp(std::lgamma(trials + 1.0) - std::lgamma(k + 1.0) - std::lgamma(trials - k + 1.0)
                        - trials * std::log(2.0));
    return std::min(1.0, sum);
}

int requiredCorrect(int trials, double alpha)
{
    for (int c = 1; c <= trials; ++c)
        if (chanceProbability(c, trials) <= alpha) return c;
    return -1;
}

namespace {
double rms(const AudioBuffer &b)
{
    double s = 0.0;
    for (std::size_t c = 0; c < b.channels.size(); ++c)
        for (std::size_t i = 0; i < b.channels[c].size(); ++i) s += b.channels[c][i] * b.channels[c][i];
    return std::sqrt(s / (double(b.channelCount()) * double(b.sampleCount())));
}
double peak(const AudioBuffer &b)
{
    double p = 0.0;
    for (std::size_t c = 0; c < b.channels.size(); ++c)
        for (std::size_t i = 0; i < b.channels[c].size(); ++i) p = std::max(p, std::fabs(b.channels[c][i]));
    return p;
}
void scale(AudioBuffer &b, double g)
{
    if (g == 1.0) return;
    for (std::size_t c = 0; c < b.channels.size(); ++c)
        for (std::size_t i = 0; i < b.channels[c].size(); ++i) b.channels[c][i] *= g;
}
} // namespace

AcousticResult<Pair> prepare(const AudioBuffer &a, const AudioBuffer &b, bool matchLevel)
{
    typedef AcousticResult<Pair> Result;
    if (a.sampleCount() == 0 || b.sampleCount() == 0)
        return Result::error(AcousticErrorCode::EmptyInput, "empty audio");
    if (a.sampleRateHz != b.sampleRateHz)
        return Result::error(AcousticErrorCode::UnsupportedSampleRate, "sample rates differ");
    if (a.channelCount() != b.channelCount())
        return Result::error(AcousticErrorCode::InvalidArgument, "channel counts differ");
    Pair p;
    p.a = a;
    p.b = b;
    double ga = 1.0, gb = 1.0;
    // RMS は延ばす前の長さで (0 を足すと、短い方だけ小さく測ってしまう)
    const double ra = rms(a), rb = rms(b);
    if (!(ra > 0.0) || !(rb > 0.0) || !std::isfinite(ra) || !std::isfinite(rb))
        return Result::error(AcousticErrorCode::InvalidArgument, "silent or invalid audio");
    if (matchLevel) {
        if (ra > rb) ga = rb / ra; else gb = ra / rb;
    }
    const double over = std::max(peak(a) * ga, peak(b) * gb);
    if (over > 1.0) { ga /= over; gb /= over; }
    scale(p.a, ga);
    scale(p.b, gb);
    p.gainADb = 20.0 * std::log10(ga);
    p.gainBDb = 20.0 * std::log10(gb);
    const std::size_t n = std::max(a.sampleCount(), b.sampleCount());
    for (std::size_t c = 0; c < p.a.channels.size(); ++c) p.a.channels[c].resize(n, 0.0);
    for (std::size_t c = 0; c < p.b.channels.size(); ++c) p.b.channels[c].resize(n, 0.0);
    return Result::ok(p);
}

} // namespace abx
} // namespace acoustics
} // namespace ofd
