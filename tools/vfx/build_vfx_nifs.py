"""Generate 100% original high-detail procedural Skyrim SE (20.2.0.7 / user 12 / stream 100) VFX NIFs.

Outputs under data/vfx/:
  - ball_lightning.nif : compact swirling plasma core + 3 branched lightning shells + filament corona + spark motes
  - spark_proj.nif     : sleek branched lightning ribbons + razor filaments + crackling sparks for ground Spark
  - ice_nova.nif       : ground frost shockwave + 2-tier 30 crystal shards + swirling ice wisps + flying ice sparks
  - fire_burst.nif     : ground fire shockwave + billowing dome + 16 flamewave plumes + light rays + 48 hot embers
  - shock_burst.nif    : 14 branched 3D lightning arcs + shockwave ring + filament halo + 36 sparks + light rays
  - slam_burst.nif     : ground cracks + low shockwave ring + dust wall + grit + impact flash (P4b-4 aftershock)
  - arc_bolt.nif       : oriented multi-branch chain-lightning bolt (+Y 0..200u) with fine sub-branches & filaments
  - frost_dart.nif     : sharp 6-sided crystal ice lance + speed rays + frost wisp trail + trailing ice sparkles
  - arrow_rain.nif     : descending gold arrow and sparks at a single rain impact point
  - hailstorm.nif      : descending blue-white ice shard, frost pulse and scattering fragments

All geometry and animation keyframes are procedurally generated from scratch and
reference only vanilla Skyrim effect DDS paths (Skyrim - Textures5.bsa).
"""
from __future__ import annotations

import argparse
import math
import struct
from pathlib import Path
from typing import Sequence

NIF_HEADER_STRING = b"Gamebryo File Format, Version 20.2.0.7\n"
NIF_VERSION = 0x14020007
USER_VERSION = 12
BS_VERSION = 100

# BSVertexDesc matching Skyrim SE BSTriShape (32 bytes/vertex):
#   pos(12) + bitanX(4) + uv_half2(4) + normal_u8x4(4) + tangent_u8x4(4) + rgba_u8x4(4)
VERTEX_DESC_SE = 0x0003B00007650408

# BSEffectShaderProperty flags
SLSF1_ZBUFFER_TEST = 1 << 31
SLSF1_SOFT_EFFECT = 1 << 30
SLSF1_GREYSCALE_TO_PALETTE = 1 << 4
SLSF1_USE_FALLOFF = 1 << 6

SLSF2_DOUBLE_SIDED = 1 << 4
SLSF2_VERTEX_COLORS = 1 << 5

# NiAlphaProperty: EnableBlend(1) | SrcAlpha(6<<1) | One(0<<5) | TestOff(0) | bit12(0x1000) -> additive
ALPHA_FLAGS_ADDITIVE = 0x100D

# NiTimeController flags (RE::NiTimeController::Flag):
#   - Looping projectile meshes: AppTime(0) | Loop(0) | Active(0x08) | ComputeScaledTime(0x40) = 0x0048
#   - One-shot Explosion meshes: AppInit(0x01) | Clamp(0x04) | ComputeScaledTime(0x40) = 0x0045
CTRL_ACTIVE_LOOP = 0x0048
CTRL_APPINIT_CLAMP = 0x0045

# BSEffectShaderPropertyFloatController controlled variable indices
SHADER_VAR_EMISSIVE_MULT = 0
SHADER_VAR_U_OFFSET = 6
SHADER_VAR_V_OFFSET = 8
SHADER_VAR_ALPHA_MULT = 5


def pack_half(val: float) -> int:
    return struct.unpack("<H", struct.pack("<e", float(val)))[0]


def pack_u8_norm(val: float) -> int:
    return max(0, min(255, int(round((val * 0.5 + 0.5) * 255.0))))


def pack_sized_string(text: str) -> bytes:
    raw = text.encode("ascii")
    return struct.pack("<I", len(raw)) + raw


def pack_short_string(text: str) -> bytes:
    raw = text.encode("ascii")
    return struct.pack("<B", len(raw)) + raw


def normalize3(v: tuple[float, float, float]) -> tuple[float, float, float]:
    l = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if l < 1e-8:
        return (0.0, 0.0, 1.0)
    return (v[0] / l, v[1] / l, v[2] / l)


def cross3(a: tuple[float, float, float], b: tuple[float, float, float]) -> tuple[float, float, float]:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def rot_matrix_xyz(rx: float, ry: float, rz: float) -> tuple[float, ...]:
    cx, sx = math.cos(rx), math.sin(rx)
    cy, sy = math.cos(ry), math.sin(ry)
    cz, sz = math.cos(rz), math.sin(rz)
    return (
        cy * cz, cz * sx * sy - cx * sz, cx * cz * sy + sx * sz,
        cy * sz, cx * cz + sx * sy * sz, cx * sy * sz - cz * sx,
        -sy, cy * sx, cx * cy,
    )


IDENTITY_MAT = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)


class NifBuilder:
    def __init__(self) -> None:
        self._strings: list[str] = []
        self._string_map: dict[str, int] = {}
        self._blocks: list[tuple[str, bytes]] = []

    def intern(self, text: str) -> int:
        idx = self._string_map.get(text)
        if idx is None:
            idx = len(self._strings)
            self._strings.append(text)
            self._string_map[text] = idx
        return idx

    def reserve(self, block_type: str) -> int:
        idx = len(self._blocks)
        self._blocks.append((block_type, b""))
        return idx

    def set_block(self, idx: int, block_type: str, payload: bytes) -> None:
        self._blocks[idx] = (block_type, payload)

    def add_block(self, block_type: str, payload: bytes) -> int:
        idx = len(self._blocks)
        self._blocks.append((block_type, payload))
        return idx

    def pack_node(
        self,
        name: str,
        *,
        extra_data: Sequence[int] = (),
        controller: int = -1,
        flags: int = 0x0008000E,
        translation: tuple[float, float, float] = (0.0, 0.0, 0.0),
        rotation: tuple[float, ...] = IDENTITY_MAT,
        scale: float = 1.0,
        children: Sequence[int] = (),
    ) -> bytes:
        parts = [
            struct.pack("<i", self.intern(name)),
            struct.pack("<I", len(extra_data)),
            *(struct.pack("<i", e) for e in extra_data),
            struct.pack("<i", controller),
            struct.pack("<I", flags),
            struct.pack("<3f", *translation),
            struct.pack("<9f", *rotation),
            struct.pack("<f", scale),
            struct.pack("<i", -1),  # collision object
            struct.pack("<I", len(children)),
            *(struct.pack("<i", c) for c in children),
            struct.pack("<I", 0),   # num effects
        ]
        return b"".join(parts)

    def add_bsx_flags(self, flags: int = 0x00000011) -> int:
        payload = struct.pack("<iI", self.intern("BSX"), flags)
        return self.add_block("BSXFlags", payload)

    def add_text_keys(self, name: str, keys: Sequence[tuple[float, str]]) -> int:
        parts = [struct.pack("<iI", self.intern(name), len(keys))]
        for t, label in keys:
            parts.append(struct.pack("<fi", float(t), self.intern(label)))
        return self.add_block("NiTextKeyExtraData", b"".join(parts))

    def add_alpha_property(self, flags: int = ALPHA_FLAGS_ADDITIVE, threshold: int = 128) -> int:
        payload = struct.pack("<iIiHB", -1, 0, -1, flags, threshold)
        return self.add_block("NiAlphaProperty", payload)

    def pack_effect_shader(
        self,
        *,
        source_texture: str,
        greyscale_texture: str,
        base_color: tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0),
        base_color_scale: float = 3.0,
        uv_offset: tuple[float, float] = (0.0, 0.0),
        uv_scale: tuple[float, float] = (1.0, 1.0),
        slsf1: int = SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE,
        slsf2: int = SLSF2_DOUBLE_SIDED | SLSF2_VERTEX_COLORS,
        controller: int = -1,
        soft_falloff_depth: float = 1.0,
    ) -> bytes:
        return b"".join([
            struct.pack("<iIi", -1, 0, controller),
            struct.pack("<II", slsf1, slsf2),
            struct.pack("<2f", *uv_offset),
            struct.pack("<2f", *uv_scale),
            pack_sized_string(source_texture),
            struct.pack("<4B", 3, 0, 0, 0),  # WrapS_WrapT, lightingInfluence=0, envMapMinLOD=0, unk=0
            struct.pack("<4f", 1.0, 0.0, 1.0, 0.0),
            struct.pack("<4f", *base_color),
            struct.pack("<ff", base_color_scale, soft_falloff_depth),
            pack_sized_string(greyscale_texture),
        ])

    def add_effect_shader(self, **kwargs) -> int:
        return self.add_block("BSEffectShaderProperty", self.pack_effect_shader(**kwargs))

    def add_trishape(
        self,
        name: str,
        vertices: Sequence[tuple[tuple[float, float, float], tuple[float, float], tuple[int, int, int, int]]],
        triangles: Sequence[tuple[int, int, int]],
        *,
        shader_idx: int,
        alpha_idx: int,
        controller: int = -1,
        translation: tuple[float, float, float] = (0.0, 0.0, 0.0),
        rotation: tuple[float, ...] = IDENTITY_MAT,
        scale: float = 1.0,
    ) -> int:
        xs = [v[0][0] for v in vertices]
        ys = [v[0][1] for v in vertices]
        zs = [v[0][2] for v in vertices]
        cx = 0.5 * (min(xs) + max(xs))
        cy = 0.5 * (min(ys) + max(ys))
        cz = 0.5 * (min(zs) + max(zs))
        rad = max(
            math.sqrt((v[0][0] - cx) ** 2 + (v[0][1] - cy) ** 2 + (v[0][2] - cz) ** 2)
            for v in vertices
        )
        rad = max(rad, 1.0)

        normals = [[0.0, 0.0, 0.0] for _ in vertices]
        for i0, i1, i2 in triangles:
            p0, p1, p2 = vertices[i0][0], vertices[i1][0], vertices[i2][0]
            e1 = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
            e2 = (p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2])
            n = cross3(e1, e2)
            for idx in (i0, i1, i2):
                normals[idx][0] += n[0]
                normals[idx][1] += n[1]
                normals[idx][2] += n[2]

        vbuf = bytearray()
        for idx, (pos, uv, rgba) in enumerate(vertices):
            nx, ny, nz = normalize3(tuple(normals[idx]))
            up = (0.0, 0.0, 1.0) if abs(nz) < 0.9 else (1.0, 0.0, 0.0)
            tx, ty, tz = normalize3(cross3(up, (nx, ny, nz)))
            bx, by, bz = cross3((nx, ny, nz), (tx, ty, tz))
            vbuf.extend(struct.pack("<4f", pos[0], pos[1], pos[2], bx))
            vbuf.extend(struct.pack("<2H", pack_half(uv[0]), pack_half(uv[1])))
            vbuf.extend(struct.pack("<4B", pack_u8_norm(nx), pack_u8_norm(ny), pack_u8_norm(nz), pack_u8_norm(by)))
            vbuf.extend(struct.pack("<4B", pack_u8_norm(tx), pack_u8_norm(ty), pack_u8_norm(tz), pack_u8_norm(bz)))
            vbuf.extend(struct.pack("<4B", rgba[0], rgba[1], rgba[2], rgba[3]))

        tbuf = bytearray()
        for i0, i1, i2 in triangles:
            tbuf.extend(struct.pack("<3H", i0, i1, i2))

        data_size = len(vbuf) + len(tbuf)
        header = b"".join([
            struct.pack("<iIi", self.intern(name), 0, controller),
            struct.pack("<I", 0x0008000E),
            struct.pack("<3f", *translation),
            struct.pack("<9f", *rotation),
            struct.pack("<f", scale),
            struct.pack("<i", -1),  # collision
            struct.pack("<4f", cx, cy, cz, rad),
            struct.pack("<iii", -1, shader_idx, alpha_idx),
            struct.pack("<Q", VERTEX_DESC_SE),
            struct.pack("<HHI", len(triangles), len(vertices), data_size),
        ])
        return self.add_block("BSTriShape", header + bytes(vbuf) + bytes(tbuf) + struct.pack("<I", 0))

    def add_xyz_rotation_controller(
        self,
        *,
        target_idx: int,
        duration: float,
        axis_angles: tuple[tuple[float, float], tuple[float, float], tuple[float, float]],
        loop: bool = True,
        scale_keys: Sequence[tuple[float, float]] = (),
    ) -> int:
        rot_parts = [struct.pack("<II", 1, 4)]
        for start_rad, end_rad in axis_angles:
            if abs(end_rad - start_rad) < 1e-6:
                rot_parts.append(struct.pack("<I", 0))
            else:
                rot_parts.append(struct.pack("<II", 2, 1))
                rot_parts.append(struct.pack("<ff", 0.0, start_rad))
                rot_parts.append(struct.pack("<ff", duration, end_rad))
        rot_parts.append(struct.pack("<I", 0))  # 0 translation keys
        if scale_keys:
            rot_parts.append(struct.pack("<II", len(scale_keys), 1))
            for t, s in scale_keys:
                rot_parts.append(struct.pack("<ff", t, s))
        else:
            rot_parts.append(struct.pack("<I", 0))

        data_idx = self.add_block("NiTransformData", b"".join(rot_parts))
        sentinel = struct.pack("<8I", *([0xFF7FFFFF] * 8))
        interp_idx = self.add_block("NiTransformInterpolator", sentinel + struct.pack("<i", data_idx))
        flags = CTRL_ACTIVE_LOOP if loop else CTRL_APPINIT_CLAMP
        ctrl_payload = struct.pack("<iHffffii", -1, flags, 1.0, 0.0, 0.0, duration, target_idx, interp_idx)
        return self.add_block("NiTransformController", ctrl_payload)

    def add_scale_only_controller(
        self,
        *,
        target_idx: int,
        duration: float,
        scale_keys: Sequence[tuple[float, float]],
        loop: bool = False,
    ) -> int:
        parts = [
            struct.pack("<I", 0),
            struct.pack("<I", 0),
            struct.pack("<II", len(scale_keys), 1),
        ]
        for t, s in scale_keys:
            parts.append(struct.pack("<ff", t, s))
        data_idx = self.add_block("NiTransformData", b"".join(parts))
        sentinel = struct.pack("<8I", *([0xFF7FFFFF] * 8))
        interp_idx = self.add_block("NiTransformInterpolator", sentinel + struct.pack("<i", data_idx))
        flags = CTRL_ACTIVE_LOOP if loop else CTRL_APPINIT_CLAMP
        ctrl_payload = struct.pack("<iHffffii", -1, flags, 1.0, 0.0, 0.0, duration, target_idx, interp_idx)
        return self.add_block("NiTransformController", ctrl_payload)

    def add_shader_float_controller(
        self,
        *,
        target_shader_idx: int,
        variable: int,
        duration: float,
        keys: Sequence[tuple[float, float]],
        loop: bool = False,
        next_controller: int = -1,
    ) -> int:
        parts = [struct.pack("<II", len(keys), 1)]
        for t, v in keys:
            parts.append(struct.pack("<ff", t, v))
        data_idx = self.add_block("NiFloatData", b"".join(parts))
        interp_idx = self.add_block("NiFloatInterpolator", struct.pack("<Ii", 0xFF7FFFFF, data_idx))
        flags = CTRL_ACTIVE_LOOP if loop else CTRL_APPINIT_CLAMP
        ctrl_payload = struct.pack(
            "<iHffffiiI",
            next_controller, flags, 1.0, 0.0, 0.0, duration, target_shader_idx, interp_idx, variable
        )
        return self.add_block("BSEffectShaderPropertyFloatController", ctrl_payload)

    def add_one_shot_transform(
        self,
        *,
        target_idx: int,
        duration: float,
        position_keys: Sequence[tuple[float, tuple[float, float, float]]] = (),
        scale_keys: Sequence[tuple[float, float]] = (),
    ) -> int:
        parts = [struct.pack("<II", 0, len(position_keys))]  # No animated rotation.
        if position_keys:
            parts.append(struct.pack("<I", 1))  # Linear keys.
            parts.extend(struct.pack("<f3f", time, *position) for time, position in position_keys)
        parts.append(struct.pack("<I", len(scale_keys)))
        if scale_keys:
            parts.append(struct.pack("<I", 1))
            parts.extend(struct.pack("<ff", time, scale) for time, scale in scale_keys)
        data = self.add_block("NiTransformData", b"".join(parts))
        interp = self.add_block("NiTransformInterpolator", struct.pack("<8Ii", *([0xFF7FFFFF] * 8), data))
        return self.add_block(
            "NiTransformController",
            struct.pack("<iHffffii", -1, CTRL_APPINIT_CLAMP, 1.0, 0.0, 0.0, duration, target_idx, interp),
        )

    def build(self) -> bytes:
        block_types: list[str] = []
        type_map: dict[str, int] = {}
        type_indices: list[int] = []
        block_sizes: list[int] = []
        for bt, payload in self._blocks:
            ti = type_map.get(bt)
            if ti is None:
                ti = len(block_types)
                block_types.append(bt)
                type_map[bt] = ti
            type_indices.append(ti)
            block_sizes.append(len(payload))

        max_str_len = max((len(s) for s in self._strings), default=0)
        out = bytearray()
        out.extend(NIF_HEADER_STRING)
        out.extend(struct.pack("<IBIII", NIF_VERSION, 1, USER_VERSION, len(self._blocks), BS_VERSION))
        out.extend(pack_short_string("SkyrimPoE"))
        out.extend(pack_short_string("Procedural VFX"))
        out.extend(pack_short_string(""))
        out.extend(struct.pack("<H", len(block_types)))
        for bt in block_types:
            out.extend(pack_sized_string(bt))
        out.extend(struct.pack(f"<{len(type_indices)}H", *type_indices))
        out.extend(struct.pack(f"<{len(block_sizes)}I", *block_sizes))
        out.extend(struct.pack("<II", len(self._strings), max_str_len))
        for s in self._strings:
            out.extend(pack_sized_string(s))
        out.extend(struct.pack("<I", 0))
        for _, payload in self._blocks:
            out.extend(payload)
        out.extend(struct.pack("<Ii", 1, 0))
        return bytes(out)


