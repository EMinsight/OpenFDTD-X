// SphericalHead.cpp — 剛な球の HRTF
#include "SphericalHead.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace acoustics {

namespace {
const double kPi = 3.14159265358979323846;
}

std::complex<double> SphericalHead::response(double freqHz, double cosAngle) const
{
    typedef std::complex<double> C;
    const double x = 2.0 * kPi * freqHz * radius / soundSpeed;
    const double mu = std::min(std::max(cosAngle, -1.0), 1.0);
    if (!(x > 1e-6)) return C(1.0, 0.0);
    // h⁽²⁾ = j − i y。上向きの漸化式で足りる (y が支配的になるので桁落ちしない)
    const C j(0.0, 1.0);
    C h0 = C(std::sin(x) / x, std::cos(x) / x);                                     // h_0
    C h1 = C(std::sin(x) / (x * x) - std::cos(x) / x, std::cos(x) / (x * x) + std::sin(x) / x);
    double p0 = 1.0, p1 = mu;
    C sum = -j / (x * x * (-h1));                                                    // h_0' = −h_1
    C phase = j;
    for (int m = 1; m < 2000; ++m) {
        const C d = h0 - double(m + 1) / x * h1;                                     // h_m'
        const C term = double(2 * m + 1) * phase * (-j) / (x * x * d);
        sum += term * p1;
        if (m > x && std::abs(term) < 1e-13) break;
        const C h2 = double(2 * m + 1) / x * h1 - h0;
        h0 = h1;
        h1 = h2;
        const double p2 = ((2 * m + 1) * mu * p1 - m * p0) / (m + 1);
        p0 = p1;
        p1 = p2;
        phase *= j;
    }
    return sum;
}

double SphericalHead::arrival(double cosAngle) const
{
    const double mu = std::min(std::max(cosAngle, -1.0), 1.0);
    return radius / soundSpeed * (mu >= 0.0 ? -mu : std::acos(mu) - 0.5 * kPi);
}

std::complex<double> SphericalHead::response(double freqHz, double cosAngle, double distance) const
{
    typedef std::complex<double> C;
    // h_m は次数とともに桁あふれするので、隣の次数との比 q_m = h_m/h_{m−1} だけを漸化式で追う。
    // 上向きで安定 (y が支配的)。0 Hz は極限として小さい x で代える
    const double x = std::max(2.0 * kPi * freqHz * radius / soundSpeed, 1e-4), z = x * distance / radius;
    const double mu = std::min(std::max(cosAngle, -1.0), 1.0);
    C qx(1.0 / x, 1.0), qz(1.0 / z, 1.0), ratio(1.0, 0.0), sum(0.0, 0.0);      // ratio = h_m(z)/h_m(x) を m = 0 で割ったもの
    double p0 = 1.0, p1 = mu;                                                        // P_m, P_{m+1}
    for (int m = 0; m < 20000; ++m) {
        const C term = double(2 * m + 1) * ratio / (double(m) / x - qx);
        sum += term * p0;
        if (m > x && std::abs(term) < 1e-10 * x) break;
        ratio *= qz / qx;
        const double odd = 2.0 * m + 3.0;
        qx = odd / x - 1.0 / qx;
        qz = odd / z - 1.0 / qz;
        const double p2 = (odd * mu * p1 - (m + 1) * p0) / (m + 2);
        p0 = p1;
        p1 = p2;
    }
    return -std::polar(1.0 / x, x) * sum;
}

double SphericalHead::arrival(double cosAngle, double r) const
{
    const double mu = std::min(std::max(cosAngle, -1.0), 1.0), a = radius;
    if (r * mu >= a) return (std::sqrt(r * r + a * a - 2.0 * r * a * mu) - r) / soundSpeed;
    // 接線で球に触れてから、表面に沿って回り込む
    return (std::sqrt(r * r - a * a) + a * (std::acos(mu) - std::acos(a / r)) - r) / soundSpeed;
}

void SphericalHead::earDirection(int ear, double out[3]) const
{
    const double a = earAzimuth_deg * kPi / 180.0;
    out[0] = std::cos(a);
    out[1] = ear == 0 ? std::sin(a) : -std::sin(a);
    out[2] = 0.0;
}

} // namespace acoustics
} // namespace ofd
