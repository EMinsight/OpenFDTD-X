// SpatialRirJob.h — プロジェクトの室から、鏡像法で多チャネルの RIR を作る。
//
// 室・音源・受音点は外部の音響ソルバーと同じ読み方 (メッシュ範囲の直方体、feeds()、
// probes()、acoustic.feeds のゲイン・遅延・指向性、acoustic.ga の気温など)。ソルバーは
// 起動しない。計算は acoustics/core/SpatialRir。
#pragma once
#include <QString>
#include <array>
#include <atomic>
#include <functional>
#include <vector>

#include "../acoustics/core/MovingSource.h"
#include "../acoustics/core/RirAnalyzer.h"
#include "../acoustics/core/SpatialRir.h"
#include "../core/Project.h"

namespace ofd {

// 測定した頭 (SOFA)。file が空なら剛な球。計算の初めに読む
struct HeadChoice {
    QString file;
    int     directions = 0, skipped = 0;            // 最も遠い距離の向きの数、ほかの距離で使わなかった向きの数
    double  distance_m = 0.0;                       // 測定の距離 (最も遠いもの)
    int     rings = 0;                              // ほかに使った、近い距離の数
    double  nearest_m = 0.0;                        // そのうち最も近い距離
    double  gap_deg = 0.0;                          // 測った向きから最も離れた向き
};

struct SpatialRirJob {
    acoustics::ShoeboxRoom room;
    std::vector<acoustics::IsmSource> sources;
    double receiver[3] = { 0, 0, 0 };
    acoustics::SpatialRirConfig config;
    int    objects = 0;            // 計算に入らない室内の物の数
    int    number = 0;             // エラーになった音源・受音点の番号 (1 起点)。BadHead なら SofaProblem
    HeadChoice head;
    acoustics::Trajectory path;    // 1 番目の音源の動き。空なら、音源も頭も止まっている
    std::function<acoustics::HeadPose(double)> turn;    // 時刻 [s] → 頭の向き (室の座標)。空なら止まっている
    bool   facesListener = false;  // 動く 1 番目の音源の指向性の軸を、いつも受音点へ
    // 音源ごとの動き (sources と同じ並び)。voices を渡して moving = true のときだけ入る。空の道筋は止まった音源
    struct Move { acoustics::Trajectory path; bool facesListener = false; };
    std::vector<Move> moves;
    double predictedRt[6] = { 0, 0, 0, 0, 0, 0 };   // 面の吸音率から Eyring の式 [s]
};

enum class SpatialRirStatus {
    Ok, NoMesh, NoSource, NoReceiver, SourceOutside, ReceiverOutside, NotBox, NoAbsorption, BadDirectivity,
    BadInput, BadHead, SourceInHead, Cancelled, Failed
};

// 音源の位置 (.ofd と同じ座標) と駆動。feeds() の代わりに使うとき
struct SpatialVoice {
    double pos[3] = { 0, 0, 0 };
    AcousticOpts::FeedDrive drive;
    bool hasMotion = false;        // 真なら motion で動く。偽なら、1 番目だけが image_source.motion で動く
    SourceMotion motion;
};
// moving = true なら、動きの設定 (image_source.motion) を path に入れる。
// probe は受音点の番号 (0 起点)。負なら設定のもの。
// voices が空なら feeds() を使う。job->number は voices の並びの番号 (1 起点)
SpatialRirStatus prepareSpatialRir(const Project &p, SpatialRirJob *job, bool moving = false,
                                   const std::vector<SpatialVoice> &voices = {}, int probe = -1);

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

// job.path で動く 1 番目の音源と、止まっているほかの音源で、乾いた音 (job.config.sampleRateHz、1 チャネル) を鳴らす
struct MovingRender {
    SpatialRirResult rir;          // 状態・頭・残りの響き。nearestMeters は動きの中で最も近い距離
    acoustics::MovingAudio moving;
};
MovingRender runMovingSource(const SpatialRirJob &job, const std::vector<double> &dry, const std::atomic<bool> *cancel = nullptr,
                             const std::function<void(double)> &progress = nullptr);

// ── SOFA の書き出し ─────────────────────────────────────────────────────────
// 音源と受音点の全部の組を、1 つずつ計算する (音源を足し合わせない)。音源のゲイン・遅延・指向性は入る
struct SpatialSetJob {
    std::vector<SpatialRirJob> takes;   // 音源ごとに、受音点の順
    int    sources = 0, receivers = 0;
    double origin[3] = { 0, 0, 0 };     // takes の座標の原点 (.ofd の座標)
    int    receiver = 0;                // prepare が失敗した受音点の番号 (1 起点)
};
// 両耳・Ambisonics・モノラルだけ。スピーカーの配置 (5.1ch・22.2ch) は BadInput
SpatialRirStatus prepareSpatialSet(const Project &p, SpatialSetJob *job);
struct SpatialSetResult {
    SpatialRirStatus status = SpatialRirStatus::Failed;
    SpatialRirResult about;             // 注意の文に使う。job・rir の数値だけで、波形は無い
    std::vector<acoustics::AudioBuffer> rir;            // takes の順
    bool   tooLarge = false;            // 全部を覚えられない (status = BadInput)
};
constexpr double kSpatialSetMaxSamples = 6e7;           // 波形の標本の合計
SpatialSetResult runSpatialSet(const SpatialSetJob &job, const std::atomic<bool> *cancel = nullptr,
                               const std::function<void(double)> &progress = nullptr);

// 上の結果を SOFA (SingleRoomSRIR) に書く。位置は .ofd の座標
bool writeSpatialSet(const QString &path, const QString &title, const SpatialSetJob &job, const SpatialSetResult &r, QString *err);

// 計算の入力を文字列にしたもの。変わったら結果は古い
QString spatialInputKey(const acoustics::ShoeboxRoom &room, const std::vector<acoustics::IsmSource> &sources);

// ── 客席の面の空間印象 (LF・LFC・IACC・BQI) ─────────────────────────────────
// 室は size [m] の直方体 (ホール解析タブの寸法。メッシュは見ない)、音源は無指向 1 台。どの席も音源を向く
struct SeatMapJob {
    acoustics::ShoeboxRoom room;
    std::vector<acoustics::IsmSource> sources;
    std::vector<std::array<double, 3>> seats;
    std::size_t lateFrom = 0;      // この番号からの席は、80 ms〜1 s の量 (IACC_L・G) も計算する
    HeadChoice head;
};
SpatialRirStatus prepareSeatMap(const Project &p, const double size[3], const double source[3],
                                const std::vector<std::array<double, 3>> &seats, std::size_t lateFrom, SeatMapJob *job);
struct SeatMapResult {
    SpatialRirStatus status = SpatialRirStatus::Failed;
    std::vector<acoustics::SpatialMetrics> seats;
    HeadChoice head;
    int number = 0;                // BadHead の SofaProblem
};
SeatMapResult runSeatMap(const SeatMapJob &job, const std::atomic<bool> *cancel = nullptr,
                         const std::function<void(double)> &progress = nullptr);

// 画面とファイル名に使う短い名前 ("binaural", "5.1ch" など)
QString spatialFormatTag(acoustics::SpatialFormat f);

} // namespace ofd
