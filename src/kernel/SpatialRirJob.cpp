// SpatialRirJob.cpp — プロジェクト → 鏡像法の入力
#include "SpatialRirJob.h"

#include "../acoustics/core/EnvironmentalNoise.h"
#include "../core/Project.h"
#include "../core/RoomAcoustics.h"

#include <QJsonArray>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace ofd {

namespace {

// ADR-0014 の指向性 → 帯域ごとの a。解けなければ false
bool readDirectivity(const QJsonValue &v, double *a)
{
    std::vector<double> list;
    if (v.isUndefined() || v.isNull()) list = { 1.0 };
    else if (v.isDouble()) list = { v.toDouble() };
    else if (v.isString()) {
        static const struct { const char *name; double a; } known[] = {
            { "omni", 1.0 }, { "subcardioid", 0.7 }, { "cardioid", 0.5 },
            { "supercardioid", (std::sqrt(3.0) - 1.0) / 2.0 }, { "hypercardioid", 0.25 }, { "figure8", 0.0 } };
        for (const auto &k : known) if (v.toString() == QLatin1String(k.name)) list = { k.a };
    } else if (v.isArray()) {
        const QJsonArray q = v.toArray();
        for (const QJsonValue &e : q) list.push_back(e.toDouble(-1.0));
    }
    if (list.empty() || list.size() > 6) return false;
    for (double x : list) if (!(x >= 0.0 && x <= 1.0)) return false;
    for (int b = 0; b < acoustics::kIsmBands; ++b) a[b] = list[std::min<std::size_t>(std::size_t(b), list.size() - 1)];
    return true;
}

} // namespace

QString spatialFormatTag(acoustics::SpatialFormat f)
{
    using acoustics::SpatialFormat;
    switch (f) {
    case SpatialFormat::Mono:        return QStringLiteral("mono");
    case SpatialFormat::Binaural:    return QStringLiteral("binaural");
    case SpatialFormat::Ambisonics1: return QStringLiteral("ambix1");
    case SpatialFormat::Ambisonics2: return QStringLiteral("ambix2");
    case SpatialFormat::Ambisonics3: return QStringLiteral("ambix3");
    case SpatialFormat::Surround51:  return QStringLiteral("5.1ch");
    case SpatialFormat::Surround222: return QStringLiteral("22.2ch");
    }
    return QString();
}

