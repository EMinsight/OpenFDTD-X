// FloorPlanImport.h — 図面 (DXF) と 3D モデル (STL / OBJ / PLY / 3MF など) から壁の線を読む。
//
// DXF は線分とポリラインの辺をそのまま、3D モデルは指定した高さの水平面で切った断面の
// 線を使う。線から壁 (中心線・厚さ) への変換は em/FloorPlan の wallsFromLines。
// 座標は外形の中心を原点に移す (カバレッジ図の中心が原点なので)。
#pragma once
#include "../em/FloorPlan.h"

#include <QString>

namespace ofd {

struct FloorPlanFile {
    std::vector<em::floorplan::Segment> lines;    // [m]、中心を原点に移したもの
    double width_m = 0.0, depth_m = 0.0;          // 外形の大きさ
    double shiftX_m = 0.0, shiftY_m = 0.0;        // 移した量 (元の座標 = 今の座標 + これ)
    int    skipped = 0;                           // 読まなかった実体の数 (DXF)
    int    arcs = 0;                              // 弦で近似した円弧の辺の数 (DXF)
    double zMin_m = 0.0, zMax_m = 0.0;            // 3D モデルの高さの範囲
    bool   needsUnit = false;                     // 単位が分からない (unit_m を渡して読み直す)
};

// unit_m = 図面の 1 が何 m か (0 = ファイルに書かれた単位。無ければ needsUnit にして false)。
// cut_m = 3D モデルを切る高さ (モデルの下端から)
bool loadFloorPlan(const QString &path, double unit_m, double cut_m, FloorPlanFile *out, QString *err);

// 三角形 (9 個ずつ x1 y1 z1 x2 …) を高さ z の水平面で切った線分
std::vector<em::floorplan::Segment> sliceTriangles(const QVector<float> &vertices, double z);

} // namespace ofd
