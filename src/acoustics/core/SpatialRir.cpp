// SpatialRir.cpp — 鏡像法の経路から多チャネルの RIR を作る
#include "SpatialRir.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>
#include <mutex>

#include "BandFilter.h"
#include "Fft.h"

namespace ofd {
namespace acoustics {

namespace {

const double kPi = 3.14159265358979323846;
const double kDeg = kPi / 180.0;
const int kPhases = 32;            // 小数の遅延の表の刻み (間は直線でつなぐ)
const double kDiffuseRate = 20000.0;   // 散乱した音の本数の上限 [1/s]
typedef std::complex<double> C;

// 決まった乱数列 (xorshift32)。0 より大きく 1 以下
struct Scatter {
    std::uint32_t s = 0x9E3779B9u;
    double next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (double(s) + 1.0) / 4294967296.0;
    }
};

int channelCount(SpatialFormat f)
{
    switch (f) {
    case SpatialFormat::Mono: return 1;
    case SpatialFormat::Binaural: return 2;
    case SpatialFormat::Ambisonics1: return 4;
    case SpatialFormat::Ambisonics2: return 9;
    case SpatialFormat::Ambisonics3: return 16;
    case SpatialFormat::Surround51: return 6;
    case SpatialFormat::Surround222: return 24;
    }
    return 1;
}

int ambisonicOrder(SpatialFormat f)
{
    return f == SpatialFormat::Ambisonics1 ? 1 : f == SpatialFormat::Ambisonics2 ? 2
         : f == SpatialFormat::Ambisonics3 ? 3 : 0;
}

double besselI0(double x)
{
    double s = 1.0, t = 1.0;
    for (int k = 1; k < 60 && t > 1e-17 * s; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; }
    return s;
}

// 遅延 (pre + k/kPhases) サンプルの FIR を、向き a ごとに並べた表。
// 向き 1 つ・位相 kPhases + 1 個 (最後は 1 サンプル遅れ)
struct KernelTable {
    int taps = 0, pre = 0, angles = 0;
    std::vector<double> v;
    const double *at(int a, int phase) const
    {
        return &v[(std::size_t(a) * std::size_t(kPhases + 1) + std::size_t(phase)) * std::size_t(taps)];
    }
    double *at(int a, int phase)
    {
        return &v[(std::size_t(a) * std::size_t(kPhases + 1) + std::size_t(phase)) * std::size_t(taps)];
    }
};

KernelTable sincTable()
{
    KernelTable t;
    t.taps = 32;
    t.pre = 15;
    t.angles = 1;
    t.v.resize(std::size_t(kPhases + 1) * std::size_t(t.taps));
    const double beta = 7.0, i0 = besselI0(beta), half = 16.0;
    for (int p = 0; p <= kPhases; ++p) {
        double *k = t.at(0, p);
        for (int i = 0; i < t.taps; ++i) {
            const double x = i - t.pre - double(p) / kPhases;
            const double u = x / half;
            const double w = std::fabs(u) < 1.0 ? besselI0(beta * std::sqrt(1.0 - u * u)) / i0 : 0.0;
            k[i] = w * (std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x));
        }
    }
    return t;
}

// 剛な球の耳の応答。向きは 1° ごと、波面の到着 (SphericalHead::arrival) を引いた残り
KernelTable headTable(const SphericalHead &h, double fs)
{
    KernelTable t;
    const double scale = fs / 48000.0;
    t.pre = int(std::ceil(20 * scale));
    t.taps = int(std::ceil(128 * scale));
    t.angles = 181;
    t.v.resize(std::size_t(t.angles) * std::size_t(kPhases + 1) * std::size_t(t.taps));
    const std::size_t n = nextPowerOfTwo(std::size_t(4 * t.taps));
    std::vector<C> base(n / 2 + 1), x(n);
    for (int a = 0; a < t.angles; ++a) {
        const double mu = std::cos(a * kDeg), at = h.arrival(mu);
        for (std::size_t i = 0; i <= n / 2; ++i) {
            const double f = double(i) * fs / double(n);
            const double edge = f / (0.5 * fs);
            const double taper = edge < 0.9 ? 1.0 : 0.5 * (1.0 + std::cos(kPi * std::min((edge - 0.9) / 0.1, 1.0)));
            base[i] = h.response(f, mu) * std::polar(taper, 2.0 * kPi * f * at);
        }
        for (int p = 0; p <= kPhases; ++p) {
            for (std::size_t i = 0; i <= n / 2; ++i) {
                const C v = base[i] * std::polar(1.0, -2.0 * kPi * double(i) / double(n) * (t.pre + double(p) / kPhases));
                x[i] = v;
                if (i > 0 && i < n / 2) x[n - i] = std::conj(v);
            }
            x[n / 2] = x[n / 2].real();
            fftInverse(x);
            double *k = t.at(a, p);
            for (int i = 0; i < t.taps; ++i) {
                // 後ろの端だけ、切り口をなめらかにする
                const int left = t.taps - 1 - i, fade = t.taps / 8;
                k[i] = x[std::size_t(i)].real() * (left < fade ? 0.5 - 0.5 * std::cos(kPi * (left + 0.5) / fade) : 1.0);
            }
        }
    }
    return t;
}

// 球を distance (0 = 不明、遠いとみなす) の音源で測ったときの、波面の着く時刻
double measuredSphereArrival(const SphericalHead &h, double mu, double distance)
{
    return distance > h.radius ? h.arrival(mu, distance) : h.arrival(mu);
}

// 測定した頭での着く時刻から、球の頭での着く時刻を引いたもの
double measuredLateness(const SphericalHead &h, double mu, const MeasuredHead::Mix &m, int ear)
{
    double t = 0.0;
    for (int q = 0; q < m.count; ++q)
        t += m.part[q].weight * (m.part[q].head->arrival(m.part[q].at, ear) - measuredSphereArrival(h, mu, m.part[q].head->distance_m()));
    return t;
}

// 近い点音源の耳の FIR。波面の着く時刻を除いて pre + phase サンプル遅らせる (表と同じ形)。
// real (測定した頭) があれば、その FIR に「球の近い音源 ÷ 球の測定の距離」を掛ける
// (distance variation function: Kan, Jin, van Schaik, J. Acoust. Soc. Am. 125(4), 2233 (2009))。
// 距離の違う測定が何通りかあれば、それぞれを目的の距離に直してから混ぜる
void nearKernel(const SphericalHead &h, double fs, double mu, double r, double phase, int pre, int taps,
                const MeasuredHead::Mix *real, int ear, double *out)
{
    const bool measured = real != nullptr;
    const std::size_t n = nextPowerOfTwo(std::size_t(measured ? taps + taps / 2 : 4 * taps));
    const int parts = real ? real->count : 0;
    std::vector<C> x(n), spectrum[3];
    double was[3] = { 0.0, 0.0, 0.0 };
    std::vector<double> base(std::size_t(measured ? taps : 0));
    for (int q = 0; q < parts; ++q) {
        const MeasuredHead::Share &s = real->part[q];
        s.head->kernel(s.at, ear, phase, base.data());
        spectrum[q].assign(n, C(0.0, 0.0));
        for (int i = 0; i < taps; ++i) spectrum[q][std::size_t(i)] = base[std::size_t(i)];
        fftForward(spectrum[q]);
        was[q] = measuredSphereArrival(h, mu, s.head->distance_m());
    }
    const double at = h.arrival(mu, r);
    for (std::size_t i = 0; i <= n / 2; ++i) {
        const double f = double(i) * fs / double(n), edge = f / (0.5 * fs);
        C v = h.response(f, mu, r) * std::polar(1.0, 2.0 * kPi * f * at);
        if (measured) {
            // 陰の側の谷で割って大きくなり過ぎないように、分母を 0.05 より小さくしない
            C sum(0.0, 0.0);
            for (int q = 0; q < parts; ++q) {
                const double from = real->part[q].head->distance_m();
                const C d = (from > h.radius ? h.response(f, mu, from) : h.response(f, mu)) * std::polar(1.0, 2.0 * kPi * f * was[q]);
                sum += real->part[q].weight * (std::conj(d) / std::max(std::norm(d), 0.0025) * spectrum[q][i]);
            }
            v *= sum;
        } else {
            v *= (edge < 0.9 ? 1.0 : 0.5 * (1.0 + std::cos(kPi * std::min((edge - 0.9) / 0.1, 1.0))))
                 * std::polar(1.0, -2.0 * kPi * double(i) / double(n) * (pre + phase));
        }
        x[i] = v;
        if (i > 0 && i < n / 2) x[n - i] = std::conj(v);
    }
    x[n / 2] = x[n / 2].real();
    fftInverse(x);
    for (int i = 0; i < taps; ++i) {
        const int left = taps - 1 - i, fade = taps / 8;
        out[i] = x[std::size_t(i)].real() * (!measured && left < fade ? 0.5 - 0.5 * std::cos(kPi * (left + 0.5) / fade) : 1.0);
    }
}

// 直前に作った表を使い回す (席ごとの計算では、同じ頭の表を何百回も使う)
std::shared_ptr<const KernelTable> sharedHeadTable(const SphericalHead &h, double fs)
{
    static std::mutex lock;
    static std::shared_ptr<const KernelTable> last;
    static double radius = 0.0, speed = 0.0, rate = 0.0;
    const std::lock_guard<std::mutex> hold(lock);
    if (!last || radius != h.radius || speed != h.soundSpeed || rate != fs) {
        last.reset();
        last = std::make_shared<const KernelTable>(headTable(h, fs));
        radius = h.radius;
        speed = h.soundSpeed;
        rate = fs;
    }
    return last;
}

// 帯域の重み。中心の間は cos² でつなぎ、和は 1
void bandWeights(double f, double *w)
{
    for (int b = 0; b < kIsmBands; ++b) w[b] = 0.0;
    if (!(f > kIsmBandHz[0])) { w[0] = 1.0; return; }
    const double x = std::log(f / kIsmBandHz[0]) / std::log(2.0);
    const int b = int(x);
    if (b >= kIsmBands - 1) { w[kIsmBands - 1] = 1.0; return; }
    const double c = std::cos(0.5 * kPi * (x - b));
    w[b] = c * c;
    w[b + 1] = 1.0 - c * c;
}

void toHead(const double from[3], double facing_deg, double out[3])
{
    const double c = std::cos(facing_deg * kDeg), s = std::sin(facing_deg * kDeg);
    out[0] = c * from[0] + s * from[1];
    out[1] = -s * from[0] + c * from[1];
    out[2] = from[2];
}

} // namespace

