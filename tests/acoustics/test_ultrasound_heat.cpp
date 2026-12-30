// test_ultrasound_heat.cpp — 球面集束の音場、Pennes の式、熱線量、キャビテーションの確率 (UltrasoundHeat)。
// 音場は面積分の直接計算と、温度は閉形式と熱の点源の重ね合わせと比べる。
#include "acoustics/core/UltrasoundHeat.h"
#include "test_common.h"

#include <cmath>
#include <vector>

using namespace ofd::acoustics::ultrasound;

namespace {

const double kPi = 3.14159265358979323846;
typedef std::complex<double> cplx;

Medium tissue(double alpha0 = 0.5)
{
    Medium m;
    m.rho = 1050.0;
    m.c = 1540.0;
    m.alpha0_dBcmMHz = alpha0;
    m.alphaExponent = 1.1;
    m.bOverA = 6.8;
    return m;
}

FocusedSource bowl(double power = 20.0)
{
    FocusedSource s;
    s.apertureRadius_m = 0.030;
    s.focalLength_m = 0.060;
    s.frequency_Hz = 1.0e6;
    s.power_W = power;
    return s;
}

// 球面キャップの面積分 iρck u0/(2π) ∬ e^{−(α+ik)d}/d dS を、輪と角度に分けて直接計算する
cplx direct(const FocusedSource &s, const Medium &m, double alpha, double r, double z)
{
    const double R = s.focalLength_m, cap = std::asin(s.apertureRadius_m / R), k = 2.0 * kPi * s.frequency_Hz / m.c;
    // 輪は 5 点の Gauss-Legendre を 120 区間、角度は等間隔 (周期関数)
    const double at[5] = { -0.906179845938664, -0.538469310105683, 0.0, 0.538469310105683, 0.906179845938664 };
    const double wt[5] = { 0.236926885056189, 0.478628670499366, 0.568888888888889, 0.478628670499366, 0.236926885056189 };
    const int panels = 120, spokes = 800;
    cplx sum = 0.0;
    for (int i = 0; i < 5 * panels; ++i) {
        const double g = cap * (i / 5 + 0.5 + 0.5 * at[i % 5]) / panels, x = R * std::sin(g), h = R * (1.0 - std::cos(g));
        cplx ring = 0.0;
        for (int j = 0; j < spokes; ++j) {
            const double q = kPi * (j + 0.5) / spokes;
            const double d = std::sqrt(r * r + x * x - 2.0 * r * x * std::cos(q) + (z - h) * (z - h));
            ring += std::exp(-cplx(alpha, k) * d) / d;
        }
        sum += ring * (2.0 * kPi / spokes) * std::sin(g) * (0.5 * wt[i % 5]);
    }
    return cplx(0.0, 1.0) * (m.rho * m.c * k / (2.0 * kPi)) * sum * (R * R * cap / panels);
}

void field()
{
    const FocusedSource s = bowl();
    const Medium m = tissue();
    // 軸の上: O'Neil の閉形式
    for (double z : { 0.010, 0.031, 0.055, 0.0599, 0.060, 0.0601, 0.071, 0.110, 0.140 }) {
        const double want = axialPressureAmplitude(s, m, 1.0, z);
        CHECK(std::fabs(std::abs(bowlPressure(s, m, 1.0, 0.0, 0.0, z)) - want) < 1e-9 * 5.0e7);
    }
    // 軸の外、吸収あり。音源の縁の内側・外側・焦点の向こうの 3 通りの幾何を通る
    const double at[][2] = { { 0.001, 0.060 }, { 0.004, 0.058 }, { 0.010, 0.040 }, { 0.028, 0.030 }, { 0.035, 0.045 },
                             { 0.030, 0.062 }, { 0.002, 0.075 }, { 0.012, 0.090 }, { 0.045, 0.090 },
                             { 0.0144, 0.0351 }, { 0.0145, 0.0349 }, { 0.0002, 0.0598 } };   // 縁を通る円錐の近く
    double worst = 0.0;
    for (const auto &p : at) {
        const cplx a = bowlPressure(s, m, 1.0, 6.0, p[0], p[1]), b = direct(s, m, 6.0, p[0], p[1]);
        worst = std::max(worst, std::abs(a - b) / std::abs(b));
        CHECK(std::abs(a - b) < 1e-8 * std::abs(b));
    }
    std::printf("  field: worst difference from the surface integral %.1e\n", worst);
    CHECK(bowlPressure(s, m, 1.0, 0.0, 1e-13, 0.055) == bowlPressure(s, m, 1.0, 0.0, 0.0, 0.055)
          || std::abs(bowlPressure(s, m, 1.0, 0.0, 1e-9, 0.055) - bowlPressure(s, m, 1.0, 0.0, 0.0, 0.055)) < 1.0);
    FocusedSource bad = s;
    bad.apertureRadius_m = 0.07;
    CHECK(std::abs(bowlPressure(bad, m, 1.0, 0.0, 0.0, 0.05)) == 0.0);
}

// 発熱 q0 exp(−r²/2a² − z²/2b²) を t 秒続けたときの上昇 (無限の媒質、血流 w)
double gaussianRise(double q0, double a, double b, const TissueHeat &h, double r, double z, double t)
{
    if (!(t > 0.0)) return 0.0;
    const double kappa = h.conductivity / h.capacity;
    const int n = 4000;
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        const double s = t * (i + 0.5) / n, p = a * a + 2.0 * kappa * s, q = b * b + 2.0 * kappa * s;
        sum += std::exp(-h.perfusion / h.capacity * s - 0.5 * r * r / p - 0.5 * z * z / q) * a * a / p * b / std::sqrt(q);
    }
    return q0 / h.capacity * sum * t / n;
}

