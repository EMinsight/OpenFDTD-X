#!/usr/bin/env python3
"""room_blender.glb を作る (Blender の標準の glTF 書き出し)。

  blender -b --factory-startup --python-exit-code 1 -P tests/data/cad/make_room_gltf.py

読み手 (src/io/MeshGltf) と独立な書き手で作るための検証用。Blender は z 上向き・m。
  Hall  : 4 x 3 x 2 m の箱、(1, 0, 0) から。床 (z = 0) だけ材質 Carpet、ほかは Plaster
  Stage : 1 x 0.5 x 0.25 m の箱。Hall の子で、x に -1 倍の鏡像。x = 1.5..2.5、y = 0.5..1、z = 0..0.25
"""
import os
import bpy

for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)

def material(name, rgb):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (*rgb, 1.0)
    return m

def box(name, size, mats):
    x, y, z = size
    v = [(i * x, j * y, k * z) for k in (0, 1) for j in (0, 1) for i in (0, 1)]
    f = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    me = bpy.data.meshes.new(name)
    me.from_pydata(v, [], f)
    for m in mats:
        me.materials.append(m)
    if len(mats) > 1:
        me.polygons[0].material_index = 1
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    return o

plaster, carpet = material("Plaster", (0.5, 0.5, 0.5)), material("Carpet", (1.0, 0.0, 0.0))
hall = box("Hall", (4, 3, 2), [plaster, carpet])
hall.location = (1, 0, 0)
stage = box("Stage", (1, 0.5, 0.25), [plaster])
stage.parent = hall
stage.location = (1.5, 0.5, 0)
stage.scale = (-1, 1, 1)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "room_blender.glb")
bpy.ops.export_scene.gltf(filepath=out, export_format="GLB")