SpatialRirStatus prepareSpatialRir(const Project &p, SpatialRirJob *job)
{
    using namespace acoustics;
    typedef SpatialRirStatus St;
    *job = SpatialRirJob();
    const AcousticOpts &a = p.acoustic();
    double lo[3];
    for (int k = 0; k < 3; ++k) {
        if (!p.mesh(k).isValid()) return St::NoMesh;
        lo[k] = p.mesh(k).min();
        job->room.size[k] = p.mesh(k).max() - lo[k];
        if (!(job->room.size[k] > 0.0)) return St::NoMesh;
    }
    for (const AcousticOpts::RoomFill &f : a.roomFills)
        if (f.extra.value("enabled").toBool(true)) return St::NotBox;
    job->objects = int(p.geometries().size());
    if (p.feeds().isEmpty()) return St::NoSource;
    if (p.probes().isEmpty()) return St::NoReceiver;

    double alpha[6][6];
    if (!roomac::faceAbsorption(a, job->room.size, alpha)) return St::NoAbsorption;
    const double temp = a.ga.hasTemp ? a.ga.temperatureC : 20.0;
    const double humid = a.ga.hasHumid ? a.ga.humidityPct : 50.0;
    const double press = a.ga.hasPress ? a.ga.pressureKpa : 101.325;
    const bool air = !a.ga.hasAir || a.ga.airAbsorption;
    job->room.soundSpeed = roomac::soundSpeed(temp);
    job->room.angleDependent = a.angleDependentAbsorption;
    // 散乱係数は外部の幾何音響ソルバーと同じ設定。帯域別の配列は、ファイルに書いたものだけ
    QJsonArray scatter;
    if (a.ga.scatteringIsArray)
        scatter = p.ofdxExtra().value("acoustic").toObject().value("ga").toObject().value("scattering").toArray();
    if (scatter.isEmpty()) scatter.append(a.ga.scattering);
    for (int b = 0; b < kIsmBands; ++b) {
        for (int w = 0; w < 6; ++w) job->room.alpha[w][b] = alpha[w][std::min(b, 5)];
        job->room.scatter[b] = qBound(0.0, scatter.at(std::min(b, int(scatter.size()) - 1)).toDouble(), 1.0);
        if (air) job->room.airDbPerM[b] = outdoor::airAbsorptionDbPerM(kIsmBandHz[b], temp, humid, press);
    }
    for (int b = 0; b < 6; ++b) job->predictedRt[b] = eyringTime(job->room, b);

    const int n = a.multiSource ? int(p.feeds().size()) : 1;
    for (int i = 0; i < n; ++i) {
        const Feed &f = p.feeds().at(i);
        const AcousticOpts::FeedDrive d = i < a.feedDrives.size() ? a.feedDrives.at(i) : AcousticOpts::FeedDrive();
        IsmSource s;
        const double v[3] = { f.x, f.y, f.z };
        job->number = i + 1;
        for (int k = 0; k < 3; ++k) {
            s.pos[k] = v[k] - lo[k];
            s.aim[k] = d.hasAim ? d.aim[k] : 0.0;
            if (!(s.pos[k] >= 0.0 && s.pos[k] <= job->room.size[k])) return St::SourceOutside;
        }
        s.gain = d.gain;
        s.delaySeconds = d.delaySec;
        if (!readDirectivity(d.directivity, s.a) || (d.isDirectional() && d.aimIsZero())) return St::BadDirectivity;
        job->sources.push_back(s);
    }
    const AcousticOpts::ImageSource &o = a.imageSource;
    const int at = std::min(o.probe, int(p.probes().size()) - 1);
    const Probe &r = p.probes().at(at);
    const double v[3] = { r.x, r.y, r.z };
    job->number = at + 1;
    for (int k = 0; k < 3; ++k) {
        job->receiver[k] = v[k] - lo[k];
        if (!(job->receiver[k] >= 0.0 && job->receiver[k] <= job->room.size[k])) return St::ReceiverOutside;
    }
    job->number = 0;

    SpatialRirConfig &c = job->config;
    c.sampleRateHz = std::max(a.sampleRate, 32000);
    c.format = SpatialFormat(qBound(0, o.format, int(SpatialFormat::Surround222)));
    c.maxOrder = o.maxOrder > 0 ? o.maxOrder : -1;
    c.durationSeconds = o.duration_s;
    c.facing_deg = o.facing_deg;
    if (o.faceSource) {
        const double dx = job->sources[0].pos[0] - job->receiver[0], dy = job->sources[0].pos[1] - job->receiver[1];
        c.facing_deg = std::hypot(dx, dy) > 1e-9 ? qRadiansToDegrees(std::atan2(dy, dx)) : 0.0;
    }
    return St::Ok;
}

SpatialRirResult runSpatialRir(const SpatialRirJob &job, bool metrics, const std::atomic<bool> *cancel,
                               const std::function<void(double)> &progress)
{
    using namespace acoustics;
    typedef SpatialRirStatus St;
    SpatialRirResult out;
    out.job = job;
    const auto part = [&](double from, double width) {
        return [&, from, width](double q) {
            if (progress) progress(from + width * q);
            return !(cancel && *cancel);
        };
    };
    const auto failed = [&] { out.status = cancel && *cancel ? St::Cancelled : St::BadInput; return out; };
    AcousticResult<SpatialRir> r = renderSpatialRir(job.room, job.sources, job.receiver, job.config, part(0.0, metrics ? 0.4 : 1.0));
    if (!r.success()) return failed();
    out.rir = std::move(r.value());
    if (metrics) {
        SpatialRirConfig c = job.config;
        c.durationSeconds = out.rir.rir.durationSeconds();
        const double late = c.durationSeconds - out.rir.directSeconds - 0.08;
        const AcousticResult<SpatialMetrics> m =
            spatialMetrics(job.room, job.sources, job.receiver, c, std::max(late, 0.0), part(0.4, 0.4));
        if (cancel && *cancel) return failed();
        if (m.success()) out.spatial = m.value();
        c.format = SpatialFormat::Mono;
        const AcousticResult<SpatialRir> mono = renderSpatialRir(job.room, job.sources, job.receiver, c, part(0.8, 0.15));
        if (!mono.success()) return failed();
        const std::vector<double> &x = mono.value().rir.channels[0];
        // 計算した RIR に雑音は無い。末尾を雑音とみなして引いたり、反射の谷で評価を
        // 打ち切ったりしない (途中で切った RIR は、末尾のレベルの条件で無効になる)
        RirAnalyzerConfig how;
        how.metrics.schroeder.noiseCompensation = false;
        how.metrics.schroeder.analysisEndMarginDb = -40.0;
        const AcousticResult<RirAnalysisResult> an =
            RirAnalyzer(how).analyze(ArrayView<const double>(x.data(), x.size()), c.sampleRateHz);
        out.analysed = an.success();
        if (an.success()) out.analysis = an.value();
    }
    if (progress) progress(1.0);
    out.status = St::Ok;
    return out;
}

} // namespace ofd
