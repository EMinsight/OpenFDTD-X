// Optimizer.cpp — PSO / 実数値 GA / ベイズ最適化 (詳細は .h)
#include "Optimizer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ofd {
namespace optim {

namespace {

inline uint64_t splitmix64(uint64_t &x)
{
    x += 0x9E3779B97F4A7C15ull;
    uint64_t z = x;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

inline bool isNan(double v) { return std::isnan(v); }

} // namespace

Optimizer::Optimizer(const std::vector<Variable> &vars, const Options &opt)
    : m_vars(vars), m_opt(opt)
{
    const bool bayes = opt.method == Method::Bayesian;
    m_valid = !vars.empty() && opt.population >= (bayes ? 1 : 2)
              && opt.generations >= 1 && opt.initial >= 0;
    for (const Variable &v : vars)
        if (!(v.hi > v.lo)) m_valid = false;
    if (opt.method == Method::ParticleSwarm && !(opt.c1 + opt.c2 > 4.0))
        m_valid = false;   // 収縮係数が定義されない
    if (bayes && m_valid
        && (opt.population > kMaxBayesEvaluations
            || opt.generations > kMaxBayesEvaluations || initialCount() < 2
            || plannedEvaluations() > kMaxBayesEvaluations))
        m_valid = false;
    if (!m_valid) return;

    m_state = opt.seed;
    seedPopulation();
}

int Optimizer::initialCount() const
{
    if (m_opt.method != Method::Bayesian) return m_opt.population;
    if (m_opt.initial > 0) return m_opt.initial;
    return std::max(m_opt.population, 2 * (static_cast<int>(m_vars.size()) + 1));
}

int Optimizer::plannedEvaluations() const
{
    return initialCount() + m_opt.population * (m_opt.generations - 1);
}

std::vector<double> Optimizer::lengthScales() const
{
    return m_gp.valid() ? m_gp.lengths() : std::vector<double>();
}

double Optimizer::rnd()
{
    return static_cast<double>(splitmix64(m_state) >> 11)
         * (1.0 / 9007199254740992.0);
}

double Optimizer::clampVar(int j, double v) const
{
    const Variable &b = m_vars[static_cast<size_t>(j)];
    return std::min(b.hi, std::max(b.lo, v));
}

bool Optimizer::better(double a, double b) const
{
    if (isNan(a)) return false;          // NaN は必ず負ける
    if (isNan(b)) return true;
    return m_opt.maximize ? (a > b) : (a < b);
}

void Optimizer::seedPopulation()
{
    const int n = static_cast<int>(m_vars.size());
    const int P = initialCount();
    m_pending.assign(static_cast<size_t>(P), std::vector<double>(n, 0.0));

    for (int i = 0; i < P; ++i)
        for (int j = 0; j < n; ++j) {
            const Variable &b = m_vars[static_cast<size_t>(j)];
            // 1 個体目は初期値が指定されていればそこから始める
            // (利用者が「今の設計」を起点にできるように)
            m_pending[static_cast<size_t>(i)][static_cast<size_t>(j)] =
                (i == 0 && b.hasInit) ? clampVar(j, b.init)
                                      : b.lo + (b.hi - b.lo) * rnd();
        }

    if (m_opt.method == Method::Bayesian) {
        // ラテン超方格: 各変数の範囲を P 等分し、どの段にも 1 点ずつ置く
        // (一様乱数のままだと、少ない点数では範囲の一部が丸ごと抜ける)
        for (int j = 0; j < n; ++j) {
            const Variable &b = m_vars[static_cast<size_t>(j)];
            std::vector<int> cell(static_cast<size_t>(P));
            for (int i = 0; i < P; ++i) cell[static_cast<size_t>(i)] = i;
            for (int i = P - 1; i > 0; --i)
                std::swap(cell[static_cast<size_t>(i)],
                          cell[static_cast<size_t>(static_cast<int>(rnd() * (i + 1)))]);
            for (int i = 0; i < P; ++i)
                m_pending[static_cast<size_t>(i)][static_cast<size_t>(j)] =
                    (i == 0 && b.hasInit)
                        ? clampVar(j, b.init)
                        : b.lo + (b.hi - b.lo)
                                     * (cell[static_cast<size_t>(i)] + rnd()) / P;
        }
        return;
    }

    if (m_opt.method == Method::ParticleSwarm) {
        m_vel.assign(static_cast<size_t>(P), std::vector<double>(n, 0.0));
        m_pbest = m_pending;
        m_pbestVal.assign(static_cast<size_t>(P),
                          std::numeric_limits<double>::quiet_NaN());
    }
}

void Optimizer::tell(const std::vector<double> &values)
{
    if (!m_valid || done()) return;
    if (values.size() != m_pending.size()) return;   // 数が合わなければ進めない

    for (size_t i = 0; i < values.size(); ++i) {
        if (isNan(values[i])) continue;
        ++m_evaluations;
        if (!m_hasBest || better(values[i], m_bestValue)) {
            m_best = m_pending[i];
            m_bestValue = values[i];
            m_hasBest = true;
        }
    }

    if (m_opt.method == Method::Bayesian)
        for (size_t i = 0; i < values.size(); ++i) {
            std::vector<double> u(m_vars.size());
            for (size_t j = 0; j < u.size(); ++j)
                u[j] = (m_pending[i][j] - m_vars[j].lo)
                       / (m_vars[j].hi - m_vars[j].lo);
            m_seenX.push_back(u);
            m_seenY.push_back(values[i]);
        }

    ++m_generation;
    if (done()) { m_pending.clear(); return; }
    if (m_opt.method == Method::Bayesian) { stepBayes(); return; }

    if (m_opt.method == Method::ParticleSwarm) stepPso(values);
    else                                       stepGa(values);
}

// ── PSO (Clerc–Kennedy の収縮係数) ─────────────────────────────────────────
void Optimizer::stepPso(const std::vector<double> &values)
{
    const int n = static_cast<int>(m_vars.size());
    const int P = m_opt.population;
    const double phi = m_opt.c1 + m_opt.c2;
    const double chi = 2.0 / std::fabs(2.0 - phi
                                       - std::sqrt(phi * phi - 4.0 * phi));

    // 個体最良の更新
    for (int i = 0; i < P; ++i) {
        const size_t u = static_cast<size_t>(i);
        if (isNan(m_pbestVal[u]) || better(values[u], m_pbestVal[u])) {
            if (!isNan(values[u])) {
                m_pbest[u] = m_pending[u];
                m_pbestVal[u] = values[u];
            }
        }
    }

    for (int i = 0; i < P; ++i) {
        const size_t u = static_cast<size_t>(i);
        for (int j = 0; j < n; ++j) {
            const size_t w = static_cast<size_t>(j);
            const double r1 = rnd(), r2 = rnd();
            // 個体最良がまだ無い (全部 NaN だった) 粒子は自分自身を使う
            const double p = isNan(m_pbestVal[u]) ? m_pending[u][w]
                                                  : m_pbest[u][w];
            const double g = m_hasBest ? m_best[w] : m_pending[u][w];
            double v = chi * (m_vel[u][w]
                              + m_opt.c1 * r1 * (p - m_pending[u][w])
                              + m_opt.c2 * r2 * (g - m_pending[u][w]));
            double x = m_pending[u][w] + v;
            const double xc = clampVar(j, x);
            if (xc != x) v = 0.0;        // 吸収壁: 壁に当たった成分は止める
            m_vel[u][w] = v;
            m_pending[u][w] = xc;
        }
    }
}

// ── 実数値 GA (トーナメント + SBX + 多項式突然変異 + エリート保存) ─────────
void Optimizer::stepGa(const std::vector<double> &values)
{
    const int n = static_cast<int>(m_vars.size());
    const int P = m_opt.population;
    const double pm = (m_opt.mutationRate >= 0.0)
                          ? m_opt.mutationRate : 1.0 / n;

    auto tournament = [&]() -> const std::vector<double>& {
        const int a = static_cast<int>(rnd() * P) % P;
        const int b = static_cast<int>(rnd() * P) % P;
        const size_t ua = static_cast<size_t>(a), ub = static_cast<size_t>(b);
        return better(values[ua], values[ub]) ? m_pending[ua] : m_pending[ub];
    };

    std::vector<std::vector<double>> next;
    next.reserve(static_cast<size_t>(P));
    // エリート: これまでの最良を必ず 1 個体残す (最良値が悪化しない)
    if (m_hasBest) next.push_back(m_best);

    while (static_cast<int>(next.size()) < P) {
        std::vector<double> c1 = tournament();
        std::vector<double> c2 = tournament();

        if (rnd() < m_opt.crossoverRate) {
            for (int j = 0; j < n; ++j) {
                const size_t w = static_cast<size_t>(j);
                // SBX (Deb & Agrawal 1995)
                if (rnd() > 0.5) continue;
                if (std::fabs(c1[w] - c2[w]) < 1e-14) continue;
                const double u = rnd();
                const double beta = (u <= 0.5)
                    ? std::pow(2.0 * u, 1.0 / (m_opt.etaC + 1.0))
                    : std::pow(1.0 / (2.0 * (1.0 - u)), 1.0 / (m_opt.etaC + 1.0));
                const double x1 = c1[w], x2 = c2[w];
                c1[w] = clampVar(j, 0.5 * ((1.0 + beta) * x1 + (1.0 - beta) * x2));
                c2[w] = clampVar(j, 0.5 * ((1.0 - beta) * x1 + (1.0 + beta) * x2));
            }
        }
        // 多項式突然変異 (Deb & Goyal 1996)
        auto mutate = [&](std::vector<double> &c) {
            for (int j = 0; j < n; ++j) {
                if (rnd() >= pm) continue;
                const size_t w = static_cast<size_t>(j);
                const Variable &b = m_vars[w];
                const double span = b.hi - b.lo;
                const double u = rnd();
                const double delta = (u < 0.5)
                    ? std::pow(2.0 * u, 1.0 / (m_opt.etaM + 1.0)) - 1.0
                    : 1.0 - std::pow(2.0 * (1.0 - u), 1.0 / (m_opt.etaM + 1.0));
                c[w] = clampVar(j, c[w] + delta * span);
            }
        };
        mutate(c1);
        mutate(c2);

        next.push_back(c1);
        if (static_cast<int>(next.size()) < P) next.push_back(c2);
    }

    m_pending.swap(next);
}

// ── ベイズ最適化 (ガウス過程 + 期待改善量) ─────────────────────────────────
void Optimizer::stepBayes()
{
    const size_t n = m_vars.size();
    const size_t q = static_cast<size_t>(m_opt.population);
    m_pending.assign(q, std::vector<double>(n, 0.0));
    const auto store = [&](size_t i, const std::vector<double> &u) {
        for (size_t j = 0; j < n; ++j)
            m_pending[i][j] = clampVar(static_cast<int>(j), m_vars[j].lo
                                       + (m_vars[j].hi - m_vars[j].lo) * u[j]);
    };
    const auto randomPoint = [&] {
        std::vector<double> u(n);
        for (double &v : u) v = rnd();
        return u;
    };

    // 代理モデルは常に「小さいほど良い」向きで持つ
    const double sign = m_opt.maximize ? -1.0 : 1.0;
    std::vector<std::vector<double>> x = m_seenX;
    std::vector<double> y;
    double worst = -std::numeric_limits<double>::infinity();
    double best = std::numeric_limits<double>::infinity();
    size_t bestAt = 0;
    for (size_t i = 0; i < m_seenY.size(); ++i) {
        if (isNan(m_seenY[i])) continue;
        const double v = sign * m_seenY[i];
        worst = std::max(worst, v);
        if (v < best) { best = v; bestAt = i; }
    }
    for (double v : m_seenY) y.push_back(isNan(v) ? worst : sign * v);

    // まだ 1 点も取れていない / 全点が同じ値 — 手掛かりが無いので散らす
    if (!(worst > best) || !m_gp.fit(x, y)) {
        for (size_t i = 0; i < q; ++i) store(i, randomPoint());
        return;
    }

    std::vector<double> anchor = x[bestAt];
    for (size_t i = 0; i < q; ++i) {
        // 候補: 一様乱数 + 最良点の周り (幅を 3 段階)。上位を直接探索で詰める
        const int cand = 400 + 200 * static_cast<int>(std::min<size_t>(n, 8));
        std::vector<double> pick = randomPoint(), wide = pick;
        double pickEi = -1.0, wideSd = -1.0;
        const auto consider = [&](const std::vector<double> &u) {
            double m = 0.0, s = 0.0;
            m_gp.predict(u, &m, &s);
            const double ei = expectedImprovement(best, m, s);
            if (s > wideSd) { wideSd = s; wide = u; }
            if (ei > pickEi) { pickEi = ei; pick = u; return true; }
            return false;
        };
        for (int c = 0; c < cand; ++c) {
            std::vector<double> u = randomPoint();
            if (c % 2) {
                static const double kWidth[3] = { 0.2, 0.05, 0.01 };
                const double w = kWidth[(c / 2) % 3];
                for (size_t j = 0; j < n; ++j)
                    u[j] = std::min(1.0, std::max(0.0,
                               anchor[j] + w * (2.0 * u[j] - 1.0)));
            }
            consider(u);
        }
        for (double step = 0.05; step > 1e-4; ) {
            bool improved = false;
            for (size_t j = 0; j < n; ++j)
                for (double sgn : { 1.0, -1.0 }) {
                    std::vector<double> u = pick;
                    u[j] = std::min(1.0, std::max(0.0, u[j] + sgn * step));
                    if (u[j] != pick[j] && consider(u)) improved = true;
                }
            if (!improved) step *= 0.5;
        }
        // 改善の見込みがどこにも無い / 試した点と同じなら、一番自信の無い所へ
        bool repeat = false;
        for (const std::vector<double> &p : x) {
            double d = 0.0;
            for (size_t j = 0; j < n; ++j) d = std::max(d, std::fabs(p[j] - pick[j]));
            if (d < 1e-6) { repeat = true; break; }
        }
        if (repeat || !(pickEi > 1e-12 * (worst - best))) pick = wide;
        store(i, pick);

        if (i + 1 < q) {   // 予測値が出たものと仮置きして次を選ぶ
            double m = 0.0;
            m_gp.predict(pick, &m, nullptr);
            x.push_back(pick);
            y.push_back(m);
            // 仮の値も「最良」に数える。数えないと、選んだばかりの点が
            // 「確実に改善する点」のまま残り、残りの点もそこへ集まる
            best = std::min(best, m);
            const std::vector<double> len = m_gp.lengths();
            if (!m_gp.fitFixed(x, y, len, std::max(m_gp.nugget(), 1e-8))) {
                for (size_t k = i + 1; k < q; ++k) store(k, randomPoint());
                return;
            }
        }
    }
}

} // namespace optim
} // namespace ofd
