// ArrivalChannel.h — 射線の到達 (振幅・位相・遅延) から、受信波形を広い帯域で作る。
//
// 射線理論では、経路の形・遅延・幾何の拡がり・反射や焦線の位相は周波数によらない。
// 周波数で変わるのは、海水の吸収 (Thorp) と、粗い海面の反射・ガウスビームの幅で決まる振幅。
//   H(f) = Σ a·e^{iφ}·e^{−iωτ}·exp(−L·α(f)/α(f_run))        (時間の依存は e^{+iωt})
// 吸収 L は遅延の虚部から分かるので、1 回の実行の値を式で延ばせる。残りは、周波数ごとに
// 実行した値を対数周波数で補う (ChannelInput::runs に 2 つ以上入れる)。
//
// 位相 φ は全部の周波数に同じだけ付く (焦線を 1 回通ると −90°)。波形の符号を変えるだけでは
// 表せないので、周波数領域で掛ける。
//
// 振幅は、音源から 1 m の音圧を 1 としたもの。Qt 非依存 / C++14。
#pragma once
#include "AcousticError.h"

#include <complex>
#include <vector>

namespace ofd {
namespace acoustics {

struct ChannelPath {
    double amplitude = 0.0;
    double phase_rad = 0.0;
    double delay_s = 0.0;
    double loss_np = 0.0;          // 実行した周波数での、海水の吸収 [Np]
    double launch_deg = 0.0, arrival_deg = 0.0;
    int    surface = 0, bottom = 0;     // 反射の回数
};

struct ChannelRun {
    double freq_Hz = 0.0;
    std::vector<ChannelPath> paths;
};

enum class ChannelPulse { Impulse, Tone, Chirp };

struct ChannelInput {
    std::vector<ChannelRun> runs;       // 周波数の昇順
    double sampleRate_Hz = 48000.0;
    double low_Hz = 0.0, high_Hz = 0.0; // 使う帯域。両端の外側はなだらかに 0 にする
    ChannelPulse pulse = ChannelPulse::Impulse;
    double pulse_s = 0.02;              // パルスの長さ
    double tone_Hz = 0.0;               // Tone の周波数。Chirp は low から high へ掃引する
};

struct ChannelOutput {
    double start_s = 0.0;               // 標本 0 の時刻 (送信の始まりが 0)
    std::vector<double> impulse;        // インパルス応答。振幅 1 の経路が、単位標本を帯域に絞った波形になる
    std::vector<double> received;       // 受信波形 (Impulse のときは空)
    std::vector<double> envelope;       // 受信波形の包絡。Impulse のときはインパルス応答の包絡 (1 つの経路の頂点がその振幅になる)
    std::vector<double> compressed;     // 整合フィルター (送信波形との相関) の包絡。1 つの経路の頂点がその振幅になる
};

struct ChannelSummary {
    std::vector<ChannelPath> paths;     // 同じ経路の射線をまとめたもの。遅延の順、吸収は振幅に入れてある
    double freq_Hz = 0.0;
    double first_s = 0.0;
    double meanExcess_s = 0.0;          // エネルギーで重みをつけた、最初の到達からの遅れの平均
    double rmsSpread_s = 0.0;           // 同じく標準偏差 (遅延の広がり)
    double tlCoherent_dB = 0.0;         // 干渉を含む伝搬損失
    double tlIncoherent_dB = 0.0;       // エネルギーの和の伝搬損失
};

// 周波数 f の伝達関数。遅延は origin_s からの差で数える
std::complex<double> channelResponse(const std::vector<ChannelRun> &runs, double freq_Hz, double origin_s = 0.0);

AcousticResult<ChannelOutput> synthesizeChannel(const ChannelInput &in);

// 1 つの実行の経路をまとめ、その周波数での指標を出す。経路が無ければ paths は空
ChannelSummary summarizeChannel(const ChannelRun &run);

// 送信波形 (sampleRate_Hz の標本)。両端の 5 % をなだらかにする
std::vector<double> channelPulse(const ChannelInput &in);

} // namespace acoustics
} // namespace ofd
