#!/usr/bin/env python3
"""plates_inch.3mf を作る (3MF Consortium の lib3mf で書く。pip install lib3mf)。

読み手 (src/io/Mesh3mf) と独立な書き手で作るための検証用。単位は inch。
  base   : 1 x 2 x 3 の箱。原点 (0,0,0)。object の色 copper
  assy   : base を x = +4 に置いたものと、x について鏡映して (10,0,0) に置いたもの
           → 全体を z 軸まわりに +90 度回して置く
  mixed  : 1 x 1 x 1 の箱 (z = 10)。上下の面だけ green、残りは copper
  prop   : 造形用の支柱 (type = support)。取り込まない
"""
import os
from lib3mf import get_wrapper
import lib3mf

w = get_wrapper()
m = w.CreateModel()
m.SetUnit(lib3mf.ModelUnit.Inch)
mat = m.AddBaseMaterialGroup()
copper = mat.AddMaterial("copper", w.RGBAToColor(184, 115, 51, 255))
green = mat.AddMaterial("green", w.RGBAToColor(0, 128, 0, 255))


def xf(rows):
    t = lib3mf.Transform()
    for i in range(4):
        for j in range(3):
            t.Fields[i][j] = rows[i][j]
    return t


def box(name, a, b, c):
    o = m.AddMeshObject()
    o.SetName(name)
    v = [(x, y, z) for z in (0, c) for y in (0, b) for x in (0, a)]
    for p in v:
        q = lib3mf.Position()
        for i in range(3):
            q.Coordinates[i] = p[i]
        o.AddVertex(q)
    f = [(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4),
         (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)]
    for t in f:
        q = lib3mf.Triangle()
        for i in range(3):
            q.Indices[i] = t[i]
        o.AddTriangle(q)
    return o


one = [[1, 0, 0], [0, 1, 0], [0, 0, 1], [0, 0, 0]]
base = box("base", 1, 2, 3)
base.SetObjectLevelProperty(mat.GetResourceID(), copper)
m.AddBuildItem(base, xf(one))

assy = m.AddComponentsObject()
assy.SetName("assy")
assy.AddComponent(base, xf([[1, 0, 0], [0, 1, 0], [0, 0, 1], [4, 0, 0]]))
assy.AddComponent(base, xf([[-1, 0, 0], [0, 1, 0], [0, 0, 1], [10, 0, 0]]))
# 行ベクトル: (x, y) → (-y, x)
m.AddBuildItem(assy, xf([[0, 1, 0], [-1, 0, 0], [0, 0, 1], [0, 0, 0]]))

mixed = box("mixed", 1, 1, 1)
mixed.SetObjectLevelProperty(mat.GetResourceID(), copper)
for i in range(12):
    p = lib3mf.TriangleProperties()
    p.ResourceID = mat.GetResourceID()
    for k in range(3):
        p.PropertyIDs[k] = green if i < 4 else copper
    mixed.SetTriangleProperties(i, p)
m.AddBuildItem(mixed, xf([[1, 0, 0], [0, 1, 0], [0, 0, 1], [0, 0, 10]]))

prop = box("prop", 50, 50, 50)
prop.SetType(lib3mf.ObjectType.Support)
m.AddBuildItem(prop, xf(one))

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plates_inch.3mf")
m.QueryWriter("3mf").WriteToFile(out)
print(out, os.path.getsize(out))
