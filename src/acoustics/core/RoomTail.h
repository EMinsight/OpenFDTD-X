// RoomTail.h — 音に部屋の響きと暗騒音を付ける (壁や囲いを通った音の試聴)。Qt 非依存 / C++14。
//
// 響きは、指数で減る雑音との畳み込み (拡散した音場の残響。60 dB 下がるのに reverbSeconds)。初期反射の並びや、
// 周波数による違いは無い。乱数の種は決まっているので、同じ入力なら同じ音になる。
#pragma once
#include <cstddef>

#include "AcousticError.h"
#include "AudioBuffer.h"

namespace ofd {
namespace acoustics {

constexpr double kLongestTail = 20.0;    // [s]

// 全体のエネルギー (全チャンネルの二乗和) は変えない。鳴り続ける音の大きさも変わらない。
// 長さは reverbSeconds だけ延びる。チャンネルごとに別の雑音を使う
AcousticResult<AudioBuffer> addRoomTail(const AudioBuffer &in, double reverbSeconds);

// 1/3 オクターブごとの強さが等しい雑音 (ピンク)。大きさは決めていない
AcousticResult<AudioBuffer> pinkNoise(double sampleRateHz, std::size_t samples, std::size_t channels);

} // namespace acoustics
} // namespace ofd
