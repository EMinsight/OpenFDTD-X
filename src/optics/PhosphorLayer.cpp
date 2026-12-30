// PhosphorLayer.cpp
#include "PhosphorLayer.h"

#include "LightBody.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

namespace ofd {
namespace illum {

namespace {

const double kPi = 3.14159265358979323846;

// 他のライブラリ (画面の描画など) が AVX レジスタの上半分に値を残していると、
// 続く SSE の計算が何倍も遅くなる (実測で 7 倍)。答えには影響しない
#if defined(__GNUC__) && defined(__x86_64__)
__attribute__((target("avx"))) void zeroUpper() { __builtin_ia32_vzeroupper(); }
void clearVectorState() { if (__builtin_cpu_supports("avx")) zeroUpper(); }
#else
void clearVectorState() {}
#endif

double u01(uint64_t &x)
{
    x += 0x9E3779B97F4A7C15ull;
    uint64_t z = x;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
}

bool in(double v, double lo, double hi) { return v >= lo && v <= hi; }

// 高さ 1 の山の面積は幅に比例する
double shape(const colorimetry::GaussLobe &g, double l)
{
    return colorimetry::lobeSpectrum({ { g.peak_nm, g.fwhm_nm, 1.0 } }, l) / g.fwhm_nm;
}

// 光子 first..last-1 を追って r に足す (光子ごとに乱数の列が決まる)
void tracePhotons(const PhosphorLayer &p, long long first, long long last, PhosphorEmission &r)
{
    const double g = p.anisotropy;
    // 光子 1 個のエネルギーは波長に反比例する
    const double yield = p.quantumYield * p.blue.peak_nm / p.converted.peak_nm;
    const int kMaxEvents = 20000;

    for (long long i = first; i < last; ++i) {
        uint64_t rng = static_cast<uint64_t>(i) * 0x94D049BB133111EBull + 0x2545F4914F6CDD1Dull;
        double w = 1.0, z = 0.0;
        double c = std::sqrt(1.0 - u01(rng));       // 上向きの方向余弦 (ランバート)
        bool isBlue = true;
        int n = 0;
        for (; n < kMaxEvents; ++n) {
            const double a = isBlue ? p.absorb_per_mm : 0.0;
            const double mu = p.scatter_per_mm + a;
            const double step = mu > 0.0 ? -std::log(1.0 - u01(rng)) / mu : 1e300;
            const double edge = c > 0.0 ? (p.thickness_mm - z) / c : c < 0.0 ? -z / c : 1e300;
            if (step < edge) {                      // 層の中で散乱か吸収
                z += c * step;
                if (u01(rng) * mu < a) {
                    r.heat += w * (1.0 - yield);
                    w *= yield;
                    isBlue = false;
                    if (!(w > 0.0)) break;
                    c = 2.0 * u01(rng) - 1.0;
                    continue;
                }
                const double u = u01(rng);
                double cs = 2.0 * u - 1.0;
                if (std::fabs(g) > 1e-6) {
                    const double q = (1.0 - g * g) / (1.0 - g + 2.0 * g * u);
                    cs = std::min(1.0, std::max(-1.0, (1.0 + g * g - q * q) / (2.0 * g)));
                }
                c = c * cs + std::sqrt(std::max(0.0, (1.0 - c * c) * (1.0 - cs * cs)))
                               * std::cos(2.0 * kPi * u01(rng));
                c = std::min(1.0, std::max(-1.0, c));
                continue;
            }
            if (c > 0.0) {                          // 上面
                z = p.thickness_mm;
                if (u01(rng) < fresnelUnpolarized(c, p.index, 1.0)) { c = -c; continue; }
                const double q = p.index * p.index * (1.0 - c * c);
                const int k = std::min(PhosphorEmission::kBins - 1,
                                       static_cast<int>(q * PhosphorEmission::kBins));
                (isBlue ? r.blueBin : r.convertedBin)[static_cast<size_t>(k)] += w;
                (isBlue ? r.blue : r.converted) += w;
                w = 0.0;
                break;
            }
            z = 0.0;                                // 床
            r.floorLoss += w * (1.0 - p.floorReflectance);
            w *= p.floorReflectance;
            if (w < 1e-6) { r.floorLoss += w; w = 0.0; break; }
            c = std::sqrt(1.0 - u01(rng));
        }
        r.trapped += w;
    }
}

} // namespace

bool phosphorValid(const PhosphorLayer &p)
{
    return in(p.index, 1.0, 4.0) && p.thickness_mm > 0.0 && p.scatter_per_mm >= 0.0
        && p.absorb_per_mm >= 0.0
        && (p.scatter_per_mm + p.absorb_per_mm) * p.thickness_mm <= kPhosphorMaxDepth
        && in(p.anisotropy, -0.99, 0.99) && in(p.quantumYield, 0.0, 1.0)
        && in(p.floorReflectance, 0.0, 1.0)
        && p.blue.fwhm_nm > 0.0 && p.converted.fwhm_nm > 0.0
        && p.blue.peak_nm > 0.0 && p.converted.peak_nm >= p.blue.peak_nm;
}

PhosphorEmission phosphorEmission(const PhosphorLayer &p, long long photons)
{
    PhosphorEmission r;
    if (!phosphorValid(p) || photons <= 0) return r;
    r.blueLobe = p.blue;
    r.convertedLobe = p.converted;
    clearVectorState();         // スレッドは作った側の状態を引き継ぐ
    // 分け方は CPU の数によらず固定で、足す順も固定なので、結果は環境で変わらない
    constexpr int kParts = 8;
    std::array<PhosphorEmission, kParts> part;
    std::vector<std::thread> pool;
    for (int j = 0; j < kParts; ++j)
        pool.emplace_back(tracePhotons, std::cref(p), photons * j / kParts,
                          photons * (j + 1) / kParts, std::ref(part[static_cast<size_t>(j)]));
    for (std::thread &th : pool) th.join();
    for (const PhosphorEmission &q : part) {
        r.blue += q.blue;
        r.converted += q.converted;
        r.floorLoss += q.floorLoss;
        r.heat += q.heat;
        r.trapped += q.trapped;
        for (size_t k = 0; k < r.blueBin.size(); ++k) {
            r.blueBin[k] += q.blueBin[k];
            r.convertedBin[k] += q.convertedBin[k];
        }
    }
    const double k = 1.0 / static_cast<double>(photons);
    for (double *v : { &r.blue, &r.converted, &r.floorLoss, &r.heat, &r.trapped }) *v *= k;
    for (double &v : r.blueBin) v *= k;
    for (double &v : r.convertedBin) v *= k;
    r.valid = r.blue + r.converted > 0.0;
    return r;
}

double PhosphorEmission::spectrum(double l, int k) const
{
    const double b = k < 0 ? blue : blueBin[static_cast<size_t>(k)];
    const double c = k < 0 ? converted : convertedBin[static_cast<size_t>(k)];
    return b * shape(blueLobe, l) + c * shape(convertedLobe, l);
}

colorimetry::XYZ PhosphorEmission::xyz(int k) const
{
    return colorimetry::integrate([this, k](double l) { return spectrum(l, k); });
}

double PhosphorEmission::peakRatio() const
{
    return blue > 0.0 ? converted / convertedLobe.fwhm_nm * blueLobe.fwhm_nm / blue : 0.0;
}

} // namespace illum
} // namespace ofd
