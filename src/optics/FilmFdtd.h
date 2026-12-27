// FilmFdtd.h — 多層薄膜を OpenFDTD で解いて特性行列法と突き合わせる — Qt 非依存
//
// 膜は横方向に一様なので、x・y を 1 セルの周期境界にした擬似 1 次元の格子で
// 垂直入射を解く。入射媒質の中の全面に置いた給電で平面波のパルスを出し、カーネルの
// S パラメータ (観測点 #1 の前後 1 セルから進行波と後退波を分けるもの) で
//     R = |S11|²,   T = |S21|²·n_sub/n0
// を読む。計算はカーネル (ofd) が別プロセスで行い、ここは入力を作って表を読むだけ。
//
// 前提と、それを比べる側にも揃えるところ:
//   - 垂直入射だけ (斜入射は周期境界の位相差が要る)。
//   - 材料は帯域の中心周波数での値に固定する。吸収は導電率 σ = ω0·ε0·2nk で
//     表すので、中心から離れると ε'' = σ/(ωε0) と変わる。filmModelResponse() は
//     これと同じ材料で特性行列法を解く (材料の近似を格子の誤差と混ぜない)。
//   - 界面の節点には両側の半セルの重みで平均した誘電率を与える。片側の値の
//     ままだと界面が最大で半セルずれ、誤差が刻みの 1 次でしか減らない。
#ifndef OFD_OPTICS_FILMFDTD_H
#define OFD_OPTICS_FILMFDTD_H

#include "optics/ThinFilmStack.h"

#include <string>
#include <vector>

namespace ofd {
namespace optics {

enum class FilmFdtdError {
    None,
    BadInput,      // 層が無い・波長範囲が不正・値が有限でない
    LossyMedium,   // 基板に吸収がある (透過波の大きさが観測位置で変わる)
    LowEpsilon,    // Re(ε) < 1 の材料 (金属など。陽解法が不安定になる)
    TooManyMedia,  // カーネルの材料番号の上限を越える
    TooLong        // 格子の細かさ・共振の鋭さから見て計算が長すぎる
};

struct FilmFdtdInput {
    FilmFdtdError error = FilmFdtdError::BadInput;
    int    layer = -1;       // LowEpsilon の層 (0 始まり、-1 = 媒質)
    std::string text;        // .ofd の内容
    double lamRef_nm = 0;    // 材料を固定した波長 (帯域の中心周波数)
    int    cells = 0;        // z 方向のセル数
    long long steps = 0;     // 時間ステップ数
};

// 材料を固定する波長 (帯域の両端の周波数の平均)
double filmFdtdRefWavelength(double lamMin_nm, double lamMax_nm);

// ref は filmFdtdRefWavelength() での層構成。cellsPerWave は、帯域の短波長端の
// 媒質内 1 波長あたりのセル数。points は周波数の点数 (等間隔)。
FilmFdtdInput buildFilmFdtd(const StackSample &ref, double lamMin_nm,
                            double lamMax_nm, int cellsPerWave, int points = 61);

// カーネルに渡したものと同じ材料 (ε' と σ が一定) の特性行列法、垂直入射
FilmResponse filmModelResponse(const StackSample &ref, double lamRef_nm,
                               double lambda_nm);

struct FilmFdtdPoint { double lambda_nm = 0, R = 0, T = 0; };

// ofd.log の "=== S-parameters ===" の表。波長の昇順で返す。表が無い・列数が
// 違う・数値でないときは空。
std::vector<FilmFdtdPoint> parseFilmFdtd(const std::string &log, double n0,
                                         double nsub);

// FDTD の結果と filmModelResponse() の差
struct FilmFdtdDiff {
    bool   valid = false;
    double maxDR = 0, maxDT = 0;       // 差の絶対値の最大 (0..1)
    double lamDR_nm = 0, lamDT_nm = 0; // それが起きた波長
    double energy = 0;                 // |R + T + A − 1| の最大 (A はモデルの値)
    // 格子の誤差は光学膜厚が少し変わったのと同じに働くので、急峻な設計では差の
    // ほとんどが波長のずれになる。R を最もよく重ねるずれ (正 = FDTD が長波長側) と、
    // それを除いた残りの差の最大。±3 % の範囲で探す。
    double shift_nm = 0;
    double maxDRshifted = 0;
};
FilmFdtdDiff compareFilmFdtd(const std::vector<FilmFdtdPoint> &pts,
                             const StackSample &ref, double lamRef_nm);

} // namespace optics
} // namespace ofd

#endif