# ---------------------------------------------------------------------------
# Procedural geometry primitives (high detail)
# ---------------------------------------------------------------------------

def make_uv_sphere(
    radius: float,
    stacks: int = 12,
    slices: int = 18,
    color: tuple[int, int, int, int] = (255, 255, 255, 255),
    uv_scale: tuple[float, float] = (1.0, 1.0),
    perturbed: float = 0.0,
):
    verts = []
    tris = []
    for st in range(stacks + 1):
        v = st / stacks
        phi = v * math.pi
        sp, cp = math.sin(phi), math.cos(phi)
        for sl in range(slices + 1):
            u = sl / slices
            theta = u * 2.0 * math.pi
            r = radius
            if perturbed > 0.0:
                r += perturbed * (
                    0.65 * math.sin(theta * 5.0 + phi * 3.0)
                    + 0.35 * math.cos(theta * 8.0 - phi * 4.0)
                ) * sp
            x = r * sp * math.cos(theta)
            y = r * sp * math.sin(theta)
            z = r * cp
            verts.append(((x, y, z), (u * uv_scale[0], v * uv_scale[1]), color))
    stride = slices + 1
    for st in range(stacks):
        for sl in range(slices):
            a = st * stride + sl
            b = a + 1
            c = a + stride
            d = c + 1
            tris.append((a, c, b))
            tris.append((b, c, d))
    return verts, tris


def make_jagged_ring(
    radius: float,
    width: float,
    segments: int = 40,
    jagged_amp: float = 3.5,
    seed: int = 1,
    uv_repeats: float = 3.0,
    u_range: tuple[float, float] = (0.02, 0.48),
    color: tuple[int, int, int, int] = (210, 238, 255, 255),
):
    """Jagged electric band around XY plane (V runs along circumference, U across bolt slice)."""
    verts = []
    tris = []
    half_w = width * 0.5
    u0, u1 = u_range
    um = 0.5 * (u0 + u1)
    for i in range(segments + 1):
        t = i / segments
        ang = t * 2.0 * math.pi
        j_r = jagged_amp * (0.65 * math.sin(ang * 7.0 + seed * 1.7) + 0.35 * math.cos(ang * 13.0 + seed))
        j_z = (jagged_amp * 0.80) * math.sin(ang * 11.0 + seed * 2.3)
        r_mid = radius + j_r
        ca, sa = math.cos(ang), math.sin(ang)
        v_coord = t * uv_repeats
        edge_col = (color[0], color[1], color[2], 35)
        verts.append(((r_mid * ca, r_mid * sa, j_z - half_w), (u0, v_coord), edge_col))
        verts.append(((r_mid * ca, r_mid * sa, j_z), (um, v_coord), color))
        verts.append(((r_mid * ca, r_mid * sa, j_z + half_w), (u1, v_coord), edge_col))
    for i in range(segments):
        b0 = i * 3
        b1 = (i + 1) * 3
        tris.append((b0, b1, b0 + 1))
        tris.append((b0 + 1, b1, b1 + 1))
        tris.append((b0 + 1, b1 + 1, b0 + 2))
        tris.append((b0 + 2, b1 + 1, b1 + 2))
    return verts, tris


