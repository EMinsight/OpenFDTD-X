// FieldHeating.h — ofd の結果 (time_series_data.h5) から、発熱・SAR・温度上昇の分布を求める
//
// 電界と磁界は HDF5 の /freqdomain、入力電力は /post から読み、材料と形状と熱の値は
// プロジェクトから取る。計算そのものは em/VoxelThermal。
//
//   prepareHeating()  ファイルとプロジェクトを突き合わせて、計算に要るものを集める (GUI スレッド)
//   runHeating()      計算する (別スレッドで呼べる。Project には触らない)
#pragma once
#include "../core/Project.h"
#include "../em/VoxelThermal.h"

#include <QString>
#include <QVector>

#include <atomic>
#include <vector>

namespace ofd {

enum class HeatingStatus {
    Ok, NoHdf5, NoFile, NoFields,      // 読めない / 周波数ごとの電磁界が無い (古い版か別のソルバー)
    MeshMismatch,                      // 格子がプロジェクトと違う
    NoExcitation, NoPower,             // 給電も平面波も無い / 入力電力が無いか 0
    NoLoss,                            // どのセルも発熱しない
    BadInput, Failed, Cancelled
};

struct HeatingJob {
    struct Medium { double epsLoss[3] = { 0, 0, 0 };   // 分散材料の ae, be, ce
                    bool   dispersive = false;
                    double esgm = 0.0, msgm = 0.0;
                    MaterialThermal thermal; };
    QString file;
    int     frequency = 0;                    // /freqdomain/freq の番号
    double  freq_Hz = 0.0;
    em::voxel::Grid     grid;
    em::voxel::Incident wave;
    std::vector<int>    material;             // セルごとの材料番号
    std::vector<Medium> media;                // 材料番号で引く
    double scale = 0.0;                       // 振幅 1 の結果に掛ける倍率 (電力)
    double feed_W = 0.0;                      // 給電: 倍率を掛けた後の正味の入力電力
    bool   periodic[3] = { false, false, false };
    ThermalOpts opts;
};

// ファイルに入っている周波数 [Hz]。読めなければ空
QVector<double> heatingFrequencies(const QString &file);
HeatingStatus prepareHeating(const Project &p, const QString &file, int frequency, HeatingJob *job);

struct HeatingResult {
    HeatingStatus status = HeatingStatus::Failed;
    HeatingJob job;                           // 使った条件 (材料番号と格子もここ)
    std::vector<double> loss;                 // 発熱密度 [W/m³]
    double total_W = 0.0;                     // 全部の材料の発熱
    std::vector<double> byMaterial_W;         // 材料番号ごと
    // SAR (生体組織のセルだけ)。組織が無ければ tissue_kg = 0
    double tissue_kg = 0.0, tissue_W = 0.0, wholeBody_Wkg = 0.0;
    std::vector<double> density;              // 組織のセルの密度。ほかは 0
    em::voxel::SarMap sar1g, sar10g;
    // 温度上昇。解く材料が無ければ hasHeat = false
    bool hasHeat = false;
    em::voxel::HeatField   steady;
    em::voxel::HeatHistory history;           // opts.time_min まで
    double tissueRise_K = 0.0;                // 定常の温度上昇の、組織の中だけの最大 (決まらなければ NaN)
};
HeatingResult runHeating(const HeatingJob &job, const std::atomic<bool> *cancel = nullptr);

} // namespace ofd
