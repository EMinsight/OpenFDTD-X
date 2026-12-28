// IlluminationTrace.cpp — 非順次モンテカルロ・レイトレーサ (詳細は .h)
#include "IlluminationTrace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ofd {
namespace illum {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEps = 1.0e-9;      // 交点の自己ヒット回避 [mm]
constexpr int    kMaxBounce = 64;    // これを超えたら打ち切って吸収に計上
// 屈折体の中の反射は全反射が主で減らないので、別に数えて上限を大きくする
constexpr int    kMaxBodyHits = 20000;

// ── 3 次元ベクトル (この翻訳単位だけの最小限) ──────────────────────────────
struct V3 {
    double x = 0.0, y = 0.0, z = 0.0;
};
inline LightVec lv(const V3 &a) { return { a.x, a.y, a.z }; }
inline V3 v3(const LightVec &a) { return { a.x, a.y, a.z }; }
inline V3 operator+(const V3 &a, const V3 &b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline V3 operator-(const V3 &a, const V3 &b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline V3 operator*(const V3 &a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline double dot(const V3 &a, const V3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 normalize(const V3 &a)
{
    const double n = std::sqrt(dot(a, a));
    return (n > 0.0) ? V3{ a.x / n, a.y / n, a.z / n } : V3{ 0.0, 0.0, 1.0 };
}

// n̂ に直交する正規直交基底 (Duff et al. の分岐なし版と同じ考え方だが、
// ここは可読性を優先して大きい成分を避ける古典的な作り方にしてある)
void basisFrom(const V3 &n, V3 *t1, V3 *t2)
{
    const V3 a = (std::fabs(n.z) < 0.9) ? V3{ 0.0, 0.0, 1.0 } : V3{ 1.0, 0.0, 0.0 };
    const V3 u = { a.y * n.z - a.z * n.y, a.z * n.x - a.x * n.z, a.x * n.y - a.y * n.x };
    *t1 = normalize(u);
    *t2 = { n.y * t1->z - n.z * t1->y,
            n.z * t1->x - n.x * t1->z,
            n.x * t1->y - n.y * t1->x };
}

// ── 準乱数 / ハッシュ乱数 (状態を持たない = 再現性が保証される) ────────────
double halton(long long index, int base)
{
    double f = 1.0 / base, r = 0.0;
    long long n = index + 1;   // 0 番目が 0.0 にならないよう +1
    while (n > 0) {
        r += f * static_cast<double>(n % base);
        n /= base;
        f /= base;
    }
    return r;
}

inline uint64_t splitmix64(uint64_t &x)
{
    x += 0x9E3779B97F4A7C15ull;
    uint64_t z = x;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

inline double u01(uint64_t &s)
{
    return static_cast<double>(splitmix64(s) >> 11) * (1.0 / 9007199254740992.0);
}

// n̂ まわりの cos 分布 (ランバート)
V3 cosineAbout(const V3 &n, double u1, double u2)
{
    V3 t1, t2;
    basisFrom(n, &t1, &t2);
    const double r = std::sqrt(u1);
    const double phi = 2.0 * kPi * u2;
    const double z = std::sqrt(std::max(0.0, 1.0 - u1));
    return normalize(t1 * (r * std::cos(phi)) + t2 * (r * std::sin(phi)) + n * z);
}

// ── 系の幾何 ───────────────────────────────────────────────────────────────

// 回転放物面 x²+y² = 4f(z+f) と光線 O+tD の最近接交点 (ρ ≤ R)。
// 見つからなければ false。
bool hitParaboloid(const V3 &o, const V3 &d, double f, double R,
                   double tMin, double *tOut)
{
    const double a = d.x * d.x + d.y * d.y;
    const double b = 2.0 * (o.x * d.x + o.y * d.y) - 4.0 * f * d.z;
    const double c = o.x * o.x + o.y * o.y - 4.0 * f * o.z - 4.0 * f * f;

    double t[2] = { -1.0, -1.0 };
    if (std::fabs(a) < 1.0e-14) {
        if (std::fabs(b) < 1.0e-14) return false;
        t[0] = -c / b;
    } else {
        const double disc = b * b - 4.0 * a * c;
        if (disc < 0.0) return false;
        const double sq = std::sqrt(disc);
        // 桁落ちを避ける古典的な解き方
        const double q = -0.5 * (b + ((b >= 0.0) ? sq : -sq));
        t[0] = q / a;
        t[1] = (std::fabs(q) > 0.0) ? c / q : -1.0;
        if (t[0] > t[1]) std::swap(t[0], t[1]);
    }
    for (int i = 0; i < 2; ++i) {
        if (t[i] <= tMin) continue;
        const double x = o.x + t[i] * d.x;
        const double y = o.y + t[i] * d.y;
        if (x * x + y * y > R * R) continue;
        *tOut = t[i];
        return true;
    }
    return false;
}

// 放物面の内向き法線 (キャビティの内側 = +z 側を向く)
V3 paraboloidNormal(const V3 &p, double f)
{
    return normalize(V3{ -p.x, -p.y, 2.0 * f });
}

// z = zPlane の円板 (半径 Rd) との交点
bool hitDisk(const V3 &o, const V3 &d, double zPlane, double Rd,
             double tMin, double *tOut)
{
    if (std::fabs(d.z) < 1.0e-14) return false;
    const double t = (zPlane - o.z) / d.z;
    if (t <= tMin) return false;
    const double x = o.x + t * d.x;
    const double y = o.y + t * d.y;
    if (x * x + y * y > Rd * Rd) return false;
    *tOut = t;
    return true;
}

// 散乱方向を決める。scatterOk = false は地平線を越えた (= 切り捨て) 場合。
// n は「出ていく側」の法線 (反射なら面法線、透過なら進行方向側の法線)。
V3 scatterDirection(Scatter model, const AbgSampler &abg, const MeasuredBsdf *table,
                    const V3 &dIn, const V3 &n, const V3 &specular,
                    uint64_t &rng, bool *scatterOk)
{
    *scatterOk = true;
    switch (model) {
    case Scatter::Specular:
        return specular;
    case Scatter::Lambertian: {
        const double u1 = u01(rng), u2 = u01(rng);
        return cosineAbout(n, u1, u2);
    }
    case Scatter::Measured: {
        // 接線は光が進む側。垂直入射では向きが決まらないので任意
        const double dn = dot(dIn, n);
        V3 t1 = dIn - n * dn, t2;
        const double len = std::sqrt(dot(t1, t1));
        if (len > 1e-9) t1 = t1 * (1.0 / len);
        else basisFrom(n, &t1, &t2);
        t2 = V3{ n.y * t1.z - n.z * t1.y, n.z * t1.x - n.x * t1.z, n.x * t1.y - n.y * t1.x };
        double u[5], c[3];
        for (double &v : u) v = u01(rng);
        table->sample(std::fabs(dn), u, c);
        return normalize(t1 * c[0] + t2 * c[1] + n * c[2]);
    }
    case Scatter::ABG:
    default: {
        if (!abg.valid()) return specular;
        V3 t1, t2;
        basisFrom(n, &t1, &t2);
        const double bx = dot(specular, t1);
        const double by = dot(specular, t2);
        const double db = abg.sample(u01(rng));
        const double ph = 2.0 * kPi * u01(rng);
        const double nx = bx + db * std::cos(ph);
        const double ny = by + db * std::sin(ph);
        const double s = nx * nx + ny * ny;
        if (s >= 1.0) { *scatterOk = false; return specular; }
        const double nz = std::sqrt(1.0 - s);
        (void)dIn;
        return normalize(t1 * nx + t2 * ny + n * nz);
    }
    }
}

// d に垂直で、向きの角度が psi の直線偏光
LightField randomField(const V3 &d, double psi)
{
    const V3 a = std::fabs(d.x) < 0.9 ? V3{ 1, 0, 0 } : V3{ 0, 1, 0 };
    const V3 u = normalize(a - d * dot(a, d));
    const V3 v{ d.y * u.z - d.z * u.y, d.z * u.x - d.x * u.z, d.x * u.y - d.y * u.x };
    const V3 e = u * std::cos(psi) + v * std::sin(psi);
    return { e.x, e.y, e.z };
}

LightField mirrored(const LightField &e, const V3 &n)
{
    const std::complex<double> k = 2.0 * (e.x * n.x + e.y * n.y + e.z * n.z);
    return { k * n.x - e.x, k * n.y - e.y, k * n.z - e.z };
}

} // namespace

// ── ABG サンプラ ───────────────────────────────────────────────────────────
// p(Δβ) ∝ Δβ·A/(B + Δβ^g) を台形則で積分して累積分布の数表を作る。
AbgSampler::AbgSampler(const AbgParams &p, double dbetaMax, int nodes)
{
    if (!(p.A > 0.0) || !(p.B > 0.0) || !(p.g > 0.0) || !(dbetaMax > 0.0)
        || nodes < 8)
        return;

    m_max = dbetaMax;
    m_step = dbetaMax / nodes;
    m_cdf.assign(static_cast<size_t>(nodes) + 1, 0.0);

    auto pdf = [&p](double d) {
        return d * p.A / (p.B + std::pow(d, p.g));
    };
    // 区間ごとの Simpson 則。B が小さいと pdf が Δβ ≈ √B に鋭い山を作るので、
    // 台形則では節点間隔が山幅に対して粗くなり数 % ずれる (g = 2 の閉形式と
    // 比べると見える)。Simpson なら同じ節点数で誤差が 4 次で落ちる。
    double acc = 0.0;
    double prev = pdf(0.0);
    for (int i = 1; i <= nodes; ++i) {
        const double d = m_step * i;
        const double cur = pdf(d);
        const double mid = pdf(d - 0.5 * m_step);
        acc += (m_step / 6.0) * (prev + 4.0 * mid + cur);
        m_cdf[static_cast<size_t>(i)] = acc;
        prev = cur;
    }
    if (!(acc > 0.0)) { m_cdf.clear(); return; }
    for (double &v : m_cdf) v /= acc;
    m_cdf.back() = 1.0;
    m_valid = true;
}

double AbgSampler::cdf(double dbeta) const
{
    if (!m_valid) return 0.0;
    if (dbeta <= 0.0) return 0.0;
    if (dbeta >= m_max) return 1.0;
    const double x = dbeta / m_step;
    const size_t i = static_cast<size_t>(x);
    if (i + 1 >= m_cdf.size()) return 1.0;
    const double f = x - static_cast<double>(i);
    return m_cdf[i] * (1.0 - f) + m_cdf[i + 1] * f;
}

double AbgSampler::sample(double u) const
{
    if (!m_valid) return 0.0;
    if (u <= 0.0) return 0.0;
    if (u >= 1.0) return m_max;
    const auto it = std::lower_bound(m_cdf.begin(), m_cdf.end(), u);
    const size_t hi = static_cast<size_t>(it - m_cdf.begin());
    if (hi == 0) return 0.0;
    const size_t lo = hi - 1;
    const double f0 = m_cdf[lo], f1 = m_cdf[hi];
    const double t = (f1 > f0) ? (u - f0) / (f1 - f0) : 0.0;
    return m_step * (static_cast<double>(lo) + t);
}

bool RaySet::finish()
{
    cumulative.clear();
    cumulative.reserve(rays.size());
    color = {};
    zMin = zMax = radius = half = 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < rays.size(); ++i) {
        const SourceRay &q = rays[i];
        const double y = spectral ? colorimetry::cieYbar(q.lambda_nm) : 1.0;
        sum += q.weight * y;
        cumulative.push_back(sum);
        if (spectral) {
            color.X += q.weight * colorimetry::cieXbar(q.lambda_nm);
            color.Y += q.weight * y;
            color.Z += q.weight * colorimetry::cieZbar(q.lambda_nm);
        }
        zMin = i ? std::min(zMin, double(q.z)) : q.z;
        zMax = i ? std::max(zMax, double(q.z)) : q.z;
        radius = std::max(radius, std::hypot(double(q.x), double(q.y)));
        half = std::max({ half, std::fabs(double(q.x)), std::fabs(double(q.y)) });
    }
    return sum > 0.0 && std::isfinite(sum);
}

// ── 追跡が成り立つかの判定 ─────────────────────────────────────────────────
const char *traceBlocker(const Scene &s, long long nRays)
{
    if (nRays <= 0) return "rays";
    if (!(s.source.flux_lm > 0.0)) return "flux";
    if (s.source.kind == Source::Chip && !(s.source.size_mm > 0.0)) return "flux";
    const RaySet *set = s.source.kind == Source::Rays ? s.source.raySet.get() : nullptr;
    if (s.source.kind == Source::Rays) {
        if (!set || set->cumulative.empty()) return "raydata";
        // 光線の出発点が、使う面の光源側にすべて入っていること
        if (s.reflector.enabled) {
            const double f = s.reflector.focal_mm;
            for (const SourceRay &q : set->rays)
                if (!(q.z > (double(q.x) * q.x + double(q.y) * q.y) / (4.0 * f) - f))
                    return "raystart";
        }
        if ((s.diffuser.enabled && !(set->zMax < s.diffuser.z_mm))
            || (s.lens.enabled && !(set->radius < s.lens.cavityRadius_mm
                                    && set->zMax < s.lens.cavityHeight_mm && set->zMin >= 0.0))
            || (s.guide.enabled && !(set->zMax < s.guide.gap_mm))
            || !(set->zMax < s.target.distance_mm))
            return "raystart";
    }
    if (s.reflector.enabled) {
        if (!(s.reflector.focal_mm > 0.0)) return "focal";
        // R ≤ 2f では開口の縁が焦点より下に来て、光線を 1 本も捕まえられない
        if (!(s.reflector.radius_mm > 2.0 * s.reflector.focal_mm)) return "radius";
    }
    if (s.diffuser.enabled && !(s.diffuser.radius_mm > 0.0)) return "radius";
    if (s.target.cells < 3) return "cells";
    if (((s.reflector.enabled && s.reflector.model == Scatter::Measured)
         || (s.diffuser.enabled && s.diffuser.model == Scatter::Measured))
        && !(s.bsdf && !s.bsdf->incidence_deg().empty()))
        return "bsdf";

    double zMax = 0.0;
    if (s.reflector.enabled) {
        const double f = s.reflector.focal_mm, R = s.reflector.radius_mm;
        zMax = std::max(zMax, R * R / (4.0 * f) - f);
    }
    if (s.diffuser.enabled) zMax = std::max(zMax, s.diffuser.z_mm);
    if (s.lens.enabled) {
        const TirLensShape lens(s.lens);
        if (!lens.valid() || (s.source.kind == Source::Chip
                              && s.source.size_mm * std::sqrt(0.5) >= s.lens.cavityRadius_mm))
            return "lens";
        if (s.guide.enabled
            || (s.reflector.enabled && !lens.insideParaboloid(s.reflector.focal_mm))
            || (s.diffuser.enabled && !(s.diffuser.z_mm > lens.height_mm())))
            return "overlap";
        zMax = std::max(zMax, lens.height_mm());
    }
    if (s.guide.enabled) {
        if (!LightGuideShape(s.guide).valid()) return "guide";
        if (s.reflector.enabled
            || (s.diffuser.enabled && !(s.diffuser.z_mm > s.guide.thickness_mm)))
            return "overlap";
        zMax = std::max(zMax, s.guide.thickness_mm);
    }
    if (!(s.target.distance_mm > zMax) || !(s.target.half_mm > 0.0)) return "target";
    return nullptr;
}

// ── 放射方向のサンプリング ─────────────────────────────────────────────────
// どの方式でも「方向 d と初期重み w」を返す。**ランバート放射の推定量として
// 不偏**であることが条件で、違うのは分散だけ。
struct Emission { V3 d; double w; };

// sin²θ = q (q ∈ [0,1]) と方位角 φ から方向を作る
inline V3 dirFrom(double q, double phi)
{
    const double sinT = std::sqrt(std::max(0.0, std::min(1.0, q)));
    const double cosT = std::sqrt(std::max(0.0, 1.0 - q));
    return V3{ sinT * std::cos(phi), sinT * std::sin(phi), cosT };
}

// 評価面 (または反射鏡の開口) を見込む円錐の sin²θ_c。
// Importance の層化に使う。0 < F < 1 でなければ層化しない。
double importanceCone(const Scene &s)
{
    const double D = s.target.distance_mm, W = s.target.half_mm;
    if (!(D > 0.0) || !(W > 0.0)) return -1.0;
    const double t = W / D;
    return (t * t) / (1.0 + t * t);          // sin²(atan(W/D))
}

// ── 本体 ───────────────────────────────────────────────────────────────────
Result trace(const Scene &s, long long nRays, const TraceOptions &opt)
{
    Result r;
    if (traceBlocker(s, nRays) != nullptr) return r;

    const int bins = std::max(2, s.angleBins);
    const int cells = (s.target.cells % 2 == 0) ? s.target.cells + 1 : s.target.cells;
    r.cells = cells;
    r.intensity_cd.assign(static_cast<size_t>(bins), 0.0);
    r.illuminance_lx.assign(static_cast<size_t>(cells) * cells, 0.0);

    std::vector<double> binFlux(static_cast<size_t>(bins), 0.0);
    std::vector<double> cellFlux(static_cast<size_t>(cells) * cells, 0.0);

    const AbgSampler abgR(s.reflector.abg);
    const AbgSampler abgD(s.diffuser.abg);

    const double w0 = s.source.flux_lm / static_cast<double>(nRays);
    const double f = s.reflector.focal_mm;
    const double R = s.reflector.radius_mm;
    const double rho = std::min(1.0, std::max(0.0, s.reflector.reflectance));
    const double tau = std::min(1.0, std::max(0.0, s.diffuser.transmittance));

    const TirLensShape lens(s.lens);
    const LightGuideShape guide(s.guide);
    if (s.guide.enabled) {
        r.guideExitance_lm_m2.assign(Result::kGuideBins, 0.0);
        r.guideRays.assign(Result::kGuideBins, 0);
    }

    double absorbed = 0.0, out = 0.0, onTarget = 0.0;

    // Importance の層化: 円錐の内へ n_in 本、外へ n_out 本を**あらかじめ**配る。
    // 本数を決め打ちにするので初期重みの総和は厳密に Φ のままになる。
    const double coneF = importanceCone(s);
    const bool stratify = (opt.sampling == Sampling::Importance)
                       && (coneF > 1.0e-12) && (coneF < 1.0 - 1.0e-12)
                       && (nRays >= 2);
    // 内側へ配る割合は実際の光束比より小さくしない (最低でも半分)
    const double pIn = stratify ? std::max(coneF, 0.5) : 0.0;
    long long nIn = stratify
                  ? std::max<long long>(1, std::min<long long>(nRays - 1,
                        static_cast<long long>(pIn * nRays + 0.5)))
                  : 0;
    const long long nOut = nRays - nIn;
    // 層の刻み (Jittered)
    const long long strat = static_cast<long long>(std::sqrt(
        static_cast<double>(std::max<long long>(1, nRays))));

    double emitted = 0.0;

    // 分散: S·(x̄ + ȳ + z̄) の累積分布から波長を引き、光線の重みを ȳ の割合で補う。
    // S·V で引くと青い光線がほとんど無く、色の揺らぎが大きい
    const auto matching = [](double l) {
        return colorimetry::cieXbar(l) + colorimetry::cieYbar(l) + colorimetry::cieZbar(l);
    };
    const PhosphorEmission &ph = s.source.phosphor;
    const auto spectrum = [&](double l) { return ph.valid ? ph.spectrum(l) : opt.spectrum(l); };
    // 蛍光体層: 角度のビンごとの三刺激値を、全体の Y が 1 になるように揃える
    constexpr int kPh = PhosphorEmission::kBins;
    std::vector<colorimetry::XYZ> phXyz;
    double phY = 0.0;
    if (ph.valid) {
        for (int k = 0; k < kPh; ++k) phXyz.push_back(ph.xyz(k));
        for (const colorimetry::XYZ &c : phXyz) phY += c.Y;
        if (!(phY > 0.0)) return r;
        for (colorimetry::XYZ &c : phXyz) { c.X /= phY; c.Y /= phY; c.Z /= phY; }
    }
    const RaySet *set = s.source.kind == Source::Rays ? s.source.raySet.get() : nullptr;
    // 光線ごとの波長は、その光線の色と、分散を追うときの屈折率に使う
    const bool rayColor = set && set->spectral;
    const bool sampleLambda = opt.spectrum && !rayColor;
    const bool colored = ph.valid || opt.spectrum || rayColor;
    size_t setAt = 0;
    double lumWeight = 0.0;             // 平均の重みを 1 にする係数
    std::vector<double> lamCdf;
    std::vector<double> binX, binZ;
    if (sampleLambda) {
        double sum = 0.0;
        for (double l = colorimetry::kLambdaMin; l < colorimetry::kLambdaMax;
             l += colorimetry::kLambdaStep) {
            const double m = l + 0.5 * colorimetry::kLambdaStep;
            const double sp = std::max(0.0, spectrum(m));
            sum += sp * matching(m);
            lumWeight += sp * colorimetry::cieYbar(m);
            lamCdf.push_back(sum);
        }
        if (!(lumWeight > 0.0) || !std::isfinite(sum)) return r;
        lumWeight = sum / lumWeight;
    }
    if (colored) {
        binX.assign(static_cast<size_t>(bins), 0.0);
        binZ = binX;
    }
    double meridional = 0.0;

    for (long long i = 0; i < nRays; ++i) {
        // 放射方向と初期重み (方式ごとに不偏な組み合わせを作る)
        uint64_t erng = static_cast<uint64_t>(i) * 0x94D049BB133111EBull
                      + 0xBF58476D1CE4E5B9ull;
        double u1 = halton(i, 2), u2 = halton(i, 3);
        Emission em{ V3{ 0.0, 0.0, 1.0 }, w0 };
        const SourceRay *ray = nullptr;
        if (set) {
            const double want = (double(i) + 0.5) / double(nRays) * set->cumulative.back();
            while (setAt + 1 < set->cumulative.size() && set->cumulative[setAt] <= want) ++setAt;
            ray = &set->rays[setAt];
            em.d = V3{ ray->l, ray->m, ray->n };
        } else switch (opt.sampling) {
            case Sampling::Qmc:
                em.d = dirFrom(u1, 2.0 * kPi * u2);
                break;
            case Sampling::Jittered: {
                // √N × √N の層に分け、層内を乱数でずらす
                const long long a = (strat > 0) ? (i % strat) : 0;
                const long long b = (strat > 0) ? (i / strat) : 0;
                if (strat > 0 && b < strat) {
                    u1 = (static_cast<double>(a) + u01(erng)) / static_cast<double>(strat);
                    u2 = (static_cast<double>(b) + u01(erng)) / static_cast<double>(strat);
                } else {                       // 層に収まらない端数は素の乱数で
                    u1 = u01(erng);
                    u2 = u01(erng);
                }
                em.d = dirFrom(u1, 2.0 * kPi * u2);
                break;
            }
            case Sampling::Uniform: {
                // 立体角に一様 (cosθ が一様) → 重みで cos を補う
                const double cosT = halton(i, 2);
                em.d = dirFrom(1.0 - cosT * cosT, 2.0 * kPi * halton(i, 3));
                em.w = w0 * 2.0 * cosT;
                break;
            }
            case Sampling::Importance: {
                if (!stratify) { em.d = dirFrom(u1, 2.0 * kPi * u2); break; }
                if (i < nIn) {                 // 円錐の内: sin²θ ∈ [0, F)
                    const double q = coneF * (halton(i, 2));
                    em.d = dirFrom(q, 2.0 * kPi * halton(i, 3));
                    em.w = s.source.flux_lm * coneF / static_cast<double>(nIn);
                } else {                       // 円錐の外: sin²θ ∈ [F, 1)
                    const long long j = i - nIn;
                    const double q = coneF + (1.0 - coneF) * halton(j, 2);
                    em.d = dirFrom(q, 2.0 * kPi * halton(j, 3));
                    em.w = s.source.flux_lm * (1.0 - coneF)
                         / static_cast<double>(nOut);
                }
                break;
            }
        }
        V3 d = em.d;
        const int phBin = std::min(kPh - 1, static_cast<int>((1.0 - d.z * d.z) * kPh));

        double lambda_nm = 0.0, bodyIndex = s.lens.enabled ? s.lens.index : s.guide.index;
        if (rayColor) {
            lambda_nm = ray->lambda_nm;
            if (opt.spectrum) bodyIndex = cauchyIndex(bodyIndex, opt.abbe, lambda_nm);
        }
        if (sampleLambda) {
            const double u = halton(i, 11) * lamCdf.back();
            const size_t k = std::min(lamCdf.size() - 1, static_cast<size_t>(
                std::upper_bound(lamCdf.begin(), lamCdf.end(), u) - lamCdf.begin()));
            const double lo = k ? lamCdf[k - 1] : 0.0;
            lambda_nm = colorimetry::kLambdaMin + colorimetry::kLambdaStep
                      * (double(k) + (u - lo) / std::max(1e-300, lamCdf[k] - lo));
            bodyIndex = cauchyIndex(bodyIndex, opt.abbe, lambda_nm);
            em.w *= lumWeight * colorimetry::cieYbar(lambda_nm) / matching(lambda_nm);
            // 波長は全体の分布から引いたので、この角度の分布との比で補う
            if (ph.valid)
                em.w *= kPh * ph.spectrum(lambda_nm, phBin) / ph.spectrum(lambda_nm);
        } else if (ph.valid) {
            em.w *= kPh * phXyz[static_cast<size_t>(phBin)].Y;
        }
        emitted += em.w;

        V3 o{ 0.0, 0.0, 0.0 };
        if (s.source.kind == Source::Chip) {
            const double h = 0.5 * s.source.size_mm;
            o.x = (2.0 * halton(i, 5) - 1.0) * h;
            o.y = (2.0 * halton(i, 7) - 1.0) * h;
        } else if (ray) {
            o = V3{ ray->x, ray->y, ray->z };
        }

        if (s.guide.enabled) {
            // 光源は端面に並び、放射の軸は +x (チップの面は y–z)
            const LightGuide &g = s.guide;
            d = { d.z, d.x, d.y };
            o = { -0.5 * g.length_mm - g.gap_mm + o.z,
                  o.x + g.width_mm * ((i % g.leds + 0.5) / g.leds - 0.5),
                  o.y + 0.5 * g.thickness_mm };
        }

        // 経路の記録 (先頭 recordPaths 本だけ)。**記録は物理に触らない** —
        // 追跡の分岐にも乱数の消費にも一切関わらせない。
        const bool rec = (opt.recordPaths > 0)
                         && (i < static_cast<long long>(opt.recordPaths));
        RayPath path;
        if (rec) path.points.push_back(PathPoint{ o.x, o.y, o.z });

        uint64_t rng = static_cast<uint64_t>(i) * 0x2545F4914F6CDD1Dull
                     + 0x9E3779B97F4A7C15ull;
        // 無偏光は、向きが一様な直線偏光の集まり。乱数は別の列から引く
        uint64_t prng = static_cast<uint64_t>(i) * 0xD6E8FEB86659FD93ull + 0x2545F4914F6CDD1Dull;
        LightField field;
        const auto depolarize = [&] {
            if (opt.polarization) field = randomField(d, 2.0 * kPi * u01(prng));
        };
        depolarize();
        double w = em.w;
        // 打ち切り閾値はその光線の初期重みに対する比で決める
        const double wCut = em.w * std::pow(10.0, opt.minEnergy_dB / 10.0);
        const int maxBounce = (opt.maxBounces > 0) ? opt.maxBounces : kMaxBounce;
        const int maxDiff = opt.maxDiffuse;   // 0 = 制限なし
        int nDiffuse = 0;

        int bounce = 0, bodyHits = 0;
        for (;; ++bounce) {
            if (bounce >= maxBounce) {
                absorbed += w;
                ++r.raysTrapped;
                w = 0.0;
                break;
            }

            double tRef = 0.0, tDif = 0.0;
            const bool hRef = s.reflector.enabled
                            && hitParaboloid(o, d, f, R, kEps, &tRef);
            const bool hDif = s.diffuser.enabled
                            && hitDisk(o, d, s.diffuser.z_mm,
                                       s.diffuser.radius_mm, kEps, &tDif);

            LightHit bh;
            const bool hBody = (s.lens.enabled && lens.hit(lv(o), lv(d), kEps, &bh))
                            || (s.guide.enabled && guide.hit(lv(o), lv(d), kEps, &bh));
            if (hBody && (!hRef || bh.t < tRef) && (!hDif || bh.t < tDif)) {
                --bounce;
                if (++bodyHits > kMaxBodyHits) {
                    absorbed += w; w = 0.0; ++r.raysTrapped; break;
                }
                const V3 p = o + d * bh.t, n = v3(bh.normal);
                const double dn = dot(d, n);
                const bool inside = dn > 0.0;
                o = p;
                if (rec) path.points.push_back(PathPoint{ p.x, p.y, p.z });
                const bool dots = bh.face == LightFace::Dots
                               && u01(rng) < guide.dotCoverage(p.x);
                if (dots || bh.face == LightFace::Sheet) {
                    // 当たった側へ拡散反射で返す
                    const double k = dots ? s.guide.dotReflectance : s.guide.sheetReflectance;
                    absorbed += w * (1.0 - k);
                    w *= k;
                    if (w <= wCut) { absorbed += w; w = 0.0; break; }
                    const double u1 = u01(rng), u2 = u01(rng);
                    d = cosineAbout(inside ? n * -1.0 : n, u1, u2);
                    depolarize();
                    continue;
                }
                const double index = bodyIndex;
                const double n1 = inside ? index : 1.0, n2 = inside ? 1.0 : index;
                double ct = 0.0;
                double R = fresnelUnpolarized(std::fabs(dn), n1, n2, &ct);
                LightField fieldR, fieldT;
                if (opt.polarization) {
                    LightField er, et;
                    LightVec dr, dt;
                    const double Rp = fresnelPolarized(field, lv(d), lv(inside ? n : n * -1.0),
                                                       n1, n2, &er, &et, &dr, &dt);
                    R = Rp;
                    fieldR = er;
                    fieldT = et;
                }
                if (R < 1.0 && !opt.fresnel) R = 0.0;
                if (u01(rng) < R) {
                    d = normalize(d - n * (2.0 * dn));
                    field = fieldR;
                    continue;
                }
                field = fieldT;
                const double e = n1 / n2;
                d = normalize((d - n * dn) * e + n * (inside ? ct : -ct));
                if (s.guide.enabled) {
                    r.guideFlux_lm[bh.side] += inside ? w : -w;
                    if (inside && bh.side == GuideTop) {
                        const int b = static_cast<int>((p.x / s.guide.length_mm + 0.5)
                                                       * Result::kGuideBins);
                        const size_t k = static_cast<size_t>(
                            std::min(Result::kGuideBins - 1, std::max(0, b)));
                        r.guideExitance_lm_m2[k] += w;
                        ++r.guideRays[k];
                    }
                }
                continue;
            }

            const bool takeRef = hRef && (!hDif || tRef <= tDif);
            const bool takeDif = hDif && (!hRef || tDif < tRef);

            if (!takeRef && !takeDif) break;   // 系の外へ出た

            if (takeRef) {
                const V3 p = o + d * tRef;
                const V3 n = paraboloidNormal(p, f);
                absorbed += w * (1.0 - rho);
                w *= rho;
                if (w <= wCut) { absorbed += w; w = 0.0; break; }
                if (s.reflector.model != Scatter::Specular && maxDiff > 0
                    && ++nDiffuse > maxDiff) {
                    absorbed += w; w = 0.0; ++r.raysDiffuseCut; break;
                }
                const V3 spec = normalize(d - n * (2.0 * dot(d, n)));
                bool ok = true;
                const V3 nd = scatterDirection(s.reflector.model, abgR, s.bsdf.get(),
                                               d, n, spec, rng, &ok);
                if (!ok) { absorbed += w; w = 0.0; break; }
                o = p;
                d = nd;
                // 鏡面反射は電界を折り返すだけ (金属の s / p の差は反射率に無い)
                if (s.reflector.model != Scatter::Specular) depolarize();
                else if (opt.polarization) field = mirrored(field, n);
                if (rec) path.points.push_back(PathPoint{ p.x, p.y, p.z });
            } else {
                const V3 p = o + d * tDif;
                const V3 n = (d.z > 0.0) ? V3{ 0.0, 0.0, 1.0 } : V3{ 0.0, 0.0, -1.0 };
                absorbed += w * (1.0 - tau);
                w *= tau;
                if (w <= wCut) { absorbed += w; w = 0.0; break; }
                if (s.diffuser.model != Scatter::Specular && maxDiff > 0
                    && ++nDiffuse > maxDiff) {
                    absorbed += w; w = 0.0; ++r.raysDiffuseCut; break;
                }
                bool ok = true;
                // 透過なので鏡面方向 = 進行方向のまま
                const V3 nd = scatterDirection(s.diffuser.model, abgD, s.bsdf.get(),
                                               d, n, d, rng, &ok);
                if (!ok) { absorbed += w; w = 0.0; break; }
                o = p;
                d = nd;
                if (s.diffuser.model != Scatter::Specular) depolarize();
                if (rec) path.points.push_back(PathPoint{ p.x, p.y, p.z });
            }
        }

        if (w <= 0.0) {
            // 吸収 / 打ち切りで終わった光線 — 最後の交点で経路は終わり
            if (rec) {
                path.absorbed = true;
                path.weightEnd_lm = 0.0;
                r.paths.push_back(std::move(path));
            }
            continue;
        }

        out += w;

        // 遠方界 (軸対称を仮定して θ ビンへ)
        const double ct = std::min(1.0, std::max(-1.0, d.z));
        const double th = std::acos(ct);
        int k = static_cast<int>(th / kPi * bins);
        k = std::min(bins - 1, std::max(0, k));
        binFlux[static_cast<size_t>(k)] += w;
        if (opt.spectrum || rayColor) {
            const double y = colorimetry::cieYbar(lambda_nm);
            binX[static_cast<size_t>(k)] += w * colorimetry::cieXbar(lambda_nm) / y;
            binZ[static_cast<size_t>(k)] += w * colorimetry::cieZbar(lambda_nm) / y;
        } else if (ph.valid) {
            const colorimetry::XYZ &c = phXyz[static_cast<size_t>(phBin)];
            binX[static_cast<size_t>(k)] += w * c.X / c.Y;
            binZ[static_cast<size_t>(k)] += w * c.Z / c.Y;
        }
        if (opt.polarization) {
            // 光軸を含む面に垂直な単位ベクトル (−sinφ, cosφ, 0)
            const double rho = std::hypot(d.x, d.y);
            const double share = rho > 1e-12
                ? 1.0 - std::norm((field.y * d.x - field.x * d.y) / rho) : 0.5;
            meridional += w * share;
        }

        // 評価面
        if (d.z > 0.0 && o.z < s.target.distance_mm) {
            const double t = (s.target.distance_mm - o.z) / d.z;
            const double x = o.x + t * d.x;
            const double y = o.y + t * d.y;
            const double W = s.target.half_mm;
            if (std::fabs(x) <= W && std::fabs(y) <= W) {
                int cx = static_cast<int>((x + W) / (2.0 * W) * cells);
                int cy = static_cast<int>((y + W) / (2.0 * W) * cells);
                cx = std::min(cells - 1, std::max(0, cx));
                cy = std::min(cells - 1, std::max(0, cy));
                cellFlux[static_cast<size_t>(cy) * cells + cx] += w;
                onTarget += w;
                ++r.raysOnTarget;
                if (rec) {
                    path.points.push_back(PathPoint{ x, y,
                                                     s.target.distance_mm });
                    path.reachedTarget = true;
                }
            }
        }
        if (rec) {
            if (!path.reachedTarget) {
                // 評価面に当たらず外へ出た光線。**最後の線分は「その向きへ
                // 出て行った」ことを示すだけ**で、どこかに当たった点ではない。
                // 長さは評価面までの距離に揃える (図の縮尺を壊さないため)。
                const double len = std::max(1.0, s.target.distance_mm);
                path.points.push_back(PathPoint{ o.x + d.x * len,
                                                 o.y + d.y * len,
                                                 o.z + d.z * len });
                path.escaped = true;
            }
            path.weightEnd_lm = w;
            r.paths.push_back(std::move(path));
        }
    }

    // ── 集計 ───────────────────────────────────────────────────────────────
    r.rays = nRays;
    r.fluxIn_lm = s.source.flux_lm;
    r.fluxEmitted_lm = emitted;
    r.fluxOut_lm = out;
    r.fluxAbsorbed_lm = absorbed;
    r.fluxTarget_lm = onTarget;
    r.efficiency = out / s.source.flux_lm;
    r.targetEfficiency = onTarget / s.source.flux_lm;

    for (double &e : r.guideExitance_lm_m2)
        e /= s.guide.length_mm * s.guide.width_mm * 1.0e-6 / Result::kGuideBins;

    // 強度 [cd] = ビンの光束 / ビンの立体角
    for (int k = 0; k < bins; ++k) {
        const double a0 = kPi * k / bins, a1 = kPi * (k + 1) / bins;
        const double omega = 2.0 * kPi * (std::cos(a0) - std::cos(a1));
        r.intensity_cd[static_cast<size_t>(k)] =
            (omega > 0.0) ? binFlux[static_cast<size_t>(k)] / omega : 0.0;
    }
    r.axialIntensity_cd = r.intensity_cd[0];

    // ビーム角 (FWHM): 中心強度の半分へ落ちる θ をビン中心間で線形補間
    if (r.axialIntensity_cd > 0.0) {
        const double half = 0.5 * r.axialIntensity_cd;
        const double dth = 180.0 / bins;
        for (int k = 1; k < bins; ++k) {
            const double a = r.intensity_cd[static_cast<size_t>(k - 1)];
            const double b = r.intensity_cd[static_cast<size_t>(k)];
            if (a >= half && b < half) {
                const double t = (a > b) ? (a - half) / (a - b) : 0.0;
                const double thc = dth * ((k - 1) + 0.5 + t);
                r.beamAngleFwhm_deg = 2.0 * thc;
                r.beamValid = true;
                break;
            }
        }
    }

    if (opt.polarization && out > 0.0) r.meridionalShare = meridional / out;
    if (colored && r.beamValid) {
        colorimetry::XYZ in, ex;
        for (int k = 0; k < bins; ++k) {
            colorimetry::XYZ &q = 180.0 * (k + 0.5) / bins < 0.5 * r.beamAngleFwhm_deg ? in : ex;
            q.X += binX[static_cast<size_t>(k)];
            q.Y += binFlux[static_cast<size_t>(k)];
            q.Z += binZ[static_cast<size_t>(k)];
        }
        r.colorInside = colorimetry::chromaticity(in);
        r.colorOutside = colorimetry::chromaticity(ex);
    }

    // 照度 [lx] = セルの光束 [lm] / セル面積 [m²]
    const double cw = 2.0 * s.target.half_mm / cells;     // [mm]
    const double area_m2 = (cw * 1.0e-3) * (cw * 1.0e-3);
    double mn = 0.0, mx = 0.0, sum = 0.0;
    for (size_t c = 0; c < cellFlux.size(); ++c) {
        const double e = cellFlux[c] / area_m2;
        r.illuminance_lx[c] = e;
        sum += e;
        if (c == 0) { mn = mx = e; }
        else { mn = std::min(mn, e); mx = std::max(mx, e); }
    }
    const size_t nc = cellFlux.size();
    r.illumAvg_lx = sum / static_cast<double>(nc);
    r.illumMin_lx = mn;
    r.illumMax_lx = mx;
    r.illumCenter_lx = r.illuminance_lx[static_cast<size_t>(cells / 2) * cells
                                       + static_cast<size_t>(cells / 2)];
    r.uniformityMinAvg = (r.illumAvg_lx > 0.0) ? mn / r.illumAvg_lx : 0.0;
    // セルあたり平均 10 本を切ると min/avg は統計誤差の方が大きくなる
    r.uniformityValid = (r.illumAvg_lx > 0.0)
                     && (r.raysOnTarget >= static_cast<long long>(10 * nc));

    r.valid = true;
    return r;
}

} // namespace illum
} // namespace ofd
