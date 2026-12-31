// MeasuredHead.cpp — 測定した HRIR の補間
#include "MeasuredHead.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <utility>

#include "SphericalHead.h"

namespace ofd {
namespace acoustics {

namespace {
const double kPi = 3.14159265358979323846;
const int kPhases = 8;                     // 小数の遅延の刻み (間は直線でつなぐ。48 kHz の 16 kHz で −0.08 dB 以内)
const int kAz = 120, kEl = 60;             // 3° の升

int cellOf(const double d[3])
{
    const double az = std::atan2(d[1], d[0]) / (2.0 * kPi) + 0.5, el = std::asin(std::min(std::max(d[2], -1.0), 1.0)) / kPi + 0.5;
    return std::min(std::max(int(el * kEl), 0), kEl - 1) * kAz + std::min(std::max(int(az * kAz), 0), kAz - 1);
}

struct Face { int s[3]; double n[3], h; };         // 外向きの法線と、原点からの距離

// 球面上の点の凸包 (点を 1 つずつ足す)。同じ高さの 4 点などは 1 つの平面に乗るので、
// 長さを 10 万分の 1 ほど変えて、割り方を 1 通りに決める
std::vector<Face> hull(const std::vector<double> &dir)
{
    const int n = int(dir.size() / 3);
    std::vector<double> p(dir);
    unsigned seed = 1;
    for (int i = 0; i < n; ++i) {
        seed = seed * 1103515245u + 12345u;
        const double r = 1.0 + 1e-5 * double((seed >> 8) & 0xffffu) / 65536.0;
        for (int k = 0; k < 3; ++k) p[std::size_t(3 * i + k)] *= r;
    }
    const auto at = [&p](int i) { return &p[std::size_t(3 * i)]; };
    const auto face = [&](int a, int b, int c) {
        Face f = { { a, b, c }, { 0, 0, 0 }, 0 };
        double u[3], v[3];
        for (int k = 0; k < 3; ++k) { u[k] = at(b)[k] - at(a)[k]; v[k] = at(c)[k] - at(a)[k]; }
        f.n[0] = u[1] * v[2] - u[2] * v[1];
        f.n[1] = u[2] * v[0] - u[0] * v[2];
        f.n[2] = u[0] * v[1] - u[1] * v[0];
        const double len = std::sqrt(f.n[0] * f.n[0] + f.n[1] * f.n[1] + f.n[2] * f.n[2]);
        for (int k = 0; k < 3; ++k) { f.n[k] /= std::max(len, 1e-300); f.h += f.n[k] * at(a)[k]; }
        return f;
    };
    const auto above = [&](const Face &f, int i) { return f.n[0] * at(i)[0] + f.n[1] * at(i)[1] + f.n[2] * at(i)[2] - f.h; };
    // 最初の四面体。離れた 4 点を選ぶ
    int first[4] = { 0, 1, 2, 3 };
    double best = -1.0;
    for (int i = 1; i < n; ++i) {
        const double d = std::pow(at(i)[0] - at(0)[0], 2) + std::pow(at(i)[1] - at(0)[1], 2) + std::pow(at(i)[2] - at(0)[2], 2);
        if (d > best) { best = d; first[1] = i; }
    }
    best = -1.0;
    for (int i = 1; i < n; ++i) {
        if (i == first[1]) continue;
        double u[3], v[3];
        for (int k = 0; k < 3; ++k) { u[k] = at(first[1])[k] - at(0)[k]; v[k] = at(i)[k] - at(0)[k]; }
        const double d = std::pow(u[1] * v[2] - u[2] * v[1], 2) + std::pow(u[2] * v[0] - u[0] * v[2], 2) + std::pow(u[0] * v[1] - u[1] * v[0], 2);
        if (d > best) { best = d; first[2] = i; }
    }
    const Face base = face(first[0], first[1], first[2]);
    best = -1.0;
    for (int i = 1; i < n; ++i)
        if (i != first[1] && i != first[2] && std::fabs(above(base, i)) > best) { best = std::fabs(above(base, i)); first[3] = i; }
    if (!(best > 1e-9)) return {};
    if (above(base, first[3]) > 0.0) std::swap(first[1], first[2]);
    std::vector<Face> all = { face(first[0], first[1], first[2]), face(first[0], first[3], first[1]), face(first[1], first[3], first[2]),
                              face(first[2], first[3], first[0]) };
    std::vector<Face> keep;
    std::vector<std::pair<int, int>> edge;
    for (int i = 0; i < n; ++i) {
        if (i == first[0] || i == first[1] || i == first[2] || i == first[3]) continue;
        keep.clear();
        edge.clear();
        for (const Face &f : all) {
            if (above(f, i) <= 1e-13) { keep.push_back(f); continue; }
            for (int k = 0; k < 3; ++k) edge.push_back({ f.s[k], f.s[(k + 1) % 3] });
        }
        // 見える面どうしが共有しない辺が、見える範囲の縁
        for (const std::pair<int, int> &e : edge)
            if (std::find(edge.begin(), edge.end(), std::make_pair(e.second, e.first)) == edge.end()) keep.push_back(face(e.first, e.second, i));
        all.swap(keep);
    }
    return all;
}

double besselI0(double x)
{
    double s = 1.0, t = 1.0;
    for (int k = 1; k < 60 && t > 1e-17 * s; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; }
    return s;
}
} // namespace

AcousticResult<std::shared_ptr<const MeasuredHead>> MeasuredHead::build(const HeadImpulses &in, double fs, const std::vector<HeadImpulses> &nearer)
{
    typedef AcousticResult<std::shared_ptr<const MeasuredHead>> R;
    AcousticResult<std::shared_ptr<MeasuredHead>> far = make(in, fs, 0);
    if (!far.success()) return R::error(far.errorCode(), far.message());
    MeasuredHead &h = *far.value();
    std::size_t room = 200000000u - std::min<std::size_t>(h.m_kernel.size(), 200000000u);
    for (const HeadImpulses &q : nearer) {
        // 頭の表面に近すぎるもの、最も遠い測定より遠いものは使わない
        if (!(q.distance_m > 1.05 * SphericalHead().radius) || (h.m_distance > 0.0 && q.distance_m >= h.m_distance)) continue;
        if (q.direction.size() / 3 * 2 * std::size_t(kPhases + 1) * std::size_t(h.m_taps) > room) continue;
        AcousticResult<std::shared_ptr<MeasuredHead>> one = make(q, fs, h.m_taps);
        if (!one.success() || !one.value()->settle(h)) continue;
        room -= one.value()->m_kernel.size();
        h.m_earliest = std::min(h.m_earliest, one.value()->m_earliest);
        h.m_rings.push_back(one.value());
    }
    std::sort(h.m_rings.begin(), h.m_rings.end(), [](const std::shared_ptr<const MeasuredHead> &a, const std::shared_ptr<const MeasuredHead> &b) {
        return a->m_distance < b->m_distance;
    });
    return R::ok(std::shared_ptr<const MeasuredHead>(far.value()));
}

bool MeasuredHead::settle(const MeasuredHead &far)
{
    const SphericalHead ball;
    double ear[2][3], late = 0.0, want = 0.0, have = 0.0;
    ball.earDirection(0, ear[0]);
    ball.earDirection(1, ear[1]);
    const auto power = [](const MeasuredHead &h, const Blend &b, int e, double hz) {
        const std::complex<double> step = std::polar(1.0, -2.0 * kPi * hz / h.m_fs);
        std::complex<double> turn = 1.0, sum = 0.0;
        for (int i = 0; i < h.m_taps; ++i) {
            double v = 0.0;
            for (int k = 0; k < 3; ++k)
                if (b.weight[k] != 0.0) v += b.weight[k] * h.m_kernel[(2 * std::size_t(b.at[k]) + std::size_t(e)) * std::size_t(kPhases + 1) * std::size_t(h.m_taps) + std::size_t(i)];
            sum += v * turn;
            turn *= step;
        }
        return std::norm(sum);
    };
    // 測った向きのうち 200 ほどで比べる。遠い測定に無い向きは除く
    const std::size_t n = directions(), skip = std::max<std::size_t>(n / 200, 1);
    int count = 0;
    for (std::size_t i = 0; i < n; i += skip) {
        const double *d = &m_dir[3 * i];
        const Blend a = far.blend(d), b = blend(d);
        if (far.trust(d, a) < 0.5) continue;
        for (int e = 0; e < 2; ++e) {
            const double mu = std::min(std::max(d[0] * ear[e][0] + d[1] * ear[e][1] + d[2] * ear[e][2], -1.0), 1.0);
            const bool plane = !(far.m_distance > ball.radius);
            late += arrival(b, e) - ball.arrival(mu, m_distance)
                - (far.arrival(a, e) - (plane ? ball.arrival(mu) : ball.arrival(mu, far.m_distance)));
            ++count;
            for (int k = 0; k <= 4; ++k) {
                const double hz = 500.0 * std::pow(2.0, 0.5 * k);
                const double there = std::norm(plane ? ball.response(hz, mu) : ball.response(hz, mu, far.m_distance));
                want += power(far, a, e, hz) * std::norm(ball.response(hz, mu, m_distance)) / std::max(there, 0.0025);
                have += power(*this, b, e, hz);
            }
        }
    }
    if (count == 0 || !(have > 0.0) || !(want > 0.0)) return false;
    const float gain = float(std::sqrt(want / have));
    for (float &v : m_kernel) v *= gain;
    m_earliest = 1e300;
    for (double &t : m_arrival) { t -= late / count; m_earliest = std::min(m_earliest, t); }
    return true;
}

double MeasuredHead::trust(const double u[3], const Blend &b) const
{
    double c = -1.0;
    for (int k = 0; k < 3; ++k) {
        const double *d = &m_dir[3 * std::size_t(b.at[k])];
        if (b.weight[k] > 0.0) c = std::max(c, u[0] * d[0] + u[1] * d[1] + u[2] * d[2]);
    }
    const double away = std::acos(std::min(std::max(c, -1.0), 1.0));
    return std::min(std::max(2.0 - away / std::max(m_spacing, 10.0 * kPi / 180.0), 0.0), 1.0);
}

MeasuredHead::Mix MeasuredHead::mix(const double u[3], double r, double limit) const
{
    Mix m;
    m.count = 1;
    m.part[0].head = this;
    m.part[0].at = blend(u);
    m.part[0].weight = 1.0;
    const double end = m_distance > 0.0 ? std::min(m_distance, limit) : limit;
    if (!(r < end)) return m;
    // r をはさむ 2 つ。最も遠い測定は end の所にあるものとして、距離の対数でつなぐ
    const MeasuredHead *low = nullptr, *high = nullptr;
    for (const std::shared_ptr<const MeasuredHead> &h : m_rings) {
        if (h->m_distance >= end) break;
        if (h->m_distance <= r) low = h.get();
        else { high = h.get(); break; }
    }
    const double top = high ? high->m_distance : end;
    const double w = low ? std::log(r / low->m_distance) / std::log(top / low->m_distance) : 1.0;
    const auto add = [&](const MeasuredHead *h, double weight) {
        if (!h || !(weight > 0.0)) return;
        const Blend b = h->blend(u);
        weight *= h->trust(u, b);
        if (!(weight > 0.0)) return;
        m.part[0].weight -= weight;
        m.part[m.count].head = h;
        m.part[m.count].at = b;
        m.part[m.count++].weight = weight;
    };
    add(low, 1.0 - w);
    add(high, w);
    m.part[0].weight = std::max(m.part[0].weight, 0.0);
    if (m.part[0].weight < 1e-12 && m.count > 1) m.part[0] = m.part[--m.count];
    return m;
}

AcousticResult<std::shared_ptr<MeasuredHead>> MeasuredHead::make(const HeadImpulses &in, double fs, int length)
{
    typedef AcousticResult<std::shared_ptr<MeasuredHead>> R;
    const auto bad = [](const char *why) { return R::error(AcousticErrorCode::InvalidArgument, why); };
    const std::size_t count = in.direction.size() / 3, taps = in.taps;
    if (count < 4 || in.direction.size() != 3 * count || taps < 16 || in.impulse.size() != 2 * count * taps
        || !(in.delaySamples.empty() || in.delaySamples.size() == 2 * count) || !(in.sampleRateHz >= 8000.0)
        || !(in.sampleRateHz <= 400000.0) || !(fs >= 8000.0) || !(fs <= 400000.0))
        return bad("measured head: bad sizes");
    std::shared_ptr<MeasuredHead> h(new MeasuredHead);
    h->m_fs = fs;
    h->m_distance = in.distance_m > 0.0 && std::isfinite(in.distance_m) ? in.distance_m : 0.0;

    // 同じ向き (天頂を方位ごとに測ったものなど) は最初の 1 つだけ使う
    std::vector<std::size_t> from;
    for (std::size_t m = 0; m < count; ++m) {
        const double *d = &in.direction[3 * m], len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (!(len > 1e-9) || !std::isfinite(len)) return bad("measured head: bad direction");
        const double u[3] = { d[0] / len, d[1] / len, d[2] / len };
        bool known = false;
        for (std::size_t i = 0; i < h->m_dir.size() && !known; i += 3)
            known = u[0] * h->m_dir[i] + u[1] * h->m_dir[i + 1] + u[2] * h->m_dir[i + 2] > 1.0 - 1e-10;
        if (known) continue;
        h->m_dir.insert(h->m_dir.end(), u, u + 3);
        from.push_back(m);
    }
    const std::size_t n = from.size();
    if (n < 4) return bad("measured head: too few directions");

    // 窓つき sinc の表 (16 山ぶん、1 サンプルを 512 等分)
    const int fine = 512, half = 16;
    std::vector<double> table(std::size_t(half * fine + 2), 0.0);
    const double beta = 7.0, i0 = besselI0(beta);
    for (int i = 0; i < half * fine; ++i) {
        const double x = double(i) / fine, u = x / half;
        table[std::size_t(i)] = besselI0(beta * std::sqrt(1.0 - u * u)) / i0 * (i ? std::sin(kPi * x) / (kPi * x) : 1.0);
    }
    // 波面の着く時刻 [測定のサンプル]
    std::vector<double> onset(2 * n);
    const double wide = std::max(30e-6 * in.sampleRateHz, 0.8);
    double mean = 0.0, first = 1e300;
    for (std::size_t i = 0; i < 2 * n; ++i) {
        const float *x = &in.impulse[(2 * from[i / 2] + i % 2) * taps];
        double top = 0.0;
        for (std::size_t k = 0; k < taps; ++k) {
            if (!std::isfinite(x[k])) return bad("measured head: not finite");
            top = std::max(top, double(std::fabs(x[k])));
        }
        if (!(top > 0.0)) return bad("measured head: silent response");
        // 前鳴りの出ない釣鐘型の重み (標準偏差 30 µs) でならした波形の、標本の間も見る。
        // 標本のままや sinc で内挿した波形だと、前鳴りで隣の向きと 1 標本ほど食い違う
        const auto smooth = [&](double at) {
            double sum = 0.0;
            for (int s = std::max(0, int(std::ceil(at - 5.0 * wide))); s <= std::min(int(taps) - 1, int(std::floor(at + 5.0 * wide))); ++s)
                sum += x[s] * std::exp(-0.5 * (at - s) * (at - s) / (wide * wide));
            return std::fabs(sum);
        };
        double peak = 0.0;
        for (std::size_t k = 0; k < taps; ++k) peak = std::max(peak, smooth(double(k)));
        double at = -5.0 * wide;
        while (at < double(taps) && smooth(at + 1.0) < 0.1 * peak) at += 1.0;
        double lo = at, hi = at + 1.0;
        for (int k = 0; k < 20; ++k) (smooth(0.5 * (lo + hi)) < 0.1 * peak ? lo : hi) = 0.5 * (lo + hi);
        onset[i] = hi + wide * std::sqrt(2.0 * std::log(10.0));        // 1 点だけのパルスなら、ちょうどその点になる
        mean += onset[i] / double(2 * n);
        first = std::min(first, onset[i]);
    }
    // 測定ごとの遅延は、FIR の中の時刻に足す
    double meanDelay = 0.0;
    if (!in.delaySamples.empty())
        for (std::size_t i = 0; i < 2 * n; ++i) meanDelay += in.delaySamples[2 * from[i / 2] + i % 2] / double(2 * n);
    h->m_arrival.resize(2 * n);
    h->m_earliest = 1e300;
    for (std::size_t i = 0; i < 2 * n; ++i) {
        const double late = in.delaySamples.empty() ? 0.0 : in.delaySamples[2 * from[i / 2] + i % 2] - meanDelay;
        h->m_arrival[i] = (onset[i] - mean + late) / in.sampleRateHz;
        if (!std::isfinite(h->m_arrival[i]) || std::fabs(h->m_arrival[i]) > 0.01) return bad("measured head: arrival times");
        h->m_earliest = std::min(h->m_earliest, h->m_arrival[i]);
    }

    // 時刻をそろえた FIR。波面の 1 ms 前から、長くても 11 ms 後まで
    const double ratio = in.sampleRateHz / fs, cut = std::min(1.0, 1.0 / ratio);
    h->m_pre = int(std::ceil(0.001 * fs));
    const double tail = std::min((double(taps) - first) / in.sampleRateHz, 0.011);
    h->m_taps = length > 0 ? length : h->m_pre + int(std::ceil(tail * fs)) + 17;
    const std::size_t width = std::size_t(h->m_taps), size = 2 * n * std::size_t(kPhases + 1) * width;
    if (size > 200000000u) return bad("measured head: too large");
    h->m_kernel.assign(size, 0.0f);
    const double reach = half / cut;
    std::vector<double> power(n, 0.0);
    for (std::size_t i = 0; i < 2 * n; ++i) {
        const float *x = &in.impulse[(2 * from[i / 2] + i % 2) * taps];
        for (int p = 0; p <= kPhases; ++p) {
            float *out = &h->m_kernel[(i * std::size_t(kPhases + 1) + std::size_t(p)) * width];
            for (int k = 0; k < h->m_taps; ++k) {
                const double at = onset[i] + (k - h->m_pre - double(p) / kPhases) * ratio;
                const int lo = std::max(0, int(std::ceil(at - reach))), hi = std::min(int(taps) - 1, int(std::floor(at + reach)));
                double sum = 0.0;
                for (int s = lo; s <= hi; ++s) {
                    const double u = std::fabs(at - s) * cut * fine;
                    const std::size_t q = std::min(std::size_t(u), table.size() - 2);
                    sum += x[s] * (table[q] + (u - double(q)) * (table[q + 1] - table[q]));
                }
                // 切り口をなめらかにする (前は 1/4 ms、後ろは 1/8)
                const int head = h->m_pre / 4, end = h->m_taps / 8, left = h->m_taps - 1 - k;
                const double fade = (k < head ? 0.5 - 0.5 * std::cos(kPi * (k + 0.5) / head) : 1.0)
                    * (left < end ? 0.5 - 0.5 * std::cos(kPi * (left + 0.5) / end) : 1.0);
                out[k] = float(sum * fade);
            }
        }
        // 500 Hz〜2 kHz の強さ
        const float *k0 = &h->m_kernel[i * std::size_t(kPhases + 1) * width];
        for (int b = 0; b <= 12; ++b) {
            const std::complex<double> step = std::polar(1.0, -2.0 * kPi * 500.0 * std::pow(2.0, b / 6.0) / fs);
            std::complex<double> turn = 1.0, sum = 0.0;
            for (std::size_t k = 0; k < width; ++k) { sum += double(k0[k]) * turn; turn *= step; }
            power[i / 2] += std::norm(sum) / 26.0;
        }
    }

    // 三角形の網。原点が外にある面 (半球だけの測定の、測っていない側) は det が正にならず、使われない
    for (const Face &f : hull(h->m_dir)) {
        const double *a = &h->m_dir[3 * std::size_t(f.s[0])], *b = &h->m_dir[3 * std::size_t(f.s[1])], *c = &h->m_dir[3 * std::size_t(f.s[2])];
        Tri t = { { f.s[0], f.s[1], f.s[2] },
                  { b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0],
                    c[1] * a[2] - c[2] * a[1], c[2] * a[0] - c[0] * a[2], c[0] * a[1] - c[1] * a[0],
                    a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] } };
        const double det = a[0] * t.inverse[0] + a[1] * t.inverse[1] + a[2] * t.inverse[2];
        if (!(det > 1e-9)) continue;
        for (double &v : t.inverse) v /= det;
        h->m_tri.push_back(t);
    }
    h->m_around.resize(std::size_t(kAz * kEl));
    // 升ごとの候補。升の中のどの向きでも、近い 3 点は (中心から 3 番目までの角度 + 升の半径の 2 倍) の中にある
    const double radius = 0.5 * std::sqrt(2.0) * 3.0 * kPi / 180.0 * 1.01;
    h->m_near.resize(std::size_t(kAz * kEl));
    double total = 0.0, area = 0.0, gap = 0.0;
    std::vector<double> angle(n), sorted(n);
    for (int e = 0; e < kEl; ++e) for (int a = 0; a < kAz; ++a) {
        const double el = ((e + 0.5) / kEl - 0.5) * kPi, az = ((a + 0.5) / kAz - 0.5) * 2.0 * kPi;
        const double c[3] = { std::cos(el) * std::cos(az), std::cos(el) * std::sin(az), std::sin(el) };
        std::size_t best = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const double *d = &h->m_dir[3 * i];
            angle[i] = std::acos(std::min(std::max(c[0] * d[0] + c[1] * d[1] + c[2] * d[2], -1.0), 1.0));
            if (angle[i] < angle[best]) best = i;
        }
        sorted = angle;
        std::nth_element(sorted.begin(), sorted.begin() + 2, sorted.end());
        for (std::size_t i = 0; i < n; ++i)
            if (angle[i] <= sorted[2] + 2.0 * radius) h->m_near[std::size_t(e * kAz + a)].push_back(int(i));
        for (std::size_t i = 0; i < h->m_tri.size(); ++i) {
            // 辺の面より升の半径を超えて外にあれば、升のどこも三角形に入らない
            bool touches = true;
            for (int s = 0; s < 3 && touches; ++s) {
                const double *w = &h->m_tri[i].inverse[3 * s];
                touches = c[0] * w[0] + c[1] * w[1] + c[2] * w[2] >= -std::sin(radius) * std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            }
            if (touches) h->m_around[std::size_t(e * kAz + a)].push_back(int(i));
        }
        total += std::cos(el) * power[best];
        area += std::cos(el);
        gap = std::max(gap, angle[best]);
    }
    h->m_gap = gap * 180.0 / kPi;

    // 大きさを剛な球にそろえる
    const SphericalHead ball;
    double want = 0.0;
    for (int b = 0; b <= 12; ++b)
        for (int k = 0; k < 64; ++k) want += std::norm(ball.response(500.0 * std::pow(2.0, b / 6.0), (k + 0.5) / 32.0 - 1.0)) / (13.0 * 64.0);
    if (!(total > 0.0)) return bad("measured head: silent response");
    const float gain = float(std::sqrt(want * area / total));
    for (float &v : h->m_kernel) v *= gain;
    // 隣の測った向きまでの角度の中央値 (200 ほどの向きで見る)
    std::vector<double> next;
    for (std::size_t i = 0; i < n; i += std::max<std::size_t>(n / 200, 1)) {
        double c = -1.0;
        const double *a = &h->m_dir[3 * i];
        for (std::size_t k = 0; k < n; ++k) {
            const double *b = &h->m_dir[3 * k];
            if (k != i) c = std::max(c, a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
        }
        next.push_back(std::acos(std::min(c, 1.0)));
    }
    std::nth_element(next.begin(), next.begin() + std::ptrdiff_t(next.size() / 2), next.end());
    h->m_spacing = next[next.size() / 2];
    return R::ok(h);
}

