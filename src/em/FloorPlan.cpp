// FloorPlan.cpp — 間取りの中の電波の経路 (詳細は .h)
#include "FloorPlan.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <thread>
#include <utility>

namespace ofd {
namespace em {
namespace floorplan {

namespace {
using cd = std::complex<double>;
const double kPi = 3.14159265358979323846;
const double kC0 = 299792458.0;
const double kEps0 = 8.8541878128e-12;
const double kTiny = 1e-9;

struct Vec { double x, y, z; };
struct CVec { cd x, y, z; };
double dot(const Vec &a, const Vec &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
cd dot(const CVec &a, const Vec &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec &a, const Vec &b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
Vec unit(const Vec &a)
{
    const double n = std::sqrt(dot(a, a));
    return { a.x / n, a.y / n, a.z / n };
}

// 進む向き d に対する「垂直偏波」の電界の向き (d に直交し、鉛直を含む面の中)
Vec verticalPol(const Vec &d)
{
    const Vec e = { -d.z * d.x, -d.z * d.y, 1.0 - d.z * d.z };
    const double n = std::sqrt(dot(e, e));
    if (n < 1e-9) return { 1.0, 0.0, 0.0 };      // 真上・真下は決まらないので x に固定
    return { e.x / n, e.y / n, e.z / n };
}

double toDb(double power) { return power > 1e-30 ? 10.0 * std::log10(power) : -300.0; }
} // namespace

const std::vector<Material> &materials()
{
    static const std::vector<Material> table = {
        { "concrete",     5.24,  0.0, 0.0462, 0.7822, 1.0,   100.0 },
        { "brick",        3.91,  0.0, 0.0238, 0.16,   1.0,   10.0 },
        { "plasterboard", 2.73,  0.0, 0.0085, 0.9395, 1.0,   100.0 },
        { "wood",         1.99,  0.0, 0.0047, 1.0718, 0.001, 100.0 },
        { "glass",        6.31,  0.0, 0.0036, 1.3394, 1.0,   100.0 },
        { "ceiling",      1.48,  0.0, 0.0011, 1.0750, 1.0,   100.0 },
        { "chipboard",    2.58,  0.0, 0.0217, 0.78,   1.0,   100.0 },
        { "plywood",      2.71,  0.0, 0.33,   0.0,    1.0,   40.0 },
        { "marble",       7.074, 0.0, 0.0055, 0.9262, 1.0,   60.0 },
        { "floorboard",   3.66,  0.0, 0.0044, 1.3515, 50.0,  100.0 },
        { "metal",        1.0,   0.0, 1e7,    0.0,    1.0,   100.0 },
    };
    return table;
}

cd permittivity(int material, double freq_hz)
{
    const std::vector<Material> &all = materials();
    if (material < 0 || material >= int(all.size()) || !(freq_hz > 0.0)) return { 1.0, 0.0 };
    const Material &m = all[std::size_t(material)];
    const double f = freq_hz / 1e9;
    return { m.a * std::pow(f, m.b),
             -m.c * std::pow(f, m.d) / (2.0 * kPi * freq_hz * kEps0) };
}

SlabCoefficients slab(cd eta, double cosT, double thickness_m, double freq_hz)
{
    cosT = std::min(1.0, std::max(0.0, cosT));
    const cd root = std::sqrt(eta - (1.0 - cosT * cosT));    // 虚部は負 (減衰する側)
    auto ratio = [](cd a, cd b) { return std::abs(a + b) > 0.0 ? (a - b) / (a + b) : cd(0.0); };
    const cd te = ratio(cosT, root), tm = ratio(eta * cosT, root);
    if (!(thickness_m > 0.0)) return { te, 0.0, tm, 0.0 };
    const cd e = std::exp(cd(0.0, -1.0) * (2.0 * kPi * freq_hz / kC0 * thickness_m) * root);
    auto solve = [&](cd r, cd *t) {
        const cd den = 1.0 - r * r * e * e;
        *t = (1.0 - r * r) * e / den;
        return r * (1.0 - e * e) / den;
    };
    SlabCoefficients s;
    s.rTe = solve(te, &s.tTe);
    s.rTm = solve(tm, &s.tTm);
    return s;
}

double Path::delay_s() const { return length_m / kC0; }

Tracer::Tracer(const Plan &plan, double x, double y, double h, double freq_hz, int maxOrder)
    : m_plan(plan), m_x(x), m_y(y), m_h(h), m_f(freq_hz), m_order(std::max(0, maxOrder))
{
    m_etaFloor = permittivity(plan.floor, freq_hz);
    m_etaCeiling = permittivity(plan.ceiling, freq_hz);
    for (const Wall &w : plan.walls) m_eta.push_back(permittivity(w.material, freq_hz));
    if (plan.wallLossDb >= 0.0) m_order = 0;

    m_images.push_back({ x, y, -1, -1, 0 });
    const std::vector<Wall> &walls = plan.walls;
    for (std::size_t k = 0; k < m_images.size(); ++k) {
        const Image from = m_images[k];
        if (from.order >= m_order) break;                    // 次数の順に並んでいる
        for (int i = 0; i < int(walls.size()); ++i) {
            const Wall &w = walls[std::size_t(i)];
            if (i == from.wall) continue;
            const double dx = w.x2 - w.x1, dy = w.y2 - w.y1, len2 = dx * dx + dy * dy;
            if (!(len2 > 0.0)) continue;
            const double side = ((from.x - w.x1) * dy - (from.y - w.y1) * dx) / len2;
            if (std::fabs(side) * std::sqrt(len2) < kTiny) continue;     // 壁の面の上
            if (from.wall >= 0) {
                // 前の壁を窓とみなしたとき、鏡像から窓越しに見える扇形に入らない壁は省く
                const Wall &p = walls[std::size_t(from.wall)];
                double ax = p.x1 - from.x, ay = p.y1 - from.y;
                double bx = p.x2 - from.x, by = p.y2 - from.y;
                if (ax * by - ay * bx < 0.0) { std::swap(ax, bx); std::swap(ay, by); }
                const double ux = w.x1 - from.x, uy = w.y1 - from.y;
                const double vx = w.x2 - from.x, vy = w.y2 - from.y;
                const double tol = 1e-12 * (ax * ax + ay * ay + bx * bx + by * by + len2);
                if (ax * uy - ay * ux < -tol && ax * vy - ay * vx < -tol) continue;
                if (ux * by - uy * bx < -tol && vx * by - vy * bx < -tol) continue;
                // 窓の手前 (鏡像の側) だけにある壁
                const double px = p.x2 - p.x1, py = p.y2 - p.y1;
                const double s0 = (from.x - p.x1) * py - (from.y - p.y1) * px;
                const double s1 = (w.x1 - p.x1) * py - (w.y1 - p.y1) * px;
                const double s2 = (w.x2 - p.x1) * py - (w.y2 - p.y1) * px;
                if (s0 * s1 >= 0.0 && s0 * s2 >= 0.0) continue;
            }
            m_images.push_back({ from.x - 2.0 * side * dy, from.y + 2.0 * side * dx,
                                 i, int(k), from.order + 1 });
        }
    }
}

// bend は平面図の折れ点 (送信点から順に x, y)、bendWall はその壁。上下の反射は vertical 回で、
// 最初が床 (firstDown) か天井か。経路が成り立てば out に足す
bool Tracer::addPath(const std::vector<double> &bend, const std::vector<int> &bendWall,
                     double rx, double ry, double rz, int vertical, bool firstDown,
                     bool keepPoints, std::vector<Path> &out) const
{
    const double top = m_plan.ceilingHeight_m;
    // 折り返しをほどくと z は一定の割合で変わる。zEnd はほどいた受信点の高さ
    double zEnd = rz;
    {
        bool down = (vertical % 2 != 0) == firstDown;       // 最後の反射が床か
        for (int k = 0; k < vertical; ++k) {
            zEnd = down ? -zEnd : 2.0 * top - zEnd;
            down = !down;
        }
    }
    const double rise = zEnd - m_h;

    struct Event { double t; int kind; int wall; };          // 0 壁の反射 1 壁の透過 2 床 3 天井
    std::vector<Event> events;
    const std::size_t legs = bendWall.size() + 1;
    std::vector<double> px(bend), cum(legs + 1, 0.0);
    px.insert(px.begin(), { m_x, m_y });
    px.push_back(rx);
    px.push_back(ry);
    for (std::size_t k = 0; k < legs; ++k)
        cum[k + 1] = cum[k] + std::hypot(px[2 * k + 2] - px[2 * k], px[2 * k + 3] - px[2 * k + 1]);
    const double flat = cum[legs];
    const double length = std::hypot(flat, rise);
    if (!(length > kTiny)) return false;

    // t の位置での本当の高さ (床と天井の間に折り返す)
    auto heightAt = [&](double t) {
        double z = m_h + rise * t;
        if (vertical > 0 && m_plan.ceiling >= 0 && m_plan.floor >= 0) {
            z = std::fmod(z, 2.0 * top);
            if (z < 0.0) z += 2.0 * top;
            return z > top ? 2.0 * top - z : z;
        }
        if (vertical > 0) return m_plan.floor >= 0 ? std::fabs(z) : std::min(z, 2.0 * top - z);
        return z;
    };
    auto reaches = [&](const Wall &w, double t) {
        return !(w.height_m > 0.0) || heightAt(t) <= w.height_m;
    };
    for (std::size_t k = 0; k < bendWall.size(); ++k) {
        const double t = cum[k + 1] / flat;
        if (!reaches(m_plan.walls[std::size_t(bendWall[k])], t)) return false;
        events.push_back({ t, 0, bendWall[k] });
    }
    if (flat > kTiny) {
        for (std::size_t k = 0; k < legs; ++k) {
            const double ax = px[2 * k], ay = px[2 * k + 1];
            const double ex = px[2 * k + 2] - ax, ey = px[2 * k + 3] - ay;
            const double leg = std::hypot(ex, ey);
            if (!(leg > kTiny)) continue;
            const std::size_t first = events.size();
            for (int i = 0; i < int(m_plan.walls.size()); ++i) {
                if ((k > 0 && i == bendWall[k - 1]) || (k + 1 < legs && i == bendWall[k])) continue;
                const Wall &w = m_plan.walls[std::size_t(i)];
                const double dx = w.x2 - w.x1, dy = w.y2 - w.y1;
                const double den = ex * dy - ey * dx;
                if (std::fabs(den) <= 1e-12 * leg * std::hypot(dx, dy)) continue;     // 平行
                const double s = ((w.x1 - ax) * dy - (w.y1 - ay) * dx) / den;
                const double u = ((w.x1 - ax) * ey - (w.y1 - ay) * ex) / den;
                if (s <= kTiny || s >= 1.0 - kTiny || u < -kTiny || u > 1.0 + kTiny) continue;
                const double t = (cum[k] + s * leg) / flat;
                if (!reaches(w, t)) continue;
                // 壁の継ぎ目を通るとき、端を共有する 2 枚を二重に数えない
                bool joint = false;
                if (u < 1e-6 || u > 1.0 - 1e-6)
                    for (std::size_t q = first; q < events.size(); ++q)
                        joint = joint || std::fabs(events[q].t - t) * flat < 1e-6;
                if (!joint) events.push_back({ t, 1, i });
            }
        }
    }
    bool down = firstDown;
    for (int k = 0; k < vertical; ++k) {
        // ほどいた座標で k 番目に当たる面の高さ
        const double plane = firstDown ? -double(k) * top : double(k + 1) * top;
        const double t = (plane - m_h) / rise;
        if (!(t > kTiny && t < 1.0 - kTiny)) return false;
        events.push_back({ t, down ? 2 : 3, -1 });
        down = !down;
    }
    std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.t < b.t; });

