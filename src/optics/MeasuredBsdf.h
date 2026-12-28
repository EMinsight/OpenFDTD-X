// MeasuredBsdf.h — 角度の表で与える散乱分布 (BRDF / BTDF)。Qt 非依存 / C++17。
//
// 角度は面の法線から測る。θi = 入射角、θs = 散乱角、φs = 散乱の方位で、
// 0° は光が進む側 (鏡面反射・直進の側)、180° は光が来た側。
// 表は θi ごとに同じ θs × φs の格子で、測っていない角度の値は 0 とみなす。
//
// 追跡では**角度の分布だけ**を使い、全体の強さは面の反射率 / 透過率の欄が決める
// (integral() がその値の目安になる)。
#ifndef OFD_OPTICS_MEASUREDBSDF_H
#define OFD_OPTICS_MEASUREDBSDF_H

#include <memory>
#include <vector>

namespace ofd {
namespace illum {

class MeasuredBsdf {
public:
    // 度で、どれも昇順。values は [θi][θs][φs] の順。φs は 0..180 (面内で対称とみなす) か
    // 0..360 (360 は省ける)。θi が 0 だけなら φs は 1 点でよい (回転対称)。
    // 形が合わないか、散乱の無い θi があれば false
    bool set(std::vector<double> thetaI, std::vector<double> thetaS,
             std::vector<double> phiS, const std::vector<double> &values);
    const std::vector<double> &incidence_deg() const { return m_ti; }
    // j 番目の θi での反射率 (透過率) ∫ BSDF cosθs dΩ
    double integral(size_t j) const { return m_total[j]; }

    // 入射角の余弦と乱数 5 個から散乱方向の余弦成分 (接線 = 進む側、横、法線) を引く。
    // 2 つの θi の間では確率で片方の表を選び、鏡面方向のずれを足す
    void sample(double cosI, const double u[5], double out[3]) const;

private:
    std::vector<double> m_ti, m_ts, m_ps;   // m_ps は折り返し・閉じたあとの格子
    std::vector<std::vector<double>> m_cdf; // θi ごとの、セルの累積
    std::vector<double> m_total;
    bool m_mirror = false;
};
using MeasuredBsdfPtr = std::shared_ptr<const MeasuredBsdf>;

} // namespace illum
} // namespace ofd

#endif
