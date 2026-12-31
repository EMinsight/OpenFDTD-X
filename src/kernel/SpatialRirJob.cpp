// SpatialRirJob.cpp — プロジェクト → 鏡像法の入力
#include "SpatialRirJob.h"

#include "../acoustics/core/AirAbsorption.h"
#include "../core/Project.h"
#include "../core/RoomAcoustics.h"
#include "../io/SofaIO.h"

#include <QJsonArray>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>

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

// 面の吸音率・散乱係数・空気吸収・音速。size は入っているものを使う
bool fillRoom(const Project &p, acoustics::ShoeboxRoom *room)
{
    using namespace acoustics;
    const AcousticOpts &a = p.acoustic();
    double alpha[6][6];
    if (!roomac::faceAbsorption(a, room->size, alpha)) return false;
    const double temp = a.ga.hasTemp ? a.ga.temperatureC : 20.0;
    const double humid = a.ga.hasHumid ? a.ga.humidityPct : 50.0;
    const double press = a.ga.hasPress ? a.ga.pressureKpa : 101.325;
    const bool air = !a.ga.hasAir || a.ga.airAbsorption;
    room->soundSpeed = roomac::soundSpeed(temp);
    room->angleDependent = a.angleDependentAbsorption;
    // 散乱係数は外部の幾何音響ソルバーと同じ設定。帯域別の配列は、ファイルに書いたものだけ
    QJsonArray scatter;
    if (a.ga.scatteringIsArray)
        scatter = p.ofdxExtra().value("acoustic").toObject().value("ga").toObject().value("scattering").toArray();
    if (scatter.isEmpty()) scatter.append(a.ga.scattering);
    double usual[6], rough[6][6];
    for (int b = 0; b < 6; ++b)
        usual[b] = qBound(0.0, scatter.at(std::min(b, int(scatter.size()) - 1)).toDouble(), 1.0);
    roomac::faceScattering(a, usual, rough);
    for (int b = 0; b < kIsmBands; ++b) {
        for (int w = 0; w < 6; ++w) {
            room->alpha[w][b] = alpha[w][std::min(b, 5)];
            room->scatter[w][b] = rough[w][std::min(b, 5)];
        }
        if (air) room->airDbPerM[b] = air::absorptionDbPerM(kIsmBandHz[b], temp, humid, press);
    }
    return true;
}

double bearing_deg(const double from[3], const double to[3])
{
    const double dx = to[0] - from[0], dy = to[1] - from[1];
    return std::hypot(dx, dy) > 1e-9 ? qRadiansToDegrees(std::atan2(dy, dx)) : 0.0;
}

