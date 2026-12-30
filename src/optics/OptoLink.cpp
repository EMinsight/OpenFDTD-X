// OptoLink.cpp — 変調器と受光器を時間領域でつなぐ (詳細は .h)
#include "OptoLink.h"

#include <algorithm>
#include <cmath>

#include "../core/EyeDiagram.h"

namespace ofd {
namespace optics {

namespace {
const double kPi = 3.14159265358979323846;
const double kC0 = 299792458.0;

double toDb(double ratio) { return ratio > 0.0 ? 10.0 * std::log10(ratio) : 300.0; }

double roundTrip_s(const RingResonator &r)
{
    return (r.wg.ng > 0.0 ? r.wg.ng : r.wg.neff) * r.circumference_um() * 1.0e-6 / kC0;
}

// 1 周の振幅透過率 (結合器込み) と、通過光の式に出る係数
struct RingTerms { double t1, g, first; std::complex<double> x; };

RingTerms termsOf(const RingResonator &r, double lambda_nm)
{
    const auto bar = [](double k) { return std::sqrt(std::max(0.0, 1.0 - k * k)); };
    const double g = std::pow(10.0, -r.couplerLoss_dB / 20.0);
    const double g2 = r.kappa2 > 0.0 ? g : 1.0;
    RingTerms q;
    q.t1 = bar(r.kappa1);
    q.g = g;
    q.first = r.kappa1 * r.kappa1;
    q.x = g * g2 * bar(r.kappa2) * r.wg.transfer(lambda_nm, r.circumference_um());
    return q;
}
} // namespace

double OptoLinkConfig::phase(double volt) const
{
    const double cm = (useRing ? ring.circumference_um() : shifterLength_um) * 1.0e-4;
    return kPi * volt * cm / vpiL_Vcm;
}

double OptoLinkConfig::transmission(double volt) const
{
    if (!useRing) {
        MachZehnder m = mzi;
        m.phaseShift_rad += phase(volt);
        return std::norm(m.bar(lambda_nm));
    }
    // 1 周の位相が Δφ 増えた通過光。式は RingResonator::through と同じ
    const RingTerms q = termsOf(ring, lambda_nm);
    const std::complex<double> x = q.x * std::polar(1.0, -phase(volt));
    const std::complex<double> den = 1.0 - q.t1 * x;
    if (std::abs(den) < 1e-300) return 0.0;
    return std::norm(q.g * (q.t1 - q.first * x / den));
}

bool OptoLinkConfig::valid() const
{
    return vpiL_Vcm > 0.0 && lambda_nm > 0.0 && laser_W > 0.0 && swing_Vpp > 0.0
           && std::isfinite(bias_V) && bitRate_bps > 0.0 && prbsOrder >= 2 && prbsOrder <= 11
           && samplesPerBit >= 8 && samplesPerBit % 2 == 0 && driveBandwidth_Hz >= 0.0
           && rx.responsivity_A_W > 0.0 && rx.bandwidth_Hz > 0.0
           && (useRing ? ring.radius_um > 0.0 : shifterLength_um > 0.0);
}

std::vector<double> lowPassPeriodic(const std::vector<double> &x, double dt, double f3dB)
{
    if (x.empty() || !(f3dB > 0.0) || !(dt > 0.0)) return x;
    // 1 区間の厳密解: y' = (x − y)/τ, x は直線
    const double r = dt * 2.0 * kPi * f3dB, e = std::exp(-r), q = -std::expm1(-r) / r;
    const size_t n = x.size();
    std::vector<double> y(n);
    double v = 0.0;
    const auto step = [&](size_t i) {       // x[i] → x[i+1]
        const double a = x[i], b = x[(i + 1) % n];
        v = v * e + a * (q - e) + b * (1.0 - q);
    };
    for (size_t i = 0; i < n; ++i) step(i);
    v /= -std::expm1(-r * double(n));       // 1 周期後に元へ戻る初期値
    for (size_t i = 0; i < n; ++i) { y[i] = v; step(i); }
    return y;
}

std::complex<double> ringThroughAt(const RingResonator &ring, double lambda_nm, double t,
                                   const std::function<double(double)> &phase)
{
    const RingTerms q = termsOf(ring, lambda_nm);
    const double T = roundTrip_s(ring);
    std::complex<double> sum = 0.0, prod = 1.0;
    for (int m = 0; m < 200000; ++m) {
        const std::complex<double> x = q.x * std::polar(1.0, -phase(t - m * T));
        prod *= x;
        sum += prod;
        prod *= q.t1;
        if (std::abs(prod) < 1e-7) { sum += prod * x / (1.0 - q.t1 * x); break; }
    }
    return q.g * (q.t1 - q.first * sum);
}

std::vector<std::complex<double>> ringThroughSeries(const RingResonator &ring, double lambda_nm,
                                                    const std::vector<double> &phase, double dt)
{
    const size_t n = phase.size();
    std::vector<std::complex<double>> out(n);
    if (n == 0) return out;
    const RingTerms q = termsOf(ring, lambda_nm);
    const double T = roundTrip_s(ring), period = double(n) * dt;
    const auto at = [&](double t) {
        const double u = (t - period * std::floor(t / period)) / dt;
        const size_t i = std::min(size_t(u), n - 1);
        return phase[i] + (phase[(i + 1) % n] - phase[i]) * (u - double(i));
    };
    const double keep = std::min(1.0 - 1e-9, q.t1 * std::abs(q.x));
    const double rounds = keep > 0.0 ? std::log(1e-7) / std::log(keep) : 1.0;
    if (rounds * double(n) < 2.0e6 || T > dt) {
        for (size_t i = 0; i < n; ++i)
            out[i] = ringThroughAt(ring, lambda_nm, double(i) * dt, at);
        return out;
    }
    // b(t) = x(t)·(1 + t₁·b(t − T)) を 1 周ずつ進める (E = g(t₁ − κ₁²·b))
    std::complex<double> b = 0.0, last = 0.0;
    size_t i = 0;
    for (double k = -std::ceil(rounds); i < n; k += 1.0) {
        last = b;
        b = q.x * std::polar(1.0, -at(k * T)) * (1.0 + q.t1 * b);
        for (; i < n && k >= 0.0 && double(i) * dt <= k * T; ++i) {
            const double f = double(i) * dt / T - (k - 1.0);
            out[i] = q.g * (q.t1 - q.first * (last + (b - last) * f));
        }
    }
    return out;
}

double bestWavelength_nm(const OptoLinkConfig &c, double center, double span)
{
    const double hi = c.bias_V + 0.5 * c.swing_Vpp, lo = c.bias_V - 0.5 * c.swing_Vpp;
    OptoLinkConfig q = c;
    const auto gain = [&](double lam) {
        q.lambda_nm = lam;
        return std::fabs(q.transmission(hi) - q.transmission(lo));
    };
    // 走査の刻みは共振の幅より細かく (幅は 1 周の振幅の減りで決まる)
    int n = 2000;
    if (c.useRing) {
        const RingTerms t = termsOf(c.ring, center);
        const double loss = std::max(1.0e-5, 1.0 - t.t1 * std::abs(t.x));
        const double fsr = center * center * 1.0e-9 / (kC0 * roundTrip_s(c.ring));
        n = int(std::min(400000.0, std::max(2000.0, 20.0 * span / (fsr * loss / kPi))));
    }
    double best = center, top = -1.0;
    for (int i = 0; i <= n; ++i) {
        const double lam = center + span * (double(i) / n - 0.5), g = gain(lam);
        if (g > top * (1.0 + 1e-9)) { top = g; best = lam; }
    }
    double step = span / n;
    for (int k = 0; k < 40; ++k, step *= 0.5)
        for (const double lam : { best - step, best + step })
            if (std::fabs(lam - center) <= 0.5 * span && gain(lam) > top) {
                top = gain(lam);
                best = lam;
            }
    return best;
}

OptoLinkResult simulateLink(const OptoLinkConfig &c)
{
    OptoLinkResult r;
    if (!c.valid()) return r;
    r.bits = eye::prbs(c.prbsOrder);
    eye::Config d;
    d.bitRate_bps = c.bitRate_bps;
    d.prbsOrder = c.prbsOrder;
    d.samplesPerBit = c.samplesPerBit;
    d.amplitude_V = 0.5 * c.swing_Vpp;
    std::vector<double> v = eye::transmit(d, r.bits);
    r.dt_s = 1.0 / (c.bitRate_bps * c.samplesPerBit);
    v = lowPassPeriodic(v, r.dt_s, c.driveBandwidth_Hz);
    const size_t n = v.size(), spb = size_t(c.samplesPerBit), nb = r.bits.size();

    // 素子
    r.optical_W.resize(n);
    if (c.useRing) {
        const RingTerms q = termsOf(c.ring, c.lambda_nm);
        const double T = roundTrip_s(c.ring), keep = q.t1 * std::abs(q.x);
        r.photonLifetime_s = keep > 0.0 && keep < 1.0 ? -0.5 * T / std::log(keep) : 0.0;
        std::vector<double> phase(n);
        for (size_t i = 0; i < n; ++i) phase[i] = c.phase(c.bias_V + v[i]);
        const std::vector<std::complex<double>> e =
            ringThroughSeries(c.ring, c.lambda_nm, phase, r.dt_s);
        for (size_t i = 0; i < n; ++i) r.optical_W[i] = c.laser_W * std::norm(e[i]);
    } else {
        // レーザは連続光なので、変調しない腕の遅延は効かない
        for (size_t i = 0; i < n; ++i)
            r.optical_W[i] = c.laser_W * c.transmission(c.bias_V + v[i]);
    }
    std::vector<double> light = r.optical_W;
    for (double p : light) r.average_W += p / double(n);
    light = lowPassPeriodic(light, r.dt_s, c.rx.bandwidth_Hz);
    r.current_A.resize(n);
    for (size_t i = 0; i < n; ++i) r.current_A[i] = c.rx.responsivity_A_W * light[i];

    const double hi = c.transmission(c.bias_V + 0.5 * c.swing_Vpp);
    const double lo = c.transmission(c.bias_V - 0.5 * c.swing_Vpp);
    r.staticExtinction_dB = toDb(std::min(hi, lo) > 0.0 ? std::max(hi, lo) / std::min(hi, lo) : 0.0);

    // 判定の位置: 1 と 0 の平均の差が最大になる遅延を選び (PRBS の相関なので 1 つに
    // 決まる)、その前後 1/2 UI で開口が最大の点にする
    struct Level { double m1, m0, open; };
    const auto level = [&](size_t s, bool inv) {
        double s1 = 0, s0 = 0, a = 1e300, b = -1e300;
        size_t n1 = 0;
        for (size_t i = 0; i < nb; ++i) {
            const double y = r.current_A[(i * spb + s) % n];
            if ((r.bits[i] != 0) != inv) { s1 += y; ++n1; a = std::min(a, y); }
            else { s0 += y; b = std::max(b, y); }
        }
        return Level{ s1 / double(n1), s0 / double(nb - n1), a - b };
    };
    size_t at = 0;
    double top = -1.0;
    for (size_t s = 0; s < n; ++s) {
        const Level q = level(s, false);
        if (std::fabs(q.m1 - q.m0) > top) {
            top = std::fabs(q.m1 - q.m0);
            at = s;
            r.inverted = q.m1 < q.m0;
        }
    }
    Level best = level(at, r.inverted);
    const size_t centre = at;
    for (size_t k = 0; k <= spb; ++k) {
        const size_t s = (centre + n - spb / 2 + k) % n;
        const Level q = level(s, r.inverted);
        if (q.open > best.open * (best.open > 0 ? 1.0 + 1e-12 : 1.0 - 1e-12)) { best = q; at = s; }
    }
    r.sample = int(at);
    r.mean1_A = best.m1;
    r.mean0_A = best.m0;
    r.opening_A = best.open;
    r.extinction_dB = toDb(best.m0 > 0.0 ? best.m1 / best.m0 : 0.0);
    for (size_t i = 0; i < nb; ++i) {
        std::vector<double> tr(2 * spb + 1);
        for (size_t k = 0; k < tr.size(); ++k)
            tr[k] = r.current_A[(i * spb + at + n - spb + k) % n];
        r.traces.push_back(std::move(tr));
    }

    // 雑音 → 誤り率。標準偏差はビットごとの光量から
    std::vector<double> y1, s1, y0, s0;
    for (size_t i = 0; i < nb; ++i) {
        const double y = r.current_A[(i * spb + at) % n];
        rxnoise::Receiver rx = c.rx;
        rx.opticalPower_W = std::max(0.0, y / c.rx.responsivity_A_W);
        rx.bandwidth_Hz = 0.5 * kPi * c.rx.bandwidth_Hz;
        const rxnoise::Noise z = rxnoise::analyze(rx);
        const bool one = (r.bits[i] != 0) != r.inverted;
        (one ? y1 : y0).push_back(y);
        (one ? s1 : s0).push_back(z.rms_A);
    }
    const double smin = std::min(*std::min_element(s1.begin(), s1.end()),
                                 *std::min_element(s0.begin(), s0.end()));
    const auto ber = [&](double th) {
        double e = 0.0;
        for (size_t i = 0; i < y1.size(); ++i)
            e += 0.5 * std::erfc((y1[i] - th) / (s1[i] * std::sqrt(2.0)));
        for (size_t i = 0; i < y0.size(); ++i)
            e += 0.5 * std::erfc((th - y0[i]) / (s0[i] * std::sqrt(2.0)));
        return e / double(nb);
    };
    r.threshold_A = 0.5 * (r.mean1_A + r.mean0_A);
    r.berValid = smin > 0.0 && std::isfinite(smin);
    if (r.berValid) {
        r.ber = ber(r.threshold_A);
        const double a = *std::min_element(y0.begin(), y0.end());
        const double b = *std::max_element(y1.begin(), y1.end());
        double step = (b - a) / 400.0;
        for (int i = 0; i <= 400; ++i) {
            const double th = a + step * i, e = ber(th);
            if (e < r.ber) { r.ber = e; r.threshold_A = th; }
        }
        for (int k = 0; k < 30; ++k, step *= 0.5)
            for (const double th : { r.threshold_A - step, r.threshold_A + step })
                if (ber(th) < r.ber) { r.ber = ber(th); r.threshold_A = th; }
    }
    r.valid = true;
    return r;
}

} // namespace optics
} // namespace ofd
