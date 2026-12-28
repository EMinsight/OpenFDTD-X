// MeasuredBsdf.cpp
#include "MeasuredBsdf.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace illum {

namespace {

const double kRad = 3.14159265358979323846 / 180.0;

bool rising(const std::vector<double> &v, double lo, double hi)
{
    for (size_t i = 0; i < v.size(); ++i)
        if (!(v[i] >= lo && v[i] <= hi) || (i && !(v[i] > v[i - 1]))) return false;
    return !v.empty();
}

double sq(double x) { return x * x; }

} // namespace

bool MeasuredBsdf::set(std::vector<double> ti, std::vector<double> ts, std::vector<double> ps,
                       const std::vector<double> &values)
{
    *this = MeasuredBsdf();
    if (!rising(ti, 0.0, 90.0) || !rising(ts, 0.0, 90.0) || !rising(ps, 0.0, 360.0)
        || ts.size() < 2 || values.size() != ti.size() * ts.size() * ps.size())
        return false;
    for (double v : values)
        if (!(v >= 0.0) || !std::isfinite(v)) return false;

    const size_t np = ps.size();
    std::vector<size_t> col(np);            // 格子の列 → 表の列
    for (size_t k = 0; k < np; ++k) col[k] = k;
    if (np == 1) {
        if (ti.size() != 1 || ti[0] != 0.0) return false;
        ps = { 0.0, 360.0 };
        col = { 0, 0 };
    } else if (ps.front() != 0.0) {
        return false;
    } else if (ps.back() == 180.0) {
        m_mirror = true;
    } else if (ps.back() != 360.0) {
        // 1 周の最後の 1 区間を閉じる。間が空きすぎていれば測っていない角度がある
        if (360.0 - ps.back() > 1.5 * (ps[np - 1] - ps[np - 2])) return false;
        ps.push_back(360.0);
        col.push_back(0);
    }

    const size_t nt = ts.size();
    for (size_t j = 0; j < ti.size(); ++j) {
        const auto at = [&](size_t i, size_t k) { return values[(j * nt + i) * np + col[k]]; };
        std::vector<double> cdf;
        double sum = 0.0;
        for (size_t i = 0; i + 1 < nt; ++i)
            for (size_t k = 0; k + 1 < ps.size(); ++k) {
                const double mean = 0.25 * (at(i, k) + at(i + 1, k) + at(i, k + 1) + at(i + 1, k + 1));
                sum += mean * 0.5 * (sq(std::sin(ts[i + 1] * kRad)) - sq(std::sin(ts[i] * kRad)))
                     * (ps[k + 1] - ps[k]) * kRad;
                cdf.push_back(sum);
            }
        if (!(sum > 0.0)) { *this = MeasuredBsdf(); return false; }
        m_cdf.push_back(std::move(cdf));
        m_total.push_back(m_mirror ? 2.0 * sum : sum);
    }
    m_ti = std::move(ti);
    m_ts = std::move(ts);
    m_ps = std::move(ps);
    return true;
}

void MeasuredBsdf::sample(double cosI, const double u[5], double out[3]) const
{
    const double ti = std::acos(std::min(1.0, std::max(0.0, cosI))) / kRad;
    const size_t hi = static_cast<size_t>(std::lower_bound(m_ti.begin(), m_ti.end(), ti) - m_ti.begin());
    size_t j = std::min(hi, m_ti.size() - 1);
    if (hi > 0 && hi < m_ti.size()
        && u[0] >= (ti - m_ti[hi - 1]) / (m_ti[hi] - m_ti[hi - 1]))
        j = hi - 1;

    const std::vector<double> &cdf = m_cdf[j];
    const size_t c = std::min(cdf.size() - 1, static_cast<size_t>(
        std::upper_bound(cdf.begin(), cdf.end(), u[1] * cdf.back()) - cdf.begin()));
    const size_t cols = m_ps.size() - 1, i = c / cols, k = c % cols;
    const double q0 = sq(std::sin(m_ts[i] * kRad)), q1 = sq(std::sin(m_ts[i + 1] * kRad));
    const double s = std::sqrt(q0 + (q1 - q0) * u[2]);
    double phi = (m_ps[k] + (m_ps[k + 1] - m_ps[k]) * u[3]) * kRad;
    if (m_mirror && u[4] < 0.5) phi = -phi;
    double x = s * std::cos(phi);
    const double y = s * std::sin(phi);
    // 表の θi と実際の入射角の差だけ、進む向きへずらす。地平線を越えるならずらさない
    const double moved = x + std::sin(ti * kRad) - std::sin(m_ti[j] * kRad);
    if (moved * moved + y * y < 1.0) x = moved;
    out[0] = x;
    out[1] = y;
    out[2] = std::sqrt(std::max(0.0, 1.0 - x * x - y * y));
}

} // namespace illum
} // namespace ofd
