// UnderwaterPe.h — 水中音響タブの設定と PE (acoustics/core/ParabolicEquation) の受け渡し。
//
// 水深・音速・音源深度は BELLHOP の .env と同じ純関数 (io/BellhopIO) から取るので、
// 2 つのソルバーの条件はそろう。
#pragma once
#include "../acoustics/core/ParabolicEquation.h"
#include "ShdReader.h"

namespace ofd {

struct UnderwaterOpts;

enum class PeIssue { None, Invalid, SourceInSeabed, TooLarge };

acoustics::pe::Input underwaterPeInput(const UnderwaterOpts &u);
PeIssue underwaterPeCheck(const acoustics::pe::Input &in);
// 海底より下の受波点は kNoField にする
ShdField underwaterPeField(const acoustics::pe::Input &in, const acoustics::pe::Result &r);
// 海底に全反射する、いちばん急な角度 [°] (海底の音速の方が遅ければ 0)
double seabedCriticalAngle(const acoustics::pe::Input &in);

} // namespace ofd
