// MeasuredHead.h — 測定した両耳の伝達関数 (HRIR) を、任意の向きで使えるようにする。Qt 非依存 / C++14
//
// 向きごとに波面の着く時刻 (なだらかにした波形が最大値の 10 % を初めて超える所から決める) を取り除いてそろえてから、まわりの 3 点で補間する。
// 時刻も同じ重みで補間して戻す。そろえずに混ぜると、時刻のずれた波が打ち消し合って高い音が消える。
// 3 点は、測った向きを三角形の網に張ったうちの、その向きを囲むもの。重みはその向きを 3 点の向きの和で表す係数。
// 測った向きでは、測った応答そのものになる。網で囲めない所 (半球や水平面だけの測定) は、最も近い 3 点で代える。
//
// 時刻の基準は、両耳・全方向の平均が 0 (頭の中心に着く時刻とみなす)。
// 大きさは、500 Hz〜2 kHz の全方向の平均を、剛な球の頭 (SphericalHead) にそろえる
// (ファイルの大きさの基準は、測定ごとに違う)。
//
// 近い距離でも測ったデータは、距離ごとに 1 つの頭にして持つ (rings)。使う側は mix で、その距離をはさむ 2 つの
// 測定と重みを得て、それぞれを球の比で目的の距離に直してから混ぜる。近い測定の時刻と大きさの基準は、最も遠い
// 測定を球の比でその距離に直したものに、全方向の平均でそろえる (距離ごとの大きさはファイルの値を使わない)。
#pragma once
#include <cstddef>
#include <memory>
#include <vector>

#include "AcousticError.h"

namespace ofd {
namespace acoustics {

// 測定値。向きは頭から見て x = 前、y = 左、z = 上 (長さは問わない)
struct HeadImpulses {
    double sampleRateHz;
    std::size_t taps;
    std::vector<double> direction;         // 向き × 3
    std::vector<float>  impulse;           // 向き × 2 (左、右) × taps
    std::vector<double> delaySamples;      // 向き × 2。空なら 0
    double distance_m;                     // 測ったときの音源の距離。0 なら不明 (十分に遠いとみなす)
    HeadImpulses() : sampleRateHz(0.0), taps(0), distance_m(0.0) {}
};

class MeasuredHead {
public:
    // sampleRateHz = 使う側のサンプリング周波数。測定と違えば変換する
    // nearer = 近い距離での測定 (距離ごと、順は問わない)。使えないものは rings に入らない
    static AcousticResult<std::shared_ptr<const MeasuredHead>> build(const HeadImpulses &in, double sampleRateHz,
                                                                     const std::vector<HeadImpulses> &nearer = {});

    struct Blend { int at[3]; double weight[3]; };
    Blend blend(const double unit[3]) const;
    // 波面の着く時刻 [s] (頭の中心が基準)。耳は 0 左、1 右
    double arrival(const Blend &b, int ear) const;
    // 遅延 pre() + phase (0〜1 サンプル) の FIR、taps() 点
    void kernel(const Blend &b, int ear, double phase, double *out) const;

    double sampleRateHz() const { return m_fs; }
    int taps() const { return m_taps; }
    int pre() const { return m_pre; }
    double earliest() const { return m_earliest; }         // 最も早い arrival [s]
    std::size_t directions() const { return m_dir.size() / 3; }
    double distance_m() const { return m_distance; }       // 測定の距離。0 なら不明
    double widestGap_deg() const { return m_gap; }         // 測った向きから最も離れた向きまでの角度

    const std::vector<std::shared_ptr<const MeasuredHead>> &rings() const { return m_rings; }     // 近い順
    // 向き unit・距離 distance の点音源に使う測定。limit = 点音源として扱う最も遠い距離 (ここでは最も遠い測定だけになる)。
    // 近い測定で測っていない向きの重みは、最も遠い測定へ回す
    struct Share { const MeasuredHead *head; Blend at; double weight; };
    struct Mix { Share part[3]; int count; };
    Mix mix(const double unit[3], double distance, double limit) const;

private:
    static AcousticResult<std::shared_ptr<MeasuredHead>> make(const HeadImpulses &in, double sampleRateHz, int taps);
    bool settle(const MeasuredHead &far);                  // 時刻と大きさを far にそろえる
    double trust(const double unit[3], const Blend &b) const;              // 測った向きの近くなら 1、離れると 0
    std::vector<std::shared_ptr<const MeasuredHead>> m_rings;
    double m_spacing = 0.0;                                // 隣の測った向きまでの角度 [rad] (中央値)
    double m_fs = 0.0, m_earliest = 0.0, m_gap = 0.0, m_distance = 0.0;
    int m_taps = 0, m_pre = 0;
    std::vector<double> m_dir, m_arrival;                  // 向き × 3、向き × 2
    std::vector<float> m_kernel;                           // 向き × 2 × (位相 + 1) × taps
    struct Tri { int s[3]; double inverse[9]; };           // 列が 3 点の向きの行列の逆
    std::vector<Tri> m_tri;
    // 方位・仰角の升ごとの候補 (囲む三角形、近い点)
    std::vector<std::vector<int>> m_around, m_near;
};

} // namespace acoustics
} // namespace ofd
