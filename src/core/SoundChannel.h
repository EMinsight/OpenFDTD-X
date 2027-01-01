// SoundChannel.h — 音速の深さ分布から SOFAR チャネル (海中音道) を調べる。Qt 非依存。
//
// 水平方向に音速が変わらない海では、射線は Snell の法則 cosθ / c = 一定に従い、音源を角度 θ で
// 出た射線は c = c_s / cosθ の深さで折り返す。したがって音源の上下それぞれの最大の音速のうち
// 小さいほうを c_m とすると、|θ| < acos(c_s / c_m) の射線は海面にも海底にも触れずに進む。
// 音速は深さの間を直線で補い、表より深い所は最後の値とする (BELLHOP の入力と同じ扱い)。
#ifndef OFD_CORE_SOUNDCHANNEL_H
#define OFD_CORE_SOUNDCHANNEL_H

#include <vector>

namespace ofd {
namespace channel {

struct Sample { double depth_m, c_mps; };

struct Result {
    bool   valid = false;
    bool   hasAxis = false;            // 音速の最小が海面と海底の間にある
    double axisDepth_m = 0, axisSpeed_mps = 0;
    double sourceSpeed_mps = 0;
    // 海面にも海底にも触れない射線
    bool   trapped = false;
    double limitAngle_deg = 0;         // 音源での水平からの角度の上限
    double upperTurn_m = 0, lowerTurn_m = 0;   // その射線が折り返す深さ
    bool   limitedBySurface = false;   // これを超えると先に触れるのは海面か (偽なら海底)
    // 臨界深度: 軸より上の最大の音速に、軸より下で戻る深さ。海がそれより深い分が depth excess で、
    // 正なら浅い音源の音も海底に触れずに戻る (収束帯ができる)
    bool   hasCriticalDepth = false;
    double criticalDepth_m = 0, depthExcess_m = 0;
};

// profile は深さの順。bottom_m は海底の深さ
Result analyse(const std::vector<Sample> &profile, double bottom_m, double source_m);

} // namespace channel
} // namespace ofd

#endif // OFD_CORE_SOUNDCHANNEL_H
