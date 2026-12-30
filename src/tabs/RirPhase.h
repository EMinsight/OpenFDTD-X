// RirPhase.h — 実測 RIR の位相応答の評価と、最小位相への補正の書き出し
// (音源モデリングタブ「可聴化品質指標」)。計算は acoustics/core/ExcessPhase。
#pragma once
#include <QString>

#include "../acoustics/core/ExcessPhase.h"
#include "../acoustics/core/RirAnalyzer.h"
#include "../core/Project.h"

namespace ofd {

// 直接音とみなす区間。長さは利用者が決める — 位相で崩れた直接音の尾は反射と同じように
// 検出されるので、最初の反射で自動的に切ると、ずれを小さく見積もってしまう。
acoustics::ExcessPhaseConfig directWindow(const OperaAcousticSettings &settings);
// 区間の中にある、反射らしい最初のピークの遅れ [s]。無ければ 0
double peakInsideWindow(const acoustics::RirAnalysisResult &r, const OperaAcousticSettings &settings);

// settings の RIR を補正して outPath へ float32 WAV で書く。補正は分析チャンネルから
// 求めて全チャンネルに同じものを掛ける (チャンネル間の時間差は変わらない)。
// 掃引録音の設定のときは、取り出したインパルス応答 (1ch) を補正して書く。
bool writeCorrectedRir(const OperaAcousticSettings &settings, const QString &outPath,
                       int *channels, QString *error);

} // namespace ofd
