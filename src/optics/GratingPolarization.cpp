// GratingPolarization.cpp — 回折次数ごとの効率と偏光の状態
#include "GratingPolarization.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace grating {

namespace {

const double kPi = 3.14159265358979323846;
const double kDeg = kPi / 180.0;

// 次数の進む向き (k / k0)。伝搬しなければ false
bool direction(const Setup &g, int m, int n, bool reflected, double k[3])
{
    const double t = g.nIn * std::sin(g.theta_deg * kDeg);
    k[0] = t * std::cos(g.phi_deg * kDeg) + (g.periodX_m > 0.0 ? m * g.lambda_m / g.periodX_m : 0.0);
    k[1] = t * std::sin(g.phi_deg * kDeg) + (g.periodY_m > 0.0 ? n * g.lambda_m / g.periodY_m : 0.0);
    const double e = reflected ? g.nIn : g.nOut;
    const double z = e * e - k[0] * k[0] - k[1] * k[1];
    if (!(z > 0.0)) return false;
    k[2] = reflected ? -std::sqrt(z) : std::sqrt(z);
    return true;
}

// k に対する s と p の単位ベクトル。面に垂直に進むときの s は y (orcwa の TE と同じ)
void basis(const double k[3], double s[3], double p[3])
{
    const double t = std::hypot(k[0], k[1]), len = std::hypot(t, k[2]);
    const bool normal = t <= 1e-9 * len;
    s[0] = normal ? 0.0 : -k[1] / t;
    s[1] = normal ? 1.0 : k[0] / t;
    s[2] = 0.0;
    p[0] = s[1] * k[2] / len;
    p[1] = -s[0] * k[2] / len;
    p[2] = (s[0] * k[1] - s[1] * k[0]) / len;
}

C dot(const C a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

} // namespace

State state(const Setup &g, const Response &a, bool reflected, double psi_deg)
{
    State o;
    double k[3], s[3], p[3];
    if (!direction(g, a.m, a.n, reflected, k)) return o;
    const double kzIn = g.nIn * std::cos(g.theta_deg * kDeg);
    if (!(kzIn > 0.0)) return o;
    o.propagates = true;
    basis(k, s, p);
    const double c = std::cos(psi_deg * kDeg), d = std::sin(psi_deg * kDeg);
    const C e[3] = { c * a.tm[0] + d * a.te[0], c * a.tm[1] + d * a.te[1], c * a.tm[2] + d * a.te[2] };
    o.s = dot(e, s);
    o.p = dot(e, p);
    const double ss = std::norm(o.s), pp = std::norm(o.p);
    o.efficiency = (ss + pp) * std::fabs(k[2]) / kzIn;
    o.angle_deg = std::atan2(std::hypot(k[0], k[1]), std::fabs(k[2])) / kDeg;
    o.azimuth_deg = o.angle_deg > 1e-7 ? std::atan2(k[1], k[0]) / kDeg : 0.0;
    if (ss + pp > 0.0) {
        const C x = std::conj(o.p) * o.s;
        o.axis_deg = 0.5 * std::atan2(2.0 * x.real(), pp - ss) / kDeg;
        o.ellipticity_deg = 0.5 * std::asin(std::min(std::max(2.0 * x.imag() / (ss + pp), -1.0), 1.0)) / kDeg;
    }
    return o;
}

double crossPolarized(const State &z, bool reflected, double psi_deg)
{
    const double c = std::cos(psi_deg * kDeg), d = std::sin(psi_deg * kDeg);
    // 直交する向き。反射では p の横の成分が折り返す
    const C x = reflected ? d * z.p + c * z.s : -d * z.p + c * z.s;
    const double all = std::norm(z.s) + std::norm(z.p);
    return all > 0.0 ? std::norm(x) / all : 0.0;
}

Ellipsometry ellipsometry(const Setup &g, const Response &zero)
{
    Ellipsometry o;
    const State p = state(g, zero, true, 0.0), s = state(g, zero, true, 90.0);
    if (!p.propagates || !(std::norm(s.s) > 0.0)) return o;
    const C rho = std::conj(p.p / s.s);
    o.valid = true;
    o.psi_deg = std::atan(std::abs(rho)) / kDeg;
    o.delta_deg = std::arg(rho) / kDeg;
    if (o.delta_deg < 0.0) o.delta_deg += 360.0;
    const double mix = std::norm(p.s) + std::norm(s.p);
    o.mixing = mix / (mix + std::norm(p.p) + std::norm(s.s));
    return o;
}

C dispersiveEpsilon(const std::vector<Pole> &poles, double freq_Hz)
{
    const double w = 2.0 * kPi * freq_Hz;
    C e(1.0, 0.0);
    if (!poles.empty()) e = poles.back().einf;    // orcwa と同じく最後の極の値
    for (const Pole &q : poles) {
        const C den(q.ce * q.ce - w * w, -q.be * w);
        if (std::abs(den) > 0.0) e += q.ae * q.ae / den;
    }
    return e;
}

} // namespace grating
} // namespace ofd
