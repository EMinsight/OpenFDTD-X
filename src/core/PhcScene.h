// PhcScene.h — フォトニック結晶の導波路 (円の 1 列を変えた線欠陥) を FDTD の入力として作る (Qt Core のみ)
//
// 光解析タブの格子・屈折率・列の設定から、形状・格子・波源・観測点・周波数をまとめて決める。
// 導波路は x 方向で、中心線が y = 0。z = 0 が板の中央。
//   高さ方向に一様 : z は 1 セルの周期境界。端は Mur (周期境界と PML は一緒に使えない)
//   板           : 厚みのある板。端は PML
// 曲がり (phcFdtdBend) は、−x から原点へ来た導波路が次の格子の向き (四角格子 +y、三角格子 60°) へ
// 折れる形。角の円だけは半径を変え、曲がりの二等分線に
// 沿ってずらせる (鏡映対称を保つので phcBend で読める)。高さ方向に一様なときだけ作れる。
// 結晶のまわりには格子定数 1 個ぶんの一様な余白を置く。結晶や板が計算領域の端で切れていると、
// 端の吸収条件が発散する (OpenRCWA で確認した) ため、板も端の a/2 手前で終わらせる。
//
// 共振器 (phcFdtdCavity) は、中央の円か、x 方向に並んだ奇数個の円だけ半径を変え (両隣の円は外側へずらせる)、まわりを phcFdtdRows 周の円で囲んだもの。
// 波源と 2 つの観測点は対称でない所に置き、どの対称性のモードも励振して観測する。板でも作れ、
// そのときの波形の減衰には上下への漏れも入る。
#pragma once
#include <QPointF>
#include <QVector>

#include "Geometry.h"
#include "Material.h"
#include "MeshAxis.h"
#include "Source.h"

namespace ofd {

struct OpticalOpts;
struct TouchstoneData;
class Project;

struct PhcScene {
    enum class Error { None, Input, Honeycomb, Overlap, SameIndex, Width, Same, NoSlabMode, NoGap, BendSlab, BendWidth, BendShort, Corner, CavityEnd };
    Error  error = Error::Input;
    MeshAxis mesh[3];
    QVector<Material> materials;       // 使う材料。Geometry::materialId はこの並びで 2 から (0 = 空気)
    QVector<Geometry> units;
    Feed   feed;
    QVector<Probe> probes;             // 1 = 入口側、中央で 1 周期ずつ離れた最大 7 点、最後 = 出口側。
                                       // 曲がりでは 1 = 入口側、続いて曲がりの前 (近づく順)、曲がりの後 (離れる順)
    double fLo = 0.0, fHi = 0.0;       // 最も低いギャップ [Hz]
    int    circles = 0, steps = 0;
    bool   ringing = false;            // 共振器: 波形が減衰しきる前に止めない
    qint64 cells() const { return qint64(mesh[0].totalCells()) * mesh[1].totalCells() * mesh[2].totalCells(); }
};

// 偏光は phcSlabPol (0 = H、1 = E)。ギャップを求めるので数十 ms かかる
PhcScene phcScene(const OpticalOpts &o);

// p の形状・格子・波源・観測点・集中定数・平面波・解析条件を s に置き換える。材料は消さず、同じ物が
// あればそれを使う。シグナルは出さない
void applyPhcScene(Project &p, const PhcScene &s);

// p の形状と観測点が s のままか (作った後に設定か形状を変えていれば false)
bool matchesPhcScene(const Project &p, const PhcScene &s);

// 計算した S パラメータから、導波路に沿った波数を読む。1 周期ずつ離れた点の電場 u は、両向きに進む
// 1 つのモードだけなら u(n−1) + u(n+1) = 2 cos(ka) u(n) を満たす (両端の反射があってもよい)。
// 3 点の組すべてで最小二乗に解き、合わない周波数 (モードが無いか 2 つある) は捨てる。
// points は (ka/2π, a/λ)。dropped = 捨てた周波数の数
struct PhcMeasured {
    QVector<QPointF> points;
    int dropped = 0;
};
PhcMeasured phcMeasure(const TouchstoneData &d, const QVector<Probe> &probes, double a);

// 曲がりの反射率と透過率。前後の腕の電場を、進む波と戻る波に分ける。腕の端からの反射も曲がりに
// 入るので、曲がりの鏡映対称 (S11 = S22、S21 = S12) を使って 2 つの式から解く。
// 読めない周波数 (1 つのモードで表せない、R + T が 1.1 を超える) は捨てる。R + T が 1 より小さい
// ところは、光が観測していないモード (奇モード) へ移ったか、遅い光が時間内に抜けきっていない
struct PhcBend {
    struct Point { double frequency, reflection, transmission; };   // a/λ
    QVector<Point> points;
    int dropped = 0;
};
PhcBend phcBend(const TouchstoneData &d, const QVector<Probe> &probes, double a);

// 曲がりの角の円の候補。先頭は調整なし (0, 0)。まわりの円と重なるものは含めない
struct PhcCorner { double r = 0.0, shift = 0.0; };     // 半径 r/a、外側へずらす量 [a]
QVector<PhcCorner> phcCorners(const OpticalOpts &o);

// 周波数 lo 〜 hi (a/λ) で読めた点の平均。count = 平均した点の数
struct PhcBendMean { double reflection = 0.0, transmission = 0.0; int count = 0; };
PhcBendMean phcBendMean(const PhcBend &b, double lo, double hi);

// 透過の平均の高い順に並べた番号。読めた点が最も多い候補の 7 割に満たないものは、
// 読めた波長だけが良く見えることがあるので外す
QVector<int> phcRank(const QVector<PhcBendMean> &m);

} // namespace ofd
