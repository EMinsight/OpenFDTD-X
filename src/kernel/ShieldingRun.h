// ShieldingRun.h — 観測点でのシールド効果 SE (平面波入射、1 回の実行から)。
//
//   SE_E = −20 log10(|E| / |E_inc|)、SE_H = −20 log10(|H| / |H_inc|)
//
// ofd_post の近傍界は入射波の振幅 1 V/m で正規化された «全界» (入射 + 散乱) なので、
// 遮蔽物の無い計算をもう 1 回する必要は無い。観測点を通る X 方向の線上分布
// (plotnear1d) を出させ、観測点に最も近い節点の値を読む。
#pragma once
#include <QVector>

#include "PolarimetricRcs.h"

namespace ofd {

class Project;
struct Probe;

// 実行用の複製を、観測点を通る E と H の near1d だけを出す設定に変える
void prepareShieldingRun(Project &p);
SweepConfig shieldingSweep(const Project &p);

struct ShieldingPoint {
    int    probe = 0;            // probes() の番号 (0 起点)
    double freqHz = 0;
    double seE_dB = 0, seH_dB = 0;
};

// near1d.log の表 (probes の順に E, H の線 × 周波数) から。揃わなければ空
QVector<ShieldingPoint> shieldingPoints(const QVector<PostTable> &near1d,
                                        const QVector<Probe> &probes);
QVector<ShieldingPoint> shieldingPoints(const SweepResult &r,
                                        const QVector<Probe> &probes);

} // namespace ofd
