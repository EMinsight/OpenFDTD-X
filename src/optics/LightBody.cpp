// LightBody.cpp — TIR レンズと導光板の形 (詳細は .h)
#include "LightBody.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace illum {

namespace {
const double kPi = 3.14159265358979323846;
const int kNodes = 96;              // 全反射面の分割数 (法線は節点の厳密値を補間)

LightVec unit(double x, double y, double z)
{
    const double n = std::sqrt(x * x + y * y + z * z);
    return { x / n, y / n, z / n };
}

// a t² + 2 b t + c = 0 の根 (小さい順)。根の数を返す
int roots(double a, double b, double c, double t[2])
{
    if (std::fabs(a) < 1.0e-14) {
        if (std::fabs(b) < 1.0e-14) return 0;
        t[0] = -0.5 * c / b;
        return 1;
    }
    const double disc = b * b - a * c;
    if (disc < 0.0) return 0;
    const double q = -(b + (b >= 0.0 ? 1.0 : -1.0) * std::sqrt(disc));
    t[0] = q / a;
    if (q == 0.0) return 1;
    t[1] = c / q;
    if (t[0] > t[1]) std::swap(t[0], t[1]);
    return 2;
}
} // namespace

double fresnelUnpolarized(double cosI, double n1, double n2, double *cosT)
{
    const double ci = std::min(1.0, std::max(0.0, cosI));
    const double s2 = (n1 / n2) * (n1 / n2) * (1.0 - ci * ci);
    if (s2 >= 1.0) { if (cosT) *cosT = 0.0; return 1.0; }
    const double ct = std::sqrt(1.0 - s2);
    if (cosT) *cosT = ct;
    const double rs = (n1 * ci - n2 * ct) / (n1 * ci + n2 * ct);
    const double rp = (n2 * ci - n1 * ct) / (n2 * ci + n1 * ct);
    return 0.5 * (rs * rs + rp * rp);
}

double cauchyIndex(double nd, double abbe, double lambda_nm)
{
    if (!(abbe > 0.0) || !(lambda_nm > 0.0)) return nd;
    const auto q = [](double nm) { return 1.0e6 / (nm * nm); };
    const double b = (nd - 1.0) / abbe / (q(486.13) - q(656.27));
    return nd + b * (q(lambda_nm) - q(587.56));
}