def make_zigzag_bolt_ribbon(
    length: float,
    width: float,
    segments: int = 10,
    jagged_amp: float = 5.5,
    roll_rad: float = 0.0,
    phase: float = 0.0,
    y_start: float | None = None,
    uv_repeats: float = 1.6,
    u_range: tuple[float, float] = (0.02, 0.48),
    v_range: tuple[float, float] | None = None,
    color: tuple[int, int, int, int] = (225, 245, 255, 255),
):
    """Organic crooked lightning ribbon along +Y (supports sub-slice U/V for fxlightningbolt01 & shockarcs01)."""
    verts = []
    tris = []
    cr, sr = math.cos(roll_rad), math.sin(roll_rad)
    half_w = width * 0.5
    y0 = -0.5 * length if y_start is None else y_start
    u0, u1 = u_range
    um = 0.5 * (u0 + u1)
    for i in range(segments + 1):
        t = i / segments
        y = y0 + t * length
        env = math.sin(t * math.pi)
        kx = 0.62 * math.sin(i * 1.65 + phase) + 0.45 * math.cos(i * 2.85 + phase * 1.7)
        kz = 0.58 * math.cos(i * 1.95 + phase * 1.3) + 0.42 * math.sin(i * 3.25 + phase * 0.6)
        jx = jagged_amp * env * kx
        jz = jagged_amp * 0.72 * env * kz
        alpha = max(30, min(255, int(round(255.0 * (0.30 + 0.70 * env)))))
        c_mid = (color[0], color[1], color[2], alpha)
        c_edge = (color[0], color[1], color[2], max(12, alpha // 5))
        ox, oz = half_w * cr, half_w * sr
        v_coord = (v_range[0] + t * (v_range[1] - v_range[0])) if v_range else (t * uv_repeats)
        verts.append(((jx - ox, y, jz - oz), (u0, v_coord), c_edge))
        verts.append(((jx, y, jz), (um, v_coord), c_mid))
        verts.append(((jx + ox, y, jz + oz), (u1, v_coord), c_edge))
    for i in range(segments):
        b0 = i * 3
        b1 = (i + 1) * 3
        tris.append((b0, b1, b0 + 1))
        tris.append((b0 + 1, b1, b1 + 1))
        tris.append((b0 + 1, b1 + 1, b0 + 2))
        tris.append((b0 + 2, b1 + 1, b1 + 2))
    return verts, tris


def make_expanding_ring(
    inner_r: float,
    outer_r: float,
    segments: int = 56,
    z_height: float = 26.0,
    jagged_outer: float = 34.0,
    uv_repeats: float = 5.0,
    c_in: tuple[int, int, int, int] = (175, 232, 255, 45),
    c_mid: tuple[int, int, int, int] = (255, 255, 255, 255),
    c_out: tuple[int, int, int, int] = (165, 228, 255, 55),
    swap_uv: bool = False,
):
    """Expanding circular shockwave ring with bright leading crest."""
    verts = []
    tris = []
    mid_r = 0.48 * inner_r + 0.52 * outer_r
    for i in range(segments + 1):
        t = i / segments
        ang = t * 2.0 * math.pi
        ca, sa = math.cos(ang), math.sin(ang)
        spike = jagged_outer * (0.5 + 0.5 * math.sin(ang * 12.0 + 0.4 * math.cos(ang * 5.0)))
        r_in = inner_r
        r_m = mid_r + spike * 0.40
        r_out = outer_r + spike
        along = t * uv_repeats
        uv0 = (0.05, along) if swap_uv else (along, 0.0)
        uv1 = (0.50, along) if swap_uv else (along, 0.5)
        uv2 = (0.95, along) if swap_uv else (along, 1.0)
        verts.append(((r_in * ca, r_in * sa, z_height * 0.30), uv0, c_in))
        verts.append(((r_m * ca, r_m * sa, z_height), uv1, c_mid))
        verts.append(((r_out * ca, r_out * sa, z_height * 0.14), uv2, c_out))
    for i in range(segments):
        b0 = i * 3
        b1 = (i + 1) * 3
        tris.append((b0, b1, b0 + 1))
        tris.append((b0 + 1, b1, b1 + 1))
        tris.append((b0 + 1, b1 + 1, b0 + 2))
        tris.append((b0 + 2, b1 + 1, b1 + 2))
    return verts, tris


def make_impact_disc(
    radius: float,
    z: float = 8.0,
    color: tuple[int, int, int, int] = (255, 255, 255, 255),
):
    """Flat quad disc with full (0..1, 0..1) UVs for circular impact textures like fxenergyimpacring.dds."""
    r = radius
    verts = [
        ((-r, -r, z), (0.0, 0.0), color),
        ((r, -r, z), (1.0, 0.0), color),
        ((r, r, z), (1.0, 1.0), color),
        ((-r, r, z), (0.0, 1.0), color),
    ]
    tris = [(0, 1, 2), (0, 2, 3)]
    return verts, tris


def make_starburst_rays(
    radius: float = 140.0,
    height: float = 65.0,
    segments: int = 36,
    z_center: float = 28.0,
    color_in: tuple[int, int, int, int] = (255, 255, 255, 255),
    color_out: tuple[int, int, int, int] = (255, 220, 160, 0),
):
    """Conical/flared 360-degree light-ray burst mapped to fxlightrays.dds (rays run vertically across V, repeat across U)."""
    verts = []
    tris = []
    for i in range(segments + 1):
        t = i / segments
        ang = t * 2.0 * math.pi
        ca, sa = math.cos(ang), math.sin(ang)
        u = t * 2.5
        # Inner bright spine (V=0.5 is peak brightness of fxlightrays.dds!) -> outer faded edge (V=0.05)
        verts.append(((radius * 0.10 * ca, radius * 0.10 * sa, z_center), (u, 0.50), color_in))
        verts.append(((radius * ca, radius * sa, z_center + height * (0.4 + 0.6 * math.sin(ang * 7.0) ** 2)), (u, 0.04), color_out))
    for i in range(segments):
        b0 = i * 2
        b1 = (i + 1) * 2
        tris.append((b0, b1, b0 + 1))
        tris.append((b0 + 1, b1, b1 + 1))
    return verts, tris


def make_radial_ice_shards(
    count: int = 20,
    r_min: float = 95.0,
    r_max: float = 215.0,
    base_radius: float = 7.5,
    length_min: float = 58.0,
    length_max: float = 98.0,
    tilt_deg_min: float = 28.0,
    tilt_deg_max: float = 52.0,
    z_base: float = 2.0,
    phase_offset: float = 0.0,
    seed: int = 11,
):
    """360-degree crown of slender 3D faceted crystalline icicle spires bursting outward from the frost ring."""
    atlas_cells = [(0, 0), (1, 0), (3, 1), (0, 2), (1, 2), (2, 3), (3, 3)]
    verts = []
    tris = []
    for i in range(count):
        h1 = math.sin((i + 1) * 12.9898 + seed * 78.233) * 43758.5453
        h2 = math.sin((i + 1) * 39.3468 + seed * 11.135) * 24634.6345
        h3 = math.sin((i + 1) * 73.1563 + seed * 51.721) * 19283.7465
        f1 = h1 - math.floor(h1)
        f2 = h2 - math.floor(h2)
        f3 = h3 - math.floor(h3)

        ang = (i / count) * 2.0 * math.pi + phase_offset + (f1 - 0.5) * (1.1 / max(count, 1))
        ca, sa = math.cos(ang), math.sin(ang)
        r_anchor = r_min + (r_max - r_min) * (0.25 + 0.75 * ((i % 3) / 2.0 * 0.65 + f2 * 0.35))
        spire_len = length_min + (length_max - length_min) * (0.3 + 0.7 * f3)
        bw = base_radius * (0.78 + 0.42 * f1)
        mw = bw * 0.58
        tilt = math.radians(tilt_deg_min + (tilt_deg_max - tilt_deg_min) * f2)
        st, ct = math.sin(tilt), math.cos(tilt)

        # Spire axis pointing outward & upward, plus orthogonal diamond cross-section axes
        ax, ay, az = st * ca, st * sa, ct
        ux, uy, uz = ct * ca, ct * sa, -st
        vx, vy, vz = -sa, ca, 0.0

        ox, oy, oz = r_anchor * ca, r_anchor * sa, z_base
        mx, my, mz = ox + ax * (spire_len * 0.42), oy + ay * (spire_len * 0.42), oz + az * (spire_len * 0.42)
        tx, ty, tz = ox + ax * spire_len, oy + ay * spire_len, oz + az * spire_len

        col, row = atlas_cells[i % len(atlas_cells)]
        u0, u1 = col * 0.25 + 0.03, (col + 1) * 0.25 - 0.03
        v0, v1 = row * 0.25 + 0.03, (row + 1) * 0.25 - 0.03
        um, vm = 0.5 * (u0 + u1), 0.5 * (v0 + v1)

        base_idx = len(verts)
        # 4 base ring vertices (faded base so spire emerges cleanly out of frost mist)
        ring_dirs = [
            (ux, uy, uz, u0, (145, 215, 255, 80)),
            (vx, vy, vz, um, (115, 195, 250, 65)),
            (-ux, -uy, -uz, u1, (165, 230, 255, 95)),
            (-vx, -vy, -vz, um, (125, 200, 250, 65)),
        ]
        for dx, dy, dz, uu, col4 in ring_dirs:
            verts.append(((ox + dx * bw, oy + dy * bw, oz + dz * bw), (uu, v0), col4))
        # 4 mid-bevel vertices (bright faceted ice crystal ridge)
        mid_cols = [
            (220, 246, 255, 230),
            (150, 222, 255, 195),
            (245, 252, 255, 245),
            (160, 226, 255, 195),
        ]
        for k, (dx, dy, dz, uu, _) in enumerate(ring_dirs):
            verts.append(((mx + dx * mw, my + dy * mw, mz + dz * mw), (uu, vm), mid_cols[k]))
        # 1 razor-sharp glowing crystal tip
        verts.append(((tx, ty, tz), (um, v1), (255, 255, 255, 255)))

        tip_idx = base_idx + 8
        for k in range(4):
            kn = (k + 1) % 4
            b0, b1 = base_idx + k, base_idx + kn
            m0, m1 = base_idx + 4 + k, base_idx + 4 + kn
            tris.append((b0, b1, m1))
            tris.append((b0, m1, m0))
            tris.append((m0, m1, tip_idx))
    return verts, tris


def make_radial_flame_plumes(
    count: int = 16,
    base_r: float = 24.0,
    tip_r: float = 205.0,
    half_w: float = 38.0,
    z_base: float = 4.0,
    z_peak: float = 115.0,
):
    """360-degree erupting curved fire tongues mapped to firewave01.dds (vertical flame column along V)."""
    verts = []
    tris = []
    for i in range(count):
        ang = (i / count) * 2.0 * math.pi
        alt = 1.0 if (i % 2 == 0) else 0.74
        ca, sa = math.cos(ang), math.sin(ang)
        px, py = -sa, ca
        r0 = base_r * alt
        r1 = tip_r * alt
        hw = half_w * alt
        zp = z_peak * alt
        segs = 5
        b0 = len(verts)
        for s in range(segs + 1):
            t = s / segs
            r = r0 + (r1 - r0) * t
            # Parabolic arch erupting up and outward
            z = z_base + zp * math.sin(t * math.pi * 0.82) * (0.75 + 0.25 * (i % 3))
            w_cur = hw * (0.45 + 0.75 * math.sin(t * math.pi))
            alpha = max(15, min(255, int(round(255.0 * math.sin(t * math.pi) ** 0.7))))
            # In Skyrim Effect.hlsl GrayscaleToColor, vertex R scales palette V: hot golden base (255) -> orange mid -> deep crimson tip (145)
            cr = int(round(255 - 110 * t))
            cg = int(round(235 - 155 * t))
            cb = int(round(165 * max(0.0, 1.0 - 1.6 * t)))
            col_m = (cr, cg, cb, alpha)
            col_e = (max(110, cr - 45), max(40, cg - 40), max(0, cb - 40), alpha // 4)
            v_coord = t * 1.1
            verts.append(((r * ca - px * w_cur, r * sa - py * w_cur, z), (0.05, v_coord), col_e))
            verts.append(((r * ca, r * sa, z + w_cur * 0.28), (0.50, v_coord), col_m))
            verts.append(((r * ca + px * w_cur, r * sa + py * w_cur, z), (0.95, v_coord), col_e))
        for s in range(segs):
            k0 = b0 + s * 3
            k1 = b0 + (s + 1) * 3
            tris.append((k0, k1, k0 + 1))
            tris.append((k0 + 1, k1, k1 + 1))
            tris.append((k0 + 1, k1 + 1, k0 + 2))
            tris.append((k0 + 2, k1 + 1, k1 + 2))
    return verts, tris


def make_wisp_cards_ring(
    count: int = 8,
    radius: float = 165.0,
    card_size: float = 95.0,
    z_height: float = 42.0,
    color: tuple[int, int, int, int] = (205, 242, 255, 220),
):
    """Ring of angled ethereal wisp cards using the 2x2 cells of magicicewisps.dds."""
    cells = [(0, 0), (1, 0), (0, 1), (1, 1)]
    verts = []
    tris = []
    half = card_size * 0.5
    for i in range(count):
        ang = (i / count) * 2.0 * math.pi
        ca, sa = math.cos(ang), math.sin(ang)
        px, py = -sa, ca
        cx, cy = radius * ca, radius * sa
        cz = z_height + (i % 2) * 18.0
        col, row = cells[i % 4]
        u0, u1 = col * 0.5 + 0.02, (col + 1) * 0.5 - 0.02
        v0, v1 = row * 0.5 + 0.02, (row + 1) * 0.5 - 0.02
        b = len(verts)
        # Tilted card facing outward + slightly upward
        verts.append(((cx - px * half, cy - py * half, cz - half * 0.55), (u0, v0), color))
        verts.append(((cx + px * half, cy + py * half, cz - half * 0.55), (u1, v0), color))
        verts.append(((cx + px * half + ca * half * 0.45, cy + py * half + sa * half * 0.45, cz + half * 0.85), (u1, v1), color))
        verts.append(((cx - px * half + ca * half * 0.45, cy - py * half + sa * half * 0.45, cz + half * 0.85), (u0, v1), color))
        tris.append((b, b + 1, b + 2))
        tris.append((b, b + 2, b + 3))
    return verts, tris


def make_spark_debris_cloud(
    count: int = 44,
    r_min: float = 35.0,
    r_max: float = 210.0,
    z_min: float = 8.0,
    z_max: float = 115.0,
    streak_len: float = 16.0,
    streak_w: float = 6.5,
    color_hot: tuple[int, int, int, int] = (255, 240, 190, 255),
    color_outer: tuple[int, int, int, int] = (255, 130, 30, 210),
    seed: int = 1,
):
    """3D cloud of radially-streaked glowing sparks/embers using cell (0,0) of sparksgrayglow.dds."""
    verts = []
    tris = []
    # Golden-angle deterministic 3D burst distribution
    ga = 2.3999632297
    for i in range(count):
        f = (i + 0.5) / count
        ang = i * ga + seed * 1.13
        ca, sa = math.cos(ang), math.sin(ang)
        r = r_min + (r_max - r_min) * (0.25 + 0.75 * ((i * 37 + seed * 13) % 100) / 100.0)
        z = z_min + (z_max - z_min) * (((i * 53 + seed * 7) % 100) / 100.0)
        # Radial outward streak direction
        dx, dy, dz = normalize3((ca * r, sa * r, z * 0.65))
        up = (0.0, 0.0, 1.0) if abs(dz) < 0.85 else (1.0, 0.0, 0.0)
        sx, sy, sz = normalize3(cross3((dx, dy, dz), up))
        tx, ty, tz = normalize3(cross3((sx, sy, sz), (dx, dy, dz)))
        cx, cy, cz = ca * r, sa * r, z
        hl = streak_len * (0.65 + 0.65 * f) * 0.5
        hw = streak_w * (0.70 + 0.50 * (1.0 - f)) * 0.5
        col = tuple(int(round(color_hot[k] * (1.0 - f) + color_outer[k] * f)) for k in range(4))
        # Two crossed micro-quads per spark so visible from any camera angle (sparksgrayglow cell (0,0) = 0..0.5)
        for ux, uy, uz in ((sx, sy, sz), (tx, ty, tz)):
            b = len(verts)
            verts.append(((cx - dx * hl - ux * hw, cy - dy * hl - uy * hw, cz - dz * hl - uz * hw), (0.02, 0.02), col))
            verts.append(((cx + dx * hl - ux * hw, cy + dy * hl - uy * hw, cz + dz * hl - uz * hw), (0.48, 0.02), col))
            verts.append(((cx + dx * hl + ux * hw, cy + dy * hl + uy * hw, cz + dz * hl + uz * hw), (0.48, 0.48), col))
            verts.append(((cx - dx * hl + ux * hw, cy - dy * hl + uy * hw, cz - dz * hl + uz * hw), (0.02, 0.48), col))
            tris.append((b, b + 1, b + 2))
            tris.append((b, b + 2, b + 3))
    return verts, tris


def make_radial_shock_bolts(
    count: int = 14,
    inner_r: float = 10.0,
    outer_r: float = 132.0,
    width: float = 18.0,
    jagged_amp: float = 13.0,
    segments: int = 8,
):
    """3D starburst of branched lightning arcs using fxlightningbolt01.dds left/right halves."""
    verts = []
    tris = []
    elevations = [0.0, 0.48, -0.32, 0.82, 0.16, -0.52, 0.30]
    half_w = width * 0.5
    for i in range(count):
        az = (i / count) * 2.0 * math.pi + (i % 3) * 0.11
        el = elevations[i % len(elevations)]
        ce, se = math.cos(el), math.sin(el)
        dx, dy, dz = math.cos(az) * ce, math.sin(az) * ce, se
        up = (0.0, 0.0, 1.0) if abs(dz) < 0.85 else (1.0, 0.0, 0.0)
        sx, sy, sz = normalize3(cross3((dx, dy, dz), up))
        tx, ty, tz = normalize3(cross3((sx, sy, sz), (dx, dy, dz)))
        u0, u1 = (0.02, 0.48) if (i % 2 == 0) else (0.52, 0.98)
        um = 0.5 * (u0 + u1)
        base_idx = len(verts)
        for s in range(segments + 1):
            t = s / segments
            dist = inner_r + t * (outer_r - inner_r)
            env = math.sin(t * math.pi)
            k1 = (0.65 * math.sin(s * 1.8 + i) + 0.35 * math.cos(s * 3.1 + i * 2)) * jagged_amp * env
            k2 = math.cos(s * 2.2 + i * 1.3) * jagged_amp * 0.65 * env
            cx = dx * dist + sx * k1 + tx * k2
            cy = dy * dist + sy * k1 + ty * k2
            cz = dz * dist + sz * k1 + tz * k2
            alpha = max(25, min(255, int(round(255.0 * (1.0 - 0.62 * t)))))
            c_mid = (232, 246, 255, alpha)
            c_edge = (155, 212, 255, max(12, alpha // 5))
            v_coord = t * 1.25
            verts.append(((cx - tx * half_w, cy - ty * half_w, cz - tz * half_w), (u0, v_coord), c_edge))
            verts.append(((cx, cy, cz), (um, v_coord), c_mid))
            verts.append(((cx + tx * half_w, cy + ty * half_w, cz + tz * half_w), (u1, v_coord), c_edge))
        for s in range(segments):
            b0 = base_idx + s * 3
            b1 = base_idx + (s + 1) * 3
            tris.append((b0, b1, b0 + 1))
            tris.append((b0 + 1, b1, b1 + 1))
            tris.append((b0 + 1, b1 + 1, b0 + 2))
            tris.append((b0 + 2, b1 + 1, b1 + 2))
    return verts, tris


def make_ice_lance(
    y_back: float = -16.0,
    y_mid: float = 4.0,
    y_tip: float = 36.0,
    radius: float = 4.6,
    sides: int = 6,
    color_tip: tuple[int, int, int, int] = (255, 255, 255, 255),
    color_mid: tuple[int, int, int, int] = (205, 245, 255, 255),
    color_back: tuple[int, int, int, int] = (120, 210, 255, 165),
):
    """Sleek 6-sided faceted crystalline ice lance along +Y using IceShards01.dds cell (0,0)."""
    u0, u1 = 0.02, 0.23
    v0, v1 = 0.02, 0.23
    um, vm = 0.125, 0.125
    verts = [((0.0, y_tip, 0.0), (um, v0), color_tip)]
    for i in range(sides):
        ang = (i / sides) * 2.0 * math.pi
        ca, sa = math.cos(ang), math.sin(ang)
        u = u0 + (u1 - u0) * (0.5 + 0.5 * ca)
        verts.append(((radius * ca, y_mid, radius * sa), (u, vm), color_mid))
    verts.append(((0.0, y_back, 0.0), (um, v1), color_back))
    back_idx = sides + 1
    tris = []
    for i in range(sides):
        nxt = (i + 1) % sides
        tris.append((0, 1 + i, 1 + nxt))
        tris.append((back_idx, 1 + nxt, 1 + i))
    return verts, tris


def make_tapered_trail_ribbon(
    y_tail: float = -54.0,
    y_head: float = 24.0,
    w_head: float = 12.0,
    w_tail: float = 1.5,
    segments: int = 10,
    roll_rad: float = 0.0,
    u_range: tuple[float, float] = (0.02, 0.48),
    v_range: tuple[float, float] = (0.02, 0.48),
    color_head: tuple[int, int, int, int] = (235, 252, 255, 250),
    color_tail: tuple[int, int, int, int] = (100, 200, 255, 0),
):
    """Tapered glowing frost trail ribbon along +Y (head near +Y, fades out to -Y)."""
    verts = []
    tris = []
    cr, sr = math.cos(roll_rad), math.sin(roll_rad)
    u0, u1 = u_range
    um = 0.5 * (u0 + u1)
    v0, v1 = v_range
    for i in range(segments + 1):
        t = i / segments
        y = y_tail + t * (y_head - y_tail)
        hw = 0.5 * (w_tail + (w_head - w_tail) * (t ** 0.65))
        c = tuple(int(round(color_tail[k] + (color_head[k] - color_tail[k]) * t)) for k in range(4))
        ce = (c[0], c[1], c[2], max(0, c[3] // 5))
        ox, oz = hw * cr, hw * sr
        v = v0 + t * (v1 - v0)
        verts.append(((-ox, y, -oz), (u0, v), ce))
        verts.append(((0.0, y, 0.0), (um, v), c))
        verts.append(((ox, y, oz), (u1, v), ce))
    for i in range(segments):
        b0 = i * 3
        b1 = (i + 1) * 3
        tris.append((b0, b1, b0 + 1))
        tris.append((b0 + 1, b1, b1 + 1))
        tris.append((b0 + 1, b1 + 1, b0 + 2))
        tris.append((b0 + 2, b1 + 1, b1 + 2))
    return verts, tris


def make_orbiting_sparks(
    count: int = 16,
    r_min: float = 14.0,
    r_max: float = 23.0,
    y_span: tuple[float, float] | None = None,
    size: float = 4.2,
    color: tuple[int, int, int, int] = (210, 242, 255, 240),
    seed: int = 1,
):
    """Orbiting/trailing micro-spark motes using cell (0,0) of sparksgrayglow.dds."""
    verts = []
    tris = []
    ga = 2.3999632297
    half = size * 0.5
    for i in range(count):
        ang = i * ga + seed * 0.7
        ca, sa = math.cos(ang), math.sin(ang)
        r = r_min + (r_max - r_min) * (((i * 29 + seed * 11) % 100) / 100.0)
        if y_span is not None:
            f = i / max(count - 1, 1)
            cx = r * ca
            cy = y_span[0] + (y_span[1] - y_span[0]) * f
            cz = r * sa
            c = (color[0], color[1], color[2], int(round(color[3] * (0.25 + 0.75 * f))))
        else:
            el = (((i * 43 + seed * 5) % 100) / 100.0 - 0.5) * math.pi * 0.85
            ce, se = math.cos(el), math.sin(el)
            cx, cy, cz = r * ca * ce, r * sa * ce, r * se
            c = color
        for ax, ay, az, bx, by, bz in (
            (half, 0.0, 0.0, 0.0, 0.0, half),
            (0.0, half, 0.0, 0.0, 0.0, half),
        ):
            b = len(verts)
            verts.append(((cx - ax - bx, cy - ay - by, cz - az - bz), (0.02, 0.02), c))
            verts.append(((cx + ax - bx, cy + ay - by, cz + az - bz), (0.48, 0.02), c))
            verts.append(((cx + ax + bx, cy + ay + by, cz + az + bz), (0.48, 0.48), c))
            verts.append(((cx - ax + bx, cy - ay + by, cz - az + bz), (0.02, 0.48), c))
            tris.append((b, b + 1, b + 2))
            tris.append((b, b + 2, b + 3))
    return verts, tris


# ---------------------------------------------------------------------------
# High-detail VFX NIF builders
# ---------------------------------------------------------------------------

def build_ball_lightning() -> bytes:
    """High-detail PoE2 Ball Lightning: swirling plasma core + 3 branched lightning shells + filament corona + 18 sparks."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)

    # 1. Compact bright blue-white plasma heart
    core_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\FXGlowSpotLinearAlpha.dds",
        greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
        base_color=(0.78, 0.94, 1.0, 1.0),
        base_color_scale=2.4,
        slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE,
    )
    cv, ct = make_uv_sphere(7.5, stacks=8, slices=12, color=(240, 250, 255, 255))
    core_shape = nb.add_trishape("BallLightningCore", cv, ct, shader_idx=core_shader, alpha_idx=alpha)

    # 2. Luminous Fresnel swirling plasma sphere (PoE2 ball_lightning core silhouette: crisp glowing orb inside outer ribbons)
    plasma_shader = nb.reserve("BSEffectShaderProperty")
    p_uv = nb.add_shader_float_controller(
        target_shader_idx=plasma_shader, variable=SHADER_VAR_V_OFFSET,
        duration=0.80, keys=[(0.0, 0.0), (0.80, 1.0)], loop=True,
    )
    nb.set_block(
        plasma_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\swirltile.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.42, 0.78, 1.0, 0.85),
            base_color_scale=2.2,
            slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE | SLSF1_SOFT_EFFECT | SLSF1_USE_FALLOFF,
            controller=p_uv,
        ),
    )
    pv, pt = make_uv_sphere(13.8, stacks=10, slices=16, color=(185, 232, 255, 215), uv_scale=(2.0, 2.0), perturbed=0.9)
    plasma_shape = nb.add_trishape("BallLightningPlasma", pv, pt, shader_idx=plasma_shader, alpha_idx=alpha)
    plasma_node = nb.reserve("NiNode")
    p_rot = nb.add_xyz_rotation_controller(
        target_idx=plasma_node, duration=1.0,
        axis_angles=((0.0, 0.0), (0.0, 2.0 * math.pi), (0.0, -2.0 * math.pi)), loop=True,
    )
    nb.set_block(plasma_node, "NiNode", nb.pack_node("PlasmaNode", flags=0x0000000E, controller=p_rot, children=[plasma_shape]))

    # 3. Three sleek orthogonal orbiting lightning ribbons outside the plasma sphere (fxlightningbolt01.dds)
    arc_nodes = []
    configs = [
        ("ArcShellA", 19.0, 9.5, 1, 0.50, (0.02, 0.48), (0.0, 0.0, 0.0), ((0.0, 2.0 * math.pi), (0.0, 0.0), (0.0, 2.0 * math.pi))),
        ("ArcShellB", 21.5, 9.0, 2, 0.64, (0.52, 0.98), (1.05, 0.35, 0.2), ((0.0, 0.0), (0.0, 2.0 * math.pi), (0.0, -2.0 * math.pi))),
        ("ArcShellC", 17.4, 8.5, 3, 0.44, (0.02, 0.48), (0.4, 1.2, 0.8), ((0.0, -2.0 * math.pi), (0.0, 2.0 * math.pi), (0.0, 0.0))),
    ]
    for name, rad, width, seed, dur, u_rng, init_rot, spin_axes in configs:
        arc_shader = nb.reserve("BSEffectShaderProperty")
        uv_ctrl = nb.add_shader_float_controller(
            target_shader_idx=arc_shader, variable=SHADER_VAR_V_OFFSET,
            duration=dur, keys=[(0.0, 0.0), (dur, 2.0)], loop=True,
        )
        nb.set_block(
            arc_shader, "BSEffectShaderProperty",
            nb.pack_effect_shader(
                source_texture=r"textures\effects\fxlightningbolt01.dds",
                greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
                base_color=(0.56, 0.86, 1.0, 1.0),
                base_color_scale=2.9,
                controller=uv_ctrl,
            ),
        )
        av, at = make_jagged_ring(rad, width, segments=36, jagged_amp=3.4, seed=seed, uv_repeats=3.0, u_range=u_rng)
        shape_idx = nb.add_trishape(f"{name}Mesh", av, at, shader_idx=arc_shader, alpha_idx=alpha, rotation=rot_matrix_xyz(*init_rot))
        node_idx = nb.reserve("NiNode")
        ctrl_idx = nb.add_xyz_rotation_controller(target_idx=node_idx, duration=dur, axis_angles=spin_axes, loop=True)
        nb.set_block(node_idx, "NiNode", nb.pack_node(name, flags=0x0000000E, controller=ctrl_idx, children=[shape_idx]))
        arc_nodes.append(node_idx)

    # 4. Outer razor-thin filament corona (shockarcs01.dds) + 18 orbiting spark motes
    fil_shader = nb.reserve("BSEffectShaderProperty")
    f_uv = nb.add_shader_float_controller(
        target_shader_idx=fil_shader, variable=SHADER_VAR_V_OFFSET,
        duration=0.38, keys=[(0.0, 0.0), (0.38, 1.0)], loop=True,
    )
    nb.set_block(
        fil_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\shockarcs01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.68, 0.90, 1.0, 1.0),
            base_color_scale=2.6,
            controller=f_uv,
        ),
    )
    fv, ft = make_jagged_ring(22.5, 9.0, segments=32, jagged_amp=4.2, seed=7, uv_repeats=2.0, u_range=(0.01, 0.24))
    fil_shape = nb.add_trishape("CoronaFilaments", fv, ft, shader_idx=fil_shader, alpha_idx=alpha, rotation=rot_matrix_xyz(0.7, 0.5, 0.0))

    mote_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\sparksgrayglow.dds",
        greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
        base_color=(0.72, 0.92, 1.0, 1.0),
        base_color_scale=2.8,
    )
    mv, mt = make_orbiting_sparks(count=18, r_min=15.0, r_max=24.0, size=4.0, seed=3)
    mote_shape = nb.add_trishape("OrbitSparks", mv, mt, shader_idx=mote_shader, alpha_idx=alpha)
    corona_node = nb.reserve("NiNode")
    c_rot = nb.add_xyz_rotation_controller(
        target_idx=corona_node, duration=0.62,
        axis_angles=((0.0, 2.0 * math.pi), (0.0, -2.0 * math.pi), (0.0, 2.0 * math.pi)), loop=True,
    )
    nb.set_block(corona_node, "NiNode", nb.pack_node("CoronaNode", flags=0x0000000E, controller=c_rot, children=[fil_shape, mote_shape]))

    nb.set_block(
        root, "BSFadeNode",
        nb.pack_node("BallLightningRoot", extra_data=[bsx], children=[core_shape, plasma_node, *arc_nodes, corona_node]),
    )
    return nb.build()


def build_spark_proj() -> bytes:
    """High-detail sleek PoE2 ground-skimming Spark: branched fxlightningbolt01 + shockarcs01 filaments + 12 sparks."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)

    bolt_shader = nb.reserve("BSEffectShaderProperty")
    uv_ctrl = nb.add_shader_float_controller(
        target_shader_idx=bolt_shader, variable=SHADER_VAR_V_OFFSET,
        duration=0.18, keys=[(0.0, 0.0), (0.18, 2.0)], loop=True,
    )
    nb.set_block(
        bolt_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightningbolt01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.68, 0.90, 1.0, 1.0),
            base_color_scale=3.6,
            controller=uv_ctrl,
        ),
    )

    fil_shader = nb.reserve("BSEffectShaderProperty")
    f_uv = nb.add_shader_float_controller(
        target_shader_idx=fil_shader, variable=SHADER_VAR_V_OFFSET,
        duration=0.16, keys=[(0.0, 0.0), (0.16, 1.5)], loop=True,
    )
    nb.set_block(
        fil_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\shockarcs01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.54, 0.84, 1.0, 1.0),
            base_color_scale=3.1,
            controller=f_uv,
        ),
    )

    # 1b. Crisp bright inner core ribbon (ShockBoltTile01.dds) so ground-skimming Spark reads boldly in daylight
    core_bolt_shader = nb.reserve("BSEffectShaderProperty")
    cb_uv = nb.add_shader_float_controller(
        target_shader_idx=core_bolt_shader, variable=SHADER_VAR_V_OFFSET,
        duration=0.16, keys=[(0.0, 0.0), (0.16, 2.0)], loop=True,
    )
    nb.set_block(
        core_bolt_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\ShockBoltTile01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.76, 0.94, 1.0, 1.0),
            base_color_scale=3.8,
            controller=cb_uv,
        ),
    )

    core_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\FXGlowSpotLinearAlpha.dds",
        greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
        base_color=(0.82, 0.95, 1.0, 1.0),
        base_color_scale=2.7,
        slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE,
    )
    mote_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\sparksgrayglow.dds",
        greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
        base_color=(0.76, 0.94, 1.0, 1.0),
        base_color_scale=3.2,
    )

    # 2 crossed branched main lightning ribbons + 1 bold inner spine + 2 outer wild filaments (44u for daylight readability)
    rv0, rt0 = make_zigzag_bolt_ribbon(length=44.0, width=12.0, segments=8, jagged_amp=5.8, roll_rad=0.0, phase=0.3, u_range=(0.02, 0.48))
    rv1, rt1 = make_zigzag_bolt_ribbon(length=44.0, width=12.0, segments=8, jagged_amp=5.8, roll_rad=math.pi * 0.5, phase=2.1, u_range=(0.52, 0.98))
    cbv, cbt = make_zigzag_bolt_ribbon(length=42.0, width=6.2, segments=8, jagged_amp=5.2, roll_rad=0.4, phase=0.3, u_range=(0.0, 1.0))
    fv0, ft0 = make_zigzag_bolt_ribbon(length=42.0, width=8.5, segments=8, jagged_amp=9.5, roll_rad=math.pi * 0.25, phase=3.7, u_range=(0.01, 0.24), v_range=(0.02, 0.54))
    fv1, ft1 = make_zigzag_bolt_ribbon(length=42.0, width=8.5, segments=8, jagged_amp=9.5, roll_rad=math.pi * 0.75, phase=5.2, u_range=(0.51, 0.74), v_range=(0.02, 0.54))

    s0 = nb.add_trishape("SparkBoltA", rv0, rt0, shader_idx=bolt_shader, alpha_idx=alpha)
    s1 = nb.add_trishape("SparkBoltB", rv1, rt1, shader_idx=bolt_shader, alpha_idx=alpha)
    sc_bolt = nb.add_trishape("SparkCoreBolt", cbv, cbt, shader_idx=core_bolt_shader, alpha_idx=alpha)
    f0 = nb.add_trishape("SparkFilA", fv0, ft0, shader_idx=fil_shader, alpha_idx=alpha)
    f1 = nb.add_trishape("SparkFilB", fv1, ft1, shader_idx=fil_shader, alpha_idx=alpha)

    cv, ct = make_uv_sphere(3.8, stacks=6, slices=10, color=(240, 250, 255, 255))
    core_shape = nb.add_trishape("SparkCore", cv, ct, shader_idx=core_shader, alpha_idx=alpha, translation=(0.0, 8.0, 0.0))

    mv, mt = make_orbiting_sparks(count=12, r_min=4.0, r_max=10.5, y_span=(-16.0, 18.0), size=3.4, seed=5)
    mote_shape = nb.add_trishape("SparkMotes", mv, mt, shader_idx=mote_shader, alpha_idx=alpha)

    spin_node = nb.reserve("NiNode")
    spin_ctrl = nb.add_xyz_rotation_controller(
        target_idx=spin_node, duration=0.26,
        axis_angles=((0.0, 0.0), (0.0, 2.0 * math.pi), (0.0, 0.0)), loop=True,
    )
    nb.set_block(spin_node, "NiNode", nb.pack_node("SparkSpinNode", flags=0x0000000E, controller=spin_ctrl, children=[s0, s1, sc_bolt, f0, f1, core_shape, mote_shape]))
    nb.set_block(root, "BSFadeNode", nb.pack_node("SparkProjRoot", extra_data=[bsx], children=[spin_node]))
    return nb.build()


