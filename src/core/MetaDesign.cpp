// MetaDesign.cpp
#include "MetaDesign.h"
#include "Project.h"
#include "../io/GdsIO.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace ofd {

namespace {

const double kPi = 3.14159265358979323846;
const double kDeg = kPi / 180.0;

struct Pick { double size = 0.0, phase = 0.0, t0 = 0.0; };

double wrap180(double d) { return d - 360.0 * std::round(d / 360.0); }

// ライブラリの点と、その間を 1 nm 刻みで線形補間した候補。位相が大きく飛ぶ区間
// (展開が信用できない) と、失敗した点をまたぐ区間は補間しない。
QVector<Pick> candidates(const MetaPhaseLibrary &lib)
{
    QVector<Pick> out;
    for (int i = 0; i < lib.points.size(); ++i) {
        const MetaPhasePoint &a = lib.points[i];
        if (!a.ok) continue;
        out.push_back({ a.size_nm, a.phase_deg, a.t0 });
        if (i + 1 >= lib.points.size()) continue;
        const MetaPhasePoint &b = lib.points[i + 1];
        if (!b.ok || std::fabs(b.phase_deg - a.phase_deg) > 120.0) continue;
        const int n = qBound(1, int(std::ceil(b.size_nm - a.size_nm - 1e-9)), 200);
        for (int k = 1; k < n; ++k) {
            const double w = double(k) / n;
            out.push_back({ a.size_nm + w * (b.size_nm - a.size_nm),
                            a.phase_deg + w * (b.phase_deg - a.phase_deg),
                            a.t0 + w * (b.t0 - a.t0) });
        }
    }
    return out;
}

struct Assignment {
    double offset = 0.0;
    double efficiency = 0.0, rms = 0.0;
    QVector<Pick> picks;           // targets と 1:1
};

// 目標の波面への寄与 √T cos(φ − φ目標 − offset) が最大の寸法を選ぶ。offset は
// 光の働きを変えないので、1° 刻みで全部試して効率が最大のものを使う。
Assignment assign(const QVector<double> &targets, const QVector<Pick> &cand)
{
    Assignment out;
    if (targets.isEmpty() || cand.isEmpty()) return out;
    auto bin = [](double deg) {
        const int b = int(std::lround(deg - 360.0 * std::floor(deg / 360.0)));
        return b % 360;
    };
    // 位相 1° ごとに最良の候補とその寄与
    QVector<int> best(360, 0);
    QVector<std::complex<double>> gain(360);
    for (int b = 0; b < 360; ++b) {
        double top = -2.0;
        for (int c = 0; c < cand.size(); ++c) {
            const double g = std::sqrt(std::max(cand[c].t0, 0.0))
                             * std::cos((cand[c].phase - b) * kDeg);
            if (g > top + 1e-12) { top = g; best[b] = c; }
        }
        const Pick &p = cand[best[b]];
        gain[b] = std::polar(std::sqrt(std::max(p.t0, 0.0)), (p.phase - b) * kDeg);
    }
    QVector<double> hist(360, 0.0);
    for (const double t : targets) hist[bin(t)] += 1.0;
    double top = -1.0;
    int off = 0;
    for (int o = 0; o < 360; ++o) {
        std::complex<double> s = 0.0;
        for (int b = 0; b < 360; ++b) s += hist[b] * gain[(b + o) % 360];
        if (std::norm(s) > top * (1.0 + 1e-12)) { top = std::norm(s); off = o; }
    }
    out.offset = off;
    std::complex<double> sum = 0.0;
    double sq = 0.0;
    out.picks.reserve(targets.size());
    for (const double t : targets) {
        const Pick &p = cand[best[bin(t + off)]];
        const double err = wrap180(p.phase - t - off);
        sum += std::polar(std::sqrt(std::max(p.t0, 0.0)), err * kDeg);
        sq += err * err;
        out.picks.push_back(p);
    }
    const double n = targets.size();
    out.efficiency = std::norm(sum) / (n * n);
    out.rms = std::sqrt(sq / n);
    return out;
}

bool specOk(const MetaDesignSpec &s)
{
    // NaN は比較がすべて偽になるので、正の条件の否定で弾く
    if (!(s.period_nm > 0.0 && s.lambda_nm > 0.0 && s.exitIndex > 0.0)) return false;
    if (!std::isfinite(s.period_nm) || !std::isfinite(s.lambda_nm)
        || !std::isfinite(s.exitIndex)) return false;
    switch (s.kind) {
    case MetaPhaseKind::Lens:
        return s.focal_um > 0.0 && std::isfinite(s.focal_um);
    case MetaPhaseKind::Steering:
        return std::fabs(s.angle_deg) > 0.0 && std::fabs(s.angle_deg) < 90.0;
    case MetaPhaseKind::Vortex:
        return s.charge != 0 && std::abs(s.charge) <= 20;
    }
    return false;
}

} // namespace

