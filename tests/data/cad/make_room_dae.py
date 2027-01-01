#!/usr/bin/env python3
"""hall_pycollada.dae を作る (pip install pycollada numpy)。room_assimp.dae は、glTF の見本を assimp 5.3 で変換したもの:

  python3 tests/data/cad/make_room_dae.py
  assimp export tests/data/cad/room_blender.glb tests/data/cad/room_assimp.dae

どちらも、読み手 (src/io/MeshDae) と独立な書き手で作るための検証用。hall_pycollada.dae は inch・z 上向き。
  Hall  : L 字の部屋。床は (0,0) (200,0) (200,100) (100,100) (100,300) (0,300)、高さ 120。床だけ材質 Carpet、ほかは Wall。多角形のまま
  Chair : 20 x 20 x 40 の箱を 2 回。(20, 20, 0) と、z 軸まわりに 90 度回して (160, 40, 0)
"""
import os
import numpy as np
import collada as C

m = C.Collada()
m.assetInfo.unitname, m.assetInfo.unitmeter, m.assetInfo.upaxis = "inch", 0.0254, C.asset.UP_AXIS.Z_UP


def material(name, rgb):
    e = C.material.Effect(name + "-fx", [], "phong", diffuse=(*rgb, 1.0))
    m.effects.append(e)
    a = C.material.Material(name + "-id", name, e)
    m.materials.append(a)
    return a


def solid(name, floor, height, mats):
    n = len(floor)
    v = np.array([(x, y, z) for z in (0, height) for x, y in floor], dtype=float)
    g = C.geometry.Geometry(m, name + "-geo", name, [C.source.FloatSource(name + "-pos", v, ("X", "Y", "Z"))])
    use = C.source.InputList()
    use.addInput(0, "VERTEX", "#" + name + "-pos")
    down = list(range(n))[::-1]
    rest = [list(range(n, 2 * n))] + [[i, (i + 1) % n, n + (i + 1) % n, n + i] for i in range(n)]
    for faces, mat in (([down], mats[0]), (rest, mats[-1])):
        g.primitives.append(g.createPolylist(np.array(sum(faces, [])), np.array([len(f) for f in faces]), use, mat.name))
    m.geometries.append(g)
    return C.scene.GeometryNode(g, [C.scene.MaterialNode(a.name, a, inputs=[]) for a in dict.fromkeys(mats)])


carpet, wall, wood = material("Carpet", (1, 0, 0)), material("Wall", (0.8, 0.8, 0.6)), material("Wood", (0.4, 0.2, 0))
hall = solid("Hall", [(0, 0), (200, 0), (200, 100), (100, 100), (100, 300), (0, 300)], 120, [carpet, wall])
chair = solid("Chair", [(0, 0), (20, 0), (20, 20), (0, 20)], 40, [wood])
nodes = [C.scene.Node("Hall", children=[hall]),
         C.scene.Node("Chair", children=[chair], transforms=[C.scene.TranslateTransform(20, 20, 0)]),
         C.scene.Node("Chair2", children=[chair], transforms=[C.scene.TranslateTransform(160, 40, 0), C.scene.RotateTransform(0, 0, 1, 90)])]
m.scenes.append(C.scene.Scene("scene", nodes))
m.scene = m.scenes[0]
m.write(os.path.join(os.path.dirname(os.path.abspath(__file__)), "hall_pycollada.dae"))
