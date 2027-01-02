// HeadMicrophone.h — ダミーヘッドの耳に入れたマイクの特性。Qt 非依存 / C++14
//
// 1. 拡散音場での平坦化。頭の応答を、全方向のエネルギーの平均が平坦になるように補正する (左右共通の最小位相の
//    フィルター)。録音用のダミーヘッドはこの補正をして売られている。頭の応答のままだと、ヘッドホンで聴く人の耳で
//    もう一度同じ種類の色が付く。左右の差と、向きによる違いは変わらない。
// 2. 自己雑音。A 特性の等価雑音レベルに合わせた白色雑音を、左右で別々に足す。決まった乱数列なので、毎回同じ結果。
#pragma once
#include <memory>
#include <vector>

#include "AcousticError.h"
#include "AudioBuffer.h"
#include "MeasuredHead.h"
#include "SphericalHead.h"

namespace ofd {
namespace acoustics {

struct HeadMicrophone {
    double noise_dBA;             // 自己雑音の等価レベル [dB(A)]。−100 以下なら足さない
    double maxLevel_dB;           // 歪まずに録れる最大の音圧レベル (正弦波の実効値) [dB]
    HeadMicrophone() : noise_dBA(16.0), maxLevel_dB(135.0) {}
};

constexpr double kDiffuseLow_Hz = 100.0, kDiffuseHigh_Hz = 16000.0;    // 補正する範囲。外は端の値のまま
constexpr double kDiffuseMost_dB = 15.0;                               // 補正量の上限 (増減とも)

// 左右の耳と全方向で平均した |応答|²。0〜標本化の半分を等分した points + 1 点 (points は 2 の冪)
AcousticResult<std::vector<double>> diffuseFieldPower(const SphericalHead &head, const std::shared_ptr<const MeasuredHead> &measured,
                                                      double sampleRateHz, std::size_t points);
// それを打ち消す最小位相の FIR (1/3 オクターブでならしてから逆にする)
AcousticResult<std::vector<double>> diffuseFieldEqualizer(const SphericalHead &head, const std::shared_ptr<const MeasuredHead> &measured,
                                                          double sampleRateHz);

// A 特性をかけた実効値が rmsA になる白色雑音を、チャネルごとに別々に足す
void addWhiteNoise(AudioBuffer *x, double rmsA);

} // namespace acoustics
} // namespace ofd