def build_ice_nova() -> bytes:
    """High-detail PoE2 Ice Nova: shockwave disc + swirling frost ring + 2-tier 30 shards + ice wisps + 52 flying sparks + light rays (0.65s AppInit)."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)
    dur = 0.65

    # 1. Fast leading ground frost shockwave ring (PoE2 staggered dual-ring: fast 0.40s outer pulse)
    pulse_dur = 0.40
    pulse_shader = nb.reserve("BSEffectShaderProperty")
    pulse_a = nb.add_shader_float_controller(
        target_shader_idx=pulse_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=pulse_dur, keys=[(0.0, 1.0), (0.12, 0.94), (0.28, 0.36), (pulse_dur, 0.0)], loop=False,
    )
    pulse_uv = nb.add_shader_float_controller(
        target_shader_idx=pulse_shader, variable=SHADER_VAR_V_OFFSET,
        duration=pulse_dur, keys=[(0.0, 0.0), (pulse_dur, 1.4)], loop=False, next_controller=pulse_a,
    )
    nb.set_block(
        pulse_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\swirltile.dds",
            greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
            base_color=(0.74, 0.96, 1.0, 1.0),
            base_color_scale=3.4,
            controller=pulse_uv,
        ),
    )
    pv, pt = make_expanding_ring(
        inner_r=218.0, outer_r=292.0, segments=64, z_height=10.0, jagged_outer=14.0, uv_repeats=6.0,
        c_in=(165, 232, 255, 0), c_mid=(245, 253, 255, 255), c_out=(150, 225, 255, 0),
    )
    pulse_shape = nb.add_trishape("IceNovaPulseRing", pv, pt, shader_idx=pulse_shader, alpha_idx=alpha)
    pulse_node = nb.reserve("NiNode")
    pulse_sc = nb.add_scale_only_controller(
        target_idx=pulse_node, duration=pulse_dur,
        scale_keys=[(0.0, 0.12), (0.14, 0.80), (0.30, 1.08), (pulse_dur, 1.24)], loop=False,
    )
    nb.set_block(pulse_node, "NiNode", nb.pack_node("IceNovaPulseNode", flags=0x0000000E, controller=pulse_sc, children=[pulse_shape]))

    # 2. Slower sweeping frost mist wave ring (0.65s trailing wave)
    ring_shader = nb.reserve("BSEffectShaderProperty")
    ring_a = nb.add_shader_float_controller(
        target_shader_idx=ring_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 0.85), (0.20, 0.94), (0.48, 0.45), (dur, 0.0)], loop=False,
    )
    ring_uv = nb.add_shader_float_controller(
        target_shader_idx=ring_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 1.5)], loop=False, next_controller=ring_a,
    )
    nb.set_block(
        ring_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\swirltile.dds",
            greyscale_texture=r"textures\effects\gradients\GradIceStorm.dds",
            base_color=(0.56, 0.88, 1.0, 1.0),
            base_color_scale=3.4,
            controller=ring_uv,
        ),
    )
    rv, rt = make_expanding_ring(inner_r=108.0, outer_r=275.0, segments=56, z_height=30.0, jagged_outer=36.0)
    ring_shape = nb.add_trishape("IceNovaRingMesh", rv, rt, shader_idx=ring_shader, alpha_idx=alpha)
    ring_node = nb.reserve("NiNode")
    ring_ctrl = nb.add_xyz_rotation_controller(
        target_idx=ring_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, 0.45)), loop=False,
        scale_keys=[(0.0, 0.14), (0.20, 0.74), (0.46, 1.02), (dur, 1.14)],
    )
    nb.set_block(ring_node, "NiNode", nb.pack_node("IceNovaRingNode", flags=0x0000000E, controller=ring_ctrl, children=[ring_shape]))

    # 3. PoE2-inspired slender 3D faceted crystalline icicle spires (22 outer angled needles + 14 steeper inner spires)
    shard_shader = nb.reserve("BSEffectShaderProperty")
    shard_a = nb.add_shader_float_controller(
        target_shader_idx=shard_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.20, 0.94), (0.48, 0.36), (dur, 0.0)], loop=False,
    )
    nb.set_block(
        shard_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\IceShards01.dds",
            greyscale_texture=r"textures\effects\gradients\GradIceStorm.dds",
            base_color=(0.72, 0.94, 1.0, 1.0),
            base_color_scale=3.2,
            controller=shard_a,
        ),
    )
    sv1, st1 = make_radial_ice_shards(
        count=22, r_min=115.0, r_max=225.0, base_radius=8.0,
        length_min=62.0, length_max=104.0, tilt_deg_min=34.0, tilt_deg_max=56.0,
        z_base=2.0, phase_offset=0.0, seed=11,
    )
    sv2, st2 = make_radial_ice_shards(
        count=14, r_min=48.0, r_max=115.0, base_radius=6.8,
        length_min=70.0, length_max=118.0, tilt_deg_min=14.0, tilt_deg_max=34.0,
        z_base=4.0, phase_offset=0.22, seed=29,
    )
    shard_s1 = nb.add_trishape("IceNovaShardsOuter", sv1, st1, shader_idx=shard_shader, alpha_idx=alpha)
    shard_s2 = nb.add_trishape("IceNovaShardsInner", sv2, st2, shader_idx=shard_shader, alpha_idx=alpha)
    shard_node = nb.reserve("NiNode")
    shard_sc = nb.add_scale_only_controller(
        target_idx=shard_node, duration=dur,
        scale_keys=[(0.0, 0.16), (0.16, 0.86), (0.42, 1.04), (dur, 1.08)], loop=False,
    )
    nb.set_block(shard_node, "NiNode", nb.pack_node("IceNovaShardsNode", flags=0x0000000E, controller=shard_sc, children=[shard_s1, shard_s2]))

    # 4. Swirling ethereal frost wisps ring (magicicewisps.dds 2x2 cells!)
    wisp_shader = nb.reserve("BSEffectShaderProperty")
    wisp_a = nb.add_shader_float_controller(
        target_shader_idx=wisp_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 0.0), (0.12, 0.85), (0.42, 0.55), (dur, 0.0)], loop=False,
    )
    nb.set_block(
        wisp_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\magicicewisps.dds",
            greyscale_texture=r"textures\effects\gradients\GradIceStorm.dds",
            base_color=(0.64, 0.92, 1.0, 1.0),
            base_color_scale=2.8,
            slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE | SLSF1_SOFT_EFFECT,
            controller=wisp_a,
        ),
    )
    wv, wt = make_wisp_cards_ring(count=8, radius=165.0, card_size=115.0, z_height=45.0)
    wisp_shape = nb.add_trishape("IceNovaWispsMesh", wv, wt, shader_idx=wisp_shader, alpha_idx=alpha)
    wisp_node = nb.reserve("NiNode")
    wisp_ctrl = nb.add_xyz_rotation_controller(
        target_idx=wisp_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, -0.65)), loop=False,
        scale_keys=[(0.0, 0.25), (0.25, 0.90), (dur, 1.22)],
    )
    nb.set_block(wisp_node, "NiNode", nb.pack_node("IceNovaWispsNode", flags=0x0000000E, controller=wisp_ctrl, children=[wisp_shape]))

    # 5. 52 flying ice crystal sparkles bursting outward
    spark_shader = nb.reserve("BSEffectShaderProperty")
    spark_a = nb.add_shader_float_controller(
        target_shader_idx=spark_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.25, 0.95), (0.50, 0.45), (dur, 0.0)], loop=False,
    )
    nb.set_block(
        spark_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\sparksgrayglow.dds",
            greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
            base_color=(0.78, 0.96, 1.0, 1.0),
            base_color_scale=3.8,
            controller=spark_a,
        ),
    )
    dv, dt = make_spark_debris_cloud(
        count=52, r_min=40.0, r_max=265.0, z_min=8.0, z_max=110.0,
        streak_len=14.0, streak_w=6.0,
        color_hot=(245, 253, 255, 255), color_outer=(145, 225, 255, 210), seed=2,
    )
    debris_shape = nb.add_trishape("IceNovaSparksMesh", dv, dt, shader_idx=spark_shader, alpha_idx=alpha)
    debris_node = nb.reserve("NiNode")
    debris_sc = nb.add_scale_only_controller(
        target_idx=debris_node, duration=dur,
        scale_keys=[(0.0, 0.14), (0.22, 0.78), (dur, 1.16)], loop=False,
    )
    nb.set_block(debris_node, "NiNode", nb.pack_node("IceNovaSparksNode", flags=0x0000000E, controller=debris_sc, children=[debris_shape]))

    # 6. Crisp glacial light-ray starburst core (0.34s)
    ray_dur = 0.34
    ray_shader = nb.reserve("BSEffectShaderProperty")
    ray_a = nb.add_shader_float_controller(
        target_shader_idx=ray_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=ray_dur, keys=[(0.0, 1.0), (0.12, 0.75), (ray_dur, 0.0)], loop=False,
    )
    nb.set_block(
        ray_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightrays.dds",
            greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
            base_color=(0.72, 0.95, 1.0, 1.0),
            base_color_scale=3.0,
            controller=ray_a,
        ),
    )
    ryv, ryt = make_starburst_rays(radius=165.0, height=78.0, segments=36, z_center=22.0,
                                   color_in=(240, 252, 255, 255), color_out=(120, 215, 255, 0))
    ray_shape = nb.add_trishape("IceNovaRaysMesh", ryv, ryt, shader_idx=ray_shader, alpha_idx=alpha)
    ray_node = nb.reserve("NiNode")
    ray_sc = nb.add_scale_only_controller(
        target_idx=ray_node, duration=ray_dur, scale_keys=[(0.0, 0.25), (0.14, 0.95), (ray_dur, 1.25)], loop=False,
    )
    nb.set_block(ray_node, "NiNode", nb.pack_node("IceNovaRaysNode", flags=0x0000000E, controller=ray_sc, children=[ray_shape]))

    text_keys = nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (dur, "end")])
    nb.set_block(
        root, "BSFadeNode",
        nb.pack_node("IceNovaRoot", extra_data=[bsx, text_keys], children=[pulse_node, ring_node, shard_node, wisp_node, debris_node, ray_node]),
    )
    return nb.build()


def build_fire_burst() -> bytes:
    """High-detail PoE2 Fireball detonation: ground shockwave + flame wave ring + billowing dome + 16 firewave plumes + light rays + 48 hot embers + white-hot core (0.68s AppInit)."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)
    dur = 0.68

    # NOTE on Skyrim BSEffectShader Greyscale_To_PaletteColor (Effect.hlsl:835):
    #   paletteUV = float2(baseTex.g, BaseColor.r * VertexColor.r)
    # In vanilla / Inferno / Glorious Gradients GradFireExplosion.dds & GradFlame01.dds:
    #   V = 0.05..0.75 is crimson -> orange -> golden-white fire; V = 0.85..1.00 is BLUE flame!
    # Keep BaseColor.r in [0.54..0.72] (vanilla V=0.54..0.72, CS gamma V=0.26..0.49 -> 100% pure fire in both).

    # 1. Crisp PoE2-staged fiery ground shockwave ring (0.56s expanding out after initial heat-sphere punch)
    pulse_dur = 0.56
    pulse_shader = nb.reserve("BSEffectShaderProperty")
    pulse_a = nb.add_shader_float_controller(
        target_shader_idx=pulse_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=pulse_dur, keys=[(0.0, 0.85), (0.16, 0.96), (0.40, 0.42), (pulse_dur, 0.0)], loop=False,
    )
    pulse_uv = nb.add_shader_float_controller(
        target_shader_idx=pulse_shader, variable=SHADER_VAR_V_OFFSET,
        duration=pulse_dur, keys=[(0.0, 0.0), (pulse_dur, 1.6)], loop=False, next_controller=pulse_a,
    )
    nb.set_block(
        pulse_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\swirltile.dds",
            greyscale_texture=r"textures\effects\gradients\GradFireExplosion.dds",
            base_color=(0.58, 0.58, 0.58, 1.0),
            base_color_scale=2.7,
            controller=pulse_uv,
        ),
    )
    pv, pt = make_expanding_ring(
        inner_r=150.0, outer_r=238.0, segments=60, z_height=10.0, jagged_outer=16.0, uv_repeats=6.0,
        c_in=(180, 120, 45, 0), c_mid=(255, 225, 130, 255), c_out=(150, 55, 15, 0),
    )
    pulse_shape = nb.add_trishape("FireBurstPulseRing", pv, pt, shader_idx=pulse_shader, alpha_idx=alpha)
    pulse_node = nb.reserve("NiNode")
    pulse_sc = nb.add_scale_only_controller(
        target_idx=pulse_node, duration=pulse_dur,
        scale_keys=[(0.0, 0.14), (0.18, 0.80), (0.40, 1.08), (pulse_dur, 1.24)], loop=False,
    )
    nb.set_block(pulse_node, "NiNode", nb.pack_node("FireBurstPulseNode", flags=0x0000000E, controller=pulse_sc, children=[pulse_shape]))

    # 2. Outer flamewave shockwave ring (firewave01.dds wrapped circumferentially, trailing wave)
    ring_shader = nb.reserve("BSEffectShaderProperty")
    ring_a = nb.add_shader_float_controller(
        target_shader_idx=ring_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 0.75), (0.18, 0.94), (0.46, 0.45), (dur, 0.0)], loop=False,
    )
    ring_uv = nb.add_shader_float_controller(
        target_shader_idx=ring_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 1.6)], loop=False, next_controller=ring_a,
    )
    nb.set_block(
        ring_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\firewave01.dds",
            greyscale_texture=r"textures\effects\gradients\GradFireExplosion.dds",
            base_color=(0.60, 0.60, 0.60, 1.0),
            base_color_scale=2.8,
            controller=ring_uv,
        ),
    )
    rv, rt = make_expanding_ring(
        inner_r=82.0, outer_r=220.0, segments=52, z_height=34.0, jagged_outer=32.0, uv_repeats=4.0,
        c_in=(200, 145, 65, 60), c_mid=(255, 225, 135, 255), c_out=(145, 50, 10, 65), swap_uv=True,
    )
    ring_shape = nb.add_trishape("FireBurstRingMesh", rv, rt, shader_idx=ring_shader, alpha_idx=alpha)
    ring_node = nb.reserve("NiNode")
    ring_ctrl = nb.add_xyz_rotation_controller(
        target_idx=ring_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, 0.55)), loop=False,
        scale_keys=[(0.0, 0.15), (0.18, 0.80), (0.44, 1.04), (dur, 1.15)],
    )
    nb.set_block(ring_node, "NiNode", nb.pack_node("FireBurstRingNode", flags=0x0000000E, controller=ring_ctrl, children=[ring_shape]))

    # 3. PoE2-staged early Fresnel heat-sphere dome (0.34s crisp punch & clear with SLSF1_USE_FALLOFF!)
    sphere_dur = 0.34
    sphere_shader = nb.reserve("BSEffectShaderProperty")
    sphere_a = nb.add_shader_float_controller(
        target_shader_idx=sphere_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=sphere_dur, keys=[(0.0, 1.0), (0.10, 0.92), (0.22, 0.36), (sphere_dur, 0.0)], loop=False,
    )
    sphere_uv = nb.add_shader_float_controller(
        target_shader_idx=sphere_shader, variable=SHADER_VAR_V_OFFSET,
        duration=sphere_dur, keys=[(0.0, 0.0), (sphere_dur, 1.6)], loop=False, next_controller=sphere_a,
    )
    nb.set_block(
        sphere_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxfirescrolltile02.dds",
            greyscale_texture=r"textures\effects\gradients\GradFireExplosion.dds",
            base_color=(0.56, 0.56, 0.56, 1.0),
            base_color_scale=2.5,
            slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE | SLSF1_SOFT_EFFECT | SLSF1_USE_FALLOFF,
            controller=sphere_uv,
        ),
    )
    bv, bt = make_uv_sphere(122.0, stacks=12, slices=18, color=(240, 175, 85, 225), uv_scale=(2.0, 2.0), perturbed=12.0)
    sphere_shape = nb.add_trishape("FireBurstDomeMesh", bv, bt, shader_idx=sphere_shader, alpha_idx=alpha)
    sphere_node = nb.reserve("NiNode")
    sphere_ctrl = nb.add_xyz_rotation_controller(
        target_idx=sphere_node, duration=sphere_dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, -0.9)), loop=False,
        scale_keys=[(0.0, 0.22), (0.12, 0.92), (0.24, 1.08), (sphere_dur, 1.16)],
    )
    nb.set_block(sphere_node, "NiNode", nb.pack_node("FireBurstDomeNode", flags=0x0000000E, controller=sphere_ctrl, children=[sphere_shape]))

    # 4. 16 erupting curved realistic fire plumes (firewave01.dds!)
    plume_dur = 0.62
    plume_shader = nb.reserve("BSEffectShaderProperty")
    plume_a = nb.add_shader_float_controller(
        target_shader_idx=plume_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=plume_dur, keys=[(0.0, 1.0), (0.18, 0.94), (0.44, 0.36), (plume_dur, 0.0)], loop=False,
    )
    plume_uv = nb.add_shader_float_controller(
        target_shader_idx=plume_shader, variable=SHADER_VAR_V_OFFSET,
        duration=plume_dur, keys=[(0.0, 0.0), (plume_dur, -1.4)], loop=False, next_controller=plume_a,
    )
    nb.set_block(
        plume_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\firewave01.dds",
            greyscale_texture=r"textures\effects\gradients\GradFlame01.dds",
            base_color=(0.64, 0.64, 0.64, 1.0),
            base_color_scale=3.0,
            controller=plume_uv,
        ),
    )
    fv, ft = make_radial_flame_plumes(count=16, base_r=22.0, tip_r=208.0, half_w=38.0, z_base=4.0, z_peak=112.0)
    plume_shape = nb.add_trishape("FireBurstPlumesMesh", fv, ft, shader_idx=plume_shader, alpha_idx=alpha)
    plume_node = nb.reserve("NiNode")
    plume_sc = nb.add_scale_only_controller(
        target_idx=plume_node, duration=plume_dur,
        scale_keys=[(0.0, 0.18), (0.16, 0.88), (0.40, 1.05), (plume_dur, 1.10)], loop=False,
    )
    nb.set_block(plume_node, "NiNode", nb.pack_node("FireBurstPlumesNode", flags=0x0000000E, controller=plume_sc, children=[plume_shape]))

    # 5. Radiant detonation starburst light rays (fxlightrays.dds, 0.36s!)
    ray_dur = 0.36
    ray_shader = nb.reserve("BSEffectShaderProperty")
    ray_a = nb.add_shader_float_controller(
        target_shader_idx=ray_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=ray_dur, keys=[(0.0, 1.0), (0.12, 0.78), (ray_dur, 0.0)], loop=False,
    )
    nb.set_block(
        ray_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightrays.dds",
            greyscale_texture=r"textures\effects\gradients\GradFlame01.dds",
            base_color=(0.68, 0.68, 0.68, 1.0),
            base_color_scale=2.6,
            controller=ray_a,
        ),
    )
    ryv, ryt = make_starburst_rays(radius=160.0, height=85.0, segments=36, z_center=26.0,
                                   color_in=(255, 240, 195, 255), color_out=(160, 85, 20, 0))
    ray_shape = nb.add_trishape("FireBurstRaysMesh", ryv, ryt, shader_idx=ray_shader, alpha_idx=alpha)
    ray_node = nb.reserve("NiNode")
    ray_sc = nb.add_scale_only_controller(
        target_idx=ray_node, duration=ray_dur, scale_keys=[(0.0, 0.25), (0.14, 0.96), (ray_dur, 1.25)], loop=False,
    )
    nb.set_block(ray_node, "NiNode", nb.pack_node("FireBurstRaysNode", flags=0x0000000E, controller=ray_sc, children=[ray_shape]))

    # 6. 48 flying hot ember sparks streaking outward & upward (sparksgrayglow.dds!)
    ember_shader = nb.reserve("BSEffectShaderProperty")
    ember_a = nb.add_shader_float_controller(
        target_shader_idx=ember_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.28, 0.96), (0.52, 0.45), (dur, 0.0)], loop=False,
    )
    nb.set_block(
        ember_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\sparksgrayglow.dds",
            greyscale_texture=r"textures\effects\gradients\GradFlame01.dds",
            base_color=(0.72, 0.72, 0.72, 1.0),
            base_color_scale=3.4,
            controller=ember_a,
        ),
    )
    ev, et = make_spark_debris_cloud(
        count=48, r_min=30.0, r_max=225.0, z_min=10.0, z_max=135.0,
        streak_len=18.0, streak_w=6.8,
        color_hot=(255, 240, 190, 255), color_outer=(175, 85, 18, 220), seed=1,
    )
    ember_shape = nb.add_trishape("FireBurstEmbersMesh", ev, et, shader_idx=ember_shader, alpha_idx=alpha)
    ember_node = nb.reserve("NiNode")
    ember_ctrl = nb.add_xyz_rotation_controller(
        target_idx=ember_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, 0.35)), loop=False,
        scale_keys=[(0.0, 0.14), (0.22, 0.80), (dur, 1.18)],
    )
    nb.set_block(ember_node, "NiNode", nb.pack_node("FireBurstEmbersNode", flags=0x0000000E, controller=ember_ctrl, children=[ember_shape]))

    # 7. White-hot detonation core flash (0.30s)
    core_dur = 0.30
    core_shader = nb.reserve("BSEffectShaderProperty")
    core_a = nb.add_shader_float_controller(
        target_shader_idx=core_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=core_dur, keys=[(0.0, 1.0), (0.10, 0.72), (core_dur, 0.0)], loop=False,
    )
    nb.set_block(
        core_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\FXGlowSpotLinearAlpha.dds",
            greyscale_texture=r"textures\effects\gradients\GradFlame01.dds",
            base_color=(0.72, 0.72, 0.72, 1.0),
            base_color_scale=2.4,
            slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE | SLSF1_SOFT_EFFECT,
            controller=core_a,
        ),
    )
    cv, ct = make_uv_sphere(56.0, stacks=8, slices=12, color=(255, 245, 200, 255))
    core_shape = nb.add_trishape("FireBurstCoreMesh", cv, ct, shader_idx=core_shader, alpha_idx=alpha)
    core_node = nb.reserve("NiNode")
    core_sc = nb.add_scale_only_controller(
        target_idx=core_node, duration=core_dur, scale_keys=[(0.0, 0.28), (0.14, 1.0), (core_dur, 1.24)], loop=False,
    )
    nb.set_block(core_node, "NiNode", nb.pack_node("FireBurstCoreNode", flags=0x0000000E, controller=core_sc, children=[core_shape]))

    text_keys = nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (dur, "end")])
    nb.set_block(
        root, "BSFadeNode",
        nb.pack_node("FireBurstRoot", extra_data=[bsx, text_keys], children=[pulse_node, ring_node, sphere_node, plume_node, ray_node, ember_node, core_node]),
    )
    return nb.build()