MeasuredHead::Blend MeasuredHead::blend(const double u[3]) const
{
    Blend b = { { 0, 0, 0 }, { 1.0, 0.0, 0.0 } };
    const std::size_t cell = std::size_t(cellOf(u));
    double inside = -1e-9;
    int which = -1;
    double g[3] = { 0, 0, 0 };
    for (int i : m_around[cell]) {
        const double *m = m_tri[std::size_t(i)].inverse;
        const double a = m[0] * u[0] + m[1] * u[1] + m[2] * u[2], c = m[3] * u[0] + m[4] * u[1] + m[5] * u[2], e = m[6] * u[0] + m[7] * u[1] + m[8] * u[2];
        const double low = std::min(a, std::min(c, e));
        if (low < inside) continue;
        inside = low;
        which = i;
        g[0] = std::max(a, 0.0);
        g[1] = std::max(c, 0.0);
        g[2] = std::max(e, 0.0);
        if (low > 0.0) break;
    }
    if (which >= 0) {
        for (int k = 0; k < 3; ++k) {
            b.at[k] = m_tri[std::size_t(which)].s[k];
            b.weight[k] = g[k] / (g[0] + g[1] + g[2]);
        }
        return b;
    }
    // 囲む三角形が無い。近い 3 点で
    double d2[3] = { 1e300, 1e300, 1e300 };
    for (int i : m_near[cell]) {
        const double *d = &m_dir[3 * std::size_t(i)];
        const double q = (u[0] - d[0]) * (u[0] - d[0]) + (u[1] - d[1]) * (u[1] - d[1]) + (u[2] - d[2]) * (u[2] - d[2]);
        int at = 3;
        while (at > 0 && q < d2[at - 1]) --at;
        for (int k = 2; k > at; --k) { d2[k] = d2[k - 1]; b.at[k] = b.at[k - 1]; }
        if (at < 3) { d2[at] = q; b.at[at] = i; }
    }
    const double *p = &m_dir[3 * std::size_t(b.at[0])], *q = &m_dir[3 * std::size_t(b.at[1])], *r = &m_dir[3 * std::size_t(b.at[2])];
    const auto det = [](const double *x, const double *y, const double *z) {
        return x[0] * (y[1] * z[2] - y[2] * z[1]) - x[1] * (y[0] * z[2] - y[2] * z[0]) + x[2] * (y[0] * z[1] - y[1] * z[0]);
    };
    const double all = det(p, q, r);
    double w[3];
    if (std::fabs(all) > 1e-3 * std::sqrt(d2[2]) * d2[2]) {          // 3 点が 1 つの大円に並んでいない
        w[0] = std::max(det(u, q, r) / all, 0.0);
        w[1] = std::max(det(p, u, r) / all, 0.0);
        w[2] = std::max(det(p, q, u) / all, 0.0);
    } else {
        for (int k = 0; k < 3; ++k) w[k] = 1.0 / (d2[k] + 1e-12);
    }
    const double sum = w[0] + w[1] + w[2];
    if (sum > 0.0) for (int k = 0; k < 3; ++k) b.weight[k] = w[k] / sum;
    return b;
}

double MeasuredHead::arrival(const Blend &b, int ear) const
{
    double t = 0.0;
    for (int k = 0; k < 3; ++k) t += b.weight[k] * m_arrival[2 * std::size_t(b.at[k]) + std::size_t(ear)];
    return t;
}

void MeasuredHead::kernel(const Blend &b, int ear, double phase, double *out) const
{
    const double x = phase * kPhases;
    const int p = std::min(std::max(int(x), 0), kPhases - 1);
    const double u = x - p;
    std::fill(out, out + m_taps, 0.0);
    for (int k = 0; k < 3; ++k) {
        if (b.weight[k] == 0.0) continue;
        const float *a = &m_kernel[((2 * std::size_t(b.at[k]) + std::size_t(ear)) * std::size_t(kPhases + 1) + std::size_t(p)) * std::size_t(m_taps)];
        const float *c = a + m_taps;
        const float w0 = float(b.weight[k] * (1.0 - u)), w1 = float(b.weight[k] * u);
        for (int i = 0; i < m_taps; ++i) out[i] += w0 * a[i] + w1 * c[i];
    }
}

} // namespace acoustics
} // namespace ofd
