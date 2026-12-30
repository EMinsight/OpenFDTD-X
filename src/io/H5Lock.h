// H5Lock.h — HDF5 ライブラリを同時に 1 つのスレッドからだけ呼ぶための錠。
//
// HDF5 は既定のビルドではスレッド安全でない (vcpkg も Debian の libhdf5 も
// そのまま)。別々のファイルを読むだけでも内部の表を共有しているので、計算の
// スレッドと画面のスレッドが重なると落ちる。HDF5 を呼ぶ関数の入口で必ず取る。
// 読み手どうしが呼び合うので再帰ロックにする。
#pragma once
#include <mutex>

namespace ofd {

inline std::recursive_mutex &h5Mutex()
{
    static std::recursive_mutex m;
    return m;
}

using H5Lock = std::lock_guard<std::recursive_mutex>;

} // namespace ofd