def build_shock_burst() -> bytes:
    """High-detail PoE2 Arc Impact / Shock Nova burst: 14 branched 3D bolts + shockwave disc + filament halo + 36 sparks + light rays (0.48s AppInit)."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)
    dur = 0.48

    # 1. 14 branched 3D lightning arcs (fxlightningbolt01.dds!)
    bolt_shader = nb.reserve("BSEffectShaderProperty")
    bolt_a = nb.add_shader_float_controller(
        target_shader_idx=bolt_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.12, 0.94), (0.22, 0.52), (0.30, 0.85), (dur, 0.0)], loop=False,
    )
    bolt_uv = nb.add_shader_float_controller(
        target_shader_idx=bolt_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 2.6)], loop=False, next_controller=bolt_a,
    )
    nb.set_block(
        bolt_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightningbolt01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.72, 0.92, 1.0, 1.0),
            base_color_scale=3.5,
            controller=bolt_uv,
        ),
    )
    bv, bt = make_radial_shock_bolts(count=14, inner_r=10.0, outer_r=132.0, width=18.0, jagged_amp=13.0, segments=8)
    bolt_shape = nb.add_trishape("ShockBurstBoltsMesh", bv, bt, shader_idx=bolt_shader, alpha_idx=alpha)
    bolt_node = nb.reserve("NiNode")
    bolt_ctrl = nb.add_xyz_rotation_controller(
        target_idx=bolt_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, 1.1)), loop=False,
        scale_keys=[(0.0, 0.32), (0.12, 0.98), (dur, 1.18)],
    )
    nb.set_block(bolt_node, "NiNode", nb.pack_node("ShockBurstBoltsNode", flags=0x0000000E, controller=bolt_ctrl, children=[bolt_shape]))

    # 2. High-res expanding electric shockwave ring (swirltile.dds 512x512, zero pixelation at 4K)
    pulse_dur = 0.38
    pulse_shader = nb.reserve("BSEffectShaderProperty")
    pulse_a = nb.add_shader_float_controller(
        target_shader_idx=pulse_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=pulse_dur, keys=[(0.0, 1.0), (0.12, 0.85), (pulse_dur, 0.0)], loop=False,
    )
    pulse_uv = nb.add_shader_float_controller(
        target_shader_idx=pulse_shader, variable=SHADER_VAR_V_OFFSET,
        duration=pulse_dur, keys=[(0.0, 0.0), (pulse_dur, 1.6)], loop=False, next_controller=pulse_a,
    )
    nb.set_block(
        pulse_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\swirltile.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.62, 0.88, 1.0, 1.0),
            base_color_scale=3.2,
            controller=pulse_uv,
        ),
    )
    pv, pt = make_expanding_ring(
        inner_r=82.0, outer_r=126.0, segments=48, z_height=8.0, jagged_outer=10.0, uv_repeats=5.0,
        c_in=(145, 210, 255, 0), c_mid=(235, 248, 255, 255), c_out=(120, 195, 255, 0),
    )
    pulse_shape = nb.add_trishape("ShockBurstPulseRing", pv, pt, shader_idx=pulse_shader, alpha_idx=alpha)
    pulse_node = nb.reserve("NiNode")
    pulse_sc = nb.add_scale_only_controller(
        target_idx=pulse_node, duration=pulse_dur, scale_keys=[(0.0, 0.18), (0.14, 0.88), (pulse_dur, 1.24)], loop=False,
    )
    nb.set_block(pulse_node, "NiNode", nb.pack_node("ShockBurstPulseNode", flags=0x0000000E, controller=pulse_sc, children=[pulse_shape]))

    # 3. Tilted crackling filament halo (shockarcs01.dds)
    ring_shader = nb.reserve("BSEffectShaderProperty")
    ring_a = nb.add_shader_float_controller(
        target_shader_idx=ring_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 0.95), (0.16, 0.85), (0.36, 0.35), (dur, 0.0)], loop=False,
    )
    ring_uv = nb.add_shader_float_controller(
        target_shader_idx=ring_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 2.0)], loop=False, next_controller=ring_a,
    )
    nb.set_block(
        ring_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\shockarcs01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.58, 0.86, 1.0, 1.0),
            base_color_scale=3.2,
            controller=ring_uv,
        ),
    )
    rv, rt = make_jagged_ring(radius=92.0, width=22.0, segments=36, jagged_amp=10.0, seed=5, uv_repeats=4.0, u_range=(0.26, 0.49))
    ring_shape = nb.add_trishape("ShockBurstRingMesh", rv, rt, shader_idx=ring_shader, alpha_idx=alpha, rotation=rot_matrix_xyz(0.45, 0.25, 0.0))
    ring_node = nb.reserve("NiNode")
    ring_ctrl = nb.add_xyz_rotation_controller(
        target_idx=ring_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 0.0), (0.0, -1.6)), loop=False,
        scale_keys=[(0.0, 0.25), (0.18, 0.96), (dur, 1.25)],
    )
    nb.set_block(ring_node, "NiNode", nb.pack_node("ShockBurstRingNode", flags=0x0000000E, controller=ring_ctrl, children=[ring_shape]))

    # 4. 36 snapping electric sparks bursting outward
    spark_shader = nb.reserve("BSEffectShaderProperty")
    spark_a = nb.add_shader_float_controller(
        target_shader_idx=spark_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.20, 0.92), (dur, 0.0)], loop=False,
    )
    nb.set_block(
        spark_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\sparksgrayglow.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.78, 0.95, 1.0, 1.0),
            base_color_scale=3.8,
            controller=spark_a,
        ),
    )
    dv, dt = make_spark_debris_cloud(
        count=36, r_min=18.0, r_max=138.0, z_min=-45.0, z_max=75.0,
        streak_len=14.0, streak_w=5.5,
        color_hot=(245, 252, 255, 255), color_outer=(120, 200, 255, 210), seed=4,
    )
    debris_shape = nb.add_trishape("ShockBurstSparksMesh", dv, dt, shader_idx=spark_shader, alpha_idx=alpha)
    debris_node = nb.reserve("NiNode")
    debris_sc = nb.add_scale_only_controller(
        target_idx=debris_node, duration=dur, scale_keys=[(0.0, 0.20), (0.18, 0.88), (dur, 1.20)], loop=False,
    )
    nb.set_block(debris_node, "NiNode", nb.pack_node("ShockBurstSparksNode", flags=0x0000000E, controller=debris_sc, children=[debris_shape]))

    # 5. Crisp starburst ray core (0.26s)
    ray_dur = 0.26
    ray_shader = nb.reserve("BSEffectShaderProperty")
    ray_a = nb.add_shader_float_controller(
        target_shader_idx=ray_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=ray_dur, keys=[(0.0, 1.0), (0.10, 0.72), (ray_dur, 0.0)], loop=False,
    )
    nb.set_block(
        ray_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightrays.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.78, 0.94, 1.0, 1.0),
            base_color_scale=3.0,
            controller=ray_a,
        ),
    )
    ryv, ryt = make_starburst_rays(radius=92.0, height=48.0, segments=28, z_center=0.0,
                                   color_in=(245, 252, 255, 255), color_out=(110, 190, 255, 0))
    ray_shape = nb.add_trishape("ShockBurstRaysMesh", ryv, ryt, shader_idx=ray_shader, alpha_idx=alpha)
    ray_node = nb.reserve("NiNode")
    ray_sc = nb.add_scale_only_controller(
        target_idx=ray_node, duration=ray_dur, scale_keys=[(0.0, 0.30), (0.12, 1.0), (ray_dur, 1.24)], loop=False,
    )
    nb.set_block(ray_node, "NiNode", nb.pack_node("ShockBurstRaysNode", flags=0x0000000E, controller=ray_sc, children=[ray_shape]))

    text_keys = nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (dur, "end")])
    nb.set_block(
        root, "BSFadeNode",
        nb.pack_node("ShockBurstRoot", extra_data=[bsx, text_keys], children=[bolt_node, pulse_node, ring_node, debris_node, ray_node]),
    )
    return nb.build()


def build_arc_bolt() -> bytes:
    """High-detail oriented PoE2 Arc chain-lightning segment (y=0..200u, 0.38s AppInit) with real branched micro-bolts & filaments."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)
    dur = 0.38

    # 1. Primary branched high-detail lightning core (fxlightningbolt01.dds left/right halves!)
    main_shader = nb.reserve("BSEffectShaderProperty")
    main_a = nb.add_shader_float_controller(
        target_shader_idx=main_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.10, 0.96), (0.18, 0.56), (0.25, 0.92), (dur, 0.0)], loop=False,
    )
    main_uv = nb.add_shader_float_controller(
        target_shader_idx=main_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 2.2)], loop=False, next_controller=main_a,
    )
    nb.set_block(
        main_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightningbolt01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.78, 0.94, 1.0, 1.0),
            base_color_scale=3.8,
            controller=main_uv,
        ),
    )
    mv0, mt0 = make_zigzag_bolt_ribbon(
        length=200.0, width=26.0, segments=10, jagged_amp=14.0,
        roll_rad=0.0, phase=0.5, y_start=0.0, uv_repeats=1.8, u_range=(0.02, 0.48),
        color=(240, 250, 255, 255),
    )
    mv1, mt1 = make_zigzag_bolt_ribbon(
        length=200.0, width=26.0, segments=10, jagged_amp=14.0,
        roll_rad=math.pi * 0.5, phase=0.5, y_start=0.0, uv_repeats=1.8, u_range=(0.52, 0.98),
        color=(240, 250, 255, 255),
    )
    main_s0 = nb.add_trishape("ArcBoltMainA", mv0, mt0, shader_idx=main_shader, alpha_idx=alpha)
    main_s1 = nb.add_trishape("ArcBoltMainB", mv1, mt1, shader_idx=main_shader, alpha_idx=alpha)

    # 2. Secondary wider offset branched bolt (deep electric blue-violet tint)
    branch_shader = nb.reserve("BSEffectShaderProperty")
    branch_a = nb.add_shader_float_controller(
        target_shader_idx=branch_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 0.92), (0.13, 0.48), (0.22, 0.88), (dur, 0.0)], loop=False,
    )
    branch_uv = nb.add_shader_float_controller(
        target_shader_idx=branch_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 2.8)], loop=False, next_controller=branch_a,
    )
    nb.set_block(
        branch_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightningbolt01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.46, 0.76, 1.0, 1.0),
            base_color_scale=3.1,
            controller=branch_uv,
        ),
    )
    bv0, bt0 = make_zigzag_bolt_ribbon(
        length=200.0, width=18.0, segments=9, jagged_amp=23.0,
        roll_rad=math.pi * 0.25, phase=2.7, y_start=0.0, uv_repeats=1.8, u_range=(0.52, 0.98),
        color=(180, 224, 255, 235),
    )
    branch_s0 = nb.add_trishape("ArcBoltBranchA", bv0, bt0, shader_idx=branch_shader, alpha_idx=alpha)

    # 3. Two razor-thin wild crackling filament arcs (shockarcs01.dds)
    fil_shader = nb.reserve("BSEffectShaderProperty")
    fil_a = nb.add_shader_float_controller(
        target_shader_idx=fil_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 0.95), (0.14, 0.55), (0.24, 0.90), (dur, 0.0)], loop=False,
    )
    fil_uv = nb.add_shader_float_controller(
        target_shader_idx=fil_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 1.8)], loop=False, next_controller=fil_a,
    )
    nb.set_block(
        fil_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\shockarcs01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.68, 0.90, 1.0, 1.0),
            base_color_scale=3.2,
            controller=fil_uv,
        ),
    )
    fv0, ft0 = make_zigzag_bolt_ribbon(
        length=200.0, width=14.0, segments=9, jagged_amp=29.0,
        roll_rad=math.pi * 0.75, phase=4.5, y_start=0.0, u_range=(0.01, 0.24), v_range=(0.02, 0.54),
        color=(200, 236, 255, 240),
    )
    fv1, ft1 = make_zigzag_bolt_ribbon(
        length=200.0, width=14.0, segments=9, jagged_amp=26.0,
        roll_rad=math.pi * 0.15, phase=1.4, y_start=0.0, u_range=(0.51, 0.74), v_range=(0.02, 0.54),
        color=(200, 236, 255, 240),
    )
    fil_s0 = nb.add_trishape("ArcBoltFilA", fv0, ft0, shader_idx=fil_shader, alpha_idx=alpha)
    fil_s1 = nb.add_trishape("ArcBoltFilB", fv1, ft1, shader_idx=fil_shader, alpha_idx=alpha)

    # 4. Bold inner electric punch bolt (ShockBoltTile01.dds) so chain silhouette reads boldly at any distance
    spine_shader = nb.reserve("BSEffectShaderProperty")
    spine_a = nb.add_shader_float_controller(
        target_shader_idx=spine_shader, variable=SHADER_VAR_ALPHA_MULT,
        duration=dur, keys=[(0.0, 1.0), (0.11, 0.92), (0.19, 0.55), (0.26, 0.86), (dur, 0.0)], loop=False,
    )
    spine_uv = nb.add_shader_float_controller(
        target_shader_idx=spine_shader, variable=SHADER_VAR_V_OFFSET,
        duration=dur, keys=[(0.0, 0.0), (dur, 2.4)], loop=False, next_controller=spine_a,
    )
    nb.set_block(
        spine_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\ShockBoltTile01.dds",
            greyscale_texture=r"textures\effects\gradients\gradshockexplosion.dds",
            base_color=(0.82, 0.95, 1.0, 1.0),
            base_color_scale=3.6,
            controller=spine_uv,
        ),
    )
    spv0, spt0 = make_zigzag_bolt_ribbon(
        length=200.0, width=9.5, segments=10, jagged_amp=13.0,
        roll_rad=0.0, phase=0.5, y_start=0.0, uv_repeats=2.2, u_range=(0.0, 1.0),
        color=(245, 252, 255, 255),
    )
    spv1, spt1 = make_zigzag_bolt_ribbon(
        length=200.0, width=9.5, segments=10, jagged_amp=13.0,
        roll_rad=math.pi * 0.5, phase=0.5, y_start=0.0, uv_repeats=2.2, u_range=(0.0, 1.0),
        color=(245, 252, 255, 255),
    )
    spine_s0 = nb.add_trishape("ArcBoltSpineA", spv0, spt0, shader_idx=spine_shader, alpha_idx=alpha)
    spine_s1 = nb.add_trishape("ArcBoltSpineB", spv1, spt1, shader_idx=spine_shader, alpha_idx=alpha)

    bolt_node = nb.reserve("NiNode")
    bolt_ctrl = nb.add_xyz_rotation_controller(
        target_idx=bolt_node, duration=dur, axis_angles=((0.0, 0.0), (0.0, 1.9), (0.0, 0.0)), loop=False,
    )
    nb.set_block(
        bolt_node, "NiNode",
        nb.pack_node("ArcBoltNode", flags=0x0000000E, controller=bolt_ctrl, children=[main_s0, main_s1, branch_s0, fil_s0, fil_s1, spine_s0, spine_s1]),
    )

    text_keys = nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (dur, "end")])
    nb.set_block(root, "BSFadeNode", nb.pack_node("ArcBoltRoot", extra_data=[bsx, text_keys], children=[bolt_node]))
    return nb.build()