double fresnelPolarized(const LightField &e, const LightVec &d, const LightVec &n, double n1,
                        double n2, LightField *refl, LightField *refr, LightVec *dr, LightVec *dt)
{
    using cplx = std::complex<double>;
    const auto cross = [](const LightVec &a, const LightVec &b) {
        return LightVec{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    };
    const double ci = std::min(1.0, std::max(0.0, d.x * n.x + d.y * n.y + d.z * n.z));
    const double q = n1 / n2, s2 = q * q * (1.0 - ci * ci);
    // 全反射では cosθt が純虚数 (媒質の外で減衰する側の符号)
    const cplx ct = s2 < 1.0 ? cplx(std::sqrt(1.0 - s2), 0.0) : cplx(0.0, std::sqrt(s2 - 1.0));
    LightVec s = cross(d, n);
    double len = std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
    if (len < 1e-9) {               // 垂直入射: 面内のどの向きでもよい
        s = std::fabs(d.x) < 0.9 ? cross(d, { 1, 0, 0 }) : cross(d, { 0, 1, 0 });
        len = std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
    }
    s = { s.x / len, s.y / len, s.z / len };
    *dr = { d.x - 2 * ci * n.x, d.y - 2 * ci * n.y, d.z - 2 * ci * n.z };
    const double k = ct.real() - q * ci;
    *dt = { q * d.x + k * n.x, q * d.y + k * n.y, q * d.z + k * n.z };
    // p の向きは s × 進行方向 (反射・屈折でそれぞれの向きに付け替える)
    const LightVec pi = cross(s, d), pr = cross(s, *dr), pt = cross(s, *dt);
    const cplx es = e.x * s.x + e.y * s.y + e.z * s.z;
    const cplx ep = e.x * pi.x + e.y * pi.y + e.z * pi.z;
    const cplx rs = (n1 * ci - n2 * ct) / (n1 * ci + n2 * ct);
    const cplx rp = (n2 * ci - n1 * ct) / (n2 * ci + n1 * ct);
    const cplx ts = 2.0 * n1 * ci / (n1 * ci + n2 * ct), tp = 2.0 * n1 * ci / (n2 * ci + n1 * ct);
    const auto put = [](LightField *o, const cplx &a, const LightVec &u, const cplx &b,
                        const LightVec &v) {
        const double m = std::sqrt(std::norm(a) + std::norm(b));
        if (!(m > 0.0)) { *o = LightField(); return; }
        *o = { (a * u.x + b * v.x) / m, (a * u.y + b * v.y) / m, (a * u.z + b * v.z) / m };
    };
    put(refl, rs * es, s, rp * ep, pr);
    if (s2 >= 1.0) { *refr = LightField(); return 1.0; }
    put(refr, ts * es, s, tp * ep, pt);
    return (std::norm(rs * es) + std::norm(rp * ep)) / (std::norm(es) + std::norm(ep));
}

// ── TIR レンズ ─────────────────────────────────────────────────────────────
TirLensShape::TirLensShape(const TirLens &l) : m_l(l)
{
    const double n = l.index, a = l.cavityRadius_mm, h = l.cavityHeight_mm;
    if (!(n > 1.0) || !(n < 4.0) || !(a > 0.0) || !(h > 0.0) || !(l.baseRadius_mm > a))
        return;
    // 天井の縁 = 双曲面が r = a に達する角度。r は θ とともに単調に増える
    double lo = 0.0, hi = std::acos(1.0 / n);
    for (int i = 0; i < 200; ++i) {
        const double m = 0.5 * (lo + hi);
        const double den = n * std::cos(m) - 1.0;
        if (den > 0.0 && h * (n - 1.0) * std::sin(m) < a * den) lo = m; else hi = m;
    }
    m_edge = 0.5 * (lo + hi);
    m_wall = a * std::cos(m_edge) / std::sin(m_edge);
    const double L0 = l.baseRadius_mm - a;
    for (int i = 0; i <= kNodes; ++i) {
        const double th = 0.5 * kPi + (m_edge - 0.5 * kPi) * i / kNodes;
        const double s = std::sin(th), c = i ? std::cos(th) : 0.0;
        const double sp = c / n, cp = std::sqrt(1.0 - sp * sp);
        const double L = (a + n * L0 - a / s + n * a * c / s) / (n - c);
        const double m = std::sqrt(cp * cp + (1.0 - sp) * (1.0 - sp));
        m_outer.push_back({ a + L * cp, a * c / s + L * sp, cp / m, (sp - 1.0) / m });
    }
    m_H = m_outer.back().z;
    m_R = m_outer.back().r;
    m_valid = std::isfinite(m_H) && std::isfinite(m_R) && m_H > m_wall;
}

bool TirLensShape::insideParaboloid(double f) const
{
    for (const Node &p : m_outer)
        if (p.r * p.r >= 4.0 * f * (p.z + f)) return false;
    return true;
}

bool TirLensShape::hit(const LightVec &o, const LightVec &d, double tMin, LightHit *h) const
{
    // 出射面より上・底より下で離れていく光線は当たらない
    if ((o.z > m_H && d.z >= 0.0) || (o.z < 0.0 && d.z <= 0.0)) return false;
    double best = 1.0e300;
    const auto take = [&](double t, const LightVec &n) {
        if (t > tMin && t < best) { best = t; h->normal = n; }
    };
    const double a = m_l.cavityRadius_mm, n = m_l.index;
    const double A = d.x * d.x + d.y * d.y, B = o.x * d.x + o.y * d.y;
    const double C = o.x * o.x + o.y * o.y;
    double t[2];
    if (std::fabs(d.z) > 1.0e-14) {
        const double tb = -o.z / d.z, tt = (m_H - o.z) / d.z;
        const double rb = C + tb * (2.0 * B + tb * A), rt = C + tt * (2.0 * B + tt * A);
        const double Rb = m_l.baseRadius_mm;
        if (rb >= a * a && rb <= Rb * Rb) take(tb, { 0.0, 0.0, -1.0 });
        if (rt <= m_R * m_R) take(tt, { 0.0, 0.0, 1.0 });
    }
    // 空洞の側面
    for (int i = 0, k = roots(A, B, C - a * a, t); i < k; ++i) {
        const double z = o.z + t[i] * d.z;
        if (z >= 0.0 && z <= m_wall)
            take(t[i], unit(-(o.x + t[i] * d.x), -(o.y + t[i] * d.y), 0.0));
    }
    // 空洞の天井: |p| = n z − (n−1) h
    const double g = (n - 1.0) * m_l.cavityHeight_mm, w = n * o.z - g;
    for (int i = 0, k = roots(A + d.z * d.z - n * n * d.z * d.z,
                              B + o.z * d.z - n * d.z * w,
                              C + o.z * o.z - w * w, t); i < k; ++i) {
        const LightVec p = { o.x + t[i] * d.x, o.y + t[i] * d.y, o.z + t[i] * d.z };
        if (n * p.z < g || p.x * p.x + p.y * p.y > a * a) continue;
        const double rho = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
        take(t[i], unit(p.x / rho, p.y / rho, p.z / rho - n));
    }
    // 全反射面 (円錐の帯の並び)
    for (size_t i = 1; i < m_outer.size(); ++i) {
        const Node &p = m_outer[i - 1], &q = m_outer[i];
        const double m = (q.r - p.r) / (q.z - p.z), r0 = p.r + m * (o.z - p.z), mz = m * d.z;
        for (int j = 0, k = roots(A - mz * mz, B - r0 * mz, C - r0 * r0, t); j < k; ++j) {
            const double z = o.z + t[j] * d.z;
            if (!(t[j] > tMin) || t[j] >= best || z < p.z || z > q.z || r0 + mz * t[j] <= 0.0)
                continue;
            const double x = o.x + t[j] * d.x, y = o.y + t[j] * d.y;
            const double r = std::sqrt(x * x + y * y), u = (z - p.z) / (q.z - p.z);
            const double nr = p.nr + u * (q.nr - p.nr), nz = p.nz + u * (q.nz - p.nz);
            // 補間した法線と帯の法線で表裏が食い違うほど浅い入射では帯の方を使う
            const double dr = (x * d.x + y * d.y) / r;
            const bool same = (dr * nr + d.z * nz) * (dr - m * d.z) > 0.0;
            take(t[j], same ? unit(x / r * nr, y / r * nr, nz) : unit(x / r, y / r, -m));
        }
    }
    h->t = best;
    h->face = LightFace::Refract;
    h->side = 0;
    return best < 1.0e300;
}

// ── 導光板 ─────────────────────────────────────────────────────────────────
LightGuideShape::LightGuideShape(const LightGuide &g) : m_g(g)
{
    const auto unitRange = [](double v) { return v >= 0.0 && v <= 1.0; };
    m_valid = g.index > 1.0 && g.index < 4.0 && g.length_mm > 0.0 && g.width_mm > 0.0
           && g.thickness_mm > 0.0 && g.gap_mm > 1.0e-6 && g.leds >= 1
           && g.dotStart > 0.0 && g.dotStart <= 1.0 && g.dotEnd > 0.0 && g.dotEnd <= 1.0
           && unitRange(g.dotReflectance) && unitRange(g.sheetReflectance);
}

double LightGuideShape::dotCoverage(double x_mm) const
{
    const double u = std::min(1.0, std::max(0.0, x_mm / m_g.length_mm + 0.5));
    return 1.0 / ((1.0 - u) / m_g.dotStart + u / m_g.dotEnd);
}

bool LightGuideShape::hit(const LightVec &o, const LightVec &d, double tMin,
                          LightHit *h) const
{
    const double lo[3] = { -0.5 * m_g.length_mm, -0.5 * m_g.width_mm, 0.0 };
    const double hi[3] = { 0.5 * m_g.length_mm, 0.5 * m_g.width_mm, m_g.thickness_mm };
    const double oo[3] = { o.x, o.y, o.z }, dd[3] = { d.x, d.y, d.z };
    double tin = -1.0e300, tout = 1.0e300;
    int sin = -1, sout = -1;
    for (int k = 0; k < 3; ++k) {
        if (std::fabs(dd[k]) < 1.0e-300) {
            if (oo[k] < lo[k] || oo[k] > hi[k]) { tout = -1.0e300; break; }
            continue;
        }
        const double t0 = (lo[k] - oo[k]) / dd[k], t1 = (hi[k] - oo[k]) / dd[k];
        const bool up = dd[k] > 0.0;
        if ((up ? t0 : t1) > tin)  { tin = up ? t0 : t1;  sin = 2 * k + (up ? 0 : 1); }
        if ((up ? t1 : t0) < tout) { tout = up ? t1 : t0; sout = 2 * k + (up ? 1 : 0); }
    }
    double best = 1.0e300;
    int side = -1;
    if (tin < tout) {
        if (tin > tMin) { best = tin; side = sin; }
        else if (tout > tMin) { best = tout; side = sout; }
    }
    h->face = LightFace::Refract;
    if (side >= 0) {
        double n[3] = { 0.0, 0.0, 0.0 };
        n[side / 2] = side % 2 ? 1.0 : -1.0;
        h->normal = { n[0], n[1], n[2] };
        // 底面へ内側から当たるときだけドットがある
        if (side == GuideBottom && d.z < 0.0) h->face = LightFace::Dots;
    }
    if (m_g.sheetReflectance > 0.0 && std::fabs(d.z) > 1.0e-14) {
        const double t = (-kSheetGap_mm - o.z) / d.z;
        if (t > tMin && t < best && std::fabs(o.x + t * d.x) <= hi[0]
            && std::fabs(o.y + t * d.y) <= hi[1]) {
            best = t;
            side = GuideBottom;
            h->normal = { 0.0, 0.0, 1.0 };
            h->face = LightFace::Sheet;
        }
    }
    h->t = best;
    h->side = side;
    return best < 1.0e300;
}

} // namespace illum
} // namespace ofd
