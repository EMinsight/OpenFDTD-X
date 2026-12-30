// ExcessPhase.h — 直接音の位相のずれ (過剰群遅延) と最小位相への補正。Qt 非依存 / C++14。
//
// 伝達関数 H は、振幅だけから決まる最小位相 Hmin と、振幅 1 の全域通過 A の積になる。
// A の群遅延が「過剰群遅延」で、帯域ごとに違うと音が時間的に散る。Hmin の位相は
// ln|H| のヒルベルト変換なので、実ケプストラムを因果側に折り返して求める
// (Oppenheim & Schafer, Discrete-Time Signal Processing, 12 章)。
//
// 帯域の遅延は Σ|X|²τ / Σ|X|² (エネルギー重みの群遅延 = 帯域成分の時間重心)。
// τ|X|² = Re(Y X*)、Y = FFT(n·x[n]) なので、位相の巻き戻しが要らない。
#pragma once
#include <cstddef>
#include <vector>

#include "AcousticError.h"
#include "ArrayView.h"

namespace ofd {
namespace acoustics {

struct ExcessPhaseConfig {
    double preSeconds;    // 直接音の前に含める長さ (前に漏れる応答も見る)
    double postSeconds;   // 直接音の後に含める長さ。最初の反射より短くすること

    ExcessPhaseConfig() : preSeconds(0.005), postSeconds(0.010) {}
};

struct ExcessPhaseBand {
    double centerHz;
    bool   valid;         // 区間が帯域を分解できる長さで、fs/2 に収まり、成分がある
    double delaySeconds;  // 最も早い有効帯域を 0 とした過剰群遅延
    double thresholdSeconds; // 可聴しきい値の目安 (Blauert & Laws 1978)

    ExcessPhaseBand() : centerHz(0), valid(false), delaySeconds(0), thresholdSeconds(0) {}
};

struct ExcessPhaseResult {
    std::vector<ExcessPhaseBand> bands;  // 500 Hz〜8 kHz のオクターブ帯域
    int  worst;            // しきい値との比が最大の帯域の添字 (有効帯域が 2 未満なら -1)
    bool belowThreshold;   // 全ての有効帯域がしきい値以下
    double windowSeconds;  // 実際に使った区間の長さ

    ExcessPhaseResult() : bands(), worst(-1), belowThreshold(false), windowSeconds(0) {}
};

// directIndex: 直接音のサンプル位置
AcousticResult<ExcessPhaseResult>
analyzeExcessPhase(ArrayView<const double> rir, double sampleRateHz, std::size_t directIndex,
                   const ExcessPhaseConfig &config = ExcessPhaseConfig());

// 直接音から求めた全域通過の逆 (振幅 1) を、全チャンネルの全長に掛ける。
// 振幅特性は変わらず、直接音が最小位相になる。直接音の平均の時刻は 1 標本以内で保つ。
// reference (補正を求める信号) は channels と同じ長さ・同じ時間軸であること。
AcousticResult<std::vector<std::vector<double>>>
correctExcessPhase(ArrayView<const double> reference,
                   const std::vector<std::vector<double>> &channels, double sampleRateHz,
                   std::size_t directIndex, const ExcessPhaseConfig &config = ExcessPhaseConfig());

} // namespace acoustics
} // namespace ofd