def build_frost_dart() -> bytes:
    """High-detail PoE2 Frost Darts: 6-sided double-core ice lance + supersonic light rays + magicicewisps trail + 16 ice sparkles (0x0048 Loop)."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)

    # 1. Sharp 6-sided crystalline ice lance + bright inner core crystal
    spear_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\IceShards01.dds",
        greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
        base_color=(0.82, 0.97, 1.0, 1.0),
        base_color_scale=3.8,
    )
    sv1, st1 = make_ice_lance(y_back=-16.0, y_mid=4.0, y_tip=36.0, radius=4.6, sides=6)
    sv2, st2 = make_ice_lance(y_back=-10.0, y_mid=8.0, y_tip=32.0, radius=2.3, sides=6,
                              color_tip=(255, 255, 255, 255), color_mid=(245, 253, 255, 255), color_back=(200, 240, 255, 220))
    spear_outer = nb.add_trishape("FrostDartLance", sv1, st1, shader_idx=spear_shader, alpha_idx=alpha)
    spear_inner = nb.add_trishape("FrostDartInnerCore", sv2, st2, shader_idx=spear_shader, alpha_idx=alpha)

    # 2. Supersonic frost speed-ray fins (fxlightrays.dds)
    ray_shader = nb.reserve("BSEffectShaderProperty")
    r_uv = nb.add_shader_float_controller(
        target_shader_idx=ray_shader, variable=SHADER_VAR_U_OFFSET,
        duration=0.28, keys=[(0.0, 0.0), (0.28, -1.5)], loop=True,
    )
    nb.set_block(
        ray_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\fxlightrays.dds",
            greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
            base_color=(0.72, 0.95, 1.0, 1.0),
            base_color_scale=3.2,
            controller=r_uv,
        ),
    )
    ry0, rt0 = make_tapered_trail_ribbon(y_tail=-28.0, y_head=30.0, w_head=12.5, w_tail=2.5, roll_rad=0.0,
                                         u_range=(0.0, 1.0), v_range=(0.15, 0.85))
    ry1, rt1 = make_tapered_trail_ribbon(y_tail=-28.0, y_head=30.0, w_head=12.5, w_tail=2.5, roll_rad=math.pi * 0.5,
                                         u_range=(0.0, 1.0), v_range=(0.15, 0.85))
    ray_s0 = nb.add_trishape("FrostDartRaysA", ry0, rt0, shader_idx=ray_shader, alpha_idx=alpha)
    ray_s1 = nb.add_trishape("FrostDartRaysB", ry1, rt1, shader_idx=ray_shader, alpha_idx=alpha)

    # 3. Ethereal frost wisp trail ribbons (magicicewisps.dds cells (0,0) & (1,1)!)
    trail_shader = nb.reserve("BSEffectShaderProperty")
    uv_ctrl = nb.add_shader_float_controller(
        target_shader_idx=trail_shader, variable=SHADER_VAR_V_OFFSET,
        duration=0.36, keys=[(0.0, 0.0), (0.36, -0.5)], loop=True,
    )
    nb.set_block(
        trail_shader, "BSEffectShaderProperty",
        nb.pack_effect_shader(
            source_texture=r"textures\effects\magicicewisps.dds",
            greyscale_texture=r"textures\effects\gradients\GradIceStorm.dds",
            base_color=(0.56, 0.90, 1.0, 1.0),
            base_color_scale=3.6,
            controller=uv_ctrl,
        ),
    )
    tv0, tt0 = make_tapered_trail_ribbon(y_tail=-58.0, y_head=20.0, w_head=15.0, w_tail=2.5, roll_rad=math.pi * 0.25,
                                         u_range=(0.02, 0.48), v_range=(0.02, 0.48))
    tv1, tt1 = make_tapered_trail_ribbon(y_tail=-58.0, y_head=20.0, w_head=15.0, w_tail=2.5, roll_rad=math.pi * 0.75,
                                         u_range=(0.52, 0.98), v_range=(0.52, 0.98))
    trail_s0 = nb.add_trishape("FrostDartWispA", tv0, tt0, shader_idx=trail_shader, alpha_idx=alpha)
    trail_s1 = nb.add_trishape("FrostDartWispB", tv1, tt1, shader_idx=trail_shader, alpha_idx=alpha)

    # 4. 16 sparkling ice flakes trailing behind the dart (sparksgrayglow.dds!)
    mote_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\sparksgrayglow.dds",
        greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
        base_color=(0.82, 0.97, 1.0, 1.0),
        base_color_scale=3.4,
    )
    mv, mt = make_orbiting_sparks(count=16, r_min=2.0, r_max=9.5, y_span=(-52.0, 18.0), size=3.6,
                                  color=(220, 248, 255, 245), seed=7)
    mote_shape = nb.add_trishape("FrostDartSparkles", mv, mt, shader_idx=mote_shader, alpha_idx=alpha)

    # 5. Crisp glowing tip heart
    core_shader = nb.add_effect_shader(
        source_texture=r"textures\effects\FXGlowSpotLinearAlpha.dds",
        greyscale_texture=r"textures\effects\gradients\GradBlueBright.dds",
        base_color=(0.80, 0.96, 1.0, 1.0),
        base_color_scale=2.8,
        slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE,
    )
    cv, ct = make_uv_sphere(4.4, stacks=6, slices=10, color=(240, 252, 255, 255))
    core_shape = nb.add_trishape("FrostDartCore", cv, ct, shader_idx=core_shader, alpha_idx=alpha, translation=(0.0, 10.0, 0.0))

    spin_node = nb.reserve("NiNode")
    spin_ctrl = nb.add_xyz_rotation_controller(
        target_idx=spin_node, duration=0.45,
        axis_angles=((0.0, 0.0), (0.0, 2.0 * math.pi), (0.0, 0.0)), loop=True,
    )
    nb.set_block(
        spin_node, "NiNode",
        nb.pack_node("FrostDartSpinNode", flags=0x0000000E, controller=spin_ctrl,
                     children=[spear_outer, spear_inner, ray_s0, ray_s1, trail_s0, trail_s1, mote_shape, core_shape]),
    )
    nb.set_block(root, "BSFadeNode", nb.pack_node("FrostDartRoot", extra_data=[bsx], children=[spin_node]))
    return nb.build()


def build_slam_burst() -> bytes:
    """Aftershock ground slam: glowing ground cracks + low golden shockwave ring + kicked-up dust wall + flying grit + flash (0.62s AppInit, radius 140)."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    bsx = nb.add_bsx_flags(0x00000011)
    alpha = nb.add_alpha_property(ALPHA_FLAGS_ADDITIVE, 128)
    dur = 0.62
    fire_grad = r"textures\effects\gradients\GradFireExplosion.dds"

    def layer(name, verts, tris, texture, length, alpha_keys, scale_keys, base, scale, scroll=0.0, slsf1=None):
        shader = nb.reserve("BSEffectShaderProperty")
        ctrl = nb.add_shader_float_controller(
            target_shader_idx=shader, variable=SHADER_VAR_ALPHA_MULT, duration=length, keys=alpha_keys, loop=False,
        )
        if scroll:
            ctrl = nb.add_shader_float_controller(
                target_shader_idx=shader, variable=SHADER_VAR_V_OFFSET, duration=length,
                keys=[(0.0, 0.0), (length, scroll)], loop=False, next_controller=ctrl,
            )
        extra = {} if slsf1 is None else {"slsf1": slsf1}
        nb.set_block(
            shader, "BSEffectShaderProperty",
            nb.pack_effect_shader(
                source_texture=texture, greyscale_texture=fire_grad,
                base_color=(base, base, base, 1.0), base_color_scale=scale, controller=ctrl, **extra,
            ),
        )
        shape = nb.add_trishape(f"SlamBurst{name}Mesh", verts, tris, shader_idx=shader, alpha_idx=alpha)
        node = nb.reserve("NiNode")
        node_ctrl = nb.add_scale_only_controller(target_idx=node, duration=length, scale_keys=scale_keys, loop=False)
        nb.set_block(node, "NiNode", nb.pack_node(f"SlamBurst{name}Node", flags=0x0000000E, controller=node_ctrl, children=[shape]))
        return node

    # 1. Ground cracks: the shock bolt ribbons pressed flat onto the floor.
    bv, bt = make_radial_shock_bolts(count=11, inner_r=10.0, outer_r=142.0, width=22.0, jagged_amp=15.0, segments=8)
    bv = [((x, y, 5.0 + z * 0.06), uv, color) for (x, y, z), uv, color in bv]
    cracks = layer(
        "Cracks", bv, bt, r"textures\effects\fxlightningbolt01.dds", dur,
        [(0.0, 1.0), (0.30, 0.85), (dur, 0.0)], [(0.0, 0.45), (0.10, 1.0), (dur, 1.04)], 0.60, 3.2,
    )
    # 2. Low shockwave ring sweeping out to the damage radius.
    pv, pt = make_expanding_ring(
        inner_r=86.0, outer_r=140.0, segments=52, z_height=9.0, jagged_outer=10.0, uv_repeats=6.0,
        c_in=(180, 120, 45, 0), c_mid=(255, 230, 150, 255), c_out=(150, 70, 25, 0),
    )
    pulse = layer(
        "Pulse", pv, pt, r"textures\effects\swirltile.dds", 0.46,
        [(0.0, 0.95), (0.18, 0.95), (0.46, 0.0)], [(0.0, 0.16), (0.16, 0.82), (0.46, 1.10)], 0.58, 3.0, scroll=1.6,
    )
    # 3. Dust wall kicked up behind the ring.
    rv, rt = make_expanding_ring(
        inner_r=48.0, outer_r=128.0, segments=48, z_height=44.0, jagged_outer=22.0, uv_repeats=4.0,
        c_in=(190, 140, 80, 40), c_mid=(235, 195, 130, 220), c_out=(130, 75, 35, 40), swap_uv=True,
    )
    dust = layer(
        "Dust", rv, rt, r"textures\effects\firewave01.dds", dur,
        [(0.0, 0.7), (0.20, 0.8), (dur, 0.0)], [(0.0, 0.18), (0.20, 0.84), (dur, 1.12)], 0.55, 2.0, scroll=1.2,
    )
    # 4. Grit thrown upward.
    ev, et = make_spark_debris_cloud(
        count=44, r_min=20.0, r_max=135.0, z_min=8.0, z_max=110.0, streak_len=15.0, streak_w=6.0,
        color_hot=(255, 230, 175, 255), color_outer=(170, 95, 35, 220), seed=7,
    )
    grit = layer(
        "Grit", ev, et, r"textures\effects\sparksgrayglow.dds", dur,
        [(0.0, 1.0), (0.30, 0.9), (dur, 0.0)], [(0.0, 0.20), (0.22, 0.86), (dur, 1.14)], 0.66, 3.2,
    )
    # 5. Impact flash.
    cv, ct = make_uv_sphere(44.0, stacks=8, slices=12, color=(255, 240, 190, 255))
    core = layer(
        "Core", cv, ct, r"textures\effects\FXGlowSpotLinearAlpha.dds", 0.22,
        [(0.0, 1.0), (0.08, 0.7), (0.22, 0.0)], [(0.0, 0.35), (0.10, 1.0), (0.22, 1.2)], 0.66, 2.2,
        slsf1=SLSF1_ZBUFFER_TEST | SLSF1_GREYSCALE_TO_PALETTE | SLSF1_SOFT_EFFECT,
    )

    text_keys = nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (dur, "end")])
    nb.set_block(
        root, "BSFadeNode",
        nb.pack_node("SlamBurstRoot", extra_data=[bsx, text_keys], children=[cracks, pulse, dust, grit, core]),
    )
    return nb.build()


