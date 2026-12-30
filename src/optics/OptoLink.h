// OptoLink.h — 変調器 → 光回路 → 受光器を時間領域でつないだ光リンク。
// Qt 非依存 / C++17。SchematicTab のシミュレーションモード「混合 (光電子共存)」の計算実体。
//
//   PRBS の駆動電圧 → 電極 (1 次の RC) → 位相シフタ (Δφ = π·V·L/VπL)
//   → リングの通過ポート / MZI のバーポート (連続光のレーザ 1 本)
//   → 光電流 R·|E|² → 受光回路 (1 次の RC) → 雑音 → 判定
//
// ── 近似しないもの ─────────────────────────────────────────────────────────
// * リングの中に残っている光 (光子寿命)。通過光を周回ごとの和
//     E(t) = t₁ − κ₁² x(t) Σ_m t₁^m x(t−T)…x(t−mT),  x = t₂·a·e^{−j(φ₀+Δφ)}
//   のまま足すので、変調が寿命より速いときのなまりとリンギングがそのまま出る。
//   Δφ を止めれば PhotonicCircuit の `through()` に一致する。
// * PRBS は周期信号として扱い、RC も周期定常解を閉じた形で求める (過渡は混じらない)。
//
// ── 近似 ───────────────────────────────────────────────────────────────────
// * 位相は電圧に比例し、変調で損失は変わらない。シフタの途中の遅延 (進行波電極の
//   速度不整合) は無い。1 周の間の電圧の変化は出口での値で代表する。
// * 雑音はガウス分布で、判定の瞬間の光量から core/ReceiverNoise で求める。雑音帯域は
//   1 次の RC なので (π/2)·f₃dB。
#ifndef OFD_OPTICS_OPTOLINK_H
#define OFD_OPTICS_OPTOLINK_H

#include <functional>
#include <vector>

#include "../core/ReceiverNoise.h"
#include "PhotonicCircuit.h"

namespace ofd {
namespace optics {

struct OptoLinkConfig {
    bool          useRing = true;       // false = MZI
    RingResonator ring;
    MachZehnder   mzi;
    double shifterLength_um = 2000.0;   // MZI のアーム 1 の位相シフタ (リングは 1 周)
    double vpiL_Vcm = 2.0;              // 位相シフタの VπL
    double lambda_nm = 1550.0;
    double laser_W = 1.0e-3;            // 素子へ入る光
    double bias_V = 0.0;                // 駆動の中心
    double swing_Vpp = 2.0;
    double bitRate_bps = 10.0e9;
    int    prbsOrder = 7;
    int    samplesPerBit = 32;
    double driveBandwidth_Hz = 0.0;     // 電極の 3 dB 帯域 (0 = 制限なし)
    rxnoise::Receiver rx;               // bandwidth_Hz は受光回路の 3 dB 帯域

    double phase(double volt) const;               // Δφ [rad]
    double transmission(double volt) const;        // 静特性 |E|²
    bool   valid() const;
};

struct OptoLinkResult {
    bool   valid = false;
    double dt_s = 0.0;
    std::vector<int>    bits;
    std::vector<double> optical_W;      // 素子の出力 (PRBS 1 周期)
    std::vector<double> current_A;      // 受光回路の出力
    std::vector<std::vector<double>> traces;   // current_A を 2 UI ごとに折り返し [A]
    bool   inverted = false;            // 電圧が高いと暗くなる動作点
    int    sample = 0;                  // 判定した位置 (ビットの先頭から)
    double staticExtinction_dB = 0.0;   // 両端の電圧で止めたとき
    double extinction_dB = 0.0;         // 判定の瞬間の光電流の平均どうし
    double mean1_A = 0.0, mean0_A = 0.0;
    double opening_A = 0.0;             // min(1) − max(0)。負なら閉じている
    double threshold_A = 0.0;
    double average_W = 0.0;             // 受光パワーの平均
    double ber = 0.0;                   // 全ビットの平均 (符号間干渉込み)
    bool   berValid = false;            // 雑音の項が 1 つも無ければ false
    double photonLifetime_s = 0.0;      // リングのエネルギーの寿命 (MZI は 0)
};

OptoLinkResult simulateLink(const OptoLinkConfig &c);

// 両端の電圧で止めたときの光量の差が最大になる波長 [center ± span/2]
double bestWavelength_nm(const OptoLinkConfig &c, double center_nm, double span_nm);

// 周期信号 x (標本の間は直線) を 1 次の低域通過に通した周期定常解
std::vector<double> lowPassPeriodic(const std::vector<double> &x, double dt_s, double f3dB_Hz);

// リングの通過光。phase(t) は 1 周あたりの追加の位相 [rad]
// 残りの周回は、位相がその時点の値で止まっているとして閉じた形で足す
std::complex<double> ringThroughAt(const RingResonator &ring, double lambda_nm, double t_s,
                                   const std::function<double(double)> &phase);

// 上と同じものを t = 0, dt, … の n 点で (phase は周期 n·dt)。周回の数が多いリングは
// 場を 1 周ずつ進め、その間を直線で補う
std::vector<std::complex<double>> ringThroughSeries(const RingResonator &ring, double lambda_nm,
                                                    const std::vector<double> &phase, double dt_s);

} // namespace optics
} // namespace ofd

#endif // OFD_OPTICS_OPTOLINK_H