double heatError(int refine, double *loss)
{
    TissueHeat h;
    h.conductivity = 0.52;
    h.capacity = 3.6e6;
    h.perfusion = 5.0e4;
    const double q0 = 2.0e7, a = 0.8e-3, b = 3.0e-3, on = 3.0, off = 4.0;
    HeatGrid g;
    const int nr = 40 * refine, nz = 80 * refine;
    for (int i = 0; i <= nr; ++i) g.r.push_back(0.012 * std::pow(double(i) / nr, 1.4));
    for (int k = 0; k <= nz; ++k) { const double u = 2.0 * k / nz - 1.0; g.z.push_back(0.022 * u * (0.6 + 0.4 * u * u)); }
    std::vector<double> x(g.nr() * g.nz(), 0.0), q(x.size()), none(x.size(), 0.0);
    double heat = 0.0;
    for (std::size_t i = 0; i < g.nr(); ++i)
        for (std::size_t k = 0; k < g.nz(); ++k) {
            const double r = g.rc(i), z = g.zc(k);
            q[g.at(i, k)] = q0 * std::exp(-0.5 * r * r / (a * a) - 0.5 * z * z / (b * b));
            heat += q[g.at(i, k)] * g.volume(i, k);
        }
    HeatStepper s(g, h);
    const int steps = 30 * refine;
    double worst = 0.0, blood = 0.0;
    const auto compare = [&](double t) {
        for (std::size_t i = 0; i < g.nr(); i += std::size_t(3 * refine))
            for (std::size_t k = 0; k < g.nz(); k += std::size_t(5 * refine)) {
                const double want = gaussianRise(q0, a, b, h, g.rc(i), g.zc(k), t)
                                  - gaussianRise(q0, a, b, h, g.rc(i), g.zc(k), t - on);
                worst = std::max(worst, std::fabs(x[g.at(i, k)] - want));
            }
    };
    const auto kept = [&] {
        double sum = 0.0;
        for (std::size_t i = 0; i < g.nr(); ++i)
            for (std::size_t k = 0; k < g.nz(); ++k) sum += x[g.at(i, k)] * g.volume(i, k);
        return sum;
    };
    for (int phase = 0; phase < 2; ++phase) {
        for (int i = 0; i < steps; ++i) {
            const double u0 = double(i) / steps, u1 = double(i + 1) / steps, dt = (phase ? off : on) * (u1 * u1 - u0 * u0);
            const double before = kept() * h.perfusion + s.edgeLoss_W(x);
            s.step(x, phase ? none : q, dt);
            blood += 0.5 * dt * (before + kept() * h.perfusion + s.edgeLoss_W(x));
        }
        compare(phase ? on + off : on);
    }
    // 熱の収支: 入れた熱 = 残った熱 + 血流と端へ逃げた熱
    *loss = (kept() * h.capacity + blood) / (heat * on) - 1.0;
    return worst / gaussianRise(q0, a, b, h, 0.0, 0.0, on);
}

