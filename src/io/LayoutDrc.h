// LayoutDrc.h — レイアウト (直方体の XY 投影) の最小線幅と最小間隔
//
// GDS から取り込んだ曲線は、薄い直方体を積んだ階段になる (io/GdsGeometry)。
// 直方体を 1 個ずつ測ると、階段の 1 段の高さを「線幅」、1 段おきの段の距離を
// 「間隔」と数えてしまう。そこで、同じ層 (材料と z 範囲が同じ) で触れ合う
// 直方体を 1 つの図形にまとめてから測る。
//
//   線幅: 図形を x / y 方向に横切る長さ。その幅が 1.2 倍以上の長さにわたって
//         続くところだけを数える (直角の角の先端は細くても線幅ではない)。
//         図形全体の外接寸法の短辺も線幅とみなす (孤立した小さな図形)。
//   間隔: 別の図形との距離。同じ図形の切れ込みは、線幅と同じ規則で測る。
//
// 斜めの線は、続く間の中心のずれから傾きを求めて、直角方向の幅に直す。
#ifndef OFD_IO_LAYOUTDRC_H
#define OFD_IO_LAYOUTDRC_H

#include <QVector>

namespace ofd {

struct DrcRect {
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0;   // [m]
    double z0 = 0, z1 = 0;
    int    materialId = 0;
};

struct DrcMeasure {
    bool   valid = false;   // 測れるところがあったか
    double min_m = 0.0;     // 最小値
    int    a = -1, b = -1;  // 最小のところの矩形の番号 (b は間隔のときだけ)
    int    violations = 0;  // しきい値を下回るところの数 (つながった範囲で 1 件)
};

struct DrcResult {
    DrcMeasure width, spacing;
    int        figures = 0;    // まとめた後の図形の数
};

DrcResult layoutDrc(const QVector<DrcRect> &rects, double minWidth_m,
                    double minSpacing_m);

} // namespace ofd

#endif // OFD_IO_LAYOUTDRC_H
