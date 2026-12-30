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

void SphericalHead::earDirection(int ear, double out[3]) const
{
    const double a = earAzimuth_deg * kPi / 180.0;
    out[0] = std::cos(a);
    out[1] = ear == 0 ? std::sin(a) : -std::sin(a);
    out[2] = 0.0;
}

} // namespace acoustics
} // namespace ofd
