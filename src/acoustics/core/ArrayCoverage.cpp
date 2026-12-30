// ArrayCoverage.cpp — 仕様と式は ArrayCoverage.h
#include "ArrayCoverage.h"
#include "AirAbsorption.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace acoustics {

namespace {
const double kPi = 3.14159265358979323846;

// 席 (x, 耳の高さ) から見た箱の距離と、箱の軸からの角度 (周波数によらない)
struct Path { double d, sinOff, gain; };
std::vector<Path> paths(const std::vector<ArrayElement> &els, const AudienceLine &line, std::size_t points)
{
    std::vector<Path> out;
    out.reserve(points * els.size());
    for (std::size_t i = 0; i < points; ++i) {
        const double x = line.distance(i, points), z = line.topHeight_m - line.ear(x);
        for (const ArrayElement &e : els) {
            const double dx = x - e.x, dz = z + e.z;
            out.push_back({ std::max(0.1, std::sqrt(dx * dx + dz * dz)),
                            std::sin(std::atan2(dz, dx) - e.tiltDeg * kPi / 180.0), e.gain });
        }
    }
    return out;
}

// 箱の向きと空気吸収と距離で決まる大きさ。alpha は [dB/m]
double amplitude(const Path &p, double h, double freqHz, double c, double alpha)
{
    const double u = kPi * h * freqHz / c * p.sinOff;
    return p.gain * (std::fabs(u) < 1e-9 ? 1.0 : std::sin(u) / u) * std::exp(-alpha * p.d * std::log(10.0) / 20.0) / p.d;
}

// オクターブを対数で等分した i 番目の周波数
double tone(double centreHz, std::size_t i, std::size_t n)
{
    return centreHz * std::pow(2.0, (double(i) + 0.5) / double(n) - 0.5);
}
} // namespace

bool AudienceLine::valid() const
{
    return near_m > 0.0 && far_m > near_m && far_m <= 1000.0 && std::isfinite(topHeight_m) && std::isfinite(earNear_m)
        && std::isfinite(earFar_m);
}

double ArrayAir::absorption(double freqHz) const
{
    return air::absorptionDbPerM(freqHz, temperature_C, humidity_pct);
}

double ArrayAir::soundSpeed() const
{
    return 343.0 * std::sqrt(std::max(1.0, 273.15 + temperature_C) / 293.15);
}

double boxThrow(const std::vector<ArrayElement> &els, std::size_t k, const AudienceLine &line)
{
    if (k >= els.size() || !line.valid()) return 0.0;
    const ArrayElement &e = els[k];
    const double t = e.tiltDeg * kPi / 180.0, z = line.topHeight_m + e.z;
    // 軸 (e.x + s cos t, z − s sin t) と客席の線 ear(x) の交点
    const double slope = (line.earFar_m - line.earNear_m) / (line.far_m - line.near_m);
    const double down = std::sin(t) + slope * std::cos(t), above = z - line.ear(e.x);
    double x = line.far_m;                                    // 当たらない軸は奥を通り過ぎている
    if (above * down > 0.0) x = std::min(line.far_m, std::max(line.near_m, e.x + above / down * std::cos(t)));
    else if (above < 0.0 && down > 0.0) x = line.near_m;      // 耳より低い箱が下を向いている
    const double dx = x - e.x, dz = z - line.ear(x);
    return std::sqrt(dx * dx + dz * dz);
}

std::vector<double> airCompensationDb(const std::vector<ArrayElement> &els, const AudienceLine &line,
                                      const ArrayAir &air, double freqHz)
{
    std::vector<double> g(els.size(), 0.0);
    if (els.empty() || !line.valid()) return g;
    for (std::size_t k = 0; k < els.size(); ++k) g[k] = boxThrow(els, k, line);
    const double nearest = *std::min_element(g.begin(), g.end()), alpha = air.absorption(freqHz);
    for (double &v : g) v = alpha * (v - nearest);
    return g;
}

AudienceLevels audienceLevels(const std::vector<ArrayElement> &els, double elementHeight_m, const AudienceLine &line,
                              const ArrayAir &air, double centreHz, const std::vector<double> &boxGainDb,
                              std::size_t points, std::size_t tones)
{
    AudienceLevels out;
    if (els.empty() || !line.valid() || !(centreHz > 0.0) || points < 2 || tones < 1
        || (!boxGainDb.empty() && boxGainDb.size() != els.size()))
        return out;
    const double c = air.soundSpeed();
    std::vector<double> gain(els.size(), 1.0), energy(points, 0.0);
    for (std::size_t k = 0; k < boxGainDb.size(); ++k) gain[k] = std::pow(10.0, boxGainDb[k] / 20.0);
    const std::vector<Path> all = paths(els, line, points);
    for (std::size_t t = 0; t < tones; ++t) {
        const double f = tone(centreHz, t, tones), w = 2.0 * kPi * f, alpha = air.absorption(f);
        for (std::size_t i = 0; i < points; ++i) {
            double re = 0.0, im = 0.0;
            for (std::size_t k = 0; k < els.size(); ++k) {
                const Path &p = all[i * els.size() + k];
                const double a = gain[k] * amplitude(p, elementHeight_m, f, c, alpha), ph = w * (p.d / c + els[k].delay_s);
                re += a * std::cos(ph);
                im -= a * std::sin(ph);
            }
            energy[i] += (re * re + im * im) / double(tones);
        }
    }
    out.x_m.resize(points);
    out.db.resize(points);
    for (std::size_t i = 0; i < points; ++i) {
        out.x_m[i] = line.distance(i, points);
        out.db[i] = 10.0 * std::log10(std::max(1e-30, energy[i]));
    }
    out.maxDb = *std::max_element(out.db.begin(), out.db.end());
    out.minDb = *std::min_element(out.db.begin(), out.db.end());
    out.valid = true;
    return out;
}