void heat()
{
    double loss1 = 0.0, loss2 = 0.0, loss4 = 0.0;
    const double e1 = heatError(1, &loss1), e2 = heatError(2, &loss2), e4 = heatError(4, &loss4);
    std::printf("  heat: error %.2e %.2e %.2e of the peak, balance %.1e %.1e\n", e1, e2, e4, loss1, loss4);
    CHECK(e4 < 5e-4);
    CHECK(e1 / e2 > 3.3 && e2 / e4 > 3.3);         // 格子にも時間にも 2 次
    CHECK(std::fabs(loss1) < 1e-3 && std::fabs(loss4) < 1e-4);
    CHECK_NEAR(perfusionRate(37.0, 1090.0), 2552.8, 1.0);
}

// 領域の端 (体温のまま) までの距離: 一様な発熱の定常の形は、薄い円板で q z(L−z)/2k、細い棒で q(a²−r²)/4k
void edges()
{
    TissueHeat h;
    h.conductivity = 0.5;
    h.capacity = 1.0e4;            // 早く定常になる
    for (int rod = 0; rod < 2; ++rod) {
        HeatGrid g;
        const double a = rod ? 0.002 : 0.040, L = rod ? 0.080 : 0.004;
        for (int i = 0; i <= 24; ++i) g.r.push_back(a * std::pow(i / 24.0, 1.1));
        for (int k = 0; k <= 32; ++k) g.z.push_back(0.01 + L * std::pow(k / 32.0, 1.1));
        HeatStepper s(g, h);
        std::vector<double> x(g.nr() * g.nz(), 0.0), q(x.size(), 1.0e6);
        for (int i = 0; i < 400; ++i) s.step(x, q, 2.0e-3 * (1 + i / 20));
        double worst = 0.0;
        const double top = rod ? 1.0e6 * a * a / (4.0 * h.conductivity) : 1.0e6 * L * L / (8.0 * h.conductivity);
        for (std::size_t n = 0; n < (rod ? g.nr() : g.nz()); ++n) {
            const std::size_t i = rod ? n : 0, k = rod ? g.nz() / 2 : n;
            const double z = g.zc(k) - 0.01;
            const double want = rod ? 1.0e6 * (a * a - g.rc(i) * g.rc(i)) / (4.0 * h.conductivity)
                                    : 1.0e6 * z * (L - z) / (2.0 * h.conductivity);
            worst = std::max(worst, std::fabs(x[g.at(i, k)] - want) / top);
        }
        std::printf("  edges: %.1e of the peak\n", worst);
        CHECK(worst < 3e-3);
    }
}