void toHead(const double from[3], const HeadPose &p, double out[3])
{
    toHead(from, p.yaw, out);
    if (p.pitch == 0.0 && p.roll == 0.0) return;
    const double c = std::cos(p.pitch * kDeg), s = std::sin(p.pitch * kDeg), cr = std::cos(p.roll * kDeg), sr = std::sin(p.roll * kDeg);
    const double x = out[0], y = out[1], z = c * out[2] - s * x;
    out[0] = c * x + s * out[2];
    out[1] = cr * y + sr * z;
    out[2] = cr * z - sr * y;
}

std::vector<std::string> spatialChannelNames(SpatialFormat f)
{
    if (f == SpatialFormat::Mono) return { "M" };
    if (f == SpatialFormat::Binaural) return { "L", "R" };
    if (f == SpatialFormat::Surround51) return { "L", "R", "C", "LFE", "Ls", "Rs" };
    if (f == SpatialFormat::Surround222)
        return { "FL", "FR", "FC", "LFE1", "BL", "BR", "FLc", "FRc", "BC", "LFE2", "SiL", "SiR", "TpFL", "TpFR",
                 "TpFC", "TpC", "TpBL", "TpBR", "TpSiL", "TpSiR", "TpBC", "BtFC", "BtFL", "BtFR" };
    std::vector<std::string> out;
    for (int i = 0; i < channelCount(f); ++i) out.push_back("ACN" + std::to_string(i));
    return out;
}

SpatialRirConfig::SpatialRirConfig()
    : sampleRateHz(48000.0), format(SpatialFormat::Mono), facing_deg(0.0), pitch_deg(0.0), roll_deg(0.0), head(), measured(), maxOrder(-1), skipOrder(-1),
      durationSeconds(0.0), maxPaths(3000000)
{
}

