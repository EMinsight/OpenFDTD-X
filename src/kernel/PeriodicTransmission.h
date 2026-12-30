// PeriodicTransmission.h — 周期構造 (FSS・多層板) の透過率と反射率 (垂直入射)。
//
// 平面波を 1 回当て、構造の手前と奥の面の全界を near2d.log から読む。周期構造の
// 透過波・反射波のうち入射と同じ方向へ進む 0 次の平面波は、面内の複素平均に等しい
// (高次の回折波と近接場は 1 周期の平均で消える)。手前の面では、平均から入射波を
// 引いたものが反射波になる。
//
//   T = Σ|⟨E⟩_奥|²,   R = Σ|⟨E⟩_手前 − E_inc|²   (E_inc の大きさ 1、面内の 2 成分)
//
// 周期が波長以上だと高次の回折波も電力を運ぶ。そこは 0 次だけの値なので印を付ける。
// 斜め入射は、隣の周期との位相差を付けられないカーネルの周期境界では解けない。
#pragma once
#include <QString>
#include <QVector>

#include "SweepRunner.h"

namespace ofd {

class Project;

enum class FssBlock {
    Ok, NotFdtd, NoPlaneWave, HasFeed, NoFreq2,
    NotNormal,       // 入射方向が座標軸に沿っていない
    BadPbc,          // 面内の 2 方向が周期境界でない / 入射方向が周期境界
    OneCell,         // 面内が 1 セル (ofd_post の節点の補間が成り立たない)
    NoRoom           // 手前か奥の面に物体が掛かる (両側とも空気が要る)
};

struct FssSetup {
    FssBlock block = FssBlock::NotFdtd;
    int    axis = 2;             // 入射の軸 (0=x 1=y 2=z)
    int    pol = 1;
    double dir[3] = {};          // 進行方向 (単位ベクトル)
    double e[3] = {};            // 入射電界の向き (カーネルの ei と同じ符号)
    double center[3] = {};       // 位相の基準 (領域の中心)
    double front = 0, back = 0;  // 手前 / 奥の面の座標
    double period = 0;           // 面内の周期の長い方 [m]
};
FssSetup fssSetup(const Project &p);
SweepConfig fssSweep(const FssSetup &s);

struct FssPoint {
    double freqHz = 0;
    double T = 0, R = 0;         // 0 次の全体 (両方の偏波)
    double Tcross = 0, Rcross = 0;   // そのうち入射と直交する偏波
    bool   higherOrders = false; // 高次の回折波が伝わる周波数
};

// near2d.log の本文から。面が揃わない・値が読めなければ空
QVector<FssPoint> fssPoints(const QString &near2dText, const FssSetup &s);
QVector<FssPoint> fssPoints(const SweepResult &r, const FssSetup &s);

} // namespace ofd
