// PolarimetricRcs.h — 偏波散乱行列 (モノスタティック) を 2 回の実行から組む。
//
// カーネルの planewave は 1 回の実行に 1 つの偏波しか持てないので、V (pol 1) と
// H (pol 2) を入射した 2 回の実行を束ねる。実行そのものは SweepRunner に任せ、
// ここは «何を出させるか» と «far1d.log のどの点を読むか» だけを持つ。
//
// σ_rt は「t を送って r で受ける」後方散乱断面積 [m²] (σ_HV = V 送信・H 受信)。
// 相反な材料なら σ_HV = σ_VH になる。
#pragma once
#include <QVector>
#include <array>

#include "SweepRunner.h"

namespace ofd {

class Project;

// 実行できない理由 (Ok = 実行できる)
enum class PolRunBlock { Ok, NotFdtd, NoPlaneWave, HasFeed, NoFreq2, Periodic };
PolRunBlock polarimetricBlock(const Project &p);

// 複製したプロジェクトを、後方散乱の 1 点だけを出す設定に変える:
// 入射方向を通る V 面 (φ = φ_inc) の plotfar1d 1 本。正規化は外す。
// 角度の刻みは θ_inc がちょうど標本に乗る最小の分割数 (乗らなければ 3600)。
void preparePolarimetricRun(Project &p);

// V → H の順に 2 点を回す設定 (run / baseDir は呼び出し側が入れる)
SweepConfig polarimetricSweep();

struct PolMatrix {
    double freqHz = 0;
    double vv = 0, hv = 0, vh = 0, hh = 0;   // σ_受信送信 [m²]
    // 散乱振幅 S_受信送信 の位相 [deg] (−180, 180]。σ = |S|²、
    // E_散乱 = S/√(4π)·e^{−jkr}/r·E_入射 (e^{jωt}、基準点は center)。受信の
    // V / H の向きは送信と同じ (V = −θ̂、H = +φ̂) なので、球では VV と HH が
    // 等しく、相反な材料では HV と VH が等しい。
    double vvDeg = 0, hvDeg = 0, vhDeg = 0, hhDeg = 0;
};

// results は polarimetricSweep() の結果 (V, H の順)。どちらかが失敗しているか、
// 後方の点が読めなければ空を返す (片方だけの行列は作らない)。
// center は位相の基準点 = 領域の中心 [m] (カーネルの入射波の位相もここで 0)。
QVector<PolMatrix> polarimetricMatrix(const QVector<SweepResult> &results,
                                      double thetaInc, double phiInc,
                                      const std::array<double, 3> &center = {});

} // namespace ofd
