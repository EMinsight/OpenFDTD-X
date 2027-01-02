// SpatialRirJob.cpp — プロジェクト → 鏡像法の入力
#include "SpatialRirJob.h"

#include "../acoustics/core/AirAbsorption.h"
#include "../acoustics/core/ConvolutionEngine.h"
#include "../core/Project.h"
#include "../core/RoomAcoustics.h"
#include "../io/SofaIO.h"

#include <QFileInfo>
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

// 動きの設定 → 室の座標での位置
acoustics::Trajectory motionPath(const AcousticOpts::ImageSource::Motion &m, const double at[3], const double lo[3], double facing_deg)
{
    typedef AcousticOpts::ImageSource::Motion Motion;
    if (m.kind == Motion::Still || (m.kind == Motion::Points && m.points.isEmpty())) return nullptr;
    if (m.kind == Motion::Points) {
        QVector<Motion::Point> list = m.points;
        std::stable_sort(list.begin(), list.end(), [](const Motion::Point &a, const Motion::Point &b) { return a.t_s < b.t_s; });
        const std::array<double, 3> o = { lo[0], lo[1], lo[2] };
        return [list, o](double t, double *p) {
            int i = 0;
            while (i + 1 < list.size() && list[i + 1].t_s <= t) ++i;
            const Motion::Point &a = list[i], &b = list[std::min(i + 1, int(list.size()) - 1)];
            const double u = b.t_s > a.t_s ? qBound(0.0, (t - a.t_s) / (b.t_s - a.t_s), 1.0) : 0.0;
            for (int k = 0; k < 3; ++k) p[k] = a.pos[k] + u * (b.pos[k] - a.pos[k]) - o[std::size_t(k)];
        };
    }
    const std::array<double, 3> o = { at[0], at[1], at[2] + m.height_m };
    const double front = qDegreesToRadians(facing_deg + m.start_deg), w = 2.0 * M_PI / m.period_s, r = m.radius_m;
    const bool swing = m.kind == Motion::Swing;
    const double sign = m.clockwise ? -1.0 : 1.0;
    return [=](double t, double *p) {
        const double a = front + (swing ? 0.5 * M_PI * std::sin(w * t) : sign * w * t);
        p[0] = o[0] + r * std::cos(a);
        p[1] = o[1] + r * std::sin(a);
        p[2] = o[2];
    };
}

// 頭の動き → 室の座標での向き。動かなければ空
std::function<acoustics::HeadPose(double)> headPath(const AcousticOpts::ImageSource::Motion &m, double front)
{
    typedef AcousticOpts::ImageSource::Motion Motion;
    if (!m.headTurns || (m.headListed && m.headPoints.isEmpty())) return nullptr;
    if (!m.headListed) {
        const double wide = m.turn_deg, w = 2.0 * M_PI / m.turnPeriod_s;
        return [=](double t) { return acoustics::HeadPose(front + wide * std::sin(w * t)); };
    }
    QVector<Motion::Pose> list = m.headPoints;
    std::stable_sort(list.begin(), list.end(), [](const Motion::Pose &a, const Motion::Pose &b) { return a.t_s < b.t_s; });
    return [list, front](double t) {
        const auto after = std::upper_bound(list.begin(), list.end(), t, [](double v, const Motion::Pose &q) { return v < q.t_s; });
        const Motion::Pose &b = after == list.end() ? list.last() : *after, &a = after == list.begin() ? b : *(after - 1);
        const double u = b.t_s > a.t_s ? qBound(0.0, (t - a.t_s) / (b.t_s - a.t_s), 1.0) : 0.0;
        // 179° の次が −179° のような記録でも、近い方へ回る
        const auto mix = [u](double from, double to) { return from + u * std::remainder(to - from, 360.0); };
        return acoustics::HeadPose(front + mix(a.yaw, b.yaw), mix(a.pitch, b.pitch), mix(a.roll, b.roll));
    };
}

