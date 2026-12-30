// AbxTest.h — ABX 聴取テストの準備 (長さ・レベルを揃える) と判定。Qt 非依存 / C++14。
//
// X が A か B かを n 回答え、c 回以上当たる確率を、でたらめに答えた場合 (確率 1/2 の
// 二項分布) について求める (片側)。小さければ「聞き分けた」と言える。
// 大きくても「違いが無い」ことの証明にはならない。
#pragma once
#include "AcousticError.h"
#include "AudioBuffer.h"

namespace ofd {
namespace acoustics {
namespace abx {

// P(正解数 >= correct | でたらめ)。範囲外の引数は 1
double chanceProbability(int correct, int trials);
// 確率が alpha 以下になる最小の正解数。全問正解でも届かなければ -1
int requiredCorrect(int trials, double alpha);

struct Pair {
    AudioBuffer a, b;
    double gainADb, gainBDb;   // 掛けたゲイン (0 以下)
    Pair() : a(), b(), gainADb(0), gainBDb(0) {}
};
// 短い方の末尾を 0 で延ばし、matchLevel なら全体の RMS を小さい方に合わせる。
// ±1 を越えるときは両方を同じだけ下げる (越えたまま整数で書くと片方だけ歪む)。
// 標本化周波数・チャンネル数が違うもの、無音のものはエラー
AcousticResult<Pair> prepare(const AudioBuffer &a, const AudioBuffer &b, bool matchLevel);

} // namespace abx
} // namespace acoustics
} // namespace ofd