double eyringTime(const ShoeboxRoom &r, int b)
{
    const double v = r.size[0] * r.size[1] * r.size[2];
    const double s[3] = { r.size[1] * r.size[2], r.size[0] * r.size[2], r.size[0] * r.size[1] };
    double area = 0.0, absorbed = 0.0;
    for (int w = 0; w < 6; ++w) { area += s[w / 2]; absorbed += s[w / 2] * r.alpha[w][b]; }
    const double mean = std::min(absorbed / area, 0.999);
    const double m = r.airDbPerM[b] * std::log(10.0) / 10.0;                        // エネルギーの減衰 [1/m]
    const double a = -area * std::log(1.0 - mean) + 4.0 * m * v;
    return a > 0.0 ? 24.0 * std::log(10.0) / r.soundSpeed * v / a : 0.0;
}

double specularDecayTime(const ShoeboxRoom &r, int b, double drop_dB)
{
    // 角度依存の壁は、すれすれの向きだけ減衰が小さい。粗い刻みではその分を落とす
    const int n = r.angleDependent ? 160 : 32;
    std::vector<double> rate;                     // 向きごとのエネルギーの減衰率 [1/s]
    rate.reserve(std::size_t(n * n));
    double zeta[6];
    for (int w = 0; w < 6; ++w) zeta[w] = zetaFromRandomIncidence(r.alpha[w][b]);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            const double z = (i + 0.5) / n, phi = 0.5 * kPi * (j + 0.5) / n, s = std::sqrt(1.0 - z * z);
            const double dir[3] = { s * std::cos(phi), s * std::sin(phi), z };
            double k = r.airDbPerM[b] * std::log(10.0) / 10.0;
            for (int w = 0; w < 6; ++w) {
                const double c = dir[w / 2], q = zeta[w] * c;
                const double left = !r.angleDependent ? 1.0 - r.alpha[w][b]
                                  : r.alpha[w][b] > 0.0 ? std::pow((q - 1.0) / (q + 1.0), 2.0) : 1.0;
                k -= c / (2.0 * r.size[w / 2]) * std::log(std::max(left * (1.0 - r.scatter[w][b]), 1e-30));
            }
            rate.push_back(std::max(k * r.soundSpeed, 1e-3));
        }
    }
    // 時刻 t より後に届くエネルギーは Σ exp(−k t)/k
    const auto rest = [&rate](double t) {
        double e = 0.0;
        for (double k : rate) e += std::exp(-k * t) / k;
        return e;
    };
    const double want = rest(0.0) * std::pow(10.0, -drop_dB / 10.0);
    double lo = 0.0, hi = 0.1;
    while (rest(hi) > want && hi < 1e4) { lo = hi; hi *= 2.0; }
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (rest(mid) > want ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

void ambisonicGains(const double d[3], int order, double *o)
{
    const double x = d[0], y = d[1], z = d[2];
    o[0] = 1.0;
    if (order < 1) return;
    o[1] = y;
    o[2] = z;
    o[3] = x;
    if (order < 2) return;
    const double q = std::sqrt(3.0);
    o[4] = q * x * y;
    o[5] = q * y * z;
    o[6] = 0.5 * (3.0 * z * z - 1.0);
    o[7] = q * x * z;
    o[8] = 0.5 * q * (x * x - y * y);
    if (order < 3) return;
    const double a = std::sqrt(5.0 / 8.0), b = std::sqrt(15.0), c = std::sqrt(3.0 / 8.0);
    o[9] = a * y * (3.0 * x * x - y * y);
    o[10] = b * x * y * z;
    o[11] = c * y * (5.0 * z * z - 1.0);
    o[12] = 0.5 * z * (5.0 * z * z - 3.0);
    o[13] = c * x * (5.0 * z * z - 1.0);
    o[14] = 0.5 * b * z * (x * x - y * y);
    o[15] = a * x * (x * x - 3.0 * y * y);
}

// ── スピーカー ──────────────────────────────────────────────────────────────

SpeakerPanner::SpeakerPanner(SpatialFormat f)
{
    const auto add = [this](double az, double el, bool lfe = false) {
        Vec v;
        v.v[0] = std::cos(el * kDeg) * std::cos(az * kDeg);
        v.v[1] = std::cos(el * kDeg) * std::sin(az * kDeg);
        v.v[2] = std::sin(el * kDeg);
        m_dir.push_back(v);
        m_lfe.push_back(lfe);
    };
    if (f == SpatialFormat::Surround51) {
        add(30, 0); add(-30, 0); add(0, 0); add(0, 0, true); add(110, 0); add(-110, 0);
        return;
    }
    if (f != SpatialFormat::Surround222) return;
    add(60, 0); add(-60, 0); add(0, 0); add(0, 0, true); add(135, 0); add(-135, 0); add(30, 0); add(-30, 0);
    add(180, 0); add(0, 0, true); add(90, 0); add(-90, 0);
    add(45, 30); add(-45, 30); add(0, 30); add(0, 90); add(135, 30); add(-135, 30); add(90, 30); add(-90, 30); add(180, 30);
    add(0, -30); add(45, -30); add(-45, -30);

    // 凸包の三角形が、隣り合う 3 本の組。後ろの下にはスピーカーが無いので、前の下と後ろの
    // 中段で挟む (向きの和は合うが、離れた 3 本になる)
    const std::vector<Vec> &p = m_dir;
    std::vector<int> id;
    for (std::size_t i = 0; i < m_dir.size(); ++i) if (!m_lfe[i]) id.push_back(int(i));
    const auto det = [&p](int a, int b, int c) {
        const double *u = p[std::size_t(a)].v, *v = p[std::size_t(b)].v, *w = p[std::size_t(c)].v;
        return u[0] * (v[1] * w[2] - v[2] * w[1]) - u[1] * (v[0] * w[2] - v[2] * w[0]) + u[2] * (v[0] * w[1] - v[1] * w[0]);
    };
    // 同じ平面に 4 本以上あると、対角の引き方が 2 通りある。先に採った辺と交わるものは使わない
    std::vector<std::pair<int, int>> edge;
    const auto crosses = [&](int a, int b) {
        for (const std::pair<int, int> &e : edge) {
            if (a == e.first || a == e.second || b == e.first || b == e.second) continue;
            const double s1 = det(a, b, e.first), s2 = det(a, b, e.second);
            const double s3 = det(e.first, e.second, a), s4 = det(e.first, e.second, b);
            if (s1 * s2 < -1e-12 && s3 * s4 < -1e-12 && s1 * s4 > 0.0) return true;
        }
        return false;
    };
    for (std::size_t i = 0; i < id.size(); ++i) for (std::size_t j = i + 1; j < id.size(); ++j) for (std::size_t k = j + 1; k < id.size(); ++k) {
        const int t[3] = { id[i], id[j], id[k] };
        const double *a = p[std::size_t(t[0])].v, *b = p[std::size_t(t[1])].v, *c = p[std::size_t(t[2])].v;
        double n[3];
        const double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
        n[0] = u[1] * v[2] - u[2] * v[1];
        n[1] = u[2] * v[0] - u[0] * v[2];
        n[2] = u[0] * v[1] - u[1] * v[0];
        double h = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
        if (std::fabs(h) < 1e-9) continue;                                         // 原点を通る面
        const double sign = h > 0.0 ? 1.0 : -1.0;
        bool hull = true;
        for (int q : id) {
            const double *w = p[std::size_t(q)].v;
            if (sign * (n[0] * w[0] + n[1] * w[1] + n[2] * w[2] - h) > 1e-9) { hull = false; break; }
        }
        if (!hull || crosses(t[0], t[1]) || crosses(t[1], t[2]) || crosses(t[0], t[2])) continue;
        const double d = det(t[0], t[1], t[2]);
        Tri tri;
        for (int s = 0; s < 3; ++s) tri.s[s] = t[s];
        // 列が 3 本の向きの行列の逆
        const double m[9] = { b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0],
                              c[1] * a[2] - c[2] * a[1], c[2] * a[0] - c[0] * a[2], c[0] * a[1] - c[1] * a[0],
                              a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
        for (int s = 0; s < 9; ++s) tri.inv[s] = m[s] / d;
        m_tri.push_back(tri);
        edge.push_back(std::make_pair(t[0], t[1]));
        edge.push_back(std::make_pair(t[1], t[2]));
        edge.push_back(std::make_pair(t[0], t[2]));
    }
}

void SpeakerPanner::gains(const double d[3], double *out) const
{
    for (std::size_t i = 0; i < m_dir.size(); ++i) out[i] = 0.0;
    double g[3] = { 0, 0, 0 };
    int who[3] = { -1, -1, -1 };
    if (m_tri.empty()) {
        // 水平に倒し、方位で挟む 2 本を探す
        const double az = std::hypot(d[0], d[1]) > 1e-12 ? std::atan2(d[1], d[0]) : 0.0;
        double below = -1e9, above = 1e9;
        for (std::size_t i = 0; i < m_dir.size(); ++i) {
            if (m_lfe[i]) continue;
            double a = std::atan2(m_dir[i].v[1], m_dir[i].v[0]) - az;
            a -= 2.0 * kPi * std::floor(a / (2.0 * kPi));                          // 0 〜 2π
            if (a < 1e-12 || a > 2.0 * kPi - 1e-12) { out[i] = 1.0; return; }
            if (a < above) { above = a; who[0] = int(i); }
            if (a - 2.0 * kPi > below) { below = a - 2.0 * kPi; who[1] = int(i); }
        }
        g[0] = std::sin(-below);
        g[1] = std::sin(above);
        // 挟む角度が 180° 以上なら、上の式の符号が崩れる (使う配置では起きない)
    } else {
        double best = -1e9;
        for (const Tri &t : m_tri) {
            double q[3], low = 1e9;
            for (int s = 0; s < 3; ++s) {
                q[s] = t.inv[3 * s] * d[0] + t.inv[3 * s + 1] * d[1] + t.inv[3 * s + 2] * d[2];
                low = std::min(low, q[s]);
            }
            if (low <= best) continue;
            best = low;
            for (int s = 0; s < 3; ++s) { g[s] = std::max(q[s], 0.0); who[s] = t.s[s]; }
            if (low >= -1e-12) break;
        }
    }
    double sum = 0.0;
    for (int s = 0; s < 3; ++s) sum += g[s] * g[s];
    for (int s = 0; s < 3; ++s) if (who[s] >= 0) out[who[s]] = g[s] / std::sqrt(sum);
}

// ── 合成 ────────────────────────────────────────────────────────────────────

AcousticResult<SpatialRir> renderSpatialRir(const ShoeboxRoom &room, const std::vector<IsmSource> &sources,
                                            const double receiver[3], const SpatialRirConfig &c,
                                            const std::function<bool(double)> &progress)
{
    typedef AcousticResult<SpatialRir> R;
    const double fs = c.sampleRateHz;
    if (!(fs >= 32000.0) || !(fs <= 400000.0) || sources.empty() || !std::isfinite(c.facing_deg) || !std::isfinite(c.pitch_deg) || !std::isfinite(c.roll_deg)
        || !(c.durationSeconds >= 0.0) || !(c.durationSeconds <= 60.0) || !(c.head.radius > 0.0)
        || !(c.head.radius < 1.0) || c.maxPaths == 0 || (c.measured && c.measured->sampleRateHz() != fs))
        return R::error(AcousticErrorCode::InvalidArgument, "spatial rir: bad settings");
    SpatialRir out;
    SphericalHead head = c.head;
    head.soundSpeed = room.soundSpeed;

    // 長さ。経路の数が上限を超えるなら縮める
    double first = 1e300, last = 0.0;
    for (const IsmSource &s : sources) {
        const double dx = s.pos[0] - receiver[0], dy = s.pos[1] - receiver[1], dz = s.pos[2] - receiver[2];
        const double t = std::sqrt(dx * dx + dy * dy + dz * dz) / room.soundSpeed + s.delaySeconds;
        if (!(s.delaySeconds >= 0.0) || !std::isfinite(t))
            return R::error(AcousticErrorCode::InvalidArgument, "spatial rir: bad source");
        first = std::min(first, t);
        last = std::max(last, t);
        out.nearestMeters = std::min(out.nearestMeters, (t - s.delaySeconds) * room.soundSpeed);
    }
    out.directSeconds = first;
    double seconds = c.durationSeconds;
    if (!(seconds > 0.0)) {
        double t = 0.0;
        for (int b = 0; b < 6; ++b) {
            double most = 0.0;
            for (int w = 0; w < 6; ++w) most = std::max(most, room.scatter[w][b]);
            t = std::max(t, std::max(specularDecayTime(room, b, 60.0), most > 0.0 ? eyringTime(room, b) : 0.0));
        }
        seconds = std::min(std::max(t, 0.2) + last, 10.0);
    }
    const double cap = std::cbrt(3.0 * room.size[0] * room.size[1] * room.size[2] * double(c.maxPaths)
                                 / (4.0 * kPi * double(sources.size()))) / room.soundSpeed;
    // 散乱があれば、鏡像を並べるのは鏡面反射が 1e-4 に減るまで (か経路の上限まで) でよい
    double fade = 1e300, least = 1.0, sq = 0.0;
    bool scattered = false, uneven = false;                                         // どこかで散乱する / 面で違う
    for (int b = 0; b < kIsmBands; ++b) {
        for (int w = 0; w < 6; ++w) {
            least = std::min(least, room.scatter[w][b]);
            scattered = scattered || room.scatter[w][b] > 0.0;
            uneven = uneven || room.scatter[w][b] != room.scatter[0][b];
        }
    }
    const double volume = room.size[0] * room.size[1] * room.size[2];
    for (int k = 0; k < 3; ++k) sq += 2.0 * volume / room.size[k];
    const double freeTime = 4.0 * volume / sq / room.soundSpeed;              // 平均自由行程の時間
    if (least > 0.0) fade = std::min(cap, freeTime * std::log(1e-4) / std::log(std::max(1.0 - least, 1e-4)));
    if (c.maxOrder < 0 && seconds > cap && !(least > 0.0)) { seconds = cap; out.shortened = true; }
    // 作業用の配列は 1 GB まで
    const double most = 2.5e8 / double(channelCount(c.format) * kIsmBands) / fs - 0.05;
    if (seconds > most) { seconds = most; out.shortened = true; }
    if (seconds <= last) seconds = last + 0.01;
    const std::size_t frames = std::size_t(std::ceil(seconds * fs));

    const int nch = channelCount(c.format), order = ambisonicOrder(c.format);
    const bool ears = c.format == SpatialFormat::Binaural;
    const MeasuredHead *const real = ears ? c.measured.get() : nullptr;
    const std::shared_ptr<const KernelTable> shared =
        ears && !real ? sharedHeadTable(head, fs) : std::make_shared<const KernelTable>(sincTable());
    const KernelTable &table = *shared;
    const SpeakerPanner panner(c.format);
    double ear[2][3];
    head.earDirection(0, ear[0]);
    head.earDirection(1, ear[1]);
    // 先頭側の余白は、耳への先回りと FIR の前の部分
    const int width = real ? real->taps() : table.taps, before = real ? real->pre() : table.pre;
    const double ahead = real ? std::max(-real->earliest(), 0.0) + (out.nearestMeters < kNearMeters ? head.radius / room.soundSpeed : 0.0)
                             : head.radius / room.soundSpeed;
    const std::size_t lead = std::size_t(before + std::ceil(ahead * fs) + 2);
    const std::size_t total = lead + frames + std::size_t(width) + 2;
    std::vector<std::vector<float>> buf(std::size_t(nch * kIsmBands), std::vector<float>(total, 0.0f));

    double expected = 0.0;
    for (const IsmSource &s : sources)
        expected += expectedImageCount(room, std::min(seconds - s.delaySeconds, fade) * room.soundSpeed);
    expected = std::max(expected, 1.0);
    bool cancelled = false, usable = true;
    std::vector<double> kernel(std::size_t(width), 0.0), gain(std::size_t(nch), 1.0);
    const auto place = [&](double t, int channel0, int channels, int angle, double share, const double *g) {
        const double at = t * fs;
        const double whole = std::floor(at);
        const double ph = (at - whole) * kPhases;
        const int p = std::min(int(ph), kPhases - 1);
        const double u = ph - p;
        const long long start = (long long)whole + (long long)(lead) - table.pre;
        if (start < 0 || std::size_t(start) + std::size_t(table.taps) > total) return;
        const double *a = table.at(angle, p), *b = table.at(angle, p + 1);
        const bool two = share > 0.0;
        const double *a2 = two ? table.at(angle + 1, p) : a, *b2 = two ? table.at(angle + 1, p + 1) : b;
        for (int i = 0; i < table.taps; ++i) {
            const double v = a[i] + u * (b[i] - a[i]);
            kernel[std::size_t(i)] = two ? v + share * (a2[i] + u * (b2[i] - a2[i]) - v) : v;
        }
        for (int ch = channel0; ch < channel0 + channels; ++ch) {
            const double w = gain[std::size_t(ch)];
            if (w == 0.0) continue;
            for (int q = 0; q < kIsmBands; ++q) {
                float *o = &buf[std::size_t(ch * kIsmBands + q)][std::size_t(start)];
                const double gw = g[q] * w;
                for (int i = 0; i < table.taps; ++i) o[i] += float(gw * kernel[std::size_t(i)]);
            }
        }
    };
    const auto placeMeasured = [&](double t, int e, const MeasuredHead::Blend &b, const double *g) {
        const double at = t * fs, whole = std::floor(at);
        const long long start = (long long)whole + (long long)(lead) - before;
        if (start < 0 || std::size_t(start) + std::size_t(width) > total) return;
        real->kernel(b, e, at - whole, kernel.data());
        for (int q = 0; q < kIsmBands; ++q) {
            float *o = &buf[std::size_t(e * kIsmBands + q)][std::size_t(start)];
            const float gw = float(g[q]);
            for (int i = 0; i < width; ++i) o[i] += gw * float(kernel[std::size_t(i)]);
        }
    };
    // 頭の近くの点音源 (鏡像も)。頭の中に入った音源は、遠い音源として扱う
    const auto placeNear = [&](double t, const double d[3], double r, const double *g) {
        MeasuredHead::Mix mix;
        if (real) mix = real->mix(d, r, kNearMeters);
        for (int e = 0; e < 2; ++e) {
            const double mu = d[0] * ear[e][0] + d[1] * ear[e][1] + d[2] * ear[e][2], at0 = head.arrival(mu, r);
            const double shift = !real ? at0 : at0 + measuredLateness(head, mu, mix, e);
            const double at = (t + shift) * fs, whole = std::floor(at);
            const long long start = (long long)whole + (long long)(lead) - before;
            if (start < 0 || std::size_t(start) + std::size_t(width) > total) continue;
            nearKernel(head, fs, mu, r, at - whole, before, width, real ? &mix : nullptr, e, kernel.data());
            for (int q = 0; q < kIsmBands; ++q) {
                float *o = &buf[std::size_t(e * kIsmBands + q)][std::size_t(start)];
                for (int i = 0; i < width; ++i) o[i] += float(g[q] * kernel[std::size_t(i)]);
            }
        }
    };
    // 受音点に時刻 t (その経路の音)・向き from で届く音を足す。distance = 点音源か鏡像の距離 (散乱した音は 0)
    const auto arrive = [&](double t, const double from[3], const double *g, double distance) {
        double d[3];
        toHead(from, HeadPose(c.facing_deg, c.pitch_deg, c.roll_deg), d);
        if (ears && distance < kNearMeters && distance > head.radius * kNearestRadii) {
            placeNear(t, d, distance, g);
            return;
        }
        if (real) {
            const MeasuredHead::Blend b = real->blend(d);
            for (int e = 0; e < 2; ++e) placeMeasured(t + real->arrival(b, e), e, b, g);
            return;
        }
        if (ears) {
            for (int e = 0; e < 2; ++e) {
                const double mu = std::min(std::max(d[0] * ear[e][0] + d[1] * ear[e][1] + d[2] * ear[e][2], -1.0), 1.0);
                const double deg = std::acos(mu) / kDeg;
                const int a = std::min(int(deg), 179);
                place(t + head.arrival(mu), e, 1, a, deg - a, g);
            }
            return;
        }
        if (order > 0) ambisonicGains(d, order, gain.data());
        else if (nch > 1) panner.gains(d, gain.data());
        place(t, 0, nch, 0, 0.0, g);
    };
    // 散乱した音。向きと符号は乱数
    Scatter random;
    double slope[kIsmBands];                                                       // Eyring の減衰 [neper/s] (振幅)
    for (int b = 0; b < kIsmBands; ++b) {
        const double t60 = eyringTime(room, b);
        slope[b] = t60 > 0.0 ? 3.0 * std::log(10.0) / t60 : 0.0;
    }
    const auto diffuse = [&](double t, const double *g) {
        const double z = 2.0 * random.next() - 1.0, phi = 2.0 * kPi * random.next(), s = std::sqrt(1.0 - z * z);
        const double from[3] = { s * std::cos(phi), s * std::sin(phi), z };
        const double sign = random.next() < 0.5 ? -1.0 : 1.0;
        double h[kIsmBands];
        for (int b = 0; b < kIsmBands; ++b) h[b] = sign * g[b];
        arrive(t, from, h, 0.0);
    };
    for (const IsmSource &s : sources) {
        const double reach = std::min(seconds - s.delaySeconds, fade) * room.soundSpeed;
        double rms2[kIsmBands];                                                    // 全方向で平均した音源の強さ
        for (int b = 0; b < kIsmBands; ++b) rms2[b] = s.gain * s.gain * (s.a[b] * s.a[b] + (1.0 - s.a[b]) * (1.0 - s.a[b]) / 3.0);
        const bool ok = forEachImage(room, s, receiver, c.maxOrder, reach, [&](const ImagePath &path) {
            if ((out.paths++ & 0x3fff) == 0 && progress && !progress(0.9 * std::min(double(out.paths) / expected, 1.0))) {
                cancelled = true;
                return false;
            }
            out.maxOrder = std::max(out.maxOrder, path.order);
            const bool skip = path.order <= c.skipOrder;
            if (!scattered || path.order == 0) {
                if (!skip) arrive(path.delaySeconds, path.from, path.gain, path.distance);
                return true;
            }
            const double t = path.distance / room.soundSpeed, r2 = std::max(path.distance * path.distance, 1e-12);
            const double density = 4.0 * kPi * r2 * room.soundSpeed / volume;      // 届く鏡像の数 [1/s]
            const double keep = std::min(1.0, kDiffuseRate / density);
            const double lag = random.next() * freeTime;                           // 散乱した音は遠回りする
            // 最後に当たった面: 受音点から、音の来た向きへ戻って最初に出会う面
            int at = 0;
            while (uneven && at < 5 && path.hit[at] == 0) ++at;
            double nearest = 1e300;
            for (int w = 0; uneven && w < 6; ++w) {
                const double d = path.from[w / 2];
                if (path.hit[w] == 0 || (w % 2 ? d <= 0.0 : d >= 0.0)) continue;
                const double go = ((w % 2 ? room.size[w / 2] : 0.0) - receiver[w / 2]) / d;
                if (go < nearest) { nearest = go; at = w; }
            }
            double left[kIsmBands], moved[kIsmBands], most2 = 0.0, mean2 = 0.0;
            for (int b = 0; b < kIsmBands; ++b) {
                // last = 最後の反射で初めて散乱した割合。そこまでは元の経路の吸音を受けている
                const double own = path.gain[b] * path.gain[b], sc = room.scatter[at][b];
                double early = 1.0;
                if (!uneven) early = std::pow(1.0 - sc, path.order - 1);
                for (int w = 0; uneven && w < 6; ++w)
                    early *= std::pow(1.0 - room.scatter[w][b], path.hit[w] - (w == at ? 1 : 0));
                const double stay = early * (1.0 - sc), last = early * sc;
                const double field = rms2[b] / r2 * std::exp(-2.0 * slope[b] * (t + lag));
                left[b] = path.gain[b] * std::sqrt(stay);
                moved[b] = std::sqrt((last * own + (1.0 - early) * field) / keep);
                most2 = std::max(most2, left[b] * left[b]);
                mean2 = std::max(mean2, field);
            }
            if (!skip && most2 > 1e-5 * mean2) arrive(path.delaySeconds, path.from, left, path.distance);
            if (random.next() < keep) diffuse(path.delaySeconds + lag, moved);
            return true;
        });
        usable = usable && ok;
        if (cancelled || !usable) break;
        // 鏡像を並べ終わった後は、同じエネルギーの密度 (4πc/V) を保って散乱した音だけを足す
        if (!scattered || c.maxOrder >= 0) continue;
        for (double t = fade; t < seconds - s.delaySeconds; t += 1.0 / kDiffuseRate) {
            const double at = t + random.next() * freeTime;
            double g[kIsmBands];
            for (int b = 0; b < kIsmBands; ++b)
                g[b] = std::sqrt(4.0 * kPi * room.soundSpeed / volume * rms2[b] / kDiffuseRate) * std::exp(-slope[b] * at);
            diffuse(s.delaySeconds + at, g);
        }
    }
    if (!usable) return R::error(AcousticErrorCode::InvalidArgument, "spatial rir: source or receiver outside the room");
    if (cancelled) return R::error(AcousticErrorCode::InvalidArgument, "spatial rir: cancelled");

    // 帯域の重みを掛けて足す。2 帯域を 1 回の FFT で (実部と虚部)
    const std::size_t n = nextPowerOfTwo(total + std::size_t(0.1 * fs));
    std::vector<double> weight((n / 2 + 1) * std::size_t(kIsmBands));
    for (std::size_t i = 0; i <= n / 2; ++i) bandWeights(double(i) * fs / double(n), &weight[i * std::size_t(kIsmBands)]);
    out.rir.sampleRateHz = fs;
    out.rir.channels.assign(std::size_t(nch), std::vector<double>(frames, 0.0));
    std::vector<C> x(n), sum(n / 2 + 1);
    for (int ch = 0; ch < nch; ++ch) {
        if (progress && !progress(0.9 + 0.1 * double(ch) / nch))
            return R::error(AcousticErrorCode::InvalidArgument, "spatial rir: cancelled");
        std::fill(sum.begin(), sum.end(), C(0.0, 0.0));
        for (int b = 0; b < kIsmBands; b += 2) {
            std::fill(x.begin(), x.end(), C(0.0, 0.0));
            std::vector<float> &p = buf[std::size_t(ch * kIsmBands + b)], &q = buf[std::size_t(ch * kIsmBands + b + 1)];
            for (std::size_t i = 0; i < total; ++i) x[i] = C(p[i], q[i]);
            std::vector<float>().swap(p);
            std::vector<float>().swap(q);
            fftForward(x);
            for (std::size_t i = 0; i <= n / 2; ++i) {
                const C u = x[i], v = std::conj(x[(n - i) % n]);
                const C even = 0.5 * (u + v), odd = C(0.0, -0.5) * (u - v);
                const double *w = &weight[i * std::size_t(kIsmBands)];
                sum[i] += w[b] * even + w[b + 1] * odd;
            }
        }
        for (std::size_t i = 0; i <= n / 2; ++i) {
            x[i] = sum[i];
            if (i > 0 && i < n / 2) x[n - i] = std::conj(sum[i]);
        }
        fftInverse(x);
        for (std::size_t i = 0; i < frames; ++i) out.rir.channels[std::size_t(ch)][i] = x[i + lead].real();
    }
    return R::ok(std::move(out));
}

// ── 指標 ────────────────────────────────────────────────────────────────────

double interauralCorrelation(const std::vector<double> &l, const std::vector<double> &r, double fs,
                             std::size_t from, std::size_t to)
{
    const long long n = (long long)std::min(l.size(), r.size());
    const long long a = (long long)from, b = std::min((long long)to, n);
    if (a >= b) return 0.0;
    double el = 0.0, er = 0.0;
    for (long long i = a; i < b; ++i) {
        el += l[std::size_t(i)] * l[std::size_t(i)];
        er += r[std::size_t(i)] * r[std::size_t(i)];
    }
    if (!(el > 0.0) || !(er > 0.0)) return 0.0;
    double best = 0.0;
    const long long lag = (long long)std::floor(0.001 * fs);
    for (long long t = -lag; t <= lag; ++t) {
        double s = 0.0;
        for (long long i = std::max(a, -t); i < b && i + t < n; ++i) s += l[std::size_t(i)] * r[std::size_t(i + t)];
        best = std::max(best, std::fabs(s));
    }
    return best / std::sqrt(el * er);
}

AcousticResult<SpatialMetrics> spatialMetrics(const ShoeboxRoom &room, const std::vector<IsmSource> &sources,
                                              const double receiver[3], const SpatialRirConfig &c0,
                                              double lateSeconds, const std::function<bool(double)> &progress)
{
    typedef AcousticResult<SpatialMetrics> R;
    SpatialRirConfig c = c0;
    double first = 1e300;
    for (const IsmSource &s : sources) {
        double d2 = 0.0;
        for (int k = 0; k < 3; ++k) d2 += (s.pos[k] - receiver[k]) * (s.pos[k] - receiver[k]);
        first = std::min(first, std::sqrt(d2) / room.soundSpeed + s.delaySeconds);
    }
    const bool late = lateSeconds > 0.0;
    c.durationSeconds = first + 0.08 + (late ? lateSeconds : 0.0) + 0.02;
    c.format = SpatialFormat::Ambisonics1;
    const AcousticResult<SpatialRir> a = renderSpatialRir(room, sources, receiver, c,
        [&](double q) { return !progress || progress(0.45 * q); });
    if (!a.success()) return R::error(a.errorCode(), a.message());
    c.format = SpatialFormat::Binaural;
    const AcousticResult<SpatialRir> h = renderSpatialRir(room, sources, receiver, c,
        [&](double q) { return !progress || progress(0.45 + 0.45 * q); });
    if (!h.success()) return R::error(h.errorCode(), h.message());

    const double fs = c.sampleRateHz;
    const AudioBuffer &p = a.value().rir, &e = h.value().rir;
    const std::size_t frames = p.sampleCount(), pad = std::size_t(0.1 * fs);
    const auto at = [&](double t) { return std::min(std::size_t(std::max(std::floor(t * fs), 0.0)), frames); };
    // 時間で切ってから帯域に分ける (先に分けると、低い帯域では 5 ms と 80 ms の境がにじむ)
    const auto cut = [&](const std::vector<double> &x, std::size_t from, std::size_t to, double hz, std::vector<double> *y) {
        const AcousticResult<BandFilter> f = BandFilter::design(hz / std::sqrt(2.0), hz * std::sqrt(2.0), fs);
        if (!f.success()) return false;
        std::vector<double> s(to - from + 2 * pad, 0.0);
        std::copy(x.begin() + std::ptrdiff_t(from), x.begin() + std::ptrdiff_t(to), s.begin() + std::ptrdiff_t(pad));
        *y = f.value().apply(ArrayView<const double>(s.data(), s.size()), true);
        return true;
    };
    const auto dot = [](const std::vector<double> &x, const std::vector<double> &y, bool absolute) {
        double q = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i) q += absolute ? std::fabs(x[i] * y[i]) : x[i] * y[i];
        return q;
    };
    SpatialMetrics m;
    std::vector<double> u, v;
    // 直接音は、耳への先回りと小数の遅延の FIR の頭も入れて 1 ms 手前から
    const std::size_t t0 = at(first - 0.001), t5 = at(first + 0.005), t80 = at(first + 0.08), end = at(first + 0.08 + lateSeconds);
    for (int b = 0; b < 4; ++b) {
        if (!cut(p.channels[0], t0, t80, kIsmBandHz[b], &u))
            return R::error(AcousticErrorCode::FilterDesignFailed, "spatial metrics: filter");
        const double all = dot(u, u, false);
        if (!(all > 0.0)) return R::error(AcousticErrorCode::InvalidArgument, "spatial metrics: silent");
        cut(p.channels[0], t5, t80, kIsmBandHz[b], &u);
        cut(p.channels[1], t5, t80, kIsmBandHz[b], &v);
        m.lf += dot(v, v, false) / all / 4.0;
        m.lfc += dot(u, v, true) / all / 4.0;
        if (late && (b == 2 || b == 3)) {
            const std::vector<double> one(1, 1.0);
            cut(one, 0, 1, kIsmBandHz[b], &v);                                     // 1 m の直接音
            cut(p.channels[0], t0, end, kIsmBandHz[b], &u);
            m.strength_dB += 0.5 * (20.0 + 10.0 * std::log10(dot(u, u, false) / dot(v, v, false)));
        }
    }
    for (int b = 2; b < 5; ++b) {
        cut(e.channels[0], t0, t80, kIsmBandHz[b], &u);
        cut(e.channels[1], t0, t80, kIsmBandHz[b], &v);
        m.iaccEarly += interauralCorrelation(u, v, fs, 0, u.size()) / 3.0;
        if (!late) continue;
        cut(e.channels[0], t80, end, kIsmBandHz[b], &u);
        cut(e.channels[1], t80, end, kIsmBandHz[b], &v);
        m.iaccLate += interauralCorrelation(u, v, fs, 0, u.size()) / 3.0;
    }
    m.valid = true;
    return R::ok(m);
}

