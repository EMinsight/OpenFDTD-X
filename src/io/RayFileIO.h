// RayFileIO.h — 光源のレイデータ (LED メーカーなどが配る実測の光線の一覧) を読む。
//
// 対応形式 (Zemax OpticStudio の光源ファイル):
//   バイナリ .DAT / .SDF  208 バイトのヘッダ + 1 本 7 個 (x y z l m n 強度) か
//                         8 個 (末尾に波長 [μm]) の float。リトルエンディアン
//   テキスト              1 行目「本数 単位番号」、以降 1 行に 7 個か 8 個の数
// 拡張子では決めず、先頭の識別番号で見分ける。IES TM-25、ASAP、LightTools、
// TracePro の形式は読まない。
#pragma once
#include "../optics/IlluminationTrace.h"

#include <QString>

namespace ofd {

struct RayFileInfo {
    long long raysInFile = 0;   // ファイルにある本数
    double totalFlux = 0.0;     // 読んだ光線の強度の合計を、全本数あたりに直した値
    bool   lumens = false;      // ファイルが単位を lm と書いている
    bool   spectral = false;    // 光線ごとの波長がある
    QString description;        // ヘッダの説明文
};

struct RayFileIO {
    // 読めなければ nullptr (理由は err)。本数が kMaxRays を超えるファイルは
    // 等間隔に間引く。強度 0 の光線は捨てる
    static constexpr long long kMaxRays = 2000000;
    static illum::RaySetPtr read(const QString &path, RayFileInfo *info = nullptr,
                                 QString *err = nullptr, long long maxRays = kMaxRays);
    // 直前と同じファイル (更新時刻と大きさも同じ) なら読み直さない
    static illum::RaySetPtr cached(const QString &path, RayFileInfo *info = nullptr,
                                   QString *err = nullptr);
};

} // namespace ofd
