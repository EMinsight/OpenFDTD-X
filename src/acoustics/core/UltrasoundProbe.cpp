// UltrasoundProbe.cpp
#include "UltrasoundProbe.h"

#include <cmath>

namespace ofd {
namespace acoustics {
namespace ultrasound {

namespace {
const double kPi = 3.14159265358979323846;
const double kDeg = 180.0 / kPi;
const double kHalfPowerArg = 1.61634;      // 2J1(x)/x = 1/√2

// 円形平板の指向性 2J₁(x)/x。J₁ は積分表示を台形則で (周期関数なので急速に収束する)
double pistonDirectivity(double x)
{
    if (x < 1e-4) return 1.0;
    const int n = 32 + int(2.0 * x);
    double s = 0.0;
    for (int i = 0; i < n; ++i) {
        const double t = 2.0 * kPi * i / n;
        s += std::cos(t - x * std::sin(t));
    }
    return 2.0 * s / (n * x);
}

double totalAbsorption(const ParametricInput &in)
{
    return 2.0 * in.alphaPrimary_NpPerM - in.alphaDifference_NpPerM;
}
} // namespace

double pistonNearField(double D, double lambda)
{
    if (!(D > lambda) || !(lambda > 0.0)) return 0.0;
    return (D * D - lambda * lambda) / (4.0 * lambda);
}

double pistonPulseEchoHalfAngle(double D, double lambda)
{
    if (!(D > 0.0) || !(lambda > 0.0)) return 0.0;
    const double s = kHalfPowerArg * lambda / (kPi * D);
    return s >= 1.0 ? 90.0 : std::asin(s) * kDeg;
}

double pistonAxial(double D, double lambda, double z)
{
    if (!(D > 0.0) || !(lambda > 0.0) || !(z >= 0.0)) return 0.0;
    const double a = 0.5 * D;
    // √(z²+a²) − z を桁落ちしない形で
    const double path = a * a / (std::sqrt(z * z + a * a) + z);
    return 2.0 * std::fabs(std::sin(kPi * path / lambda));
}

double flatBottomHoleEcho(double D, double d, double lambda, double alpha, double z)
{
    if (!(D > 0.0) || !(d > 0.0)) return 0.0;
    const double p = pistonAxial(D, lambda, z);
    return p * p * (d / D) * (d / D) * std::exp(-2.0 * alpha * z);
}

double flatBottomHoleScan(double D, double d, double lambda, double alpha, double z, double offset)
{
    if (!(D > 0.0) || !(d > 0.0) || !(lambda > 0.0) || !(z > 0.0)) return 0.0;
    const double R0 = std::hypot(z, offset);
    const int nr = 16, na = 32;
    double re = 0.0, im = 0.0, area = 0.0;
    for (int i = 0; i < nr; ++i)
        for (int j = 0; j < na; ++j) {
            const double r = 0.5 * d * (i + 0.5) / nr, q = 2.0 * kPi * (j + 0.5) / na;
            const double rho = std::hypot(offset + r * std::cos(q), r * std::sin(q)), R = std::hypot(z, rho);
            const double g = pistonDirectivity(kPi * D * rho / (lambda * R)) * z / R;
            const double w = r * g * g * std::exp(-2.0 * alpha * (R - z)), ph = 4.0 * kPi / lambda * (R - R0);
            re += w * std::cos(ph);
            im -= w * std::sin(ph);
            area += r;
        }
    return flatBottomHoleEcho(D, d, lambda, alpha, z) * std::hypot(re, im) / area;
}

double backWallEcho(double D, double lambda, double alpha, double z)
{
    return pistonAxial(D, lambda, 2.0 * z) * std::exp(-2.0 * alpha * z);
}

double mechanicalIndex(double pressure, double frequency, double depth)
{
    if (!(frequency > 0.0)) return 0.0;
    const double f = frequency * 1e-6;
    return pressure * 1e-6 * std::pow(10.0, -0.3 * f * depth * 100.0 / 20.0) / std::sqrt(f);
}

double softTissueThermalIndex(double power, double aperture, double frequency)
{
    if (!(aperture > 0.0)) return 0.0;
    return power * 1e3 * std::fmin(1.0, 0.01 / aperture) * frequency * 1e-6 / 210.0;
}

double wedgeAngle(double refracted, double cWedge, double cMaterial)
{
    if (!(cWedge > 0.0) || !(cMaterial > 0.0) || !(refracted >= 0.0 && refracted <= 90.0)) return -1.0;
    const double s = std::sin(refracted / kDeg) * cWedge / cMaterial;
    return s > 1.0 ? -1.0 : std::asin(s) * kDeg;
}

double tofdTime(double separation, double depth, double c)
{
    return c > 0.0 ? 2.0 * std::hypot(0.5 * separation, depth) / c : 0.0;
}

double tofdDeadZone(double separation, double pulse, double c)
{
    const double q = c * pulse;
    return std::sqrt(0.25 * q * q + 0.5 * separation * q);
}

double parametricDirectivity(const ParametricInput &in, double theta)
{
    const double at = totalAbsorption(in);
    if (!(at > 0.0) || !(in.c > 0.0)) return 0.0;
    const double s = std::sin(0.5 * theta / kDeg);
    const double u = 2.0 * (2.0 * kPi * in.difference_Hz / in.c) * s * s / at;
    return 1.0 / std::sqrt(1.0 + u * u);
}

ParametricResult parametricArray(const ParametricInput &in)
{
    ParametricResult r;
    const double at = totalAbsorption(in);
    if (!(in.primary_Hz > 0.0) || !(in.difference_Hz > 0.0) || !(in.difference_Hz < in.primary_Hz)
        || !(in.area_m2 > 0.0) || !(in.pressure_Pa > 0.0) || !(at > 0.0) || !(in.rho > 0.0)
        || !(in.c > 0.0) || !(in.beta > 0.0))
        return r;
    const double w = 2.0 * kPi * in.difference_Hz, kd = w / in.c;
    const double k1 = 2.0 * kPi * in.primary_Hz / in.c;
    // 仮想音源 (β/ρ²c⁴) ∂(p²)/∂t の差の周波数の成分 p1 p2 を、音束に沿って e^{−α_T z} で積分
    r.pressureAt1m_Pa = in.beta * w * w * in.pressure_Pa * in.pressure_Pa * in.area_m2
                      / (4.0 * kPi * in.rho * std::pow(in.c, 4) * at);
    const double s2 = at / (2.0 * kd);
    r.halfPowerHalfAngle_deg = s2 >= 1.0 ? 180.0 : 2.0 * std::asin(std::sqrt(s2)) * kDeg;
    r.arrayLength_m = 1.0 / at;
    r.rayleigh_m = in.area_m2 * in.primary_Hz / in.c;
    r.goldberg = in.beta * in.pressure_Pa / (in.rho * in.c * in.c) * k1 / in.alphaPrimary_NpPerM;
    r.valid = true;
    return r;
}

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