// ── 動く音源の部品 ──────────────────────────────────────────────────────────

void spatialBandWeights(double hz, double *weight) { bandWeights(hz, weight); }

FractionalDelay::FractionalDelay() : m_v(sincTable().v) {}

long long FractionalDelay::weights(double at, double *out) const
{
    const double whole = std::floor(at), ph = (at - whole) * kPhases;
    const int p = std::min(int(ph), kPhases - 1);
    const double u = ph - p, *a = &m_v[std::size_t(p * kTaps)], *b = a + kTaps;
    for (int i = 0; i < kTaps; ++i) out[i] = a[i] + u * (b[i] - a[i]);
    return (long long)whole - 15;
}

ChannelPanner::ChannelPanner(SpatialFormat f, double facing)
    : m_panner(f), m_order(ambisonicOrder(f)), m_channels(channelCount(f)), m_facing(facing) {}

void ChannelPanner::gains(const double from[3], double *out) const
{
    double d[3];
    toHead(from, m_facing, d);
    if (m_order > 0) ambisonicGains(d, m_order, out);
    else if (m_channels > 1) m_panner.gains(d, out);
    else out[0] = 1.0;
}

EarModel::EarModel(const SphericalHead &head, std::shared_ptr<const MeasuredHead> measured, double speed, double fs, double facing)
    : m_head(head), m_measured(std::move(measured)), m_fs(fs), m_facing(facing)
{
    m_head.soundSpeed = speed;
    for (int e = 0; e < 2; ++e) {
        double d[3];
        m_head.earDirection(e, d);
        toHead(d, -facing, m_ear[e]);
    }
    if (m_measured) {
        m_taps = m_measured->taps();
        m_pre = m_measured->pre();
    } else {
        const std::shared_ptr<const KernelTable> t = sharedHeadTable(m_head, fs);
        m_taps = t->taps;
        m_pre = t->pre;
        m_table = t;
    }
}

