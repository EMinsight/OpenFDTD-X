// AuralRender.cpp — 可聴化の書き出し
#include "AuralRender.h"

#include "../acoustics/core/HeadMicrophone.h"
#include "../acoustics/core/Resampler.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ofd {

namespace {

double rmsOf(const std::vector<double> &x)
{
    double sum = 0.0;
    for (double v : x) sum += v * v;
    return x.empty() ? 0.0 : std::sqrt(sum / double(x.size()));
}

// 両耳の音 x を、ダミーヘッドのマイクで録った音にする。平均の強さ rms の音が、1 m で level [dB] にあたる。失敗したら理由
std::string record(const AuralRenderJob &job, double rms, double level, acoustics::AudioBuffer *x, AuralRenderResult *out)
{
    using namespace acoustics;
    const SpatialRirConfig &c = out->rir.job.config;          // 測定した頭は、計算したときに読んである
    if (!job.mic.on || c.format != SpatialFormat::Binaural) return std::string();
    if (!(rms > 0.0)) return "silent";
    if (job.mic.flat) {
        SphericalHead head = c.head;
        head.soundSpeed = job.spatial.room.soundSpeed;
        const AcousticResult<std::vector<double>> fir = diffuseFieldEqualizer(head, c.measured, job.rate);
        if (!fir.success()) return fir.message();
        AudioBuffer h;
        h.sampleRateHz = job.rate;
        h.channels.assign(1, fir.value());
        for (std::vector<double> &ear : x->channels) {
            AudioBuffer one;
            one.sampleRateHz = job.rate;
            one.channels.assign(1, std::move(ear));
            AcousticResult<ConvolvedAudio> y = ConvolutionEngine().convolve(one, h);
            if (!y.success()) return y.message();
            ear = std::move(y.value().audio.channels[0]);
        }
    }
    double peak = 0.0;
    for (const std::vector<double> &ear : x->channels) for (double v : ear) peak = std::max(peak, std::fabs(v));
    out->microphone = true;
    out->sourceLevel_dB = level;
    out->earPeak_dB = level + 20.0 * std::log10(std::max(peak / std::sqrt(2.0) / rms, 1e-30));
    if (job.mic.noise_dBA > 0.0) addWhiteNoise(x, rms * std::pow(10.0, (job.mic.noise_dBA - level) / 20.0));
    return std::string();
}

// 音源ごとに RIR を計算して畳み込み、足す。頼まれた RIR の長さは音源ごとに違ってよい
acoustics::AcousticResult<acoustics::AudioBuffer> mixVoices(const AuralRenderJob &job, AuralRenderResult *out,
                                                             const std::atomic<bool> *cancel,
                                                             const std::function<void(double)> &progress)
{
    using namespace acoustics;
    typedef AcousticResult<AudioBuffer> Result;
    const std::size_t n = job.voices.size();
    const auto named = [&](std::size_t i, const std::string &why) {
        return job.voices[i].name.toStdString() + ": " + why;
    };
    if (job.spatial.sources.size() != n) return Result::error(AcousticErrorCode::InvalidArgument, "sources");
    std::vector<AudioBuffer> dry(n);
    std::vector<double> rms(n, 0.0);
    std::size_t loud = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const AcousticResult<AudioBuffer> r = QtAcousticAdapter::readWav(job.voices[i].path);
        if (!r.success()) return Result::error(r.errorCode(), named(i, r.message()));
        AcousticResult<AudioBuffer> q = resampleBuffer(r.value(), job.rate);
        if (!q.success()) return Result::error(q.errorCode(), named(i, q.message()));
        // 畳み込みと同じく、全チャンネルの平均を鳴らす
        AudioBuffer &b = q.value();
        std::vector<double> mono(b.sampleCount(), 0.0);
        for (const std::vector<double> &c : b.channels)
            for (std::size_t k = 0; k < mono.size(); ++k) mono[k] += c[k] / double(b.channels.size());
        for (double x : mono) rms[i] += x * x;
        rms[i] = mono.empty() ? 0.0 : std::sqrt(rms[i] / double(mono.size()));
        if (!(rms[i] > 0.0)) return Result::error(AcousticErrorCode::EmptyInput, named(i, "silent"));
        dry[i].sampleRateHz = job.rate;
        dry[i].channels.assign(1, std::move(mono));
        if (job.voices[i].level_dB > job.voices[loud].level_dB) loud = i;
    }
    out->reference = int(loud);
    out->referenceRms = rms[loud];
    AudioBuffer sum;
    sum.sampleRateHz = job.rate;
    std::size_t first = 0;                 // 最初の音源が鳴り始める位置
    for (std::size_t i = 0; i < n; ++i) {
        SpatialRirJob s = job.spatial;
        s.config.sampleRateHz = job.rate;
        s.sources = { job.spatial.sources[i] };
        // 整数サンプルの分は足す位置をずらし、端数だけを RIR の遅れに入れる
        const double start = std::max(0.0, job.voices[i].start_s) * job.rate;
        const std::size_t shift = std::size_t(start + 1e-6);
        const double rest = start - double(shift);
        if (rest > 1e-6) s.sources[0].delaySeconds += rest / job.rate;
        const auto part = [&](double q) { if (progress) progress((double(i) + q) / double(n)); };
        if (i == 0) first = shift;
        // 音源か頭が動けば 1 つの RIR で表せないので、直接鳴らす
        if (!s.moves.empty() || i > 0) {
            s.path = i < s.moves.size() ? s.moves[i].path : Trajectory();
            s.facesListener = i < s.moves.size() && s.moves[i].facesListener;
        }
        const bool alone = !s.path;                     // 音源は止まっていて、頭だけが動く
        if (s.turn) {
            const std::function<HeadPose(double)> turn = s.turn;
            // 頭は 1 つなので、時刻を最初の音源に合わせる (動きは、それが鳴り始めてから)
            const double ahead = (double(shift) - double(first)) / job.rate;
            if (i > 0) s.turn = [turn, ahead](double t) { return turn(std::max(t + ahead, 0.0)); };
            if (alone) {
                const std::array<double, 3> at = { s.sources[0].pos[0], s.sources[0].pos[1], s.sources[0].pos[2] };
                s.path = [at](double, double *p) { std::copy(at.begin(), at.end(), p); };
            }
        }
        const bool moves = bool(s.path);
        SpatialRirResult r;
        AudioBuffer w;
        if (moves) {
            if (dry[i].sampleCount() > kMovingMaxSamples) return Result::error(AcousticErrorCode::InvalidArgument, named(i, "too long for a moving source"));
            MovingRender m = runMovingSource(s, dry[i].channels[0], cancel, part);
            out->moving = true;
            const MotionCheck &c = m.moving.motion;
            if (c.problem != MotionProblem::None) { out->motion = c; out->movingVoice = int(i); }
            else if (!alone) {
                out->motion.nearest = std::min(out->motion.nearest, c.nearest);
                out->motion.fastest = std::max(out->motion.fastest, c.fastest);
            }
            out->tailPoints += m.moving.points;
            r = std::move(m.rir);
            w = std::move(m.moving.audio);
            if (cancel && *cancel) r.status = SpatialRirStatus::Cancelled;
        } else {
            r = runSpatialRir(s, false, cancel, part);
        }
        out->status = r.status;
        if (r.status != SpatialRirStatus::Ok) { out->rir = std::move(r); return Result::error(AcousticErrorCode::InvalidArgument, "rir"); }
        const double gain = std::pow(10.0, (job.voices[i].level_dB - job.voices[loud].level_dB) / 20.0) * rms[loud] / rms[i];
        if (!moves) {
            AcousticResult<ConvolvedAudio> wet = ConvolutionEngine().convolve(dry[i], r.rir.rir);
            if (!wet.success()) return Result::error(wet.errorCode(), named(i, wet.message()));
            w = std::move(wet.value().audio);
        }
        sum.channels.resize(w.channelCount());
        for (std::size_t c = 0; c < w.channelCount(); ++c) {
            sum.channels[c].resize(std::max(sum.channels[c].size(), shift + w.sampleCount()), 0.0);
            for (std::size_t k = 0; k < w.sampleCount(); ++k) sum.channels[c][shift + k] += gain * w.channels[c][k];
        }
        // 画面に出す注意 (短くした・頭の情報) は、どれか 1 つの音源で起きたら残す
        const bool cut = i > 0 && out->rir.rir.shortened;
        if (i == 0) out->rir = std::move(r);
        else out->rir.rir.shortened = cut || r.rir.shortened;
    }
    return Result::ok(std::move(sum));
}

} // namespace