RAIN_CONTACT_TIME = 0.20


def make_rain_arrow():
    """Gold-pointed arrow at local z=0, with a shaft and three swept fletchings."""
    tip = (255, 249, 208, 255)
    edge = (255, 181, 65, 255)
    dark = (166, 87, 24, 230)
    # The lance primitive runs along +Y; map its point to local -Z.
    point, faces = make_ice_lance(-13.0, -10.0, 0.0, 5.5, 4, tip, edge, dark)
    vertices = [((x, z, -y), uv, color) for (x, y, z), uv, color in point]
    for i in range(3):
        angle = i * math.tau / 3
        ca, sa = math.cos(angle), math.sin(angle)
        start = len(vertices)
        vertices.extend([
            ((1.4 * ca, 1.4 * sa, 9.0), (0.5, 0.5), edge),
            ((1.4 * ca, 1.4 * sa, 58.0), (0.5, 0.5), dark),
            ((0.0, 0.0, 58.0), (0.5, 0.5), edge),
            ((0.0, 0.0, 9.0), (0.5, 0.5), tip),
            ((7.4 * ca, 7.4 * sa, 64.0), (0.5, 0.5), edge),
            ((5.0 * ca, 5.0 * sa, 52.0), (0.5, 0.5), dark),
        ])
        faces.extend((start + a, start + b, start + c) for a, b, c in (
            (0, 1, 3), (1, 2, 3), (2, 1, 5), (2, 5, 4),
        ))
    return vertices, faces


