// MeshDae.h — COLLADA 1.4 / 1.5 (.dae) の取込。MeshImporter から呼ばれる。
//
// 読むもの: 場面のノード (入れ子・行列・移動/回転/拡大/向き・使い回し)、メッシュの三角形と多角形 (一覧・帯・扇)、
// 材質の名前と色。長さの単位と上向きの軸はファイルが持つので、m と z 上向きに直して返す (ImportedMesh::inMetres)。
//
// 部品は「ノードごと x 材質ごと」(glTF と同じ)。表と裏の 2 枚重ねで書かれた形 (SketchUp の両面の書き出しなど) は、
// 1 枚に戻す。線・骨格・変形・曲面は読まず、notes に書く。穴のある多角形と、別のファイルを指すものは断る。
#pragma once
#include "MeshImporter.h"

namespace ofd {

bool loadDae(const QByteArray &data, ImportedMesh &mesh, QString *err);

} // namespace ofd
