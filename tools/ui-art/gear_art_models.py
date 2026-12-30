"""장비 탭 그림의 모형과 렌더(결정 571). Blender 안에서 돌며, 보통은 make_gear_art.py가 부른다.

모든 모양은 이 파일이 직접 만든다. 스카이림이나 PoE2의 모델과 그림은 쓰지 않는다(결정 187·516).
실행: blender -b --factory-startup -P gear_art_models.py -- <출력 폴더> [이름,이름,...]
"""
import math
import os
import sys

import bmesh
import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Matrix, Vector

SIZE = 512
MARGIN = 0.045  # 그림 가장자리에 남기는 빈 자리의 비율
BLACK = (0.004, 0.004, 0.005)
TAU = 2 * math.pi
rad = math.radians


# ---- 재질 ----
def mat(name, color, metallic=0.0, rough=0.5, emit=None, strength=0.0, noise=0.0, scale=6.0, coat=0.0, bump=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Metallic"].default_value = metallic
    b.inputs["Roughness"].default_value = rough
    b.inputs["Coat Weight"].default_value = coat
    if emit:
        b.inputs["Emission Color"].default_value = (*emit, 1)
        b.inputs["Emission Strength"].default_value = strength
    if noise or bump:
        tex = nt.nodes.new("ShaderNodeTexNoise")
        tex.inputs["Scale"].default_value = scale
        tex.inputs["Detail"].default_value = 8
        co = nt.nodes.new("ShaderNodeTexCoord")
        nt.links.new(co.outputs["Object"], tex.inputs["Vector"])
        if noise:
            ramp = nt.nodes.new("ShaderNodeValToRGB")
            ramp.color_ramp.elements[0].position = 0.35
            ramp.color_ramp.elements[1].position = 0.7
            ramp.color_ramp.elements[0].color = (*[c * (1 - noise) for c in color], 1)
            ramp.color_ramp.elements[1].color = (*[min(1, c * (1 + noise * 0.6)) for c in color], 1)
            nt.links.new(tex.outputs["Fac"], ramp.inputs["Fac"])
            nt.links.new(ramp.outputs["Color"], b.inputs["Base Color"])
        if bump:
            bn = nt.nodes.new("ShaderNodeBump")
            bn.inputs["Strength"].default_value = bump
            bn.inputs["Distance"].default_value = 0.03
            nt.links.new(tex.outputs["Fac"], bn.inputs["Height"])
            nt.links.new(bn.outputs["Normal"], b.inputs["Normal"])
    return m


M = {}


def materials():
    M.clear()
    for name, color, metallic, rough, extra in (
        ("steel", (0.56, 0.57, 0.6), 1, 0.3, dict(noise=0.35, scale=5, bump=0.12)),
        ("dark", (0.2, 0.2, 0.23), 1, 0.42, dict(noise=0.4, scale=6, bump=0.2)),
        ("iron", (0.34, 0.33, 0.33), 1, 0.45, dict(noise=0.45, scale=7, bump=0.3)),
        ("bronze", (0.62, 0.36, 0.14), 1, 0.34, dict(noise=0.4, scale=6, bump=0.15)),
        ("gold", (0.95, 0.62, 0.2), 1, 0.24, dict(noise=0.2, scale=5, bump=0.05)),
        ("silver", (0.82, 0.83, 0.86), 1, 0.2, dict(noise=0.15, scale=5)),
        ("leather", (0.2, 0.085, 0.035), 0, 0.55, dict(noise=0.5, scale=8, bump=0.5)),
        ("hide", (0.34, 0.17, 0.075), 0, 0.6, dict(noise=0.45, scale=6, bump=0.5)),
        ("wrap", (0.07, 0.035, 0.022), 0, 0.6, dict(noise=0.4, scale=10, bump=0.4)),
        ("wood", (0.24, 0.1, 0.035), 0, 0.42, dict(noise=0.5, scale=4, bump=0.3, coat=0.3)),
        ("cloth", (0.42, 0.33, 0.22), 0, 0.85, dict(noise=0.4, scale=7, bump=0.5)),
        ("robe", (0.075, 0.12, 0.26), 0, 0.8, dict(noise=0.35, scale=7, bump=0.4)),
        ("sash", (0.27, 0.05, 0.04), 0, 0.75, dict(noise=0.35, scale=8, bump=0.4)),
        ("string", (0.7, 0.63, 0.5), 0, 0.6, {}),
        ("black", BLACK, 0, 0.9, {}),
    ):
        M[name] = mat(name, color, metallic, rough, **extra)


# ---- 모양 만들기 ----
def add(me, m, smooth=True):
    o = bpy.data.objects.new("part", me)
    bpy.context.collection.objects.link(o)
    me.materials.append(M[m] if isinstance(m, str) else m)
    for p in me.polygons:
        p.use_smooth = smooth
    return o


def bevel(o, w=0.02, seg=3, angle=35):
    b = o.modifiers.new("b", "BEVEL")
    b.width, b.segments, b.limit_method, b.angle_limit = w, seg, "ANGLE", rad(angle)
    return o


def loft(rings, m, cap=True, smooth=True):
    """점 개수가 같은 고리들을 이어 붙인 겉면."""
    bm = bmesh.new()
    vs = [[bm.verts.new(p) for p in r] for r in rings]
    n = len(rings[0])
    for a, b in zip(vs, vs[1:]):
        for i in range(n):
            j = (i + 1) % n
            bm.faces.new((a[i], a[j], b[j], b[i]))
    if cap:
        bm.faces.new(list(reversed(vs[0])))
        bm.faces.new(vs[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("loft")
    bm.to_mesh(me)
    bm.free()
    return add(me, m, smooth)


def lathe(profile, m, seg=48, smooth=True):
    return loft([[(r * math.cos(TAU * i / seg), r * math.sin(TAU * i / seg), z) for i in range(seg)] for r, z in profile], m, True, smooth)


def prism(pts, depth, m, bev=0.02, y=0.0):
    """XZ 평면 다각형을 Y로 두껍게 한다."""
    o = loft([[(x, y - depth / 2, z) for x, z in pts], [(x, y + depth / 2, z) for x, z in pts]], m, True, False)
    return bevel(o, bev) if bev else o


def tube(points, radii, m, seg=20):
    """점을 잇는 관. 굵기는 수 하나, 점마다 하나, 또는 (가로, 세로)."""
    pts = [Vector(p) for p in points]
    rings = []
    for i, p in enumerate(pts):
        t = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
        side = t.cross(Vector((0, 1, 0)))
        if side.length < 1e-3:
            side = t.cross(Vector((1, 0, 0)))
        side.normalize()
        nrm = side.cross(t).normalized()
        r = radii[i] if isinstance(radii, (list, tuple)) else radii
        rx, ry = r if isinstance(r, tuple) else (r, r)
        rings.append([tuple(p + side * rx * math.cos(TAU * k / seg) + nrm * ry * math.sin(TAU * k / seg)) for k in range(seg)])
    return loft(rings, m)


def torus(R, r, m, loc=(0, 0, 0), rot=(0, 0, 0), sx=1.0):
    bpy.ops.mesh.primitive_torus_add(major_radius=R, minor_radius=r, major_segments=72, minor_segments=20, location=loc, rotation=rot)
    o = bpy.context.object
    o.scale.x = sx
    o.data.materials.append(M[m] if isinstance(m, str) else m)
    for p in o.data.polygons:
        p.use_smooth = True
    return o


def ball(r, m, loc=(0, 0, 0), scale=(1, 1, 1), smooth=True, sub=4):
    bpy.ops.mesh.primitive_ico_sphere_add(radius=r, subdivisions=sub, location=loc)
    o = bpy.context.object
    o.scale = scale
    o.data.materials.append(M[m] if isinstance(m, str) else m)
    for p in o.data.polygons:
        p.use_smooth = smooth
    return o


def gem(r, color, loc=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1), glow=0.12, sides=8):
    prof = [(0.001, -0.75), (0.62, -0.32), (1.0, 0.05), (0.78, 0.36), (0.45, 0.46), (0.001, 0.46)]
    o = lathe([(a * r, b * r) for a, b in prof], mat("gem", color, 0, 0.08, emit=color, strength=glow, coat=1), sides, False)
    o.location, o.rotation_euler, o.scale = loc, rot, scale
    return o


def loose():
    return [o for o in bpy.context.scene.objects if o.type in ("MESH", "EMPTY") and o.parent is None]


def group(objs, rot=(0, 0, 0), loc=(0, 0, 0)):
    e = bpy.data.objects.new("g", None)
    bpy.context.collection.objects.link(e)
    for o in objs:
        if o.parent is None:
            o.parent = e
    e.rotation_euler, e.location = rot, loc
    return e


def pose(x=0.0, y=0.0, z=0.0):
    """모두 묶어 돌린다. 크기와 자리는 stage()가 그림에 꽉 차게 맞춘다."""
    group(loose(), (rad(x), rad(y), rad(z)))


def on_ell(rx, ry, a, p=2.0):
    c, s = math.cos(a), math.sin(a)
    return rx * math.copysign(abs(c) ** (2 / p), c), ry * math.copysign(abs(s) ** (2 / p), s)


def ell(rx, ry, z, n=48, p=2.0, cy=0.0):
    return [(x, cy + y, z) for x, y in (on_ell(rx, ry, TAU * i / n, p) for i in range(n))]


def at(prof, z):
    """(rx, ry, z[, cy]) 단면 목록에서 높이 z의 단면."""
    prof = sorted((*q, 0.0)[:4] for q in prof)
    prof.sort(key=lambda q: q[2])
    for a, b in zip(prof, prof[1:]):
        if z <= b[2]:
            k = max(0.0, (z - a[2]) / (b[2] - a[2]))
            return tuple(a[i] + (b[i] - a[i]) * k for i in (0, 1, 3))
    return prof[-1][0], prof[-1][1], prof[-1][3]


def shell(prof, z0, z1, span, th, m, off=0.0, p=2.4, rows=10, cols=28, bev=0.0):
    """단면을 따라 휜 판. span은 (시작각, 끝각) 또는 높이 비율을 받아 각을 주는 함수. -90도가 앞이다."""
    outer, inner = [], []
    for i in range(rows + 1):
        k = i / rows
        z = z0 + (z1 - z0) * k
        rx, ry, cy = at(prof, z)
        a0, a1 = span(k) if callable(span) else span
        o_row, i_row = [], []
        for j in range(cols + 1):
            a = rad(a0 + (a1 - a0) * j / cols)
            x, y = on_ell(rx + off + th, ry + off + th, a, p)
            o_row.append((x, cy + y, z))
            x, y = on_ell(rx + off, ry + off, a, p)
            i_row.append((x, cy + y, z))
        outer.append(o_row)
        inner.append(i_row)
    o = loft([a + b[::-1] for a, b in zip(outer, inner)], m)
    bevel(o, bev or min(0.02, th * 0.3), 2, 50)
    return o


def grip(z0, z1, r, m="wrap", turns=9):
    lathe([(r, z0), (r * 1.08, (z0 + z1) / 2), (r, z1)], m)
    for i in range(turns):
        torus(r * 1.04, r * 0.2, m, (0, 0, z0 + (z1 - z0) * (i + 0.5) / turns), (0.18, 0, 0))


def blade(z0, z1, w, t, m="steel", tip=0.28):
    rings = []
    for i in range(26):
        k = i / 25
        z, ww = z0 + (z1 - z0) * k, w * (1 - 0.18 * k)
        if k > 1 - tip:
            ww *= math.sqrt(max(0.0, 1 - ((k - (1 - tip)) / tip) ** 1.7)) + 0.01
        tt = t * (ww / w) ** 0.6
        mid = tt * (0.55 if k < 0.7 else 1.1)  # 가운데 홈
        rings.append([(-ww, 0, z), (-ww * 0.35, -tt, z), (0, -mid, z), (ww * 0.35, -tt, z), (ww, 0, z), (ww * 0.35, tt, z), (0, tt, z), (-ww * 0.35, tt, z)])
    return loft(rings, m, True, False)


# ---- 무기 ----
def sword(z1=1.32, w=0.135, guard=0.42, hilt=-0.98, turns=8, turn=42):
    blade(-0.42, z1, w, 0.3 * w)
    g = guard
    tube([(-g, 0, -0.36), (-g * 0.67, 0, -0.45), (0, 0, -0.47), (g * 0.67, 0, -0.45), (g, 0, -0.36)], [0.035, 0.05, 0.075, 0.05, 0.035], "bronze")
    for s in (-1, 1):
        ball(0.055, "bronze", (s * (g + 0.01), 0, -0.35))
    grip(hilt, -0.5, 0.062, turns=turns)
    lathe([(0.03, hilt - 0.22), (0.1, hilt - 0.17), (0.115, hilt - 0.1), (0.08, hilt - 0.02), (0.05, hilt + 0.01)], "bronze")
    gem(0.05, (0.5, 0.05, 0.03), (0, -0.1, hilt - 0.1), (rad(90), 0, 0))
    pose(9, turn, 0)


def dagger():
    blade(-0.2, 0.86, 0.15, 0.045, tip=0.55)
    tube([(-0.27, 0, -0.27), (0, 0, -0.22), (0.27, 0, -0.27)], [0.045, 0.07, 0.045], "dark")
    grip(-0.74, -0.27, 0.07, "leather", turns=6)
    lathe([(0.03, -0.92), (0.1, -0.88), (0.11, -0.8), (0.07, -0.74)], "dark")
    pose(9, 42, 0)


def axe():
    lathe([(0.055, -1.2), (0.06, -0.4), (0.05, 1.05)], "wood")
    grip(-1.1, -0.55, 0.066, turns=7)
    lathe([(0.02, -1.28), (0.085, -1.24), (0.09, -1.14), (0.06, -1.1)], "iron")
    edge = [(0.2 + 0.5 * math.cos(rad(58 - 116 * i / 12)), 0.72 + 0.5 * math.sin(rad(58 - 116 * i / 12))) for i in range(13)]
    prism([(0.0, 0.92), (0.2, 0.9), (0.52, 1.12), *edge, (0.46, 0.3), (0.2, 0.5), (0.0, 0.5)], 0.09, "steel", 0.035)
    prism([(-0.02, 0.86), (-0.26, 0.8), (-0.42, 0.7), (-0.26, 0.6), (-0.02, 0.54)], 0.1, "steel", 0.03)
    lathe([(0.09, 0.46), (0.11, 0.5), (0.11, 0.93), (0.09, 0.97)], "dark")
    pose(11, 38, 0)


def battleaxe():
    lathe([(0.05, -1.55), (0.058, -0.4), (0.05, 1.18)], "wood")
    grip(-1.4, -0.75, 0.064, turns=9)
    lathe([(0.02, -1.66), (0.08, -1.62), (0.09, -1.5), (0.06, -1.45)], "iron")
    for s in (-1, 1):
        edge = [(s * (0.16 + 0.62 * math.cos(rad(62 - 124 * i / 14))), 0.68 + 0.66 * math.sin(rad(62 - 124 * i / 14))) for i in range(15)]
        prism([(0.0, 0.88), (s * 0.2, 0.86), *edge, (s * 0.2, 0.5), (0.0, 0.48)], 0.09, "steel", 0.035)
        prism([(s * 0.12, 0.8), (s * 0.4, 0.9), (s * 0.47, 0.68), (s * 0.4, 0.46), (s * 0.12, 0.56)], 0.115, "dark", 0.02)
    lathe([(0.09, 0.4), (0.12, 0.45), (0.12, 0.91), (0.09, 0.96)], "bronze")
    lathe([(0.07, 1.0), (0.06, 1.08), (0.01, 1.34)], "steel")
    pose(11, 38, 0)


def mace():
    lathe([(0.055, -0.75), (0.05, 0.75)], "dark")
    grip(-1.0, -0.35, 0.075)
    lathe([(0.02, -1.2), (0.1, -1.16), (0.13, -1.08), (0.1, -1.0), (0.07, -0.98)], "bronze")
    lathe([(0.06, -0.36), (0.1, -0.33), (0.1, -0.28), (0.06, -0.25)], "bronze")
    lathe([(0.07, 0.42), (0.15, 0.5), (0.17, 0.75), (0.15, 1.0), (0.08, 1.08), (0.05, 1.2), (0.01, 1.32)], "steel")
    for i in range(7):
        o = prism([(0.12, 0.45), (0.3, 0.56), (0.42, 0.76), (0.3, 0.98), (0.12, 1.06)], 0.05, "steel", 0.018)
        o.rotation_euler = (0, 0, TAU * i / 7 + 0.2)
    for z in (0.42, 1.06):
        torus(0.13, 0.03, "bronze", (0, 0, z))
    pose(14, 42, 0)


def warhammer():
    lathe([(0.055, -1.5), (0.06, -0.3), (0.055, 1.0)], "wood")
    grip(-1.38, -0.7, 0.07, turns=9)
    lathe([(0.02, -1.62), (0.09, -1.57), (0.1, -1.45), (0.06, -1.4)], "iron")
    prism([(-0.46, 0.46), (0.46, 0.46), (0.46, 0.92), (-0.46, 0.92)], 0.4, "iron", 0.05)
    for s in (-1, 1):
        prism([(s * 0.44, 0.4), (s * 0.62, 0.36), (s * 0.62, 1.02), (s * 0.44, 0.98)], 0.52, "steel", 0.05)
        prism([(s * 0.2, 0.43), (s * 0.29, 0.43), (s * 0.29, 0.95), (s * 0.2, 0.95)], 0.44, "bronze", 0.02)
    lathe([(0.1, 0.38), (0.13, 0.42), (0.13, 0.98), (0.1, 1.03), (0.05, 1.12)], "bronze")
    pose(13, 36, 14)


def bow():
    pts, thick = [], []
    n = 41
    for i in range(n):
        k = -1 + 2 * i / (n - 1)
        x = 0.62 * (1 - k * k) - max(0, abs(k) - 0.78) - max(0, abs(k) - 0.86) * 0.9
        pts.append((x, 0, 1.25 * k))
        thick.append((0.04 + 0.055 * (1 - abs(k)), 0.035 + 0.036 * (1 - abs(k))))
    tube(pts, thick, "wood")
    a, b = Vector(pts[1]), Vector(pts[-2])
    tube([a, (a + b) / 2, b], 0.012, "string", 8)
    mid = n // 2
    tube([pts[mid - 4], pts[mid], pts[mid + 4]], [(0.11, 0.08)] * 3, "wrap")
    for i, r in ((mid - 5, 0.105), (mid + 5, 0.105), (6, 0.076), (12, 0.076), (n - 13, 0.076), (n - 7, 0.076)):
        ball(r, "bronze", pts[i], (1, 0.85, 0.48))
    pose(6, 38, -14)


def crossbow():
    # 총몸은 세로로 길고, 활은 위쪽에 가로로 얹힌다.
    prism([(-0.1, -0.35), (0.1, -0.35), (0.085, 1.02), (-0.085, 1.02)], 0.2, "wood", 0.03)
    prism([(-0.1, -1.15), (0.1, -1.15), (0.1, -0.3), (-0.1, -0.3)], 0.18, "wood", 0.04, y=0.1)
    prism([(-0.15, -1.22), (0.15, -1.22), (0.13, -1.02), (-0.13, -1.02)], 0.26, "bronze", 0.03, y=0.1)
    prism([(-0.035, -0.1), (0.035, -0.1), (0.035, 1.0), (-0.035, 1.0)], 0.05, "dark", 0.01, y=-0.1)
    pts, thick = [], []
    for i in range(31):
        k = -1 + 2 * i / 30
        pts.append((0.98 * k, -0.02, 0.86 - 0.46 * abs(k) ** 1.9))
        thick.append((0.05 + 0.05 * (1 - abs(k)), 0.045 + 0.03 * (1 - abs(k))))
    tube(pts, thick, "steel")
    for i, r in ((15, 0.13), (9, 0.085), (21, 0.085)):
        ball(r, "bronze", pts[i], (0.6, 1, 1.05))
    tube([pts[0], (0, -0.13, 0.1), pts[-1]], 0.014, "string", 8)
    tube([(0, -0.15, 0.05), (0, -0.15, 1.05)], 0.028, "wood", 10)
    lathe([(0.055, 0), (0.05, 0.05), (0.002, 0.24)], "steel").location = (0, -0.15, 1.05)
    lathe([(0.075, 0.0), (0.09, 0.03), (0.09, 0.09), (0.075, 0.12)], "dark").location = (0, -0.13, 0.03)
    torus(0.15, 0.03, "dark", (0, 0, 1.15), (rad(90), 0, 0))
    pose(8, 34, -10)


def staff():
    pts = [(0.03 * math.sin(i * 0.7), 0, -1.75 + 2.55 * i / 16) for i in range(17)]
    tube(pts, [0.045 + 0.018 * (i / 16) + 0.006 * math.sin(i * 1.9) for i in range(17)], "wood")
    lathe([(0.02, -1.9), (0.06, -1.86), (0.075, -1.7), (0.055, -1.62)], "bronze")
    grip(-0.35, 0.15, 0.07, "leather", turns=7)
    lathe([(0.07, 0.62), (0.12, 0.68), (0.13, 0.8), (0.08, 0.88)], "bronze")
    ball(0.21, mat("focus", (0.05, 0.3, 0.55), 0, 0.12, emit=(0.05, 0.45, 1), strength=0.9, coat=1, noise=0.4, scale=3), (0, 0, 1.16))
    for i in range(4):
        a = TAU * i / 4 + 0.5
        c, s = math.cos(a), math.sin(a)
        tube([(0.08 * c, 0.08 * s, 0.8), (0.26 * c, 0.26 * s, 0.94), (0.31 * c, 0.31 * s, 1.18), (0.2 * c, 0.2 * s, 1.42), (0.05 * c, 0.05 * s, 1.52)],
             [0.06, 0.055, 0.045, 0.032, 0.01], "bronze", 12)
    pose(8, 38, 0)


# ---- 방패 ----
def shield_heavy():
    def curve(x):
        return -0.34 * (1 - (x / 0.8) ** 2)

    def plate(s, th, m, off):
        rings = []
        for i in range(17):
            k = i / 16
            z = (-1.15 + 2.25 * k) * (1 if s == 1 else s * 1.02)
            w = 0.74 * s * (math.sin(math.pi / 2 * (0.12 + 0.88 * k / 0.35)) ** 0.8 if k < 0.35 else 1)
            xs = [-w + 2 * w * j / 12 for j in range(13)]
            rings.append([(x, curve(x) - off, z) for x in xs] + [(x, curve(x) - off + th, z) for x in reversed(xs)])
        return bevel(loft(rings, m), 0.02, 2, 50)
    plate(1.0, 0.12, "steel", 0.0)
    plate(0.88, 0.1, "iron", 0.05)
    for z in (-0.35, 0.5):
        xs = [-0.72 + 1.44 * i / 12 for i in range(13)]
        bevel(loft([[(x, curve(x) - 0.13, z - 0.07), (x, curve(x) - 0.13, z + 0.07), (x, curve(x) - 0.06, z + 0.07), (x, curve(x) - 0.06, z - 0.07)] for x in xs], "steel"), 0.015)
        for x in (-0.58, -0.3, 0.3, 0.58):
            ball(0.045, "bronze", (x, curve(x) - 0.15, z))
    ball(0.21, "steel", (0, -0.44, 0.08), (1, 0.55, 1))
    torus(0.22, 0.038, "bronze", (0, -0.44, 0.08), (rad(90), 0, 0))
    pose(4, 0, 28)


def shield_light():
    face = [(0.02, -0.2), (0.3, -0.19), (0.6, -0.13), (0.86, -0.02), (0.86, 0.05), (0.6, -0.05), (0.02, -0.1)]
    disc = [lathe([(r, -z) for r, z in face], "hide", 64)]
    disc.append(torus(0.87, 0.06, "iron"))
    disc.append(lathe([(0.3, 0.16), (0.31, 0.21), (0.27, 0.25), (0.22, 0.24)], "iron"))
    disc.append(ball(0.21, "steel", (0, 0, 0.24), (1, 1, 0.62)))
    for i in range(8):
        a = TAU * i / 8 + 0.2
        c, s = math.cos(a), math.sin(a)
        disc.append(tube([(0.3 * c, 0.3 * s, 0.2), (0.56 * c, 0.56 * s, 0.16), (0.84 * c, 0.84 * s, 0.04)], [(0.03, 0.014)] * 3, "leather", 8))
        disc.append(ball(0.04, "bronze", (0.87 * c, 0.87 * s, 0.05), sub=3))
        disc.append(ball(0.03, "bronze", (0.58 * c, 0.58 * s, 0.17), sub=3))
    group(disc, (rad(90), 0, 0))
    pose(2, 0, 30)


# ---- 투구 ----
def helm_heavy():
    prof = [(0.6, 0.66, -0.85), (0.63, 0.7, -0.6), (0.62, 0.7, 0.0), (0.6, 0.68, 0.35), (0.52, 0.58, 0.66), (0.36, 0.4, 0.84), (0.12, 0.14, 0.93)]
    bevel(loft([ell(*q, p=2.4) for q in prof], "iron"), 0.02)
    for z in (-0.8, 0.08):
        shell(prof, z - 0.055, z + 0.055, (0, 359.9), 0.045, "bronze", cols=60, rows=3)
    for s in (-1, 1):
        shell(prof, 0.19, 0.29, (-90 + s * 8, -90 + s * 46), 0.012, "black", off=0.002, rows=3)
        for j in range(3):
            for i in range(3):
                rx, ry, _ = at(prof, -0.2 - 0.14 * j)
                x, y = on_ell(rx, ry, rad(-90 + s * (17 + 11 * i)), 2.4)
                ball(0.03, "black", (x, y, -0.2 - 0.14 * j), sub=2)
    shell(prof, -0.78, 0.74, (-95, -85), 0.05, "bronze", cols=4)
    for i in range(9):
        x, y = on_ell(0.67, 0.75, rad(192 + 156 * i / 8), 2.4)
        ball(0.032, "steel", (x, y, 0.08), sub=3)
    pose(9, 0, 28)


def helm_light():
    prof = [(0.6, 0.66, -0.8), (0.62, 0.68, -0.4), (0.62, 0.7, -0.1), (0.6, 0.68, 0.2), (0.52, 0.58, 0.5), (0.36, 0.4, 0.72), (0.1, 0.12, 0.84)]
    shell(prof, -0.12, 0.84, (0, 359.9), 0.03, "hide", cols=60)
    shell(prof, -0.16, 0.02, (0, 359.9), 0.05, "iron", off=0.02, cols=60, rows=3)
    shell(prof, 0.0, 0.83, (-97, -83), 0.035, "iron", off=0.025, cols=6)
    shell(prof, 0.0, 0.83, (83, 97), 0.035, "iron", off=0.025, cols=6)
    for a in (-7, 173):
        shell(prof, 0.0, 0.83, (a, a + 14), 0.035, "iron", off=0.025, cols=6)
    for s in (-1, 1):  # 볼 가리개
        shell(prof, -0.82, -0.14, lambda k, s=s: (-90 + s * (62 - 14 * k), -90 + s * (92 + 16 * k)), 0.05, "leather", cols=10)
        for z in (-0.3, -0.58):
            rx, ry, _ = at(prof, z)
            x, y = on_ell(rx + 0.05, ry + 0.05, rad(-90 + s * 78), 2.4)
            ball(0.04, "bronze", (x, y, z), sub=3)
    shell(prof, -0.5, -0.1, lambda k: (-90 - 5 - 3 * k, -90 + 5 + 3 * k), 0.05, "iron", off=0.03, cols=6)
    for i in range(16):
        x, y = on_ell(0.695, 0.775, TAU * i / 16 + 0.2, 2.4)
        ball(0.028, "bronze", (x, y, -0.07), sub=3)
    ball(0.075, "bronze", (0, 0, 0.87), (1, 1, 0.8))
    pose(8, 0, 30)


def helm_cloth():
    prof = [(0.86, 0.62, -0.98, 0.0), (0.74, 0.56, -0.8, 0.0), (0.5, 0.48, -0.52, 0.02), (0.55, 0.6, -0.15, 0.02), (0.57, 0.66, 0.2, 0.03), (0.5, 0.6, 0.5, 0.08),
            (0.34, 0.42, 0.74, 0.16), (0.1, 0.14, 0.9, 0.26)]

    def gap(k):  # 얼굴이 보이는 틈: 어깨에서 좁고 얼굴에서 넓고 위에서 닫힌다.
        z = -0.98 + 1.88 * k
        g = 9 if z < -0.52 else 9 + 45 * math.sin(math.pi * min(1, (z + 0.52) / 1.12)) ** 0.7 if z < 0.6 else 3
        return -90 + g, 270 - g
    shell(prof, -0.98, 0.9, gap, 0.045, "robe", rows=34, cols=54)
    inner = [(rx * 0.93, ry * 0.9, z, cy + 0.03) for rx, ry, z, cy in prof]
    loft([ell(rx, ry, z, p=2.4, cy=cy) for rx, ry, z, cy in inner], "black")
    for s in (0, 1):  # 틈을 따라 두른 금빛 단
        edge = []
        for i in range(30):
            k = 0.02 + 0.8 * i / 29
            rx, ry, cy = at(prof, -0.98 + 1.88 * k)
            x, y = on_ell(rx + 0.035, ry + 0.035, rad(gap(k)[s]), 2.4)
            edge.append((x, cy + y, -0.98 + 1.88 * k))
        tube(edge, 0.034, "gold", 10)
    ball(0.075, "gold", (0, -0.6, -0.56), (1.2, 0.6, 1.2))
    gem(0.05, (0.1, 0.35, 0.8), (0, -0.65, -0.56), (rad(90), 0, 0))
    pose(8, 0, 30)


# ---- 갑옷 ----
TORSO = [(0.5, 0.3, -0.95), (0.47, 0.29, -0.7), (0.45, 0.28, -0.45), (0.52, 0.32, -0.1), (0.6, 0.38, 0.25), (0.62, 0.37, 0.5), (0.55, 0.3, 0.7), (0.34, 0.22, 0.82)]


def torso(base, trim):
    bevel(loft([ell(*q, p=2.5) for q in TORSO], base), 0.02)
    torus(0.27, 0.06, trim, (0, 0, 0.83), (0.12, 0, 0), 1.15)
    shell(TORSO, -0.52, -0.34, (0, 359.9), 0.03, "wrap", cols=60, rows=3, p=2.5)
    prism([(-0.1, -0.53), (0.1, -0.53), (0.1, -0.33), (-0.1, -0.33)], 0.06, "bronze", 0.02, y=-0.32)


def skirt(m, count=7):
    for i in range(count):
        a = rad(200 + 140 * i / (count - 1))
        o = prism([(-0.105, -0.36), (0, -0.42), (0.105, -0.36), (0.095, 0.02), (-0.095, 0.02)], 0.045, m, 0.015)
        o.location = (0.5 * math.cos(a), 0.31 * math.sin(a), -0.6)
        o.rotation_euler = (rad(-9), 0, a + math.pi / 2)


def shoulders(m, sizes):
    for s in (-1, 1):
        for r, dz, dx in sizes:
            ball(r, m, (s * (0.62 + dx), 0, 0.56 + dz), (1.0, 1.05, 0.5))
        for a in (-60, -100, -140):
            ball(0.028, "bronze", (s * 0.66 + 0.2 * math.cos(rad(a)), 0.27 * math.sin(rad(a)), 0.53), sub=2)


def body_heavy():
    torso("steel", "bronze")
    shell(TORSO, -0.3, 0.7, (-93.5, -86.5), 0.035, "steel", cols=4, p=2.5)
    for z in (-0.2, 0.02):  # 배를 덮은 판의 이음
        shell(TORSO, z - 0.02, z + 0.02, (195, 345), 0.02, "bronze", cols=30, rows=3, p=2.5)
    skirt("iron")
    shoulders("steel", ((0.29, 0.0, 0.0), (0.25, -0.14, 0.06), (0.21, -0.26, 0.1)))
    pose(7, 0, 20)


def body_light():
    torso("hide", "leather")
    prism([(-0.05, -0.33), (0.05, -0.33), (0.075, 0.72), (-0.075, 0.72)], 0.05, "leather", 0.015, y=-0.37)
    for i in range(6):
        z, y = -0.2 + 0.16 * i, -0.39 - 0.03 * math.sin(i / 5 * math.pi)
        for a, b in ((-0.13, 0.13), (0.13, -0.13)):
            tube([(a, y, z - 0.04), (b, y, z + 0.05)], 0.017, "string", 8)
    skirt("leather")
    shoulders("leather", ((0.27, 0.0, 0.0), (0.24, -0.13, 0.06), (0.2, -0.25, 0.1)))
    pose(7, 0, 20)


def body_cloth():
    prof = [(0.8, 0.56, -1.3), (0.68, 0.47, -0.95), (0.55, 0.38, -0.5), (0.44, 0.29, -0.12), (0.5, 0.31, 0.2), (0.55, 0.32, 0.5), (0.46, 0.27, 0.72), (0.27, 0.2, 0.84)]
    rings = []
    for i in range(30):
        z = -1.3 + 2.14 * i / 29
        rx, ry, _ = at(prof, z)
        fold = 0.05 * max(0.0, min(1.0, (-0.15 - z) / 0.9))  # 아래로 갈수록 깊어지는 주름
        rings.append([(x * (1 + fold * math.cos(11 * a)), y * (1 + fold * math.cos(11 * a)), z)
                      for a, (x, y) in ((TAU * j / 132, on_ell(rx, ry, TAU * j / 132, 2.3)) for j in range(132))])
    loft(rings, "robe")
    for s in (-1, 1):
        arm = [(s * 0.42, 0, 0.6), (s * 0.62, -0.02, 0.42), (s * 0.76, -0.06, 0.1), (s * 0.86, -0.12, -0.22), (s * 0.92, -0.18, -0.46)]
        tube(arm, [0.17, 0.18, 0.18, 0.22, 0.29], "robe", 28)
        tube([(s * 0.9, -0.165, -0.4), (s * 0.925, -0.185, -0.48)], [0.285, 0.305], "gold", 28)
        tube([(s * 0.915, -0.175, -0.44), (s * 0.93, -0.19, -0.5)], [0.25, 0.265], "black", 28)
        shell(prof, -1.28, 0.72, lambda k, s=s: (-90 + s * (4 - 1.5 * k), -90 + s * (11 - 3 * k)), 0.03, "gold", cols=4, rows=30, p=2.3, off=0.02)
    shell(prof, -0.22, -0.02, (0, 359.9), 0.045, "sash", cols=60, rows=4, p=2.3)
    prism([(-0.1, -0.24), (0.1, -0.24), (0.1, 0.0), (-0.1, 0.0)], 0.07, "gold", 0.03, y=-0.34)
    prism([(-0.1, -0.85), (0.04, -0.88), (0.09, -0.2), (-0.05, -0.2)], 0.03, "sash", 0.01, y=-0.47)
    torus(0.24, 0.055, "gold", (0, -0.01, 0.84), (0.14, 0, 0), 1.15)
    pose(7, 0, 18)


# ---- 장갑과 신발 ----
def gloves(kind):
    skin, plate, band = {"heavy": ("wrap", "steel", "bronze"), "light": ("leather", None, "hide"), "cloth": ("robe", None, "gold")}[kind]

    def hand(sx):
        before = set(bpy.context.scene.objects)
        cuff = [(0.33, 0.28, -0.8), (0.29, 0.25, -0.62), (0.21, 0.19, -0.2), (0.19, 0.16, -0.08)]
        loft([ell(*q, p=2.4) for q in cuff], skin)
        if kind == "heavy":
            for z0, z1, off in ((-0.82, -0.52, 0.05), (-0.56, -0.3, 0.035), (-0.34, -0.08, 0.02)):
                shell(cuff, z0, z1, (0, 359.9), 0.03, plate, off=off, cols=48, rows=4)
            shell(cuff, -0.85, -0.77, (0, 359.9), 0.05, band, off=0.05, cols=48, rows=3)
        elif kind == "light":
            shell(cuff, -0.84, -0.64, (0, 359.9), 0.045, band, off=0.01, cols=48, rows=4)
            for z in (-0.44, -0.24):
                shell(cuff, z - 0.035, z + 0.035, (0, 359.9), 0.028, "wrap", cols=48, rows=3)
                rx, ry, _ = at(cuff, z)
                prism([(-0.055, z - 0.05), (0.055, z - 0.05), (0.055, z + 0.05), (-0.055, z + 0.05)], 0.04, "bronze", 0.012, y=-ry - 0.03)
        else:
            for z in (-0.79, -0.6):
                shell(cuff, z - 0.03, z + 0.03, (0, 359.9), 0.03, band, cols=48, rows=3)
            for i in range(4):
                shell(cuff, -0.44 + 0.09 * i, -0.36 + 0.09 * i, (0, 359.9), 0.02, "cloth", cols=48, rows=3)
        loft([ell(*q, p=3) for q in ((0.19, 0.13, -0.08), (0.25, 0.14, 0.12), (0.26, 0.13, 0.32), (0.22, 0.1, 0.42))], skin)
        if plate:
            prism([(-0.21, -0.02), (0.21, -0.02), (0.25, 0.34), (0.12, 0.44), (-0.12, 0.44), (-0.25, 0.34)], 0.07, plate, 0.03, y=-0.14)
        elif kind == "light":
            prism([(-0.14, 0.02), (0.14, 0.02), (0.17, 0.3), (0, 0.38), (-0.17, 0.3)], 0.05, band, 0.025, y=-0.14)
        else:
            gem(0.07, (0.1, 0.35, 0.8), (0, -0.15, 0.16), (rad(90), 0, 0))
            torus(0.075, 0.018, "gold", (0, -0.15, 0.16), (rad(90), 0, 0))
        for i in range(4):
            x, ln = -0.18 + 0.12 * i, (0.32, 0.4, 0.38, 0.28)[i]
            tube([(x, 0, 0.36), (x * 1.06, -0.05, 0.36 + ln * 0.5), (x * 1.08, -0.02, 0.36 + ln)], [0.062, 0.058, 0.045], skin)
            ball(0.045, skin, (x * 1.08, -0.02, 0.36 + ln))
            if plate:
                for q0, q1, r in ((0.02, 0.3, 0.078), (0.35, 0.62, 0.073), (0.67, 0.93, 0.066)):
                    bend = lambda q: -0.05 * (1 - abs(2 * q - 1))
                    bevel(tube([(x * 1.04, bend(q0), 0.36 + ln * q0), (x * 1.08, bend(q1), 0.36 + ln * q1)], [r, r * 0.94], plate), 0.01, 2)
        tube([(sx * 0.2, -0.02, 0.05), (sx * 0.34, -0.06, 0.2), (sx * 0.38, -0.06, 0.38)], [0.075, 0.066, 0.05], skin)
        ball(0.05, skin, (sx * 0.38, -0.06, 0.38))
        return [o for o in bpy.context.scene.objects if o not in before]
    group(hand(1), (0.05, rad(-14), rad(16)), (-0.36, 0.25, 0.0))
    group(hand(-1), (0.05, rad(14), rad(-10)), (0.36, -0.2, -0.04))


def boots(kind):
    skin, top = {"heavy": ("wrap", "steel"), "light": ("leather", "hide"), "cloth": ("robe", "gold")}[kind]
    cut = 0.3 if kind == "cloth" else 0.85  # 목 높이

    def boot():
        before = set(bpy.context.scene.objects)
        shin = [(0.18, 0.22, -0.2, 0.02), (0.19, 0.22, 0.15, 0.04), (0.24, 0.27, 0.55, 0.05), (0.27, 0.3, 0.85, 0.05), (0.27, 0.3, 1.0, 0.05)]
        path = [(cut * (1 - k) + 0.15 * k if cut > 0.4 else 0.3 - 0.15 * k, None) for k in (0, 0.45, 1)]
        rings = [ell(*at(shin, z)[:2], z, 40, cy=at(shin, z)[2]) for z, _ in path]
        for (cy, cz), rx, ry, t in (((0.02, -0.2), 0.18, 0.22, 5), ((-0.06, -0.48), 0.2, 0.27, 30), ((-0.2, -0.66), 0.215, 0.24, 55), ((-0.45, -0.75), 0.22, 0.17, 75),
                                    ((-0.72, -0.8), 0.19, 0.12, 85), ((-0.88, -0.83), 0.1, 0.07, 90)):
            turn = Matrix.Rotation(rad(-t), 4, "X")
            rings.append([tuple(Vector((0, cy, cz)) + turn @ Vector((rx * math.cos(TAU * i / 40), ry * math.sin(TAU * i / 40), 0))) for i in range(40)])
        loft(rings, skin)
        ball(0.17, skin, (0, 0.0, -0.74), (1, 1.05, 0.8))
        sole = [((0.2 + 0.03 * math.cos(2 * a)) * math.cos(a), -0.32 + 0.6 * math.sin(a)) for a in (TAU * i / 32 for i in range(32))]
        bevel(loft([[(x, y, -0.95) for x, y in sole], [(x, y, -0.86) for x, y in sole]], "wrap" if kind != "heavy" else "dark", True, False), 0.015)
        if kind == "heavy":
            for z0, z1, off in ((0.42, 0.88, 0.03), (0.06, 0.46, 0.02), (-0.24, 0.1, 0.03)):
                shell(shin, z0, z1, (150, 390), 0.035, top, off=off, cols=40, rows=6)
            shell(shin, 0.84, 0.93, (0, 359.9), 0.05, "bronze", off=0.03, cols=48, rows=3)
            shell(shin, -0.2, 0.86, (-94, -86), 0.03, "bronze", off=0.06, cols=4, rows=16)
            def swell(r, k):
                mid = sum((Vector(q) for q in r), Vector()) / len(r)
                return [tuple(mid + (Vector(q) - mid) * k) for q in r]
            foot = rings[-6:]
            for a, b in zip(foot, foot[1:]):  # 발등을 덮은 판이 앞 판 위로 조금씩 겹친다
                bevel(loft([swell(a, 1.05), swell(a, 1.13), swell(b, 1.1), swell(b, 1.02)], top, False), 0.008, 2)
            loft([swell(foot[-1], 1.1), swell([(x, y - 0.05, z) for x, y, z in foot[-1]], 0.6)], top)
        elif kind == "light":
            shell(shin, 0.7, 0.93, (0, 359.9), 0.05, top, off=0.005, cols=48, rows=4)
            for z in (0.45, 0.1):
                shell(shin, z - 0.05, z + 0.05, (0, 359.9), 0.03, "wrap", cols=48, rows=3)
                prism([(-0.06, z - 0.06), (0.06, z - 0.06), (0.06, z + 0.06), (-0.06, z + 0.06)], 0.04, "bronze", 0.012, y=at(shin, z)[2] - at(shin, z)[1] - 0.03)
            ball(0.205, "hide", (0, -0.64, -0.79), (0.98, 1.1, 0.68))
        else:
            shell(shin, 0.22, 0.33, (0, 359.9), 0.04, top, off=0.005, cols=48, rows=3)
            shell(shin, -0.02, 0.1, (0, 359.9), 0.03, "sash", off=0.005, cols=48, rows=3)
            tube([(0, -0.24, 0.18), (0, -0.3, -0.28), (0, -0.47, -0.52), (0, -0.76, -0.66)], 0.022, "gold", 10)
            gem(0.06, (0.1, 0.35, 0.8), (0, -0.225, 0.04), (rad(90), 0, 0))
        return [o for o in bpy.context.scene.objects if o not in before]
    group(boot(), (0, 0, rad(48)), (-0.36, 0.45, 0.12))
    group(boot(), (0, 0, rad(48)), (0.34, -0.25, -0.02))


# ---- 장신구 ----
def ring(metal="gold", color=None):
    torus(0.62, 0.1, metal, (0, 0, -0.18), (rad(90), 0, 0))
    torus(0.62, 0.045, metal, (0, -0.09, -0.18), (rad(90), 0, 0))
    if color:
        lathe([(0.12, 0.38), (0.22, 0.46), (0.3, 0.6), (0.31, 0.68)], metal)
        gem(0.29, color, (0, 0, 0.72))
        for i in range(4):
            a = TAU * i / 4 + 0.4
            c, s = math.cos(a), math.sin(a)
            tube([(0.24 * c, 0.24 * s, 0.55), (0.3 * c, 0.3 * s, 0.74), (0.23 * c, 0.23 * s, 0.85)], 0.032, metal, 10)
    else:  # 보석 없이 도장을 새긴 반지
        lathe([(0.16, 0.36), (0.3, 0.46), (0.33, 0.54), (0.29, 0.6), (0.24, 0.57), (0.02, 0.57)], metal)
        prism([(0, 0.13), (0.1, 0), (0, -0.13), (-0.1, 0)], 0.05, "dark", 0.012).matrix_world = Matrix.Translation((0, 0, 0.59)) @ Matrix.Rotation(rad(90), 4, "X")
    pose(24, 14, 34)


def ring_pearl():
    torus(0.62, 0.09, "silver", (0, 0, -0.18), (rad(90), 0, 0))
    lathe([(0.12, 0.38), (0.22, 0.44), (0.28, 0.54), (0.27, 0.6)], "silver")
    ball(0.28, mat("pearl", (0.86, 0.8, 0.76), 0, 0.16, coat=1, noise=0.12, scale=2), (0, 0, 0.72))
    pose(24, 14, 34)


def amulet(color, metal="gold"):
    n = 34
    for i in range(n):
        a = rad(-62 + 304 * i / (n - 1))
        o = torus(0.062, 0.02, metal, (0.72 * math.cos(a), 0.1 * math.sin(a * 2), 0.42 + 0.72 * math.sin(a)))
        o.rotation_euler = (rad(90 if i % 2 else 20), -a, 0)
    lathe([(0.02, -0.12), (0.4, -0.1), (0.44, 0), (0.4, 0.1), (0.02, 0.12)], metal).matrix_world = Matrix.Translation((0, -0.05, -0.62)) @ Matrix.Rotation(rad(90), 4, "X")
    torus(0.4, 0.05, "bronze" if metal == "gold" else "dark", (0, -0.1, -0.62), (rad(90), 0, 0))
    if color == "pearl":
        ball(0.24, mat("pearl", (0.86, 0.8, 0.76), 0, 0.16, coat=1, noise=0.12, scale=2), (0, -0.14, -0.62), (1, 0.7, 1))
    else:
        gem(0.27, color, (0, -0.12, -0.62), (rad(90), 0, 0))
    for i in range(8):
        a = TAU * i / 8
        ball(0.045, metal, (0.4 * math.cos(a), -0.15, -0.62 + 0.4 * math.sin(a)), sub=2)
    torus(0.07, 0.025, metal, (0, -0.05, -0.18), (rad(90), 0, 0))
    pose(6, 0, 12)


def belt(kind):
    strap, stud, buckle = {"leather": ("leather", "bronze", "bronze"), "heavy": ("wrap", "steel", "steel"), "cloth": ("sash", "gold", "gold")}[kind]
    rings, h = [], 0.21
    for i in range(90):
        t = i / 89
        a, rr = rad(-96 + 372 * t), 0.92 + 0.07 * t
        x, y = rr * math.cos(a), rr * 0.8 * math.sin(a)
        n = Vector((math.cos(a), math.sin(a) * 0.8, 0)).normalized() * 0.035
        rings.append([(x - n.x, y - n.y, -h), (x + n.x, y + n.y, -h), (x + n.x, y + n.y, h), (x - n.x, y - n.y, h)])
    bevel(loft(rings, strap), 0.02)
    if kind == "heavy":
        prof = [(1.0, 0.8, -0.3), (1.0, 0.8, 0.3)]
        for i in range(9):
            a = -52 - 31.5 * i
            shell(prof, -0.25, 0.25, (a - 13, a + 13), 0.05, "iron", cols=8, rows=3, p=2.0, off=0.01)
            x, y = on_ell(1.07, 0.87, rad(a))
            ball(0.05, stud, (x, y, 0), sub=3)
    else:
        for i in range(14):
            a = rad(-60 - 280 * i / 13)
            ball(0.05, stud, (1.0 * math.cos(a), 0.8 * math.sin(a), 0), (0.8, 0.8, 1), sub=3)
    if kind == "cloth":
        for z in (-0.17, 0.17):
            tube([(1.005 * math.cos(rad(a)), 0.805 * math.sin(rad(a)), z) for a in range(-88, -352, -6)], 0.022, "gold", 8)
        torus(0.24, 0.055, buckle, (0, -0.84, 0), (rad(90), 0, 0))
        ball(0.17, "gold", (0, -0.82, 0), (1, 0.4, 1))
    else:
        pts = [(-0.27, -0.29), (0.27, -0.29), (0.27, 0.29), (-0.27, 0.29)]
        prism(pts, 0.1, buckle, 0.04, y=-0.86)
        prism([(x * 0.62, z * 0.58) for x, z in pts], 0.12, "wrap", 0.02, y=-0.87)
    gem(0.13, {"leather": (0.9, 0.5, 0.08), "heavy": (0.6, 0.05, 0.03), "cloth": (0.1, 0.35, 0.8)}[kind], (0, -0.93, 0), (rad(90), 0, 0))
    pose(26, 0, 18)


def jewel(color):
    m = mat("jewel", color, 0, 0.07, emit=color, strength=0.16, coat=1, noise=0.25, scale=2.2)
    o = lathe([(0.02, -1.0), (0.45, -0.66), (0.8, -0.2), (0.86, 0.08), (0.68, 0.42), (0.42, 0.62), (0.02, 0.62)], m, 9, False)
    bevel(o, 0.025, 2, 10)
    shell([(0.86, 0.86, -0.1), (0.86, 0.86, 0.12)], -0.06, 0.08, (0, 359.9), 0.05, "dark", cols=60, rows=3, p=2.0, off=0.005)
    for i in range(3):
        a = TAU * i / 3 - 0.9
        c, s = math.cos(a), math.sin(a)
        tube([(0.92 * c, 0.92 * s, 0.05), (0.8 * c, 0.8 * s, 0.4), (0.52 * c, 0.52 * s, 0.66)], [0.075, 0.06, 0.02], "dark", 12)
        tube([(0.92 * c, 0.92 * s, 0.0), (0.72 * c, 0.72 * s, -0.42), (0.3 * c, 0.3 * s, -0.86)], [0.075, 0.055, 0.015], "dark", 12)
    pose(24, 8, 14)


def charm(color, shape="drop", metal="bronze", glow=0.1):
    """끈에 꿴 깎은 돌. 종류마다 색과 모양을 함께 다르게 한다."""
    tube([(-0.02, 0, 0.55), (-0.32, 0, 0.85), (-0.2, 0, 1.12), (0.06, 0, 1.14), (0.3, 0, 0.92), (0.06, 0, 0.55)], 0.045, "wrap", 10)
    lathe([(0.1, 0.42), (0.19, 0.46), (0.2, 0.56), (0.12, 0.62)], metal)
    prof, sides = {
        "drop": ([(0.02, -1.05), (0.3, -0.72), (0.52, -0.25), (0.46, 0.12), (0.22, 0.46), (0.02, 0.5)], 7),
        "round": ([(0.02, -0.8), (0.4, -0.66), (0.62, -0.28), (0.6, 0.06), (0.36, 0.38), (0.02, 0.5)], 10),
        "slab": ([(0.02, -0.92), (0.44, -0.86), (0.54, -0.6), (0.54, 0.12), (0.4, 0.4), (0.02, 0.48)], 4),
    }[shape]
    o = lathe(prof, mat("stone", color, 0, 0.16, emit=color, strength=glow, coat=1, noise=0.5, scale=3), sides, False)
    o.scale.y = 0.6
    if shape == "slab":
        o.rotation_euler.z = rad(45)
        o.scale = (1.15, 1.15, 1)
    bevel(o, 0.03, 2, 10)
    for s in (-1, 1):
        tube([(s * 0.14, -0.1, 0.44), (s * 0.42, -0.2, 0.1), (s * 0.46, -0.18, -0.3)], [0.055, 0.04, 0.014], metal, 10)
    pose(3, 10, 14)


def token(wax):
    """봉인된 꾸러미. 밀랍 색이 등급이다."""
    loft([ell(rx, ry, z, p=3.2) for rx, ry, z in ((0.55, 0.4, -0.78), (0.78, 0.55, -0.6), (0.82, 0.58, -0.1), (0.74, 0.5, 0.25), (0.42, 0.3, 0.5), (0.24, 0.2, 0.6), (0.34, 0.27, 0.8), (0.42, 0.34, 0.92))], "cloth")
    torus(0.25, 0.05, "wrap", (0, 0, 0.58), (0, 0, 0), 1.1)
    loft([[(0.07 * math.cos(TAU * k / 10), -ry - 0.005 + 0.03 * math.sin(TAU * k / 10), z) for k in range(10)]
          for ry, z in ((0.4, -0.78), (0.555, -0.6), (0.585, -0.1), (0.51, 0.25), (0.3, 0.5))], "wrap")
    w = mat("wax", wax, 0, 0.3, emit=wax, strength=0.05, coat=0.6, noise=0.2, scale=4)
    pts = []
    for i in range(28):
        a = TAU * i / 28
        r = 0.36 + 0.03 * math.sin(a * 5 + 1) + 0.018 * math.sin(a * 9)
        pts.append((r * math.cos(a), -0.12 + r * math.sin(a)))
    prism(pts, 0.12, w, 0.04, y=-0.63)
    torus(0.23, 0.032, w, (0, -0.7, -0.12), (rad(90), 0, 0))
    prism([(0, 0.05), (0.085, -0.12), (0, -0.29), (-0.085, -0.12)], 0.05, w, 0.012, y=-0.71)
    pose(8, 0, 20)


RED, BLUE, YELLOW, GREEN, PURPLE = (0.8, 0.05, 0.04), (0.05, 0.22, 0.9), (0.95, 0.6, 0.06), (0.05, 0.6, 0.14), (0.5, 0.06, 0.7)

ITEMS = {
    "sword": sword, "dagger": dagger, "axe": axe, "mace": mace, "battleaxe": battleaxe, "warhammer": warhammer,
    "greatsword": lambda: sword(1.75, 0.15, 0.52, -1.3, 12, 40), "bow": bow, "crossbow": crossbow, "staff": staff,
    "shield_heavy": shield_heavy, "shield_light": shield_light,
    "helm_heavy": helm_heavy, "helm_light": helm_light, "helm_cloth": helm_cloth,
    "body_heavy": body_heavy, "body_light": body_light, "body_cloth": body_cloth,
    **{f"gloves_{k}": lambda k=k: gloves(k) for k in ("heavy", "light", "cloth")},
    **{f"boots_{k}": lambda k=k: boots(k) for k in ("heavy", "light", "cloth")},
    "ring_red": lambda: ring("gold", RED), "ring_blue": lambda: ring("silver", BLUE), "ring_yellow": lambda: ring("gold", YELLOW),
    "ring_green": lambda: ring("gold", GREEN), "ring_purple": lambda: ring("silver", PURPLE), "ring_pearl": ring_pearl,
    "ring_gold": ring, "ring_iron": lambda: ring("iron"),
    "amulet_red": lambda: amulet(RED), "amulet_yellow": lambda: amulet(YELLOW), "amulet_blue": lambda: amulet(BLUE, "silver"),
    "amulet_green": lambda: amulet(GREEN), "amulet_pearl": lambda: amulet("pearl", "silver"),
    "belt_leather": lambda: belt("leather"), "belt_heavy": lambda: belt("heavy"), "belt_cloth": lambda: belt("cloth"),
    "jewel_ruby": lambda: jewel((0.7, 0.02, 0.03)), "jewel_emerald": lambda: jewel((0.03, 0.42, 0.1)), "jewel_sapphire": lambda: jewel((0.03, 0.13, 0.75)),
    "charm_thawing": lambda: charm((0.12, 0.45, 0.75)), "charm_staunching": lambda: charm((0.28, 0.015, 0.02), "round", "iron"),
    "charm_antidote": lambda: charm((0.14, 0.4, 0.04)), "charm_dousing": lambda: charm((0.03, 0.26, 0.3), "round"),
    "charm_grounding": lambda: charm((0.3, 0.17, 0.06), "slab"), "charm_stone": lambda: charm((0.2, 0.19, 0.18), "round", "iron", 0.02),
    "charm_silver": lambda: charm((0.62, 0.66, 0.72), "drop", "silver", 0.05), "charm_ruby": lambda: charm((0.7, 0.03, 0.02), "slab"),
    "charm_sapphire": lambda: charm((0.03, 0.12, 0.7), "slab", "silver"), "charm_topaz": lambda: charm((0.85, 0.62, 0.05), "slab"),
    "charm_amethyst": lambda: charm((0.36, 0.05, 0.55), "slab", "silver"), "charm_golden": lambda: charm((0.85, 0.42, 0.04), "round", "gold"),
    "token_magic": lambda: token((0.05, 0.16, 0.7)), "token_rare": lambda: token((0.75, 0.45, 0.03)), "token_unique": lambda: token((0.7, 0.16, 0.02)),
}


# ---- 촬영 ----
def light(loc, energy, size, color):
    d = bpy.data.lights.new("l", "AREA")
    d.energy, d.color, d.size = energy, color, size
    o = bpy.data.objects.new("l", d)
    bpy.context.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = (-Vector(loc)).to_track_quat("-Z", "Y").to_euler()


def stage():
    sc = bpy.context.scene
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    bpy.context.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = 1
    cam.location = (0, -8, 1.2)
    cam.rotation_euler = (-cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.camera = cam
    sc.render.resolution_x = sc.render.resolution_y = SIZE
    # 그림이 정사각형에 꽉 차도록 모형의 겉넓이를 카메라에서 잰다.
    bpy.context.view_layer.update()
    deps = bpy.context.evaluated_depsgraph_get()
    xs, ys = [], []
    for o in sc.objects:
        if o.type != "MESH":
            continue
        ev = o.evaluated_get(deps)
        for v in ev.to_mesh().vertices:
            p = world_to_camera_view(sc, cam, ev.matrix_world @ v.co)
            xs.append(p.x)
            ys.append(p.y)
        ev.to_mesh_clear()
    right, up = (cam.matrix_world.to_3x3() @ Vector(a) for a in ((1, 0, 0), (0, 1, 0)))
    cam.location += right * ((min(xs) + max(xs)) / 2 - 0.5) + up * ((min(ys) + max(ys)) / 2 - 0.5)
    cam.data.ortho_scale = max(max(xs) - min(xs), max(ys) - min(ys)) / (1 - 2 * MARGIN)
    for loc, energy, size, color in (((-3.2, -4.2, 4.2), 520, 2.2, (1, 0.93, 0.82)), ((4.2, -1.5, 1.2), 200, 2.5, (0.62, 0.75, 1)),
                                     ((2.2, 3.5, 3.5), 520, 1.6, (1, 0.8, 0.55)), ((-3.5, 2.5, 0.2), 180, 2.0, (0.6, 0.72, 1))):
        light(loc, energy, size, color)
    w = sc.world = bpy.data.worlds.new("w")
    w.use_nodes = True
    w.node_tree.nodes["Background"].inputs[0].default_value = (0.2, 0.19, 0.2, 1)
    w.node_tree.nodes["Background"].inputs[1].default_value = 0.55
    sc.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "CUDA"):
        try:
            prefs.compute_device_type = kind
        except TypeError:
            continue
        prefs.get_devices()
        for d in prefs.devices:
            d.use = d.type == kind
        if any(d.use for d in prefs.devices):
            sc.cycles.device = "GPU"
            break
    sc.cycles.samples = 96
    sc.cycles.use_denoising = True
    sc.render.film_transparent = True
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGBA"
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    sc.view_settings.exposure = -0.2


def main(argv):
    out = os.path.abspath(argv[0])
    names = argv[1].split(",") if len(argv) > 1 and argv[1] else list(ITEMS)
    for name in names:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        materials()
        ITEMS[name]()
        stage()
        bpy.context.scene.render.filepath = os.path.join(out, name + ".png")
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    try:
        main(sys.argv[sys.argv.index("--") + 1:])
    except Exception:
        import traceback
        traceback.print_exc()
        sys.exit(1)  # Blender는 스크립트가 실패해도 0으로 끝난다.
