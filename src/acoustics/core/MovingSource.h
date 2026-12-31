// MovingSource.h — 直方体の室の中を動く音源を、止まった受音点で聴く。Qt 非依存 / C++14
//
// 直接音と movingOrder 回までの鏡面反射は、音源の標本を 1 つずつ、出した瞬間の位置からの遅れと
// 強さで受音点の時刻へ置く。遅れが動くので、音の高さの変化 (ドップラー効果) と、点音源の式の
// 1/(r|1 − M_r|) の強さの変化は、そのまま出る (M_r = 受音点へ向かう速さ ÷ 音速)。
// 両耳の応答は 5 ms ごとの位置で計算し、間は直線でつなぐ。波面の時刻は標本ごとに計算する。
//
// 残り (それより多い回数の反射と、壁で散乱した音) は、道筋の上に spacing_m おきに置いた点の
// 止まった RIR を畳み込み、近い点へ重みを移していく (重みの二乗の和が 1)。この部分にドップラー効果は無い。
//
// 受音点の正面 (頭の向き) も動かせる。動く経路は音が届く瞬間の向きで、残りの響きは 30° おきの向きの RIR をつないで計算する。
#pragma once
#include <functional>
#include <vector>

#include "SpatialRir.h"

namespace ofd {
namespace acoustics {

// 発火からの時刻 [s] (0 以上) → 位置 [m] (室の座標)。複数のスレッドからは呼ばない
typedef std::function<void(double seconds, double pos[3])> Trajectory;

enum class MotionProblem { None, OutsideRoom, InsideHead, TooFast, NotFinite };
struct MotionCheck {
    MotionProblem problem;
    double seconds;               // 初めて条件を外れた時刻
    double nearest, fastest;      // 受音点との最小の距離 [m]、最大の速さ [m/s]
    MotionCheck() : problem(MotionProblem::None), seconds(0.0), nearest(1e300), fastest(0.0) {}
};
constexpr double kFastestSource = 100.0;    // [m/s]
// headRadius > 0 なら、頭の中 (kNearestRadii) も調べる。1 ms おき
MotionCheck checkMotion(const ShoeboxRoom &room, const double receiver[3], const Trajectory &where,
                        double seconds, double headRadius);

struct MovingConfig {
    SpatialRirConfig rir;         // 形式・頭・長さなど。maxOrder は反射全体の上限
    int    movingOrder;           // この回数までの反射を動かす
    std::function<double(double)> facing;   // 時刻 [s] (0 以上、音が終わった後も) → 正面の方位 [°] (室の座標)。空なら rir.facing_deg のまま
    bool   aimAtReceiver;         // 音源の指向性の軸を、いつも受音点へ向ける (source.aim は使わない)
    double spacing_m;             // 残りの響きを計算する点の間隔。多すぎれば広げる
    int    maxPoints;             // 正面が動くときは、この 2 倍まで
    MovingConfig() : rir(), movingOrder(2), facing(), aimAtReceiver(false), spacing_m(1.0), maxPoints(8) {}
};
constexpr std::size_t kMovingMaxSamples = 15000000;      // 48 kHz で 5 分あまり

struct MovingAudio {
    AudioBuffer audio;
    MotionCheck motion;
    int  points;                  // 残りの響きを計算した点の数
    SpatialRir tail;              // 残りの響きのうち、最も長いもの (shortened はどれかが短くなったとき)
    MovingAudio() : points(0) {}
};
// source.pos は使わない (where が決める)。dry は 1 チャネル、c.rir.sampleRateHz
AcousticResult<MovingAudio> renderMovingSource(const ShoeboxRoom &room, const IsmSource &source, const Trajectory &where,
                                               const double receiver[3], const std::vector<double> &dry, const MovingConfig &c,
                                               const std::function<bool(double)> &progress = nullptr);

} // namespace acoustics
} // namespace ofd
