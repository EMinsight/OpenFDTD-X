// BsdfCsv.h — 散乱分布 (BRDF / BTDF) の表を読む。
//
// 1 行に「入射角 θi [°], 散乱角 θs [°], 方位 φs [°], BSDF [1/sr]」。行の順は自由で、
// 区切りはカンマ・セミコロン・タブ・空白。# で始まる行と、先頭の見出し行は飛ばす。
// 角度の定義は optics/MeasuredBsdf と同じ。θi ごとに同じ θs × φs の組がそろっていること。
#pragma once
#include "../optics/MeasuredBsdf.h"

#include <QString>

namespace ofd {

struct BsdfCsv {
    static illum::MeasuredBsdfPtr read(const QString &path, QString *err = nullptr);
    // 直前と同じファイル (更新時刻と大きさも同じ) なら読み直さない
    static illum::MeasuredBsdfPtr cached(const QString &path, QString *err = nullptr);
};

} // namespace ofd
