// ImageSource.h — 直方体の室の鏡像法 (反射次数の打ち切りなし)。Qt 非依存 / C++14
//
// 直方体では、どの鏡像も受音点から必ず見える (壁で隠れない) ので、可視判定は要らず、
// 時間で打ち切るだけで決まった時間までの鏡面反射がすべて入る。
//
//   鏡像の位置   x = (1 − 2p) x_s + 2 m L   (p = 0, 1、m は整数。y, z も同じ)
//   反射の回数   x = 0 の壁で |m − p| 回、x = L の壁で |m| 回
//   振幅         (1/r)·Π R^回数·10^(−a r/20)      a は空気吸収 [dB/m]
//
// 出典: J. B. Allen and D. A. Berkley, J. Acoust. Soc. Am. 65(4), 943-950 (1979)。
// 壁が剛 (R = 1) なら、この和は波動方程式の厳密解 (モードの和) に一致する。吸音のある
// 壁では幾何音響の近似で、低い周波数 (波長が室や吸音面と同じ程度) では合わない。
//
// 反射率は 2 通り (外部ソルバーと同じ — ADR-0011)
//   既定          R = √(1 − α)。角度に依らない
//   角度依存      α をランダム入射の値として読み、Paris の式の逆から ζ を求めて
//                 R(θ) = (ζ cosθ − 1)/(ζ cosθ + 1)
//
// 含まないもの: 拡散反射、回折、室内の物、直方体でない室。
#pragma once
#include <functional>

namespace ofd {
namespace acoustics {

// 125 Hz 〜 16 kHz のオクターブ
constexpr int kIsmBands = 8;
extern const double kIsmBandHz[kIsmBands];

struct ShoeboxRoom {
    double size[3];                    // [m]。室は 0..size
    double alpha[6][kIsmBands];        // x=0, x=L, y=0, y=W, z=0, z=H の面
    double airDbPerM[kIsmBands];
    double scatter[6][kIsmBands];      // 面ごとの散乱係数 0〜1。鏡像の gain には入らない (SpatialRir が使う)
    bool   angleDependent;
    double soundSpeed;                 // [m/s]
    ShoeboxRoom();
    void setScatter(int band, double s);   // 6 面とも同じ値
};

// 1 次の指向性 D = a + (1 − a) cosθ (ADR-0014 と同じ)。a = 1 で無指向
struct IsmSource {
    double pos[3];
    double gain;                       // 1 m での振幅
    double delaySeconds;
    double a[kIsmBands];
    double aim[3];                     // 長さは問わない。a が 1 なら使わない
    IsmSource();
};

struct ImagePath {
    double distance;                   // [m]
    double delaySeconds;               // 音源の遅延を含む
    double from[3];                    // 受音点から見た、音の来る向き (単位ベクトル)
    int    order;                      // 反射の回数
    int    hit[6];                     // 面ごとの反射の回数 (alpha と同じ並び)
    double gain[kIsmBands];            // 音圧の振幅 (1/r を含む。符号つき)
};

// maxOrder < 0 なら回数で切らない。maxDistance_m までの鏡像を順不同で渡す。visit が false を
// 返したら止める。入力が使えなければ何も渡さず false
bool forEachImage(const ShoeboxRoom &room, const IsmSource &src, const double receiver[3],
                  int maxOrder, double maxDistance_m, const std::function<bool(const ImagePath &)> &visit);

// 距離 d までの鏡像の数の見込み 4πd³/(3V)
double expectedImageCount(const ShoeboxRoom &room, double distance_m);

// ランダム入射の吸音率 α から、角度依存の反射の比インピーダンス ζ を求める (Paris の式の逆、
// 硬い側の枝)。α ≤ 0 は剛 (無限大の代わりに 0 を返す)。0.951 を超える α は上限にとどめる
double zetaFromRandomIncidence(double alpha);
double randomIncidenceAbsorption(double zeta);

} // namespace acoustics
} // namespace ofd
