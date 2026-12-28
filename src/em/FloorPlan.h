// FloorPlan.h — 間取り (垂直な壁) の中の電波を、反射と透過の経路で追う (Qt 非依存 / C++17)
//
// ChannelTab の「間取り」の計算実体。壁を平面図の線分で与え、送信点を壁・床・天井に
// ついて次々に折り返した鏡像から、鏡面反射の経路をすべて求める (幾何光学)。経路が
// 横切る壁では透過を掛ける。界は 3 次元のベクトルで運ぶので、垂直偏波のアンテナでも
// 壁は電界が入射面に垂直、床と天井は入射面に平行、と自動的に使い分けられる。
//
// 式と係数の出典:
//   [1] Recommendation ITU-R P.2040 (Effects of building materials and structures on
//       radiowave propagation)。材料の比誘電率 ε' = a·f^b と導電率 σ = c·f^d (f は GHz、
//       σ は S/m)、複素比誘電率 η = ε' − jσ/(2πf ε0)、厚さ d の板の反射・透過係数
//       R = R'(1 − e^{−2jq})/(1 − R'² e^{−2jq})、T = (1 − R'²)e^{−jq}/(1 − R'² e^{−2jq})、
//       q = (2πd/λ)·√(η − sin²θ)
//   [2] A. J. Motley and J. M. P. Keenan, "Personal communication radio coverage in
//       buildings at 900 MHz and 1700 MHz", Electronics Letters 24, 763-764 (1988)。
//       壁 1 枚ごとに決まった dB を足す方法 (材料を使わないとき)
//   [3] 角度の広がりは 3GPP TR 38.901 附属書 A の円周統計 √(−2·ln|Σ P e^{jφ} / Σ P|)
//
// 含まないもの: 壁の端や窓の縁での回折、粗い面や家具・人での散乱、壁の中の多重反射に
// よる経路の横ずれ。反射と透過で届かない場所の電力は小さく出る。
#ifndef OFD_EM_FLOORPLAN_H
#define OFD_EM_FLOORPLAN_H

#include <atomic>
#include <complex>
#include <vector>

#include "RadioPropagation.h"

