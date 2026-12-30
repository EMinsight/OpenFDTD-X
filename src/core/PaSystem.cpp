// PaSystem.cpp — 拡声用スピーカー
#include "PaSystem.h"

#include "AimDirection.h"
#include "Project.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ofd {
namespace {

const double kDeg = 3.14159265358979323846 / 180.0;

double distance(const double p[3], const double q[3])
{
    return std::sqrt((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]));
}

double reverbTime(const AcousticOpts &a, int band)
{
    return band < 0 ? (roomac::rt60(a, 2) + roomac::rt60(a, 3)) / 2.0 : roomac::rt60(a, std::min(band, 5));
}

// 2 つの帯域のエネルギー平均
acoustics::SpeakerBand polarBand(const acoustics::SpeakerPolar &p, int band)
{
    // 中音域は 500 Hz と 1 kHz のオクターブ帯域。2 つの値の間 (√2 倍ずれた中心) ではなく、帯域ごとの平均をとる
    if (band >= 0) return acoustics::bandFromPolar(p, 125.0 * std::pow(2.0, std::min(band, 5)));
    acoustics::SpeakerBand a = acoustics::bandFromPolar(p, 500.0);
    const acoustics::SpeakerBand b = acoustics::bandFromPolar(p, 1000.0);
    const auto mean = [](double x, double y) { return 10.0 * std::log10(0.5 * (std::pow(10.0, 0.1 * x) + std::pow(10.0, 0.1 * y))); };
    for (std::size_t i = 0; i < a.h.size(); ++i) { a.h[i] = mean(a.h[i], b.h[i]); a.v[i] = mean(a.v[i], b.v[i]); }
    a.q = 2.0 / (1.0 / a.q + 1.0 / b.q);
    return a;
}

} // namespace

double PaSpeaker::directivityDb(const double q[3]) const
{
    if (!directional) return 0.0;
    const double d[3] = { q[0] - pos[0], q[1] - pos[1], q[2] - pos[2] };
    const double ca = std::cos(az * kDeg), sa = std::sin(az * kDeg), ce = std::cos(el * kDeg), se = std::sin(el * kDeg);
    const double local[3] = { d[0] * ce * ca + d[1] * ce * sa + d[2] * se, -d[0] * sa + d[1] * ca,
                              -d[0] * se * ca - d[1] * se * sa + d[2] * ce };
    return band.gainDb(local);
}

