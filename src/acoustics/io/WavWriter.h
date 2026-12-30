// WavWriter.h — RIFF/WAVE 書き出し (PCM16 / PCM24 / IEEE float32)。
// Qt 非依存 / C++14。自動正規化はしない (整数は ±1.0 を超える値を
// クランプして量子化、float32 は値をそのまま書き出す)。
#pragma once
#include <string>
#include <vector>

#include "../core/AcousticError.h"
#include "../core/AudioBuffer.h"

namespace ofd {
namespace acoustics {

enum class WavSampleFormat {
    Pcm16,   // 16 bit 整数 PCM
    Float32, // 32 bit IEEE float
    Pcm24    // 24 bit 整数 PCM
};

// WAV ファイルの中身をメモリに作る。GUI は QtAcousticAdapter::writeWav を使うこと —
// 下の writeWavFile のパスは OS の既定の文字コードで解釈されるので、英語版 Windows では
// 日本語のファイル名を開けない。
AcousticResult<std::vector<unsigned char>> encodeWav(const AudioBuffer &buffer, WavSampleFormat format);

// buffer の全チャンネルをインターリーブして書き出す。
// 全チャンネルのサンプル数は一致している必要がある。
AcousticResult<bool> writeWavFile(const std::string &path,
                                  const AudioBuffer &buffer,
                                  WavSampleFormat format =
                                      WavSampleFormat::Float32);

} // namespace acoustics
} // namespace ofd
