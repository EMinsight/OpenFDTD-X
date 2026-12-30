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

// n×n の実対称行列 (行優先。破壊される) の固有値を小さい順に
std::vector<double> symmetricEigenvalues(std::vector<double> &a, int n);

} // namespace optics
} // namespace ofd
