// BandGain.h — 帯域ごとの増減 [dB] を音にかける (壁や囲いを通った音の試聴)。Qt 非依存 / C++14。
//
// 増減は中心周波数の間を、対数の周波数で直線につなぐ。最初と最後の帯域の外は端の値のまま。
// ゼロ位相の FIR なので時刻はずれない。長さと標本化周波数、チャンネル数は入力と同じ。
#pragma once
#include <vector>

#include "AcousticError.h"
#include "AudioBuffer.h"

namespace ofd {
namespace acoustics {

// 周波数 hz での増減 [dB]。bandHz は昇順
double bandGainAt(const std::vector<double> &bandHz, const std::vector<double> &gain_dB, double hz);

AcousticResult<AudioBuffer> applyBandGain(const AudioBuffer &in, const std::vector<double> &bandHz,
                                          const std::vector<double> &gain_dB);

// 全チャンネルを通した平均のレベル [dB re 1]。無音なら -infinity。aWeighted なら A 特性をかけてから測る
double meanLevel_dB(const AudioBuffer &x, bool aWeighted);

} // namespace acoustics
} // namespace ofd
