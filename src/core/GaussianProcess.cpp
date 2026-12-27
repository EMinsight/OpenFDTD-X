// GaussianProcess.cpp — 仕様と式の出所は GaussianProcess.h
#include "GaussianProcess.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ofd {
namespace optim {

double GaussianProcess::corr(const std::vector<double> &a,
                             const std::vector<double> &b) const
{
    double r2 = 0.0;
    for (size_t k = 0; k < m_len.size(); ++k) {
        const double d = (a[k] - b[k]) / m_len[k];
        r2 += d * d;
    }
    const double s = std::sqrt(5.0 * r2);
    return (1.0 + s + 5.0 * r2 / 3.0) * std::exp(-s);
}

void GaussianProcess::solveLower(std::vector<double> &v) const
{
    const size_t n = v.size();
    for (size_t i = 0; i < n; ++i) {
        double s = v[i];
        const double *row = &m_l[i * n];
        for (size_t j = 0; j < i; ++j) s -= row[j] * v[j];
        v[i] = s / row[i];
    }
}

void GaussianProcess::solveUpper(std::vector<double> &v) const
{
    const size_t n = v.size();
    for (size_t i = n; i-- > 0;) {
        v[i] /= m_l[i * n + i];
        const double t = v[i];
        const double *row = &m_l[i * n];
        for (size_t j = 0; j < i; ++j) v[j] -= row[j] * t;
    }
}

bool GaussianProcess::fitFixed(const std::vector<std::vector<double>> &x,
                               const std::vector<double> &y,
                               const std::vector<double> &lengths, double nugget)
{
    m_valid = false;
    const size_t n = x.size();
    if (n < 2 || y.size() != n || lengths.empty()) return false;
    for (const std::vector<double> &p : x)
        if (p.size() != lengths.size()) return false;
    for (double l : lengths)
        if (!(l > 0.0)) return false;

    m_x = x;
    m_len = lengths;
    m_nugget = nugget;
    m_l.assign(n * n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j <= i; ++j) {
            double s = corr(x[i], x[j]);
            if (i == j) s += nugget;
            const double *ri = &m_l[i * n], *rj = &m_l[j * n];
            for (size_t k = 0; k < j; ++k) s -= ri[k] * rj[k];
            if (i == j) {
                if (!(s > 0.0)) return false;
                m_l[i * n + i] = std::sqrt(s);
            } else {
                m_l[i * n + j] = s / rj[j];
            }
        }
    }

    m_one.assign(n, 1.0);
    solveLower(m_one);
    std::vector<double> ly = y;
    solveLower(ly);
    m_oneSum = 0.0;
    double oneY = 0.0, logDet = 0.0;
    for (size_t i = 0; i < n; ++i) {
        m_oneSum += m_one[i] * m_one[i];
        oneY += m_one[i] * ly[i];
        logDet += std::log(m_l[i * n + i]);
    }
    m_mu = oneY / m_oneSum;
    double q = 0.0;
    m_alpha.resize(n);
    for (size_t i = 0; i < n; ++i) {
        m_alpha[i] = ly[i] - m_mu * m_one[i];
        q += m_alpha[i] * m_alpha[i];
    }
    solveUpper(m_alpha);
    m_var = q / double(n);
    // σ² を消した (最尤値を入れた) 周辺尤度
    m_ll = -0.5 * double(n) * std::log(std::max(m_var, 1e-300)) - logDet;
    m_valid = std::isfinite(m_ll);
    return m_valid;
}

bool GaussianProcess::fit(const std::vector<std::vector<double>> &x,
                          const std::vector<double> &y)
{
    if (x.size() < 2 || x.front().empty()) { m_valid = false; return false; }
    const size_t d = x.front().size();

    // 未知数 = log ℓ_k と log η。範囲は [0,1] の入力に対するもの
    const double loL = std::log(0.02), hiL = std::log(10.0);
    const double loN = std::log(1e-8), hiN = std::log(0.1);
    const auto score = [&](const std::vector<double> &t) {
        std::vector<double> len(d);
        double prior = 0.0;
        for (size_t k = 0; k < d; ++k) {
            len[k] = std::exp(t[k]);
            const double u = t[k] - std::log(0.5);
            prior -= 0.5 * u * u;
        }
        if (!fitFixed(x, y, len, std::exp(t[d])))
            return -std::numeric_limits<double>::infinity();
        return m_ll + prior;
    };

    std::vector<std::vector<double>> starts;
    if (m_len.size() == d) {
        std::vector<double> t(d + 1);
        for (size_t k = 0; k < d; ++k) t[k] = std::log(m_len[k]);
        t[d] = std::log(m_nugget);
        starts.push_back(t);
    }
    for (double l : { 0.15, 0.5, 1.5 }) {
        std::vector<double> t(d + 1, std::log(l));
        t[d] = std::log(1e-6);
        starts.push_back(t);
    }
    std::vector<double> best;
    double bestScore = -std::numeric_limits<double>::infinity();
    for (std::vector<double> &t : starts) {
        for (size_t k = 0; k < d; ++k) t[k] = std::min(hiL, std::max(loL, t[k]));
        t[d] = std::min(hiN, std::max(loN, t[d]));
        const double s = score(t);
        if (s > bestScore) { bestScore = s; best = t; }
    }
    if (best.empty()) { m_valid = false; return false; }

    // 座標ごとの直接探索 (微分不要。尤度は変数の数 + 1 次元で滑らか)
    for (double step = 1.0; step > 0.06; ) {
        bool improved = false;
        for (size_t k = 0; k <= d; ++k) {
            const double lo = k < d ? loL : loN, hi = k < d ? hiL : hiN;
            const double h = k < d ? step : 3.0 * step;   // η は桁で動く
            for (double sgn : { 1.0, -1.0 }) {
                std::vector<double> t = best;
                t[k] = std::min(hi, std::max(lo, t[k] + sgn * h));
                if (t[k] == best[k]) continue;
                const double s = score(t);
                if (s > bestScore + 1e-9) {
                    bestScore = s;
                    best = t;
                    improved = true;
                    break;
                }
            }
        }
        if (!improved) step *= 0.5;
    }
    std::vector<double> len(d);
    for (size_t k = 0; k < d; ++k) len[k] = std::exp(best[k]);
    return fitFixed(x, y, len, std::exp(best[d]));
}

void GaussianProcess::predict(const std::vector<double> &x, double *mean,
                              double *sd) const
{
    const size_t n = m_x.size();
    std::vector<double> r(n);
    double m = m_mu;
    for (size_t i = 0; i < n; ++i) {
        r[i] = corr(x, m_x[i]);
        m += r[i] * m_alpha[i];
    }
    if (mean) *mean = m;
    if (!sd) return;
    solveLower(r);
    double rr = 0.0, oneR = 0.0;
    for (size_t i = 0; i < n; ++i) {
        rr += r[i] * r[i];
        oneR += r[i] * m_one[i];
    }
    const double v = 1.0 - rr + (1.0 - oneR) * (1.0 - oneR) / m_oneSum;
    *sd = std::sqrt(std::max(0.0, m_var * v));
}

double expectedImprovement(double best, double mean, double sd)
{
    const double d = best - mean;
    if (!(sd > 0.0)) return std::max(d, 0.0);
    const double z = d / sd;
    const double pdf = std::exp(-0.5 * z * z) / std::sqrt(2.0 * 3.14159265358979323846);
    const double cdf = 0.5 * std::erfc(-z / std::sqrt(2.0));
    return std::max(0.0, d * cdf + sd * pdf);
}

} // namespace optim
} // namespace ofd
