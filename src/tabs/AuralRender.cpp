// AuralRender.cpp — 可聴化の書き出し
#include "AuralRender.h"

#include "../acoustics/core/Resampler.h"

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
