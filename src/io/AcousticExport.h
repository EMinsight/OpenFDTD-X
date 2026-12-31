// AcousticExport.h — 室内音響のモデルを、無償のツールが読める形で書き出す
//
//   Wavefront OBJ    Blender など。室と障害物の形。面の部位 (床・天井…) は材料名にする
//   Python           pyroomacoustics で同じ室の RIR を計算する台本
//
// 座標は .ofd と同じ (単位 m、Z が上)。GUI (Widgets) に依存しない純関数。
#pragma once
#include <QString>

namespace ofd {

class Project;

namespace acexport {

enum class Problem {
    None,
    NoRoom,            // 計算領域が無い
    BadRoom,           // 三角形メッシュの室が閉じていない
    FilledRoom,        // 「室の一部」で形を作った室 (pyroomacoustics には渡せない)
    NoSource, NoReceiver, SourceOutside, ReceiverOutside,
    NoAbsorption       // 使える吸音表の行が無い
};

struct Text {
    Problem problem = Problem::None;
    int     number = 0;      // SourceOutside / ReceiverOutside : 1 起点の番号
    QString text;            // 失敗なら空
    int     objects = 0;     // 障害物の数 (OBJ = 書いた数、Python = 書けずに省いた数)
};

// 円・楕円は 48 角形にする
constexpr int kRound = 48;

Text roomObj(const Project &p);

// 台本は自分の隣に <台本の名前>_R1.wav … を書く。振幅は直接音が 1/(4πr)、t = 0 が発音
// (この GUI と外部ソルバーの RIR と同じ)。複数音源・ゲイン・遅延は入れ、指向性は入れない
Text pyroomScript(const Project &p);

} // namespace acexport
} // namespace ofd
