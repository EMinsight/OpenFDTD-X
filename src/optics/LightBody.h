// LightBody.h — 非順次レイトレースの屈折体 (TIR レンズ・導光板)。
// Qt 非依存 / C++17。形と交点だけを持ち、エネルギーの扱いは IlluminationTrace。
//
// ── TIR レンズ (z 軸まわりの回転体) ─────────────────────────────────────────
//   光源は原点。底の円筒の空洞 (半径 a) の天井は、点光源の光を平行にする
//   双曲面 ρ = h(n−1)/(n·cosθ − 1)。空洞の側面から入った光は外側の全反射面で
//   平行にする。外側の面は光路長が一定という条件から閉じた式になる:
//       側面の点 (a, a·cotθ)、媒質中の向き (cosφ', sinφ')、sinφ' = cosθ/n
//       L(θ) = (a + n·L₀ − a/sinθ + n·a·cotθ) / (n − cosθ),   L₀ = R_b − a
//   高さと開口半径は、空洞の角 (側面と天井の交わり) に当たる光線で決まる。
//
// ── 導光板 (直方体) ────────────────────────────────────────────────────────
//   長さ L (x)、幅 W (y)、厚さ T (0 ≤ z ≤ T)。光は x = −L/2 の端面から入り、
//   上面 (z = T) から出る。底面には拡散ドットがあり、その面積率は
//       1/c(x) = 1/c₀ + (1/c₁ − 1/c₀)·u,   u = x/L + 1/2
//   残りの光に比例して取り出すとき、取り出しが一様になる形がこれ
//   (dP/dx = −kP = 一定 ⇒ 1/k は x の 1 次)。底面の下に拡散反射シートを置ける。
#ifndef OFD_OPTICS_LIGHTBODY_H
#define OFD_OPTICS_LIGHTBODY_H

#include <complex>
#include <vector>

namespace ofd {
namespace illum {

struct TirLens {
    bool   enabled = false;
    double index = 1.49;            // 屈折率 n
    double cavityRadius_mm = 3.0;   // 空洞の半径 a
    double cavityHeight_mm = 4.0;   // 天井の頂点の高さ h
    double baseRadius_mm = 3.5;     // 底の外半径 R_b
};

struct LightGuide {
    bool   enabled = false;
    double index = 1.49;
    double length_mm = 100.0, width_mm = 60.0, thickness_mm = 3.0;
    double gap_mm = 0.2;            // 光源と端面の間隔
    int    leds = 6;                // 端面に沿って等間隔に並べる光源の数
    double dotStart = 0.15;         // ドットの面積率 (光源側 / 反対側)
    double dotEnd = 0.6;
    double dotReflectance = 0.95;   // ドットの拡散反射率
    double sheetReflectance = 0.95; // 底面の下の反射シート (0 = 無し)
};

struct LightVec { double x = 0.0, y = 0.0, z = 0.0; };

enum class LightFace { Refract, Dots, Sheet };

struct LightHit {
    double    t = 0.0;
    LightVec  normal;               // 媒質から外へ向く法線
    LightFace face = LightFace::Refract;
    int       side = 0;             // 導光板の面 (下の GuideSide)
};
enum GuideSide { GuideNear = 0, GuideFar, GuideLeft, GuideRight, GuideBottom, GuideTop,
                 GuideSides };

class TirLensShape {
public:
    explicit TirLensShape(const TirLens &l);
    bool   valid() const { return m_valid; }
    double height_mm() const { return m_H; }          // 出射面の高さ
    double aperture_mm() const { return m_R; }        // 出射面の半径
    double edgeAngle_rad() const { return m_edge; }   // これより内側は天井を通る
    bool   hit(const LightVec &o, const LightVec &d, double tMin, LightHit *h) const;
    // 焦点 f の放物面 x²+y² = 4f(z+f) の内側に収まるか
    bool   insideParaboloid(double f) const;

private:
    struct Node { double r, z, nr, nz; };
    TirLens m_l;
    std::vector<Node> m_outer;      // 全反射面 (底 → 開口)
    double m_H = 0.0, m_R = 0.0, m_edge = 0.0, m_wall = 0.0;
    bool   m_valid = false;
};

class LightGuideShape {
public:
    static constexpr double kSheetGap_mm = 0.1;
    explicit LightGuideShape(const LightGuide &g);
    bool   valid() const { return m_valid; }
    double dotCoverage(double x_mm) const;
    bool   hit(const LightVec &o, const LightVec &d, double tMin, LightHit *h) const;

private:
    LightGuide m_g;
    bool m_valid = false;
};

// 無偏光のフレネル反射率。cosI = 入射角の余弦、n1 → n2。全反射なら 1
double fresnelUnpolarized(double cosI, double n1, double n2, double *cosT = nullptr);

// アッベ数から決めるコーシーの式 n(λ) = A + B/λ² (n は d 線 587.56 nm の値)
double cauchyIndex(double nd, double abbe, double lambda_nm);

// 光線の偏光 (電界の複素振幅、|E| = 1)。位相の全体の因子は持たない
struct LightField { std::complex<double> x, y, z; };

// 界面での振幅。d・n は単位ベクトル (n は進む側へ向ける)、反射の強度比を返す。
// refl / refr に反射・屈折したあとの偏光 (それぞれ |E| = 1)、dr / dt に向きを入れる
double fresnelPolarized(const LightField &e, const LightVec &d, const LightVec &n, double n1,
                        double n2, LightField *refl, LightField *refr, LightVec *dr, LightVec *dt);

} // namespace illum
} // namespace ofd

#endif // OFD_OPTICS_LIGHTBODY_H
