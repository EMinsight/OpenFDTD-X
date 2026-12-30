// CalibratorTone.h — 音響校正器の録音から、校正オフセット (dB SPL − dBFS) を求める。Qt 非依存 / C++14。
//
// 校正器は決まった周波数 (1 kHz か 250 Hz) の正弦波を、決まった音圧 (94 dB や 114 dB) で出す。録音の中の
// その音の実効値 [dBFS] を測れば、オフセットは「校正器の音圧 − 実効値」になる (VocalAnalyzer の Leq と
// RirAnalyzer のピークに足す値と同じ定義)。
//
// 録音には取り付けの前後の雑音が入るので、大きさが 0.5 dB の幅に収まる一番長い区間だけを使う。
// 音の大きさは、校正器の周波数の成分だけで測る (部屋の雑音やひずみは足さず、別に報告する)。
#pragma once
#include <cstddef>
#include <vector>

namespace ofd {
namespace acoustics {
namespace calibrator {

enum class Problem {
    None,
    Input,           // 標本化周波数・校正器の周波数・音圧が計算できる値でない
    TooShort,        // 大きさが揃った区間が 1 秒に満たない
    NoTone,          // 校正器の周波数の音が主でない (周波数の選び違い、別の録音)
    FullScale        // 0 dBFS に達している (振り切れていて大きさを測れない)
};

struct Result {
    Problem problem = Problem::Input;
    double offsetDb = 0.0;           // dB SPL = dBFS + offsetDb
    double levelDbfs = 0.0;          // 音の実効値
    double frequency_Hz = 0.0;       // 録音から測った周波数
    double spreadDb = 0.0;           // 使った区間の中の、大きさの最大と最小の差
    double residualDb = 0.0;         // 雑音とひずみ / 音 [dB]
    double from_s = 0.0, to_s = 0.0; // 使った区間
};

// nominal_Hz の ±4 % の中で音を探す
Result measure(const std::vector<double> &samples, double sampleRate_Hz, double nominalLevelDb, double nominal_Hz);

} // namespace calibrator
} // namespace acoustics
} // namespace ofd
