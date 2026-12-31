// AuralRender.cpp — 可聴化の書き出し
#include "AuralRender.h"

#include "../acoustics/core/Resampler.h"

#include <algorithm>
#include <cmath>

namespace ofd {

AuralRenderResult renderAural(const AuralRenderJob &job, const std::atomic<bool> *cancel,
                              const std::function<void(double)> &progress)
{
    using namespace acoustics;
    AuralRenderResult out;
    const auto fail = [&out](const char *what, const std::string &why) {
        out.error = QStringLiteral("%1: %2").arg(QLatin1String(what), QString::fromStdString(why));
        return out;
    };
    const AcousticResult<AudioBuffer> dry = QtAcousticAdapter::readWav(job.dryPath);
    if (!dry.success()) return fail("dry", dry.message());
    const AcousticResult<AudioBuffer> in = resampleBuffer(audioedit::prepareSource(dry.value(), job.prep), job.rate);
    if (!in.success()) return fail("dry", in.message());

    if (job.rirPath.isEmpty() && job.spatial.path) {
        const std::size_t ways = in.value().channelCount(), n = in.value().sampleCount();
        if (n > kMovingMaxSamples) return fail("dry", "too long for a moving source");
        std::vector<double> x(n, 0.0);
        for (const std::vector<double> &c : in.value().channels) for (std::size_t i = 0; i < n; ++i) x[i] += c[i] / double(ways);
        SpatialRirJob s = job.spatial;
        s.config.sampleRateHz = job.rate;
        MovingRender m = runMovingSource(s, x, cancel, [&](double q) { if (progress) progress(0.95 * q); });
        out.moving = true;
        out.motion = m.moving.motion;
        out.tailPoints = m.moving.points;
        out.rir = std::move(m.rir);
        out.status = out.rir.status;
        if (cancel && *cancel) out.status = SpatialRirStatus::Cancelled;
        if (out.status != SpatialRirStatus::Ok) return out;
        ConvolvedAudio y;
        y.audio = std::move(m.moving.audio);
        ConvolutionInfo &i = y.info;
        for (const std::vector<double> &c : y.audio.channels) for (double v : c) {
            i.outputPeak = std::max(i.outputPeak, std::fabs(v));
            if (std::fabs(v) > ConvolutionEngineConfig().clipThreshold) ++i.clippedSampleCount;
        }
        i.clipped = i.clippedSampleCount > 0;
        if (i.outputPeak > 0.0) i.suggestedGainDb = -(i.outputPeakDbfs = 20.0 * std::log10(i.outputPeak));
        i.dryDownmixed = ways > 1;
        i.outputLength = y.audio.sampleCount();
        const AcousticResult<ConvolutionInfo> done = QtAcousticAdapter::writeRendered(&y, job.outPath, job.gainMode, job.format);
        if (!done.success()) return fail("WAV", done.message());
        out.info = done.value();
        out.channels = int(y.audio.channelCount());
        out.seconds = double(out.info.outputLength) / job.rate;
        out.ok = true;
        if (progress) progress(1.0);
        return out;
    }

    AudioBuffer rir;
    if (job.rirPath.isEmpty()) {
        SpatialRirJob s = job.spatial;
        s.config.sampleRateHz = job.rate;
        out.rir = runSpatialRir(s, false, cancel, [&](double q) { if (progress) progress(0.8 * q); });
        out.status = out.rir.status;
        if (out.status != SpatialRirStatus::Ok) return out;
        rir = out.rir.rir.rir;
    } else {
        AcousticResult<AudioBuffer> r = QtAcousticAdapter::readWav(job.rirPath);
        if (!r.success()) return fail("RIR", r.message());
        rir = std::move(r.value());
    }
    // ここで止めれば、前に書いたファイルは残る
    if (cancel && *cancel) { out.status = SpatialRirStatus::Cancelled; return out; }
    const AcousticResult<ConvolutionInfo> done = QtAcousticAdapter::convolveBuffers(
        in.value(), rir, job.outPath, job.gainMode, nullptr, nullptr, nullptr, &out.note, job.format);
    if (!done.success()) return fail("WAV", done.message());
    out.info = done.value();
    out.channels = int(rir.channelCount());
    out.seconds = double(out.info.outputLength) / job.rate;
    out.ok = true;
    if (progress) progress(1.0);
    return out;
}

} // namespace ofd
