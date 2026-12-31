// SlabMode.h — 3 層の板 (上 / 芯 / 下、横に一様) を進むモードの実効屈折率。
//
// 損失の無い誘電体だけを扱う。Qt に依存しない。
#pragma once

namespace ofd {
namespace optics {

struct Slab {
    double nCore = 3.476, nTop = 1.0, nBottom = 1.0;
    double thickness = 220.0;      // λ と同じ単位
};

// order 番目 (0 = 基本) のモードの実効屈折率。導波しないか、入力が使えなければ 0。
// te: 電場が板の面内 (TE)。false なら磁場が面内 (TM)
double slabIndex(const Slab &s, double lambda, bool te, int order = 0);
// 導波するモードの数 (片方の偏光)
int slabModeCount(const Slab &s, double lambda, bool te);

} // namespace optics
} // namespace ofd