// 頭のファイルを読んで config に入れる。戻り値は SofaProblem (0 = 使える、またはファイルの指定なし)
int loadHead(HeadChoice *h, acoustics::SpatialRirConfig *config)
{
    if (h->file.isEmpty()) return 0;
    SofaHead head;
    const SofaProblem why = readSofaHead(h->file, &head);
    if (why != SofaProblem::None) return int(why);
    const auto table = acoustics::MeasuredHead::build(head.impulses, config->sampleRateHz);
    if (!table.success()) return int(SofaProblem::Unusable);
    config->measured = table.value();
    h->directions = int(table.value()->directions());
    h->skipped = head.skipped;
    h->distance_m = head.distance_m;
    h->gap_deg = table.value()->widestGap_deg();
    return 0;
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

SpatialRirStatus prepareSpatialRir(const Project &p, SpatialRirJob *job, const std::vector<SpatialVoice> &voices)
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
    if (p.feeds().isEmpty() && voices.empty()) return St::NoSource;
    if (p.probes().isEmpty()) return St::NoReceiver;

    if (!fillRoom(p, &job->room)) return St::NoAbsorption;
    for (int b = 0; b < 6; ++b) job->predictedRt[b] = eyringTime(job->room, b);

    std::vector<SpatialVoice> all = voices;
    for (int i = 0; voices.empty() && i < (a.multiSource ? int(p.feeds().size()) : 1); ++i) {
        const Feed &f = p.feeds().at(i);
        SpatialVoice q;
        q.pos[0] = f.x; q.pos[1] = f.y; q.pos[2] = f.z;
        if (i < a.feedDrives.size()) q.drive = a.feedDrives.at(i);
        all.push_back(q);
    }
    for (int i = 0; i < int(all.size()); ++i) {
        const AcousticOpts::FeedDrive &d = all[std::size_t(i)].drive;
        const double *v = all[std::size_t(i)].pos;
        IsmSource s;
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
    job->head.file = o.hrtf;
    c.format = SpatialFormat(qBound(0, o.format, int(SpatialFormat::Surround222)));
    c.maxOrder = o.maxOrder > 0 ? o.maxOrder : -1;
    c.durationSeconds = o.duration_s;
    if (c.format == SpatialFormat::Binaural) {
        for (std::size_t i = 0; i < job->sources.size(); ++i) {
            double d2 = 0.0;
            for (int k = 0; k < 3; ++k) d2 += std::pow(job->sources[i].pos[k] - job->receiver[k], 2);
            if (std::sqrt(d2) > c.head.radius * kNearestRadii) continue;
            job->number = int(i) + 1;
            return St::SourceInHead;
        }
    }
    c.facing_deg = o.faceSource ? bearing_deg(job->receiver, job->sources[0].pos) : o.facing_deg;
    return St::Ok;
}

QString spatialInputKey(const acoustics::ShoeboxRoom &room, const std::vector<acoustics::IsmSource> &sources)
{
    QString k;
    const auto add = [&k](double v) { k += QString::number(v, 'g', 17) + QLatin1Char(' '); };
    for (double v : room.size) add(v);
    for (int b = 0; b < acoustics::kIsmBands; ++b) {
        add(room.airDbPerM[b]);
        for (int w = 0; w < 6; ++w) { add(room.scatter[w][b]); add(room.alpha[w][b]); }
    }
    add(room.angleDependent);
    add(room.soundSpeed);
    for (const acoustics::IsmSource &s : sources) {
        for (int i = 0; i < 3; ++i) { add(s.pos[i]); add(s.aim[i]); }
        for (double a : s.a) add(a);
        add(s.gain);
        add(s.delaySeconds);
    }
    return k;
}

SpatialRirStatus prepareSeatMap(const Project &p, const double size[3], const double source[3],
                                const std::vector<std::array<double, 3>> &seats, std::size_t lateFrom, SeatMapJob *job)
{
    typedef SpatialRirStatus St;
    *job = SeatMapJob();
    job->lateFrom = lateFrom;
    acoustics::IsmSource s;
    bool inside = true;
    for (int k = 0; k < 3; ++k) {
        if (!(size[k] > 0.0)) return St::NoMesh;
        job->room.size[k] = size[k];
        s.pos[k] = source[k];
        inside = inside && source[k] >= 0.0 && source[k] <= size[k];
    }
    if (!inside) return St::SourceOutside;
    for (const std::array<double, 3> &q : seats)
        for (std::size_t k = 0; k < 3; ++k) if (!(q[k] >= 0.0 && q[k] <= size[k])) return St::ReceiverOutside;
    if (!fillRoom(p, &job->room)) return St::NoAbsorption;
    job->sources.push_back(s);
    job->seats = seats;
    job->head.file = p.acoustic().imageSource.hrtf;
    return St::Ok;
}

SeatMapResult runSeatMap(const SeatMapJob &job, const std::atomic<bool> *cancel,
                         const std::function<void(double)> &progress)
{
    using namespace acoustics;
    SeatMapResult out;
    const std::size_t n = job.seats.size();
    out.seats.resize(n);
    out.head = job.head;
    SpatialRirConfig common;
    common.maxPaths = 200000;                      // 小さな室で、後期の鏡像が増えすぎないように
    out.number = loadHead(&out.head, &common);
    if (out.number) {
        out.status = SpatialRirStatus::BadHead;
        return out;
    }
    std::atomic<std::size_t> next(0), done(0);
    std::atomic<bool> bad(false);
    std::mutex lock;
    const auto stop = [&] { return bad || (cancel && *cancel); };
    // 席は互いに独立なので、手分けしても結果は同じ
    const auto work = [&] {
        for (std::size_t k = next++; k < n && !stop(); k = next++) {
            const std::size_t i = n - 1 - k;       // 時間のかかる後ろの席 (後期も計算) から
            SpatialRirConfig c = common;
            c.facing_deg = bearing_deg(job.seats[i].data(), job.sources[0].pos);
            try {
                const AcousticResult<SpatialMetrics> m =
                    spatialMetrics(job.room, job.sources, job.seats[i].data(), c, i >= job.lateFrom ? 0.92 : 0.0,
                                   [&](double) { return !stop(); });
                if (m.success()) out.seats[i] = m.value();
                else bad = true;
            } catch (...) { bad = true; }          // メモリ不足など
            const std::lock_guard<std::mutex> hold(lock);
            if (progress) progress(double(++done) / double(n));
        }
    };
    std::vector<std::thread> crew;
    const std::size_t hands = std::min<std::size_t>({ std::max(1u, std::thread::hardware_concurrency()), 8, std::max<std::size_t>(n, 1) });
    for (std::size_t i = 1; i < hands; ++i) crew.emplace_back(work);
    work();
    for (std::thread &t : crew) t.join();
    out.status = cancel && *cancel ? SpatialRirStatus::Cancelled : bad ? SpatialRirStatus::BadInput : SpatialRirStatus::Ok;
    return out;
}

SpatialRirResult runSpatialRir(const SpatialRirJob &job, bool metrics, const std::atomic<bool> *cancel,
                               const std::function<void(double)> &progress)
{
    using namespace acoustics;
    typedef SpatialRirStatus St;
    SpatialRirResult out;
    out.job = job;
    if (metrics || job.config.format == SpatialFormat::Binaural) {
        out.job.number = loadHead(&out.job.head, &out.job.config);
        if (out.job.number) {
            out.status = St::BadHead;
            return out;
        }
    }
    const auto part = [&](double from, double width) {
        return [&, from, width](double q) {
            if (progress) progress(from + width * q);
            return !(cancel && *cancel);
        };
    };
    const auto failed = [&] { out.status = cancel && *cancel ? St::Cancelled : St::BadInput; return out; };
    AcousticResult<SpatialRir> r = renderSpatialRir(job.room, job.sources, job.receiver, out.job.config, part(0.0, metrics ? 0.4 : 1.0));
    if (!r.success()) return failed();
    out.rir = std::move(r.value());
    if (metrics) {
        SpatialRirConfig c = out.job.config;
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