double bestSteering(const std::vector<ArrayElement> &els, double elementHeight_m, const AudienceLine &line,
                    const ArrayAir &air, bool compensate)
{
    if (els.size() < 2 || !line.valid()) return 0.0;
    const std::size_t nk = els.size(), points = 26, tones = 12;
    const double bands[6] = { 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 }, c = air.soundSpeed();
    const std::vector<Path> all = paths(els, line, points);
    const double pitch = std::hypot(els[1].x - els[0].x, els[1].z - els[0].z);
    // 席までの経路は角度によらないので一度だけ計算し、向きは位相だけで付ける
    std::vector<double> re, im, freq;
    re.reserve(6 * tones * points * nk);
    im.reserve(re.capacity());
    for (double band : bands) {
        const std::vector<double> g = compensate ? airCompensationDb(els, line, air, band) : std::vector<double>(nk, 0.0);
        for (std::size_t t = 0; t < tones; ++t) {
            const double f = tone(band, t, tones), alpha = air.absorption(f);
            freq.push_back(f);
            for (std::size_t i = 0; i < points; ++i)
                for (std::size_t k = 0; k < nk; ++k) {
                    const Path &p = all[i * nk + k];
                    const double a = amplitude(p, elementHeight_m, f, c, alpha) * std::pow(10.0, g[k] / 20.0), ph = 2.0 * kPi * f * p.d / c;
                    re.push_back(a * std::cos(ph));
                    im.push_back(-a * std::sin(ph));
                }
        }
    }
    std::vector<double> cr(nk), ci(nk), energy(points);
    const auto score = [&](double deg) {
        const double step = pitch * std::sin(deg * kPi / 180.0) / c;             // buildLineArray と同じ遅延
        double sum = 0.0;
        for (std::size_t b = 0; b < 6; ++b) {
            std::fill(energy.begin(), energy.end(), 0.0);
            for (std::size_t t = 0; t < tones; ++t) {
                const std::size_t ft = b * tones + t;
                for (std::size_t k = 0; k < nk; ++k) {
                    const double ph = 2.0 * kPi * freq[ft] * step * double(k);
                    cr[k] = std::cos(ph);
                    ci[k] = -std::sin(ph);
                }
                for (std::size_t i = 0; i < points; ++i) {
                    const std::size_t at = (ft * points + i) * nk;
                    double r = 0.0, m = 0.0;
                    for (std::size_t k = 0; k < nk; ++k) {
                        r += re[at + k] * cr[k] - im[at + k] * ci[k];
                        m += re[at + k] * ci[k] + im[at + k] * cr[k];
                    }
                    energy[i] += r * r + m * m;
                }
            }
            sum += 10.0 * std::log10(std::max(1e-30, *std::min_element(energy.begin(), energy.end())));
        }
        return sum;
    };
    double best = 0.0, top = score(0.0);
    const auto look = [&](double deg) {
        const double s = score(deg);
        if (s > top + 1e-9) { top = s; best = deg; }
    };
    for (int d = -30; d <= 30; ++d) look(double(d));
    const double coarse = best;
    for (int q = -9; q <= 9; ++q)
        if (std::fabs(coarse + 0.1 * q) <= 30.0) look(coarse + 0.1 * q);
    return best;
}

std::vector<double> fitSplay(int n, double spacing_m, const AudienceLine &line, bool progressive)
{
    std::vector<double> s;
    if (n < 1 || !(spacing_m > 0.0) || !line.valid()) return s;
    const double deg = 180.0 / kPi, top = std::atan2(line.topHeight_m - line.earFar_m, line.far_m) * deg;
    s.assign(std::size_t(n), 0.0);
    s[0] = top;
    if (n == 1) return s;
    // 最下段の位置は傾きで変わるので、向きが落ち着くまで繰り返す
    double span = 0.0;
    for (int it = 0; it < 100; ++it) {
        const double steps = progressive ? 0.5 * n * (n - 1) : double(n - 1);
        for (int k = 1; k < n; ++k) s[std::size_t(k)] = span * (progressive ? k : 1) / steps;
        const ArrayElement last = buildLineArray(n, spacing_m, s, 0.0, 343.0).back();
        const double want = std::atan2(line.topHeight_m + last.z - line.earNear_m, line.near_m - last.x) * deg - top;
        if (std::fabs(want - span) < 1e-9) return want >= 0.0 ? s : std::vector<double>();
        span += 0.5 * (want - span);
    }
    return std::vector<double>();
}

} // namespace acoustics
} // namespace ofd
