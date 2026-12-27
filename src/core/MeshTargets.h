// MeshTargets.h — 形状と材料から、格子を細かくすべき場所を求める (Qt Core のみ / C++17)
//
// ジオメトリタブの「メッシュ細分化」の対象チェックを、軸ごとの RefineSpan に
// 変える。格子は直交なので、細分化は «ある軸のある範囲» にしか掛けられない
// (物体の近くだけでなく、その範囲を通る面全体が細かくなる)。
//
//   エッジ     角や縁のある面の両側 1 セルぶん。直方体と三角柱は全軸、円柱・
//              錐は端面のある軸だけ。面の位置は細かい範囲の内側に入る
//   湾曲面     円・楕円の断面を持つ軸の、物体の範囲全体 (階段近似を細かくする)
//   薄膜       厚さが 2 セルに満たない直方体の、薄い軸だけ。物体の面が節点に
//              なり、厚さが比率ぶんに割られる
//   高 εr      媒質中の波長で λ/N に足りない物体の範囲。比率は λ/N を満たす
//              最小の整数 (画面の比率は使わない)
#ifndef OFD_CORE_MESHTARGETS_H
#define OFD_CORE_MESHTARGETS_H

#include <QVector>

#include "Geometry.h"
#include "Material.h"
#include "MeshAxis.h"
#include "MeshRefine.h"

namespace ofd {

// 物体の範囲。向き a の範囲が読めなければ false。厚さ 0 の板は lo == hi で true
bool unitBounds(const Geometry &g, int axis, double *lo, double *hi);

// 背景に対する屈折率 (波の遅さの比)。電磁: Re√(ε·μ) — 分散材料は freq での値。
// 音響: refSpeed / 材料の音速。負の誘電率の金属のように波が伝わらない材料と、
// 空気 (0)・完全導体 (1)・範囲外の番号は 1 を返す
double relativeIndex(const QVector<Material> &mats, int materialId, double freqHz,
                     bool acoustic, double refSpeed);

struct MeshTargetOptions {
    bool   edges = false, curves = false, thin = false, highIndex = false;
    double ratio = 3.0;
    int    lambdaDiv = 20;       // λ/N の N
    double freqHz = 0.0;         // 最も高い解析周波数
    double speed = 2.99792458e8; // 背景の速さ [m/s]
    bool   acoustic = false;
};

struct MeshTargets {
    QVector<RefineSpan> spans[3];
    // 対象になった物体の数 (1 物体が複数の理由で数えられることがある)
    int edges = 0, curves = 0, thin = 0, highIndex = 0;
};

MeshTargets detectMeshTargets(const QVector<Geometry> &units,
                              const QVector<Material> &mats,
                              const MeshAxis mesh[3], const MeshTargetOptions &o);

// λ/N の不足。unit = −1 は背景
struct MeshViolation {
    int    unit = -1;
    double cellsPerLambda = 0.0; // その媒質での波長あたりのセル数 (最も粗い所)
};

// 背景と各物体の範囲で、最も粗いセルを見て N に足りない所を並べる
QVector<MeshViolation> meshViolations(const QVector<Geometry> &units,
                                      const QVector<Material> &mats,
                                      const MeshAxis mesh[3],
                                      const MeshTargetOptions &o);

} // namespace ofd

#endif // OFD_CORE_MESHTARGETS_H
