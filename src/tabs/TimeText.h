// TimeText.h — 計算時間の目安の表示 (位相ライブラリと位相設計で共用)。
#pragma once
#include "../I18n.h"

#include <algorithm>
#include <cmath>

namespace ofd {

// rough = 残り時間の目安。60 秒未満は 10 秒単位、それ以上は切り上げて細かく見せない。
inline QString timeSpanText(double seconds, bool rough)
{
    static const bool once = [] {
        I18n::reg("tms_sec", "%1 秒", "%1 s");
        I18n::reg("tms_min", "%1 分", "%1 min");
        I18n::reg("tms_hour", "%1 時間", "%1 h");
        return true;
    }();
    (void)once;
    if (seconds < 60.0)
        return I18n::tr("tms_sec").arg(rough ? std::max(10, 10 * int(std::ceil(seconds / 10.0)))
                                             : int(seconds));
    if (seconds < 5400.0)
        return I18n::tr("tms_min").arg(rough ? int(std::ceil(seconds / 60.0))
                                             : int(seconds / 60.0));
    return I18n::tr("tms_hour").arg(seconds / 3600.0, 0, 'f', 1);
}

} // namespace ofd
