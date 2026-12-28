// SpatialRirJob.h — プロジェクトの室から、鏡像法で多チャネルの RIR を作る。
//
// 室・音源・受音点は外部の音響ソルバーと同じ読み方 (メッシュ範囲の直方体、feeds()、
// probes()、acoustic.feeds のゲイン・遅延・指向性、acoustic.ga の気温など)。ソルバーは
// 起動しない。計算は acoustics/core/SpatialRir。
#pragma once
#include <QString>
#include <atomic>
#include <functional>
#include <vector>

#include "../acoustics/core/RirAnalyzer.h"
#include "../acoustics/core/SpatialRir.h"

namespace ofd {

class Project;

struct SpatialRirJob {
    acoustics::ShoeboxRoom room;
    std::vector<acoustics::IsmSource> sources;
    double receiver[3] = { 0, 0, 0 };
    acoustics::SpatialRirConfig config;
    int    objects = 0;            // 計算に入らない室内の物の数
    int    number = 0;             // エラーになった音源・受音点の番号 (1 起点)
    double predictedRt[6] = { 0, 0, 0, 0, 0, 0 };   // 面の吸音率から Eyring の式 [s]
};

enum class SpatialRirStatus {
    Ok, NoMesh, NoSource, NoReceiver, SourceOutside, ReceiverOutside, NotBox, NoAbsorption, BadDirectivity,
    BadInput, Cancelled, Failed
};

SpatialRirStatus prepareSpatialRir(const Project &p, SpatialRirJob *job);

struct SpatialRirResult {
    SpatialRirStatus status = SpatialRirStatus::Failed;
    SpatialRirJob job;
    acoustics::SpatialRir rir;
    // metrics = true のときだけ
    acoustics::SpatialMetrics spatial;
    bool analysed = false;
    acoustics::RirAnalysisResult analysis;          // 同じ経路のモノラルの和
};
SpatialRirResult runSpatialRir(const SpatialRirJob &job, bool metrics, const std::atomic<bool> *cancel = nullptr,
                               const std::function<void(double)> &progress = nullptr);

// 画面とファイル名に使う短い名前 ("binaural", "5.1ch" など)
QString spatialFormatTag(acoustics::SpatialFormat f);

} // namespace ofd