AuralRenderResult renderAural(const AuralRenderJob &job, const std::atomic<bool> *cancel,
                              const std::function<void(double)> &progress)
{
    using namespace acoustics;
    AuralRenderResult out;
    const auto fail = [&out](const char *what, const std::string &why) {
        out.error = QStringLiteral("%1: %2").arg(QLatin1String(what), QString::fromStdString(why));
        return out;
    };
    AudioBuffer in, rir;
    if (!job.voices.empty()) {
        AcousticResult<AudioBuffer> sum = mixVoices(job, &out, cancel, [&](double q) { if (progress) progress(0.9 * q); });
        if (out.status != SpatialRirStatus::Ok) return out;
        if (!sum.success()) return fail("mix", sum.message());
        const std::string why = record(job, out.referenceRms, job.voices[std::size_t(out.reference)].level_dB, &sum.value(), &out);
        if (!why.empty()) return fail("microphone", why);
        // 高さ 1 の 1 サンプルと畳み込んでも変わらない。ゲインと書き出しは 1 音源のときと同じ処理を通す
        rir = std::move(sum.value());
        in.sampleRateHz = job.rate;
        in.channels.assign(1, std::vector<double>(1, 1.0));
    } else {
        const AcousticResult<AudioBuffer> dry = QtAcousticAdapter::readWav(job.dryPath);
        if (!dry.success()) return fail("dry", dry.message());
        AcousticResult<AudioBuffer> q = resampleBuffer(audioedit::prepareSource(dry.value(), job.prep), job.rate);
        if (!q.success()) return fail("dry", q.message());
        in = std::move(q.value());
    }
    if (job.voices.empty() && job.rirPath.isEmpty() && job.spatial.path) {
        const std::size_t ways = in.channelCount(), n = in.sampleCount();
        if (n > kMovingMaxSamples) return fail("dry", "too long for a moving source");
        std::vector<double> x(n, 0.0);
        for (const std::vector<double> &c : in.channels) for (std::size_t i = 0; i < n; ++i) x[i] += c[i] / double(ways);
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
        const std::string why = record(job, rmsOf(x), job.mic.source_dB, &m.moving.audio, &out);
        if (!why.empty()) return fail("microphone", why);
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

    if (job.voices.empty() && job.rirPath.isEmpty()) {
        SpatialRirJob s = job.spatial;
        s.config.sampleRateHz = job.rate;
        out.rir = runSpatialRir(s, false, cancel, [&](double q) { if (progress) progress(0.8 * q); });
        out.status = out.rir.status;
        if (out.status != SpatialRirStatus::Ok) return out;
        rir = out.rir.rir.rir;
        if (job.mic.on && out.rir.job.config.format == SpatialFormat::Binaural) {
            // 雑音は畳み込んだ後に足す。その先は、混ぜて鳴らすときと同じ
            AcousticResult<ConvolvedAudio> wet = ConvolutionEngine().convolve(in, rir);
            if (!wet.success()) return fail("WAV", wet.message());
            std::vector<double> mono(in.sampleCount(), 0.0);
            for (const std::vector<double> &c : in.channels) for (std::size_t i = 0; i < mono.size(); ++i) mono[i] += c[i] / double(in.channelCount());
            rir = std::move(wet.value().audio);
            const std::string why = record(job, rmsOf(mono), job.mic.source_dB, &rir, &out);
            if (!why.empty()) return fail("microphone", why);
            in.channels.assign(1, std::vector<double>(1, 1.0));
        }
    } else if (job.voices.empty()) {
        AcousticResult<AudioBuffer> r = QtAcousticAdapter::readWav(job.rirPath);
        if (!r.success()) return fail("RIR", r.message());
        rir = std::move(r.value());
    }
    // ここで止めれば、前に書いたファイルは残る
    if (cancel && *cancel) { out.status = SpatialRirStatus::Cancelled; return out; }
    const AcousticResult<ConvolutionInfo> done = QtAcousticAdapter::convolveBuffers(
        in, rir, job.outPath, job.gainMode, nullptr, nullptr, nullptr, &out.note, job.format);
    if (!done.success()) return fail("WAV", done.message());
    out.info = done.value();
    out.channels = int(rir.channelCount());
    out.seconds = double(out.info.outputLength) / job.rate;
    out.ok = true;
    if (progress) progress(1.0);
    return out;
}

} // namespace ofd
