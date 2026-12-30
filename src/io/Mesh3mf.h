// Mesh3mf.h — 3MF (3D Manufacturing Format) の取込。MeshImporter から呼ばれる。
//
// 読むもの: core 仕様の object (mesh / components) と build の item (変換行列)、
// production 拡張の p:path (別の .model に置いた物体。スライサーが使う)、
// basematerials と material 拡張の colorgroup の色。
// 長さはファイルの unit から **m へ換算して** 返す (ImportedMesh::inMetres)。
//
// 部品は「build に置いた物体ごと x 色ごと」。type = support は造形用の支柱で
// 製品の形ではないので読まず、その数を notes に書く。形を変える拡張 (格子の梁・
// 論理演算など) を必須とするファイルは、形が欠けたまま通さず断る。
#pragma once
#include "MeshImporter.h"

namespace ofd {

bool load3mf(const QByteArray &data, ImportedMesh &mesh, QString *err);

} // namespace ofd
