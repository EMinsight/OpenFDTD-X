// SpeechPrivacy.h — 隣の部屋へ漏れる会話の大きさ。Qt 非依存 / C++14。
//
// 話者の部屋・受聴者の部屋とも拡散音場とする。話者は無指向性の点音源とみなし、1 m での大きさから音響パワーを出す。
// 壁以外の経路 (側路・扉の隙間・天井裏) は入らない。
#pragma once
#include <array>

#include "SoundInsulation.h"

namespace ofd {
namespace acoustics {

// 話者の部屋の平均の大きさが、1 m での大きさ (直接音) より何 dB 小さいか。
//   L1 = L(1 m) + 10 log10(4π) + 10 log10(4 / A)、A = 0.161 V / T。響く部屋では負にもなる
double talkerRoomDrop(double volumeM3, double reverbSeconds);

// 1/3 オクターブ 21 帯域のレベル差から、125 Hz〜8 kHz の 7 オクターブのレベル差 (3 帯域のエネルギー平均)。
// 5 kHz より上は計算が無いので、8 kHz には 5 kHz の値を使う
std::array<double, 7> octaveDifference(const std::array<double, insulation::kNumBands> &third_dB);

} // namespace acoustics
} // namespace ofd
