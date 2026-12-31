// PhotonicBands.h — 2 次元フォトニック結晶 (円柱・円孔の格子) のバンド構造を平面波展開で求める。
//
// 高さ方向に一様な結晶の、面内の伝搬だけを扱う。長さは格子定数 a、周波数は ωa/2πc = a/λ で測る。
// 円の内側と外側の誘電率は実数で正 (損失と金属は扱わない)。どの格子も反転の中心を原点に
// 置けるので、行列は実対称になる。Qt に依存しない。
#pragma once
#include <vector>

namespace ofd {
namespace optics {

struct PhotonicCrystal {
    int    lattice = 0;        // 0 = 三角、1 = 正方、2 = ハニカム (三角格子 a に円 2 つ)
    double rOverA = 0.3;
    double epsCircle = 1.0;    // 円の内側
    double epsBack = 12.0;     // 円の外側
};

// 円どうしが触れる r/a (三角・正方 0.5、ハニカム 1/(2√3))。これを超えると重なるので扱わない
double phcTouchingRadius(int lattice);
bool   isValidCrystal(const PhotonicCrystal &c);

struct PhcBandSet {
    // band[k 点][低い方から] = a/λ
    std::vector<std::vector<double>> e;   // E 偏光 (電場が円柱の軸に平行。文献の TM)
    std::vector<std::vector<double>> h;   // H 偏光 (磁場が軸に平行。文献の TE)
};

struct PhcPath {
    std::vector<double> x;                // 経路に沿った距離 [1/a]
    std::vector<double> kx, ky;           // [1/a]
    std::vector<int>    corner;           // 名前の付いた点の添字 (4 つ)
    std::vector<const char *> name;       // Γ, M, K, Γ など (UTF-8)
};
PhcPath phcPath(int lattice, int perSegment);

struct PhcGap {
    int    below = 0;                     // この番号 (1 始まり) と次の間
    double lo = 0.0, hi = 0.0;            // a/λ
    double ratio() const { return 2.0 * (hi - lo) / (hi + lo); }
};
// 計算した k 点すべてを通して開いているギャップ。幅が中心の minRatio 以下のものは数えない
std::vector<PhcGap> phcGaps(const std::vector<std::vector<double>> &bands, double minRatio);
// 両方の偏光に共通のギャップ (below は E 偏光の番号)
std::vector<PhcGap> phcCommonGaps(const std::vector<PhcGap> &e, const std::vector<PhcGap> &h, double minRatio);

// 平面波の数 (長さ cutoff 以下の逆格子点。三角格子の 6 回対称・正方の 4 回対称を保つ)
int phcPlaneWaves(int lattice, double cutoff);

// path の各点で低い方から bands 本。cutoff は逆格子ベクトルの長さの上限 (最短の長さが単位)。
// threads 本で並列に解く。結果は本数によらない。扱えない入力では空
PhcBandSet phcBands(const PhotonicCrystal &c, const PhcPath &path, int bands, double cutoff, int threads = 1);

// 点欠陥: 中央の円の半径だけが違う結晶。cells×cells の単位セルを周期的に並べて解く。
// 三角と正方の格子だけ (ハニカムは円を 1 つ変えると反転の中心が無くなる)
struct PhcMode {
    bool   e = true;                      // E 偏光か
    bool   oddX = false, oddY = false;    // 中心を通る x = 0 / y = 0 の鏡に対して奇か
    double freq = 0.0;                    // a/λ
    double inside = 0.0;                  // |場|² のうち、中心から 1.5a の中にある割合
    std::vector<double> field;            // Ez か Hz。grid×grid (y が行、下から上)、最大の絶対値が 1
};
struct PhcDefect {
    bool   valid = false;
    PhcGap gapE, gapH;                    // 欠陥が無いときの最も低いギャップ (無ければ below = 0)
    std::vector<PhcMode> modes;           // そのギャップの中の、周波数の低い順
    int    waves = 0;                     // 平面波の数 (大きなセル全体)
};
// ギャップの端から幅の 2 % 以内は、結晶全体に広がった波と区別できないので数えない。
// field は −half〜+half [a] の正方形 (grid = 0 なら計算しない)
PhcDefect phcDefectModes(const PhotonicCrystal &c, double defectROverA, int cells, double cutoff,
                         int threads = 1, int grid = 0, double half = 3.0);

// 線欠陥 (導波路): x 方向に並んだ円の 1 列だけ半径が違う結晶。列に垂直な方向に rows 列ごとに
// 導波路が繰り返すセルで解く。三角と正方の格子だけ
struct PhcGuide {
    bool e = true;
    bool odd = false;                     // 導波路の中心線に対して奇か (Ez か Hz)
    std::vector<double> freq;             // PhcWaveguide::k の各点での a/λ
    std::vector<bool>   guided;           // ギャップの中 (= 導波路に閉じ込められる) か
    std::vector<std::vector<double>> wave;   // k ごとの場の係数 (PhcWaveguide::g の順。導波する点だけ。fields のとき)
};
struct PhcWaveguide {
    bool   valid = false;
    PhcGap gap[2];                        // 0 = E 偏光、1 = H 偏光。結晶の最も低いギャップ
    std::vector<double> k;                // 導波路に沿った波数 ka/2π (0〜0.5)
    std::vector<double> lo[2], hi[2];     // その k で、結晶の中を進む波が居ない範囲
    std::vector<PhcGuide> guides;
    int    waves = 0;
    std::vector<double> gx[2], gy[2];     // 場の係数が付く波 [1/a]。0 = 偶、1 = 奇
    double height = 0.0, between = 0.0;   // セルの高さと、変えた列を挟む両側の列の中心線の間隔 [a]
};
// width: その列を挟む両側の列の間隔が、元の結晶の何倍か (0 より大きく 3 以下。1 = そのまま。1 列抜いて
// width = 0.9 が文献の W0.9)。両側の結晶をそのままの形で寄せるか離す
PhcWaveguide phcWaveguide(const PhotonicCrystal &c, double rowROverA, int rows, double cutoff, int points, int threads = 1, double width = 1.0,
                          bool fields = false);
// k の at 番目での場 (Ez か Hz)。−half〜+half [a] の正方形で、並びは PhcMode::field と同じ
struct PhcGuideField {
    std::vector<double> snapshot;         // ある瞬間の値。振幅の最大が 1
    std::vector<double> amplitude;        // 振幅
    double inside = 0.0;                  // |場|² のうち、両側の列の中心線の間にある割合
};
PhcGuideField phcGuideField(const PhcWaveguide &w, const PhcGuide &g, int at, int grid, double half = 3.0);
// 円どうしが重ならない width の下限
double phcMinWidth(const PhotonicCrystal &c, double rowROverA);
// k の at 番目での群屈折率 c/(dω/dk)。負は波数と逆向きに進む。両端 (群速度 0) では 0 を返す
double phcGroupIndex(const PhcWaveguide &w, const PhcGuide &g, int at);

// n×n の実対称行列 (行優先。破壊される) の固有値を小さい順に
std::vector<double> symmetricEigenvalues(std::vector<double> &a, int n);

} // namespace optics
} // namespace ofd
