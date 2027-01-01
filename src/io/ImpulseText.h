// ImpulseText.h — テキスト形式のインパルス応答の読み書き。
//
// 書く形: 先頭に % の注釈が 1 行、続けて「時刻 [ms] 振幅」を 1 行に 1 標本。REW の Import Impulse Response が読む形
// (REW ヘルプ「Importing Measurement Data」)。チャネルが複数なら、振幅の列が増える。
//
// 読む形: 時刻と振幅の列 (時刻は ms でも s でもよい。標本の間隔からどちらかを決める)、または振幅だけの 1 列。
// 1 列のときの標本化周波数は、「数 // Sample interval (seconds)」の行 (REW の書き出し) から取り、無ければ呼ぶ側が渡す。
// 数で始まらない行と「数 // 名前」の行は見出し。「* Data start」があれば、その後だけを読む。
// 区切りは空白・タブ・コンマ・セミコロン。小数点のコンマは、区切りが別の文字のときだけ読める。
#pragma once
#include <QByteArray>
#include <QString>

#include "../acoustics/core/AudioBuffer.h"

namespace ofd {
namespace irtext {

enum class Error { None, Open, TooLarge, Empty, Columns, Number, Time, Rate, NeedRate };

struct Result {
    acoustics::AudioBuffer ir;
    Error error = Error::None;
    int   line = 0;                   // 誤りのあった行 (1 から)
    bool  timed = false;              // 時刻の列があった
    bool  seconds = false;            // それを s とみなした
};

// rateHz > 0 なら、標本化周波数が書いていない 1 列のデータに使う
Result parse(const QByteArray &text, double rateHz = 0.0);
Result load(const QString &path, double rateHz = 0.0);

QByteArray write(const acoustics::AudioBuffer &ir);

} // namespace irtext
} // namespace ofd
