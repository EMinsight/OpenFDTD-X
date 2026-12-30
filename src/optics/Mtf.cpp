// Mtf.cpp
#include "Mtf.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <utility>
#include <complex>

namespace ofd {
namespace optics {

namespace {
// MSVC は <cmath> だけでは円周率のマクロを定義しない (.claude/rules/cpp-qt.md)
const double kPi = 3.14159265358979323846;
} // namespace

double mtfCutoff_cyc_per_mm(double lambda_nm, double fNumber)
{
    if (!(lambda_nm > 0.0) || !(fNumber > 0.0)) return 0.0;
    // λ [nm] → [mm] にして 1/(λ·F#)
    return 1.0 / (lambda_nm * 1.0e-6 * fNumber);
}

double diffractionLimitedMtf(double nu_cyc_per_mm, double lambda_nm,
                             double fNumber)
{
    const double nc = mtfCutoff_cyc_per_mm(lambda_nm, fNumber);
    if (!(nc > 0.0)) return 0.0;
    if (nu_cyc_per_mm <= 0.0) return 1.0;
    if (nu_cyc_per_mm >= nc) return 0.0;
    // 2 つの単位円を 2r = ν/νc だけずらしたときの重なり面積 / 円の面積
    const double phi = std::acos(nu_cyc_per_mm / nc);
    return (2.0 / kPi) * (phi - std::cos(phi) * std::sin(phi));
}

double geometricMtf(const std::vector<double> &coord_mm, double nu_cyc_per_mm)
{
    if (coord_mm.empty()) return 0.0;
    if (nu_cyc_per_mm == 0.0) return 1.0;
    // MTF(ν) = |(1/N) Σ exp(−i2πν x)| — 交点分布の特性関数の絶対値。
    // ヒストグラムに刻まないので、ビン幅による誤差が入らない。
    double re = 0.0, im = 0.0;
    for (double x : coord_mm) {
        const double ph = -2.0 * kPi * nu_cyc_per_mm * x;
        re += std::cos(ph);
        im += std::sin(ph);
    }
    const double n = static_cast<double>(coord_mm.size());
    return std::sqrt(re * re + im * im) / n;
}

MtfCurve mtfCurve(const std::vector<double> &coord_mm, double lambda_nm,
                  double fNumber, int points)
{
    MtfCurve c;
    const double nc = mtfCutoff_cyc_per_mm(lambda_nm, fNumber);
    if (!(nc > 0.0) || points < 2) return c;
    c.nu.reserve(points);
    c.diffraction.reserve(points);
    if (!coord_mm.empty()) c.geometric.reserve(points);
    for (int i = 0; i < points; ++i) {
        const double nu = nc * static_cast<double>(i)
                              / static_cast<double>(points - 1);
        c.nu.push_back(nu);
        c.diffraction.push_back(diffractionLimitedMtf(nu, lambda_nm, fNumber));
        if (!coord_mm.empty())
            c.geometric.push_back(geometricMtf(coord_mm, nu));
    }
    return c;
}

namespace {

// 瞳を ±s ずらした重なりの上で exp(i2π[W(p+s) − W(p−s)]/λ) を積分する
// (1/π ∫∫、W = 0 なら回折限界 MTF)。v = sin t と置くと重なりの縁の平方根が
// 消えるので、t も u も Gauss–Legendre で速く収束する。
std::complex<double> pupilOverlap(const PupilOpd &opd, double lambda_mm,
                                  double s, bool alongY, int n)
{
    // Gauss–Legendre の節点と重み (Newton 法)。n は数通りなので覚えておく
    static thread_local std::map<int, std::vector<std::pair<double, double>>> cache;
    std::vector<std::pair<double, double>> &g = cache[n];
    if (g.empty()) {
        for (int i = 0; i < n; ++i) {
            double x = std::cos(kPi * (i + 0.75) / (n + 0.5)), dp = 1.0;
            for (int it = 0; it < 100; ++it) {
                double p0 = 1.0, p1 = x;
                for (int k = 2; k <= n; ++k) {
                    const double p2 = ((2 * k - 1) * x * p1 - (k - 1) * p0) / k;
                    p0 = p1;
                    p1 = p2;
                }
                dp = n * (x * p1 - p0) / (x * x - 1.0);
                const double dx = p1 / dp;
                x -= dx;
                if (std::fabs(dx) < 1e-15) break;
            }
            g.emplace_back(x, 2.0 / ((1.0 - x * x) * dp * dp));
        }
    }
    const double tMax = std::acos(s);        // sin tMax = √(1 − s²)
    std::complex<double> sum = 0.0;
    for (const auto &gt : g) {
        const double t = tMax * gt.first;
        const double v = std::sin(t);
        const double uMax = std::cos(t) - s;
        for (const auto &gu : g) {
            const double u = uMax * gu.first;
            double wp = 0.0, wm = 0.0;
            const bool ok = alongY
                ? opd(v, u + s, &wp) && opd(v, u - s, &wm)
                : opd(u + s, v, &wp) && opd(u - s, v, &wm);
            if (!ok) continue;               // 光の通らない所は振幅 0
            sum += gt.second * gu.second * uMax * std::cos(t)
                   * std::polar(1.0, 2.0 * kPi * (wp - wm) / lambda_mm);
        }
    }
    return sum * tMax / kPi;
}

} // namespace

AberratedMtf aberratedMtf(const PupilOpd &opd, double na, double lambda_nm,
                          bool alongY, int points, double maxFraction)
{
    AberratedMtf out;
    if (!opd || !(na > 0.0) || !(lambda_nm > 0.0) || points < 2
        || !(maxFraction > 0.0 && maxFraction <= 1.0)) return out;
    const double lambda_mm = lambda_nm * 1e-6;
    // 光の通る割合 (けられがあれば 1 より小さい)
    const double area = std::abs(pupilOverlap(opd, lambda_mm, 0.0, alongY, 64));
    if (!(area > 0.0)) return out;
    out.cutoff = 2.0 * na / lambda_mm;
    out.complete = true;
    for (int i = 0; i < points; ++i) {
        const double s = maxFraction * i / (points - 1);  // 中心間距離 ÷ 直径 = ν/νc
        double value = (i == 0) ? 1.0 : 0.0;
        if (i > 0 && s < 1.0) {
            bool converged = false;
            double prev = std::abs(pupilOverlap(opd, lambda_mm, s, alongY, 16));
            for (int n : { 32, 64, 96 }) {
                const double v = std::abs(pupilOverlap(opd, lambda_mm, s, alongY, n));
                converged = std::fabs(v - prev) < 2e-3 * area;
                prev = v;
                if (converged) break;
            }
            if (!converged) {
                out.complete = false;
                return out;
            }
            value = prev / area;
        }
        out.nu.push_back(out.cutoff * s);
        out.mtf.push_back(value);
    }
    return out;
}

double frequencyAtMtf(const std::vector<double> &nu,
                      const std::vector<double> &mtf, double target)
{
    if (nu.size() != mtf.size() || nu.size() < 2) return 0.0;
    for (std::size_t i = 1; i < nu.size(); ++i) {
        if (mtf[i] <= target && mtf[i - 1] > target) {
            const double d = mtf[i - 1] - mtf[i];
            const double f = (d > 0.0) ? (mtf[i - 1] - target) / d : 0.0;
            return nu[i - 1] + f * (nu[i] - nu[i - 1]);
        }
    }
    return 0.0;
}

double geometricFrequencyAtMtf(const std::vector<double> &coord_mm,
                               double nuMax, double target)
{
    if (coord_mm.empty() || !(nuMax > 0.0)) return 0.0;
    const int n = 128;
    double range = nuMax, f = 0.0;
    for (int pass = 0; pass < 8; ++pass) {
        std::vector<double> nu, mtf;
        for (int i = 0; i < n; ++i) {
            nu.push_back(range * i / (n - 1));
            mtf.push_back(geometricMtf(coord_mm, nu.back()));
        }
        f = frequencyAtMtf(nu, mtf, target);
        if (!(f > 0.0) || f > nu[16]) break;     // 十分細かく見えている
        range = 2.0 * nu[16];                    // f を含んだまま 1/4 に狭める
    }
    return f;
}

} // namespace optics
} // namespace ofd
