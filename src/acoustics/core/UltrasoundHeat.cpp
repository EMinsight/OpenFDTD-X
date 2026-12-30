// UltrasoundHeat.cpp — 球面集束の超音波による加熱、熱線量、キャビテーションの起こりやすさ
#include "UltrasoundHeat.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ofd {
namespace acoustics {
namespace ultrasound {

namespace {

const double kPi = 3.14159265358979323846;
const double kLn2 = 0.69314718055994530942;

typedef std::complex<double> cplx;

// (1 − e^{−x})/x
cplx expRatio(cplx x)
{
    if (std::abs(x) < 1e-3) return 1.0 - x * (0.5 - x * (1.0 / 6.0 - x / 24.0));
    return (1.0 - std::exp(-x)) / x;
}

bool inside(double v, double lo, double hi) { return v >= lo && v <= hi; }

// a から b へ向かって、幅 h から始めて growth 倍ずつ広げる (最後の幅は端に合わせる)
void stretch(std::vector<double> &out, double from, double to, double h, double growth)
{
    const double sign = to > from ? 1.0 : -1.0, span = std::fabs(to - from);
    if (!(span > 1e-3 * h)) return;
    std::vector<double> at(1, 0.0);
    while (at.back() < span) { h *= growth; at.push_back(at.back() + h); }
    const double scale = span / at.back();         // 端にぴったり合わせる
    for (std::size_t i = 1; i < at.size(); ++i) out.push_back(from + sign * at[i] * scale);
}

} // namespace

std::complex<double> bowlPressure(const FocusedSource &src, const Medium &med, double u0, double alpha,
                                  double r, double z)
{
    const double R = src.focalLength_m, a = src.apertureRadius_m;
    if (!(a > 0.0) || !(a < R) || !(src.frequency_Hz > 0.0) || !(med.c > 0.0) || !(med.rho > 0.0) || !(u0 > 0.0)
        || !(alpha >= 0.0))
        return 0.0;
    const double k = 2.0 * kPi * src.frequency_Hz / med.c, cap = std::asin(a / R), cosCap = std::cos(cap);
    const cplx ik(alpha, k);                       // e^{−(α + ik) d}
    // C から見た点の距離 s と、軸 (C から音源の頂点への向き) からの角 β
    const double s = std::hypot(r, R - z), beta = s > 0.0 ? std::atan2(std::fabs(r), R - z) : 0.0;
    const auto distance = [&](double g) {
        const double half = std::sin(0.5 * g);
        return std::sqrt((R - s) * (R - s) + 4.0 * R * s * half * half);
    };
    // ∫ 2φ(γ) R² sinγ e^{−(α+ik)d}/d dγ。円が丸ごと入る区間 (φ = π) は閉形式
    const auto whole = [&](double g0, double g1) -> cplx {
        const double d0 = distance(g0), d1 = distance(g1), c0 = std::cos(g0) - std::cos(g1);
        if (!(d0 + d1 > 0.0)) return 0.0;
        const double step = 2.0 * R * c0 / (d0 + d1);          // (d1 − d0)/s
        return 2.0 * kPi * R * std::exp(-ik * d0) * step * expRatio(ik * (step * s));
    };
    const double g1 = std::fabs(cap - beta), g2 = std::min(cap + beta, 2.0 * kPi - cap - beta);
    cplx sum = 0.0;
    if (beta < cap) sum += whole(0.0, g1);
    if (beta > kPi - cap) sum += whole(g2, kPi);
    if (g2 - g1 > 1e-12 && std::sin(beta) > 1e-12) {
        const double mid = 0.5 * (g1 + g2), half = 0.5 * (g2 - g1);
        // γ = mid + half sin t とすると、端の √ が消えて t について滑らかになる。5 点の Gauss-Legendre
        static const double at[5] = { -0.906179845938664, -0.538469310105683, 0.0, 0.538469310105683, 0.906179845938664 };
        static const double wt[5] = { 0.118463442528095, 0.239314335249683, 0.284444444444444, 0.239314335249683,
                                      0.118463442528095 };
        const int n = 6 + int(std::ceil(std::fabs(distance(g2) - distance(g1)) * k / 2.0));
        cplx part = 0.0;
        for (int i = 0; i < 5 * n; ++i) {
            const double t = kPi * ((i / 5 + 0.5 + 0.5 * at[i % 5]) / n - 0.5), g = mid + half * std::sin(t);
            const double d = distance(g);
            const double c = (cosCap - std::cos(beta) * std::cos(g)) / (std::sin(beta) * std::sin(g));
            const double phi = std::acos(std::max(-1.0, std::min(1.0, c)));
            part += wt[i % 5] * 2.0 * phi * std::sin(g) / d * std::cos(t) * std::exp(-ik * d);
        }
        sum += part * (R * R * half * kPi / n);
    }
    return cplx(0.0, 1.0) * (med.rho * med.c * k * u0 / (2.0 * kPi)) * sum;
}

// ── 温度 ────────────────────────────────────────────────────────────────────
double HeatGrid::volume(std::size_t i, std::size_t k) const
{
    return kPi * (r[i + 1] * r[i + 1] - r[i] * r[i]) * (z[k + 1] - z[k]);
}

HeatStepper::HeatStepper(const HeatGrid &grid, const TissueHeat &tissue) : m_g(grid), m_t(tissue)
{
    const std::size_t nr = m_g.nr(), nz = m_g.nz();
    const std::vector<double> &r = m_g.r, &z = m_g.z;
    m_rIn.assign(nr, 0.0);
    m_rOut.assign(nr, 0.0);
    m_zLo.assign(nz, 0.0);
    m_zHi.assign(nz, 0.0);
    for (std::size_t i = 0; i < nr; ++i) {
        const double area = 0.5 * (r[i + 1] * r[i + 1] - r[i] * r[i]);
        if (i > 0) m_rIn[i] = m_t.conductivity * r[i] / (m_g.rc(i) - m_g.rc(i - 1)) / area;
        const double next = i + 1 < nr ? m_g.rc(i + 1) : r[nr];            // 端は体温 (θ = 0)
        m_rOut[i] = m_t.conductivity * r[i + 1] / (next - m_g.rc(i)) / area;
    }
    for (std::size_t k = 0; k < nz; ++k) {
        const double dz = z[k + 1] - z[k];
        m_zLo[k] = m_t.conductivity / (m_g.zc(k) - (k > 0 ? m_g.zc(k - 1) : z[0])) / dz;
        m_zHi[k] = m_t.conductivity / ((k + 1 < nz ? m_g.zc(k + 1) : z[nz]) - m_g.zc(k)) / dz;
    }
}

// (1 − h A) x = x を解く。A は ρc で割った作用素
void HeatStepper::sweepR(std::vector<double> &x, double h) const
{
    const std::size_t nr = m_g.nr(), nz = m_g.nz();
    const double f = h / m_t.capacity, w = f * m_t.perfusion;
    std::vector<double> c(nr);
    double before = 0.0;
    for (std::size_t i = 0; i < nr; ++i) {         // 係数は z によらないので、行ごとにまとめて消去する
        const double lo = f * m_rIn[i], hi = f * m_rOut[i];
        const double pivot = 1.0 / (1.0 + lo + hi + w - lo * before);
        c[i] = before = hi * pivot;
        double *row = &x[i * nz];
        const double *prev = i ? row - nz : row;
        if (i) for (std::size_t k = 0; k < nz; ++k) row[k] = (row[k] + lo * prev[k]) * pivot;
        else   for (std::size_t k = 0; k < nz; ++k) row[k] *= pivot;
    }
    for (std::size_t i = nr - 1; i-- > 0;) {
        double *row = &x[i * nz];
        const double *next = row + nz;
        for (std::size_t k = 0; k < nz; ++k) row[k] += c[i] * next[k];
    }
}

void HeatStepper::sweepZ(std::vector<double> &x, double h) const
{
    const std::size_t nr = m_g.nr(), nz = m_g.nz();
    const double f = h / m_t.capacity;
    std::vector<double> c(nz), pivot(nz);
    double before = 0.0;
    for (std::size_t k = 0; k < nz; ++k) {
        const double lo = k ? f * m_zLo[k] : 0.0, hi = f * m_zHi[k];
        pivot[k] = 1.0 / (1.0 + f * m_zLo[k] + hi - lo * before);
        c[k] = before = hi * pivot[k];
    }
    for (std::size_t i = 0; i < nr; ++i) {
        double *row = &x[i * nz];
        row[0] *= pivot[0];
        for (std::size_t k = 1; k < nz; ++k) row[k] = (row[k] + f * m_zLo[k] * row[k - 1]) * pivot[k];
        for (std::size_t k = nz - 1; k-- > 0;) row[k] += c[k] * row[k + 1];
    }
}

void HeatStepper::step(std::vector<double> &x, const std::vector<double> &q, double dt)
{
    // Douglas: (1 − ½dt A_r) x* = x + ½dt A_r x + dt A_z x + dt q/ρc、
    //          (1 − ½dt A_z) x' = x* − ½dt A_z x。どちらも変化分 x* − x、x' − x で書く
    const std::size_t nr = m_g.nr(), nz = m_g.nz();
    if (x.size() != nr * nz || q.size() != nr * nz || !(dt > 0.0)) return;
    const double f = dt / m_t.capacity;
    m_work.resize(nr * nz);
    for (std::size_t i = 0; i < nr; ++i)
        for (std::size_t k = 0; k < nz; ++k) {
            const std::size_t at = i * nz + k;
            const double v = x[at];
            const double in = i ? x[at - nz] - v : 0.0, out = (i + 1 < nr ? x[at + nz] : 0.0) - v;
            const double lo = (k ? x[at - 1] : 0.0) - v, hi = (k + 1 < nz ? x[at + 1] : 0.0) - v;
            m_work[at] = f * (m_rIn[i] * in + m_rOut[i] * out + m_zLo[k] * lo + m_zHi[k] * hi
                              - m_t.perfusion * v + q[at]);
        }
    sweepR(m_work, 0.5 * dt);
    sweepZ(m_work, 0.5 * dt);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] += m_work[i];
}

double HeatStepper::edgeLoss_W(const std::vector<double> &x) const
{
    const std::size_t nr = m_g.nr(), nz = m_g.nz();
    double sum = 0.0;
    for (std::size_t k = 0; k < nz; ++k) sum += m_rOut[nr - 1] * x[m_g.at(nr - 1, k)] * m_g.volume(nr - 1, k);
    for (std::size_t i = 0; i < nr; ++i)
        sum += m_zLo[0] * x[m_g.at(i, 0)] * m_g.volume(i, 0)
             + m_zHi[nz - 1] * x[m_g.at(i, nz - 1)] * m_g.volume(i, nz - 1);
    return sum;
}

double thermalDose_min(double T0, double T1, double dt)
{
    if (!(dt > 0.0)) return 0.0;
    if ((T0 < 43.0) != (T1 < 43.0) && T0 != T1) {  // 43 ℃ をまたぐ刻みは分ける
        const double part = (43.0 - T0) / (T1 - T0);
        if (part > 0.0 && part < 1.0) {
            const double below = std::min(T0, T1), above = std::max(T0, T1);
            const double cold = T0 < T1 ? part : 1.0 - part;
            const double a = 2.0 * kLn2 * (43.0 - below), b = kLn2 * (above - 43.0);
            return dt / 60.0 * (cold * (a > 1e-9 ? (1.0 - std::exp(-a)) / a : 1.0)
                                + (1.0 - cold) * (b > 1e-9 ? (std::exp(b) - 1.0) / b : 1.0));
        }
    }
    // R^{43−T} は T の指数関数なので、直線の温度なら積分は閉形式
    const double rate = 0.5 * (T0 + T1) < 43.0 ? 2.0 * kLn2 : kLn2;
    const double f0 = std::exp(rate * (T0 - 43.0)), x = rate * (T1 - T0);
    return dt / 60.0 * f0 * (std::fabs(x) > 1e-9 ? (std::exp(x) - 1.0) / x : 1.0 + 0.5 * x);
}

HeatValues typicalHeat(const char *id)
{
    const auto is = [id](const char *name) { return id && std::strcmp(id, name) == 0; };
    if (is("water")) return { 0.60, 4178.0, 0.0 };
    if (is("fat")) return { 0.21, 2348.0, 33.0 };
    if (is("liver")) return { 0.52, 3540.0, 860.0 };
    if (is("bone")) return { 0.32, 1313.0, 10.0 };
    return { 0.49, 3421.0, 37.0 };
}

double perfusionRate(double flow, double density)
{
    return density * flow * 1e-6 / 60.0 * 1050.0 * 3617.0;
}

// ── 1 回の照射 ──────────────────────────────────────────────────────────────
SonicationResult sonicate(const Sonication &in)
{
    SonicationResult out;
    const FocusedFieldResult f = evaluateFocus(in.source, in.medium);
    if (!f.valid || !inside(in.conductivity, 1e-3, 1e3) || !inside(in.heat, 1.0, 1e5)
        || !inside(in.flow_mLminkg, 0.0, 1e5) || !inside(in.on_s, 1e-3, 3600.0) || !inside(in.duty, 0.0, 1.0)
        || !inside(in.off_s, 0.0, 3600.0) || !inside(in.dose_min, 1e-3, 1e9) || !inside(in.base_C, 0.0, 42.0)
        || !inside(in.refine, 1, 8))
        return out;
    const double R = in.source.focalLength_m, alpha = attenuation_Np_per_m(in.medium, in.source.frequency_Hz);
    const double lambda = in.medium.c / in.source.frequency_Hz;

    TissueHeat tissue;
    tissue.conductivity = in.conductivity;
    tissue.capacity = in.medium.rho * in.heat;
    tissue.perfusion = perfusionRate(in.flow_mLminkg, in.medium.rho);

    // 焦点の太さと長さを刻み、まわりは熱の広がる距離まで粗くしながら延ばす
    const double wide = std::min(f.beamWidth6dB_m, in.source.apertureRadius_m);
    const double tall = std::min(7.1 * lambda * f.fNumber * f.fNumber, R);
    const double spread = 4.0 * std::sqrt(tissue.conductivity / tissue.capacity * (in.on_s + in.off_s));
    const double hr = wide / (20.0 * in.refine), hz = std::min(tall / 40.0, wide / 5.0) / in.refine;
    const double growth = 1.0 + 0.06 / in.refine;
    HeatGrid &g = out.grid;
    const int nCore = 40 * in.refine;              // 幅の 2 倍まで等間隔
    for (int i = 0; i <= nCore; ++i) g.r.push_back(i * hr);
    stretch(g.r, g.r.back(), std::max(3.0 * wide, g.r.back()) + spread, hr, growth);
    // 焦点の前後。強い減衰では山が手前へ寄るので、手前は音源の縁の高さまで取る
    const double rim = capHeight(in.source.apertureRadius_m, R);
    const double lowCore = std::max(rim + 0.02 * (R - rim), R - 1.2 * tall), highCore = R + 1.0 * tall;
    std::vector<double> below;
    stretch(below, lowCore, std::max(rim + 0.01 * (R - rim), lowCore - std::max(spread, 1.5 * tall)), hz, growth);
    g.z.assign(below.rbegin(), below.rend());
    const int nz = std::max(8, int(std::ceil((highCore - lowCore) / hz)));
    for (int i = 0; i <= nz; ++i) g.z.push_back(lowCore + (highCore - lowCore) * i / nz);
    stretch(g.z, highCore, highCore + std::max(spread, 1.5 * tall), hz, growth);

    const std::size_t nr = g.nr(), rows = g.nz(), n = nr * rows;
    if (n > 4000000) return SonicationResult();
    out.intensity.resize(n);
    std::vector<double> q(n), none(n, 0.0);
    for (std::size_t i = 0; i < nr; ++i)
        for (std::size_t k = 0; k < rows; ++k) {
            const double p2 = std::norm(bowlPressure(in.source, in.medium, f.surfaceVelocity_mps, alpha, g.rc(i), g.zc(k)));
            const std::size_t at = g.at(i, k);
            out.intensity[at] = p2 / (2.0 * in.medium.rho * in.medium.c);
            q[at] = 2.0 * alpha * out.intensity[at] * in.duty;
            out.absorbed_W += q[at] * g.volume(i, k);
        }

    // 時間: 始めと、止めた直後を細かく (t ∝ n²)
    HeatStepper stepper(g, tissue);
    std::vector<double> x(n, 0.0), before(n, 0.0), top(n, 0.0);
    out.dose.assign(n, 0.0);
    std::vector<std::vector<float>> keep;          // あとで、いちばん熱くなった点の履歴を取り出す
    out.time.push_back(0.0);
    keep.push_back(std::vector<float>(rows, 0.0f));
    const int steps = 100 * in.refine;
    double start = 0.0;
    for (int phase = 0; phase < 2; ++phase) {
        const double length = phase ? in.off_s : in.on_s;
        if (!(length > 0.0)) break;
        for (int s = 1; s <= steps; ++s) {
            const double u0 = double(s - 1) / steps, u1 = double(s) / steps, dt = length * (u1 * u1 - u0 * u0);
            before = x;
            stepper.step(x, phase ? none : q, dt);
            for (std::size_t i = 0; i < n; ++i) {
                out.dose[i] += thermalDose_min(in.base_C + before[i], in.base_C + x[i], dt);
                top[i] = std::max(top[i], x[i]);
            }
            out.time.push_back(start + length * u1 * u1);
            keep.push_back(std::vector<float>(x.begin(), x.begin() + std::ptrdiff_t(rows)));   // 軸のセル
        }
        start += length;
    }
    // 軸の上の最高温度の点
    const std::size_t hot = std::size_t(std::max_element(top.begin(), top.begin() + std::ptrdiff_t(rows)) - top.begin());
    out.hottest_C = in.base_C + top[hot];
    out.hottestZ_m = g.zc(hot);
    for (const std::vector<float> &v : keep) out.focus_C.push_back(in.base_C + double(v[hot]));
    out.peak_C.resize(n);
    for (std::size_t i = 0; i < n; ++i) out.peak_C[i] = in.base_C + top[i];

    // 線量がしきい値を超えた範囲。線量は桁で変わるので、対数で補間する
    const auto level = [&](std::size_t i, std::size_t k) { return std::log(std::max(out.dose[g.at(i, k)], 1e-300) / in.dose_min); };
    const auto cross = [](double x0, double v0, double x1, double v1) { return x0 + (x1 - x0) * v0 / (v0 - v1); };
    double lo = 0.0, hi = 0.0;
    bool any = false;
    for (std::size_t k = 0; k < rows; ++k) {
        if (level(0, k) >= 0.0) {
            const double a = k ? cross(g.zc(k), level(0, k), g.zc(k - 1), level(0, k - 1)) : g.z[0];
            const double b = k + 1 < rows ? cross(g.zc(k), level(0, k), g.zc(k + 1), level(0, k + 1)) : g.z[rows];
            if (!any) lo = level(0, k ? k - 1 : 0) < 0.0 ? a : g.z[0];
            if (k + 1 >= rows || level(0, k + 1) < 0.0) hi = b;
            any = true;
        }
        std::size_t edge = nr;
        for (std::size_t i = nr; i-- > 0;) if (level(i, k) >= 0.0) { edge = i; break; }
        if (edge == nr) continue;
        const double rad = edge + 1 < nr ? cross(g.rc(edge), level(edge, k), g.rc(edge + 1), level(edge + 1, k)) : g.r[nr];
        out.lesionWidth_m = std::max(out.lesionWidth_m, 2.0 * rad);
        out.lesionVolume_m3 += kPi * rad * rad * (g.z[k + 1] - g.z[k]);
    }
    if (any) {
        out.lesionLength_m = hi - lo;
        out.lesionZ0_m = lo;
        // 手前の端は音源の縁の高さで、そこを体温に固定している。近いと、範囲は実際より短く出る
        out.lesionCut = lo - g.z[0] < 0.1 * (R - g.z[0]);
    }
    out.ok = true;
    return out;
}

// ── キャビテーション ────────────────────────────────────────────────────────
double cavitationProbability(double p, double pt, double sigma)
{
    if (!(sigma > 0.0)) return p >= pt ? 1.0 : 0.0;
    return 0.5 * std::erfc((pt - p) / (std::sqrt(2.0) * sigma));
}

FieldExtent fieldExtent(const FocusedSource &src, const Medium &med, double level)
{
    FieldExtent out;
    const FocusedFieldResult f = evaluateFocus(src, med);
    if (!f.valid || !(f.surfaceVelocity_mps > 0.0)) return out;
    const double alpha = attenuation_Np_per_m(med, src.frequency_Hz), R = src.focalLength_m;
    const auto axis = [&](double z) { return std::abs(bowlPressure(src, med, f.surfaceVelocity_mps, alpha, 0.0, z)); };
    // 音源の頂点の近くの細かい縞は数えない: 山は、焦点の前後の主な山
    const double lambda = med.c / src.frequency_Hz, step = lambda * f.fNumber * f.fNumber / 40.0;
    // 焦点から音源の側へ登る (集束した音の軸上の山は、焦点より奥には来ない)
    double z = R;
    for (double best = axis(z);;) {
        const double next = z - step, v = next > 0.0 ? axis(next) : 0.0;
        if (!(v > best)) break;
        z = next;
        best = v;
    }
    out.peak_Pa = axis(z);
    out.peakZ_m = z;
    if (!(out.peak_Pa >= level)) return out;
    const auto walk = [&](const auto &value, double from, double dir, double h, double limit) {
        double x = from, v = value(x);
        while (std::fabs(x - from) < limit) {
            const double nx = x + dir * h, w = nx > 0.0 || dir > 0.0 ? value(nx) : 0.0;
            if (w < level) return x + dir * h * (v - level) / (v - w);
            x = nx;
            v = w;
        }
        return x;
    };
    out.length_m = walk(axis, z, 1.0, step, 20.0 * R) - walk(axis, z, -1.0, step, z);
    const auto side = [&](double r) { return std::abs(bowlPressure(src, med, f.surfaceVelocity_mps, alpha, r, z)); };
    out.width_m = 2.0 * walk(side, 0.0, 1.0, lambda * f.fNumber / 80.0, src.apertureRadius_m);
    return out;
}

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