// 頭のファイルを読んで config に入れる。戻り値は SofaProblem (0 = 使える、またはファイルの指定なし)
int loadHead(HeadChoice *h, acoustics::SpatialRirConfig *config)
{
    if (h->file.isEmpty()) return 0;
    SofaHead head;
    const SofaProblem why = readSofaHead(h->file, &head);
    if (why != SofaProblem::None) return int(why);
    // 2.5 m より遠い距離どうしの違いは聞こえないほど小さいので、最も遠いものだけでよい
    std::vector<acoustics::HeadImpulses> close;
    int rest = 0;
    for (acoustics::HeadImpulses &q : head.nearer) {
        rest += int(q.direction.size() / 3);
        if (q.distance_m < acoustics::kNearMeters) close.push_back(std::move(q));
    }
    const auto table = acoustics::MeasuredHead::build(head.impulses, config->sampleRateHz, close);
    if (!table.success()) return int(SofaProblem::Unusable);
    config->measured = table.value();
    h->directions = int(table.value()->directions());
    h->rings = int(table.value()->rings().size());
    if (h->rings > 0) h->nearest_m = table.value()->rings().front()->distance_m();
    h->skipped = rest;
    for (const acoustics::HeadImpulses &q : close)
        for (const auto &r : table.value()->rings()) if (r->distance_m() == q.distance_m) h->skipped -= int(q.direction.size() / 3);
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

SpatialRirStatus prepareSpatialRir(const Project &p, SpatialRirJob *job, bool moving, const std::vector<SpatialVoice> &voices, int probe)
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
    const int at = std::min(probe < 0 ? o.probe : probe, int(p.probes().size()) - 1);
    const Probe &r = p.probes().at(at);
    const double v[3] = { r.x, r.y, r.z };
    job->number = at + 1;
    for (int k = 0; k < 3; ++k) {
        job->receiver[k] = v[k] - lo[k];
        if (!(job->receiver[k] >= 0.0 && job->receiver[k] <= job->room.size[k])) return St::ReceiverOutside;
    }
    job->number = 0;

    const auto motionOf = [&](std::size_t i) {
        return all[i].hasMotion ? all[i].motion : i == 0 ? o.motion : SourceMotion();
    };
    SpatialRirConfig &c = job->config;
    c.sampleRateHz = std::max(a.sampleRate, 32000);
    job->head.file = o.hrtf;
    c.format = SpatialFormat(qBound(0, o.format, int(SpatialFormat::Surround222)));
    c.maxOrder = o.maxOrder > 0 ? o.maxOrder : -1;
    c.durationSeconds = o.duration_s;
    if (c.format == SpatialFormat::Binaural) {
        for (std::size_t i = 0; i < job->sources.size(); ++i) {
            if (moving && motionOf(i).kind != SourceMotion::Still) continue;     // 道筋は、鳴らすときに調べる
            double d2 = 0.0;
            for (int k = 0; k < 3; ++k) d2 += std::pow(job->sources[i].pos[k] - job->receiver[k], 2);
            if (std::sqrt(d2) > c.head.radius * kNearestRadii) continue;
            job->number = int(i) + 1;
            return St::SourceInHead;
        }
    }
    c.facing_deg = o.faceSource ? bearing_deg(job->receiver, job->sources[0].pos) : o.facing_deg;
    if (moving) {
        for (std::size_t i = 0; i < (voices.empty() ? 1 : all.size()); ++i) {
            const SourceMotion m = motionOf(i);
            SpatialRirJob::Move to;
            to.path = motionPath(m, job->receiver, lo, c.facing_deg);
            to.facesListener = to.path && m.facesListener;
            if (i == 0) { job->path = to.path; job->facesListener = to.facesListener; }
            if (!voices.empty()) job->moves.push_back(to);
        }
        job->turn = headPath(o.motion, c.facing_deg);
        if (job->turn && !job->path) {
            const std::array<double, 3> at = { job->sources[0].pos[0], job->sources[0].pos[1], job->sources[0].pos[2] };
            job->path = [at](double, double *p) { std::copy(at.begin(), at.end(), p); };
        }
    }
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

SpatialRirStatus prepareSpatialSet(const Project &p, SpatialSetJob *job)
{
    typedef SpatialRirStatus St;
    *job = SpatialSetJob();
    SpatialRirJob one;
    std::vector<SpatialRirJob> at;
    for (int i = 0; i < std::max(1, int(p.probes().size())); ++i) {
        job->receiver = i + 1;
        const St s = prepareSpatialRir(p, &one, false, {}, i);
        if (s != St::Ok) { job->takes = { one }; return s; }
        at.push_back(one);
    }
    job->receiver = 0;
    const acoustics::SpatialFormat f = one.config.format;
    if (f == acoustics::SpatialFormat::Surround51 || f == acoustics::SpatialFormat::Surround222) return St::BadInput;
    for (int k = 0; k < 3; ++k) job->origin[k] = p.mesh(k).min();
    job->sources = int(one.sources.size());
    job->receivers = int(at.size());
    for (std::size_t s = 0; s < one.sources.size(); ++s)
        for (const SpatialRirJob &q : at) {
            job->takes.push_back(q);
            job->takes.back().sources = { q.sources[s] };
        }
    return St::Ok;
}

SpatialSetResult runSpatialSet(const SpatialSetJob &job, const std::atomic<bool> *cancel,
                               const std::function<void(double)> &progress)
{
    using namespace acoustics;
    typedef SpatialRirStatus St;
    SpatialSetResult out;
    if (job.takes.empty()) { out.status = St::BadInput; return out; }
    out.about.job = job.takes[0];
    SpatialRirConfig head = job.takes[0].config;
    if (head.format == SpatialFormat::Binaural) {
        out.about.job.number = loadHead(&out.about.job.head, &head);
        if (out.about.job.number) { out.status = St::BadHead; return out; }
    }
    const std::size_t m = job.takes.size();
    std::size_t longest = 0;
    for (std::size_t i = 0; i < m; ++i) {
        const SpatialRirJob &t = job.takes[i];
        SpatialRirConfig c = t.config;
        c.measured = head.measured;
        AcousticResult<SpatialRir> r = renderSpatialRir(t.room, t.sources, t.receiver, c, [&](double q) {
            if (progress) progress((double(i) + q) / double(m));
            return !(cancel && *cancel);
        });
        if (!r.success()) { out.status = cancel && *cancel ? St::Cancelled : St::BadInput; return out; }
        SpatialRir &v = r.value();
        // 短い応答も、最も長いものに合わせて 0 で埋めて書く
        longest = std::max(longest, v.rir.sampleCount());
        if (double(longest) * double(v.rir.channelCount()) * double(m) > kSpatialSetMaxSamples) {
            out.tooLarge = true;
            out.status = St::BadInput;
            return out;
        }
        SpatialRir &a = out.about.rir;
        if (v.shortened && (!a.shortened || v.rir.sampleCount() < a.rir.sampleCount())) {
            a.rir.sampleRateHz = v.rir.sampleRateHz;            // 途中で切れたうち、最も短いものの長さを言う
            a.rir.channels.assign(1, std::vector<double>(v.rir.sampleCount(), 0.0));
        }
        a.shortened = a.shortened || v.shortened;
        a.nearestMeters = std::min(a.nearestMeters, v.nearestMeters);
        out.rir.push_back(std::move(v.rir));
    }
    out.status = out.about.status = St::Ok;
    return out;
}

bool writeSpatialSet(const QString &path, const QString &title, const SpatialSetJob &job, const SpatialSetResult &r, QString *err)
{
    using acoustics::SpatialFormat;
    if (job.takes.empty() || r.rir.size() != job.takes.size()) return false;
    const SpatialRirJob &first = job.takes[0];
    SofaRoomSet s;
    s.title = title;
    s.sampleRateHz = r.rir[0].sampleRateHz;
    for (int k = 0; k < 3; ++k) {
        s.corner[0][k] = job.origin[k];
        s.corner[1][k] = job.origin[k] + first.room.size[k];
    }
    s.comment = QStringLiteral("Computed with the image-source method, not measured. Time 0 is the emission of the source. "
                               "Amplitude 1 is the direct sound of a source of gain 1 at 1 m. The gain, delay and directivity of each "
                               "source are included. Diffraction and objects in the room are not.");
    if (first.config.format == SpatialFormat::Binaural) {
        s.receiver = SofaRoomSet::Ears;
        s.earRadius_m = first.config.head.radius;
        if (first.head.file.isEmpty()) s.earAzimuth_deg = first.config.head.earAzimuth_deg;
        s.listener = first.head.file.isEmpty() ? QStringLiteral("Rigid-sphere head, left ear then right ear")
                                               : QStringLiteral("Measured head %1, left ear then right ear").arg(QFileInfo(first.head.file).fileName());
    } else if (first.config.format == SpatialFormat::Mono) {
        s.listener = QStringLiteral("One omnidirectional receiver");
    } else {
        s.receiver = SofaRoomSet::Ambisonics;
        s.listener = QStringLiteral("Ambisonics (AmbiX): real spherical harmonics in ACN order with SN3D normalisation, x = view of the listener");
    }
    for (std::size_t i = 0; i < job.takes.size(); ++i) {
        const SpatialRirJob &q = job.takes[i];
        SofaRoomTake t;
        bool aimed = false;
        for (int k = 0; k < 3; ++k) {
            t.source[k] = job.origin[k] + q.sources[0].pos[k];
            t.listener[k] = job.origin[k] + q.receiver[k];
            aimed = aimed || q.sources[0].aim[k] != 0.0;
        }
        if (aimed) std::copy(q.sources[0].aim, q.sources[0].aim + 3, t.aim);
        t.facing_deg = q.config.facing_deg;
        t.ir = &r.rir[i].channels;
        s.takes.push_back(t);
    }
    return writeSofaRoom(path, s, err);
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

MovingRender runMovingSource(const SpatialRirJob &job, const std::vector<double> &dry, const std::atomic<bool> *cancel,
                             const std::function<void(double)> &progress)
{
    using namespace acoustics;
    typedef SpatialRirStatus St;
    MovingRender out;
    SpatialRirResult &r = out.rir;
    r.job = job;
    MovingConfig c;
    const bool ears = job.config.format == SpatialFormat::Binaural;
    // 道筋が使えなければ、計算の前にそう返す
    const double seconds = double(dry.size()) / job.config.sampleRateHz;
    out.moving.motion = checkMotion(job.room, job.receiver, job.path, seconds, ears ? job.config.head.radius : 0.0);
    if (out.moving.motion.problem != MotionProblem::None || dry.empty() || dry.size() > kMovingMaxSamples) {
        r.status = St::BadInput;
        return out;
    }
    if (ears) {
        r.job.number = loadHead(&r.job.head, &r.job.config);
        if (r.job.number) { r.status = St::BadHead; return out; }
    }
    c.rir = r.job.config;
    const std::vector<IsmSource> still(job.sources.begin() + 1, job.sources.end());
    const auto part = [&](double from, double width) {
        return [&, from, width](double q) {
            if (progress) progress(from + width * q);
            return !(cancel && *cancel);
        };
    };
    const auto failed = [&] { r.status = cancel && *cancel ? St::Cancelled : St::BadInput; return out; };
    c.facing = job.turn;
    c.aimAtReceiver = job.facesListener;
    // 頭が動けば、止まった音源も 1 台ずつ同じ計算をする
    const double share = still.empty() ? 1.0 : job.turn ? 1.0 / double(job.sources.size()) : 0.8;
    AcousticResult<MovingAudio> m = renderMovingSource(job.room, job.sources[0], job.path, job.receiver, dry, c, part(0.0, share));
    if (!m.success()) return failed();
    out.moving = std::move(m.value());
    r.rir = out.moving.tail;
    r.rir.nearestMeters = out.moving.motion.nearest;
    const auto add = [&](const AudioBuffer &from) {
        AudioBuffer &to = out.moving.audio;
        const std::size_t n = std::max(to.sampleCount(), from.sampleCount());
        for (std::size_t ch = 0; ch < to.channelCount(); ++ch) {
            to.channels[ch].resize(n, 0.0);
            for (std::size_t i = 0; i < from.sampleCount(); ++i) to.channels[ch][i] += from.channels[ch][i];
        }
    };
    if (job.turn) {
        c.aimAtReceiver = false;
        for (std::size_t i = 0; i < still.size(); ++i) {
            const IsmSource &s = still[i];
            const AcousticResult<MovingAudio> h = renderMovingSource(job.room, s, [&s](double, double *p) { std::copy(s.pos, s.pos + 3, p); },
                                                                     job.receiver, dry, c, part(share * double(i + 1), share));
            if (!h.success()) return failed();
            add(h.value().audio);
            r.rir.shortened = r.rir.shortened || h.value().tail.shortened;
            r.rir.nearestMeters = std::min(r.rir.nearestMeters, h.value().motion.nearest);
        }
    } else if (!still.empty()) {
        const AcousticResult<SpatialRir> h = renderSpatialRir(job.room, still, job.receiver, c.rir, part(share, 1.0 - share));
        if (!h.success()) return failed();
        AudioBuffer in;
        in.sampleRateHz = c.rir.sampleRateHz;
        in.channels.assign(1, dry);
        const AcousticResult<ConvolvedAudio> y = ConvolutionEngine().convolve(in, h.value().rir);
        if (!y.success()) return failed();
        add(y.value().audio);
        r.rir.shortened = r.rir.shortened || h.value().shortened;
        r.rir.nearestMeters = std::min(r.rir.nearestMeters, h.value().nearestMeters);
    }
    r.status = St::Ok;
    return out;
}

} // namespace ofd
