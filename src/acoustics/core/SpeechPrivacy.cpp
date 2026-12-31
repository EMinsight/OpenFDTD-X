// SpeechPrivacy.cpp — 隣の部屋へ漏れる会話の大きさ
#include "SpeechPrivacy.h"

#include <cmath>
#include <cstddef>

namespace ofd {
namespace acoustics {

double talkerRoomDrop(double volumeM3, double reverbSeconds)
{
    const double power = 10.0 * std::log10(4.0 * 3.14159265358979323846);      // 1 m での大きさ → 音響パワー
    return -insulation::reverberantLevel(power, insulation::sabineAbsorption(volumeM3, reverbSeconds));
}

std::array<double, 7> octaveDifference(const std::array<double, insulation::kNumBands> &third_dB)
{
    std::array<double, 7> out;
    for (std::size_t k = 0; k < 6; ++k) {
        double sum = 0.0;
        for (std::size_t i = 3 + 3 * k; i < 6 + 3 * k; ++i) sum += std::pow(10.0, -third_dB[i] / 10.0);
        out[k] = -10.0 * std::log10(sum / 3.0);
    }
    out[6] = third_dB.back();
    return out;
}

} // namespace acoustics
} // namespace ofd