bool EarModel::isNear(double r) const { return r < kNearMeters && r > m_head.radius * kNearestRadii; }

double EarModel::cosine(int e, const double from[3], double *turned) const
{
    if (turned) toHead(from, m_facing, turned);
    return std::min(std::max(from[0] * m_ear[e][0] + from[1] * m_ear[e][1] + from[2] * m_ear[e][2], -1.0), 1.0);
}

double EarModel::sphereArrival(bool nearField, int e, const double from[3], double r) const
{
    const double mu = cosine(e, from);
    return nearField ? m_head.arrival(mu, r) : measuredSphereArrival(m_head, mu, m_measured ? m_measured->distance_m() : 0.0);
}

double EarModel::measuredDelay(int e, const double from[3], double r) const
{
    if (!m_measured) return 0.0;
    double d[3];
    const double mu = cosine(e, from, d);
    return measuredLateness(m_head, mu, m_measured->mix(d, isNear(r) ? r : kNearMeters, kNearMeters), e);
}

void EarModel::fir(int e, const double from[3], double r, double *out) const
{
    double d[3];
    const double mu = cosine(e, from, d);
    if (isNear(r)) {
        MeasuredHead::Mix mix;
        if (m_measured) mix = m_measured->mix(d, r, kNearMeters);
        nearKernel(m_head, m_fs, mu, r, 0.0, m_pre, m_taps, m_measured ? &mix : nullptr, e, out);
        return;
    }
    if (m_measured) { m_measured->kernel(m_measured->blend(d), e, 0.0, out); return; }
    const KernelTable &t = *static_cast<const KernelTable *>(m_table.get());
    const double deg = std::acos(mu) / kDeg;
    const int a = std::min(int(deg), 179);
    const double *p = t.at(a, 0), *q = t.at(a + 1, 0);
    for (int i = 0; i < m_taps; ++i) out[i] = p[i] + (deg - a) * (q[i] - p[i]);
}

} // namespace acoustics
} // namespace ofd