void dose()
{
    CHECK_NEAR(thermalDose_min(43.0, 43.0, 60.0), 1.0, 1e-12);
    CHECK_NEAR(thermalDose_min(45.0, 45.0, 60.0), 4.0, 1e-12);
    CHECK_NEAR(thermalDose_min(42.0, 42.0, 60.0), 0.25, 1e-12);
    CHECK_NEAR(thermalDose_min(56.0, 56.0, 1.0), 8192.0 / 60.0, 1e-9);     // 56 ℃ 1 秒 = 137 分
    const double cases[][2] = { { 37.0, 60.0 }, { 60.0, 37.0 }, { 44.0, 47.0 }, { 41.0, 38.0 }, { 43.0, 50.0 },
                                { 40.0, 43.0 }, { 43.0, 40.0 }, { 50.0, 43.0 }, { 43.0000001, 43.0 } };
    for (const auto &c : cases) {
        double sum = 0.0;
        const int n = 200000;
        for (int i = 0; i < n; ++i) {
            const double T = c[0] + (c[1] - c[0]) * (i + 0.5) / n;
            sum += std::pow(T < 43.0 ? 0.25 : 0.5, 43.0 - T);
        }
        CHECK_NEAR(thermalDose_min(c[0], c[1], 7.0) / (7.0 / 60.0 * sum / n), 1.0, 1e-5);
    }
}

// 焦点の近くの 1 点 (0, z0) の上昇を、熱の点源の重ね合わせで求める (格子を使わない)
//   θ = ∬ q(ρ, γ) erfc(ρ/√(4κt)) ρ/(2k) sinγ dρ dγ   (点のまわりの球座標)
class PointSources {
public:
    PointSources(const Sonication &s, double alpha, double u0, double z0, double longest) : m_s(s)
    {
        m_kappa = s.conductivity / (s.medium.rho * s.heat);
        m_h = 6.0 * std::sqrt(m_kappa * longest) / rings;
        for (int i = 0; i < rings; ++i) {
            const double rho = m_h * (i + 0.5);
            double sum = 0.0;
            for (int j = 0; j < 150; ++j) {
                const double g = kPi * (j + 0.5) / 150;
                sum += std::sin(g) * std::norm(bowlPressure(s.source, s.medium, u0, alpha, rho * std::sin(g), z0 + rho * std::cos(g)));
            }
            m_q.push_back(alpha * sum / (s.medium.rho * s.medium.c) * rho * kPi / 150);
        }
    }
    double rise(double t) const
    {
        double sum = 0.0;
        if (t > 0.0)
            for (int i = 0; i < rings; ++i) sum += m_q[i] * std::erfc(m_h * (i + 0.5) / std::sqrt(4.0 * m_kappa * t));
        return m_s.duty * sum / (2.0 * m_s.conductivity) * m_h;
    }

private:
    static const int rings = 500;
    const Sonication &m_s;
    double m_kappa = 0.0, m_h = 0.0;
    std::vector<double> m_q;
};

