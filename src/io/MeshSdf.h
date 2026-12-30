// MeshSdf.h — 三角形メッシュの符号付き距離 (内側が負)
//
// 最も近い三角形までの距離に、最近点での「角度で重み付けした擬似法線」で符号を付ける
// (J. A. Bærentzen & H. Aanæs, "Signed Distance Computation Using the Angle Weighted
// Pseudonormal", IEEE TVCG 11(3), 2005)。最近点が辺や頂点に乗るとき、面の法線をそのまま
// 使うと鋭い角の近くで内外が逆になる。
//
// 前提: 法線の向きが揃っていること (io/MeshRepair)。全体が内向きなら体積の符号で直す。
// 穴があると、穴が最も近い所だけ符号が怪しくなる (穴から離れた所は変わらない)。
#pragma once

#include <vector>

namespace ofd {

struct ImportedMesh;

class MeshSdf {
public:
    explicit MeshSdf(const ImportedMesh &mesh);

    bool isValid() const { return !m_tri.empty(); }
    double distance(double x, double y, double z) const;     // 内側が負 [m]

private:
    struct Vec { double x, y, z; };
    struct Tri {
        Vec v[3];
        Vec n[7];                // 面、辺 01 / 12 / 20、頂点 0 / 1 / 2 の擬似法線
    };
    struct Node {
        double lo[3], hi[3];
        int first, count;        // 葉: 三角形の範囲。節: count = 0、first = 右の子
    };
    void build(int first, int count);
    // 最近点までの距離の 2 乗。best より近ければ best と符号を更新する
    static void nearest(const Tri &t, const Vec &p, double *best, double *side);

    std::vector<Tri> m_tri;
    std::vector<Node> m_node;
    double m_flip = 1.0;
};

} // namespace ofd
