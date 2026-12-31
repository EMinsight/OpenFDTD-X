// AuralRender.h — ドライ音源と RIR から、聴くための WAV を作る。
// RIR は WAV を読むか、直方体の室から鏡像法で計算する (両耳・Ambisonics・5.1ch など)。
#pragma once
#include <QString>
#include <atomic>
#include <functional>

#include "../acoustics/core/ConvolutionEngine.h"
#include "../acoustics/io/WavWriter.h"
#include "../acoustics/qt/QtAcousticAdapter.h"
#include "../audio/AudioEditEngine.h"
#include "../kernel/SpatialRirJob.h"

namespace ofd {

struct AuralRenderJob {
    QString dryPath, outPath;
    QString rirPath;                      // 空なら spatial から計算する
    SpatialRirJob spatial;
    audioedit::SourcePrep prep;           // 音源の前処理 (トリム・HPF・ゲイン)
    double rate = 48000.0;                // 書き出すサンプリング周波数 [Hz]
    acoustics::WavSampleFormat format = acoustics::WavSampleFormat::Pcm24;
    int gainMode = 0;                     // 0 = そのまま、1 = 頭打ちしない大きさにそろえる
};

struct AuralRenderResult {
    bool ok = false;
    QString error;                        // 空でなければ失敗の理由 (WAV の読み書き・畳み込み)
    SpatialRirStatus status = SpatialRirStatus::Ok;   // RIR の計算の結果
    SpatialRirResult rir;                 // 計算したとき
    bool moving = false;                  // 動く音源 (spatial.path) として計算したか
    acoustics::MotionCheck motion;        // その道筋の点検。問題があれば ok = false
    int  tailPoints = 0;                  // MovingAudio::points
    acoustics::ConvolutionInfo info;
    int channels = 0;
    double seconds = 0.0;
    QtAcousticAdapter::RirResampleNote note;          // RIR のサンプリング周波数を変えたか
};

AuralRenderResult renderAural(const AuralRenderJob &job, const std::atomic<bool> *cancel = nullptr,
                              const std::function<void(double)> &progress = nullptr);

} // namespace ofd