void sonication()
{
    Sonication s;
    s.source = bowl(25.0);
    s.medium = tissue();
    s.conductivity = 0.5;
    s.heat = 3600.0;
    s.on_s = 5.0;
    s.duty = 0.8;
    s.off_s = 10.0;
    const FocusedFieldResult f = evaluateFocus(s.source, s.medium);
    const double alpha = attenuation_Np_per_m(s.medium, 1.0e6), u0 = f.surfaceVelocity_mps;
    const SonicationResult r = sonicate(s);
    CHECK(r.ok && r.time.size() == r.focus_C.size());
    if (!r.ok) return;
    std::printf("  sonication: %zu x %zu cells, %.2f C at %.2f mm, lesion %.2f x %.2f mm, %.1f mm3\n", r.grid.nr(),
                r.grid.nz(), r.hottest_C, r.hottestZ_m * 1e3, r.lesionLength_m * 1e3, r.lesionWidth_m * 1e3,
                r.lesionVolume_m3 * 1e9);
    // 照射の終わり、冷える途中、最後の温度
    std::size_t end = 0;
    while (r.time[end] < 5.0 - 1e-9) ++end;
    CHECK_NEAR(r.time[end], 5.0, 1e-12);
    const PointSources hot(s, alpha, u0, r.hottestZ_m, 15.0);
    const double top = hot.rise(5.0);
    std::printf("  at 5 s: %.3f K, from point sources %.3f K\n", r.focus_C[end] - 37.0, top);
    CHECK_NEAR((r.focus_C[end] - 37.0) / top, 1.0, 5e-3);
    CHECK_NEAR(r.hottest_C, r.focus_C[end], 1e-4);
    for (std::size_t i = end + 30; i < r.time.size(); i += 35) {
        const double want = hot.rise(r.time[i]) - hot.rise(r.time[i] - 5.0);
        CHECK(std::fabs(r.focus_C[i] - 37.0 - want) < 5e-3 * top);
    }
    CHECK_NEAR(r.time.back(), 15.0, 1e-9);
    // 音を出している間の強度は、焦点の閉形式
    double at = 1e9, best = 0.0;
    for (std::size_t k = 0; k < r.grid.nz(); ++k)
        if (std::fabs(r.grid.zc(k) - 0.060) < at) { at = std::fabs(r.grid.zc(k) - 0.060); best = r.intensity[r.grid.at(0, k)]; }
    CHECK_NEAR(best / f.focalIntensity_Wm2, 1.0, 0.01);

    // 格子と刻みを 3 倍細かくしても変わらない
    Sonication fine = s;
    fine.refine = 3;
    const SonicationResult q = sonicate(fine);
    std::printf("  refined: %.2f C, lesion %.3f x %.3f mm, %.2f mm3\n", q.hottest_C, q.lesionLength_m * 1e3,
                q.lesionWidth_m * 1e3, q.lesionVolume_m3 * 1e9);
    CHECK_NEAR((r.hottest_C - 37.0) / (q.hottest_C - 37.0), 1.0, 5e-3);
    CHECK_NEAR(r.lesionLength_m / q.lesionLength_m, 1.0, 0.01);
    CHECK_NEAR(r.lesionWidth_m / q.lesionWidth_m, 1.0, 0.01);
    CHECK_NEAR(r.lesionVolume_m3 / q.lesionVolume_m3, 1.0, 0.02);

    // 細かい格子で、しきい値を超えたセルを数えた体積と直径
    double cells = 0.0, wide = 0.0;
    for (std::size_t i = 0; i < q.grid.nr(); ++i)
        for (std::size_t k = 0; k < q.grid.nz(); ++k)
            if (q.dose[q.grid.at(i, k)] >= 240.0) {
                cells += q.grid.volume(i, k);
                wide = std::max(wide, 2.0 * q.grid.r[i + 1]);
            }
    CHECK_NEAR(q.lesionVolume_m3 / cells, 1.0, 0.03);
    CHECK_NEAR(q.lesionWidth_m / wide, 1.0, 0.04);

    // 壊死の範囲の端では、その点の温度の履歴を点源で作って積分した線量が、しきい値になる
    const auto doseAt = [&](double z) {
        const PointSources p(s, alpha, u0, z, 15.0);
        double sum = 0.0, before = 37.0;
        const int n = 200;
        for (int phase = 0; phase < 2; ++phase)
            for (int i = 1; i <= n; ++i) {
                const double u0s = double(i - 1) / n, u1s = double(i) / n, len = phase ? 10.0 : 5.0, from = phase ? 5.0 : 0.0;
                const double t = from + len * u1s * u1s;
                const double T = 37.0 + p.rise(t) - p.rise(t - 5.0);
                sum += thermalDose_min(before, T, len * (u1s * u1s - u0s * u0s));
                before = T;
            }
        return sum;
    };
    const double lo = doseAt(r.lesionZ0_m), hi = doseAt(r.lesionZ0_m + r.lesionLength_m);
    std::printf("  dose at the two ends: %.0f and %.0f min\n", lo, hi);
    CHECK(std::fabs(std::log(lo / 240.0)) < 0.1 && std::fabs(std::log(hi / 240.0)) < 0.1);
    CHECK(!r.lesionCut);
    Sonication close = s;          // 焦点の浅い小さな音源で長く温めると、音源の縁まで広がる
    close.source.apertureRadius_m = 0.010;
    close.source.focalLength_m = 0.012;
    close.source.frequency_Hz = 5.0e6;
    close.on_s = 60.0;
    CHECK(sonicate(close).lesionCut);

    // 血流は冷やし、割合 0 は温めない。しきい値を上げると範囲は縮む
    Sonication other = s;
    other.flow_mLminkg = 900.0;
    const SonicationResult cooled = sonicate(other);
    CHECK(cooled.hottest_C < r.hottest_C - 0.2 && cooled.lesionVolume_m3 < r.lesionVolume_m3);
    other = s;
    other.duty = 0.0;
    const SonicationResult silent = sonicate(other);
    CHECK(silent.ok && silent.hottest_C == 37.0 && silent.lesionVolume_m3 == 0.0 && silent.lesionLength_m == 0.0);
    CHECK_NEAR(silent.dose[0], 15.0 / 60.0 * std::pow(0.25, 6.0), 1e-9);
    other = s;
    other.dose_min = 1.0e4;
    CHECK(sonicate(other).lesionLength_m < r.lesionLength_m);
    other.on_s = 0.0;
    CHECK(!sonicate(other).ok);
    other.on_s = 1.0;
    other.duty = 1.2;
    CHECK(!sonicate(other).ok);
    CHECK(typicalHeat("fat").conductivity < 0.5 * typicalHeat("liver").conductivity && typicalHeat("water").flow_mLminkg == 0.0);
    CHECK(typicalHeat("unknown").heat == typicalHeat("soft_tissue").heat);
}

