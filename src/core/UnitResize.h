// UnitResize.h — 物体ユニットの寸法を、メッシュごと変える (Qt Core のみ / C++17)
//
// 掃引・最適化で「物体の長さ」を設計変数にするための部品。
//
// ── なぜメッシュも動かすか ─────────────────────────────────────────────────
//
// FDTD の物体はセル単位でしか表せない。geometry の座標だけを変えると、面が
// 次の格子線を越えるまで結果は変わらず、越えた瞬間に跳ぶ — 評価量が寸法の
// 階段関数になり、掃引も最適化も成り立たない。本家の入力は区間の境 (xmesh の
// 節点) を物体の面に合わせて書くので、**面と同じ位置にある節点を面と一緒に
// 動かす**。分割数は変えない (変えると、その回だけ離散化誤差が跳ぶ)。
//
// ── 面に接しているもの ─────────────────────────────────────────────────────
//
// 動かす面と同じ位置にある他のユニットの面・給電点・観測点・集中定数素子も
// 一緒に動かす。置いていくと接触が切れる (基板の厚さを変えたのにパッチが元の
// 高さに残る、など)。面の上に無いものは動かさない。
//
// ── できないこと (黙って別の形にしない) ────────────────────────────────────
//
// - 寸法を持たない向き (厚さ 0 の板、三角柱や錐台の断面方向) は断る。
// - 解析領域の端にある面は動かさない。領域の大きさ = 吸収境界の位置まで
//   変わってしまうため。その向きは「反対側の面を動かす」で指定する。
// - 節点の順序が入れ替わる寸法、隣の物体がつぶれる寸法は断る。
//
// 失敗したときプロジェクトは何も変わらない。
#ifndef OFD_CORE_UNITRESIZE_H
#define OFD_CORE_UNITRESIZE_H

namespace ofd {

class Project;
struct Geometry;

// 寸法を変えるとき、どこを固定するか
enum class ResizeAnchor {
    Center = 0,   // 中心を固定 (両側の面が動く)
    Low = 1,      // 座標の小さい側の面を固定
    High = 2,     // 座標の大きい側の面を固定
};

enum class ResizeError {
    None = 0,
    BadUnit,      // ユニット番号・軸が範囲外
    NoExtent,     // その向きの寸法を持たない
    BadSize,      // 寸法が正の数でない
    DomainEdge,   // 動かす面が解析領域の端にある
    OutOfDomain,  // 動かした面が解析領域の外に出る
    NodeOrder,    // 隣の節点を追い越す / 隣の物体がつぶれる
};

struct ResizeResult {
    ResizeError error = ResizeError::None;
    // 動かす面の位置に節点が無い (true なら結果は寸法に対して階段状になる)
    bool offGrid = false;
    bool ok() const { return error == ResizeError::None; }
};

// axis (0=x, 1=y, 2=z) の向きの範囲。寸法を持たなければ false。
bool unitExtent(const Geometry &g, int axis, double *lo, double *hi);

// unit (0 始まり) の axis 方向の寸法を size_m [m] にする。
// Project::touch() は呼ばない (呼び出し側の都合に合わせる)。
ResizeResult resizeUnit(Project &p, int unit, int axis, double size_m,
                        ResizeAnchor anchor);

} // namespace ofd

#endif // OFD_CORE_UNITRESIZE_H
