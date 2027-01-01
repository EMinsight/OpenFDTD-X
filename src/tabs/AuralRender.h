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

// 同時に鳴らす音源の 1 つ。位置と指向性は AuralRenderJob::spatial.sources の同じ番号
struct AuralVoice {
    QString path, name;
    double  level_dB = 0.0;               // 1 m での音圧レベル。音源どうしの差だけを使う
    double  start_s = 0.0;                // 鳴り始める時刻
};

struct AuralRenderJob {
    // 空でなければ、dryPath と rirPath の代わりに使う。それぞれの平均の強さ (RMS) を
    // レベルに合わせ、位置ごとの RIR と畳み込んで足す。レベルが最大の音源の大きさは変えない。
    // spatial.moves があれば、道筋のある音源がそれぞれ動く (時刻はその音源が鳴り始めてから)。
    // moves が空で spatial.path があれば、最初の 1 つだけが動く。頭の動きは全部に効き、
    // 時刻は最初の音源が鳴り始めてから数える
    std::vector<AuralVoice> voices;
    QString dryPath, outPath;
    QString rirPath;                      // 空なら spatial から計算する
    SpatialRirJob spatial;
    audioedit::SourcePrep prep;           // 音源の前処理 (トリム・HPF・ゲイン)
    double rate = 48000.0;                // 書き出すサンプリング周波数 [Hz]
    acoustics::WavSampleFormat format = acoustics::WavSampleFormat::Pcm24;
    // 両耳の音を計算するときだけ使う。source_dB は voices が空のとき (あれば、最も大きい音源の level_dB)
    AcousticOpts::ImageSource::Microphone mic;
    int gainMode = 0;                     // 0 = そのまま、1 = 頭打ちしない大きさにそろえる
};

struct AuralRenderResult {
    bool ok = false;
    QString error;                        // 空でなければ失敗の理由 (WAV の読み書き・畳み込み)
    SpatialRirStatus status = SpatialRirStatus::Ok;   // RIR の計算の結果
    SpatialRirResult rir;                 // 計算したとき
    bool moving = false;                  // 動く音源 (spatial.path) として計算したか
    // その道筋の点検。問題があれば ok = false で、movingVoice がその音源 (voices の番号)。無ければ全部の中での最小・最大
    acoustics::MotionCheck motion;
    int  movingVoice = 0;
    int  tailPoints = 0;                  // MovingAudio::points (音源どうしの和)
    acoustics::ConvolutionInfo info;
    bool microphone = false;              // ダミーヘッドのマイクの特性を付けたか
    double sourceLevel_dB = 0.0;          // そのとき使った、音源の 1 m での音圧レベル
    double earPeak_dB = 0.0;              // 耳での最大。同じ高さの正弦波の音圧レベル
    double referenceRms = 0.0;            // 音源 (voices なら reference) の平均の強さ
    int reference = 0;                    // voices のうち、大きさを変えなかったもの
    int channels = 0;
    double seconds = 0.0;
    QtAcousticAdapter::RirResampleNote note;          // RIR のサンプリング周波数を変えたか
};

AuralRenderResult renderAural(const AuralRenderJob &job, const std::atomic<bool> *cancel = nullptr,
                              const std::function<void(double)> &progress = nullptr);

} // namespace ofd
