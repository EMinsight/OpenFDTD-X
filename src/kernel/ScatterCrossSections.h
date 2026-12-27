// ScatterCrossSections.h — 消散・散乱・吸収断面積 (平面波入射、1 回の実行から)。
//
//   散乱  σ_sca = (1/4π) ∮ σ(θ, φ) dΩ            far2d.log の全球積分
//   消散  σ_ext = √(4π)/k · Re[ F(前方)·ê_inc ]    far1d.log の前方 1 点 (光学定理)
//   吸収  σ_abs = σ_ext − σ_sca
//
// F は far1d.log の複素の成分 (|F|² が RCS)。カーネルは入射波の位相を «計算領域の
// 中心» で 0 に取り (sol/input2.c の r0)、遠方界は «座標の原点» を基準に出すので、
// 領域が原点に対してずれているぶんを戻す。
//
// σ_ext と σ_sca は別々の経路 (前方の振幅と全方向のエネルギー) で出るので、損失の
// 無い物体で両者が一致するかどうかが計算の精度の目安になる。
#pragma once
#include <QVector>

#include "PolarimetricRcs.h"

namespace ofd {

class Project;

// 実行用の複製を、前方を通る V 面の far1d と全球の far2d だけを出す設定に変える
void prepareCrossSectionRun(Project &p);

// いまの偏波で 1 点だけ回す設定 (run / baseDir は呼び出し側が入れる)
SweepConfig crossSectionSweep(const Project &p);

struct CrossSections {
    double freqHz = 0;
    double ext = 0, sca = 0, abs = 0;    // [m²]
    // σ_abs がこの値より小さければ 0 と区別できない。前方の振幅の 1 割:
    // 損失の無い球 (半径に 5 セル) で、エネルギーの不一致が最大 7% あった
    double absFloor = 0;
    bool absResolved() const { return abs > absFloor; }
};

// 組むのに要る入射の条件。実行中にプロジェクトを編集されても結果とずれない
// ように、始めた時点の値を取っておく
struct CrossSectionSetup {
    double theta = 0, phi = 0;           // 到来方向 [deg]
    int    pol = 1;                      // 1 = V, 2 = H
    double center[3] = { 0, 0, 0 };      // 計算領域の中心 [m]
};
CrossSectionSetup crossSectionSetup(const Project &p);

// far1d / far2d から組む。前方の点・成分の列・周波数の組が揃わなければ空。
QVector<CrossSections> crossSections(const QVector<FarPattern> &cuts,
                                     const QVector<FieldMap> &maps,
                                     const CrossSectionSetup &in);
// 実行結果のディレクトリから
QVector<CrossSections> crossSections(const SweepResult &r,
                                     const CrossSectionSetup &in);

} // namespace ofd
