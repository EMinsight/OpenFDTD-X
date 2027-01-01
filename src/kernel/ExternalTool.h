// ExternalTool.h — 手元に入っている外部ツールを探して、起動する
//
// 多くの GUI ツールは PATH に入らないので、OS ごとの標準の置き場所も見る。
#pragma once
#include <QString>
#include <QStringList>

namespace ofd {
namespace exttool {

// アプリケーションが置かれる標準の場所
QStringList appRoots();
// VST プラグインが置かれる標準の場所
QStringList vstRoots();

// roots の下で patterns に合う最初のもの (無ければ空)。patterns は "/" 区切りで、各段に * と ? が使える
// ("Blender Foundation/Blender*/blender.exe")。同じ段に複数あれば名前が後ろのもの (新しい版) を先に見る
QString findUnder(const QStringList &roots, const QStringList &patterns);

// PATH で names を探し、無ければ標準の場所で patterns を探す
QString find(const QStringList &names, const QStringList &patterns);

// 切り離して起動する。macOS の .app は open に渡す
bool launch(const QString &program, const QStringList &args = QStringList());

// Python の実行ファイル (無ければ空)
QString python();

// Blender に .obj を開かせる引数。空の場面に、Z を上として読み込む
QStringList blenderOpenObj(const QString &objPath);

} // namespace exttool
} // namespace ofd
