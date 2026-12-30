// Worker.h — 重い計算を画面の外で走らせるスレッドを作る。
//
// Qt の描画や文字の処理が、CPU のベクトル演算 (AVX) の上位の状態を残したまま戻ることがある。
// その状態は、そこから作ったスレッドにも引き継がれ、SSE で書かれた普通の計算が
// Intel の CPU で 4 倍ほど遅くなる (2026-12-28 に実測: 同じ計算が QApplication を作る前は
// 5 秒、作った後は 22 秒)。計算を始める前に消しておく。答えは変わらない。
// ボタンの処理などでそのまま計算するときは、clearVectorState() を計算の直前で呼ぶ。
// 間に QString や QColor の処理を挟むと、また残る (2026-12-28 に実測)。
#pragma once
#include <QThread>

#include <utility>

#if defined(_MSC_VER) && defined(_M_X64)
#include <intrin.h>
#endif

namespace ofd {

#if (defined(__GNUC__) || defined(__clang__)) && defined(__x86_64__)
__attribute__((target("avx"))) inline void zeroUpperVectors() { __builtin_ia32_vzeroupper(); }
inline void clearVectorState()
{
    if (__builtin_cpu_supports("avx")) zeroUpperVectors();
}
#elif defined(_MSC_VER) && defined(_M_X64)
inline void clearVectorState()
{
    static const bool avx = [] {
        int r[4];
        __cpuid(r, 1);
        return (r[2] & (1 << 28)) != 0 && (r[2] & (1 << 27)) != 0;     // AVX と、OS の対応
    }();
    if (avx) _mm256_zeroupper();
}
#else
inline void clearVectorState() {}
#endif

// QThread::create と同じ。f の前に上の状態を消す
template <class F> QThread *createWorker(F f)
{
    return QThread::create([f = std::move(f)]() mutable {
        clearVectorState();
        f();
    });
}

} // namespace ofd