namespace pa {

const double kReceiver[4][2] = { { 0.30, 0.50 }, { 0.60, 0.20 }, { 0.60, 0.80 }, { 0.85, 0.50 } };

void receiver(const AcousticOpts &a, int i, double out[3])
{
    const int k = std::min(std::max(i, 0), 3);
    out[0] = kReceiver[k][0] * a.roomL;
    out[1] = kReceiver[k][1] * a.roomW;
    out[2] = 1.2;
}

void aimAt(PaSpeaker *s, const double q[3])
{
    const double dx = q[0] - s->pos[0], dy = q[1] - s->pos[1], dz = q[2] - s->pos[2];
    s->az = std::atan2(dy, dx) / kDeg;
    s->el = std::atan2(dz, std::hypot(dx, dy)) / kDeg;
}

QVector<PaSpeaker> layout(const AcousticOpts &a, int band)
{
    const double L = a.roomL, W = a.roomW, H = a.roomH;
    QVector<PaSpeaker> sp;
    const auto add = [&](const char *id, const char *kind, double x, double y, double z, bool on) {
        PaSpeaker s;
        s.id = QString::fromUtf8(id);
        s.kindKey = QString::fromUtf8(kind);
        s.pos[0] = x; s.pos[1] = y; s.pos[2] = z;
        s.on = on;
        sp.push_back(s);
    };
    // プロセニアム両脇のメイン (L/R)、センタークラスタ (C)、
    // フロントフィル (F, 既定 OFF)、ディレイタワー (T, 奥行 25m 以上で ON)
    add("L", "rah_sp_line8", 0.04 * L, 0.22 * W, 0.55 * H, true);
    add("R", "rah_sp_line8", 0.04 * L, 0.78 * W, 0.55 * H, true);
    add("C", "rah_sp_point", 0.03 * L, 0.50 * W, 0.62 * H, true);
    add("F", "rah_sp_front", 0.08 * L, 0.50 * W, 0.12 * H, false);
    add("T", "rah_sp_tower", 0.60 * L, 0.50 * W, 0.35 * H, L >= 25.0);
    for (PaSpeaker &s : sp) {      // 設計受音点 = 最も近い解析受音点 P1..P4
        double best = 1e300, p[3];
        for (int i = 0; i < 4; ++i) {
            receiver(a, i, p);
            const double d = distance(s.pos, p);
            if (d < best) { best = d; s.designRcv = i; }
        }
        receiver(a, s.designRcv, p);
        aimAt(&s, p);
        const auto it = a.pa.speakers.constFind(s.id);
        if (it == a.pa.speakers.constEnd()) continue;
        if (it->on >= 0) s.on = it->on > 0;
        s.gainDb = it->gainDb;
        if (it->aimed) { s.az = it->az; s.el = it->el; }
        const auto model = a.pa.models.constFind(it->model);
        if (!it->model.isEmpty() && model != a.pa.models.constEnd() && acoustics::polarProblem(*model).empty()) {
            s.band = polarBand(*model, band);
            s.directional = true;
        } else if (it->coverageH > 0.0 && it->coverageV > 0.0) {
            s.band = acoustics::bandFromCoverage(it->coverageH, it->coverageV);
            s.directional = true;
        }
    }
    return sp;
}

roomac::SeatMetrics seat(const QVector<PaSpeaker> &sp, const double q[3], double T, double V, double *directDb)
{
    T = std::max(0.1, T);
    V = std::max(1.0, V);
    double direct = 0.0, reverb = 0.0;
    for (const PaSpeaker &s : sp) {
        if (!s.on) continue;
        const double r = std::max(1.0, distance(s.pos, q)), w = std::pow(10.0, s.gainDb / 10.0);
        direct += w * std::pow(10.0, 0.1 * s.directivityDb(q)) * 100.0 / (r * r);
        // 同じ正面のレベルなら、残響へ入るエネルギーは指向係数分の 1
        reverb += w / s.band.q * (31200.0 * T / V) * std::exp(-0.04 * r / T);
    }
    if (directDb) *directDb = 10.0 * std::log10(std::max(direct, 1e-12));
    return direct + reverb > 0.0 ? roomac::seatMetricsFromEnergies(direct, reverb, T) : roomac::SeatMetrics();
}

Seats seats(const AcousticOpts &a, const QVector<PaSpeaker> &sp, int band)
{
    Seats out;
    const double T = reverbTime(a, band);
    out.valid = T > 0.0 && std::any_of(sp.begin(), sp.end(), [](const PaSpeaker &s) { return s.on; });
    if (!out.valid) return out;
    const int n = kRows * kColumns;
    double sum = 0.0, sum2 = 0.0, d1 = 0.0, d2 = 0.0;
    for (int r = 0; r < kRows; ++r) for (int c = 0; c < kColumns; ++c) {
        const double q[3] = { (0.10 + 0.85 * ((r + 0.5) / kRows)) * a.roomL, (0.08 + 0.84 * ((c + 0.5) / kColumns)) * a.roomW, 1.2 };
        double d = 0.0;
        const double sti = seat(sp, q, T, a.volume, &d).STI;
        out.sti.push_back(sti);
        out.directDb.push_back(d);
        sum += sti; sum2 += sti * sti;
        d1 += d; d2 += d * d;
    }
    out.stiMean = sum / n;
    out.stiStd = std::sqrt(std::max(0.0, sum2 / n - out.stiMean * out.stiMean));
    out.directMean = d1 / n;
    out.directStd = std::sqrt(std::max(0.0, d2 / n - out.directMean * out.directMean));
    QVector<double> low = out.sti;
    std::sort(low.begin(), low.end());
    const int m = n / 10;
    for (int i = 0; i < m; ++i) out.stiLow += low[i] / m;
    return out;
}

int optimiseAim(const AcousticOpts &a, QVector<PaSpeaker> *sp, int band)
{
    // 一緒に動かすスピーカーの組。mirror は 2 台目を左右対称に
    struct Group { int first, mirror; };
    std::vector<Group> groups;
    int l = -1, moved = 0;
    for (int i = 0; i < sp->size(); ++i) {
        const PaSpeaker &s = sp->at(i);
        if (!s.on || !s.directional) continue;
        ++moved;
        if (s.id == QLatin1String("R") && l >= 0) {
            const PaSpeaker &o = sp->at(l);
            if (o.gainDb == s.gainDb && o.band.h == s.band.h && o.band.v == s.band.v) {
                for (Group &g : groups) if (g.first == l) g.mirror = i;
                continue;
            }
        }
        if (s.id == QLatin1String("L")) l = i;
        groups.push_back({ i, -1 });
    }
    if (groups.empty() || !seats(a, *sp, band).valid) return 0;

    const auto place = [&](QVector<PaSpeaker> *v, const Group &g, double az, double el) {
        PaSpeaker &s = (*v)[g.first];
        s.az = std::remainder(az, 360.0);
        s.el = std::min(std::max(el, -90.0), 90.0);
        if (g.mirror >= 0) { (*v)[g.mirror].az = -s.az; (*v)[g.mirror].el = s.el; }
    };
    const auto score = [&](const QVector<PaSpeaker> &v) { return seats(a, v, band).score(); };

    QVector<PaSpeaker> best = *sp;
    double bestScore = score(best);
    // 出発点: 今の向き、客席の中央、客席の奥
    for (int start = 0; start < 3; ++start) {
        QVector<PaSpeaker> v = *sp;
        if (start > 0)
            for (const Group &g : groups) {
                const double q[3] = { (start == 1 ? 0.5 : 0.85) * a.roomL, v[g.first].pos[1], 1.2 };
                aimAt(&v[g.first], q);
                place(&v, g, v[g.first].az, v[g.first].el);
            }
        double now = score(v);
        for (double step : { 16.0, 8.0, 4.0, 2.0, 1.0 }) {
            for (int round = 0; round < 20; ++round) {
                bool better = false;
                for (const Group &g : groups) for (int k = 0; k < 4; ++k) {
                    QVector<PaSpeaker> t = v;
                    const PaSpeaker &s = v[g.first];
                    const double sign = k % 2 ? -step : step;
                    place(&t, g, s.az + (k < 2 ? sign : 0.0), s.el + (k < 2 ? 0.0 : sign));
                    const double x = score(t);
                    if (x > now + 1e-9) { v = t; now = x; better = true; }
                }
                if (!better) break;
            }
        }
        if (now > bestScore + 1e-9) { best = v; bestScore = now; }
    }
    for (PaSpeaker &s : best) {    // 画面の刻み (1°) に合わせる
        if (!s.on || !s.directional) continue;
        s.az = std::round(s.az);
        s.el = std::round(s.el);
    }
    if (score(best) > score(*sp)) *sp = best;
    return moved;
}

const double kFirstOrder[5] = { 1.0, 0.5, 0.36602540378443865, 0.25, 0.0 };

acoustics::SpeakerBand sourceBand(const AcousticOpts &a, double centreHz, bool *ok)
{
    typedef AcousticOpts::SourceDirectivity D;
    const D &s = a.sourceDirectivity;
    if (ok) *ok = true;
    switch (s.kind) {
    case D::Piston:      return acoustics::bandFromPiston(s.diameter_m, centreHz);
    case D::Coverage:    return acoustics::bandFromCoverage(s.coverageH, s.coverageV);
    case D::LineElement: return acoustics::bandFromLineElement(s.height_m, s.coverageH, centreHz);
    case D::Measured: {
        const auto m = a.pa.models.constFind(s.model);
        if (m != a.pa.models.constEnd() && acoustics::polarProblem(*m).empty()) return acoustics::bandFromPolar(*m, centreHz);
        if (ok) *ok = false;
        return acoustics::SpeakerBand();
    }
    default:             return acoustics::bandFromFirstOrder(kFirstOrder[std::min(std::max(s.pattern, 0), 4)]);
    }
}

double sourceGainDb(const AcousticSourceRow &row, const acoustics::SpeakerBand &directional, const double q[3], bool *ok)
{
    if (ok) *ok = true;
    if (row.kind == AcousticSourceRow::Omni) return 0.0;
    double x[3];
    if (row.kind == AcousticSourceRow::Bipolar || !parseAim(row.aim, x)) {    // バイポーラは形が 1 つに決まらない
        if (ok) *ok = false;
        return 0.0;
    }
    // 音源から見た向き: x = 正面、y = 左、z = 上
    double left[3] = { -x[1], x[0], 0.0 };                 // z 軸 x 正面
    const double n = std::hypot(left[0], left[1]);
    if (n > 1e-9) { left[0] /= n; left[1] /= n; }
    else { left[0] = 0.0; left[1] = 1.0; }
    const double up[3] = { x[1] * left[2] - x[2] * left[1], x[2] * left[0] - x[0] * left[2], x[0] * left[1] - x[1] * left[0] };
    const double d[3] = { q[0] - row.x_m, q[1] - row.y_m, q[2] - row.z_m };
    const auto dot = [&d](const double e[3]) { return d[0] * e[0] + d[1] * e[1] + d[2] * e[2]; };
    const double local[3] = { dot(x), dot(left), dot(up) };
    if (row.kind == AcousticSourceRow::Directional) return directional.gainDb(local);
    return acoustics::bandFromFirstOrder(0.5).gainDb(local);
}

} // namespace pa
} // namespace ofd