double metaTargetPhase_deg(const MetaDesignSpec &s, double x, double y)
{
    const double k = 360.0 * s.exitIndex / s.lambda_nm;   // [deg/nm]
    switch (s.kind) {
    case MetaPhaseKind::Lens: {
        const double f = s.focal_um * 1e3, r2 = x * x + y * y;
        return -k * r2 / (std::sqrt(r2 + f * f) + f);     // = k (f − √(r²+f²)) (桁落ち回避)
    }
    case MetaPhaseKind::Steering:
        return k * std::sin(s.angle_deg * kDeg) * x;
    case MetaPhaseKind::Vortex:
        return s.charge * std::atan2(y, x) / kDeg;
    }
    return 0.0;
}

MetaDesign designMetasurface(const MetaDesignSpec &s, const MetaPhaseLibrary &lib)
{
    MetaDesign d;
    const double ap = s.aperture_um * 1e3;
    if (!specOk(s) || !(ap >= 2.0 * s.period_nm) || !std::isfinite(ap)) {
        d.error = MetaDesignError::BadSpec;
        return d;
    }
    const double across = ap / s.period_nm;
    if (0.25 * kPi * across * across > kMetaMaxSites) {
        d.error = MetaDesignError::TooMany;
        return d;
    }
    const double kp = 360.0 * s.exitIndex / s.lambda_nm * s.period_nm;
    if (s.kind == MetaPhaseKind::Lens)
        d.step_deg = kp * (0.5 * ap) / std::hypot(0.5 * ap, s.focal_um * 1e3);
    else if (s.kind == MetaPhaseKind::Steering)
        d.step_deg = kp * std::fabs(std::sin(s.angle_deg * kDeg));
    if (d.step_deg >= 180.0) {
        d.error = MetaDesignError::Undersampled;
        return d;
    }
    const QVector<Pick> cand = candidates(lib);
    if (cand.isEmpty()) {
        d.error = MetaDesignError::NoLibrary;
        return d;
    }
    const int n = int(std::floor(across + 1e-9));
    QVector<double> targets;
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            MetaSite q;
            q.x_nm = (i - 0.5 * (n - 1)) * s.period_nm;
            q.y_nm = (j - 0.5 * (n - 1)) * s.period_nm;
            if (std::hypot(q.x_nm, q.y_nm) > 0.5 * ap) continue;
            q.target_deg = metaTargetPhase_deg(s, q.x_nm, q.y_nm);
            targets.push_back(q.target_deg);
            d.sites.push_back(q);
        }
    }
    const Assignment a = assign(targets, cand);
    for (int i = 0; i < d.sites.size(); ++i) {
        d.sites[i].size_nm = a.picks[i].size;
        d.sites[i].phase_deg = a.picks[i].phase - a.offset;
        d.sites[i].t0 = a.picks[i].t0;
    }
    d.offset_deg = a.offset;
    d.efficiency = a.efficiency;
    d.rmsError_deg = a.rms;
    return d;
}

QString MetaDesign::toCsv() const
{
    QString s = QStringLiteral("x_nm,y_nm,size_nm,target_deg,phase_deg,T0\n");
    for (const MetaSite &q : sites)
        s += QStringLiteral("%1,%2,%3,%4,%5,%6\n")
                 .arg(q.x_nm, 0, 'g', 10).arg(q.y_nm, 0, 'g', 10)
                 .arg(q.size_nm, 0, 'g', 8).arg(q.target_deg, 0, 'f', 3)
                 .arg(q.phase_deg, 0, 'f', 3).arg(q.t0, 0, 'g', 6);
    return s;
}

MetaSteeringCell designSteeringCell(const MetaDesignSpec &s, const MetaPhaseLibrary &lib)
{
    MetaSteeringCell c;
    if (s.kind != MetaPhaseKind::Steering || !specOk(s)) {
        c.error = MetaDesignError::BadSpec;
        return c;
    }
    const double ratio = s.lambda_nm / (s.exitIndex * s.period_nm);   // = N sinθ
    const int n = int(std::lround(std::min(ratio / std::fabs(std::sin(s.angle_deg * kDeg)),
                                           1e6)));
    // N = 2 では +1 次と −1 次の位相が同じになり、向きを選べない
    if (n < 3 || ratio / n >= 1.0) {
        c.error = MetaDesignError::Undersampled;
        return c;
    }
    if (n > 100) {
        c.error = MetaDesignError::TooMany;
        return c;
    }
    const QVector<Pick> cand = candidates(lib);
    if (cand.isEmpty()) {
        c.error = MetaDesignError::NoLibrary;
        return c;
    }
    c.order = s.angle_deg > 0.0 ? 1 : -1;
    c.angle_deg = c.order * std::asin(ratio / n) / kDeg;
    QVector<double> targets;
    for (int i = 0; i < n; ++i) targets.push_back(c.order * 360.0 * (i + 0.5) / n);
    const Assignment a = assign(targets, cand);
    for (const Pick &p : a.picks) c.sizes_nm.push_back(p.size);
    c.efficiency = a.efficiency;
    return c;
}