def make_rain_fragments(ice: bool):
    """Different lengths, radial spreads, and inclinations for sparks and ice chips."""
    vertices, triangles = [], []
    count = 11 if ice else 8
    for i in range(count):
        angle = i * math.tau / count + 0.24 * math.sin(i * 7.0)
        ca, sa = math.cos(angle), math.sin(angle)
        distance = 18.0 + 5.0 * (i * 7 % 9)
        height = 5.0 + 5.0 * (i * 11 % 7)
        size = (4.0 if ice else 2.0) + i % 3
        edge = (160, 228, 255, 240) if ice else (255, 152, 42, 230)
        tip = (237, 252, 255, 255) if ice else (255, 240, 164, 255)
        verts, faces = make_ice_lance(-size, 0.0, 2.0 * size, size * (0.55 if ice else 0.22),
                                     5 if ice else 4, tip, edge, (*edge[:3], 65))
        start = len(vertices)
        vertices.extend(((ca * (distance + y) - sa * x, sa * (distance + y) + ca * x,
                          height + 0.48 * y + z), uv, color) for (x, y, z), uv, color in verts)
        triangles.extend((start + a, start + b, start + c) for a, b, c in faces)
    return vertices, triangles


def build_rain_impact(*, ice: bool) -> bytes:
    """One hit at the model origin. Spawn 0.20 s ahead of the gameplay hit."""
    nb = NifBuilder()
    root = nb.reserve("BSFadeNode")
    name = "Hailstorm" if ice else "ArrowRain"
    contact = RAIN_CONTACT_TIME
    duration = 0.62 if ice else 0.47
    bsx = nb.add_bsx_flags()
    alpha = nb.add_alpha_property()
    glow = r"textures\effects\FXGlowSpotLinearAlpha.dds"
    rim = (147, 221, 255, 220) if ice else (255, 173, 57, 210)
    pale = (225, 249, 255, 255) if ice else (255, 231, 152, 255)

    def layer(label, meshes, alpha_keys, strength, position_keys=(), scale_keys=(), rotation=IDENTITY_MAT):
        shader = nb.reserve("BSEffectShaderProperty")
        fade = nb.add_shader_float_controller(
            target_shader_idx=shader, variable=SHADER_VAR_ALPHA_MULT, duration=duration,
            keys=alpha_keys,
        )
        nb.set_block(shader, "BSEffectShaderProperty", nb.pack_effect_shader(
            source_texture=glow, greyscale_texture="", base_color=(1.0, 1.0, 1.0, alpha_keys[0][1]),
            base_color_scale=strength, slsf1=SLSF1_ZBUFFER_TEST, controller=fade,
        ))
        children = []
        for suffix, verts, tris in meshes:
            # Use the flat center of a stock glow; authored vertex data controls color and fade.
            vertices = [(xyz, (0.5, 0.5), color) for xyz, _, color in verts]
            children.append(nb.add_trishape(f"{name}{label}{suffix}", vertices, tris, shader_idx=shader, alpha_idx=alpha))
        node = nb.reserve("NiNode")
        transform = nb.add_one_shot_transform(target_idx=node, duration=duration,
                                              position_keys=position_keys, scale_keys=scale_keys)
        nb.set_block(node, "NiNode", nb.pack_node(
            f"{name}{label}Node", flags=0x0000000E, controller=transform, rotation=rotation, children=children,
            translation=position_keys[0][1] if position_keys else (0.0, 0.0, 0.0),
            scale=scale_keys[0][1] if scale_keys else 1.0,
        ))
        return node

    if ice:
        lance, triangles = make_ice_lance(-41.0, -16.0, 0.0, 9.3, 5, pale, rim, (179, 232, 255, 195))
        # Assign alternating luminous faces to the shard itself; its sides read even without lighting.
        body, body_faces = [], []
        for i, face in enumerate(triangles):
            first = len(body)
            for vertex in face:
                (x, y, z), uv, color = lance[vertex]
                intensity = (1.0, 0.74, 0.91, 0.50, 0.83)[i // 2]
                body.append(((x, z, -y), uv, (*(round(c * intensity) for c in color[:3]), color[3])))
            body_faces.append((first, first + 1, first + 2))
        meshes = [("Crystal", body, body_faces)]
    else:
        meshes = [("Arrow", *make_rain_arrow())]
    for i in range(2):
        ribbon, tris = make_tapered_trail_ribbon(
            y_tail=-122.0 if ice else -151.0, y_head=-15.0 if ice else -12.0,
            w_head=19.0 if ice else 12.0, w_tail=1.0, roll_rad=i * math.pi * 0.5,
            color_head=(*rim[:3], 120 if ice else 155), color_tail=(*rim[:3], 0),
        )
        meshes.append((f"Trail{i}", [((x, z, -y), uv, color) for (x, y, z), uv, color in ribbon], tris))
    lean = -0.10 if ice else 0.14
    fall_keys = [(time, (height * math.tan(lean), 0.0, 3.0 + height))
                 for time, height in ((0.0, 330.0), (0.065, 255.0), (0.128, 149.0), (contact, 0.0))]
    fall = layer("Fall", meshes,
                 [(0.0, 1.0), (contact, 1.0), (contact + 0.014, 0.0), (duration, 0.0)],
                 1.45, position_keys=fall_keys, rotation=rot_matrix_xyz(0.0, lean, 0.0))

    radius = 64.0 if ice else 42.0
    clear_rim = (*rim[:3], 0)
    ring = make_expanding_ring(
        radius * (0.51 if ice else 0.67), radius, segments=34, z_height=6.0,
        jagged_outer=7.0 if ice else 2.0, c_in=clear_rim, c_mid=rim, c_out=clear_rim,
    )
    pulse = layer("Pulse", [("Ring", *ring)],
                  [(0.0, 0.0), (contact, 0.0), (contact + 0.021, 0.86),
                   (contact + 0.095, 0.52), (duration, 0.0)],
                  1.15, scale_keys=[(0.0, 0.06), (contact, 0.10), (contact + 0.12, 0.76), (duration, 1.16)])
    burst = layer("Burst", [("Fragments", *make_rain_fragments(ice))],
                  [(0.0, 0.0), (contact, 0.0), (contact + 0.013, 1.0),
                   (contact + 0.11, 0.77), (duration, 0.0)],
                  1.65, scale_keys=[(0.0, 0.04), (contact, 0.10), (contact + 0.12, 0.74), (duration, 1.11)])
    flash = make_uv_sphere(19.0 if ice else 12.0, stacks=5, slices=10, color=(*pale[:3], 170))
    core = layer("Flash", [("Core", *flash)],
                 [(0.0, 0.0), (contact, 0.0), (contact + 0.009, 0.95), (contact + 0.065, 0.0)],
                 1.4, scale_keys=[(0.0, 0.09), (contact, 0.18), (contact + 0.032, 1.0)])
    text_keys = nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (contact, "impact"), (duration, "end")])
    nb.set_block(root, "BSFadeNode", nb.pack_node(f"{name}Root", extra_data=[bsx, text_keys],
                                               children=[fall, pulse, burst, core]))
    return nb.build()


ALL_BUILDERS = (
    ("ball_lightning.nif", build_ball_lightning),
    ("spark_proj.nif", build_spark_proj),
    ("ice_nova.nif", build_ice_nova),
    ("fire_burst.nif", build_fire_burst),
    ("shock_burst.nif", build_shock_burst),
    ("slam_burst.nif", build_slam_burst),
    ("arc_bolt.nif", build_arc_bolt),
    ("frost_dart.nif", build_frost_dart),
    ("arrow_rain.nif", lambda: build_rain_impact(ice=False)),
    ("hailstorm.nif", lambda: build_rain_impact(ice=True)),
)


def generate_all(out_dir: Path) -> list[Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for filename, fn in ALL_BUILDERS:
        dest = out_dir / filename
        dest.write_bytes(fn())
        written.append(dest)
    return written


def main() -> int:
    parser = argparse.ArgumentParser(description="Build procedural SkyrimPoE VFX NIFs.")
    parser.add_argument("--out-dir", type=Path, default=Path("data/vfx"))
    parser.add_argument("--check", action="store_true", help="Fail if files differ from generated output.")
    args = parser.parse_args()

    expected = {name: fn() for name, fn in ALL_BUILDERS}
    if args.check:
        mismatches = []
        for name, data in expected.items():
            p = args.out_dir / name
            if not p.is_file() or p.read_bytes() != data:
                mismatches.append(str(p))
        if mismatches:
            print("VFX NIF mismatch:", ", ".join(mismatches))
            return 1
        print(f"VFX NIF check passed ({len(expected)} files)")
        return 0

    written = generate_all(args.out_dir)
    for p in written:
        print(f"Generated {p} ({p.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
