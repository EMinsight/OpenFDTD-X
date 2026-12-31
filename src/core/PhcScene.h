// PhcScene.h — フォトニック結晶の導波路 (円の 1 列を変えた線欠陥) を FDTD の入力として作る (Qt Core のみ)
//
// 光解析タブの格子・屈折率・列の設定から、形状・格子・波源・観測点・周波数をまとめて決める。
// 導波路は x 方向で、中心線が y = 0。z = 0 が板の中央。
//   高さ方向に一様 : z は 1 セルの周期境界。端は Mur (周期境界と PML は一緒に使えない)
//   板           : 厚みのある板。端は PML
// 結晶のまわりには格子定数 1 個ぶんの一様な余白を置く。結晶や板が計算領域の端で切れていると、
// 端の吸収条件が発散する (OpenRCWA で確認した) ため、板も端の a/2 手前で終わらせる。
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
    enum class Error { None, Input, Honeycomb, Overlap, SameIndex, Width, Same, NoSlabMode, NoGap };
    Error  error = Error::Input;
    MeshAxis mesh[3];
    QVector<Material> materials;       // 使う材料。Geometry::materialId はこの並びで 2 から (0 = 空気)
    QVector<Geometry> units;
    Feed   feed;
    QVector<Probe> probes;             // 1 = 入口側、中央で 1 周期ずつ離れた最大 7 点、最後 = 出口側
    double fLo = 0.0, fHi = 0.0;       // 最も低いギャップ [Hz]
    int    circles = 0, steps = 0;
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

} // namespace ofd
