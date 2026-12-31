// MeshGltf.h — glTF 2.0 (.glb / .gltf) の取込。MeshImporter から呼ばれる。
//
// 読むもの: 既定の場面のノード (入れ子・行列・移動/回転/拡大)、メッシュの三角形
// (一覧・帯・扇)、材質の名前と色。KHR_mesh_quantization (整数の座標) も読む。
// 長さは規格で m と決まっている (ImportedMesh::inMetres)。上向きは規格では y なので、
// ほかの形式と同じ z 上向きに直して返す: (x, y, z) → (x, −z, y)。
//
// 部品は「ノードごと x 材質ごと」。点と線、骨格や変形で動かした形は読まず、notes に
// 書く。形が圧縮されているなど、読めない拡張を必須とするファイルは断る。
#pragma once
#include "MeshImporter.h"

namespace ofd {

// path は、.gltf が別のファイル (.bin) を指すときに、その場所を決めるのに使う
bool loadGltf(const QByteArray &data, const QString &path, ImportedMesh &mesh, QString *err);

} // namespace ofd
