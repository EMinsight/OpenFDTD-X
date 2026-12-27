// GaussianProcess.h — ガウス過程回帰 (ベイズ最適化の代理モデル)
// Qt 非依存 / C++17。
//
// 少ない評価点から目的関数の「予測値と自信の無さ」を作る。式は
// C. E. Rasmussen & C. K. I. Williams, Gaussian Processes for Machine Learning
// (MIT Press, 2006) の 2 章・4.2 節・5.4 節:
//
//   相関   R_ij = m(r) + η δ_ij,  m(r) = (1 + √5 r + 5r²/3) exp(−√5 r)
//          r² = Σ_k ((x_ik − x_jk)/ℓ_k)²            (Matérn 5/2、変数ごとの ℓ)
//   平均   μ = 1ᵀR⁻¹y / 1ᵀR⁻¹1                       (一般化最小 2 乗)
//   分散   σ² = (y−μ)ᵀR⁻¹(y−μ) / n
//   予測   m(x) = μ + rᵀR⁻¹(y − μ)
//          s²(x) = σ² [1 − rᵀR⁻¹r + (1 − 1ᵀR⁻¹r)² / 1ᵀR⁻¹1]   (μ の不確かさ込み)
//
// Matérn 5/2 を使うのは、2 乗指数だと「無限に滑らか」と仮定してしまい、
// 離散化誤差の混じるカーネルの結果に当てはまらないため (Snoek 他 2012)。
//
// ℓ と η は周辺尤度を最大にして決める。点が少ないと ℓ が際限なく伸び縮み
// するので、log ℓ に弱い事前分布 (中心 0.5、標準偏差 1) を置く。
//
// 入力は**各変数を [0, 1] に直したもの**を渡すこと (ℓ の探索範囲と事前分布が
// その前提)。
#ifndef OFD_CORE_GAUSSIANPROCESS_H
#define OFD_CORE_GAUSSIANPROCESS_H

#include <vector>

namespace ofd {
namespace optim {

class GaussianProcess {
public:
    // ℓ (変数ごと) と η を固定して当てはめる。
    // 点が 2 未満・長さの食い違い・行列が正定値でないときは false。
    bool fitFixed(const std::vector<std::vector<double>> &x,
                  const std::vector<double> &y,
                  const std::vector<double> &lengths, double nugget);
    // ℓ と η を周辺尤度で決めて当てはめる。2 回目からは前回の値も出発点にする。
    bool fit(const std::vector<std::vector<double>> &x,
             const std::vector<double> &y);

    bool valid() const { return m_valid; }
    // 予測値と標準偏差 (目的関数そのもの。η の雑音は含まない)
    void predict(const std::vector<double> &x, double *mean, double *sd) const;

    const std::vector<double> &lengths() const { return m_len; }
    double nugget() const { return m_nugget; }
    double logLikelihood() const { return m_ll; }   // 定数項を除く

private:
    double corr(const std::vector<double> &a, const std::vector<double> &b) const;
    void solveLower(std::vector<double> &v) const;    // L v' = v
    void solveUpper(std::vector<double> &v) const;    // Lᵀ v' = v

    bool   m_valid = false;
    std::vector<std::vector<double>> m_x;
    std::vector<double> m_len;
    double m_nugget = 1e-8;
    std::vector<double> m_l;         // コレスキー分解 (行優先 n × n)
    std::vector<double> m_alpha;     // R⁻¹(y − μ)
    std::vector<double> m_one;       // L⁻¹ 1
    double m_oneSum = 0.0;           // 1ᵀR⁻¹1
    double m_mu = 0.0, m_var = 0.0, m_ll = 0.0;
};

// 期待改善量 (最小化)。予測 N(mean, sd²) が best をどれだけ下回ると期待できるか:
//   EI = (best − mean) Φ(z) + sd φ(z),  z = (best − mean)/sd
// (Jones, Schonlau & Welch, J. Global Optim. 13, 455 (1998))。sd = 0 なら
// max(best − mean, 0)。
double expectedImprovement(double best, double mean, double sd);

} // namespace optim
} // namespace ofd

#endif // OFD_CORE_GAUSSIANPROCESS_H