void cavitation()
{
    CHECK_NEAR(cavitationProbability(28e6, 28e6, 1e6), 0.5, 1e-15);
    CHECK_NEAR(cavitationProbability(29e6, 28e6, 1e6), 0.841344746068543, 1e-12);
    CHECK_NEAR(cavitationProbability(26e6, 28e6, 1e6), 0.022750131948179, 1e-12);
    CHECK(cavitationProbability(1e6, 28e6, 1e6) < 1e-100);
    CHECK(cavitationProbability(28e6, 28e6, 0.0) == 1.0 && cavitationProbability(27e6, 28e6, 0.0) == 0.0);

    // 半分の音圧の範囲: 弱い集束・吸収なしなら sinc と Airy の幅
    FocusedSource s = bowl();
    s.apertureRadius_m = 0.015;    // フレネル数 18。小さいと山が焦点より手前へずれる
    s.focalLength_m = 0.120;
    s.frequency_Hz = 15.0e6;
    const Medium m = tissue(0.0);
    const double lambda = m.c / 15.0e6, F = 4.0;
    const FieldExtent all = fieldExtent(s, m, 0.0), half = fieldExtent(s, m, 0.5 * all.peak_Pa);
    std::printf("  half pressure: length %.2f lambda F^2, width %.3f lambda F, peak at %.2f mm\n",
                half.length_m / (lambda * F * F), half.width_m / (lambda * F), half.peakZ_m * 1e3);
    CHECK_NEAR(half.width_m / (1.4094 * lambda * F), 1.0, 0.02);
    CHECK_NEAR(half.length_m / (9.65 * lambda * F * F), 1.0, 0.03);
    // 端の点で本当にその音圧になる
    const Medium lossy = tissue();
    const FieldExtent e = fieldExtent(bowl(), lossy, 2.0e6);
    const double u0 = surfaceVelocity(bowl(), lossy), alpha = attenuation_Np_per_m(lossy, 1.0e6);
    CHECK_NEAR(std::abs(bowlPressure(bowl(), lossy, u0, alpha, 0.5 * e.width_m, e.peakZ_m)) / 2.0e6, 1.0, 2e-3);
    CHECK(e.peakZ_m < 0.060 && e.length_m > 4.0 * e.width_m * 0.5);
    CHECK(fieldExtent(bowl(), lossy, 1.0e9).length_m == 0.0);
}

} // namespace

int main()
{
    field();
    heat();
    edges();
    dose();
    sonication();
    cavitation();
    return testutil::summary("ultrasound_heat");
}