int applyRcwaMetaSupercell(OpticalOpts &o, int layer, const QVector<double> &sizes)
{
    if (sizes.isEmpty()) return 1;
    if (layer < 2 || layer > o.rcwaLayerList.size() - 1) return 2;
    const int n = sizes.size();
    QVector<RcwaShape> shapes;
    for (int i = 0; i < n; ++i) {
        const bool cross = o.metaShape == 2;
        RcwaLatticeCell c;
        if (!rcwaMetaCell(o.metaShape, o.metaPeriod_nm, cross ? o.metaDiameter_nm : sizes[i],
                          cross ? sizes[i] : o.metaCrossL_nm, o.metaCrossW_nm, layer, &c))
            return 1;
        for (RcwaShape &sh : c.shapes) sh.cx_nm += i * o.metaPeriod_nm;
        shapes += c.shapes;
    }
    // 他の層の模様は単位セルごとに繰り返す。形状の無い層の縞・矩形 (fill) は
    // 周期に比例して伸びてしまうので、同じ寸法の矩形に置き換える。
    for (int l = 2; l < o.rcwaLayerList.size(); ++l) {
        if (l == layer) continue;
        bool shaped = false;
        for (const RcwaShape &sh : o.rcwaShapes) shaped = shaped || sh.layer == l;
        RcwaLayer &q = o.rcwaLayerList[l - 1];
        const double fy = q.fill_y;
        if (shaped || (q.fill >= 1.0 && fy >= 1.0)) continue;
        if (!(q.fill > 0.0 && fy > 0.0)) {     // 全面 ε2
            q.eps1 = q.eps2;
            q.eps1i = q.eps2i;
            for (const RcwaPole &e : o.rcwaPoles) if (e.layer == l) return 3;
            continue;
        }
        RcwaShape r;
        r.layer = l;
        r.rect = true;
        r.rx_nm = q.fill * o.metaPeriod_nm;
        r.ry_nm = fy * o.metaPeriod_nm;
        r.cx_nm = 0.5 * r.rx_nm;
        r.cy_nm = 0.5 * r.ry_nm;
        o.rcwaShapes.push_back(r);
    }
    // 他の層の形状
    for (const RcwaShape &sh : o.rcwaShapes) {
        if (sh.layer == layer) continue;
        for (int i = 0; i < n; ++i) {
            RcwaShape q = sh;
            q.cx_nm += i * o.metaPeriod_nm;
            shapes.push_back(q);
        }
    }
    // FMM は Nx の代わりに fmmHarmonics を使うので RCWA へそろえる
    const int nx = o.solver == OpticalSolver::FMM ? o.fmmHarmonics : o.rcwaNx;
    if (o.solver == OpticalSolver::FMM) o.rcwaNy = o.fmmHarmonics;
    o.solver = OpticalSolver::RCWA;
    o.rcwaNx = nx * n;
    o.rcwaPeriodX = n * o.metaPeriod_nm;
    o.rcwaPeriodY = o.metaPeriod_nm;
    o.rcwa2d = true;
    o.rcwaRaster = std::min(1024, o.rcwaRaster * n);
    o.rcwaShapes = shapes;
    return 0;
}

GdsLibrary metaDesignToGds(const MetaDesign &d, int metaShape, double crossW_nm)
{
    GdsLibrary lib;
    lib.name = QStringLiteral("METASURFACE");
    lib.userUnit = 1e-4;           // 1 µm ユーザー単位 / 0.1 nm データベース単位
    lib.dbUnit_m = 1e-10;          // (1 nm では小さな円の輪郭が崩れる)
    GdsStructure st;
    st.name = QStringLiteral("META");
    const int nv = 32;
    const double a = 2.0 * kPi / nv;
    const double grow = std::sqrt(a / std::sin(a));   // 正多角形の面積を円に合わせる
    for (const MetaSite &q : d.sites) {
        GdsPolygon p;
        p.layer = 1;
        auto add = [&](double dx, double dy) {
            p.x_m.push_back((q.x_nm + dx) * 1e-9);
            p.y_m.push_back((q.y_nm + dy) * 1e-9);
        };
        if (metaShape == 2) {
            const double l = 0.5 * q.size_nm, w = 0.5 * crossW_nm;
            const double v[12][2] = { { l, -w }, { l, w }, { w, w }, { w, l }, { -w, l },
                                      { -w, w }, { -l, w }, { -l, -w }, { -w, -w },
                                      { -w, -l }, { w, -l }, { w, -w } };
            for (const auto &e : v) add(e[0], e[1]);
        } else {
            const double r = 0.5 * q.size_nm * grow;
            for (int k = 0; k < nv; ++k) add(r * std::cos(k * a), r * std::sin(k * a));
        }
        p.x_m.push_back(p.x_m.first());
        p.y_m.push_back(p.y_m.first());
        st.polygons.push_back(p);
    }
    lib.structures = { st };
    return lib;
}

} // namespace ofd
