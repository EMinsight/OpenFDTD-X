// ArrayBeam.cpp
#include "ArrayBeam.h"
#include "Fft.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <thread>

namespace ofd {
namespace acoustics {
namespace ultrasound {

namespace {

const double kPi = 3.14159265358979323846;
const double kLn2 = 0.69314718055994530942;
typedef std::complex<double> Cplx;

Cplx unit(double phase) { return Cplx(std::cos(phase), std::sin(phase)); }

struct Path { double d, sinB, gain; std::vector<double> tx; double rx; };

} // namespace

ArrayBeam::ArrayBeam(const ArrayBeamInput &in) : m_in(in)
{
    const Medium &m = in.medium;
    const auto in_ = [](double v, double lo, double hi) { return v >= lo && v <= hi; };
    if (!in_(in.elements, 2, 1024) || !(in.pitch_m > 0.0) || !(in.radius_m >= 0.0)
        || !(in.frequency_Hz > 0.0) || !in_(in.bandwidth, 0.02, 1.5) || !(in.focus_m > 0.0)
        || !in_(in.steer_deg, -60.0, 60.0) || !(m.c > 0.0) || !(m.alpha0_dBcmMHz >= 0.0)
        || !in_(in.planeWaves, 0, 201) || !in_(in.planeMax_deg, 0.0, 45.0)
        || !std::isfinite(in.pitch_m * in.elements + in.focus_m + in.radius_m))
        return;
    // コンベックスの両端が 90° を越えるもの、桁違いに大きい開口は受け付けない
    if (in.radius_m > 0.0 && in.pitch_m * in.elements > kPi * in.radius_m) return;
    if (in.pitch_m * in.elements > 4000.0 * wavelength_m()) return;
    for (int i = 0; i < in.elements; ++i) {
        const double s = (i - 0.5 * (in.elements - 1)) * in.pitch_m;
        const double a = in.radius_m > 0.0 ? s / in.radius_m : 0.0;
        Element e;
        e.nx = std::sin(a);
        e.nz = std::cos(a);
        e.x = in.radius_m > 0.0 ? in.radius_m * e.nx : s;
        e.z = in.radius_m > 0.0 ? in.radius_m * (e.nz - 1.0) : 0.0;
        e.w = in.hanning ? 0.5 - 0.5 * std::cos(2.0 * kPi * (i + 0.5) / in.elements) : 1.0;
        m_el.push_back(e);
    }
    m_ux = std::sin(in.steer_deg * kPi / 180.0);
    m_uz = std::cos(in.steer_deg * kPi / 180.0);
    m_ok = true;
}

double ArrayBeam::aperture_m() const
{
    if (!m_ok) return 0.0;
    const double w = m_in.pitch_m * m_in.elements;
    return m_in.radius_m > 0.0 ? 2.0 * m_in.radius_m * std::sin(0.5 * w / m_in.radius_m) : w;
}

void ArrayBeam::point(double range, double s, double *x, double *z) const
{
    *x = range * m_ux + s * m_uz;
    *z = range * m_uz - s * m_ux;
}

EchoEnvelope ArrayBeam::echo(double range, double x, double z) const
{
    EchoEnvelope out;
    if (!m_ok || !(range > 0.0) || !(z > 0.0)) return out;
    const double c = m_in.medium.c, f0 = m_in.frequency_Hz;
    const double half = 0.5 * m_in.bandwidth * f0;
    const double fLo = std::max(f0 - 3.0 * half, 0.02 * f0), fHi = f0 + 3.0 * half;

    // 送信の波面の向き (平面波のとき)
    std::vector<double> dirs;
    if (m_in.planeWaves >= 2) {
        for (int j = 0; j < m_in.planeWaves; ++j)
            dirs.push_back((m_in.steer_deg + m_in.planeMax_deg
                            * (2.0 * j / (m_in.planeWaves - 1) - 1.0)) * kPi / 180.0);
    } else if (!m_in.txFocus) {
        dirs.push_back(m_in.steer_deg * kPi / 180.0);
    }
    const double px = range * m_ux, pz = range * m_uz;
    const double fx = m_in.focus_m * m_ux, fz = m_in.focus_m * m_uz;
    const double rr = m_in.rxDynamic ? range : m_in.focus_m;

    std::vector<Path> path;
    double tMin = 1e300, tMax = -1e300, rMin = 1e300, rMax = -1e300;
    for (const Element &e : m_el) {
        const double dx = x - e.x, dz = z - e.z, d = std::sqrt(dx * dx + dz * dz);
        const double cosB = (dx * e.nx + dz * e.nz) / d;
        if (!(cosB > 0.0) || !(e.w > 0.0)) continue;    // 素子の裏側
        Path p;
        p.d = d;
        p.sinB = std::sqrt(std::max(0.0, 1.0 - cosB * cosB));
        p.gain = e.w * cosB / d;
        if (dirs.empty())
            p.tx.push_back(d - std::hypot(fx - e.x, fz - e.z) + m_in.focus_m);
        for (double a : dirs) {
            const double ux = std::sin(a), uz = std::cos(a);
            // 画像の点 P に届く時刻を、どの角度の平面波でも |P| にそろえて足す
            const double shift = m_in.planeWaves >= 2 ? range - (px * ux + pz * uz) : 0.0;
            p.tx.push_back(d + e.x * ux + e.z * uz + shift);
        }
        p.rx = d - std::hypot(rr * m_ux - e.x, rr * m_uz - e.z) + rr;
        for (double t : p.tx) { tMin = std::min(tMin, t); tMax = std::max(tMax, t); }
        rMin = std::min(rMin, p.rx);
        rMax = std::max(rMax, p.rx);
        path.push_back(p);
    }
    if (path.empty()) return out;

    const double margin = 4.0 * kLn2 / (kPi * half) * c;         // 往復の経路の長さで
    const double start = tMin + rMin - margin;
    const double span = (tMax - tMin) + (rMax - rMin) + 2.0 * margin;
    const int nf = std::max(16, static_cast<int>(std::ceil((fHi - fLo) * span * 1.05 / c)) + 1);
    const double df = (fHi - fLo) / (nf - 1);
    const double k0 = 2.0 * kPi * fLo / c, dk = 2.0 * kPi * df / c;

    std::vector<double> alpha(nf), shape(nf);
    for (int i = 0; i < nf; ++i) {
        const double f = fLo + i * df, u = (f - f0) / half;
        shape[i] = std::exp(-kLn2 * u * u);
        alpha[i] = m_in.absorption ? attenuation_Np_per_m(m_in.medium, f) : 0.0;
    }
    std::vector<Cplx> tx(nf), rx(nf);
    for (const Path &p : path) {
        std::vector<Cplx> ph, st;
        for (double t : p.tx) { ph.push_back(unit(-k0 * (t - tMin))); st.push_back(unit(-dk * (t - tMin))); }
        Cplx pr = unit(-k0 * (p.rx - rMin));
        const Cplx sr = unit(-dk * (p.rx - rMin));
        const double q = 0.5 * m_in.pitch_m * p.sinB;
        for (int i = 0; i < nf; ++i) {
            const double v = q * (k0 + i * dk);
            const double g = p.gain * (v > 1e-6 ? std::sin(v) / v : 1.0) * std::exp(-alpha[i] * p.d);
            Cplx sum(0.0, 0.0);
            for (size_t j = 0; j < ph.size(); ++j) { sum += ph[j]; ph[j] *= st[j]; }
            tx[i] += g * sum;
            rx[i] += g * pr;
            pr *= sr;
        }
    }
    const size_t n = nextPowerOfTwo(static_cast<size_t>(4 * nf));
    std::vector<Cplx> s(n);
    double p0 = 0.0, p1 = 0.0;
    for (int i = 0; i < nf; ++i) {
        s[i] = shape[i] * tx[i] * rx[i] * unit(-(k0 + i * dk) * margin);
        const double w = std::norm(s[i]);
        p0 += w;
        p1 += w * (fLo + i * df);
    }
    if (p0 > 0.0) out.centroid_Hz = p1 / p0;
    fftInverse(s);
    // 1 標本 = c/(N df) の往復の経路 = その半分の深さ
    const double step = c / (static_cast<double>(n) * df);
    out.step_m = 0.5 * step;
    out.depth0_m = 0.5 * start;
    const size_t keep = std::min(n, static_cast<size_t>(span / step) + 1);
    out.amp.resize(keep);
    size_t top = 0;
    for (size_t i = 0; i < keep; ++i) {
        out.amp[i] = std::abs(s[i]) * static_cast<double>(n) * df;
        if (out.amp[i] > out.amp[top]) top = i;
    }
    // ピークは標本の間を放物線で補う
    double shift = 0.0;
    out.peak = out.amp[top];
    if (top > 0 && top + 1 < keep) {
        const double a = out.amp[top - 1], b = out.amp[top], e = out.amp[top + 1];
        const double bend = a - 2.0 * b + e;
        if (bend < 0.0) {
            shift = 0.5 * (a - e) / bend;
            out.peak = b - 0.25 * (a - e) * shift;
        }
    }
    out.peakDepth_m = out.depth0_m + (static_cast<double>(top) + shift) * out.step_m;
    return out;
}

double ArrayBeam::lateralWidth(double range) const
{
    if (!m_ok || !(range > 0.0)) return 0.0;
    const double D = aperture_m();
    const double h = std::max(wavelength_m() * range / D / 8.0, D / 80.0);
    const auto at = [&](double s) {
        double x, z;
        point(range, s, &x, &z);
        return echo(range, x, z).peak;
    };
    const double top = at(0.0);
    if (!(top > 0.0)) return 0.0;
    double width = 0.0;
    for (int side = -1; side <= 1; side += 2) {
        double prev = top;
        bool found = false;
        for (int i = 1; i <= 400 && !found; ++i) {
            const double v = at(side * i * h);
            if (v <= 0.5 * top) {
                width += h * (i - 1 + (prev - 0.5 * top) / (prev - v));
                found = true;
            }
            prev = v;
        }
        if (!found) return 0.0;
    }
    return width;
}

double ArrayBeam::axialWidth(double range) const
{
    double x, z;
    point(range, 0.0, &x, &z);
    const EchoEnvelope e = echo(range, x, z);
    if (!(e.peak > 0.0)) return 0.0;
    const int n = static_cast<int>(e.amp.size());
    const int top = static_cast<int>(std::max_element(e.amp.begin(), e.amp.end()) - e.amp.begin());
    double width = 0.0;
    for (int side = -1; side <= 1; side += 2) {
        int i = top;
        while (i >= 0 && i < n && e.amp[i] > 0.5 * e.peak) i += side;
        if (i < 0 || i >= n) return 0.0;
        width += std::abs(i - side - top) + (e.amp[i - side] - 0.5 * e.peak) / (e.amp[i - side] - e.amp[i]);
    }
    return width * e.step_m;
}

std::vector<double> ArrayBeam::gratingAngles() const
{
    std::vector<double> out;
    if (!m_ok || m_in.radius_m > 0.0) return out;
    const double g = wavelength_m() / m_in.pitch_m;
    for (int m = -50; m <= 50; ++m) {
        const double s = m_ux + m * g;
        if (m != 0 && std::fabs(s) <= 1.0) out.push_back(std::asin(s) * 180.0 / kPi);
    }
    return out;
}

BeamPattern beamPattern(const ArrayBeam &beam, double range, int points)
{
    BeamPattern out;
    if (!beam.valid() || points < 3) return out;
    std::vector<double> v(points);
    const int threads = 8;
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
        pool.push_back(std::thread([&, t] {
            for (int i = t; i < points; i += threads) {
                const double a = (180.0 * (i + 0.5) / points - 90.0) * kPi / 180.0;
                v[i] = beam.echo(range, range * std::sin(a), range * std::cos(a)).peak;
            }
        }));
    for (std::thread &t : pool) t.join();
    const int top = static_cast<int>(std::max_element(v.begin(), v.end()) - v.begin());
    if (!(v[top] > 0.0)) return out;
    for (int i = 0; i < points; ++i) {
        out.angle_deg.push_back(180.0 * (i + 0.5) / points - 90.0);
        out.level_dB.push_back(20.0 * std::log10(std::max(v[i] / v[top], 1e-10)));
    }
    // 主ローブの端 = −12 dB より下で最初に谷になる所
    double best = 0.0;
    for (int side = -1; side <= 1; side += 2) {
        int i = top;
        while (i + side >= 0 && i + side < points
               && !(v[i] < 0.25 * v[top] && v[i + side] > v[i])) i += side;
        for (; i >= 0 && i < points; i += side)
            if (v[i] > best && i + side >= 0 && i + side < points) {
                best = v[i];
                out.sidelobeAngle_deg = out.angle_deg[i];
                out.hasSidelobe = true;
            }
    }
    if (out.hasSidelobe) out.sidelobe_dB = 20.0 * std::log10(best / v[top]);
    return out;
}

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
