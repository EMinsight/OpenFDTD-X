// UltrasoundImage.h — 点散乱体を並べた被検体から、アレイの受信波形と画像を作る。
// Qt 非依存 / C++14。
//
// 1 回の送信で素子 m が受ける波形 (送受信を合わせたパルスを g とする):
//   s_m(t) = Σ_s a_s B_m(s) Σ_n w_n B_n(s) g(t − 遅延 n − |s−n|/c − |s−m|/c)
//   B_n(s) = cosβ · sinc((kp/2) sinβ) · e^{−α|s−n|} / |s−n|   (Selfridge ほか 1980)
// 画像は、波形を点 p への往復の時間だけずらして足した値 (整相加算) の絶対値:
//   I(p) = |Σ_送信 Σ_m w_m s_m(送信の波が p に届く時刻 + |p−m|/c)|
//
//   Lines     走査線ごとに送信の焦点を作る (B モード、セクタ走査)
//   PlaneWave 角度を変えた平面波を足し合わせる (Montaldo ほか 2009)
//   Saft      1 素子ずつ、送った素子だけで受ける (開口合成)
//   Tfm       1 素子ずつ送り、全部の素子で受ける (Holmes, Drinkwater & Wilcox 2005)
//
// 含めないもの: アレイの高さ方向、多重反射、散乱体どうしの影、音速のむら、非線形、雑音。
// 素子の指向性は中心周波数の値を使う。吸収は中心周波数の減衰と、周波数に比例する分だけ
// 中心周波数が下がる効果 (α(f) を中心周波数で直線とみなす) を入れる。
#pragma once
#include "ArrayBeam.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ofd {
namespace acoustics {
namespace ultrasound {

struct Scatterer { double x_m, z_m, amp; };

enum ImageMode { ImageLines, ImagePlaneWave, ImageSaft, ImageTfm };

struct ImageInput {
    ArrayBeamInput array;          // planeWaves は使わない (mode と angles で決める)
    ImageMode mode = ImageLines;
    // Lines: 走査線の並び。sector = 開口を動かさず向きを変える (フェーズドアレイ)。
    // そうでなければ開口を 1 素子ずつ、±halfWidth までずらす (コンベックスは面に沿った長さ)
    bool   sector = false;
    double halfSector_deg = 40.0;
    double halfWidth_m = 0.015;    // Lines 以外では画像の横の範囲
    int    lines = 128;            // sector の走査線の数 (2〜1024)
    int    angles = 11;            // PlaneWave (1〜201)、±planeMax_deg
    double depth0_m = 0.005, depth1_m = 0.060;     // 走査線に沿った距離 / 深さ
    int    cols = 240, rows = 320; // 出来上がる画像の点の数 (2〜2000)
    bool   tgc = true;             // 吸収で弱まる分を深さに応じて戻す
    int    threads = 0;            // 0 = 自動。何本でも結果は同じ
};

struct ImageControl {
    std::atomic<bool> cancel{ false };
    std::atomic<int>  done{ 0 }, total{ 0 };
};

struct UltrasoundImage {
    bool   ok = false;             // 入力が範囲外、または途中で止めたら false
    int    cols = 0, rows = 0;
    double x0_m = 0.0, z0_m = 0.0, dx_m = 0.0, dz_m = 0.0;
    std::vector<float> amp;        // 行優先。走査の外側は負
    double peak = 0.0;
    int    elements = 0;           // 走査に要るアレイの素子の数 (開口をずらす分を含む)
    double value(int c, int r) const { return amp[std::size_t(r) * cols + c]; }
};

UltrasoundImage formImage(const ImageInput &in, const std::vector<Scatterer> &scatterers,
                          ImageControl *control = nullptr);

// ── 被検体 ──────────────────────────────────────────────────────────────────
struct Cyst { double x_m, z_m, radius_m, gain; };  // gain 0 = 中に散乱体が無い
struct SpeckleInput {
    double x0_m = -0.015, x1_m = 0.015, z0_m = 0.005, z1_m = 0.060;
    double perArea_m2 = 1.0e7;     // 散乱体の数の密度
    std::uint64_t seed = 1;
    std::vector<Cyst> cysts;
};
// 一様に散らばり、強さが標準正規分布の散乱体 (同じ seed なら、どの環境でも同じ並び)
std::vector<Scatterer> speckle(const SpeckleInput &in);
// 線分に沿って step 以下の間隔で並べた散乱体。強さの合計が amp × 長さ [m]
std::vector<Scatterer> lineReflector(double x0, double z0, double x1, double z1,
                                     double step_m, double ampPerMetre);

// ── 画像から読む値 ──────────────────────────────────────────────────────────
struct PointSpread {
    bool   ok = false;
    double x_m = 0.0, z_m = 0.0, amp = 0.0;    // 最大の位置と値
    double lateral_m = 0.0, axial_m = 0.0;     // −6 dB 幅。範囲の中で下がらなければ 0
};
// (x, z) から半径 search_m の中の最大のまわりを測る
PointSpread measurePoint(const UltrasoundImage &image, double x_m, double z_m, double search_m);

struct RegionStats {
    int    count = 0;
    double mean = 0.0, deviation = 0.0, power = 0.0;   // 振幅の平均・標準偏差、2 乗の平均
};
// 中心からの距離が r0〜r1 で、深さの差が height 以内の点
RegionStats regionStats(const UltrasoundImage &image, double x_m, double z_m, double r0, double r1,
                        double height_m = 1e9);

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