    // 区間ごとの水平の向き
    auto legDir = [&](std::size_t k) {
        const double ex = px[2 * k + 2] - px[2 * k], ey = px[2 * k + 3] - px[2 * k + 1];
        const double n = std::hypot(ex, ey);
        return n > 0.0 ? Vec{ ex / n, ey / n, 0.0 } : Vec{ 1.0, 0.0, 0.0 };
    };
    const double ch = flat / length;
    double sv = rise / length;
    std::size_t leg = 0;
    Vec h = legDir(0);
    Vec d = { h.x * ch, h.y * ch, sv };
    const Vec start = d;
    const Vec e0 = verticalPol(d);
    CVec e = { e0.x, e0.y, e0.z };

    Path path;
    path.length_m = length;
    path.reflections = int(bendWall.size()) + vertical;
    if (keepPoints) path.points = { m_x, m_y, m_h };
    const double k0 = 2.0 * kPi * m_f / kC0;
    double lossDb = 0.0;
    cd phase = 1.0;
    for (const Event &ev : events) {
        Vec n = { 0.0, 0.0, 1.0 };
        if (ev.wall >= 0) {
            const Wall &w = m_plan.walls[std::size_t(ev.wall)];
            n = unit({ w.y2 - w.y1, w.x1 - w.x2, 0.0 });
            if (ev.kind == 1) ++path.walls;
            if (ev.kind == 1 && m_plan.wallLossDb >= 0.0) { lossDb += m_plan.wallLossDb; continue; }
        }
        const double dn = dot(d, n), cosT = std::fabs(dn);
        const cd eta = ev.wall >= 0 ? m_eta[std::size_t(ev.wall)]
                                    : ev.kind == 2 ? m_etaFloor : m_etaCeiling;
        const double thick = ev.wall >= 0 ? m_plan.walls[std::size_t(ev.wall)].thickness_m : 0.0;
        const SlabCoefficients c = slab(eta, cosT, thick, m_f);
        Vec s = cross(d, n);
        const double sn = std::sqrt(dot(s, s));
        s = sn > 1e-9 ? Vec{ s.x / sn, s.y / sn, s.z / sn }
                      : unit(std::fabs(d.z) < 0.9 ? cross(d, { 0, 0, 1 }) : cross(d, { 1, 0, 0 }));
        const Vec pi = cross(d, s);
        const cd es = dot(e, s), ep = dot(e, pi);
        // 壁は中心線で表しているので、厚さの分だけ短くなる自由空間の位相を戻す
        phase *= std::exp(cd(0.0, k0 * thick * cosT));
        if (ev.kind == 1) {
            const cd a = c.tTe * es, b = c.tTm * ep;
            e = { a * s.x + b * pi.x, a * s.y + b * pi.y, a * s.z + b * pi.z };
            continue;
        }
        if (keepPoints) {
            const double at = ev.t * flat - cum[leg];
            path.points.insert(path.points.end(), { px[2 * leg] + h.x * at, px[2 * leg + 1] + h.y * at,
                                                    heightAt(ev.t) });
        }
        if (ev.kind == 0) h = legDir(++leg);
        else sv = -sv;
        d = { h.x * ch, h.y * ch, sv };
        const Vec pr = cross(d, s);
        const cd a = c.rTe * es, b = c.rTm * ep;
        e = { a * s.x + b * pr.x, a * s.y + b * pr.y, a * s.z + b * pr.z };
    }
    if (keepPoints) path.points.insert(path.points.end(), { rx, ry, rz });
    path.gain = phase * dot(e, verticalPol(d)) * (kC0 / m_f) / (4.0 * kPi * length)
              * std::pow(10.0, -lossDb / 20.0) * std::exp(cd(0.0, -std::fmod(k0 * length, 2.0 * kPi)));
    path.departAz = std::atan2(start.y, start.x);
    path.departEl = std::asin(std::min(1.0, std::max(-1.0, start.z)));
    path.arriveAz = std::atan2(-d.y, -d.x);
    path.arriveEl = std::asin(std::min(1.0, std::max(-1.0, -d.z)));
    out.push_back(std::move(path));
    return true;
}

std::vector<Path> Tracer::trace(double x, double y, double h, bool keepPoints) const
{
    std::vector<Path> out;
    std::vector<double> bend;
    std::vector<int> wall;
    const bool hasFloor = m_plan.floor >= 0, hasCeiling = m_plan.ceiling >= 0;
    for (const Image &leaf : m_images) {
        // 受信点から鏡像へ引いた線が、壁の線分の中を順に通るか
        bend.clear();
        wall.clear();
        double qx = x, qy = y;
        bool ok = true;
        for (const Image *im = &leaf; im->wall >= 0; im = &m_images[std::size_t(im->parent)]) {
            const Wall &w = m_plan.walls[std::size_t(im->wall)];
            const double ex = im->x - qx, ey = im->y - qy, dx = w.x2 - w.x1, dy = w.y2 - w.y1;
            const double den = ex * dy - ey * dx;
            if (std::fabs(den) <= 1e-12 * std::hypot(ex, ey) * std::hypot(dx, dy)) { ok = false; break; }
            const double s = ((w.x1 - qx) * dy - (w.y1 - qy) * dx) / den;
            const double u = ((w.x1 - qx) * ey - (w.y1 - qy) * ex) / den;
            if (!(s > kTiny && s < 1.0 - kTiny && u >= 0.0 && u <= 1.0)) { ok = false; break; }
            qx += s * ex;
            qy += s * ey;
            bend.insert(bend.begin(), { qx, qy });
            wall.insert(wall.begin(), im->wall);
        }
        if (!ok) continue;
        addPath(bend, wall, x, y, h, 0, true, keepPoints, out);
        for (int v = 1; v + leaf.order <= m_order; ++v) {
            if (hasFloor && (v == 1 || hasCeiling))
                addPath(bend, wall, x, y, h, v, true, keepPoints, out);
            if (hasCeiling && (v == 1 || hasFloor))
                addPath(bend, wall, x, y, h, v, false, keepPoints, out);
        }
    }
    return out;
}

LinkStats linkStats(const std::vector<Path> &paths)
{
    LinkStats r;
    if (paths.empty()) return r;
    double sum = 0.0, best = 0.0, t1 = 0.0, t2 = 0.0;
    cd total = 0.0, arrive = 0.0, depart = 0.0;
    const double first = paths[0].delay_s();        // 桁落ちを避けるための基準
    for (const Path &p : paths) {
        const double w = std::norm(p.gain), t = p.delay_s() - first;
        sum += w;
        best = std::max(best, w);
        t1 += w * t;
        t2 += w * t * t;
        total += p.gain;
        arrive += w * std::polar(1.0, p.arriveAz);
        depart += w * std::polar(1.0, p.departAz);
    }
    r.paths = int(paths.size());
    if (!(sum > 0.0)) return r;
    r.powerDb = toDb(sum);
    r.coherentDb = toDb(std::norm(total));
    r.kFactorDb = sum - best > 1e-15 * sum ? 10.0 * std::log10(best / (sum - best)) : 300.0;
    r.meanDelay_s = first + t1 / sum;
    r.rmsDelay_s = std::sqrt(std::max(0.0, t2 / sum - t1 * t1 / (sum * sum)));
    auto spread = [&](cd v) {
        const double m = std::min(1.0, std::max(1e-12, std::abs(v) / sum));
        return std::sqrt(-2.0 * std::log(m)) * 180.0 / kPi;
    };
    r.arriveSpread_deg = spread(arrive);
    r.departSpread_deg = spread(depart);
    return r;
}

cd response(const std::vector<Path> &paths, double offset_hz)
{
    cd sum = 0.0;
    for (const Path &p : paths)
        sum += p.gain * std::polar(1.0, -2.0 * kPi * std::fmod(offset_hz * p.delay_s(), 1.0));
    return sum;
}

double mimoCapacity(const std::vector<Path> &paths, double freq_hz, double bandwidth_hz,
                    double snr, int nT, int nR)
{
    if (paths.empty() || nT < 1 || nR < 1 || !(snr > 0.0) || !(bandwidth_hz > 0.0)) return 0.0;
    double sum = 0.0;
    const Path *nearest = &paths[0];            // 相手を正面に見る向き = 最短の経路の向き
    for (const Path &p : paths) {
        sum += std::norm(p.gain);
        if (p.length_m < nearest->length_m) nearest = &p;
    }
    if (!(sum > 0.0)) return 0.0;
    const int kTones = 32;
    double capacity = 0.0;
    for (int q = 0; q < kTones; ++q) {
        const double offset = ((q + 0.5) / kTones - 0.5) * bandwidth_hz;
        const double kd = kPi * (1.0 + offset / freq_hz);       // 半波長間隔
        std::vector<cd> h(std::size_t(nR * nT), cd(0.0));
        for (const Path &p : paths) {
            const cd g = p.gain * std::polar(1.0, -2.0 * kPi * std::fmod(offset * p.delay_s(), 1.0));
            const double ur = std::sin(p.arriveAz - nearest->arriveAz) * std::cos(p.arriveEl);
            const double ut = std::sin(p.departAz - nearest->departAz) * std::cos(p.departEl);
            for (int i = 0; i < nR; ++i)
                for (int j = 0; j < nT; ++j)
                    h[std::size_t(i * nT + j)] += g * std::polar(1.0, kd * (i * ur + j * ut));
        }
        // det(I + (snr/nT)·H Hᴴ / Σ|a|²)
        const double scale = snr / nT / sum;
        std::vector<cd> m(std::size_t(nR * nR), cd(0.0));
        for (int i = 0; i < nR; ++i) {
            for (int j = 0; j < nR; ++j)
                for (int k = 0; k < nT; ++k)
                    m[std::size_t(i * nR + j)] += scale * h[std::size_t(i * nT + k)]
                                                * std::conj(h[std::size_t(j * nT + k)]);
            m[std::size_t(i * nR + i)] += 1.0;
        }
        double logDet = 0.0;                    // エルミート正定値なのでピボット選択は不要
        for (int i = 0; i < nR; ++i) {
            const cd pivot = m[std::size_t(i * nR + i)];
            logDet += std::log2(std::max(1e-300, pivot.real()));
            for (int r = i + 1; r < nR; ++r) {
                const cd f = m[std::size_t(r * nR + i)] / pivot;
                for (int c = i; c < nR; ++c)
                    m[std::size_t(r * nR + c)] -= f * m[std::size_t(i * nR + c)];
            }
        }
        capacity += logDet;
    }
    return bandwidth_hz * capacity / kTones;
}

propagation::PointReception receptionAt(const std::vector<Tracer> &tracers,
                                        const std::vector<propagation::AccessPoint> &aps,
                                        double x_m, double y_m, double hRx_m,
                                        double rxGainDbi, double noiseDbm, bool coherent)
{
    propagation::PointReception r;
    r.bestDbm = -300.0;
    r.sinrDb = -300.0;
    double total = 0.0, best = 0.0;
    for (std::size_t k = 0; k < tracers.size() && k < aps.size(); ++k) {
        const LinkStats s = linkStats(tracers[k].trace(x_m, y_m, hRx_m));
        const double dbm = aps[k].eirpDbm + (coherent ? s.coherentDb : s.powerDb) + rxGainDbi;
        const double p = std::pow(10.0, dbm / 10.0);
        total += p;
        if (r.server < 0 || dbm > r.bestDbm) { r.server = int(k); r.bestDbm = dbm; best = p; }
    }
    if (r.server >= 0 && best > 0.0)
        r.sinrDb = r.bestDbm - 10.0 * std::log10(total - best + std::pow(10.0, noiseDbm / 10.0));
    return r;
}

propagation::MultiCoverage coverage(const Plan &plan,
                                    const std::vector<propagation::AccessPoint> &aps,
                                    double halfSpan_m, int n, double hRx_m,
                                    double freq_hz, double rxGainDbi, double noiseDbm,
                                    double thresholdDbm, const CoverageOptions &opt)
{
    propagation::MultiCoverage g;
    if (aps.empty() || n <= 0 || !(halfSpan_m > 0.0) || !(freq_hz > 0.0)) return g;
    std::vector<Tracer> tracers;
    for (const propagation::AccessPoint &a : aps)
        tracers.emplace_back(plan, a.x_m, a.y_m, a.h_m, freq_hz, opt.order);
    g.n = n;
    g.halfSpan_m = halfSpan_m;
    const std::size_t cells = std::size_t(n) * std::size_t(n);
    g.bestDbm.assign(cells, -300.0);
    g.server.assign(cells, -1);
    g.sinrDb.assign(cells, -300.0);
    std::atomic<int> next{ 0 };
    auto work = [&] {
        for (int iy = next++; iy < n; iy = next++)
            for (int ix = 0; ix < n; ++ix) {
                if (opt.cancel && *opt.cancel) return;
                const propagation::PointReception q = receptionAt(
                    tracers, aps, g.coord(ix), g.coord(iy), hRx_m, rxGainDbi, noiseDbm, opt.coherent);
                const std::size_t at = std::size_t(iy) * std::size_t(n) + std::size_t(ix);
                g.bestDbm[at] = q.bestDbm;
                g.server[at] = q.server;
                g.sinrDb[at] = q.sinrDb;
            }
    };
    int threads = opt.threads > 0 ? opt.threads : int(std::thread::hardware_concurrency());
    threads = std::min(n, std::max(1, std::min(threads, 16)));
    std::vector<std::thread> pool;
    for (int k = 1; k < threads; ++k) pool.emplace_back(work);
    work();
    for (std::thread &t : pool) t.join();
    if (opt.cancel && *opt.cancel) return propagation::MultiCoverage();
    g.minDbm = *std::min_element(g.bestDbm.begin(), g.bestDbm.end());
    g.maxDbm = *std::max_element(g.bestDbm.begin(), g.bestDbm.end());
    g.coveredFraction = double(std::count_if(g.bestDbm.begin(), g.bestDbm.end(),
                                             [&](double v) { return v >= thresholdDbm; })) / double(cells);
    return g;
}

int affordableOrder(const Plan &plan, const std::vector<propagation::AccessPoint> &aps,
                    std::size_t points, int wanted, double budget)
{
    for (int order = 1; order <= wanted; ++order) {
        double work = 0.0;
        for (const propagation::AccessPoint &a : aps)
            work += double(Tracer(plan, a.x_m, a.y_m, a.h_m, 1e9, order).images())
                  * (1.0 + 0.1 * double(plan.walls.size()));
        if (work * double(points) > budget) return order - 1;
    }
    return std::max(0, wanted);
}

std::vector<Wall> wallsFromLines(const std::vector<Segment> &lines, double maxThickness_m,
                                 double defaultThickness_m, int material)
{
    using Span = std::pair<double, double>;
    // 1 本の直線: 向き (ux, uy)、原点からの距離、その上の区間 (重なりとつながりはまとめる)
    struct Line { double ux, uy, off; std::vector<Span> spans; bool paired; };
    const double kGap = 1e-3;                       // 1 mm のずれは同じとみなす
    std::vector<Line> all;
    std::multimap<int, std::size_t> byAngle;
    for (const Segment &s : lines) {
        double ux = s.x2 - s.x1, uy = s.y2 - s.y1;
        const double len = std::hypot(ux, uy);
        if (!(len > kGap)) continue;
        ux /= len;
        uy /= len;
        if (ux < -1e-9 || (std::fabs(ux) <= 1e-9 && uy < 0.0)) { ux = -ux; uy = -uy; }
        const double a = s.x1 * ux + s.y1 * uy, b = s.x2 * ux + s.y2 * uy;
        const Span span(std::min(a, b), std::max(a, b));
        const int bin = int(std::lround(std::atan2(uy, ux) * 1000.0));
        Line *same = nullptr;
        for (int q = bin - 1; q <= bin + 1 && !same; ++q) {
            const auto range = byAngle.equal_range(q);
            for (auto it = range.first; it != range.second && !same; ++it) {
                Line &l = all[it->second];
                // 両端がその直線に乗っているか
                if (std::fabs(s.y1 * l.ux - s.x1 * l.uy - l.off) < kGap
                    && std::fabs(s.y2 * l.ux - s.x2 * l.uy - l.off) < kGap)
                    same = &l;
            }
        }
        if (same) {
            const double c = s.x1 * same->ux + s.y1 * same->uy, d = s.x2 * same->ux + s.y2 * same->uy;
            same->spans.push_back({ std::min(c, d), std::max(c, d) });
            continue;
        }
        byAngle.insert({ bin, all.size() });
        all.push_back({ ux, uy, s.y1 * ux - s.x1 * uy, { span }, false });
    }
    for (Line &l : all) {
        std::sort(l.spans.begin(), l.spans.end());
        std::vector<Span> joined;
        for (const Span &s : l.spans) {
            if (!joined.empty() && s.first <= joined.back().second + kGap)
                joined.back().second = std::max(joined.back().second, s.second);
            else
                joined.push_back(s);
        }
        l.spans = joined;
    }

    std::vector<Wall> walls;
    auto add = [&](const Line &l, double off, const Span &s, double thickness) {
        Wall w;
        w.x1 = l.ux * s.first - l.uy * off;
        w.y1 = l.uy * s.first + l.ux * off;
        w.x2 = l.ux * s.second - l.uy * off;
        w.y2 = l.uy * s.second + l.ux * off;
        w.thickness_m = thickness;
        w.material = material;
        walls.push_back(w);
    };
    // 近い組から順に、向かい合う区間を壁にして消していく
    struct Pair { double gap; std::size_t i, j; };
    std::vector<Pair> pairs;
    for (std::size_t i = 0; i < all.size(); ++i)
        for (std::size_t j = i + 1; j < all.size(); ++j) {
            if (std::fabs(all[i].ux * all[j].uy - all[i].uy * all[j].ux) > 2e-3) continue;
            const double same = all[i].ux * all[j].ux + all[i].uy * all[j].uy > 0.0 ? 1.0 : -1.0;
            const double gap = std::fabs(all[i].off - same * all[j].off);
            if (gap > 5.0 * kGap && gap <= maxThickness_m) pairs.push_back({ gap, i, j });
        }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.gap < b.gap; });
    auto cut = [](std::vector<Span> &spans, const Span &c) {
        std::vector<Span> rest;
        for (const Span &s : spans) {
            if (s.first < c.first) rest.push_back({ s.first, std::min(s.second, c.first) });
            if (s.second > c.second) rest.push_back({ std::max(s.first, c.second), s.second });
        }
        spans = rest;
    };
    for (const Pair &p : pairs) {
        Line &a = all[p.i], &b = all[p.j];
        const double same = a.ux * b.ux + a.uy * b.uy > 0.0 ? 1.0 : -1.0;
        const std::vector<Span> sa = a.spans, sb = b.spans;
        for (const Span &s : sa)
            for (const Span &q : sb) {
                const Span r = same > 0.0 ? q : Span(-q.second, -q.first);
                const Span both(std::max(s.first, r.first), std::min(s.second, r.second));
                if (both.second - both.first < 1.2 * p.gap) continue;      // 壁の端どうし
                add(a, 0.5 * (a.off + same * b.off), both, p.gap);
                cut(a.spans, both);
                cut(b.spans, same > 0.0 ? both : Span(-both.second, -both.first));
                a.paired = b.paired = true;
            }
    }
    // 角: 隣の壁の中心線に届いていない端を延ばす (余りの線を足す前の壁どうしで行う)
    const std::vector<Wall> before = walls;
    for (std::size_t i = 0; i < walls.size(); ++i)
        for (int end = 0; end < 2; ++end) {
            const Wall &w = before[i];
            const double ex = end ? w.x2 : w.x1, ey = end ? w.y2 : w.y1;
            const double dx = w.x2 - w.x1, dy = w.y2 - w.y1, len = std::hypot(dx, dy);
            double best = 1e300;
            for (std::size_t j = 0; j < before.size(); ++j) {
                const Wall &o = before[j];
                const double qx = o.x2 - o.x1, qy = o.y2 - o.y1, ol = std::hypot(qx, qy);
                const double den = dx * qy - dy * qx;
                if (j == i || std::fabs(den) < 0.1 * len * ol) continue;
                const double s = ((o.x1 - ex) * qy - (o.y1 - ey) * qx) / den;     // w に沿った量
                const double u = ((o.x1 - ex) * dy - (o.y1 - ey) * dx) / den;
                const double reach = 0.75 * (w.thickness_m + o.thickness_m);
                const double beyond = std::max({ 0.0, -u, u - 1.0 }) * ol;
                if (std::fabs(s) * len > reach || beyond > reach || std::fabs(s) * len > best) continue;
                best = std::fabs(s) * len;
                (end ? walls[i].x2 : walls[i].x1) = ex + s * dx;
                (end ? walls[i].y2 : walls[i].y1) = ey + s * dy;
            }
        }
    // 残り。まとめた線の端数と、壁の端をふさぐ短い線は壁にしない
    const std::vector<Wall> thick = walls;
    for (const Line &l : all)
        for (const Span &s : l.spans) {
            const double len = s.second - s.first;
            if (len <= kGap || (l.paired && len <= maxThickness_m)) continue;
            bool cap = false;
            if (len <= maxThickness_m)
                for (const Wall &w : thick)
                    for (int end = 0; end < 2 && !cap; ++end) {
                        const double mid = 0.5 * (s.first + s.second);
                        const double mx = l.ux * mid - l.uy * l.off, my = l.uy * mid + l.ux * l.off;
                        cap = std::hypot(mx - (end ? w.x2 : w.x1), my - (end ? w.y2 : w.y1)) < 0.6 * w.thickness_m;
                    }
            if (!cap) add(l, l.off, s, defaultThickness_m);
        }
    return walls;
}

} // namespace floorplan
} // namespace em
} // namespace ofd
