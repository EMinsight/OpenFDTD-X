// GeometryInside.h — 点が geometry の中にあるか、その点の材料は何か
//
// 判定は本家 sol/ingeometry.c と同じ (境界は中に含める)。厚さ 0 の板は体積が無いので、
// 点がちょうど乗ったときだけ中とみなす。
#pragma once
#include "Geometry.h"

#include <vector>

namespace ofd {

class Project;

// eps = 境界とみなす幅 [m]
bool insideGeometry(const Geometry &g, const double p[3], double eps);

// 格子のセルの中心の材料番号 (0 = 空気、重なりは後の geometry が優先)。x・y・z は節点 [m] で、
// 並びは z が最も速い
std::vector<int> cellMaterials(const Project &p, const std::vector<double> &x, const std::vector<double> &y,
                               const std::vector<double> &z);

} // namespace ofd