namespace ofd {
namespace em {
namespace floorplan {

// 材料表。key は画面の言葉の添字に使う短い名前。適用範囲の外でも計算はするが、
// 画面で断ること。金属は導電率 1e7 S/m の導体
struct Material {
    const char *key;
    double a, b, c, d;           // ε' = a f^b, σ = c f^d (f [GHz], σ [S/m])
    double fMin_GHz, fMax_GHz;   // 係数の適用範囲
};
const std::vector<Material> &materials();
std::complex<double> permittivity(int material, double freq_hz);

// 厚さ d の板 (thickness_m ≤ 0 なら半無限) に、法線からの角度の余弦 cosT で当たる
// ときの係数。TE = 電界が入射面に垂直、TM = 平行。反射の TM は P.2040 と同じ符号
// (導体で +1)。位相の基準は反射が入る側の面、透過は出る側の面。
struct SlabCoefficients { std::complex<double> rTe, tTe, rTm, tTm; };
SlabCoefficients slab(std::complex<double> eta, double cosT, double thickness_m,
                      double freq_hz);

struct Wall {
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;   // 中心線の両端 [m]
    int    material = 0;
    double thickness_m = 0.1;
    double height_m = 0.0;                   // 0 = 天井まで (低い間仕切りは高さを書く)
};

struct Plan {
    std::vector<Wall> walls;
    int    floor = -1, ceiling = -1;         // 材料の番号 (−1 = 無し)。厚さは無限大とみなす
    double ceilingHeight_m = 3.0;
    // 0 以上なら [2]: 材料を使わず、壁 1 枚ごとにこの損失。反射は追わない
    double wallLossDb = -1.0;
};

struct Path {
    std::complex<double> gain;   // 等方アンテナどうしの振幅の比 (|gain|² = 電力の比)
    double length_m = 0.0;
    int    reflections = 0, walls = 0;       // 反射の回数、突き抜けた壁の枚数
    double departAz = 0, arriveAz = 0;       // 出る向きと、来る方を見る向き [rad]
    double departEl = 0, arriveEl = 0;
    std::vector<double> points;              // x, y, z の並び (keepPoints のとき)
    double delay_s() const;
};

// 1 つの送信点について鏡像を作っておき、受信点ごとに経路を求める
class Tracer {
public:
    Tracer(const Plan &plan, double x, double y, double h, double freq_hz, int maxOrder);
    std::vector<Path> trace(double x, double y, double h, bool keepPoints = false) const;
    std::size_t images() const { return m_images.size(); }

private:
    struct Image { double x, y; int wall, parent, order; };
    bool addPath(const std::vector<double> &bend, const std::vector<int> &bendWall,
                 double rx, double ry, double rz, int vertical, bool firstDown,
                 bool keepPoints, std::vector<Path> &out) const;
    const Plan &m_plan;
    double m_x, m_y, m_h, m_f;
    int    m_order;
    std::vector<Image> m_images;
    std::vector<std::complex<double>> m_eta;  // 壁ごと
    std::complex<double> m_etaFloor, m_etaCeiling;
};

struct LinkStats {
    double powerDb = -300.0;      // 経路の電力の和 (短い距離で平均した受信) [dB]
    double coherentDb = -300.0;   // 位相も入れた和 (その 1 点、その周波数) [dB]
    double kFactorDb = 0.0;       // 最も強い経路 / 残りの和
    double meanDelay_s = 0.0, rmsDelay_s = 0.0;
    double arriveSpread_deg = 0.0, departSpread_deg = 0.0;   // 方位角の広がり [3]
    int    paths = 0;
};
LinkStats linkStats(const std::vector<Path> &paths);

// 中心から offset だけ離れた周波数の応答。係数は中心の値のまま、遅延の位相だけを変える
std::complex<double> response(const std::vector<Path> &paths, double offset_hz);

// 半波長間隔の直線アレイどうしの、帯域の中で平均した容量 [bit/s]。アレイはそれぞれ
// 水平で、相手を正面に見る向き。送信電力は素子へ等分する。snr は 1 素子どうしの
// 電力の和 (linkStats の powerDb) に対する値 (真値)
double mimoCapacity(const std::vector<Path> &paths, double freq_hz, double bandwidth_hz,
                    double snr, int nT, int nR);

struct CoverageOptions {
    int    order = 1;             // 反射の回数の上限 (壁・床・天井の合計)
    bool   coherent = false;      // 位相も入れて足す
    int    threads = 0;           // 0 = 自動
    const std::atomic<bool> *cancel = nullptr;
};
// 受信点 1 つ。最も強い局につなぎ、残りは同一チャネル干渉とする
propagation::PointReception receptionAt(const std::vector<Tracer> &tracers,
                                        const std::vector<propagation::AccessPoint> &aps,
                                        double x_m, double y_m, double hRx_m,
                                        double rxGainDbi, double noiseDbm, bool coherent);
propagation::MultiCoverage coverage(const Plan &plan,
                                    const std::vector<propagation::AccessPoint> &aps,
                                    double halfSpan_m, int n, double hRx_m,
                                    double freq_hz, double rxGainDbi, double noiseDbm,
                                    double thresholdDbm, const CoverageOptions &opt);

// 受信点 points 個ぶんの手間 (鏡像の数と壁の数から見積る) が budget を超えない最大の
// 反射の回数 (0〜wanted)。計算機の速さには依らない
int affordableOrder(const Plan &plan, const std::vector<propagation::AccessPoint> &aps,
                    std::size_t points, int wanted, double budget = 2e9);

// 図面の線を壁にする。同じ直線の上で続く線はつなぎ、間隔が maxThickness_m 以下の平行な
// 2 本は 1 枚の壁 (中心線と、間隔 = 厚さ) にまとめ、角では隣の壁の中心線まで延ばす。
// 残った線は厚さ defaultThickness_m の壁。maxThickness_m = 0 ならまとめない
struct Segment { double x1, y1, x2, y2; };
std::vector<Wall> wallsFromLines(const std::vector<Segment> &lines, double maxThickness_m,
                                 double defaultThickness_m, int material);

} // namespace floorplan
} // namespace em
} // namespace ofd

#endif // OFD_EM_FLOORPLAN_H
