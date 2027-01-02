"""Generate 100% original high-detail procedural Skyrim SE (20.2.0.7 / user 12 / stream 100) VFX NIFs.

Outputs under data/vfx/:
  - ball_lightning.nif : compact swirling plasma core + 3 branched lightning shells + filament corona + spark motes
  - spark_proj.nif     : sleek branched lightning ribbons + razor filaments + crackling sparks for ground Spark
  - ice_nova.nif       : ground frost shockwave + 2-tier 30 crystal shards + swirling ice wisps + flying ice sparks
  - fireball_proj.nif  : small boiling head + flames torn backwards + short trail + embers for Fireball in flight, no wide light
  - fireball_infused.nif : the same with an infusion, flames winding round it
  - firebolt_proj.nif  : one of the small bolts the burst of an infused Fireball throws
  - fireball_burst.nif, _b, _c, _d : Fireball going off in four shapes, radius 100
  - fireball_feet.nif, fireball_charge.nif, fireball_hand.nif : the flames at the feet and the fire gathering in the hand as Fireball is readied, and the burst as it leaves
  - comet_surge.nif, comet_charge.nif, comet_hand.nif : the cold that rushes in three times and the cold gathering in the hand as Comet is readied, and the ring that breaks out of the hand as it is called down
  - firebolt_hit.nif, fireball_fizzle.nif : a small bolt landing, and a Fireball going out at the end of its range
  - fire_burst.nif     : blink of light + boiling ball of fire + torn flames + ground wave + 46 sparks, all inside radius 170
  - shock_burst.nif    : 14 branched 3D lightning arcs + shockwave ring + filament halo + 36 sparks + light rays
  - slam_burst.nif     : ground cracks + low shockwave ring + dust wall + grit + impact flash (P4b-4 aftershock)
  - arc_bolt*.nif      : oriented multi-branch chain-lightning bolt (+Y 0..200u) with fine sub-branches & filaments
  - frost_dart.nif     : sharp 6-sided crystal ice lance + speed rays + frost wisp trail + trailing ice sparkles
  - arrow_rain.nif     : one slanting arrow of Rain of Arrows, its dust, and the arrow left standing in the ground
  - hailstorm.nif      : one ice bolt of Hailstorm Rounds with its frost trail, burst and leftover ice
  - arrow_volley.nif   : the arrows of Rain of Arrows leaving the bow
  - hail_volley.nif    : the ice bolts of Hailstorm Rounds leaving the crossbow
  - sky_bolt.nif       : a lightning strike from the sky, 1400u tall at scale 1
  - bolt_impact.nif    : where that strike lands, radius 100
  - poison_burst.nif   : Poisonburst Arrow going off at the point of impact, radius 100
  - poison_ring.nif    : its liquid and fog on the floor below, radius 100
  - storm_spark.nif    : the stuck arrow of Stormcaller Arrow while it waits for its bolt (looping)
  - storm_charge.nif   : the last 0.95 s before that bolt, swelling until it flares
  - ice_after.nif      : frost, spikes and snow left on the floor by Ice Nova, radius 100
  - fire_smoke.nif     : smoke and flying embers where fire went off, radius 100
  - fire_embers.nif    : embers and small flames on the floor below it, radius 100
  - fireball_smoke.nif, _b, _c, _d, fireball_embers.nif : the same two for Fireball, the smoke in the shape of its burst
  - frost_after.nif    : the cold cloud and snow where a Frostbolt burst, radius 100
  - slam_after.nif     : cracked floor, clods, stones and dust left by Aftershock, radius 100
  - remnant_*.nif      : elemental infusion remnants lying on the ground (looping)
  - ground_*.nif       : ignited and chilled ground, radius 100 (looping)
  - snap_*.nif         : Snap bursts for a consumed Freeze, Shock or Ignite, radius 100
  - infused_*.nif      : shells around the Spark and Ball Lightning that consumed an infusion (looping)
  - lodged_dart.nif    : an infused Ice Shard stuck in an enemy, charging until it bursts
  - aura_*.nif         : a Persistent Buff being switched on, one look per gem family
  - meta_flash.nif     : a meta gem casting its spell by itself
  - iron_shards.nif    : one set of steel shards circling the player while Iron Ward holds damage (looping)
  - iron_nova.nif      : Iron Ward releasing it, radius 100
  - arctic_shards.nif  : one set of ice circling the player for a stage of Arctic Armour (looping)
  - arctic_burst.nif   : Arctic Armour's spikes shooting from the chest along +Y
  - renewal.nif        : Time of Need restoring life
  - banner_plant.nif   : War Banner being driven into the ground, radius 100
  - banner_pole.nif    : the banner standing there, its cloth rippling (looping)
  - banner_ground.nif  : the edge of its reach, radius 100 (looping)
  - banner_*_defiance.nif, banner_*_dread.nif : the same three for the other two banners, each with its own cloth, emblem and light
  - mark_sigil.nif     : Sniper's Mark over an enemy's head (looping)
  - mark_burst.nif     : a critical hit spending that mark
  - offering_raise.nif : the bones of Soul Offering breaking out of the ground
  - offering_spike.nif : the bones standing through the minion (looping)
  - ravenous_swarm.nif : three banks of flying insects, origin at mid-height (looping)
  - skeletal_storm_mage.nif : storm caster, feet at the origin (looping)
  - pounce_wolf.nif    : crouching companion, facing +Y (looping)
  - pounce_spirit.nif  : the spirit of a wolf in mid-leap, facing +Y (looping)
  - wolf_rise.nif      : cold mist where a wolf steps out of the ground
  - pain_offering_spike.nif : inward hooks and a pulsing core (looping)
  - forge_hammer.nif   : hot steel hammer, impact face at ground level (looping)
  - earthen_pillar.nif : broken strata left by Earthshatter (looping)
  - offering_break.nif : the bones giving way
  - offering_aura.nif  : the buff on the caster (looping)
  - tailwind.nif       : gaining a stack of Tailwind
  - fragment_shot.nif  : Fragmentation Rounds leaving the crossbow along +Y
  - fragment_shatter.nif : a fragment spending a freeze, radius 100
  - cyclone_wind.nif   : wind and dust around a Cyclone, radius 100 (looping)
  - cyclone_steel.nif, cyclone_fire.nif, cyclone_cold.nif, cyclone_lightning.nif : the trail behind the blade, whose tip is on +X at radius 100 (looping)
  - cyclone_*_low.nif  : each of these four lying flat, for first person
  - cyclone_*_end.nif  : each of these nine fading out once

All geometry and animation keyframes are procedurally generated from scratch and
reference only vanilla Skyrim effect DDS paths (Skyrim - Textures5.bsa).
"""
from __future__ import annotations

import argparse
import json
import math
import random
import re
import struct
from collections import defaultdict
from dataclasses import dataclass, replace
from functools import partial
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

SLSF2_ZBUFFER_WRITE = 1 << 0
SLSF2_DOUBLE_SIDED = 1 << 4
SLSF2_VERTEX_COLORS = 1 << 5
SLSF2_EFFECT_LIGHTING = 1 << 30
# BSLightingShaderProperty: the sets that the rocks, the steel and the spell ice of the game carry.
LIT1_CASTS = 1 << 9
LIT1_BASE = 1 << 0 | 1 << 8 | LIT1_CASTS | 1 << 25  # specular, receive and cast shadows, remappable textures
LIT1_VERTEX_ALPHA = 1 << 3
LIT1_ENV_MAP = 1 << 7
LIT1_OWN_EMIT = 1 << 22
LIT2_ENV_FADE = 1 << 15
LIT2_RIM_AND_BACK = 1 << 26 | 1 << 27

# NiAlphaProperty: EnableBlend(1) | SrcAlpha(6<<1) | One(0<<5) | TestOff(0) | bit12(0x1000) -> additive
ALPHA_FLAGS_ADDITIVE = 0x100D
# EnableBlend(1) | SrcAlpha(6<<1) | InvSrcAlpha(7<<5) | bit12(0x1000), as the base game's dust uses
ALPHA_FLAGS_BLEND = 0x10ED
# Drawn like any other object, but only where the alpha is above the threshold: a body that crumbles away still takes light and shadow.
ALPHA_FLAGS_TEST = 0x12EC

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
LIT_VAR_REFRACTION, LIT_VAR_ALPHA = 0, 12  # LightingShaderControlledVariable, the counterpart for BSLightingShaderProperty

# The material that bends the picture behind it, as on the sphere of the game's own shoutareaexplosion01.nif: vertex alpha, shadows, refraction
# in two kinds, own emittance, remappable textures and depth test. It is drawn without an alpha property.
WARP1, WARP2 = 0x82418308, 0x00008020
WARP_TEXTURE = r"textures\effects\DarkSwirlsInvert_n.dds"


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
        falloff: tuple[float, float, float, float] = (1.0, 0.0, 1.0, 0.0),
        lighting_influence: int = 0,
    ) -> bytes:
        return b"".join([
            struct.pack("<iIi", -1, 0, controller),
            struct.pack("<II", slsf1, slsf2),
            struct.pack("<2f", *uv_offset),
            struct.pack("<2f", *uv_scale),
            pack_sized_string(source_texture),
            struct.pack("<4B", 3, lighting_influence, 0, 0),  # WrapS_WrapT, lightingInfluence, envMapMinLOD=0, unk=0
            struct.pack("<4f", *falloff),  # start/stop cosine, start/stop opacity
            struct.pack("<4f", *base_color),
            struct.pack("<ff", base_color_scale, soft_falloff_depth),
            pack_sized_string(greyscale_texture),
        ])

    def add_effect_shader(self, **kwargs) -> int:
        return self.add_block("BSEffectShaderProperty", self.pack_effect_shader(**kwargs))

    def add_texture_set(self, textures: Sequence[str]) -> int:
        return self.add_block("BSShaderTextureSet", struct.pack("<I", 9) + b"".join(pack_sized_string(t) for t in (*textures, *[""] * (9 - len(textures)))))

    def pack_lit_shader(self, matter: "Matter", texture_set: int, controller: int, *, vertex_alpha: bool) -> bytes:
        """A BSLightingShaderProperty: the material of ordinary objects. The layout and the flag sets are those of the ice, rock and steel of the game."""
        shiny = bool(matter.env)
        slsf1 = SLSF1_ZBUFFER_TEST | (LIT1_BASE if matter.casts else LIT1_BASE & ~LIT1_CASTS) | (LIT1_ENV_MAP if shiny else 0) | (LIT1_OWN_EMIT if matter.glow[3] else 0) | (LIT1_VERTEX_ALPHA if vertex_alpha else 0)
        slsf2 = SLSF2_ZBUFFER_WRITE | SLSF2_VERTEX_COLORS | (LIT2_ENV_FADE if shiny else 0) | (LIT2_RIM_AND_BACK if matter.through else 0)
        return b"".join([
            struct.pack("<Iiii", 1 if shiny else 0, -1, 0, controller),
            struct.pack("<II4f", slsf1, slsf2, 0.0, 0.0, 1.0, 1.0),
            struct.pack("<i4fI", texture_set, *matter.glow, 3),
            struct.pack("<3f", 1.0, 0.0, matter.gloss),
            struct.pack("<4f", *matter.shine),
            struct.pack("<2f", 0.3, matter.rim),
            struct.pack("<f", matter.mirror) if shiny else b"",
        ])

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
        frames: Sequence[tuple[Sequence[float], Sequence[float], Sequence[float]]] = (),
    ) -> int:
        """frames gives the normal, tangent (along V) and bitangent (along U) of each vertex; without it the normals follow from the triangles."""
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
            if frames:
                (nx, ny, nz), (tx, ty, tz), (bx, by, bz) = frames[idx]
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
        lit: bool = False,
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
        return self.add_block("BSLightingShaderPropertyFloatController" if lit else "BSEffectShaderPropertyFloatController", ctrl_payload)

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

    def add_transform_controller(
        self,
        *,
        target_idx: int,
        duration: float,
        loop: bool,
        axis_angles: Sequence[tuple[float, float]] = (),
        position_keys: Sequence[tuple[float, tuple[float, float, float]]] = (),
        scale_keys: Sequence[tuple[float, float]] = (),
        angle_keys: Sequence[tuple[float, tuple[float, float, float]]] = (),
    ) -> int:
        """Any mix of XYZ rotation (start and end angle per axis, or angle_keys for a movement back and forth), translation and scale, all linear."""
        parts = [struct.pack("<I", 1 if axis_angles or angle_keys else 0)]
        if angle_keys:
            parts.append(struct.pack("<I", 4))
            for axis in range(3):
                parts.append(struct.pack("<II", len(angle_keys), 1))
                parts.extend(struct.pack("<ff", time, angles[axis]) for time, angles in angle_keys)
        if axis_angles:
            parts.append(struct.pack("<I", 4))  # XYZ rotation: one key group per axis
            for start, end in axis_angles:
                parts.append(struct.pack("<II4f", 2, 1, 0.0, start, duration, end))
        for keys, layout in ((position_keys, "<f3f"), (scale_keys, "<ff")):
            parts.append(struct.pack("<I", len(keys)))
            if keys:
                parts.append(struct.pack("<I", 1))
                parts.extend(struct.pack(layout, time, *(value if isinstance(value, tuple) else (value,))) for time, value in keys)
        data = self.add_block("NiTransformData", b"".join(parts))
        interp = self.add_block("NiTransformInterpolator", struct.pack("<8Ii", *([0xFF7FFFFF] * 8), data))
        flags = CTRL_ACTIVE_LOOP if loop else CTRL_APPINIT_CLAMP
        return self.add_block("NiTransformController",
                              struct.pack("<iHffffii", -1, flags, 1.0, 0.0, 0.0, duration, target_idx, interp))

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


# ---------------------------------------------------------------------------
# Elemental infusion and Snap models
# ---------------------------------------------------------------------------
GLOW = r"textures\effects\FXGlowSpotLinearAlpha.dds"
SPARKS = r"textures\effects\sparksgrayglow.dds"
SWIRL = r"textures\effects\swirltile.dds"
FLAME = r"textures\effects\firewave01.dds"
FIRE_TILE = r"textures\effects\fxfirescrolltile02.dds"
WISPS = r"textures\effects\magicicewisps.dds"
SHARDS = r"textures\effects\IceShards01.dds"
BOLT = r"textures\effects\fxlightningbolt01.dds"
FIRE_RAMP = r"textures\effects\gradients\GradFireExplosion.dds"
FLAME_RAMP = r"textures\effects\gradients\GradFlame01.dds"
ICE_RAMP = r"textures\effects\gradients\GradIceStorm.dds"
BLUE_RAMP = r"textures\effects\gradients\GradBlueBright.dds"
SHOCK_RAMP = r"textures\effects\gradients\gradshockexplosion.dds"

EMBER = (1.0, 0.42, 0.10)
FROST = (0.42, 0.76, 1.0)
VOLT = (0.60, 0.56, 1.0)
WHITE = (255, 255, 255, 255)
# Opacity at the silhouette and facing the camera: a hollow shell instead of a filled ball.
RIM = (1.0, 0.0, 0.10, 1.0)
HAZE = (1.0, 0.35, 1.0, 0.0)  # The reverse: a round shape that fades out before its edge.
GLANCE = (0.48, 0.16, 0.06, 1.0)  # A flat shape seen along its plane, gone where a camera close to it looks down on it.

Mesh = tuple[list, list]


def scatter(count: int, seed: int) -> list[tuple[float, float, float]]:
    """Deterministic (angle, radius 0..1, extra 0..1) placements spread evenly over a disc."""
    return [
        (i * 2.3999632297 + seed, math.sqrt((i + 0.5) / count), ((i * 37 + seed * 13) % 100) / 100.0)
        for i in range(count)
    ]


def make_flame_tongue(x: float, y: float, z: float, width: float, height: float, yaw: float, phase: float,
                      lean: float = 0.0) -> Mesh:
    """Two crossed upright cards of the scrolling flame column, narrowed and faded towards the tip."""
    verts, tris = [], []
    rows = ((0.0, 0.62, 0), (0.18, 1.0, 235), (0.52, 0.84, 220), (1.0, 0.34, 0))
    for turn in (0.0, math.pi * 0.5):
        ca, sa = math.cos(yaw + turn), math.sin(yaw + turn)
        for t, taper, alpha in rows:
            for side, u in ((-0.5, 0.04), (0.5, 0.96)):
                off = side * width * taper
                bend = lean * height * t * t
                verts.append(((x + ca * off + math.cos(yaw) * bend, y + sa * off + math.sin(yaw) * bend, z + height * t),
                              (u, phase + 0.45 * (1.0 - t)), (int(255 - 70 * t), 255, 255, alpha)))
        b = len(verts) - 2 * len(rows)
        for r in range(len(rows) - 1):
            k = b + 2 * r
            tris += [(k, k + 1, k + 3), (k, k + 3, k + 2)]
    return verts, tris


def make_ground_disc(radius: float, z: float, tile: float, inner: int, middle: int, segments: int = 28,
                     wobble: float = 0.0) -> Mesh:
    """Flat disc with planar UVs. Opacity goes inner -> middle -> 0 at the rim."""
    verts = [((0.0, 0.0, z), (0.0, 0.0), (255, 255, 255, inner))]
    tris = []
    rings = ((0.45, (inner + middle) // 2), (0.82, middle), (1.0, 0))
    for part, alpha in rings:
        for i in range(segments):
            a = i / segments * 2.0 * math.pi
            r = radius * part * (1.0 + wobble * math.sin(a * 5.0 + part * 9.0) * part)
            x, y = r * math.cos(a), r * math.sin(a)
            verts.append(((x, y, z), (x / radius * tile * 0.5, y / radius * tile * 0.5), (255, 255, 255, alpha)))
    for i in range(segments):
        n = (i + 1) % segments
        tris.append((0, 1 + i, 1 + n))
        for ring in range(len(rings) - 1):
            a0, a1 = 1 + ring * segments + i, 1 + ring * segments + n
            tris += [(a0, a0 + segments, a1 + segments), (a0, a1 + segments, a1)]
    return verts, tris


def make_glow_cards(width: float, height: float, z: float, alpha: int = 255) -> Mesh:
    """Two crossed upright cards showing a soft round glow from every side."""
    verts, tris = [], []
    for ca, sa in ((1.0, 0.0), (0.0, 1.0)):
        b = len(verts)
        for sx, sz, u, v in ((-0.5, -0.5, 0.0, 1.0), (0.5, -0.5, 1.0, 1.0), (0.5, 0.5, 1.0, 0.0), (-0.5, 0.5, 0.0, 0.0)):
            verts.append(((ca * sx * width, sa * sx * width, z + sz * height), (u, v), (255, 255, 255, alpha)))
        tris += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
    return verts, tris


def make_crystal(base: tuple[float, float, float], axis: tuple[float, float, float], length: float, width: float) -> Mesh:
    """A pointed six-sided crystal with alternating bright and dark faces, so its shape reads without lighting."""
    d = normalize3(axis)
    side = normalize3(cross3(d, (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)))
    up = cross3(side, d)
    verts, tris = [], []

    def point(along: float, around: int, r: float) -> tuple[float, float, float]:
        a = around / 6.0 * 2.0 * math.pi
        return tuple(base[k] + d[k] * along * length + (side[k] * math.cos(a) + up[k] * math.sin(a)) * r for k in range(3))

    for i in range(6):
        lit = (255, 120, 205, 95, 230, 150)[i]
        for corners in (((0.0, i, 0.0), (0.30, i, width), (0.30, i + 1, width)),
                        ((1.0, i, 0.0), (0.30, i + 1, width), (0.30, i, width))):
            b = len(verts)
            for along, around, r in corners:
                fade = 90 if along == 0.0 else 255
                verts.append((point(along, around, r), (0.5, 0.5), (lit, lit, 255, fade)))
            tris.append((b, b + 1, b + 2))
    return verts, tris


def merged(meshes: Sequence[Mesh]) -> Mesh:
    verts, tris = [], []
    for v, t in meshes:
        base = len(verts)
        verts += v
        tris += [(a + base, b + base, c + base) for a, b, c in t]
    return verts, tris


@dataclass(frozen=True)
class Matter:
    """What a solid body is made of. It is lit like the objects around it, with textures the game already has.

    tile is how many units one picture covers, tall its height to its width, area the part of the picture to stay in. paint is how much of the light and
    dark painted on the vertices remains, hue how much of their colour, tone the colour on top. glow is light of its own
    (colour, strength), shine the highlight (colour, strength), mirror the strength of the reflection env. through marks ice,
    which light shines through at the edges and from behind. clear is above 0 for ice that shows what is behind it: the
    alpha painted on the vertices, times clear, counts, and a fade thins it out as a whole. casts is off for things too thin
    for the shadow map, which turns their shadow into square black patches.
    """
    diffuse: str
    normal: str
    tile: float
    tall: float = 1.0
    env: str = ""
    through: str = ""
    area: tuple[float, float, float, float] | None = None
    paint: float = 0.45
    hue: float = 0.35
    level: float = 0.86
    tone: tuple[float, float, float] = (1.0, 1.0, 1.0)
    glow: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)
    gloss: float = 60.0
    shine: tuple[float, float, float, float] = (0.4, 0.4, 0.4, 0.6)
    rim: float = 2.0
    mirror: float = 1.0
    clear: float = 0.0
    casts: bool = True


ICE_MATTER = Matter(r"textures\effects\FXWhite.dds", r"textures\effects\GlacierSlabSmall_n.dds", 64.0, env=r"textures\cubemaps\ShinyContrast_e.dds",
             through=r"textures\effects\IceSpellBacklight.dds", paint=1.0, hue=1.0, level=0.0, tone=(0.42, 0.54, 0.66), glow=(0.46, 0.70, 1.0, 0.20),
             gloss=500.0, shine=(0.90, 0.95, 1.0, 2.0), rim=3.0, mirror=0.9, clear=0.72)
# Ice thick enough to have cracks and dirt in it: the pillars of a wall, a comet, the core of a bomb.
GLACIER_MATTER = Matter(r"textures\landscape\GlacierSlab.dds", r"textures\landscape\GlacierSlab_n.dds", 74.0, env=r"textures\cubemaps\ShinyContrast_e.dds",
                        through=r"textures\landscape\GlacierSubSurface.dds", paint=0.40, hue=0.15, level=1.0, glow=(0.80, 0.92, 1.0, 0.55), gloss=300.0, shine=(0.80, 0.86, 0.92, 1.2), rim=3.0, mirror=0.8)
# Clear ice: dark where it is thick, see-through towards the tips. The colour is all in the paint (make_clear). Drawn by add_ice, which lights up its edges.
# The paint stays dark on purpose. The noon sun is several times brighter than white paint can take, and a pale body burns out to a flat white lump (compared in game, 2026-12-31).
# It leaves out through for the same reason: with the sun behind it, light let through turns the whole piece white (compared in game, 2026-12-31).
CLEAR_ICE = Matter(r"textures\effects\FXWhite.dds", r"textures\effects\GlacierSlabSmall_n.dds", 46.0, env=r"textures\cubemaps\ShinyContrast_e.dds",
                   paint=1.0, hue=1.0, level=0.0, glow=(0.46, 0.70, 1.0, 0.20), gloss=500.0, shine=(0.90, 0.95, 1.0, 2.2), rim=3.0, mirror=0.8, clear=1.0)
STONE_MATTER = Matter(r"textures\landscape\mountains\MountainSlab02.dds", r"textures\landscape\mountains\MountainSlab02_N.dds", 120.0,
               gloss=187.0, shine=(0.37, 0.37, 0.37, 1.0), hue=0.25)
EARTH_MATTER = Matter(r"textures\landscape\dirtcliffs\DirtCliffs01.dds", r"textures\landscape\dirtcliffs\DirtCliffs01_n.dds", 110.0, hue=0.20, gloss=30.0, shine=(0.3, 0.3, 0.3, 0.4))
BARK_MATTER = Matter(r"textures\landscape\trees\TreePineForestBarkComp.dds", r"textures\landscape\trees\TreePineForestBarkComp_n.dds", 26.0, tall=4.0, hue=0.30, level=0.92,
              gloss=30.0, shine=(0.3, 0.32, 0.26, 0.5))
STEEL_MATTER = Matter(r"textures\clutter\ingotsteel01.dds", r"textures\dlc01\clutter\shinymetallight01_n.dds", 70.0, env=r"textures\cubemaps\ShinyDull_e.dds", area=(0.49, 0.25, 0.70, 0.77),
                      hue=0.75, level=0.62, gloss=80.0, shine=(1.0, 1.0, 1.0, 1.0), mirror=0.9)
# Armour that has lain about for years: the same steel, dull and dark.
WORN_STEEL = replace(STEEL_MATTER, level=0.40, hue=0.8, gloss=40.0, shine=(0.7, 0.64, 0.56, 0.6), mirror=0.45)
RUST_MATTER = Matter(r"textures\dlc01\clutter\RustMetal.dds", r"textures\dlc01\clutter\RustMetal_n.dds", 70.0, env=r"textures\cubemaps\ShinyDull_e.dds", area=(0.02, 0.02, 0.82, 0.96),
              hue=0.25, level=0.95, gloss=60.0, shine=(0.8, 0.76, 0.7, 0.8), mirror=0.5)
DRY_BONE_MATTER = Matter(r"textures\actors\skeleton\skeleton.dds", r"textures\actors\skeleton\skeleton_n.dds", 40.0, area=(0.56, 0.03, 0.84, 0.10), hue=0.25, level=0.95, gloss=40.0)
# Small things of several colours: the paint is their colour, the scene gives the light.
PAINTED_MATTER = Matter(r"textures\effects\FXWhite.dds", r"textures\dlc01\clutter\shinymetallight01_n.dds", 90.0, paint=0.7, hue=1.0, level=0.0, gloss=40.0, shine=(0.4, 0.4, 0.4, 0.4))
ARROW_MATTER = replace(PAINTED_MATTER, casts=False)
CLOTH_MATTER = Matter(r"textures\effects\FXWhite.dds", r"textures\clutter\ruins\ruinslinen01_n.dds", 34.0, area=(0.18, 0.58, 0.60, 0.92), paint=0.7, hue=1.0, level=0.0, gloss=20.0, shine=(0.2, 0.2, 0.2, 0.3))
PETAL_MATTER = Matter(r"textures\effects\FXWhite.dds", r"textures\default_n.dds", 40.0, paint=0.7, hue=0.9, level=0.72, glow=(1.0, 0.72, 0.40, 0.18), gloss=20.0, shine=(0.4, 0.36, 0.3, 0.3))
FUR_MATTER = Matter(r"textures\actors\wolf\wolf.dds", r"textures\actors\wolf\wolf_n.dds", 46.0, area=(0.12, 0.10, 0.74, 0.30), hue=0.7, level=1.0, glow=(0.62, 0.74, 1.0, 0.45), gloss=20.0, shine=(0.4, 0.45, 0.5, 0.5), rim=3.0)


def embodied(mesh: Mesh, matter: Matter, *, crumbles: bool) -> tuple[Mesh, list[tuple[Sequence[float], Sequence[float], Sequence[float]]]]:
    """The mesh ready for the light of the scene: every face turned outwards, the texture laid on from the side each face looks to, the painted shade reduced.

    With crumbles every separate piece gets its own alpha, so that the pieces of a fading layer vanish one after another.
    """
    points: dict[tuple[int, int, int], int] = {}
    place = [points.setdefault(tuple(round(c * 200.0) for c in p), len(points)) for p, _, _ in mesh[0]]
    tris = [t for t in mesh[1] if len({place[i] for i in t}) == 3]
    edges: dict[tuple[int, int], list[int]] = defaultdict(list)
    for n, t in enumerate(tris):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edges[tuple(sorted((place[t[a]], place[t[b]])))].append(n)
    turned, piece, pieces = [False] * len(tris), [-1] * len(tris), []
    for first in range(len(tris)):
        if piece[first] >= 0:
            continue
        piece[first] = len(pieces)
        body, todo = [first], [first]
        while todo:
            n = todo.pop()
            for a, b in ((0, 1), (1, 2), (2, 0)):
                p, q = place[tris[n][a]], place[tris[n][b]]
                shared = edges[tuple(sorted((p, q)))]
                if len(shared) != 2:
                    continue
                other = shared[0] if shared[1] == n else shared[1]
                if piece[other] >= 0:
                    continue
                o = [place[i] for i in tris[other]]
                same_way = (p, q) in ((o[0], o[1]), (o[1], o[2]), (o[2], o[0]))
                turned[other] = turned[n] != same_way
                piece[other] = len(pieces)
                body.append(other)
                todo.append(other)
        corners = [mesh[0][i][0] for n in body for i in tris[n]]
        middle = tuple(sum(p[k] for p in corners) / len(corners) for k in range(3))
        volume = 0.0
        for n in body:
            a, b, c = (tuple(mesh[0][i][0][k] - middle[k] for k in range(3)) for i in tris[n])
            volume += sum(x * y for x, y in zip(a, cross3(b, c))) * (-1.0 if turned[n] else 1.0)
        if volume < 0.0:
            for n in body:
                turned[n] = not turned[n]
        pieces.append(body)
    tris = [(t[0], t[2], t[1]) if flip else t for t, flip in zip(tris, turned)]

    normals = [[0.0, 0.0, 0.0] for _ in mesh[0]]
    faces = []
    for t in tris:
        p0, p1, p2 = (mesh[0][i][0] for i in t)
        n = cross3(tuple(b - a for a, b in zip(p0, p1)), tuple(b - a for a, b in zip(p0, p2)))
        faces.append(n)
        for i in t:
            for k in range(3):
                normals[i][k] += n[k]
    light = [(0.30 * r + 0.55 * g + 0.15 * b) / 255.0 for _, _, (r, g, b, _) in mesh[0]]
    mean = max(0.02, sum(light) / max(1, len(light)))

    def colour(i: int, alpha: float) -> tuple[int, int, int, int]:
        c4 = mesh[0][i][2]
        peak = max(1, *c4[:3])
        # level 0 keeps the brightness that was painted.
        bright = (max(light[i], 0.02) / mean) ** matter.paint * (matter.level or min(1.0, 1.15 * mean ** 0.8))
        tint = tuple((1.0 + (c / peak - 1.0) * matter.hue) * tone * bright for c, tone in zip(c4[:3], matter.tone))
        return (*(max(0, min(255, round(255.0 * c))) for c in tint), round(c4[3] * alpha * matter.clear if matter.clear else 255.0 * alpha))

    verts: list = []
    frames: list = []
    out: list[tuple[int, int, int]] = []
    for number, body in enumerate(pieces):
        shift, alpha = ((number * 0.618) % 1.0, (number * 0.414) % 1.0), 1.0 - 0.55 * ((number * 0.755) % 1.0) if crumbles else 1.0
        known: dict[tuple[int, int], int] = {}
        for n in body:
            face = faces[n]
            axis = max(range(3), key=lambda k: abs(face[k]))
            corner = []
            for i in tris[n]:
                at = known.get((i, axis))
                if at is None:
                    p = mesh[0][i][0]
                    along_u, along_v = ((0.0, 1.0, 0.0), (0.0, 0.0, -1.0)) if axis == 0 else ((1.0, 0.0, 0.0), (0.0, 0.0, -1.0)) if axis == 1 else ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0))
                    uv = [sum(a * b for a, b in zip(p, way)) / size + move for way, size, move in zip((along_u, along_v), (matter.tile, matter.tile * matter.tall), shift)]
                    if matter.area:  # Back and forth inside the part of the picture that shows the material.
                        u0, v0, u1, v1 = matter.area
                        uv = [low + (high - low) * abs((c % 2.0) - 1.0) for c, low, high in zip(uv, (u0, v0), (u1, v1))]
                    normal = normalize3(tuple(normals[i]))
                    flat = [normalize3(tuple(w - normal[k] * sum(a * b for a, b in zip(way, normal)) for k, w in enumerate(way))) for way in (along_v, along_u)]
                    at = known[(i, axis)] = len(verts)
                    verts.append((p, tuple(uv), colour(i, alpha)))
                    frames.append((normal, *flat))
                corner.append(at)
            out.append(tuple(corner))
    return (verts, out), frames


def stepped(keys: Sequence[tuple[float, float]], duration: float) -> list[tuple[float, float]]:
    """Linear keys that hold each value until the next one. The jump takes 20 microseconds, so that no drawn frame falls into it."""
    out = [keys[0]]
    for time, value in keys[1:]:
        if value != out[-1][1]:
            out += [(time - 2e-5, out[-1][1]), (time, value)]
    return [*out, (duration, out[-1][1])] if out[-1][0] < duration else out


def lerp_keys(keys: Sequence[tuple[float, float]], time: float) -> float:
    """The value of linear keys at a time."""
    for (t0, a), (t1, b) in zip(keys, keys[1:]):
        if time <= t1:
            return a + (b - a) * max(0.0, time - t0) / (t1 - t0)
    return keys[-1][1]


class EffectModel:
    """Animated layers under one root. A looping model repeats each layer over its own duration; the others play once."""

    def __init__(self, name: str, *, loop: bool, size: float = 1.0) -> None:
        self.name = name
        self.loop = loop
        self.size = size
        self.nb = NifBuilder()
        self.root = self.nb.reserve("BSFadeNode")
        self.extra = [self.nb.add_bsx_flags()]
        self.alpha = self.nb.add_alpha_property()
        self.blend = -1
        self.test = -1
        self.textures: dict[Matter, int] = {}
        self.nodes: list[int] = []
        self.length = 0.0

    def layer(self, label: str, mesh: Mesh, texture: str, *, duration: float, strength: float, ramp: str = "", row: float = 0.6,
              tint: tuple[float, float, float] = (1.0, 1.0, 1.0), alpha: Sequence[tuple[float, float]] = (),
              scroll: tuple[int, float] | None = None, spin: tuple[float, float, float] | None = None,
              start: tuple[float, float, float] = (0.0, 0.0, 0.0), scale: Sequence[tuple[float, float]] = (),
              move: Sequence[tuple[float, tuple[float, float, float]]] = (),
              at: tuple[float, float, float] = (0.0, 0.0, 0.0), rim: bool = False, haze: bool = False, glance: bool = False, soft: float = 0.0,
              cover: bool = False, solid: bool = False, lit: float = 1.0, one_sided: bool = False,
              sway: Sequence[tuple[float, tuple[float, float, float]]] = (), carry: Sequence[int] = (), size: float = 1.0,
              cells: Sequence[tuple[float, tuple[float, float]]] = ()) -> int:
        """ramp + row pick the colour from a gradient texture (row = its V); without a ramp the texture is tinted.

        scroll is (shader variable, distance over the duration), spin the turns around x/y/z, start the initial angles.
        soft is the depth over which the layer fades out where it runs into a body or the floor.
        Layers glow by default. cover makes one hide what is behind it and take the light of the scene, for dust and
        wood; solid also writes depth, so a closed body hides its own far side. lit is how far the light of the scene
        colours such a layer; what is left keeps its own colour in the dark. one_sided hides the back of its triangles.
        sway turns the layer back and forth: angles around x/y/z at each time. carry hangs earlier layers, by the number
        their call returned, from this one, so that they move with it. size is a fixed scale, for a part the runtime grows.
        cells plays a sheet of frames: from each time on, the texture is moved by that (u, v), all at once.
        """
        nb = self.nb
        if (cover or solid) and self.blend < 0:
            self.blend = nb.add_alpha_property(ALPHA_FLAGS_BLEND)
        self.length = max(self.length, duration)
        shader = nb.reserve("BSEffectShaderProperty")
        chain = -1
        tracks = [(SHADER_VAR_ALPHA_MULT, alpha)]
        if scroll:
            tracks.append((scroll[0], [(0.0, 0.0), (duration, scroll[1])]))
        if cells:
            tracks += [(variable, stepped([(time, spot[axis]) for time, spot in cells], duration)) for axis, variable in enumerate((SHADER_VAR_U_OFFSET, SHADER_VAR_V_OFFSET))]
        for variable, keys in tracks:
            if keys:
                chain = nb.add_shader_float_controller(target_shader_idx=shader, variable=variable, duration=duration,
                                                       keys=keys, loop=self.loop, next_controller=chain)
        flags = SLSF1_ZBUFFER_TEST | (SLSF1_GREYSCALE_TO_PALETTE if ramp else 0) | (SLSF1_USE_FALLOFF if rim or haze or glance else 0) | (
            SLSF1_SOFT_EFFECT if soft else 0)
        nb.set_block(shader, "BSEffectShaderProperty", nb.pack_effect_shader(
            source_texture=texture, greyscale_texture=ramp,
            base_color=(*((row, row, row) if ramp else tint), alpha[0][1] if alpha else 1.0),
            base_color_scale=strength, slsf1=flags, controller=chain, falloff=RIM if rim else HAZE if haze else GLANCE if glance else (1.0, 0.0, 1.0, 0.0),
            soft_falloff_depth=soft or 1.0, lighting_influence=round(255 * lit) if cover or solid else 0,
            slsf2=(0 if one_sided else SLSF2_DOUBLE_SIDED) | SLSF2_VERTEX_COLORS | (SLSF2_EFFECT_LIGHTING if cover or solid else 0) | (
                SLSF2_ZBUFFER_WRITE if solid else 0)))
        if any(start) and not spin:
            turn = rot_matrix_xyz(*start)
            mesh = ([(tuple(sum(turn[3 * r + c] * p[c] for c in range(3)) for r in range(3)), uv, c4) for p, uv, c4 in mesh[0]], mesh[1])
        shape = nb.add_trishape(f"{self.name}{label}", *mesh, shader_idx=shader,
                                alpha_idx=self.blend if cover or solid else self.alpha)
        return self.hold(label, shape, duration=duration, spin=spin, start=start, scale=scale, move=move, at=at, sway=sway, carry=carry, size=size)

    def body(self, label: str, mesh: Mesh, matter: Matter, *, duration: float, alpha: Sequence[tuple[float, float]] = (),
             spin: tuple[float, float, float] | None = None, start: tuple[float, float, float] = (0.0, 0.0, 0.0), scale: Sequence[tuple[float, float]] = (),
             move: Sequence[tuple[float, tuple[float, float, float]]] = (), at: tuple[float, float, float] = (0.0, 0.0, 0.0),
             sway: Sequence[tuple[float, tuple[float, float, float]]] = (), carry: Sequence[int] = ()) -> int:
        """A real object of that material, which the scene lights and shadows. The rest works as for layer; a fade takes its pieces away one after another, unless the material is clear."""
        nb = self.nb
        self.length = max(self.length, duration)
        fades = any(level < 0.999 for _, level in alpha)
        if any(start) and not spin:
            turn = rot_matrix_xyz(*start)
            mesh = ([(tuple(sum(turn[3 * r + c] * p[c] for c in range(3)) for r in range(3)), uv, c4) for p, uv, c4 in mesh[0]], mesh[1])
        mesh, frames = embodied(mesh, matter, crumbles=fades and not matter.clear)
        if matter.clear and self.blend < 0:
            self.blend = nb.add_alpha_property(ALPHA_FLAGS_BLEND)
        if fades and not matter.clear and self.test < 0:
            self.test = nb.add_alpha_property(ALPHA_FLAGS_TEST, 110)
        textures = self.textures.get(matter)
        if textures is None:
            textures = self.textures[matter] = nb.add_texture_set((matter.diffuse, matter.normal, matter.through, "", matter.env, "", "", matter.through))
        shader = nb.reserve("BSLightingShaderProperty")
        controller = nb.add_shader_float_controller(target_shader_idx=shader, variable=LIT_VAR_ALPHA, duration=duration, keys=alpha, loop=self.loop, lit=True) if fades else -1
        nb.set_block(shader, "BSLightingShaderProperty", nb.pack_lit_shader(matter, textures, controller, vertex_alpha=fades or matter.clear))
        shape = nb.add_trishape(f"{self.name}{label}", *mesh, shader_idx=shader, alpha_idx=self.blend if matter.clear else self.test if fades else -1, frames=frames)
        return self.hold(label, shape, duration=duration, spin=spin, start=start, scale=scale, move=move, at=at, sway=sway, carry=carry)

    def warp(self, label: str, mesh: Mesh, *, duration: float, strength: Sequence[tuple[float, float]], scale: Sequence[tuple[float, float]] = (),
             at: tuple[float, float, float] = (0.0, 0.0, 0.0)) -> int:
        """Hot air: the shape itself is not seen, but the picture behind it is bent by strength (0.6 is a strong shock wave)."""
        nb = self.nb
        self.length = max(self.length, duration)
        shader = nb.reserve("BSLightingShaderProperty")
        controller = nb.add_shader_float_controller(target_shader_idx=shader, variable=LIT_VAR_REFRACTION, duration=duration, keys=strength, loop=self.loop, lit=True)
        nb.set_block(shader, "BSLightingShaderProperty", b"".join([
            struct.pack("<Iiii", 0, -1, 0, controller),
            struct.pack("<II4f", WARP1, WARP2, 0.0, 0.0, 1.0, 1.0),
            struct.pack("<i4fI", nb.add_texture_set((WARP_TEXTURE, WARP_TEXTURE)), 0.0, 0.0, 0.0, 1.0, 3),
            struct.pack("<3f", 1.0, strength[0][1], 80.0),
            struct.pack("<4f", 1.0, 1.0, 1.0, 1.0),
            struct.pack("<2f", 0.3, 2.0)]))
        shape = nb.add_trishape(f"{self.name}{label}", *mesh, shader_idx=shader, alpha_idx=-1)
        return self.hold(label, shape, duration=duration, spin=None, start=(0.0, 0.0, 0.0), scale=scale, move=(), at=at, sway=(), carry=())

    def hold(self, label: str, shape: int, *, duration: float, spin, start, scale, move, at, sway, carry, size: float = 1.0) -> int:
        """Hangs a finished shape from a node of its own, which carries the movement."""
        nb = self.nb
        node = nb.reserve("NiNode")
        controller = -1
        if spin or scale or move or sway:
            controller = nb.add_transform_controller(
                target_idx=node, duration=duration, loop=self.loop, scale_keys=scale, position_keys=move, angle_keys=sway,
                axis_angles=[(a, a + turns * 2.0 * math.pi) for a, turns in zip(start, spin)] if spin else ())
        nb.set_block(node, "NiNode", nb.pack_node(
            f"{self.name}{label}Node", flags=0x0000000E, controller=controller, children=[shape, *carry],
            translation=move[0][1] if move else at, scale=scale[0][1] if scale else size))
        self.nodes = [*(n for n in self.nodes if n not in carry), node]
        return node

    def face_camera(self, label: str, layers: Sequence[int], at: tuple[float, float, float] = (0.0, 0.0, 0.0)) -> None:
        """Keeps earlier layers, by the number their call returned, turned to the camera: their +X is its right, +Y its up."""
        node = self.nb.pack_node(f"{self.name}{label}", flags=0x1008000E, translation=at, children=layers)
        self.nodes = [*(n for n in self.nodes if n not in layers), self.nb.add_block("NiBillboardNode", node + struct.pack("<H", 2))]  # 2: rigid

    def build(self) -> bytes:
        nb = self.nb
        if not self.loop:
            self.extra.append(nb.add_text_keys("NiTextKeyED001", [(0.0, "start"), (self.length, "end")]))
        # The game sets the scale of the root itself, so a model drawn at radius 100 but used at another one is scaled below it.
        nodes = self.nodes if self.size == 1.0 else [nb.add_block("NiNode", nb.pack_node(f"{self.name}Size", flags=0x0000000E, scale=self.size, children=self.nodes))]
        nb.set_block(self.root, "BSFadeNode", nb.pack_node(f"{self.name}Root", extra_data=self.extra, children=nodes))
        return nb.build()


def pulse(duration: float, low: float, high: float) -> list[tuple[float, float]]:
    return [(0.0, low), (duration * 0.5, high), (duration, low)]


def add_rising_motes(model: EffectModel, *, tint, count: int, radius: float, height: float, size: float, duration: float, seed: int) -> None:
    """Two alternating sheets of motes that drift up and fade in and out, so the loop has no visible seam."""
    for part in range(2):
        cards = make_orbiting_sparks(count=count, r_min=radius * 0.25, r_max=radius, size=size, color=WHITE, seed=seed + part * 5)
        flat = [((x, y, z * 0.35), uv, c) for (x, y, z), uv, c in cards[0]]
        length = duration * (1.0 if part == 0 else 0.73)
        model.layer(f"Motes{part}", (flat, cards[1]), SPARKS, duration=length, strength=2.6, tint=tint,
                    alpha=[(0.0, 0.0), (length * 0.25, 1.0), (length * 0.6, 0.8), (length, 0.0)],
                    move=[(0.0, (0.0, 0.0, height * 0.1)), (length, (0.0, 0.0, height))])


def build_remnant(kind: str) -> bytes:
    """An infusion remnant waiting on the ground: a floating core, a ground halo and a tall faint light to spot it by."""
    model = EffectModel(f"Remnant{kind}", loop=True)
    tint = {"Fire": EMBER, "Cold": (0.60, 0.74, 1.0), "Lightning": VOLT}[kind]
    # The halo and the light column use the glow texture once across the mesh.
    model.layer("Halo", make_impact_disc(58.0, 2.0), GLOW, duration=1.6, strength=0.95, tint=tint, alpha=pulse(1.6, 0.60, 0.95))
    model.layer("Beam", make_glow_cards(26.0, 230.0, 92.0), GLOW, duration=2.4, soft=14.0, strength=0.70, tint=tint, alpha=pulse(2.4, 0.38, 0.62))
    ring = make_expanding_ring(38.0, 46.0, segments=40, z_height=2.5, jagged_outer=1.0, uv_repeats=6.0,
                               c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    core = (0.0, 0.0, 40.0)
    if kind == "Fire":
        model.layer("Ring", ring, SWIRL, duration=3.0, strength=2.0, ramp=FIRE_RAMP, row=0.42, spin=(0.0, 0.0, 1.0))
        model.layer("Core", make_uv_sphere(11.0, 10, 14, WHITE, (2.0, 1.0), 1.2), FIRE_TILE, duration=1.2, strength=1.5,
                    ramp=FIRE_RAMP, row=0.52, scroll=(SHADER_VAR_V_OFFSET, 1.0), at=core)
        model.layer("Heart", make_glow_cards(58.0, 58.0, 0.0), GLOW, duration=0.9, soft=14.0, strength=0.80, tint=(1.0, 0.42, 0.10),
                    alpha=pulse(0.9, 0.75, 1.0), at=core)
        flames = merged([make_flame_tongue(0.0, 0.0, -14.0, 36.0, 74.0, 0.4, 0.0),
                         make_flame_tongue(5.0, 3.0, -12.0, 26.0, 52.0, 1.3, 0.37)])
        model.layer("Flames", flames, FLAME, duration=0.95, strength=1.25, ramp=FLAME_RAMP, row=0.55,
                    scroll=(SHADER_VAR_V_OFFSET, 1.0), at=core)
        add_rising_motes(model, tint=(1.0, 0.56, 0.18), count=9, radius=26.0, height=120.0, size=4.6, duration=1.7, seed=3)
    elif kind == "Cold":
        model.layer("Ring", ring, SWIRL, duration=3.6, strength=2.0, ramp=ICE_RAMP, row=0.80, spin=(0.0, 0.0, -1.0))
        # One rough crystal, dark and heavy, with cold light round it. The light stays pale, because added blue on blue turns to turquoise.
        model.body("Crystal", merged([make_hewn((0.0, 0.0, -27.0), (0.05, 0.02, 1.0), 56.0, 12.5, GEM, 5, sides=7, rough=0.24, bend=0.10),
                                      make_hewn((7.5, 3.0, -21.0), (0.34, 0.14, 1.0), 27.0, 5.6, GEM, 9, sides=6, rough=0.26, bend=0.10),
                                      make_hewn((-6.5, -5.0, -23.0), (-0.30, -0.24, 1.0), 22.0, 5.0, GEM, 12, sides=6, rough=0.26, bend=0.10)]),
                   GLACIER_MATTER, duration=12.0, alpha=[(0.0, 1.0), (12.0, 1.0)], spin=(0.0, 0.0, 1.0), at=core)
        model.layer("Heart", make_glow_cards(70.0, 84.0, 0.0), GLOW, duration=2.0, soft=14.0, strength=0.55, tint=(0.52, 0.66, 0.96), alpha=pulse(2.0, 0.35, 0.60), at=core)
        model.layer("Mist", make_wisp_cards_ring(4, 15.0, 58.0, -14.0, WHITE), WISPS, duration=6.0, strength=1.9, ramp=ICE_RAMP, row=0.72,
                    spin=(0.0, 0.0, -1.0), at=core)
        add_rising_motes(model, tint=(0.70, 0.90, 1.0), count=9, radius=30.0, height=84.0, size=3.8, duration=2.6, seed=7)
    else:
        model.layer("Ring", ring, SWIRL, duration=2.2, strength=1.9, ramp=SHOCK_RAMP, row=0.66, spin=(0.0, 0.0, 1.0))
        model.layer("Core", make_uv_sphere(9.0, 10, 14, WHITE, (2.0, 1.0), 1.0), SWIRL, duration=0.7, strength=1.7, tint=(0.66, 0.58, 1.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0), at=core)
        model.layer("Heart", make_glow_cards(62.0, 62.0, 0.0), GLOW, duration=0.36, soft=14.0, strength=1.0, tint=VOLT, alpha=pulse(0.36, 0.62, 1.0), at=core)
        for i, (radius, tilt, spin, length) in enumerate(((17.0, (0.5, 0.0, 0.0), (0.0, 0.0, 1.0), 0.9),
                                                          (20.0, (1.3, 0.4, 0.0), (0.0, 1.0, 0.0), 1.3))):
            model.layer(f"Orbit{i}", make_jagged_ring(radius, 9.0, 30, 2.6, i + 2, 2.0, color=WHITE), BOLT, duration=length, strength=2.1,
                        tint=(0.82, 0.80, 1.0), scroll=(SHADER_VAR_V_OFFSET, 1.0), spin=spin, start=tilt, at=core)
        for i in range(3):
            a = i / 3.0 * 2.0 * math.pi
            arc = make_zigzag_bolt_ribbon(46.0, 11.0, 7, 5.0, roll_rad=0.8 * i, phase=i * 1.9, y_start=0.0,
                                          u_range=(0.02, 0.48) if i % 2 else (0.52, 0.98), color=WHITE)
            length = 0.62 + 0.17 * i
            model.layer(f"Arc{i}", arc, BOLT, duration=length, strength=2.3, tint=(0.80, 0.78, 1.0), at=core, start=(-0.95, 0.0, a),
                        alpha=[(0.0, 0.0), (length * 0.10, 1.0), (length * 0.22, 0.25), (length * 0.30, 0.95), (length * 0.46, 0.0), (length, 0.0)])
        add_rising_motes(model, tint=(0.80, 0.76, 1.0), count=9, radius=28.0, height=92.0, size=3.8, duration=1.3, seed=11)
    return model.build()


def build_ignited_ground() -> bytes:
    """Burning ground of radius 100: a glowing patch with low flames all over it."""
    model = EffectModel("IgnitedGround", loop=True)
    model.layer("Glow", make_impact_disc(118.0, 2.0), GLOW, duration=1.1, strength=0.36, tint=(1.0, 0.52, 0.22), alpha=pulse(1.1, 0.70, 0.95))
    model.layer("Coals", make_ground_disc(98.0, 3.0, 2.0, 210, 190, wobble=0.07), FIRE_TILE, duration=4.0, strength=0.95,
                ramp=FIRE_RAMP, row=0.30, scroll=(SHADER_VAR_V_OFFSET, 1.0))
    for part in range(3):
        tongues = [
            make_flame_tongue(math.cos(a) * r * 88.0, math.sin(a) * r * 88.0, 0.0, 34.0 + 12.0 * e, (34.0 + 26.0 * e) * (1.15 - 0.4 * r),
                              a * 1.7, e + part * 0.29)
            for i, (a, r, e) in enumerate(scatter(18, 2)) if i % 3 == part
        ]
        model.layer(f"Flames{part}", merged(tongues), FLAME, duration=(0.95, 1.15, 0.82)[part], strength=0.85, ramp=FLAME_RAMP, row=0.46,
                    scroll=(SHADER_VAR_V_OFFSET, 1.0))
    add_rising_motes(model, tint=(1.0, 0.50, 0.14), count=12, radius=86.0, height=70.0, size=4.2, duration=1.5, seed=5)
    return model.build()


def build_chilled_ground() -> bytes:
    """Frozen ground of radius 100. Heights stay low because the area can be nearly five times larger."""
    model = EffectModel("ChilledGround", loop=True)
    model.layer("Glow", make_impact_disc(120.0, 1.0), GLOW, duration=3.2, strength=0.62, tint=(0.30, 0.62, 1.0), alpha=pulse(3.2, 0.55, 0.75))
    model.layer("Frost", make_ground_disc(99.0, 1.6, 4.0, 150, 220, wobble=0.05), SWIRL, duration=9.0, strength=1.5, ramp=ICE_RAMP, row=0.74,
                alpha=pulse(9.0, 0.70, 0.95))
    model.layer("Rime", make_ragged_disc(100.0, 1.9, 4.2, 5, spokes=96, middle=0.55, uneven=0.6), FROST_GRAIN, duration=9.0, strength=1.5, tint=(0.80, 0.88, 0.96), cover=True, lit=0.7, alpha=pulse(9.0, 0.72, 0.9))
    model.layer("Veins", make_ragged_disc(94.0, 2.2, 3.2, 8, middle=0.5), CRACKS, duration=9.0, strength=1.3, tint=RIME, cover=True, lit=0.6, alpha=pulse(9.0, 0.45, 0.65))
    for part, (count, radius, size, turns) in enumerate(((7, 62.0, 62.0, 1.0), (5, 30.0, 54.0, -1.0))):
        cards = make_wisp_cards_ring(count, radius, size, 4.0, WHITE)
        low = [((x, y, max(0.6, z * 0.22)), uv, c) for (x, y, z), uv, c in cards[0]]
        length = (24.0, 19.0)[part]
        model.layer(f"Mist{part}", (low, cards[1]), WISPS, duration=length, strength=1.8, ramp=ICE_RAMP, row=0.66, spin=(0.0, 0.0, turns))
    add_rising_motes(model, tint=(0.72, 0.90, 1.0), count=14, radius=92.0, height=20.0, size=1.8, duration=2.8, seed=9)
    return model.build()


def build_infused_spark() -> bytes:
    """Frost carried by a Spark that consumed a Cold Infusion: small crystals circling the bolt in cold mist."""
    model = EffectModel("InfusedSpark", loop=True)
    model.layer("Glow", make_glow_cards(70.0, 52.0, 0.0), GLOW, duration=0.5, soft=14.0, strength=0.55, tint=FROST, alpha=pulse(0.5, 0.65, 0.95))
    crystals = merged([make_crystal((math.cos(a) * 15.0, math.sin(a) * 15.0, (e - 0.5) * 14.0), (-math.sin(a), math.cos(a), 0.35), 17.0, 2.9)
                       for a, _, e in scatter(6, 3)])
    model.layer("Crystals", crystals, GLOW, duration=0.8, strength=0.72, tint=(0.40, 0.74, 1.0), spin=(0.0, 0.0, 1.0))
    model.layer("Mist", make_wisp_cards_ring(4, 15.0, 32.0, 0.0, WHITE), WISPS, duration=1.4, strength=0.95, ramp=ICE_RAMP, row=0.66,
                spin=(0.0, 0.0, -1.0), at=(0.0, 0.0, -8.0))
    model.layer("Glints", make_orbiting_sparks(12, 12.0, 27.0, None, 3.6, WHITE, 5), SPARKS, duration=0.7, strength=2.6, tint=(0.74, 0.92, 1.0),
                spin=(0.0, 0.0, 1.0))
    return model.build()


def build_infused_ball() -> bytes:
    """Fire wrapped around a Ball Lightning that consumed a Fire Infusion."""
    model = EffectModel("InfusedBall", loop=True)
    model.layer("Glow", make_glow_cards(150.0, 150.0, 0.0), GLOW, duration=0.6, soft=20.0, strength=0.42, tint=(1.0, 0.50, 0.20), alpha=pulse(0.6, 0.70, 1.0))
    model.layer("Shell", make_uv_sphere(29.0, 12, 18, WHITE, (3.0, 2.0), 2.4), FIRE_TILE, duration=0.9, strength=1.5, ramp=FIRE_RAMP, row=0.42,
                rim=True, scroll=(SHADER_VAR_V_OFFSET, 1.0))
    for i, (radius, tilt, spin, length) in enumerate(((34.0, (0.35, 0.0, 0.0), (0.0, 0.0, 1.0), 0.9), (38.0, (1.25, 0.5, 0.0), (0.0, 1.0, 0.0), 1.2))):
        ring = make_jagged_ring(radius, 26.0, 34, 3.0, i + 3, 2.0, (0.05, 0.95), WHITE)
        model.layer(f"FireRing{i}", ring, FLAME, duration=length, strength=1.4, ramp=FLAME_RAMP, row=0.52, scroll=(SHADER_VAR_V_OFFSET, 1.0),
                    spin=spin, start=tilt)
    tongues = merged([make_flame_tongue(math.cos(a) * r * 20.0, math.sin(a) * r * 20.0, 6.0, 32.0, 62.0 - 18.0 * r, a, e) for a, r, e in scatter(3, 8)])
    model.layer("Flames", tongues, FLAME, duration=0.8, strength=1.0, ramp=FLAME_RAMP, row=0.50, scroll=(SHADER_VAR_V_OFFSET, 1.0))
    model.layer("Embers", make_orbiting_sparks(16, 30.0, 58.0, None, 4.4, WHITE, 7), SPARKS, duration=1.0, strength=2.6, tint=(1.0, 0.56, 0.18),
                spin=(0.0, 0.0, 1.0))
    return model.build()


def build_lodged_dart() -> bytes:
    """An Ice Shard stuck in an enemy: needles of clear ice in a breath of frost. It brightens for half a second, then the burst takes over."""
    model = EffectModel("LodgedDart", loop=False)
    end = 0.62
    show = [(0.0, 1.0), (0.52, 1.0), (end, 0.0)]
    directions = [normalize3(v) for v in ((0.9, 0.35, 0.40), (-0.8, 0.6, 0.12), (0.25, -0.95, 0.30), (-0.35, -0.7, 0.85), (0.3, 0.8, -0.45), (-0.9, -0.3, 0.35))]
    darts = merged([make_splinter(tuple(0.42 * length * c for c in d), d, (d[1], -d[0], 0.2), length, 4.4, 2.4, i / 6.0, bright=ICE_LIGHT, dark=ICE_DARK) for i, (d, length) in enumerate(zip(directions, (46.0, 40.0, 50.0, 36.0, 38.0, 42.0)))])
    model.body("Darts", darts, ICE_MATTER, duration=end, alpha=show, scale=[(0.0, 0.92), (0.50, 1.0), (end, 1.25)])
    model.layer("Frost", make_puffs(7, 16.0, 58.0, 5, squash=0.8, tip=0.8), SMOKE, duration=end, strength=1.6, tint=SNOW_FOG, cover=True, lit=0.5, haze=True, soft=8.0, alpha=[(0.0, 0.35), (0.35, 0.55), (0.52, 0.7), (end, 0.0)], scale=[(0.0, 0.8), (end, 1.1)])
    model.layer("Glow", make_glow_ball(110.0, 110.0, 0.0), GLOW, duration=end, soft=18.0, strength=1.1, tint=RIME, alpha=[(0.0, 0.18), (0.30, 0.45), (0.50, 1.0), (end, 0.0)], scale=[(0.0, 1.0), (0.34, 0.80), (0.50, 0.42), (end, 1.3)])
    motes = make_spark_debris_cloud(20, 30.0, 58.0, -32.0, 36.0, 14.0, 3.4, WHITE, WHITE, 4)
    model.layer("Gather", motes, SPARKS, duration=end, strength=2.4, tint=RIME, alpha=[(0.0, 0.0), (0.12, 0.8), (0.46, 1.0), (0.54, 0.0), (end, 0.0)], scale=[(0.0, 1.35), (0.50, 0.20), (end, 0.20)])
    return model.build()


# ---------------------------------------------------------------------------
# Rain of Arrows and Hailstorm Rounds
# ---------------------------------------------------------------------------
# Counts, times and colours follow the PoE2 1.0.0 effect definitions; the meshes are ours. Local +Y points away from the archer.
# The fall times must equal ArrowRainPlan::fallSec: the runtime starts a model that long before the hit (--check compares them).
RAIN_FALL_SEC = 0.60
HAIL_FALL_SEC = 0.30
DUST = r"textures\effects\FXSmokeSoftSub.dds"
FLAT = (0.5, 0.5)  # The solid middle of GLOW: the colour then comes from the vertices alone.


def shade(color: tuple[int, int, int], normal: tuple[float, float, float], alpha: int = 255) -> tuple[int, int, int, int]:
    """The game lights an effect mesh evenly, so the bright and dark sides are painted on."""
    n = normalize3(normal)
    k = 0.70 + 0.30 * (0.35 * n[0] - 0.45 * n[1] + 0.82 * n[2])
    return (*(max(0, min(255, round(c * k))) for c in color), alpha)


def make_faceted_rod(rows: Sequence[tuple[float, float, tuple[int, int, int]]], sides: int = 6) -> Mesh:
    """Closed rod along z from (height, radius, colour) rows, one flat colour per face."""
    verts, tris = [], []
    for (z0, r0, _), (z1, r1, color) in zip(rows, rows[1:]):
        for i in range(sides):
            a0, a1 = i / sides * math.tau, (i + 1) / sides * math.tau
            mid = 0.5 * (a0 + a1)
            c = shade(color, (math.cos(mid), math.sin(mid), (r0 - r1) / max(abs(z1 - z0), 1e-6)))
            b = len(verts)
            for z, r, a in ((z0, r0, a0), (z0, r0, a1), (z1, r1, a1), (z1, r1, a0)):
                verts.append(((r * math.cos(a), r * math.sin(a), z), FLAT, c))
            tris += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
    return verts, tris


def make_arrow() -> Mesh:
    """A steel-tipped arrow with its point at the origin and its feathers up +Z. The feathers are thin closed wedges, because a body shows only its outside."""
    steel, wood, bark, dark = (150, 153, 160), (74, 56, 40), (46, 34, 25), (42, 38, 36)
    head = make_faceted_rod(((0.0, 0.0, steel), (3.0, 1.5, steel), (10.0, 2.5, steel), (12.5, 0.8, steel), (15.0, 0.95, bark), (18.0, 0.85, bark)), 4)
    shaft = make_faceted_rod(((17.0, 0.85, bark), (19.0, 0.72, wood), (57.0, 0.72, wood), (58.0, 0.95, bark), (60.0, 0.95, bark), (61.0, 0.72, wood), (86.0, 0.72, wood), (87.0, 1.0, bark), (90.0, 1.0, bark), (90.0, 0.0, bark)), 8)
    parts = [([((0.62 * x, 1.35 * y, z), uv, c) for (x, y, z), uv, c in head[0]], head[1]), shaft]
    outline = ((0.5, 60.0), (3.0, 65.5), (4.4, 73.0), (4.7, 84.0), (3.4, 87.0), (0.5, 84.5))
    for i, color in enumerate(((206, 198, 180), (206, 198, 180), (150, 44, 34))):
        a = i * math.tau / 3 + 0.4
        out, side = (math.cos(a), math.sin(a)), (-math.sin(a), math.cos(a))
        for share, thick, tone in ((0.66, 0.20, color), (1.0, 0.13, tuple(round(0.6 * c + 0.4 * d) for c, d in zip(color, dark)))):  # The dark edge shows beyond the pale part.
            verts, tris, n = [], [], len(outline)
            for face in (-1.0, 1.0):
                for r, z in outline:
                    reach = 0.5 + (r - 0.5) * share
                    half = face * thick * (1.0 - 0.17 * (reach - 0.5))
                    verts.append(((out[0] * reach + side[0] * half, out[1] * reach + side[1] * half, z), FLAT, shade(tone, (side[0] * face, side[1] * face, 0.2))))
            for k in range(1, n - 1):
                tris += [(0, k, k + 1), (n, n + k + 1, n + k)]
            for k in range(n):
                j = (k + 1) % n
                tris += [(k, n + k, n + j), (k, n + j, j)]
            parts.append((verts, tris))
    verts, tris = merged(parts)
    return [(tuple(0.88 * c for c in p), uv, color) for p, uv, color in verts], tris


def make_ice_bolt() -> Mesh:
    """A stout icicle broken off a ledge, its point at the origin and its thick end up +Z."""
    return make_hewn((0.0, 0.0, 36.0), (0.0, 0.0, -1.0), 36.0, 6.4, STUMP, 7, sides=7, rough=0.22, smooth=True, bend=0.3)


def make_glow_ball(width: float, height: float, z: float) -> Mesh:
    """Glow cards along all three axes: a round light from the side and from above."""
    verts, tris = make_glow_cards(width, height, z)
    b = len(verts)
    for sx, sy, u, v in ((-0.5, -0.5, 0.0, 1.0), (0.5, -0.5, 1.0, 1.0), (0.5, 0.5, 1.0, 0.0), (-0.5, 0.5, 0.0, 0.0)):
        verts.append(((sx * width, sy * width, z), (u, v), WHITE))
    return verts, tris + [(b, b + 1, b + 2), (b, b + 2, b + 3)]


def make_spray(r_in: float, r_out: float, rise: float, tiles: int, seed: int, *, segments: int = 36) -> Mesh:
    """A shallow funnel for a streaked texture whose grain runs outwards. Its rim is torn, so the pieces reach unevenly far."""
    verts, tris = [], []
    rows = ((0.0, 150), (0.22, 255), (0.62, 225), (1.0, 0))
    for i in range(segments + 1):
        a = i / segments * math.tau
        j = i % segments
        reach = 0.62 + 0.38 * (0.5 + 0.5 * math.sin(j * 2.4 + seed)) * (0.55 + 0.45 * math.sin(j * 0.9 + seed * 1.7) ** 2) * 1.2
        for k, alpha in rows:
            r = r_in + (r_out * reach - r_in) * k
            verts.append(((math.cos(a) * r, math.sin(a) * r, 3.0 + rise * r * (1.0 - 0.25 * k)), (i / segments * tiles, 0.62 * k + seed * 0.37),
                          (255, 255, 255, alpha)))
    n = len(rows)
    for i in range(segments):
        for k in range(n - 1):
            p = i * n + k
            tris += [(p, p + 1, p + n + 1), (p, p + n + 1, p + n)]
    return verts, tris


def make_ice_lumps(count: int, r_min: float, r_max: float, size: float, seed: int, *, rise: float = 0.0, sides: int = 6) -> Mesh:
    """Broken, uneven lumps of white ice around the origin. rise throws the outer ones up."""
    verts, tris = [], []
    for i, (a, r, extra) in enumerate(scatter(count, seed)):
        d = r_min + (r_max - r_min) * r
        s = size * (0.42 + 0.95 * extra)
        center = (math.cos(a) * d, math.sin(a) * d, s * 0.12 + rise * (0.3 + 0.7 * extra))
        turn, squash = a * 2.3, 0.50 + 0.42 * ((i * 41 + seed) % 100) / 100.0

        def point(ring: int, k: int) -> tuple[float, float, float]:
            z, w = ((-0.75, 0.45), (-0.15, 1.0), (0.45, 0.82), (0.85, 0.34))[ring]
            uneven = 0.66 + 0.62 * ((ring * 31 + (k % sides) * 47 + i * 59 + seed) % 100) / 100.0
            b = turn + (k % sides + 0.5 * (ring % 2)) / sides * math.tau
            return (center[0] + math.cos(b) * w * s * uneven, center[1] + math.sin(b) * w * s * uneven, center[2] + z * s * squash * (0.9 + 0.2 * uneven))

        faces = [(point(3, 0), point(3, k), point(3, k + 1)) for k in range(1, sides - 1)]
        for ring in range(3):
            for k in range(sides):
                faces += [(point(ring, k), point(ring, k + 1), point(ring + 1, k)), (point(ring, k + 1), point(ring + 1, k + 1), point(ring + 1, k))]
        for face in faces:
            out = tuple(sum(p[j] for p in face) / 3.0 - center[j] for j in range(3))
            n = normalize3(out)
            k = 0.5 + 0.5 * (0.35 * n[0] - 0.45 * n[1] + 0.82 * n[2])
            color = (round(78 + 134 * k), round(112 + 128 * k), round(150 + 105 * k), 255)
            b = len(verts)
            verts += [(p, FLAT, color) for p in face]
            tris.append((b, b + 1, b + 2))
    return verts, tris


def make_bursts(count: int, length: float, width_near: float, width_far: float, rise: tuple[float, float], seed: int, *, cells: int = 1) -> Mesh:
    """Soft ribbons thrown outwards from the origin, unevenly long. rise is the lowest and highest climb per unit of distance."""
    meshes = []
    for i, (a, _, extra) in enumerate(scatter(count, seed)):
        lift = math.atan2(1.0, rise[0] + (rise[1] - rise[0]) * extra)
        size = 0.55 + 0.45 * ((i * 53 + seed * 29) % 100) / 100.0
        ribbon = make_path_ribbon(length * size, width_near * size, width_far * size, 255, cells=cells, column=i % cells, steps=4)
        ca, sa = math.cos(a), math.sin(a)
        meshes.append(([((ca * -y - sa * x, sa * -y + ca * x, z), uv, c) for (x, y, z), uv, c in tilted(ribbon, lift)[0]], ribbon[1]))
    return merged(meshes)


def make_path_ribbon(length: float, width_near: float, width_far: float, alpha: int, *, cells: int = 1, column: int = 0, tail: float = 1.0, steps: int = 10) -> Mesh:
    """Two crossed ribbons up +Z that fade out with distance. cells > 1 picks a column of a sprite sheet, two rows tall.

    tail is how bright the ribbon stays behind its first fifth.
    """
    verts, tris = [], []
    u0, u1 = (column + 0.04) / cells, (column + 0.96) / cells
    for ca, sa in ((1.0, 0.0), (0.0, 1.0)):
        b = len(verts)
        for i in range(steps + 1):
            k = i / steps
            w = 0.5 * (width_near + (width_far - width_near) * k)
            # A ribbon of plain glow stays in the lit middle row of the texture and fades by vertex alpha only.
            v = 0.5 if cells == 1 else (0.10 + 1.80 * k) / cells
            near = tail + (1.0 - tail) * max(0.0, 1.0 - k / 0.2)
            c = (255, 255, 255, round(alpha * near * (1.0 - k) ** 1.4 * min(1.0, k * 10.0 + 0.35)))
            for side, u in ((-1.0, u0), (1.0, u1)):
                verts.append(((ca * side * w, sa * side * w, length * k), (u, v), c))
        for i in range(steps):
            r = b + 2 * i
            tris += [(r, r + 1, r + 3), (r, r + 3, r + 2)]
    return verts, tris


def make_dust_puffs(count: int, spread: float, size: float, height: float, seed: int, *, flat: int = 0, squash: float = 0.8) -> Mesh:
    """Smoke sprites standing around the origin in every direction, plus some that lie just above the floor. squash is height to width."""
    verts, tris = [], []
    for i, (a, r, extra) in enumerate(scatter(count + flat, seed)):
        x, y = math.cos(a) * r * spread, math.sin(a) * r * spread
        half = 0.5 * size * (0.75 + 0.5 * extra)
        turn = a * 1.7 + seed
        ca, sa = math.cos(turn), math.sin(turn)
        lying = i >= count
        col, row = (i * 5 + seed) % 4, (i * 3 + seed * 2) % 4
        b = len(verts)
        for sx, sy, u, v in ((-1, -1, 0.03, 0.97), (1, -1, 0.97, 0.97), (1, 1, 0.97, 0.03), (-1, 1, 0.03, 0.03)):
            if lying:
                p = (x + half * 1.2 * (ca * sx - sa * sy), y + half * 1.2 * (sa * sx + ca * sy), 3.0 + extra * 4.0)
            else:
                p = (x + half * sx * ca, y + half * sx * sa, height * (0.6 + 0.8 * extra) + half * squash * sy)
            verts.append((p, ((col + u) / 4.0, (row + v) / 4.0), WHITE))
        tris += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
    return verts, tris


def make_chips(count: int, r_min: float, r_max: float, size: float, color: tuple[int, int, int], seed: int, *, rise: float = 0.0,
               stretch: float = 1.0, dark: tuple[int, int, int] | None = None) -> Mesh:
    """Loose angular pieces around the origin. rise lifts the outer ones into a crown, dark is the colour of every other face."""
    verts, tris = [], []
    for i, (a, r, extra) in enumerate(scatter(count, seed)):
        d = r_min + (r_max - r_min) * r
        s = size * (0.55 + 0.9 * extra)
        spin, tip = a * 2.3, 0.4 + 1.2 * extra
        axis = normalize3((math.cos(spin) * math.sin(tip), math.sin(spin) * math.sin(tip), math.cos(tip)))
        side = normalize3(cross3(axis, (0.31, 0.17, 0.93)))
        up = cross3(side, axis)
        c = (math.cos(a) * d, math.sin(a) * d, s * 0.35 + rise * (0.3 + 0.7 * extra))
        ring = [(math.cos(k * math.tau / 4 + extra), math.sin(k * math.tau / 4 + extra)) for k in range(4)]
        points = [tuple(c[j] + s * 0.55 * (side[j] * x + up[j] * y) for j in range(3)) for x, y in ring]
        ends = [tuple(c[j] + axis[j] * s * f for j in range(3)) for f in (stretch, -0.7)]
        for end in ends:
            for k in range(4):
                face = (points[k], points[(k + 1) % 4], end)
                mid = tuple(sum(p[j] for p in face) / 3.0 - c[j] for j in range(3))
                b = len(verts)
                verts += [(p, FLAT, shade(dark if dark and k % 2 else color, mid)) for p in face]
                tris.append((b, b + 1, b + 2))
    return verts, tris


def tilted(mesh: Mesh, angle: float) -> Mesh:
    """Lean a mesh that stands on +Z so that it came in from -Y."""
    c, s = math.cos(angle), math.sin(angle)
    return [((x, c * y - s * z, s * y + c * z), uv, color) for (x, y, z), uv, color in mesh[0]], mesh[1]


def along(height: float, angle: float) -> tuple[float, float, float]:
    """The point of a slanting path at this height; it ends at the origin."""
    return (0.0, -height * math.tan(angle), height)


def after_hit(hit: float, *keys: tuple[float, float]) -> list[tuple[float, float]]:
    """Alpha keys counted from the hit; nothing shows before it."""
    return [(0.0, 0.0), (hit - 0.005, 0.0), *((hit + t, v) for t, v in keys)]


def grow(hit: float, *keys: tuple[float, float]) -> list[tuple[float, float]]:
    """Scale keys counted from the hit."""
    return [(0.0, keys[0][1]), *((hit + t, v) for t, v in keys)]


def build_arrow_rain() -> bytes:
    """One arrow. The strike is the brightest moment: a warm white light that is largest at once and gone in a tenth of a second.

    The arrow and its trail stay dim so that they do not compete with it.
    """
    model = EffectModel("ArrowRain", loop=False)
    hit, lean, end = RAIN_FALL_SEC, math.radians(32.0), RAIN_FALL_SEC + 1.45
    path = [(0.0, along(1000.0, lean)), (hit, along(-15.0, lean)), (end, along(-15.0, lean))]
    model.body("Arrow", tilted(make_arrow(), lean), ARROW_MATTER, duration=end, move=path,
                alpha=[(0.0, 0.0), (0.08, 1.0), (end - 0.30, 1.0), (end, 0.0)])
    pale, ember = (1.0, 0.95, 0.88), (1.0, 0.72, 0.52)
    model.layer("Trail", tilted(make_path_ribbon(400.0, 6.0, 2.5, 255, tail=0.16), lean), GLOW, duration=hit + 0.08, strength=0.62, tint=pale,
                move=[(t, (x, y - 40.0 * math.sin(lean), z + 40.0 * math.cos(lean))) for t, (x, y, z) in path[:2]] + [
                    (hit + 0.08, along(20.0, lean))],
                alpha=[(0.0, 0.0), (0.08, 0.8), (hit, 0.8), (hit + 0.08, 0.0)])
    model.layer("Core", make_glow_ball(92.0, 78.0, 12.0), GLOW, duration=hit + 0.10, strength=2.5, tint=pale, soft=6.0,
                alpha=after_hit(hit, (0.0, 1.0), (0.015, 1.0), (0.033, 0.92), (0.067, 0.24), (0.10, 0.0)),
                scale=grow(hit, (0.0, 1.0), (0.015, 1.0), (0.033, 0.68), (0.067, 0.22), (0.10, 0.12)))
    model.layer("Rays", make_bursts(22, 104.0, 7.0, 1.5, (0.06, 1.2), 5), GLOW, duration=hit + 0.10, strength=1.5, tint=pale,
                alpha=after_hit(hit, (0.0, 1.0), (0.015, 0.95), (0.033, 0.60), (0.067, 0.12), (0.10, 0.0)), scale=grow(hit, (0.0, 0.86), (0.033, 1.0), (0.10, 1.08)))
    model.layer("Afterglow", make_glow_ball(96.0, 60.0, 8.0), GLOW, duration=hit + 0.16, strength=0.55, tint=ember, soft=10.0,
                alpha=after_hit(hit, (0.0, 0.0), (0.033, 1.0), (0.16, 0.0)))
    model.layer("Sparks", make_spark_debris_cloud(8, 12.0, 62.0, 4.0, 40.0, 13.0, 2.4, WHITE, (255, 214, 160, 230), 3), SPARKS,
                duration=hit + 0.32, strength=2.4, tint=pale, alpha=after_hit(hit, (0.0, 1.0), (0.16, 0.8), (0.32, 0.0)),
                scale=grow(hit, (0.0, 0.2), (0.32, 1.1)))
    earth = (0.68, 0.61, 0.52)
    model.layer("Dust", make_dust_puffs(8, 28.0, 72.0, 14.0, 2, flat=3, squash=0.62), DUST, duration=hit + 0.95, strength=1.0, tint=earth, soft=5.0,
                cover=True, alpha=after_hit(hit, (0.0, 0.0), (0.04, 1.0), (0.25, 0.85), (0.50, 0.42), (0.95, 0.0)),
                scale=grow(hit, (0.0, 0.40), (0.04, 0.72), (0.25, 1.08), (0.95, 1.32)))
    model.body("Grit", make_chips(12, 14.0, 54.0, 2.8, (120, 104, 86), 5, rise=26.0), replace(EARTH_MATTER, casts=False), duration=hit + 0.62,
                alpha=after_hit(hit, (0.0, 1.0), (0.50, 1.0), (0.62, 0.0)), scale=grow(hit, (0.0, 0.2), (0.16, 0.85), (0.42, 1.0), (0.62, 1.0)),
                move=[(0.0, (0.0, 0.0, 0.0)), (hit, (0.0, 0.0, 0.0)), (hit + 0.16, (0.0, 0.0, 18.0)), (hit + 0.42, (0.0, 0.0, -14.0)),
                      (hit + 0.62, (0.0, 0.0, -18.0))])
    return model.build()


def build_hailstorm() -> bytes:
    """One ice bolt of radius 100. A full white light bursts sideways, then cold mist and dull lumps of ice stay low on the floor."""
    model = EffectModel("Hailstorm", loop=False)
    hit, lean, end = HAIL_FALL_SEC, math.radians(20.0), HAIL_FALL_SEC + 2.1
    path = [(0.0, along(760.0, lean)), (hit, along(0.0, lean)), (hit + 0.02, along(-20.0, lean))]
    white, cold = (0.86, 0.93, 1.0), (0.62, 0.80, 1.0)

    def show(*keys: tuple[float, float]) -> list[tuple[float, float]]:
        return after_hit(hit, *keys)

    def size(*keys: tuple[float, float]) -> list[tuple[float, float]]:
        return grow(hit, *keys)

    model.body("Bolt", tilted(make_ice_bolt(), lean), ICE_MATTER, duration=hit + 0.02, move=path,
                alpha=[(0.0, 0.0), (0.03, 1.0), (hit, 1.0), (hit + 0.02, 0.0)])
    model.layer("Head", tilted(make_glow_ball(30.0, 66.0, 22.0), lean), GLOW, duration=hit + 0.02, strength=1.8, tint=white, move=path,
                alpha=[(0.0, 0.0), (0.03, 0.9), (hit, 1.0), (hit + 0.02, 0.0)])
    model.layer("Comet", tilted(make_path_ribbon(150.0, 20.0, 5.0, 255), lean), GLOW, duration=hit + 0.06, strength=1.1, tint=cold,
                move=[(t, (x, y - 24.0 * math.sin(lean), z + 24.0 * math.cos(lean))) for t, (x, y, z) in path[:2]] + [(hit + 0.06, along(0.0, lean))],
                alpha=[(0.0, 0.0), (0.04, 0.8), (hit, 0.8), (hit + 0.06, 0.0)])
    model.layer("Vapor", tilted(make_path_ribbon(620.0, 20.0, 62.0, 255, cells=4, column=1), lean), DUST, duration=hit + 0.70, strength=1.0,
                tint=(0.70, 0.78, 0.86), cover=True, soft=20.0,
                alpha=[(0.0, 0.0), (hit * 0.75, 0.0), (hit + 0.04, 0.34), (hit + 0.30, 0.20), (hit + 0.70, 0.0)],
                scale=[(0.0, 0.94), (hit, 0.94), (hit + 0.70, 1.10)])
    # The strike: a filled light, then torn pieces of it driven sideways. No spikes.
    model.layer("Core", make_glow_ball(128.0, 88.0, 17.0), GLOW, duration=hit + 0.24, strength=2.5, tint=white, soft=8.0,
                alpha=show((0.0, 1.0), (0.04, 0.78), (0.08, 0.28), (0.20, 0.06), (0.24, 0.0)), scale=size((0.0, 0.92), (0.03, 1.0), (0.24, 0.80)))
    model.layer("Burst", make_spray(8.0, 128.0, 0.20, 2, 2), SWIRL, duration=hit + 0.24, strength=1.9, tint=white, soft=6.0, scroll=(SHADER_VAR_V_OFFSET, -0.9),
                alpha=show((0.0, 0.7), (0.05, 1.0), (0.12, 0.65), (0.24, 0.0)), scale=size((0.0, 0.34), (0.05, 0.80), (0.13, 1.06), (0.24, 1.16)))
    model.layer("Crown", make_spray(8.0, 86.0, 0.85, 1, 5), SWIRL, duration=hit + 0.22, strength=1.35, tint=white, soft=6.0, scroll=(SHADER_VAR_V_OFFSET, -0.9),
                alpha=show((0.0, 0.7), (0.05, 1.0), (0.12, 0.55), (0.22, 0.0)), scale=size((0.0, 0.34), (0.05, 0.82), (0.22, 1.15)))
    model.layer("Splash", make_dust_puffs(5, 44.0, 74.0, 13.0, 9, flat=4, squash=0.5), DUST, duration=hit + 0.22, strength=0.65, tint=white, soft=5.0,
                alpha=show((0.0, 0.6), (0.05, 1.0), (0.12, 0.45), (0.22, 0.0)), scale=size((0.0, 0.40), (0.05, 0.85), (0.22, 1.30)))
    model.layer("Plumes", make_bursts(4, 74.0, 16.0, 34.0, (1.1, 2.6), 6, cells=4), DUST, duration=hit + 0.45, strength=0.95, tint=cold, soft=10.0,
                alpha=show((0.0, 0.0), (0.06, 1.0), (0.16, 0.55), (0.45, 0.0)), scale=size((0.0, 0.35), (0.10, 0.92), (0.45, 1.15)))
    ring = make_expanding_ring(66.0, 94.0, segments=36, z_height=5.0, jagged_outer=9.0, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    model.layer("Ring", ([(p, FLAT, c) for p, _, c in ring[0]], ring[1]), GLOW, duration=hit + 0.20, strength=0.22, tint=cold,
                alpha=show((0.0, 0.8), (0.20, 0.0)), scale=size((0.0, 0.62), (0.20, 1.1)))
    model.body("Shards", make_ice_lumps(10, 26.0, 104.0, 4.4, 7, rise=38.0, sides=5), ICE_MATTER, duration=hit + 0.60,
               alpha=show((0.0, 1.0), (0.45, 1.0), (0.60, 0.0)), scale=size((0.0, 0.15), (0.16, 0.85), (0.42, 1.0), (0.60, 1.0)),
                move=[(0.0, (0.0, 0.0, 0.0)), (hit, (0.0, 0.0, 0.0)), (hit + 0.16, (0.0, 0.0, 14.0)), (hit + 0.42, (0.0, 0.0, -24.0)), (hit + 0.60, (0.0, 0.0, -40.0))])
    # What stays is lit by the scene and does not glow. The lumps sink instead of shrinking towards the middle.
    lumps = merged([make_ice_lumps(6, 6.0, 48.0, 7.6, 4), make_ice_lumps(12, 34.0, 94.0, 4.6, 12, sides=5)])
    model.body("Ice", lumps, ICE_MATTER, duration=end, alpha=show((0.0, 0.0), (0.05, 1.0), (1.55, 1.0), (2.1, 0.0)),
                scale=size((0.0, 0.35), (0.12, 0.96), (0.2, 1.0), (2.1, 1.0)),
                move=[(0.0, (0.0, 0.0, 0.0)), (hit + 1.2, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -10.0))])
    model.layer("Frost", make_dust_puffs(0, 40.0, 104.0, 1.0, 8, flat=4), DUST, duration=end, strength=1.0, tint=(0.66, 0.74, 0.80), cover=True,
                alpha=show((0.0, 0.0), (0.08, 0.42), (1.2, 0.32), (2.1, 0.0)), scale=size((0.0, 0.5), (0.16, 1.0), (2.1, 1.0)))
    model.layer("Mist", make_dust_puffs(8, 60.0, 104.0, 15.0, 4, flat=4, squash=0.42), DUST, duration=hit + 1.3, strength=1.0, tint=(0.80, 0.87, 0.97),
                soft=5.0, cover=True, alpha=show((0.0, 0.0), (0.08, 0.95), (0.40, 0.62), (1.3, 0.0)), scale=size((0.0, 0.45), (0.15, 0.90), (1.3, 1.25)))
    model.layer("Snow", make_spark_debris_cloud(18, 12.0, 92.0, 8.0, 62.0, 3.0, 2.6, WHITE, WHITE, 9), SPARKS, duration=end, strength=1.1,
                tint=(0.80, 0.90, 1.0), alpha=show((0.0, 0.0), (0.10, 0.8), (1.1, 0.45), (2.1, 0.0)), scale=size((0.0, 0.35), (0.35, 0.95), (2.1, 1.12)),
                move=[(0.0, (0.0, 0.0, 6.0)), (hit, (0.0, 0.0, 6.0)), (hit + 0.35, (0.0, 0.0, 10.0)), (end, (0.0, 0.0, -30.0))])
    return model.build()


def build_volley(*, ice: bool) -> bytes:
    """The shots of a rain leaving the weapon: a short flash, then a few thin shots that are gone in under half a second."""
    model = EffectModel("HailVolley" if ice else "ArrowVolley", loop=False)
    end, lean = 0.45, math.radians(24.0)
    tint = (0.78, 0.89, 1.0) if ice else (1.0, 0.95, 0.88)
    shots, trails = [], []
    for i, (a, r, extra) in enumerate(scatter(5, 2)):
        x, y, z = math.cos(a) * r * 20.0, 90.0 * extra, math.sin(a) * r * 14.0
        fan = 0.14 * math.cos(a) * r
        # The tip points up the path: turn the falling mesh upside down, then lean it forward and fan it out.
        for mesh, target in ((make_ice_bolt() if ice else make_arrow(), shots), (make_path_ribbon(260.0, 5.0, 1.5, 255, tail=0.3), trails)):
            offset = 0.0 if target is shots else 40.0
            flipped = [((0.75 * px, -0.75 * py, -(0.75 * pz + offset)), uv, c) for (px, py, pz), uv, c in mesh[0]]
            leaned = tilted((flipped, mesh[1]), -lean)[0]
            target.append(([((x + px + fan * pz, y + py, z + pz), uv, c) for (px, py, pz), uv, c in leaned], mesh[1]))
    climb = [(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 1350.0 * math.tan(lean), 1350.0))]
    model.body("Shots", merged(shots), ICE_MATTER if ice else ARROW_MATTER, duration=end, move=climb,
                alpha=[(0.0, 0.0), (0.03, 1.0), (end - 0.10, 1.0), (end, 0.0)])
    model.layer("Trails", merged(trails), GLOW, duration=end, strength=0.8, tint=tint, move=climb,
                alpha=[(0.0, 0.0), (0.05, 0.8), (end - 0.12, 0.6), (end, 0.0)], scale=[(0.0, 0.1), (0.12, 1.0), (end, 1.0)])
    model.layer("Flash", make_glow_ball(52.0, 52.0, 0.0), GLOW, duration=0.12, strength=1.6, tint=tint,
                alpha=[(0.0, 1.0), (0.04, 0.7), (0.12, 0.0)], scale=[(0.0, 1.0), (0.04, 0.7), (0.12, 0.3)])
    return model.build()


# ---------------------------------------------------------------------------
# Lightning from the sky: Stormcaller Arrow and Herald of Thunder
# ---------------------------------------------------------------------------
# Times, counts and proportions follow the PoE2 1.0.0 effect definitions and its official clip; the shapes are ours.
# The bolt keeps its size. The impact has radius 100 and is scaled to the damage radius.
SKY_BOLT_HEIGHT = 1400.0
VIOLET = (0.44, 0.40, 1.0)
PALE_VOLT = (0.80, 0.82, 1.0)
ARC_VOLT = (0.66, 0.63, 1.0)


def make_bolt_path(start: Sequence[float], end: Sequence[float], sway: float, seed: int, *, levels: int = 5, rough: float = 1.35,
                   floor: float | None = None) -> list[tuple[float, float, float]]:
    """A jagged line of 2**levels pieces between two points.

    Each halving moves the middle sideways by up to sway times the length; rough makes the small bends sharper than the large ones.
    """
    rng = random.Random(seed)
    points = [tuple(start), tuple(end)]
    for level in range(levels):
        finer = [points[0]]
        for a, b in zip(points, points[1:]):
            d = [b[k] - a[k] for k in range(3)]
            length = math.sqrt(sum(c * c for c in d))
            side = normalize3(cross3(normalize3(d), (0.31, 0.17, 0.93) if abs(d[2]) < 0.9 * length else (1.0, 0.0, 0.0)))
            up = cross3(side, normalize3(d))
            turn, reach = rng.uniform(0.0, math.tau), sway * rough ** level * length * rng.uniform(0.45, 1.0)
            t = rng.uniform(0.36, 0.64)
            mid = [a[k] + d[k] * t + (side[k] * math.cos(turn) + up[k] * math.sin(turn)) * reach for k in range(3)]
            if floor is not None:
                mid[2] = max(mid[2], floor)
            finer += [tuple(mid), b]
        points = finer
    return points


def make_bolt_ribbon(path: Sequence[tuple[float, float, float]], width: float, *, taper: float = 1.0, fade_in: float = 0.0, fade_out: float = 0.0) -> Mesh:
    """Two crossed soft ribbons along a path. The joints share their vertices, so sharp corners do not come apart."""
    verts, tris = [], []
    count = len(path)
    for plane in range(2):
        base = len(verts)
        side = None
        for i, p in enumerate(path):
            d = normalize3(tuple(path[min(i + 1, count - 1)][k] - path[max(i - 1, 0)][k] for k in range(3)))
            if side is None:
                side = normalize3(cross3(d, (0.0, 1.0, 0.0) if abs(d[1]) < 0.8 else (1.0, 0.0, 0.0)))
                if plane:
                    side = cross3(side, d)
            else:  # Carry the last side along: a fresh one would twist the ribbon where the path turns.
                along_d = sum(side[k] * d[k] for k in range(3))
                side = normalize3(tuple(side[k] - along_d * d[k] for k in range(3)))
            t = i / (count - 1)
            w = 0.5 * width * (1.0 + (taper - 1.0) * t)
            shown = min(1.0, t / fade_in if fade_in else 1.0, (1.0 - t) / fade_out if fade_out else 1.0)
            for s, u in ((-1.0, 0.0), (1.0, 1.0)):
                verts.append((tuple(p[k] + side[k] * s * w for k in range(3)), (u, 0.5), (255, 255, 255, round(255 * shown))))
        for i in range(count - 1):
            r = base + 2 * i
            tris += [(r, r + 1, r + 3), (r, r + 3, r + 2)]
    return verts, tris


def make_inner_bolt(path: Sequence[tuple[float, float, float]], width: float, *, taper: float = 1.0, fade_out: float = 0.0) -> Mesh:
    """One soft ribbon along a path, its front turned to the Z axis. In a one-sided layer it is only seen across the middle."""
    verts, tris, count = [], [], len(path)
    for i, p in enumerate(path):
        d = normalize3(tuple(path[min(i + 1, count - 1)][k] - path[max(i - 1, 0)][k] for k in range(3)))
        side = normalize3(cross3((-p[0], -p[1], 0.0), d))
        t = i / (count - 1)
        w, shown = 0.5 * width * (1.0 + (taper - 1.0) * t), min(1.0, (1.0 - t) / fade_out) if fade_out else 1.0
        verts += [(tuple(p[k] + side[k] * s * w for k in range(3)), (u, 0.5), (255, 255, 255, round(255 * shown))) for s, u in ((-1.0, 0.0), (1.0, 1.0))]
    for i in range(0, 2 * (count - 1), 2):
        tris += [(i, i + 2, i + 1), (i + 1, i + 2, i + 3)]
    return verts, tris


def make_bolt_branches(path: Sequence[tuple[float, float, float]], count: int, length: float, width: float, seed: int, *, ribbon=make_bolt_ribbon) -> Mesh:
    """Thin forks that leave the trunk downwards and die out."""
    rng = random.Random(seed)
    meshes = []
    for i in range(count):
        at = path[int(len(path) * (0.12 + 0.76 * (i + rng.random()) / count))]
        a, size = rng.uniform(0.0, math.tau), length * rng.uniform(0.5, 1.0)
        tip = (at[0] + math.cos(a) * size * 0.55, at[1] + math.sin(a) * size * 0.55, at[2] - size * 0.84)
        fork = make_bolt_path(at, tip, 0.20, seed * 31 + i, levels=4)
        meshes.append(ribbon(fork, width, taper=0.45, fade_out=0.7))
    return merged(meshes)


def make_floor_runners(count: int, r_min: float, r_max: float, width: float, seed: int, *, levels: int = 5) -> Mesh:
    """Lightning that runs outwards over the floor to the rim. Fewer levels follow the same line more loosely, for a glow around it."""
    rng = random.Random(seed)
    meshes = []
    for i in range(count):
        a = (i + rng.uniform(-0.3, 0.3)) / count * math.tau
        b = a + rng.uniform(-0.35, 0.35)
        r1 = r_max * rng.uniform(0.70, 1.0)
        path = make_bolt_path((math.cos(a) * r_min, math.sin(a) * r_min, 9.0), (math.cos(b) * r1, math.sin(b) * r1, 3.0), 0.13, seed * 17 + i, levels=levels, floor=2.5)
        meshes.append(make_bolt_ribbon(path, width, taper=0.45, fade_out=0.4))
        fork = path[rng.randrange(2, 5) * 2 ** (levels - 3)]
        c = b + rng.uniform(0.35, 0.75) * (1.0 if rng.random() < 0.5 else -1.0)
        r2 = r1 * rng.uniform(0.75, 1.0)
        meshes.append(make_bolt_ribbon(make_bolt_path(fork, (math.cos(c) * r2, math.sin(c) * r2, 3.0), 0.15, seed * 19 + i, levels=levels - 1, floor=2.5), width * 0.7,
                                       taper=0.4, fade_out=0.6))
    return merged(meshes)


def make_arc_cloud(count: int, radius: float, height: float, length: float, width: float, seed: int, *, levels: int = 4) -> Mesh:
    """Short arcs in every direction over a flat dome, closest together in the middle."""
    rng = random.Random(seed)
    meshes = []
    for i, (a, r, extra) in enumerate(scatter(count, seed)):
        r = radius * r ** 1.25
        z = 4.0 + (height - 4.0) * math.sqrt(max(0.0, 1.0 - (r / radius) ** 2)) * (0.25 + 0.75 * extra)
        turn, size = rng.uniform(0.0, math.tau), length * rng.uniform(0.6, 1.15) * 0.5
        dx, dy, dz = math.cos(turn) * size, math.sin(turn) * size, rng.uniform(-0.5, 0.5) * size
        x, y = math.cos(a) * r, math.sin(a) * r
        path = make_bolt_path((x - dx, y - dy, max(3.0, z - dz)), (x + dx, y + dy, max(3.0, z + dz)), 0.17, seed * 23 + i, levels=levels, floor=2.5)
        verts, tris = make_bolt_ribbon(path, width, fade_in=0.3, fade_out=0.3)
        bright = (1.0 - 0.65 * r / radius) * rng.uniform(0.45, 1.0)  # Uneven, or the nest reads as a net.
        meshes.append(([(p, uv, (*c[:3], round(c[3] * bright))) for p, uv, c in verts], tris))
    return merged(meshes)


def make_hot_spots(count: int, radius: float, height: float, size: float, seed: int) -> Mesh:
    """Small round lights where the arcs of a nest meet."""
    meshes = []
    for a, r, extra in scatter(count, seed):
        glow = make_glow_ball(size * (0.6 + 0.8 * extra), size * (0.6 + 0.8 * extra), 0.0)
        x, y, z = math.cos(a) * r * radius, math.sin(a) * r * radius, 4.0 + height * extra * (1.0 - r)
        meshes.append(([((px + x, py + y, pz + z), uv, c) for (px, py, pz), uv, c in glow[0]], glow[1]))
    return merged(meshes)


def tinted(mesh: Mesh, *colour: float) -> Mesh:
    """The mesh with darker vertices, so a glow can share a layer, and its one draw call, with the arcs it belongs to."""
    verts, tris = mesh
    return [(p, uv, (*(round(c[k] * colour[k]) for k in range(3)), c[3])) for p, uv, c in verts], tris


def make_haze_column(radius: float, height: float, *, sides: int = 32, rows: int = 12) -> Mesh:
    """An open tube for a layer with haze: clear at its edges, so it reads as a soft shaft of light from every side.

    The game works the haze out at the vertices, so the tube needs many of them, and none doubled at a seam.
    """
    verts, tris = [], []
    for k in range(rows + 1):
        t = (k / rows) ** 1.6  # Denser near the floor, where the player looks.
        alpha = round(255 * min(1.0, 0.75 + 5.0 * t) * min(1.0, (1.0 - t) / 0.6))
        for i in range(sides):
            a = i / sides * math.tau
            verts.append(((math.cos(a) * radius, math.sin(a) * radius, height * t), FLAT, (255, 255, 255, alpha)))
    for k in range(rows):
        for i in range(sides):
            p, q = k * sides + i, k * sides + (i + 1) % sides
            tris += [(p, q, q + sides), (p, q + sides, p + sides)]
    return verts, tris


def build_sky_bolt() -> bytes:
    """Jagged strokes from the sky to the origin in a shaft of violet light. Bright for a tenth of a second, then thin wires that flicker out."""
    model = EffectModel("SkyBolt", loop=False)
    top = SKY_BOLT_HEIGHT
    main = make_bolt_path((20.0, -8.0, top), (0.0, 0.0, 0.0), 0.030, 11, levels=7)
    second = make_bolt_path((-16.0, 24.0, top), (7.0, 5.0, 2.0), 0.034, 23, levels=7)
    third = make_bolt_path((-4.0, -30.0, top), (-8.0, 4.0, 2.0), 0.040, 37, levels=7)
    model.layer("Shaft", make_haze_column(105.0, top), GLOW, duration=0.20, strength=0.20, tint=VIOLET, haze=True, soft=40.0,
                alpha=[(0.0, 0.9), (0.035, 1.0), (0.08, 0.42), (0.20, 0.0)])
    model.layer("Shaft2", make_haze_column(46.0, top), GLOW, duration=0.16, strength=0.30, tint=VIOLET, haze=True, soft=20.0,
                alpha=[(0.0, 1.0), (0.035, 1.0), (0.09, 0.40), (0.16, 0.0)])
    flicker = ((0.0, 0.85), (0.035, 1.0), (0.065, 0.24), (0.095, 0.46))
    model.layer("Sheath", make_bolt_ribbon(main[::2], 34.0, fade_in=0.3), GLOW, duration=0.20, strength=0.62, tint=VIOLET, alpha=[*flicker, (0.20, 0.0)])
    model.layer("Core", make_bolt_ribbon(main, 9.5, fade_in=0.3), GLOW, duration=0.17, strength=2.6, tint=PALE_VOLT, alpha=[*flicker, (0.17, 0.0)])
    model.layer("Second", make_bolt_ribbon(second, 5.5, fade_in=0.3), GLOW, duration=0.19, strength=2.0, tint=PALE_VOLT,
                alpha=[(0.0, 0.5), (0.035, 1.0), (0.07, 0.4), (0.11, 0.75), (0.19, 0.0)])
    model.layer("SecondSheath", make_bolt_ribbon(second[::2], 22.0, fade_in=0.3), GLOW, duration=0.16, strength=0.42, tint=VIOLET,
                alpha=[(0.0, 0.5), (0.035, 1.0), (0.07, 0.4), (0.11, 0.6), (0.16, 0.0)])
    # What is left once the flash is over: hair-thin wires, one after the other.
    for label, path, keys in (("Wire", main, ((0.0, 0.0), (0.06, 0.4), (0.10, 1.0), (0.15, 0.40), (0.20, 0.50), (0.26, 0.12), (0.34, 0.0))),
                              ("Late", third, ((0.0, 0.0), (0.05, 0.3), (0.08, 0.8), (0.14, 0.22), (0.20, 0.40), (0.27, 0.28), (0.32, 0.06), (0.37, 0.14), (0.48, 0.0)))):
        wire = merged([make_bolt_ribbon(path, 4.0, fade_in=0.3), tinted(make_bolt_ribbon(path[::2], 16.0, fade_in=0.3), 0.16, 0.15, 0.24)])
        model.layer(label, wire, GLOW, duration=keys[-1][0], strength=1.25, tint=ARC_VOLT, alpha=keys)
    forks = merged([make_bolt_branches(main, 5, 150.0, 4.0, 5), make_bolt_branches(second, 4, 110.0, 3.6, 9)])
    model.layer("Forks", forks, GLOW, duration=0.22, strength=1.2, tint=ARC_VOLT,
                alpha=[(0.0, 0.5), (0.03, 1.0), (0.08, 0.35), (0.12, 0.7), (0.22, 0.0)])
    return model.build()


def build_bolt_impact() -> bytes:
    """Where the bolt lands, radius 100: a white flash, a nest of small lightning, runners to the rim, sparks and a little smoke."""
    model = EffectModel("BoltImpact", loop=False)
    hit = 0.03  # The original lands the flash 0.05 s after the bolt appears.
    model.layer("Star", make_bursts(10, 50.0, 12.0, 1.5, (-0.5, 1.7), 3), GLOW, duration=0.11, strength=1.3, tint=PALE_VOLT, at=(0.0, 0.0, 16.0),
                alpha=[(0.0, 1.0), (0.04, 0.9), (0.11, 0.0)], scale=[(0.0, 0.8), (0.04, 1.0), (0.11, 0.5)])
    model.layer("Core", make_glow_ball(44.0, 34.0, 7.0), GLOW, duration=hit + 0.14, strength=1.8, tint=PALE_VOLT, soft=6.0,
                alpha=[(0.0, 0.7), (hit, 1.0), (hit + 0.035, 0.55), (hit + 0.08, 0.20), (hit + 0.14, 0.0)],
                scale=[(0.0, 0.55), (hit, 1.0), (hit + 0.035, 0.72), (hit + 0.14, 0.45)])
    model.layer("Air", make_glow_ball(160.0, 100.0, 18.0), GLOW, duration=0.62, strength=0.46, tint=VIOLET, soft=30.0,
                alpha=[(0.0, 0.6), (hit, 1.0), (0.09, 0.70), (0.12, 1.0), (0.19, 0.70), (0.26, 0.90), (0.36, 0.55), (0.62, 0.0)])
    model.layer("Floor", make_impact_disc(112.0, 2.5), GLOW, duration=0.70, strength=0.55, tint=VIOLET, soft=8.0,
                alpha=[(0.0, 0.3), (hit, 1.0), (0.14, 0.60), (0.35, 0.34), (0.70, 0.0)])
    # Thin runners show the radius. Two sets take turns, so no arc stays lit in one place.
    for part, (seed, keys) in enumerate(((3, ((0.0, 0.0), (hit, 1.0), (0.055, 0.8), (0.08, 0.0))),
                                         (8, ((0.0, 0.0), (0.06, 0.0), (0.075, 0.9), (0.10, 0.4), (0.13, 0.6), (0.18, 0.0))))):
        runners = merged([make_floor_runners(5, 18.0, 98.0, 2.2, seed), tinted(make_floor_runners(5, 18.0, 98.0, 12.0, seed, levels=4), 0.13, 0.12, 0.19)])
        model.layer(f"Runners{part}", runners, GLOW, duration=keys[-1][0], strength=0.85, tint=ARC_VOLT, alpha=keys)
    # Nests of short arcs that take turns in the middle. The third one flares up again after the bolt has gone.
    for part, (seed, count, size, keys) in enumerate((
            (5, 30, 44.0, ((0.0, 0.0), (hit, 1.0), (0.06, 0.8), (0.09, 0.0))),
            (9, 32, 42.0, ((0.0, 0.0), (0.06, 0.0), (0.08, 1.0), (0.12, 0.55), (0.15, 0.7), (0.20, 0.0))),
            (13, 34, 38.0, ((0.0, 0.0), (0.16, 0.0), (0.18, 0.8), (0.22, 0.4), (0.26, 1.0), (0.33, 0.35), (0.38, 0.0))),
            (21, 28, 35.0, ((0.0, 0.0), (0.33, 0.0), (0.36, 0.75), (0.41, 0.9), (0.47, 0.25), (0.52, 0.45), (0.60, 0.0))))):
        height = 44.0 - 4.0 * part
        glow = merged([make_arc_cloud(count, size, height, 24.0, 12.0, seed, levels=3), make_hot_spots(9, size * 0.7, height * 0.8, 24.0, seed)])
        nest = merged([make_arc_cloud(count, size, height, 24.0, 2.1, seed), tinted(glow, 0.18, 0.17, 0.27)])
        model.layer(f"Nest{part}", nest, GLOW, duration=keys[-1][0], strength=2.3, tint=ARC_VOLT, alpha=keys)
    # Two soft lights stay in the middle, so the late arcs do not read as roots around an empty spot.
    left, right = (make_glow_ball(size, size * 0.8, 0.0) for size in (30.0, 22.0))
    embers = merged([([((x + dx, y + dy, z + dz), uv, c) for (x, y, z), uv, c in verts], tris)
                     for (verts, tris), (dx, dy, dz) in ((left, (-9.0, 5.0, 14.0)), (right, (15.0, -8.0, 8.0)))])
    model.layer("Embers", embers, GLOW, duration=0.62, strength=1.15, tint=(0.62, 0.62, 1.0), soft=8.0,
                alpha=[(0.0, 0.0), (0.10, 0.0), (0.16, 0.45), (0.21, 0.40), (0.27, 1.0), (0.34, 0.55), (0.41, 0.80), (0.62, 0.0)])
    ring = make_expanding_ring(84.0, 100.0, segments=48, z_height=4.0, jagged_outer=5.0, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    model.layer("Ring", ([(p, FLAT, c) for p, _, c in ring[0]], ring[1]), GLOW, duration=0.32, strength=0.42, tint=(0.56, 0.54, 1.0),
                alpha=[(0.0, 0.0), (hit, 0.9), (0.14, 0.45), (0.32, 0.0)], scale=[(0.0, 0.15), (hit, 0.25), (0.12, 0.80), (0.32, 1.0)])
    sparks = make_spark_debris_cloud(26, 14.0, 104.0, 5.0, 72.0, 9.0, 2.2, WHITE, (225, 225, 255, 215), 4)
    model.layer("Sparks", sparks, SPARKS, duration=0.72, strength=2.6, tint=(0.78, 0.80, 1.0),
                alpha=[(0.0, 0.0), (hit, 1.0), (0.30, 0.8), (0.72, 0.0)], scale=[(0.0, 0.10), (hit, 0.18), (0.18, 0.82), (0.72, 1.14)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.18, (0.0, 0.0, 8.0)), (0.72, (0.0, 0.0, -22.0))])
    model.layer("Smoke", make_dust_puffs(6, 42.0, 74.0, 15.0, 6, flat=3, squash=0.6), DUST, duration=1.15, strength=1.0, tint=(0.44, 0.43, 0.50), soft=6.0,
                cover=True, alpha=[(0.0, 0.0), (0.05, 0.0), (0.16, 0.42), (0.45, 0.30), (1.15, 0.0)],
                scale=[(0.0, 0.4), (0.05, 0.5), (0.16, 0.85), (1.15, 1.30)])
    return model.build()


# ---------------------------------------------------------------------------
# A bursting pod of poison: Poisonburst Arrow
# ---------------------------------------------------------------------------
# Times, counts and proportions follow the PoE2 1.0.0 effect definitions and its official clip; the shapes are ours.
# Both models have radius 100. The burst hangs where the arrow hit, the ring and its fog lie on the floor below.
FILM = r"textures\effects\fluidsubsplatfilm.dds"       # Torn sheets of liquid, 2 x 4 cells.
LIQUID = r"textures\effects\fxfluidstreamatlus.dds"    # Two thick gouts, one above the other, pointing along U.
STREAMS = r"textures\effects\fluidstreams02.dds"       # Four thin gouts.
DROPS = r"textures\effects\fluiddrops.dds"             # Single drops, 4 x 2 cells.
SPLASH = r"textures\effects\fxsplash02sub_whiteralpha.dds"  # Heaps of drops, 4 x 4 cells.
SMOKE = r"textures\effects\fxsmokesub.dds"             # One thick puff.
TOXIC = (0.62, 0.72, 0.26)
PALE_TOXIC = (0.80, 0.84, 0.54)
MURK = (0.38, 0.42, 0.27)


def sphere_directions(count: int, low: float, high: float, seed: int) -> list[tuple[float, float, float]]:
    """Directions spread evenly over the part of a sphere between two heights (-1 to 1)."""
    found = []
    for i in range(count):
        z = low + (high - low) * (i + 0.5) / count
        a, r = i * 2.3999632297 + seed, math.sqrt(max(0.0, 1.0 - z * z))
        found.append((math.cos(a) * r, math.sin(a) * r, z))
    return found


def make_card(center: Sequence[float], along_u: Sequence[float], along_v: Sequence[float], cell: tuple[float, float, float, float],
              near: int = 255, far: int = 255) -> Mesh:
    """A flat card from its middle and two half edges. cell is (u0, v0, u1, v1), near and far the opacity at u0 and u1."""
    verts = [(tuple(center[k] + along_u[k] * s + along_v[k] * t for k in range(3)),
              (cell[0] if s < 0 else cell[2], cell[1] if t < 0 else cell[3]), (255, 255, 255, near if s < 0 else far))
             for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    return verts, [(0, 1, 2), (0, 2, 3)]


def make_jets(paths: Sequence[tuple[float, float, float]], width: float, seed: int, *, start: float = 6.0) -> Mesh:
    """A few thick gouts, each two crossed cards that thin out at the far end. A path is (turn, rise, length), angles in radians."""
    rng = random.Random(seed)
    verts, tris = [], []
    for i, (turn, rise, length) in enumerate(paths):
        d = (math.cos(turn) * math.cos(rise), math.sin(turn) * math.cos(rise), math.sin(rise))
        side = (-math.sin(turn), math.cos(turn), 0.0)
        wide, row = width * rng.uniform(0.8, 1.2) * 0.5, (i + seed) % 2
        for across in (side, cross3(side, d)):
            b = len(verts)
            for s, alpha in ((0.0, 120), (0.2, 255), (0.8, 255), (1.0, 0)):
                for t, v in ((-1.0, row / 2 + 0.01), (1.0, row / 2 + 0.49)):
                    verts.append((tuple(d[k] * (start + length * s) + across[k] * wide * t for k in range(3)), (0.02 + 0.96 * s, v), (255, 255, 255, alpha)))
            for k in (0, 2, 4):
                tris += [(b + k, b + k + 2, b + k + 1), (b + k + 1, b + k + 2, b + k + 3)]
    return verts, tris


def make_gouts(count: int, length: float, width: float, start: float, rows: int, seed: int, *, low: float = -0.55, high: float = 1.0) -> Mesh:
    """Liquid thrown outwards in every direction, one card each, turned about its own path so that none hides from every side at once."""
    rng = random.Random(seed)
    meshes = []
    for i, d in enumerate(sphere_directions(count, low, high, seed)):
        size, roll = rng.uniform(0.6, 1.0), rng.uniform(0.0, math.pi)
        side = normalize3(cross3(d, (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)))
        up = cross3(side, d)
        across = tuple((side[k] * math.cos(roll) + up[k] * math.sin(roll)) * width * size * 0.5 for k in range(3))
        half = length * size * 0.5
        row = (i * 3 + seed) % rows
        cell = (0.0, row / rows, 1.0, (row + 1) / rows)
        meshes.append(make_card(tuple(c * (start + half) for c in d), tuple(c * half for c in d), across, cell, 200, 255))
    return merged(meshes)


def make_torn_shell(count: int, radius: float, size: float, squash: float, seed: int, *, low: float, high: float, lean: float = 0.0) -> Mesh:
    """Torn sheets that face outwards over a flattened ball. lean tips them back, towards lying on the floor."""
    rng = random.Random(seed)
    meshes = []
    for i, d in enumerate(sphere_directions(count, low, high, seed)):
        out = normalize3((d[0], d[1], 0.0))
        side = (-out[1], out[0], 0.0)
        tip = math.asin(d[2]) + lean
        up = tuple(-out[k] * math.sin(tip) for k in range(2)) + (math.cos(tip),)
        turn, half = rng.uniform(-0.5, 0.5), size * rng.uniform(0.38, 0.62)
        u = tuple((side[k] * math.cos(turn) + up[k] * math.sin(turn)) * half for k in range(3))
        v = tuple((up[k] * math.cos(turn) - side[k] * math.sin(turn)) * half for k in range(3))
        far = radius * rng.uniform(0.86, 1.0)
        column, row = i % 2, (i * 3 + seed) % 4
        cell = (column / 2 + 0.01, row / 4 + 0.005, column / 2 + 0.49, row / 4 + 0.245)
        meshes.append(make_card((d[0] * far, d[1] * far, d[2] * far * squash), u, v, cell if i % 3 else (cell[2], cell[1], cell[0], cell[3])))
    return merged(meshes)


def make_spurts(count: int, spread: float, length: float, width: float, start: float, rows: int, seed: int, *, lift: float = 0.0) -> Mesh:
    """Liquid thrown out round +Y, one card each, turned about its own path."""
    rng = random.Random(seed)
    meshes = []
    for i, d in enumerate(cone_directions(count, spread, seed, lift=lift)):
        size, roll = rng.uniform(0.55, 1.0), rng.uniform(0.0, math.pi)
        side = normalize3(cross3(d, (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)))
        up = cross3(side, d)
        across = tuple((side[k] * math.cos(roll) + up[k] * math.sin(roll)) * width * size * 0.5 for k in range(3))
        half, row = length * size * 0.5, (i * 3 + seed) % rows
        meshes.append(make_card(tuple(c * (start + half) for c in d), tuple(c * half for c in d), across, (0.0, row / rows, 1.0, (row + 1) / rows), 200, 255))
    return merged(meshes)


def make_drops(count: int, r_min: float, r_max: float, size: float, seed: int, *, low: float = -0.3, high: float = 0.95) -> Mesh:
    """Single drops around the origin, two crossed cards each, with their tails towards the middle."""
    rng = random.Random(seed)
    meshes = []
    for i, d in enumerate(sphere_directions(count, low, high, seed)):
        side = normalize3(cross3(d, (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)))
        half, r = size * rng.uniform(0.35, 0.75), r_min + (r_max - r_min) * rng.random()
        column, row = i % 4, (i // 4 + seed) % 2
        cell = (column / 4 + 0.01, row / 2 + 0.02, column / 4 + 0.24, row / 2 + 0.48)
        for across in (side, cross3(side, d)):
            meshes.append(make_card(tuple(c * r for c in d), tuple(c * half * 0.6 for c in across), tuple(-c * half for c in d), cell))
    return merged(meshes)


def make_splash_crown(count: int, radius: float, size: float, lean: float, seed: int) -> Mesh:
    """Heaps of drops standing around a circle, unevenly large and unevenly far, with gaps between them. Every other one is
    smaller and leans back in, so that the near side shows as well as the far side without covering the view."""
    rng = random.Random(seed)
    verts, tris = [], []
    for i in range(count):
        a = (i + rng.uniform(-0.35, 0.35)) / count * math.tau
        inward = i % 2 == 0
        half, r = size * rng.uniform(0.3, 0.7) * (0.7 if inward else 1.0), radius * rng.uniform(0.76, 1.0)
        tip, column, flip = lean * rng.uniform(0.5, 1.3) * (-0.7 if inward else 1.0), rng.randrange(4), rng.random() < 0.5
        if rng.random() < 0.3:
            continue
        out, side = (math.cos(a), math.sin(a), 0.0), (-math.sin(a), math.cos(a), 0.0)
        up = (out[0] * math.sin(tip), out[1] * math.sin(tip), math.cos(tip))
        b = len(verts)
        for s, alpha in ((-1.0, 0), (-0.55, 255), (0.55, 255), (1.0, 0)):  # The ends fade, so that no piece is cut off.
            u = (column + 0.5 + 0.48 * (-s if flip else s)) / 4
            for t, v in ((-0.15, 0.237), (1.85, 0.02)):  # Only the first row of the texture is torn along its top.
                verts.append((tuple(out[k] * r + side[k] * s * half * 1.5 + up[k] * t * half for k in range(3)), (u, v), (255, 255, 255, alpha)))
        for k in (0, 2, 4):
            tris += [(b + k, b + k + 2, b + k + 1), (b + k + 1, b + k + 2, b + k + 3)]
    return verts, tris


def make_floor_gouts(count: int, r_in: float, r_out: float, width: float, seed: int) -> Mesh:
    """Liquid lying on the floor that runs outwards from the middle, unevenly far and mostly to one side."""
    rng = random.Random(seed)
    meshes = []
    for i in range(count):
        a = seed + (i / count) ** 1.4 * math.tau
        reach = r_in + (r_out - r_in) * rng.uniform(0.55, 1.0)
        out, half, wide, row = (math.cos(a), math.sin(a)), (reach - r_in) * 0.5, width * rng.uniform(0.7, 1.2) * 0.5, i % 2
        z = 2.5 + i * 0.25
        meshes.append(make_card((out[0] * (r_in + half), out[1] * (r_in + half), z), (out[0] * half, out[1] * half, 0.0),
                                (-out[1] * wide, out[0] * wide, 0.0), (0.02, row / 2 + 0.01, 0.98, row / 2 + 0.49), 90, 255))
    return merged(meshes)


def make_puffs(count: int, spread: float, size: float, seed: int, *, squash: float = 0.8, tip: float = 0.6, flat: int = 0) -> Mesh:
    """One thick puff of smoke per card, turned every way around the origin and leaning by up to tip. The last ones lie flat."""
    rng = random.Random(seed)
    meshes = []
    for i, (a, r, extra) in enumerate(scatter(count + flat, seed)):
        turn, half = rng.uniform(0.0, math.tau), 0.5 * size * rng.uniform(0.75, 1.25)
        lean = math.pi * 0.5 if i >= count else rng.uniform(-tip, tip)
        side = (math.cos(turn), math.sin(turn), 0.0)
        down = (-side[1] * math.sin(lean), side[0] * math.sin(lean), -math.cos(lean))
        tall = 1.0 if i >= count else squash
        middle = (math.cos(a) * r * spread, math.sin(a) * r * spread, (extra - 0.5) * spread * squash)
        meshes.append(make_card(middle, tuple(c * half for c in side), tuple(c * half * tall for c in down), (0.0, 0.0, 1.0, 1.0)))
    return merged(meshes)


def build_poison_burst() -> bytes:
    """The pod bursts at the point of impact: a dull yellow blow, gouts of liquid, drops, then a round bank of mustard-green gas that hangs for a second.

    The thick liquid covers instead of glowing: glowing sheets that overlap burn out to one flat neon shape. Cards fade
    when seen from the side, where they would show as streaks.
    """
    model = EffectModel("PoisonBurst", loop=False)
    for part, (count, spread, size, level, last, shade, seed) in enumerate(((20, 40.0, 104.0, 1.0, 0.95, 1.0, 5), (22, 66.0, 86.0, 0.85, 1.25, 0.84, 16))):
        model.layer(f"Cloud{part}", make_puffs(count, spread, size, seed, squash=0.8, tip=0.8, flat=3), SMOKE, duration=last, strength=1.75, tint=tuple(c * shade for c in (0.47, 0.50, 0.25)), soft=12.0, cover=True, lit=0.55, haze=True,
                    alpha=[(0.0, 0.0), (0.03, level), (0.28, level * 0.85), (last * 0.6, level * 0.42), (last, 0.0)], scale=[(0.0, 0.30), (0.05, 0.74), (0.14, 1.0), (last, 1.26)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 2.0)), (last, (0.0, 0.0, -10.0))])
    model.layer("Gouts", make_gouts(20, 84.0, 66.0, 5.0, 2, 3), LIQUID, duration=0.24, strength=1.0, tint=(0.62, 0.62, 0.26), soft=8.0, cover=True, lit=0.4, haze=True,
                alpha=[(0.0, 0.7), (0.025, 0.95), (0.09, 0.85), (0.14, 0.42), (0.24, 0.0)], scale=[(0.0, 0.50), (0.025, 0.80), (0.07, 1.0), (0.24, 1.14)])
    model.layer("Streams", make_gouts(10, 100.0, 26.0, 10.0, 4, 11, low=-0.4), STREAMS, duration=0.32, strength=0.55, tint=(0.80, 0.80, 0.42), soft=6.0,
                alpha=[(0.0, 0.6), (0.025, 1.0), (0.12, 0.6), (0.32, 0.0)], scale=[(0.0, 0.30), (0.04, 0.72), (0.09, 1.0), (0.32, 1.15)])
    model.layer("Air", make_glow_ball(190.0, 170.0, 0.0), GLOW, duration=0.20, strength=0.5, tint=(0.72, 0.70, 0.30), soft=30.0, haze=True,
                alpha=[(0.0, 0.9), (0.04, 1.0), (0.09, 0.40), (0.20, 0.0)], scale=[(0.0, 0.6), (0.04, 1.0), (0.20, 1.05)])
    model.layer("Core", make_glow_ball(110.0, 110.0, 0.0), GLOW, duration=0.09, strength=1.4, tint=(0.92, 0.92, 0.62), soft=10.0, haze=True,
                alpha=[(0.0, 1.0), (0.035, 0.9), (0.06, 0.25), (0.09, 0.0)], scale=[(0.0, 0.9), (0.03, 1.0), (0.09, 0.6)])
    model.layer("Drops", make_drops(30, 36.0, 118.0, 10.0, 7), DROPS, duration=0.75, strength=1.1, tint=(0.64, 0.66, 0.28), soft=3.0, cover=True, lit=0.4,
                alpha=[(0.0, 0.0), (0.03, 1.0), (0.35, 0.9), (0.75, 0.0)], scale=[(0.0, 0.30), (0.05, 0.60), (0.18, 0.94), (0.75, 1.20)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.18, (0.0, 0.0, 6.0)), (0.42, (0.0, 0.0, -14.0)), (0.75, (0.0, 0.0, -66.0))])
    return model.build()


def build_poison_ring() -> bytes:
    """What the burst does to the floor, out to the damage radius: a crown of drops, a green light and low fog."""
    model = EffectModel("PoisonRing", loop=False)
    grow_out = [(0.0, 0.35), (0.03, 0.66), (0.10, 0.90), (0.30, 1.0)]
    fog = make_puffs(10, 62.0, 78.0, 4, squash=0.42, tip=0.5, flat=6)
    model.layer("Fog", ([((x, y, max(3.0, z + 14.0)), uv, c) for (x, y, z), uv, c in fog[0]], fog[1]), SMOKE, duration=1.35, strength=1.5, tint=MURK,
                soft=8.0, cover=True, lit=0.8, haze=True, alpha=[(0.0, 0.20), (0.04, 0.45), (0.15, 0.65), (0.45, 0.38), (1.35, 0.0)],
                scale=[(0.0, 0.45), (0.04, 0.72), (0.15, 0.92), (1.35, 1.10)])
    model.layer("Floor", make_impact_disc(125.0, 2.5), GLOW, duration=0.28, strength=0.36, tint=TOXIC, soft=8.0,
                alpha=[(0.0, 0.7), (0.025, 1.0), (0.09, 0.50), (0.28, 0.0)])
    model.layer("Runs", make_floor_gouts(9, 10.0, 96.0, 52.0, 2), LIQUID, duration=0.42, strength=0.8, tint=(0.58, 0.60, 0.26), cover=True, lit=0.6,
                alpha=[(0.0, 0.4), (0.04, 0.85), (0.12, 0.80), (0.22, 0.45), (0.42, 0.0)], scale=grow_out)
    model.layer("Crown", make_splash_crown(24, 94.0, 27.0, 0.8, 8), SPLASH, duration=0.34, strength=0.95, tint=TOXIC, soft=4.0, cover=True, lit=0.4, haze=True,
                alpha=[(0.0, 0.5), (0.03, 0.9), (0.13, 1.0), (0.22, 0.55), (0.34, 0.0)], scale=grow_out)
    model.layer("Rim", make_torn_shell(14, 94.0, 46.0, 0.25, 8, low=0.05, high=0.25, lean=0.55), FILM, duration=0.30, strength=0.60, tint=TOXIC, soft=4.0, haze=True,
                alpha=[(0.0, 0.4), (0.03, 0.9), (0.13, 1.0), (0.30, 0.0)], scale=grow_out)
    ring = make_expanding_ring(78.0, 100.0, segments=48, z_height=6.0, jagged_outer=5.0, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    model.layer("Ring", ([(p, FLAT, c) for p, _, c in ring[0]], ring[1]), GLOW, duration=0.26, strength=0.12, tint=TOXIC,
                alpha=[(0.0, 0.7), (0.03, 1.0), (0.12, 0.8), (0.26, 0.0)], scale=grow_out)
    return model.build()


# ---------------------------------------------------------------------------
# The stuck arrow of Stormcaller Arrow, until its bolt falls
# ---------------------------------------------------------------------------
# storm_spark loops for as long as the arrow waits, and the runtime scales it up. storm_charge is the last stretch: it
# swells, flares and is gone as the bolt comes down. Both hang where the arrow is stuck and keep their size.
STORM_CHARGE_SEC = 0.95  # From the start of storm_charge to the bolt. Must equal kStormChargeSec (--check compares them).
CHARGE_BLUE = (0.38, 0.45, 1.0)


def make_arc_ball(count: int, reach: float, width: float, seed: int, *, levels: int = 4) -> Mesh:
    """Jagged arcs around a charged point, unevenly long and bright. They veer off sideways: straight ones would read as spines."""
    rng = random.Random(seed)
    meshes = []
    for i, d in enumerate(sphere_directions(count, -0.85, 0.95, seed)):
        near, far = reach * rng.uniform(0.06, 0.45), reach * rng.uniform(0.40, 1.0)
        aim = normalize3(tuple(c + rng.uniform(-0.85, 0.85) for c in d))
        path = make_bolt_path(tuple(near * c for c in d), tuple(far * c for c in aim), 0.21, seed * 29 + i, levels=levels)
        bright = rng.uniform(0.45, 1.0)
        verts, tris = make_bolt_ribbon(path, width, taper=0.45, fade_out=0.6)
        meshes.append(([(p, uv, (*c[:3], round(c[3] * bright))) for p, uv, c in verts], tris))
    return merged(meshes)


def make_rising_arcs(count: int, radius: float, drop: float, width: float, seed: int) -> Mesh:
    """Lightning that climbs from points around the feet and bends in to the middle, with a faint light where it leaves the floor."""
    rng = random.Random(seed)
    meshes = []
    for i in range(count):
        a, r = seed + (i * 2.3999632297 + rng.uniform(-0.6, 0.6)), radius * rng.uniform(0.35, 1.0)
        foot = (math.cos(a) * r, math.sin(a) * r, -drop * rng.uniform(0.85, 1.0))
        lean = rng.uniform(0.45, 0.85)
        knee = (foot[0] * lean, foot[1] * lean, foot[2] * rng.uniform(0.1, 0.5) + rng.uniform(0.0, 24.0))
        path = make_bolt_path(foot, knee, 0.14, seed * 37 + i, levels=4) + make_bolt_path(knee, (0.0, 0.0, 0.0), 0.14, seed * 41 + i, levels=4)[1:]
        meshes += [make_bolt_ribbon(path, width, fade_in=0.08), tinted(make_bolt_ribbon(path[::2], width * 7.0, fade_in=0.08), 0.16, 0.15, 0.24)]
        verts, tris = make_glow_ball(34.0, 26.0, 0.0)
        meshes.append(tinted(([(tuple(p[k] + foot[k] for k in range(3)), uv, c) for p, uv, c in verts], tris), 0.10, 0.11, 0.20))
    return merged(meshes)


def make_star(count: int, length: float, width: float, seed: int) -> Mesh:
    """Straight thin rays in every direction, unevenly long."""
    meshes = []
    for i, d in enumerate(sphere_directions(count, -0.9, 0.95, seed)):
        size = length * (0.40 + 0.60 * ((i * 53 + seed * 29) % 100) / 100.0)
        path = [tuple(c * size * t for c in d) for t in (0.0, 0.15, 0.5, 1.0)]
        meshes.append(make_bolt_ribbon(path, width, taper=0.12, fade_out=0.85))
    return merged(meshes)


def crackle(*windows: tuple[float, float, float], end: float) -> list[tuple[float, float]]:
    """Opacity keys that light a layer in each (from, to, level) window, with a dip in its middle."""
    keys = [(0.0, 0.0)]
    for t0, t1, level in windows:
        span = t1 - t0
        keys += [(max(t0, 0.001), 0.0), (t0 + span * 0.15, level), (t0 + span * 0.45, level * 0.40), (t0 + span * 0.62, level * 0.85), (t1, 0.0)]
    return keys + [(end, 0.0)]


def build_storm_spark() -> bytes:
    """A waiting arrow: a violet-white light and a nest of short arcs that keep changing places. Radius about 60."""
    model = EffectModel("StormSpark", loop=True)
    model.layer("Air", make_glow_ball(170.0, 170.0, 0.0), GLOW, duration=0.46, strength=0.50, tint=INDIGO, soft=16.0, haze=True, alpha=pulse(0.46, 0.65, 1.0))
    model.layer("Core", make_glow_ball(34.0, 34.0, 0.0), GLOW, duration=0.23, strength=1.5, tint=(0.80, 0.80, 1.0), alpha=pulse(0.23, 0.55, 1.0))
    seeds = (4, 15, 26, 33, 47)
    add_flicker(model, "Trunk", [make_arc_ball(8, 64.0, 5.6, seed) for seed in seeds], step=0.09, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True)
    add_flicker(model, "Arc", [make_arc_ball(8, 64.0, 2.1, seed) for seed in seeds], step=0.09, strength=2.1, tint=(0.80, 0.80, 1.0))
    for part in range(2):
        length = 0.5 + 0.2 * part
        model.layer(f"Sparks{part}", make_orbiting_sparks(count=9, r_min=10.0, r_max=46.0, size=2.6, color=WHITE, seed=5 + part * 7), SPARKS, duration=length, strength=2.6, tint=(0.70, 0.68, 1.0),
                    alpha=[(0.0, 0.0), (length * 0.25, 1.0), (length * 0.6, 0.8), (length, 0.0)], scale=[(0.0, 0.55), (length, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (length, (0.0, 0.0, -10.0))])
    return model.build()


def build_storm_charge() -> bytes:
    """The last stretch before the bolt: a growing violet ball, nests of arcs that reach further each time, lightning climbing up from the floor, and a flare that cuts off."""
    model = EffectModel("StormCharge", loop=False)
    hit, end = STORM_CHARGE_SEC, STORM_CHARGE_SEC + 0.07
    model.layer("Air", make_glow_ball(260.0, 260.0, 0.0), GLOW, duration=end, strength=0.62, tint=INDIGO, soft=22.0, haze=True, alpha=[(0.0, 0.0), (0.12, 0.35), (0.50, 0.6), (0.86, 1.0), (hit, 1.0), (end, 0.0)],
                scale=[(0.0, 0.35), (0.50, 0.68), (0.86, 1.10), (hit, 1.35), (end, 0.60)])
    model.layer("Body", make_glow_ball(84.0, 84.0, 0.0), GLOW, duration=end, strength=1.15, tint=(0.36, 0.33, 1.0), cover=True, lit=0.0, alpha=[(0.0, 0.0), (0.12, 0.5), (0.6, 0.85), (hit, 1.0), (end, 0.0)],
                scale=[(0.0, 0.25), (0.50, 0.60), (0.87, 1.05), (hit, 1.20), (end, 0.4)])
    steps = 21  # The flicker gets brighter towards the end.
    flicker = [(i * 0.043, (0.25 + 0.75 * (i / steps) ** 1.3) * (1.0 if i % 2 else 0.55)) for i in range(steps)]
    model.layer("Core", make_glow_ball(44.0, 44.0, 0.0), GLOW, duration=end, strength=1.6, tint=(0.84, 0.84, 1.0), soft=5.0,
                alpha=[*flicker, (hit, 1.0), (end, 0.0)], scale=[(0.0, 0.35), (0.50, 0.62), (0.87, 1.10), (0.92, 1.20), (hit, 1.20), (end, 0.4)])
    model.layer("Flare", merged([make_star(24, 96.0, 21.0, 18), tinted(make_star(5, 124.0, 12.0, 41), 0.6, 0.6, 0.7)]), GLOW, duration=end, strength=1.1, tint=(0.80, 0.80, 1.0),
                alpha=[(0.0, 0.0), (0.875, 0.0), (0.905, 0.8), (hit, 1.0), (end, 0.0)], scale=[(0.0, 0.25), (0.875, 0.25), (0.92, 1.0), (end, 0.7)])
    # Each nest of arcs lights up twice, and every flash reaches further than the one before it: a smaller one would read as losing power.
    for part, (seed, count) in enumerate(((3, 8), (12, 9), (21, 10), (33, 12))):
        first, second = 0.02 + 0.105 * part, 0.44 + 0.115 * part
        keys = crackle((first, first + 0.17, 0.36 + 0.12 * part), (second, second + 0.17, 0.75 + 0.25 * part / 3), end=end)
        reach = [(0.0, 0.50), (first, 0.50 + 0.07 * part), (first + 0.17, 0.60 + 0.07 * part), (second, 0.80 + 0.10 * part), (second + 0.17, 0.95 + 0.12 * part), (end, 1.35)]
        model.layer(f"Trunks{part}", make_arc_ball(count, 86.0, 7.0, seed), GLOW, duration=end, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True, lit=0.0, alpha=keys, scale=reach)
        model.layer(f"Arcs{part}", make_arc_ball(count, 86.0, 2.6, seed), GLOW, duration=end, strength=2.2, tint=(0.80, 0.80, 1.0), alpha=keys, scale=reach)
    # One at a time, then two, and never the same one again: a fixed ring of them would read as legs.
    for part, (seed, count, start, last, level) in enumerate(((2, 1, 0.0, 0.14, 0.7), (9, 1, 0.12, 0.28, 0.8), (16, 1, 0.26, 0.42, 0.8),
                                                               (29, 2, 0.40, 0.55, 0.9), (37, 1, 0.56, 0.72, 0.9), (44, 2, 0.70, 0.88, 1.0))):
        model.layer(f"Climb{part}", make_rising_arcs(count, 78.0, 80.0, 3.0, seed), GLOW, duration=end, strength=1.7, tint=ARC_VOLT,
                    alpha=crackle((start, last, level), end=end))
    motes = make_spark_debris_cloud(24, 26.0, 104.0, -50.0, 60.0, 13.0, 2.6, WHITE, WHITE, 11)
    model.layer("Motes", motes, SPARKS, duration=end, strength=2.5, tint=(0.70, 0.68, 1.0), alpha=[(0.0, 0.0), (0.2, 0.7), (0.8, 1.0), (hit, 0.0), (end, 0.0)], scale=[(0.0, 1.35), (hit, 0.15), (end, 0.15)])
    return model.build()


# ---------------------------------------------------------------------------
# What stays behind after Ice Nova, Fireball, Frostbolt and Aftershock
# ---------------------------------------------------------------------------
# These play on top of the bursts above, start 0.02-0.15 s after them and are gone within 4 s. They have to stay easy to
# see through: a caster lays down several before the first one ends. Whatever covers the view stays low or thin.
FROST_GRAIN = r"textures\effects\cloudtilefrostsmall.dds"  # Fine white grain.
CRACKS = r"textures\effects\fxcrackstile.dds"              # Forking veins.
SOOT = (0.30, 0.26, 0.23)
COLD_FOG = (0.82, 0.88, 0.96)
EARTH = (0.42, 0.37, 0.31)
# How long each model lasts. The runtime keeps it alive that long, so core/Linger.h must say the same (--check compares them).
AFTER_SEC = {"kIceAfterSec": 4.0, "kFireSmokeSec": 2.6, "kFireEmbersSec": 3.9, "kFrostAfterSec": 2.5, "kSlamAfterSec": 3.9,
             "kStormScarSec": 6.0, "kHeraldIceSec": 2.5, "kHeraldAshSec": 2.7, "kPlagueStreamSec": 0.7, "kPlagueSplashSec": 1.4}


def build_after(model: EffectModel, field: str) -> bytes:
    """The finished model, if its longest layer ends when AFTER_SEC says."""
    if model.length != AFTER_SEC[field]:
        raise ValueError(f"{model.name} lasts {model.length} s, but {field} is {AFTER_SEC[field]}")
    return model.build()


def make_ragged_disc(radius: float, z: float, tile: float, seed: int, *, spokes: int = 60, reach: float = 0.34, middle: float = 1.0, uneven: float = 0.2) -> Mesh:
    """A flat patch whose edge runs out in uneven tongues. middle is how solid its centre is, uneven how patchy it gets further out."""
    rng = random.Random(seed)
    rows = ((0.0, middle), (0.30, middle), (0.55, 1.0), (0.80, 0.72), (1.0, 0.0))
    ends = [1.0 - reach * rng.random() ** 1.4 for _ in range(spokes)]
    verts, tris = [], []
    for part, shown in rows:
        for i, end in enumerate(ends):
            a = i / spokes * math.tau
            r = radius * part * (1.0 + (end - 1.0) * part * part)
            x, y = r * math.cos(a), r * math.sin(a)
            streak = 1.0 - uneven * rng.random() * min(1.0, part * 1.6)
            verts.append(((x, y, z), (x / radius * tile * 0.5, y / radius * tile * 0.5), (255, 255, 255, round(255 * shown * streak))))
    for ring in range(len(rows) - 1):
        for i in range(spokes):
            p, q = ring * spokes + i, ring * spokes + (i + 1) % spokes
            tris += [(p, p + spokes, q + spokes), (p, q + spokes, q)]
    return verts, tris


def make_drift(radius: float, z: float, tile: float, seed: int, *, spokes: int = 48, uneven: float = 0.35) -> Mesh:
    """A soft patch of powder on the floor, with a lobed outline and thinner spots instead of tongues."""
    rng = random.Random(seed)
    waves = [(n, rng.uniform(0.0, math.tau), rng.uniform(0.5, 1.0) / n ** 0.5) for n in (2, 3, 5, 7, 11)]
    total = sum(size for _, _, size in waves)
    rows = ((0.0, 1.0), (0.22, 1.0), (0.42, 0.92), (0.60, 0.74), (0.76, 0.46), (0.89, 0.18), (1.0, 0.0))
    verts, tris = [], []
    for ring, (part, shown) in enumerate(rows):
        for i in range(spokes):
            a = i / spokes * math.tau
            lobe = sum(size * math.sin(n * a + turn) for n, turn, size in waves) / total
            r = radius * part * (0.80 + 0.36 * lobe * min(1.0, part * 1.5))
            x, y = r * math.cos(a), r * math.sin(a)
            patch = 0.5 + 0.5 * math.sin(3.0 * a + 1.9 * ring + seed) * math.cos(5.0 * a - 1.3 * ring)
            verts.append(((x, y, z), (x / radius * tile * 0.5, y / radius * tile * 0.5), (255, 255, 255, round(255 * shown * (1.0 - uneven * patch * min(1.0, part * 2.0))))))
    for ring in range(len(rows) - 1):
        for i in range(spokes):
            p, q = ring * spokes + i, ring * spokes + (i + 1) % spokes
            tris += [(p, p + spokes, q + spokes), (p, q + spokes, q)]
    return verts, tris


# Outlines of ice, foot to tip: how far along, how wide. A width of 0 closes the body.
GEM = ((0.0, 0.0), (0.20, 0.66), (0.44, 1.0), (0.70, 0.80), (0.88, 0.42), (1.0, 0.0))
ICICLE = ((0.0, 1.0), (0.07, 0.90), (0.18, 1.0), (0.31, 0.70), (0.42, 0.78), (0.55, 0.48), (0.67, 0.54), (0.80, 0.27), (0.91, 0.20), (1.0, 0.0))
STUMP = ((0.0, 1.15), (0.09, 1.0), (0.22, 0.76), (0.27, 0.86), (0.42, 0.55), (0.47, 0.64), (0.62, 0.37), (0.67, 0.44), (0.81, 0.21), (0.86, 0.25), (1.0, 0.06))
PILLAR = ((0.0, 1.05), (0.16, 1.0), (0.40, 0.84), (0.62, 0.68), (0.82, 0.44), (0.94, 0.20), (1.0, 0.0))
BOULDER = ((0.0, 0.0), (0.09, 0.55), (0.27, 0.90), (0.52, 1.0), (0.76, 0.82), (0.92, 0.46), (1.0, 0.0))
CHUNK = ((0.0, 0.0), (0.14, 0.78), (0.52, 1.0), (0.86, 0.70), (1.0, 0.0))
SPUR = ((0.0, 0.92), (0.30, 1.0), (0.52, 0.80), (0.78, 0.42), (1.0, 0.0))
SLAB = ((0.0, 0.0), (0.02, 0.88), (0.50, 1.0), (0.98, 0.80), (1.0, 0.0))
NEEDLE = ((0.0, 0.80), (0.20, 1.0), (0.56, 0.60), (1.0, 0.0))
PRISM = ((0.0, 0.90), (0.72, 1.0), (0.87, 0.56), (1.0, 0.0))
BLOCK = ((0.0, 0.0), (0.03, 0.90), (0.72, 1.0), (0.87, 0.56), (1.0, 0.0))  # A prism broken off at both ends. A bare PRISM is open at the foot.
SHARD = ((0.0, 0.0), (0.34, 1.0), (0.62, 0.72), (1.0, 0.0))
DEEP_BLUE, PALE_BLUE = (26, 46, 70), (96, 118, 140)  # Thick and thin clear ice.
ICE_EDGE = 0.27  # The light along the edges of clear ice where add_ice is asked for edge 1.


def make_hewn(foot: Sequence[float], way: Sequence[float], long: float, wide: float, outline: Sequence[tuple[float, float]], seed: int, *, sides: int = 7, rough: float = 0.22,
              smooth: bool = False, bend: float = 0.25, tones: Sequence[Sequence[int]] = (), clear: tuple[int, int] = (255, 255)) -> Mesh:
    """One piece of ice or rock with its outline laid round a line from foot along way. rough is how uneven its edges are, bend how far the line wanders.
    tones are the dark and the light colour of its faces, clear the alpha at its foot and at its tip.

    smooth keeps the corners round as if they had melted; otherwise every face is cut flat.
    """
    rng = random.Random(seed * 7919 + sides)
    axis = normalize3(tuple(way))
    side = normalize3(cross3(axis, (0.0, 0.0, 1.0) if abs(axis[2]) < 0.9 else (1.0, 0.0, 0.0)))
    up, turn = cross3(side, axis), rng.uniform(0.0, math.tau)
    ridge = [rng.uniform(1.0 - rough, 1.0 + rough) for _ in range(sides)]
    rings, sway = [], (0.0, 0.0)
    for along, width in outline:
        sway = tuple(c + rng.gauss(0.0, bend * 0.5) * wide * 0.5 for c in sway) if 0.0 < along < 1.0 else sway
        ring = []
        for k in range(1 if width <= 0.0 else sides):
            a = turn + (k + rng.uniform(-0.18, 0.18)) / sides * math.tau
            out = width * wide * ridge[k] * rng.uniform(1.0 - 0.5 * rough, 1.0 + 0.5 * rough)
            s, u = math.cos(a) * out + sway[0], math.sin(a) * out + sway[1]
            ring.append(tuple(foot[j] + axis[j] * along * long + side[j] * s + up[j] * u for j in range(3)))
        rings.append(ring)
    corner = {}
    verts, tris = [], []

    def shade(row: int, gleam: float) -> tuple[int, int, int, int]:
        k = min(1.0, max(0.0, 0.34 + 0.42 * outline[row][0] + gleam))
        return (*(round(lo + (hi - lo) * k) for lo, hi in zip(*(tones or (ICE_DARK, ICE_LIGHT)))), round(clear[0] + (clear[1] - clear[0]) * outline[row][0]))

    def face(*spots: tuple[int, int]) -> None:
        gleam, own = rng.uniform(-0.24, 0.24), []
        for row, k in spots:
            k %= len(rings[row])
            if smooth and (row, k) in corner:
                own.append(corner[(row, k)])
                continue
            corner[(row, k)] = len(verts)
            own.append(len(verts))
            verts.append((rings[row][k], FLAT, shade(row, gleam)))
        tris.append(tuple(own))

    for row in range(len(rings) - 1):
        low, high = len(rings[row]), len(rings[row + 1])
        for k in range(sides):
            if low == 1:
                face((row, 0), (row + 1, k + 1), (row + 1, k))
            elif high == 1:
                face((row, k), (row, k + 1), (row + 1, 0))
            elif (row + k) % 2:
                face((row, k), (row, k + 1), (row + 1, k))
                face((row, k + 1), (row + 1, k + 1), (row + 1, k))
            else:
                face((row, k), (row, k + 1), (row + 1, k + 1))
                face((row, k), (row + 1, k + 1), (row + 1, k))
    return verts, tris


def make_clear(foot: Sequence[float], way: Sequence[float], long: float, wide: float, outline: Sequence[tuple[float, float]], seed: int, *, thick: bool = False, clear: tuple[int, int] | None = None, **cut) -> Mesh:
    """A piece of clear ice for add_ice. A thick one is darker and hardly shows what is behind it. clear is how solid it is at the foot and at the tip, of 255."""
    return make_hewn(foot, way, long, wide, outline, seed, tones=((14, 28, 48), (76, 98, 120)) if thick else (DEEP_BLUE, PALE_BLUE), clear=clear or ((236, 190) if thick else (190, 80)), **cut)


def swollen(mesh: Mesh, by: float) -> Mesh:
    """The same closed pieces a little larger all round."""
    out: dict[tuple[int, int, int], list[float]] = defaultdict(lambda: [0.0, 0.0, 0.0])
    spot = [tuple(round(c * 200.0) for c in p) for p, _, _ in mesh[0]]
    for i, j, k in mesh[1]:
        a, b, c = (mesh[0][n][0] for n in (i, j, k))
        n = normalize3(cross3(tuple(q - p for p, q in zip(a, b)), tuple(q - p for p, q in zip(a, c))))
        for corner in (i, j, k):
            for axis in range(3):
                out[spot[corner]][axis] += n[axis]
    return [(tuple(c + d * by for c, d in zip(p, normalize3(tuple(out[key])))), uv, c4) for key, (p, uv, c4) in zip(spot, mesh[0])], mesh[1]


def add_ice(model: "EffectModel", label: str, mesh: Mesh, *, duration: float, alpha: Sequence[tuple[float, float]], edge: float = 0.55, lit: Sequence[tuple[float, float]] = (), matter: Matter = CLEAR_ICE, **moves) -> None:
    """Clear ice: the body itself and a cold light along its edges, at most about 1 strong. lit is how that light comes and goes; it follows the body when left out."""
    model.body(label, mesh, matter, duration=duration, alpha=alpha, **moves)
    glow = [(p, uv, (255, 255, 255, 255)) for p, uv, _ in swollen(outward(mesh), 0.15)[0]], outward(mesh)[1]
    model.layer(f"{label}Edge", glow, GLOW, duration=duration, strength=ICE_EDGE * edge, tint=(0.58, 0.78, 1.0), rim=True, one_sided=True, alpha=lit or alpha, **moves)


def outward(mesh: Mesh) -> Mesh:
    """The closed pieces with every face turned outwards, as body does by itself."""
    turned, _ = embodied(mesh, CLEAR_ICE, crumbles=False)
    return turned


def make_icicles(roots: Sequence) -> Mesh:
    """Gaunt, knotted icicles that stand on the ground: long, about a sixteenth as wide, never quite straight."""
    return merged([make_hewn(foot, way, long, width, ICICLE, n, sides=6, rough=0.26, smooth=True, bend=0.55) for n, (foot, way, long, width) in enumerate(roots)])


def make_lying_slabs(count: int, near: float, far: float, size: tuple[float, float], thick: float, tip: tuple[float, float], seed: int, *, sides: int = 5) -> Mesh:
    """Broken plates of ice round the middle, their inner edge down and the outer one tipped up by tip (radians, least and most)."""
    rng = random.Random(seed)
    parts = []
    for i in range(count):
        a, r = (i + rng.uniform(-0.4, 0.4)) / count * math.tau, rng.uniform(near, far)
        wide, lean, b = rng.uniform(*size), rng.uniform(*tip), a + rng.gauss(0.0, 0.35)
        way = (-math.cos(b) * math.sin(lean), -math.sin(b) * math.sin(lean), math.cos(lean))
        parts.append(make_hewn((math.cos(a) * r, math.sin(a) * r, wide * math.sin(lean) * 0.45 - thick * 0.4), way, thick * rng.uniform(0.7, 1.4), wide, SLAB, seed * 31 + i, sides=sides, rough=0.34, bend=0.0))
    return merged(parts)


def make_chunks(count: int, near: float, far: float, low: float, high: float, size: tuple[float, float], seed: int, *, long: float = 1.8, sides: int = 5, flat: float = 1.0, clear: bool = False) -> Mesh:
    """Angular lumps scattered round the middle, each lying its own way. flat presses them down towards the floor, clear cuts them out of clear ice."""
    rng = random.Random(seed)
    parts = []
    for i in range(count):
        a, r, s = (i + rng.uniform(-0.45, 0.45)) / count * math.tau, near + (far - near) * rng.random() ** 0.8, size[0] + (size[1] - size[0]) * rng.random() ** 1.7
        way = normalize3((rng.gauss(0.0, 1.0), rng.gauss(0.0, 1.0), rng.gauss(0.0, 0.7)))
        at = (math.cos(a) * r, math.sin(a) * r, rng.uniform(low, high))
        cut, outline = (make_clear, SHARD if i % 3 else CHUNK) if clear else (make_hewn, CHUNK)
        parts.append(cut(tuple(c - w * s * long * 0.5 for c, w in zip(at, way)), way, s * long, s, outline, seed * 31 + i, sides=sides, rough=0.34, bend=0.1))
    lumps = merged(parts)
    return lumps if flat == 1.0 else ([((x, y, z * flat), uv, c4) for (x, y, z), uv, c4 in lumps[0]], lumps[1])


def make_flakes_of_ice(spots: Sequence[tuple[Sequence[float], Sequence[float], float]], thick: float, seed: int) -> Mesh:
    """Thin flat plates: where the middle is, which way the broad side looks, how large."""
    return merged([make_hewn(tuple(c - w * thick * 0.5 for c, w in zip(at, normalize3(tuple(way)))), way, thick, size, SLAB, seed * 31 + i, sides=6, rough=0.36, bend=0.0) for i, (at, way, size) in enumerate(spots)])


def make_flecks(count: int, r_min: float, r_max: float, low: float, high: float, size: float, seed: int, *, flat: bool = False) -> Mesh:
    """Single specks over a disc, each on two crossed cards so that it shows from every side. flat makes them uneven shreds with a third card on the floor."""
    rng = random.Random(seed)
    meshes = []
    for a, r, _ in scatter(count, seed):
        d = r_min + (r_max - r_min) * r * rng.uniform(0.86, 1.0)
        at = (math.cos(a) * d, math.sin(a) * d, rng.uniform(low, high))
        half, turn = 0.5 * size * rng.uniform(0.6, 1.4), rng.uniform(0.0, math.pi)
        col, row = rng.randrange(2), rng.randrange(2)
        cell = (0.5 * col + 0.015, 0.5 * row + 0.485, 0.5 * col + 0.485, 0.5 * row + 0.015)
        wide, deep = (half * rng.uniform(1.0, 1.9), half * rng.uniform(0.45, 0.9)) if flat else (half, half)
        x, y = (math.cos(turn) * wide, math.sin(turn) * wide, 0.0), (-math.sin(turn) * deep, math.cos(turn) * deep, 0.0)
        up = (0.0, 0.0, half)
        meshes += [make_card(at, x, up, cell), make_card(at, y, up, cell)]
        if flat:
            meshes.append(make_card(at, x, y, cell))
    return merged(meshes)


def clustered(mesh: Mesh, corners: int, groups: int, seed: int, *, dim: float = 0.0) -> Mesh:
    """The same specks drawn towards a few uneven spots, so they lie in heaps. corners is the vertices of one speck.
    dim is the share of them that glows about half as bright."""
    rng = random.Random(seed)
    spots = [(math.cos(a) * r * 78.0, math.sin(a) * r * 78.0) for a, r, _ in scatter(groups, seed + 1)]
    verts = []
    for i in range(0, len(mesh[0]), corners):
        speck = mesh[0][i:i + corners]
        x, y = (sum(p[k] for p, _, _ in speck) / corners for k in (0, 1))
        near = min(spots, key=lambda s: (s[0] - x) ** 2 + (s[1] - y) ** 2)
        pull, glow = rng.uniform(0.25, 0.9), rng.uniform(0.35, 0.6) if rng.random() < dim else rng.uniform(0.8, 1.0)
        shade = lambda c: (*(round(k * glow) for k in c[:3]), c[3]) if dim else c
        verts += [((p[0] + (near[0] - x) * pull, p[1] + (near[1] - y) * pull, p[2]), uv, shade(c)) for p, uv, c in speck]
    return verts, mesh[1]


def make_ground_cracks(count: int, r_min: float, r_max: float, width: float, seed: int) -> Mesh:
    """Breaks that run outwards over the floor, wide near the middle, with forks that die out. Their edges crumble away softly."""
    rng = random.Random(seed)
    meshes = []

    def split(start: Sequence[float], end: Sequence[float], wide: float, levels: int, key: int) -> list[tuple[float, float, float]]:
        path = [(x, y, 1.6) for x, y, _ in make_bolt_path(start, end, 0.11, key, levels=levels, rough=1.25)]
        for i, p in enumerate(path):  # One flat strip: a crossed one would stand up out of the floor.
            q0, q1 = path[max(0, i - 1)], path[min(len(path) - 1, i + 1)]
            d = normalize3((q1[0] - q0[0], q1[1] - q0[1], 0.0))
            w = 0.5 * wide * (1.0 - 0.85 * i / (len(path) - 1)) * rng.uniform(0.6, 1.4)
            strip.append((p, (-d[1] * w, d[0] * w), 255 if i < len(path) * 0.7 else round(255 * (1.0 - i / (len(path) - 1)) / 0.3)))
        return path

    for i in range(count):
        a = (i + rng.uniform(-0.3, 0.3)) / count * math.tau
        b, r1 = a + rng.uniform(-0.3, 0.3), r_max * rng.uniform(0.62, 1.0)
        runs = [((math.cos(a) * r_min, math.sin(a) * r_min, 0.0), (math.cos(b) * r1, math.sin(b) * r1, 0.0), width, 5, seed * 17 + i)]
        for part in range(3):
            if part:
                fork = path[rng.randrange(6, 20)]
                c, r2 = b + rng.uniform(0.3, 0.8) * (1.0 if part == 1 else -1.0), r1 * rng.uniform(0.6, 0.95)
                runs.append(((fork[0], fork[1], 0.0), (math.cos(c) * r2, math.sin(c) * r2, 0.0), width * 0.55, 4, seed * 19 + i * 3 + part))
            strip: list = []
            line = split(*runs[-1])
            path = path if part else line
            verts = [((p[0] + s * n[0], p[1] + s * n[1], p[2]), FLAT, (255, 255, 255, 0 if s else shown)) for p, n, shown in strip for s in (-1.0, 0.0, 1.0)]
            meshes.append((verts, [t for row in range(0, len(verts) - 3, 3) for k in (row, row + 1) for t in ((k, k + 1, k + 4), (k, k + 4, k + 3))]))
    return merged(meshes)


def make_clods(count: int, r_min: float, r_max: float, size: float, color: tuple[int, int, int], seed: int, *, sunk: float = 0.0) -> tuple[Mesh, Mesh]:
    """Lumps of broken ground, sunk into the floor by part of their size, and the soft shadow under each.
    They are the uneven lumps of ice in the colour of earth, each a little lighter or darker than the next."""
    rng = random.Random(seed)
    verts, tris = make_ice_lumps(count, r_min, r_max, size, seed)
    low, high = min(c[0] for _, _, c in verts), max(c[0] for _, _, c in verts)
    each, lumps, shadows = len(verts) // count, [], []
    for i in range(0, len(verts), each):
        lump, tone, warm = verts[i:i + each], rng.uniform(0.62, 1.12), rng.uniform(0.92, 1.06)
        lumps += [((x, y, z - sunk * size), uv, (*(min(255, round(k * tone * w * (0.30 + 0.76 * (c[0] - low) / (high - low)))) for k, w in zip(color, (warm, 1.0, 1.0 / warm))), 255))
                  for (x, y, z), uv, c in lump]
        (left, right), (near, far) = ((min(p[k] for p, _, _ in lump), max(p[k] for p, _, _ in lump)) for k in (0, 1))
        shadows.append(make_card(((left + right) / 2, (near + far) / 2, 1.3), ((right - left) * 0.95, 0.0, 0.0), (0.0, (far - near) * 0.95, 0.0), (0.0, 0.0, 1.0, 1.0)))
    return (lumps, tris), merged(shadows)


def lifted(mesh: Mesh, height: float, lowest: float = 2.0) -> Mesh:
    """The mesh higher up, with nothing left below the floor."""
    return [((x, y, max(lowest, z + height)), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1]


def build_ice_after() -> bytes:
    """Ice Nova: frost over the whole radius, crowded with squat crystals that sink back into it, low mist and slow snow."""
    model = EffectModel("IceAfter", loop=False)
    spread = [(0.0, 0.20), (0.12, 0.72), (0.24, 1.0), (3.8, 1.0)]
    model.layer("Rime", make_ragged_disc(104.0, 1.2, 0.0, 3, spokes=96, middle=0.62, uneven=0.75), GLOW, duration=3.8, strength=1.0, tint=(0.60, 0.70, 0.82), cover=True, lit=0.8,
                alpha=[(0.0, 0.0), (0.06, 0.30), (0.18, 0.50), (1.4, 0.40), (3.8, 0.0)], scale=spread)
    model.layer("Frost", make_ragged_disc(106.0, 1.5, 4.4, 4, spokes=96, middle=0.70, uneven=0.55), FROST_GRAIN, duration=3.8, strength=2.0, tint=(0.84, 0.92, 1.0), cover=True, lit=0.75,
                alpha=[(0.0, 0.0), (0.06, 0.6), (0.18, 1.0), (1.9, 0.9), (3.8, 0.0)], scale=spread)
    model.layer("Veins", make_ragged_disc(98.0, 1.8, 3.4, 8, middle=0.4), CRACKS, duration=3.4, strength=1.5, tint=(0.80, 0.92, 1.0), cover=True, lit=0.6,
                alpha=[(0.0, 0.0), (0.10, 0.0), (0.22, 0.5), (1.6, 0.4), (3.4, 0.0)])
    # A forest of thin clear needles that runs from the cast to the rim, tallest half way out and leaning away from it. Each ring shoots up past its height, settles and thins away at the end.
    tips = []
    rng = random.Random(17)
    for part, (count, near, far, first) in enumerate(((18, 7.0, 26.0, 0.02), (28, 24.0, 46.0, 0.06), (36, 44.0, 64.0, 0.11), (40, 62.0, 82.0, 0.17), (40, 80.0, 98.0, 0.24))):
        needles = []
        for i in range(count):
            a, r = (i + rng.uniform(-0.45, 0.45)) * 2.39996 + part, math.sqrt(rng.uniform(near ** 2, far ** 2))
            tall = (10.0 + 15.0 * math.sin(math.pi * min(1.0, r / 100.0) ** 0.9)) * (0.55 + 0.65 * rng.random())
            lean, b = 0.16 + 0.0045 * r + rng.gauss(0.0, 0.10), a + rng.gauss(0.0, 0.30)
            needles.append(((math.cos(a) * r, math.sin(a) * r, -2.0), normalize3((math.cos(b) * lean, math.sin(b) * lean, 1.0)), tall, 0.085 * tall + 0.35))
        tips += [tuple(b[k] + d[k] * high * 0.97 for k in range(3)) for b, d, high, _ in sorted(needles, key=lambda one: -one[2])[:5]]
        last = 3.52 + 0.12 * part
        add_ice(model, f"Needles{part}", merged([make_clear(foot, way, high, wide, NEEDLE, 400 * part + n, sides=4 + n % 2, rough=0.24, bend=0.10) for n, (foot, way, high, wide) in enumerate(needles)]), duration=last,
                alpha=[(0.0, 0.0), (first, 0.0), (first + 0.02, 1.0), (last - 1.0, 1.0), (last, 0.0)], edge=0.7, lit=[(0.0, 0.0), (first, 0.0), (first + 0.02, 1.0), (first + 0.35, 0.6), (last - 1.0, 0.5), (last, 0.0)],
                move=[(0.0, (0.0, 0.0, -27.0)), (first, (0.0, 0.0, -27.0)), (first + 0.06, (0.0, 0.0, 3.0)), (first + 0.14, (0.0, 0.0, 0.0)), (last - 1.0, (0.0, 0.0, -0.4)), (last, (0.0, 0.0, -3.0))])
    glints = merged([make_card(p, (s * 1.7, 0.0, 0.0), (0.0, 0.0, s * 1.7), (0.02, 0.02, 0.48, 0.48)) for n, p in enumerate(tips) for s in (0.7 + 0.6 * ((n * 7) % 5) / 4.0,)]
                    + [make_card(p, (0.0, 1.5, 0.0), (0.0, 0.0, 1.5), (0.02, 0.02, 0.48, 0.48)) for p in tips])
    model.layer("Glints", glints, SPARKS, duration=1.4, strength=2.2, tint=(0.74, 0.90, 1.0),
                alpha=[(0.0, 0.0), (0.20, 0.0), (0.26, 1.0), (0.42, 0.35), (0.60, 0.8), (0.85, 0.25), (1.05, 0.5), (1.4, 0.0)])
    mist = []
    for i in range(26):
        k, r = i * 2.39996, 50.0 + 46.0 * ((i * 7) % 11) / 10.0
        puff = make_puffs(1, 0.1, 68.0, 40 + i, squash=0.34, tip=0.4)
        mist.append(([((x + math.cos(k) * r, y + math.sin(k) * r, z), uv, c) for (x, y, z), uv, c in puff[0]], puff[1]))
    model.layer("Mist", lifted(merged(mist), 7.0), SMOKE, duration=2.6, strength=1.5, tint=COLD_FOG, soft=10.0, cover=True, lit=0.75, haze=True,
                alpha=[(0.0, 0.0), (0.06, 0.25), (0.22, 0.66), (0.7, 0.46), (1.5, 0.22), (2.6, 0.0)], scale=[(0.0, 0.25), (0.16, 0.80), (0.5, 1.0), (2.6, 1.16)])
    for part, (seed, length, fall) in enumerate(((6, 3.0, 15.0), (17, 3.9, 19.0))):
        model.layer(f"Snow{part}", make_flecks(40, 8.0, 100.0, 6.0, 30.0, 1.15, seed), SPARKS, duration=length, strength=1.6, tint=(0.80, 0.90, 1.0),
                    alpha=[(0.0, 0.0), (0.09, 0.0), (0.3, 1.0), (length * 0.6, 0.8), (length, 0.0)], spin=(0.0, 0.0, 0.05 * (1 - 2 * part)),
                    scale=[(0.0, 0.3), (0.2, 0.9), (length, 1.06)], move=[(0.0, (0.0, 0.0, 0.0)), (0.35, (0.0, 0.0, 4.0)), (length, (0.0, 0.0, -fall))])
    return build_after(model, "kIceAfterSec")


FIREBALL = r"textures\effects\fxfireatlas03.dds"  # Boiling balls of fire, 2 x 2 cells.
LICKS = r"textures\effects\fxfireatlas02.dds"     # Single torn flames, tips up, 4 x 2 cells.


def make_fireballs(count: int, spread: float, size: float, seed: int, *, squash: float = 0.85, flat: int = 0) -> Mesh:
    """Balls of fire on cards turned every way around the origin, a different one on each. The last ones lie flat."""
    rng = random.Random(seed)
    meshes = []
    for i, (a, r, extra) in enumerate(scatter(count + flat, seed)):
        turn, half = rng.uniform(0.0, math.tau), 0.5 * size * rng.uniform(0.75, 1.2)
        lean = math.pi * 0.5 if i >= count else rng.uniform(-0.5, 0.5)
        side = (math.cos(turn), math.sin(turn), 0.0)
        down = (-side[1] * math.sin(lean), side[0] * math.sin(lean), -math.cos(lean))
        u, v = 0.5 * ((i + seed) % 2), 0.5 * ((i // 2) % 2)
        middle = (math.cos(a) * r * spread, math.sin(a) * r * spread, 0.0 if i >= count else (extra - 0.5) * spread * squash)
        meshes.append(make_card(middle, tuple(c * half for c in side), tuple(c * half for c in down), (u + 0.01, v + 0.01, u + 0.49, v + 0.49)))
    return merged(meshes)


def make_licks(count: int, start: float, length: float, width: float, seed: int, *, low: float = -0.35, high: float = 1.0) -> Mesh:
    """Torn flames thrown outwards, tips first, one card each and turned about its own path so that some face every side."""
    rng = random.Random(seed)
    meshes = []
    for i, d in enumerate(sphere_directions(count, low, high, seed)):
        size, roll = rng.uniform(0.55, 1.0), rng.uniform(0.0, math.pi)
        side = normalize3(cross3(d, (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)))
        up = cross3(side, d)
        across = tuple((side[k] * math.cos(roll) + up[k] * math.sin(roll)) * width * size * 0.5 for k in range(3))
        half, u, v = length * size * 0.5, 0.25 * rng.randrange(4), 0.5 * rng.randrange(2)
        meshes.append(make_card(tuple(c * (start * rng.uniform(0.6, 1.0) + half) for c in d), across, tuple(-c * half for c in d),
                                (u + 0.01, v + 0.02, u + 0.24, v + 0.48)))
    return merged(meshes)


def torn_ring(ring: Mesh, seed: int) -> Mesh:
    """The same ring with close to half of its length faded away in uneven gaps."""
    waves = [(k, random.Random(seed * 31 + k).uniform(0.0, math.tau)) for k in (2, 3, 5, 7)]
    verts = []
    for p, uv, c in ring[0]:
        a = math.atan2(p[1], p[0])
        keep = min(1.0, max(0.0, 0.5 + 1.1 * sum(math.sin(k * a + shift) for k, shift in waves) / 2.0))
        verts.append((p, uv, (*c[:3], round(c[3] * keep))))
    return verts, ring[1]


def build_fire_burst() -> bytes:
    """Fireball and Herald of Ash going off: a blink of light, a boiling orange ball, torn flames and sparks thrown to radius 170.

    Times, colours and the order of the layers follow the PoE2 1.0.0 effect definitions; the shapes are ours. Every layer
    ends inside the radius it is scaled by, and the light stays low enough that overlapping sheets add up to orange, not white.
    """
    model = EffectModel("FireBurst", loop=False)
    model.layer("Flash", make_glow_cards(150.0, 150.0, 0.0), GLOW, duration=0.16, strength=0.9, tint=(1.0, 0.56, 0.22), soft=20.0,
                alpha=[(0.0, 0.8), (0.03, 1.0), (0.07, 0.4), (0.11, 0.1), (0.16, 0.0)], scale=[(0.0, 0.3), (0.04, 0.9), (0.16, 1.3)])
    model.layer("Glow", make_glow_cards(330.0, 270.0, 0.0), GLOW, duration=0.60, strength=0.34, tint=(1.0, 0.50, 0.20), soft=24.0,
                alpha=[(0.0, 0.0), (0.05, 1.0), (0.22, 0.7), (0.60, 0.0)], scale=[(0.0, 0.35), (0.12, 0.85), (0.60, 1.0)])
    model.layer("Ball", make_fireballs(6, 34.0, 186.0, 4, flat=2), FIREBALL, duration=0.42, strength=0.72, ramp=FIRE_RAMP, row=0.22, soft=16.0, haze=True,
                alpha=[(0.0, 0.7), (0.04, 1.0), (0.08, 0.82), (0.12, 0.62), (0.27, 0.36), (0.42, 0.0)],
                scale=[(0.0, 0.18), (0.06, 0.62), (0.14, 0.90), (0.42, 1.10)], spin=(0.0, 0.0, 0.04))
    model.layer("Billows", make_fireballs(12, 104.0, 112.0, 9, flat=5), FIREBALL, duration=0.62, strength=0.80, ramp=FIRE_RAMP, row=0.17, soft=14.0, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.7), (0.12, 0.78), (0.20, 0.95), (0.36, 0.42), (0.62, 0.0)],
                scale=[(0.0, 0.20), (0.08, 0.64), (0.20, 0.90), (0.62, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (0.62, (0.0, 0.0, 20.0))])
    for part, (count, start, length, width, seed, end) in enumerate(((22, 40.0, 104.0, 88.0, 3, 0.42), (20, 72.0, 84.0, 72.0, 8, 0.60))):
        model.layer(f"Licks{part}", make_licks(count, start, length, width, seed), LICKS, duration=end, strength=1.25, tint=(1.0, 0.62, 0.36), soft=10.0,
                    alpha=[(0.0, 0.0), (0.03, 0.8), (0.12, 1.0), (end * 0.55, 0.55), (end, 0.0)],
                    scale=[(0.0, 0.15), (0.07, 0.62), (0.16, 0.88), (end, 1.10)], spin=(0.0, 0.0, 0.03 - 0.06 * part))
    # The burst often hangs in the air, where a whole ring would show as a flat plate.
    wave = make_expanding_ring(104.0, 154.0, segments=72, z_height=8.0, jagged_outer=12.0, uv_repeats=6.0,
                               c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    model.layer("Wave", torn_ring(wave, 5), SWIRL, duration=0.35, strength=1.3, ramp=FIRE_RAMP, row=0.26,
                alpha=[(0.0, 0.0), (0.04, 0.9), (0.14, 0.7), (0.24, 0.25), (0.35, 0.0)], scale=[(0.0, 0.15), (0.10, 0.66), (0.24, 0.92), (0.35, 1.0)])
    sparks = make_spark_debris_cloud(46, 34.0, 160.0, -34.0, 104.0, 13.0, 3.4, WHITE, (255, 190, 130, 220), 5)
    model.layer("Sparks", sparks, SPARKS, duration=0.68, strength=3.2, tint=(1.0, 0.50, 0.16), soft=2.0,
                alpha=[(0.0, 0.0), (0.03, 1.0), (0.36, 0.9), (0.68, 0.0)], scale=[(0.0, 0.12), (0.08, 0.60), (0.22, 0.88), (0.68, 1.04)])
    return model.build()


FIREBALL_TRAIL = 168.0  # How far the trail reaches back. The runtime grows it over that stretch (core/BuffShow.h).
FIREBALL_BODY = 80.0    # The stretch of flight over which the flames behind the head open.


def backwards(mesh: Mesh, widen: float = 1.0) -> Mesh:
    """Turns an upright mesh so that its tip trails behind a projectile, which flies along +Y."""
    return [((x * widen, -z, y * widen), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1]


def make_facing_puffs(count: int, spread: float, size: float, seed: int, *, front: float = 0.0, depth: float = 20.0, squash: float = 0.9,
                      hollow: float = 0.0, cells: int = 1) -> Mesh:
    """Puffs on cards that lie in the plane of a billboard (+X right, +Y up), for a cloud that looks as thick from every side.

    front moves them towards the camera, out of the body they surround. hollow keeps the middle free; cells is the side of the atlas.
    """
    rng, meshes, step = random.Random(seed), [], 1.0 / cells
    for i, (a, r, extra) in enumerate(scatter(count, seed)):
        reach = spread * (hollow + (1.0 - hollow) * r)
        turn, half = rng.uniform(0.0, math.tau), 0.5 * size * rng.uniform(0.75, 1.2)
        u, v = step * ((i + seed) % cells), step * ((i // cells) % cells)
        meshes.append(make_card((math.cos(a) * reach, math.sin(a) * reach * squash, front + (extra - 0.5) * depth),
                                (math.cos(turn) * half, math.sin(turn) * half, 0.0), (math.sin(turn) * half, -math.cos(turn) * half, 0.0),
                                (u + 0.01, v + 0.01, u + step - 0.01, v + step - 0.01)))
    return merged(meshes)


def make_facing_glow(size: float, front: float = 0.0) -> Mesh:
    """One round light in the plane of a billboard."""
    return make_card((0.0, 0.0, front), (size * 0.5, 0.0, 0.0), (0.0, -size * 0.5, 0.0), (0.0, 0.0, 1.0, 1.0))


def make_streak(front: float, back: float, width: float, planes: int = 3) -> Mesh:
    """A soft glow stretched along +Y, on planes crossed about that axis."""
    meshes = []
    for i in range(planes):
        roll = math.pi * i / planes
        across = (math.cos(roll) * width * 0.5, 0.0, math.sin(roll) * width * 0.5)
        meshes.append(make_card((0.0, 0.5 * (front + back), 0.0), across, (0.0, 0.5 * (back - front), 0.0), (0.0, 0.0, 1.0, 1.0)))
    return merged(meshes)


def build_fireball_proj(infused: bool = False) -> bytes:
    """Fireball in flight, along +Y: a white-hot head drawn out backwards, flames torn off it and an orange trail that thins out.

    The layers, colours and proportions follow the PoE2 effect definition and its demonstration (about 125 units long, 30 thick); the
    shapes are ours. The runtime opens the Body node and the Trail node from nothing over the first stretch of flight, so neither starts
    behind the caster. The body opens sooner: a node scales in width too, and with both on one node the head flies as a bare ball at first.
    With an infusion the head is longer and hotter and two ribbons of fire wind around it.
    """
    big = 1.25 if infused else 1.0
    model = EffectModel("Fireball", loop=True)
    model.layer("Glow", make_glow_cards(84.0 * big, 78.0 * big, 0.0), GLOW, duration=0.30, strength=0.30, tint=(1.0, 0.46, 0.16), soft=14.0, alpha=pulse(0.30, 0.78, 1.0))
    model.layer("Core", make_streak(17.0 * big, -54.0 * big, 25.0 * big), GLOW, duration=0.16, strength=0.65, tint=(1.0, 0.90, 0.74), soft=6.0, alpha=pulse(0.16, 0.82, 1.0))
    model.layer("Heat", make_streak(23.0 * big, -84.0 * big, 42.0 * big), GLOW, duration=0.22, strength=0.42, tint=(1.0, 0.56, 0.22), soft=8.0, alpha=pulse(0.22, 0.75, 1.0))
    # The head always faces the camera. On crossed cards it falls apart into petals with a gap between them.
    model.face_camera("Head", [
        model.layer(f"Boil{part}", make_facing_puffs(count, spread * big, size * big, seed, front=10.0 + 4.0 * part, depth=6.0, cells=2), FIREBALL, duration=length, strength=1.3,
                    tint=(1.0, 0.76 - 0.08 * part, 0.52), cover=True, lit=0.0, soft=8.0, spin=(0.0, 0.0, turn), alpha=pulse(length, 0.72, 0.95))
        for part, (count, spread, size, seed, turn, length) in enumerate(((6, 5.0, 27.0, 4, 1.0, 0.46), (4, 6.0, 21.0, 9, -1.0, 0.62)))])
    carried = []
    for part, (count, reach, tall, seed, turn, length) in enumerate(((4, 7.0, 92.0, 8, 1.0, 0.44), (4, 10.0, 66.0, 21, -1.0, 0.32))):
        tongues = merged([make_flame_tongue(math.cos(a) * r * reach, math.sin(a) * r * reach, -6.0, 27.0 - 5.0 * part, tall * (0.75 + 0.5 * e), a, e)
                          for a, r, e in scatter(count, seed)])
        carried.append(model.layer(f"Flames{part}", backwards(tongues, big), FLAME, duration=length, strength=1.1, tint=(1.0, 0.80, 0.55), soft=4.0,
                                   scroll=(SHADER_VAR_V_OFFSET, 1.0), spin=(0.0, turn, 0.0)))
    for part, (seed, length) in enumerate(((5, 0.46), (17, 0.34))):
        embers = make_orbiting_sparks(13, 4.0, 17.0, (-150.0, -6.0), 3.8, WHITE, seed)
        carried.append(model.layer(f"Embers{part}", embers, SPARKS, duration=length, strength=3.0, tint=(1.0, 0.62, 0.30), soft=2.0, spin=(0.0, 0.35 - 0.7 * part, 0.0),
                                   alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length * 0.65, 0.8), (length, 0.0)],
                                   move=[(0.0, (0.0, 12.0, 0.0)), (length, (0.0, -46.0, 0.0))]))
    if infused:
        for part, (turn, length, seed) in enumerate(((1.0, 0.36, 3), (-1.0, 0.50, 7))):
            points = [(math.cos(0.9 * k + seed) * (9.0 + 0.9 * k), 14.0 - 17.0 * k, math.sin(0.9 * k + seed) * (9.0 + 0.9 * k)) for k in (0.5 * n for n in range(17))]
            carried.append(model.layer(f"Ribbon{part}", make_bolt_ribbon(points, 15.0, taper=0.4, fade_in=0.2, fade_out=0.7), GLOW, duration=length, strength=0.55,
                                       tint=(1.0, 0.66, 0.34), soft=4.0, spin=(0.0, turn, 0.0)))
    # Yellow fire drawn out behind the head makes the two one long drop. The trail is mostly soft light with a few flames in it: opaque
    # flames alone read as a red ribbon.
    turns = (0.3, 0.3 + math.pi / 3.0, 0.3 + math.pi * 2.0 / 3.0)
    body = merged([make_tapered_trail_ribbon(y_tail=-112.0 * big, y_head=6.0, w_head=34.0 * big, w_tail=14.0 * big, segments=8, roll_rad=roll + 0.5, u_range=(0.04, 0.96), v_range=(0.0, 0.9),
                                             color_head=(255, 255, 255, 255), color_tail=(255, 255, 255, 0)) for roll in turns])
    model.layer("Body", body, FLAME, duration=0.34, strength=1.6, tint=(1.0, 0.82, 0.62), soft=6.0, cover=True, lit=0.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), carry=carried, size=0.1)
    trail = merged([make_tapered_trail_ribbon(y_tail=-FIREBALL_TRAIL * big, y_head=-40.0 * big, w_head=24.0 * big, w_tail=4.0, segments=12, roll_rad=roll, u_range=(0.04, 0.96), v_range=(0.0, 1.5),
                                              color_head=(255, 255, 255, 130), color_tail=(255, 220, 190, 0)) for roll in turns])
    warmth = model.layer("Warmth", make_streak(-20.0 * big, -FIREBALL_TRAIL * big, 20.0 * big), GLOW, duration=0.3, strength=1.1, tint=(1.0, 0.5, 0.2), soft=6.0)
    model.layer("Trail", trail, FLAME, duration=0.42, strength=1.5, tint=(1.0, 0.74, 0.50), soft=6.0, cover=True, lit=0.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), carry=[warmth], size=0.1)
    return model.build()


def build_firebolt_proj() -> bytes:
    """One of the small bolts an infused Fireball throws in every direction: a short bright streak with a thin tail."""
    model = EffectModel("Firebolt", loop=True)
    model.layer("Glow", make_glow_cards(44.0, 40.0, 0.0), GLOW, duration=0.30, strength=0.30, tint=(1.0, 0.46, 0.16), soft=8.0, alpha=pulse(0.30, 0.78, 1.0))
    model.layer("Core", make_streak(9.0, -30.0, 12.0), GLOW, duration=0.16, strength=1.3, tint=(1.0, 0.84, 0.56), soft=4.0, alpha=pulse(0.16, 0.82, 1.0))
    tongues = merged([make_flame_tongue(math.cos(a) * r * 3.0, math.sin(a) * r * 3.0, -3.0, 13.0, 42.0 * (0.75 + 0.5 * e), a, e) for a, r, e in scatter(3, 8)])
    model.layer("Flames", backwards(tongues), FLAME, duration=0.38, strength=1.5, tint=(1.0, 0.80, 0.55), soft=3.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), spin=(0.0, 1.0, 0.0))
    trail = merged([make_tapered_trail_ribbon(y_tail=-112.0, y_head=-9.0, w_head=14.0, w_tail=2.0, segments=8, roll_rad=roll, u_range=(0.04, 0.96), v_range=(0.0, 1.2),
                                              color_head=(255, 255, 255, 150), color_tail=(255, 220, 190, 0)) for roll in (0.3, 0.3 + math.pi * 0.5)])
    model.layer("Warmth", make_streak(-9.0, -112.0, 11.0), GLOW, duration=0.3, strength=1.1, tint=(1.0, 0.5, 0.2), soft=4.0)
    model.layer("Trail", trail, FLAME, duration=0.42, strength=1.5, tint=(1.0, 0.74, 0.50), soft=4.0, cover=True, lit=0.0, scroll=(SHADER_VAR_V_OFFSET, 1.0))
    return model.build()


# Fireball going off, computed as a burning gas and drawn frame by frame (tools/vfx/blast): the fire on some sheets, the smoke it turns into on
# others, this many frames along each side of a sheet. The size of a frame and how far its middle is above the burst follow SPAN and MIDDLE of
# draw.py. Two simulations, each also turned left to right, give four blasts, so that one shot does not look like the one before.
BLAST_SIDE = {"fire": 2, "bit": 4, "smoke": 4}
BLAST_HALF, BLAST_RISE = 152.0, 26.0
# The engine draws a new effect once before it turns its billboards to the camera, and the order of the cards is wrong until then. That picture
# shows the flash alone.
FLASH_SEC = 0.012
# The ball swells fast, and then it and its smoke keep growing.
BLAST_SCALE = [(0.0, 0.001), (FLASH_SEC, 0.001), (FLASH_SEC + 1e-4, 0.70), (0.08, 0.80), (0.25, 0.94), (0.55, 1.04), (1.2, 1.18), (2.6, 1.34)]
LUMP_SCALE = [(0.0, 0.001), (FLASH_SEC, 0.001), (FLASH_SEC + 1e-4, 0.24), (0.04, 0.46), (0.10, 0.74), (0.22, 0.95), (0.5, 1.12), (1.2, 1.28), (2.6, 1.42)]
# The whole of it lifts, fire and smoke together: hot gas rises, and the floor throws the blast up. Fire that stays where it is looks like a picture
# that fades.
BLAST_LIFT = [(0.0, 0.0), (0.06, 9.0), (0.14, 15.0), (0.25, 24.0), (0.45, 40.0), (0.8, 60.0), (1.2, 78.0), (2.6, 116.0)]
BLASTS = {"": (1, False), "_b": (1, True), "_c": (2, False), "_d": (2, True)}


def blast_seconds(simulation: int, kind: str) -> list[float]:
    """When each frame is shown. The gas is thrown out at almost twice the speed it was computed at, which makes the blow, and then burns and drifts
    slower, so that the fire can be seen and the smoke hangs as long as in PoE2 (about two seconds)."""
    due = json.loads((Path(__file__).resolve().parent / "blast" / "frames.json").read_text(encoding="utf-8"))[simulation - 1][kind]
    return [0.55 * min(t, 0.12) + 1.6 * max(t - 0.12, 0.0) for t in due]


def add_blast(model: "EffectModel", label: str, kind: str, blast: str, *, until: float, scale: Sequence[tuple[float, float]], front: float,
              lumps: Sequence[tuple[float, float, float, float]] = (), apart: float = 3.0, flat: float = 1.0, other: bool = False, slow: float = 1.0, **look) -> list[int]:
    """The sheets of one blast, each on a card of its own in the plane of a billboard. A card shrinks to nothing outside its time, so that only
    the sheet that is playing costs anything. lumps (x, y, half the width, turn) puts small copies there instead, each apart nearer to the viewer
    than the last and flat times as high as wide, other takes the second simulation, slow stretches the time."""
    simulation, mirror = BLASTS[blast]
    simulation = 3 - simulation if other else simulation
    seconds, side = [t * slow for t in blast_seconds(simulation, kind)], BLAST_SIDE[kind]
    per, cell, layers = side * side, 1.0 / side, []
    for page in range(len(seconds) // per):
        own = seconds[page * per:(page + 1) * per]
        begin, end = own[0], seconds[(page + 1) * per] if (page + 1) * per < len(seconds) else until
        shown = [(begin, lerp_keys(scale, begin)), *(k for k in scale if begin < k[0] < end - 2e-5), (end - 2e-5, lerp_keys(scale, end))]
        before = [(0.0, 1e-3), (begin - 2e-5, 1e-3)] if begin > 0.0 else []
        after = [(end, 1e-3), (until, 1e-3)] if end < until else []
        part = (cell, 0.0, 0.0, cell) if mirror else (0.0, 0.0, cell, cell)
        cards = [make_card((x, y, front + apart * i), (half * math.cos(turn), flat * half * math.sin(turn), 0.0), (half * math.sin(turn), -flat * half * math.cos(turn), 0.0), part)
                 for i, (x, y, half, turn) in enumerate(lumps)] or [make_card((0.0, BLAST_RISE, front), (BLAST_HALF, 0.0, 0.0), (0.0, -BLAST_HALF, 0.0), part)]
        layers.append(model.layer(f"{label}{page}", merged(cards),
                                  rf"textures\SkyrimPoE\vfx\fireball_blast{simulation}_{kind}{page}.dds", duration=until, scale=[*before, *shown, *after],
                                  cells=[(0.0 if i == 0 else t, (cell * (i % side), cell * (i // side))) for i, t in enumerate(own) if t < until], cover=True, soft=40.0, **look))
    return layers


def make_puff_ring(count: int, radius: float, size: float, high: float, seed: int) -> Mesh:
    """Puffs of smoke standing in a ring on the floor, turned every way around so that the ring has no flat side."""
    rng, meshes = random.Random(seed), []
    for i in range(count):
        a, r, turn, half = math.tau * (i + rng.uniform(-0.4, 0.4)) / count, radius * rng.uniform(0.78, 1.1), rng.uniform(0.0, math.pi), 0.5 * size * rng.uniform(0.7, 1.35)
        meshes.append(make_card((math.cos(a) * r, math.sin(a) * r, high * rng.uniform(0.7, 1.3)), (math.cos(turn) * half, math.sin(turn) * half, 0.0), (0.0, 0.0, -half * 0.7), (0.0, 0.0, 1.0, 1.0)))
    return merged(meshes)


def make_puff_row(count: int, half: float, size: float, high: float, seed: int, front: float) -> Mesh:
    """Puffs of smoke side by side across a billboard, in an arc that bends towards the viewer, thinner towards both ends."""
    rng, meshes = random.Random(seed), []
    for i in range(count):
        a = 1.3 * (2.0 * (i + rng.uniform(-0.4, 0.4)) / (count - 1) - 1.0)
        x, near = half * math.sin(a), front * math.cos(a)
        wide = 0.5 * size * rng.uniform(0.7, 1.3) * (1.0 - 0.45 * abs(x) / half)
        turn = rng.uniform(-0.5, 0.5)
        c, s = math.cos(turn) * wide, math.sin(turn) * wide
        meshes.append(make_card((x, high * rng.uniform(-1.0, 2.0) - 0.2 * (near - 0.5 * front), near + rng.uniform(-6.0, 6.0)), (c, s, 0.0), (0.72 * s, -0.72 * c, 0.0), (0.0, 0.0, 1.0, 1.0)))
    return merged(meshes)


def make_flame_skirt(count: int, half: float, far: float, width: float, seed: int, front: float) -> Mesh:
    """Tongues of flame across a billboard, in an arc that bends towards the viewer, lying outwards and a little down as fire does on a floor."""
    rng, meshes = random.Random(seed), []
    for i in range(count):
        part = 1.3 * (2.0 * (i + rng.uniform(-0.5, 0.5)) / (count - 1) - 1.0)
        x, near = half * 0.8 * math.sin(part), front * math.cos(part)
        a = -math.pi * 0.5 + 1.2 * x / half + rng.uniform(-0.4, 0.4)
        tongue, tris = make_flame_tongue(0.0, 0.0, 0.0, width * rng.uniform(0.7, 1.4), far * rng.uniform(0.3, 1.0) ** 1.5 * 1.3, 0.0, rng.random(), rng.uniform(-0.3, 0.3))
        c, s = math.cos(a), math.sin(a)
        meshes.append(([((x + c * z - s * px, 12.0 - 0.2 * (near - 0.5 * front) + s * z + c * px, near + py), uv, colour) for (px, py, z), uv, colour in tongue], tris))
    return merged(meshes)


def make_flame_star(count: int, near: float, far: float, width: float, seed: int, front: float = 0.0) -> Mesh:
    """Tongues of flame thrown outwards every way in the plane of a billboard, no two alike."""
    rng, meshes = random.Random(seed), []
    for i in range(count):
        a, reach = rng.uniform(0.0, math.tau), near + (far - near) * rng.uniform(0.4, 1.0) ** 2.4  # In bunches: evenly spread they look like a star.
        tongue, tris = make_flame_tongue(0.0, 0.0, 0.0, width * rng.uniform(0.6, 1.5), reach - near, 0.0, rng.random(), rng.uniform(-0.3, 0.3))
        c, s = math.cos(a), math.sin(a)
        meshes.append(([((c * (near + z) - s * x, s * (near + z) + c * x, front + y), uv, colour) for (x, y, z), uv, colour in tongue], tris))
    return merged(meshes)


def blast_lumps(blast: str, group: int) -> list[tuple[float, float, float, float]]:
    """Where the lumps of burning gas are that fly off the ball, seen by the camera: up and to the sides, no two blasts alike."""
    rng, lumps = random.Random(f"{blast}{group}"), []
    for i in range(2):
        a = math.radians(-24.0 + 228.0 * (i + 0.5 * group + rng.uniform(0.0, 0.5)) / 2)
        far = rng.uniform(56.0, 88.0)
        lumps.append((math.cos(a) * far, BLAST_RISE * 0.3 + math.sin(a) * far * 0.9, rng.uniform(44.0, 78.0), a - math.pi * 0.5 + rng.uniform(-0.7, 0.7)))
    return lumps


# Fire that rolls out over the floor: lumps of the first simulation and of the second, as blast_lumps gives them, the outer ones thrown outwards.
FLOOR_LUMPS = ([(-84.0, 18.0, 58.0, 1.25), (30.0, 14.0, 66.0, -0.45), (100.0, 15.0, 48.0, -1.4)], [(-38.0, 16.0, 64.0, 0.65), (68.0, 21.0, 68.0, -1.0)])


def build_fireball_burst(blast: str) -> bytes:
    """Fireball going off, radius 100: a white flash, flames thrown outwards, a ball of fire that swells, boils and breaks up within half a second, sparks.

    Times follow the PoE2 impact: the light peaks in the first 0.1 s and smoke (fireball_smoke.nif) swallows the fire from 0.15 s.
    """
    model = EffectModel("FireballBurst", loop=False)
    # Everything stands about as far in front as the ball. At another depth it slides off the ball when the burst is not in the middle of the screen.
    model.face_camera("Flare", [
        model.layer("Flash", make_facing_glow(340.0, 60.0), GLOW, duration=0.12, strength=1.9, tint=(1.0, 0.92, 0.80), soft=10.0,
                    alpha=[(0.0, 1.0), (0.035, 0.7), (0.12, 0.0)], scale=[(0.0, 0.6), (0.04, 1.0), (0.12, 1.15)]),
        model.layer("Tongues", make_flame_star(19, 14.0, 170.0, 44.0, 4 + 3 * list(BLASTS).index(blast), 48.0), FLAME, duration=0.20, strength=1.5, tint=(1.0, 0.54, 0.24), soft=8.0, scroll=(SHADER_VAR_V_OFFSET, 0.8),
                    alpha=[(0.0, 0.9), (0.03, 1.0), (0.08, 0.6), (0.20, 0.0)], scale=[(0.0, 0.3), (0.03, 0.80), (0.08, 1.02), (0.20, 1.16)]),
        model.layer("Light", make_facing_glow(370.0, 46.0), GLOW, duration=0.55, strength=0.40, tint=(1.0, 0.46, 0.16), soft=24.0,
                    alpha=[(0.0, 0.8), (0.06, 1.0), (0.22, 0.6), (0.55, 0.0)], scale=[(0.0, 0.5), (0.08, 0.9), (0.55, 1.0)])])
    # The fire hides what is behind it: light that is only added disappears over ground in full sun. It stands in front of the smoke
    # (fireball_smoke.nif), so that smoke left by the shot before does not dim it.
    look = dict(until=1.0, strength=1.15, lit=0.0, alpha=[(0.0, 1.0), (0.90, 1.0), (1.0, 0.0)], move=[(t, (0.0, high, 0.0)) for t, high in BLAST_LIFT if t <= 1.0])
    # One card is a picture that grows as a whole. Lumps fly off it at their own speed and burn on when the ball goes dark. They stand behind it, or
    # their small folds would cover its large ones and the fire would look the same all over.
    model.face_camera("Fire", [
        *add_blast(model, "Ball", "fire", blast, scale=BLAST_SCALE, front=54.0, **look),
        *(layer for group in (0, 1) for layer in add_blast(model, f"Lumps{group}", "bit", blast, scale=LUMP_SCALE, front=38.0 + 8.0 * group, lumps=blast_lumps(blast, group),
                                                           other=group == 0, slow=1.15 + 0.2 * group, **{**look, "strength": 0.95}))])
    # Light that burns the middle out while it is hottest.
    model.face_camera("Core", [model.layer("Heart", make_facing_glow(230.0, 62.0), GLOW, duration=0.20, strength=1.4, tint=(1.0, 0.82, 0.60), soft=10.0,
                                           alpha=[(0.0, 1.0), (0.04, 0.95), (0.10, 0.5), (0.20, 0.0)], scale=[(0.0, 0.5), (0.05, 0.95), (0.20, 1.10)])])
    # Burning bits shot out every way, far past the fire and gone at once: what shows that it went off and did not just light up.
    streaks = make_spark_debris_cloud(34, 30.0, 215.0, -60.0, 170.0, 30.0, 1.9, WHITE, (255, 170, 100, 210), 9 + 4 * list(BLASTS).index(blast))
    model.layer("Streaks", streaks, SPARKS, duration=0.36, strength=3.4, tint=(1.0, 0.56, 0.20), soft=2.0,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.12, 0.9), (0.24, 0.5), (0.36, 0.0)], scale=[(0.0, 0.08), (0.05, 0.55), (0.11, 0.86), (0.20, 1.02), (0.36, 1.14)])
    sparks = make_spark_debris_cloud(60, 18.0, 150.0, -40.0, 104.0, 11.0, 1.7, WHITE, (255, 190, 130, 220), 5)
    model.layer("Sparks", sparks, SPARKS, duration=0.80, strength=3.6, tint=(1.0, 0.54, 0.18), soft=2.0,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.40, 0.9), (0.80, 0.0)], scale=[(0.0, 0.1), (0.05, 0.55), (0.12, 0.82), (0.25, 0.98), (0.80, 1.12)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.25, (0.0, 0.0, 4.0)), (0.5, (0.0, 0.0, -6.0)), (0.80, (0.0, 0.0, -28.0))])
    # The air it pushes out bends what is seen through it, as in PoE2, for 0.15 s and then ever less.
    model.warp("Wave", make_uv_sphere(100.0, 12, 20), duration=0.32, strength=[(0.0, 0.3), (0.12, 0.3), (0.32, 0.0)], scale=[(0.0, 0.3), (0.06, 1.0), (0.15, 1.7), (0.32, 2.3)], at=(0.0, 0.0, 10.0))
    return build_show(model, "kFireballBurstSec")


def build_fireball_hand() -> bytes:
    """The moment a Fireball leaves the hand: a flash, flames thrown forward (+Y) and sparks that hang a while."""
    model = EffectModel("FireballHand", loop=False)
    model.face_camera("Flare", [model.layer("Flash", make_facing_glow(96.0, 6.0), GLOW, duration=0.18, strength=1.3, tint=(1.0, 0.80, 0.52), soft=6.0,
                                            alpha=[(0.0, 1.0), (0.06, 0.8), (0.18, 0.0)], scale=[(0.0, 0.5), (0.05, 1.0), (0.18, 0.8)])])
    jets = merged([make_flame_tongue(math.cos(a) * r * 9.0, math.sin(a) * r * 9.0, 0.0, 20.0, 46.0 * (0.7 + 0.5 * e), a, e) for a, r, e in scatter(5, 6)])
    forward = [((x, z, y), uv, c) for (x, y, z), uv, c in jets[0]], jets[1]
    model.layer("Jets", forward, FLAME, duration=0.30, strength=1.5, tint=(1.0, 0.66, 0.34), soft=4.0, scroll=(SHADER_VAR_V_OFFSET, 0.6),
                alpha=[(0.0, 0.8), (0.05, 1.0), (0.14, 0.6), (0.30, 0.0)], scale=[(0.0, 0.5), (0.08, 1.0), (0.30, 1.15)])
    sparks = make_spark_debris_cloud(22, 3.0, 30.0, -14.0, 20.0, 2.6, 0.9, WHITE, (255, 190, 130, 220), 11)
    model.layer("Sparks", sparks, SPARKS, duration=1.1, strength=3.2, tint=(1.0, 0.56, 0.20), soft=1.0,
                alpha=[(0.0, 0.0), (0.04, 1.0), (0.5, 0.8), (1.1, 0.0)], scale=[(0.0, 0.3), (0.12, 0.8), (1.1, 1.2)],
                move=[(0.0, (0.0, 4.0, 0.0)), (0.4, (0.0, 10.0, 3.0)), (1.1, (0.0, 12.0, -16.0))])
    return build_show(model, "kFireballHandSec")


def build_fireball_feet() -> bytes:
    """Fire that shoots up around the caster's feet as a Fireball is readied and dies down at once. Drawn on the floor, full size."""
    model = EffectModel("FireballFeet", loop=False)
    model.layer("Light", make_impact_disc(88.0, 2.0), GLOW, duration=0.9, strength=0.40, tint=(1.0, 0.50, 0.18), soft=8.0,
                alpha=[(0.0, 0.0), (0.05, 1.0), (0.25, 0.6), (0.9, 0.0)])
    for part, (count, seed, near, far, tall, length, turn) in enumerate(((14, 4, 32.0, 52.0, 32.0, 0.50, 0.05), (19, 15, 48.0, 76.0, 23.0, 0.75, -0.04))):
        rng, flames = random.Random(seed), []
        for i in range(count):
            a = math.tau * (i + rng.uniform(-0.3, 0.3)) / count
            r, high = rng.uniform(near, far), tall * rng.uniform(0.6, 1.15)
            flames.append(make_flame_tongue(math.cos(a) * r, math.sin(a) * r, 0.0, high * 0.62, high, a, rng.random(), rng.uniform(0.1, 0.45)))
        model.layer(f"Flames{part}", clustered(merged(flames), 16, 3, 3 + part), FLAME, duration=length, strength=1.8, tint=(1.0, 0.82, 0.52), soft=3.0, scroll=(SHADER_VAR_V_OFFSET, 1.5 * length),
                    alpha=[(0.0, 0.0), (0.05, 1.0), (length * 0.4, 0.75), (length, 0.0)], scale=[(0.0, 0.45), (0.10, 0.9), (length, 1.08)], spin=(0.0, 0.0, turn))
    rising = make_flecks(16, 26.0, 70.0, 3.0, 20.0, 1.3, 14)
    model.layer("Rising", rising, SPARKS, duration=1.0, strength=3.2, tint=EMBER, spin=(0.0, 0.0, 0.05),
                alpha=[(0.0, 0.0), (0.08, 1.0), (0.5, 0.8), (1.0, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (1.0, (0.0, 0.0, 52.0))])
    return build_show(model, "kFireballFeetSec")


def build_fireball_charge() -> bytes:
    """Fire gathering in the palm while a Fireball is readied. The runtime grows it from an ember to full size over the wind-up."""
    model = EffectModel("FireballCharge", loop=True)
    model.layer("Glow", make_glow_cards(58.0, 54.0, 0.0), GLOW, duration=0.30, strength=0.34, tint=(1.0, 0.46, 0.16), soft=8.0, alpha=pulse(0.30, 0.75, 1.0))
    model.face_camera("Ball", [
        model.layer(f"Boil{part}", make_facing_puffs(count, spread, size, seed, front=5.0 + 2.0 * part, depth=4.0, cells=2), FIREBALL, duration=length, strength=1.3,
                    tint=(1.0, 0.76 - 0.08 * part, 0.52), cover=True, lit=0.0, soft=4.0, spin=(0.0, 0.0, turn), alpha=pulse(length, 0.72, 0.95))
        for part, (count, spread, size, seed, turn, length) in enumerate(((5, 3.0, 15.0, 6, 1.0, 0.46), (4, 3.6, 12.0, 12, -1.0, 0.62)))])
    # Tongues curl up off the ball and sparks are drawn into it.
    tongues = merged([make_flame_tongue(math.cos(a) * r * 6.0, math.sin(a) * r * 6.0, -4.0, 11.0, 26.0 * (0.7 + 0.5 * e), a, e) for a, r, e in scatter(5, 14)])
    model.layer("Tongues", tongues, FLAME, duration=0.40, strength=1.4, tint=(1.0, 0.80, 0.52), soft=3.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), spin=(0.0, 0.0, 1.0))
    for part, (seed, turn) in enumerate(((3, 0.5), (19, -0.4))):
        sparks = make_spark_debris_cloud(12, 14.0, 30.0, -16.0, 22.0, 2.0, 0.8, WHITE, (255, 190, 130, 220), seed)
        model.layer(f"Drawn{part}", sparks, SPARKS, duration=0.36 + 0.12 * part, strength=3.0, tint=(1.0, 0.58, 0.24), soft=1.0, spin=(0.0, 0.0, turn),
                    alpha=[(0.0, 0.0), (0.08, 1.0), (0.24, 0.9), (0.36 + 0.12 * part, 0.0)], scale=[(0.0, 1.0), (0.36 + 0.12 * part, 0.2)])
    return model.build()


def build_firebolt_hit() -> bytes:
    """A small bolt striking a body or a wall: a spit of fire, a few sparks and a wisp of smoke."""
    model = EffectModel("FireboltHit", loop=False)
    model.face_camera("Fire", [
        model.layer("Flash", make_facing_glow(78.0, 14.0), GLOW, duration=0.14, strength=1.2, tint=(1.0, 0.80, 0.52), soft=6.0,
                    alpha=[(0.0, 1.0), (0.05, 0.7), (0.14, 0.0)], scale=[(0.0, 0.5), (0.04, 1.0), (0.14, 1.1)]),
        model.layer("Ball", make_facing_puffs(8, 17.0, 34.0, 5, front=12.0, depth=8.0, cells=2), FIREBALL, duration=0.34, strength=1.75, tint=(1.0, 0.64, 0.36), soft=5.0, cover=True, lit=0.0,
                    alpha=[(0.0, 1.0), (0.07, 0.95), (0.18, 0.5), (0.34, 0.0)], scale=[(0.0, 0.4), (0.05, 0.85), (0.12, 1.0), (0.34, 1.12)]),
        model.layer("Smoke", make_facing_puffs(11, 16.0, 34.0, 9, front=16.0, depth=8.0), SMOKE, duration=0.8, strength=1.0, tint=(0.16, 0.14, 0.115), soft=5.0, cover=True, lit=0.6,
                    alpha=[(0.0, 0.0), (0.08, 0.0), (0.18, 0.95), (0.4, 0.75), (0.8, 0.0)], scale=[(0.0, 0.6), (0.18, 0.9), (0.8, 1.35)], move=[(0.0, (0.0, 0.0, 0.0)), (0.8, (0.0, 16.0, 0.0))])])
    sparks = make_spark_debris_cloud(20, 5.0, 40.0, -14.0, 26.0, 4.2, 1.3, WHITE, (255, 190, 130, 220), 7)
    model.layer("Sparks", sparks, SPARKS, duration=0.5, strength=3.2, tint=(1.0, 0.54, 0.18), soft=2.0,
                alpha=[(0.0, 0.0), (0.03, 1.0), (0.22, 0.9), (0.5, 0.0)], scale=[(0.0, 0.2), (0.08, 0.7), (0.5, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (0.5, (0.0, 0.0, -10.0))])
    return build_show(model, "kFireboltHitSec")


def build_fireball_fizzle() -> bytes:
    """A Fireball that struck nothing going out at the end of its flight: the fire shrinks to sparks and a wisp of smoke."""
    model = EffectModel("FireballFizzle", loop=False)
    model.face_camera("Fire", [
        model.layer("Ball", make_facing_puffs(6, 9.0, 36.0, 5, front=6.0, depth=8.0, cells=2), FIREBALL, duration=0.32, strength=1.6, tint=(1.0, 0.60, 0.32), soft=5.0, cover=True, lit=0.0,
                    alpha=[(0.0, 1.0), (0.10, 0.8), (0.32, 0.0)], scale=[(0.0, 1.0), (0.10, 0.8), (0.32, 0.4)]),
        model.layer("Smoke", make_facing_puffs(11, 14.0, 32.0, 9, front=8.0, depth=8.0), SMOKE, duration=0.9, strength=1.0, tint=(0.16, 0.14, 0.115), soft=5.0, cover=True, lit=0.6,
                    alpha=[(0.0, 0.0), (0.06, 0.2), (0.22, 0.9), (0.5, 0.65), (0.9, 0.0)], scale=[(0.0, 0.6), (0.22, 0.9), (0.9, 1.5)], move=[(0.0, (0.0, 0.0, 0.0)), (0.9, (0.0, 18.0, 0.0))])])
    sparks = make_spark_debris_cloud(20, 3.0, 24.0, -10.0, 12.0, 2.8, 1.0, WHITE, (255, 190, 130, 220), 7)
    model.layer("Sparks", sparks, SPARKS, duration=0.8, strength=3.0, tint=(1.0, 0.54, 0.18), soft=2.0,
                alpha=[(0.0, 0.8), (0.10, 1.0), (0.4, 0.7), (0.8, 0.0)], scale=[(0.0, 0.4), (0.15, 0.8), (0.8, 1.2)], move=[(0.0, (0.0, 8.0, 0.0)), (0.3, (0.0, 26.0, -3.0)), (0.8, (0.0, 34.0, -30.0))])
    return build_show(model, "kFireballFizzleSec")


def build_fire_smoke() -> bytes:
    """Fire, where it went off: dark smoke, still lit from inside at first, and embers that fly out and drop."""
    model = EffectModel("FireSmoke", loop=False)
    model.layer("Smoke", make_puffs(14, 42.0, 72.0, 6, squash=0.86, flat=5), SMOKE, duration=2.6, strength=1.0, tint=SOOT, soft=14.0, cover=True, lit=0.75, haze=True,
                alpha=[(0.0, 0.0), (0.10, 0.0), (0.22, 0.66), (0.5, 0.54), (1.2, 0.25), (2.6, 0.0)],
                scale=[(0.0, 0.55), (0.12, 0.62), (0.30, 0.92), (2.6, 1.30)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.30, (0.0, 0.0, 4.0)), (2.6, (0.0, 0.0, 42.0))])
    model.layer("Heat", make_puffs(6, 30.0, 58.0, 9, squash=0.86), SMOKE, duration=0.75, strength=0.78, tint=(1.0, 0.36, 0.09), soft=14.0, haze=True,
                alpha=[(0.0, 0.0), (0.08, 0.35), (0.20, 0.5), (0.42, 0.18), (0.75, 0.0)], scale=[(0.0, 0.5), (0.2, 0.85), (0.75, 1.0)])
    embers = make_spark_debris_cloud(38, 22.0, 104.0, -34.0, 62.0, 4.6, 2.0, WHITE, (255, 170, 110, 230), 5)
    model.layer("Embers", embers, SPARKS, duration=1.5, strength=3.4, tint=EMBER, soft=2.0,
                alpha=[(0.0, 0.0), (0.05, 0.8), (0.4, 1.0), (0.62, 0.55), (0.8, 0.85), (1.1, 0.5), (1.5, 0.0)],
                scale=[(0.0, 0.25), (0.12, 0.62), (0.35, 0.92), (1.5, 1.06)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 7.0)), (0.75, (0.0, 0.0, -10.0)), (1.5, (0.0, 0.0, -58.0))])
    return build_after(model, "kFireSmokeSec")


def build_fireball_smoke(blast: str) -> bytes:
    """Fireball, where it went off: the smoke its fire turns into, rolling up and thinning out, and embers that fly out and drop."""
    model = EffectModel("FireballSmoke", loop=False)
    look = dict(until=2.6, strength=1.0, tint=(0.165, 0.150, 0.136), lit=0.6, alpha=[(0.0, 1.0), (2.1, 1.0), (2.6, 0.0)],
                move=[(t, (0.0, high, 0.0)) for t, high in BLAST_LIFT])
    model.face_camera("Cloud", add_blast(model, "Smoke", "smoke", blast, scale=BLAST_SCALE, front=26.0, **look))
    for group in (0, 1):
        model.face_camera(f"Cloud{group}", add_blast(model, f"Lumps{group}", "smoke", blast, scale=LUMP_SCALE, front=8.0 + 9.0 * group, lumps=blast_lumps(blast, group),
                                                     other=group == 0, slow=1.15 + 0.2 * group, **look))
    embers = make_spark_debris_cloud(38, 22.0, 104.0, -34.0, 62.0, 4.6, 2.0, WHITE, (255, 170, 110, 230), 5)
    model.layer("Embers", embers, SPARKS, duration=1.5, strength=3.4, tint=EMBER, soft=2.0,
                alpha=[(0.0, 0.0), (0.05, 0.8), (0.4, 1.0), (0.62, 0.55), (0.8, 0.85), (1.1, 0.5), (1.5, 0.0)],
                scale=[(0.0, 0.25), (0.12, 0.62), (0.35, 0.92), (1.5, 1.06)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 7.0)), (0.75, (0.0, 0.0, -10.0)), (1.5, (0.0, 0.0, -58.0))])
    return build_after(model, "kFireSmokeSec")


def build_fire_embers(fireball: bool = False) -> bytes:
    """Fire, on the floor below: embers and small flames that go out one after another over a little soot."""
    model = EffectModel("FireballEmbers" if fireball else "FireEmbers", loop=False)
    model.layer("Soot", make_ragged_disc(74.0, 1.4, 2.4, 6, reach=0.45), SMOKE, duration=3.8, strength=0.9, tint=(0.05, 0.045, 0.04), cover=True, lit=1.0,
                alpha=[(0.0, 0.0), (0.05, 0.6), (0.15, 1.0), (2.2, 0.8), (3.8, 0.0)], scale=[(0.0, 0.5), (0.12, 1.0), (3.8, 1.0)])
    model.layer("Light", make_impact_disc(105.0, 3.0), GLOW, duration=2.6, strength=0.30, tint=(1.0, 0.52, 0.22), soft=8.0,
                alpha=[(0.0, 0.0), (0.06, 1.0), (0.35, 0.55), (1.1, 0.32), (2.6, 0.0)])
    if fireball:
        # The blast meets the floor: a torn ring of fire races out to the edge of the radius, tongues of flame behind it, and throws up dust.
        wave = make_expanding_ring(70.0, 104.0, segments=72, z_height=7.0, jagged_outer=10.0, uv_repeats=6.0, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
        model.layer("Wave", torn_ring(wave, 5), SWIRL, duration=0.36, strength=2.0, tint=(1.0, 0.56, 0.22), soft=3.0,
                    alpha=[(0.0, 0.0), (0.03, 1.0), (0.14, 0.8), (0.36, 0.0)], scale=[(0.0, 0.15), (0.08, 0.60), (0.20, 0.92), (0.36, 1.08)])
        rng, blaze = random.Random(17), []
        for i in range(30):
            a, high = math.tau * (i + rng.uniform(-0.4, 0.4)) / 30, rng.uniform(20.0, 46.0)
            r = rng.uniform(54.0, 84.0)
            blaze.append(make_flame_tongue(math.cos(a) * r, math.sin(a) * r, 0.0, high * 0.9, high, a, rng.random(), rng.uniform(0.3, 0.7)))
        model.layer("Blaze", clustered(merged(blaze), 16, 3, 3), FLAME, duration=0.36, strength=1.5, tint=(1.0, 0.74, 0.44), soft=3.0, scroll=(SHADER_VAR_V_OFFSET, 0.7),
                    alpha=[(0.0, 0.0), (0.04, 1.0), (0.14, 0.75), (0.36, 0.0)], scale=[(0.0, 0.2), (0.08, 0.62), (0.22, 0.98), (0.36, 1.08)])
        # The picture of the ball ends in a straight line where it meets the floor. Flames and dust in front of that line hide it. They face the
        # viewer as well, and being nearer they are drawn after it.
        model.face_camera("Front", [
            model.layer("Skirt", make_flame_skirt(22, 112.0, 52.0, 30.0, 12, 84.0), FLAME, duration=0.34, strength=1.6, tint=(1.0, 0.72, 0.42), soft=4.0, scroll=(SHADER_VAR_V_OFFSET, 0.7),
                        alpha=[(0.0, 0.0), (0.03, 1.0), (0.12, 0.8), (0.34, 0.0)], scale=[(0.0, 0.2), (0.06, 0.55), (0.14, 0.92), (0.34, 1.1)]),
            # Fire rolls out over the floor in lumps, each at its own distance, so that no two end at the same height.
            *(layer for other, lumps in enumerate(FLOOR_LUMPS) for layer in
              add_blast(model, f"Roll{other}", "bit", "", until=1.0, scale=LUMP_SCALE, front=46.0 + 9.0 * other, lumps=lumps, apart=18.0, flat=0.7, other=bool(other),
                        slow=0.95 + 0.15 * other, strength=1.15, lit=0.0, alpha=[(0.0, 1.0), (0.90, 1.0), (1.0, 0.0)])),
            # Games with linear lighting show an opacity of 0.9 as 0.78 and 0.35 as 0.08, so dust that is to be seen stays near 1.
            model.layer("Bank", make_puff_row(26, 138.0, 62.0, 4.0, 3, 92.0), SMOKE, duration=1.9, strength=1.3, tint=EARTH, soft=8.0, cover=True, lit=0.9,
                        alpha=[(0.0, 0.0), (0.05, 0.7), (0.16, 1.0), (0.45, 0.9), (1.0, 0.64), (1.9, 0.0)],
                        scale=[(0.0, 0.2), (0.06, 0.55), (0.16, 0.95), (0.5, 1.12), (1.9, 1.36)])])
        # Dust rolls outwards along the floor.
        model.layer("Dust", make_puff_ring(26, 86.0, 62.0, 17.0, 7), SMOKE, duration=2.0, strength=1.25, tint=EARTH, soft=12.0, cover=True, lit=0.9, haze=True,
                    alpha=[(0.0, 0.0), (0.03, 0.7), (0.12, 0.95), (0.5, 0.8), (1.1, 0.55), (2.0, 0.0)], scale=[(0.0, 0.22), (0.07, 0.62), (0.20, 0.98), (0.5, 1.12), (2.0, 1.34)])
        model.layer("Dirt", make_dust_puffs(16, 84.0, 40.0, 24.0, 9, squash=1.2), DUST, duration=0.8, strength=1.4, tint=(0.34, 0.29, 0.23), soft=6.0, cover=True, lit=0.9, haze=True,
                    alpha=[(0.0, 0.0), (0.03, 0.85), (0.2, 0.7), (0.8, 0.0)], scale=[(0.0, 0.3), (0.08, 0.85), (0.8, 1.15)],
                    move=[(0.0, (0.0, 0.0, -10.0)), (0.10, (0.0, 0.0, 14.0)), (0.3, (0.0, 0.0, 20.0)), (0.8, (0.0, 0.0, -2.0))])
        for part, (count, seed, top, land) in enumerate(((11, 5, 46.0, 0.56), (9, 13, 84.0, 0.80))):
            model.body(f"Stones{part}", make_chips(count, 30.0, 118.0, 2.6, (96, 88, 78), seed, dark=(62, 56, 50)), STONE_MATTER, duration=2.6,
                       alpha=[(0.0, 0.0), (0.02, 1.0), (2.2, 1.0), (2.6, 0.0)], scale=[(0.0, 0.2), (land * 0.5, 0.74), (land, 1.0), (2.6, 1.0)],
                       move=[(0.0, (0.0, 0.0, 0.0)), (land * 0.25, (0.0, 0.0, top * 0.75)), (land * 0.5, (0.0, 0.0, top)), (land * 0.75, (0.0, 0.0, top * 0.75)),
                             (land, (0.0, 0.0, 0.0)), (land + 0.08, (0.0, 0.0, top * 0.06)), (land + 0.16, (0.0, 0.0, 0.0)), (2.6, (0.0, 0.0, 0.0))])
    for part, (count, seed, length) in enumerate(((16, 3, 1.5), (18, 11, 2.1), (18, 23, 2.7), (15, 37, 3.3), (11, 41, 3.9))):
        beat = length / 7.0
        flicker = [(0.0, 0.0), (0.05, 0.3), (0.16, 1.0)] + [(0.16 + beat * k, (0.62, 1.0, 0.48, 0.86, 0.36)[(k - 1 + part) % 5] * (1.0 - 0.09 * k)) for k in range(1, 6)] + [(length, 0.0)]
        model.layer(f"Coals{part}", clustered(make_flecks(count, 6.0, 98.0, 1.6, 3.2, 3.4, seed, flat=True), 12, 5, 3 + part % 2, dim=0.6), SPARKS, duration=length, strength=4.0, tint=EMBER,
                    alpha=flicker, scale=[(0.0, 0.35), (0.14, 0.94), (0.2, 1.0), (length, 1.0)])
    # The colour ramp comes out dark red in the game, so Fireball colours its flames itself.
    look = dict(strength=1.4, tint=(1.0, 0.66, 0.36)) if fireball else dict(strength=1.25, ramp=FLAME_RAMP, row=0.42)
    for part, (count, seed, length) in enumerate(((18, 8, 1.6), (9, 31, 3.0))):
        rng, flames = random.Random(seed), []
        for a, r, extra in scatter(count, seed):
            if fireball:  # A few that burn well among many small ones, closer together in the middle: alike and evenly spread they look like candles.
                r, tall = r ** 1.4, 3.0 + 14.0 * extra ** 3
            else:
                tall = 4.5 + 5.0 * extra
            flames.append(make_flame_tongue(math.cos(a) * r * 86.0, math.sin(a) * r * 86.0, 0.6, tall * rng.uniform(0.55, 0.80), tall, rng.uniform(0.0, math.pi), rng.random(), rng.uniform(-0.25, 0.25)))
        beat = length / 8.0
        model.layer(f"Flames{part}", clustered(merged(flames), 16, 3, 3 + part), FLAME, duration=length, **look, soft=1.5, scroll=(SHADER_VAR_V_OFFSET, 1.1 * length),
                    alpha=[(0.0, 0.0), (0.10, 0.0), (0.18, 1.0)] + [(0.18 + beat * k, (0.72, 1.0, 0.8, 0.9, 0.55, 0.6)[k - 1]) for k in range(1, 7)] + [(length, 0.0)])
    rising = make_flecks(16, 6.0, 72.0, 3.0, 10.0, 1.5, 14)
    model.layer("Rising", rising, SPARKS, duration=2.4, strength=3.0, tint=EMBER, spin=(0.0, 0.0, 0.07),
                alpha=[(0.0, 0.0), (0.25, 0.0), (0.5, 0.9), (1.2, 0.7), (2.4, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (2.4, (0.0, 0.0, 46.0))])
    return build_after(model, "kFireEmbersSec")


def build_frost_after() -> bytes:
    """Frostbolt, where it burst: a cold cloud that sinks and thins out, and snow falling out of it."""
    model = EffectModel("FrostAfter", loop=False)
    model.layer("Cloud", make_puffs(15, 50.0, 76.0, 12, squash=0.72, flat=8), SMOKE, duration=2.3, strength=1.5, tint=COLD_FOG, soft=14.0, cover=True, lit=0.75, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.25), (0.18, 0.76), (0.5, 0.54), (1.2, 0.32), (2.3, 0.0)],
                scale=[(0.0, 0.40), (0.10, 0.78), (0.3, 1.0), (2.3, 1.18)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, -1.0)), (0.9, (0.0, 0.0, -13.0)), (2.3, (0.0, 0.0, -30.0))])
    model.layer("Wisps", make_wisp_cards_ring(6, 42.0, 62.0, -14.0, WHITE), WISPS, duration=1.1, strength=1.0, ramp=ICE_RAMP, row=0.66, soft=8.0, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.7), (0.3, 0.55), (1.1, 0.0)], scale=[(0.0, 0.4), (0.12, 0.85), (1.1, 1.25)], spin=(0.0, 0.0, 0.12))
    for part, (seed, length, fall) in enumerate(((9, 1.8, 46.0), (21, 2.5, 58.0))):
        model.layer(f"Snow{part}", make_flecks(26, 6.0, 88.0, -34.0, 40.0, 1.7, seed), SPARKS, duration=length, strength=1.4, tint=(0.80, 0.90, 1.0), soft=2.0,
                    alpha=[(0.0, 0.0), (0.06, 0.2), (0.2, 1.0), (length * 0.6, 0.8), (length, 0.0)], spin=(0.0, 0.0, 0.06 * (1 - 2 * part)),
                    scale=[(0.0, 0.25), (0.14, 0.85), (0.4, 1.0), (length, 1.08)], move=[(0.0, (0.0, 0.0, 0.0)), (0.35, (0.0, 0.0, 2.0)), (length, (0.0, 0.0, -fall))])
    return build_after(model, "kFrostAfterSec")


def build_slam_after() -> bytes:
    """Aftershock: the floor stays broken. Cracks, plates pushed up, stones that drop back, and dust."""
    model = EffectModel("SlamAfter", loop=False)
    model.layer("Cracks", make_ground_cracks(9, 5.0, 100.0, 7.6, 4), GLOW, duration=3.7, strength=1.0, tint=(0.06, 0.05, 0.042), cover=True, lit=1.0,
                alpha=[(0.0, 0.0), (0.03, 1.0), (0.5, 0.90), (1.4, 0.50), (2.4, 0.20), (3.7, 0.0)], scale=[(0.0, 0.30), (0.10, 1.0), (3.7, 1.0)])
    heaps = [make_clods(18, 10.0, 66.0, 6.4, (112, 98, 82), 7, sunk=0.22), make_clods(28, 20.0, 88.0, 2.9, (104, 92, 78), 15, sunk=0.15)]
    # The large lumps settle first, or repeated aftershocks would seem to heap up rubble.
    for part, ((lumps, shade), rest, gone, deep) in enumerate(zip(heaps, (0.8, 2.2), (2.0, 3.9), (12.0, 6.0))):
        model.layer(f"Shade{part}", shade, GLOW, duration=gone, strength=1.0, tint=(0.03, 0.026, 0.022), cover=True, lit=1.0,
                    alpha=[(0.0, 0.0), (0.06, 0.0), (0.14, 0.85), (rest, 0.8), (gone, 0.0)])
        model.body(f"Clods{part}", lumps, EARTH_MATTER, duration=gone,
                    alpha=[(0.0, 0.0), (0.03, 0.0), (0.04, 1.0), (gone - 0.3, 1.0), (gone, 0.0)],
                    move=[(0.0, (0.0, 0.0, -9.0)), (0.03, (0.0, 0.0, -9.0)), (0.10, (0.0, 0.0, 2.5)), (0.2, (0.0, 0.0, 0.0)), (rest, (0.0, 0.0, 0.0)), (gone, (0.0, 0.0, -deep))])
    for part, (count, seed, top, land) in enumerate(((16, 5, 34.0, 0.52), (14, 13, 56.0, 0.72))):
        stones = make_chips(count, 24.0, 98.0, 2.7, (126, 116, 102), seed, dark=(86, 78, 68))
        model.body(f"Stones{part}", stones, STONE_MATTER, duration=3.6,
                    alpha=[(0.0, 0.0), (0.02, 1.0), (3.2, 1.0), (3.6, 0.0)], scale=[(0.0, 0.35), (land * 0.5, 0.78), (land, 1.0), (3.6, 1.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (land * 0.25, (0.0, 0.0, top * 0.75)), (land * 0.5, (0.0, 0.0, top)), (land * 0.75, (0.0, 0.0, top * 0.75)),
                          (land, (0.0, 0.0, 0.0)), (land + 0.08, (0.0, 0.0, top * 0.08)), (land + 0.16, (0.0, 0.0, 0.0)), (2.4, (0.0, 0.0, 0.0)), (3.6, (0.0, 0.0, -5.0))])
    dust = lifted(make_puffs(18, 78.0, 66.0, 3, squash=0.58, tip=0.45, flat=5), 20.0)
    model.layer("Dust", dust, SMOKE, duration=2.2, strength=1.6, tint=EARTH, soft=12.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.04, 0.35), (0.16, 0.90), (0.6, 0.62), (1.3, 0.28), (2.2, 0.0)], scale=[(0.0, 0.30), (0.14, 0.82), (0.4, 1.0), (2.2, 1.20)],
                move=[(0.0, (0.0, 0.0, 0.0)), (2.2, (0.0, 0.0, 12.0))])
    kicks = make_dust_puffs(16, 84.0, 38.0, 20.0, 9, squash=1.15)
    model.layer("Dirt", kicks, DUST, duration=0.95, strength=1.5, tint=(0.34, 0.29, 0.23), soft=6.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.03, 0.9), (0.2, 0.75), (0.95, 0.0)], scale=[(0.0, 0.45), (0.08, 0.88), (0.95, 1.12)],
                move=[(0.0, (0.0, 0.0, -10.0)), (0.12, (0.0, 0.0, 12.0)), (0.35, (0.0, 0.0, 15.0)), (0.95, (0.0, 0.0, -4.0))])
    return build_after(model, "kSlamAfterSec")


def build_storm_scar() -> bytes:
    """Stormcaller Arrow: what the bolt burnt into the floor. Forked marks that glow, cool down and stay dark for a while."""
    model = EffectModel("StormScar", loop=False)
    end = AFTER_SEC["kStormScarSec"]
    branches = lambda width: merged([make_ground_cracks(7, 3.0, 100.0, width, 12), make_ground_cracks(8, 2.0, 58.0, width * 0.75, 31)])
    model.layer("Soot", make_ragged_disc(58.0, 1.3, 1.6, 9, reach=0.55, uneven=0.6), SMOKE, duration=end - 0.8, strength=0.9, tint=(0.045, 0.043, 0.052), cover=True, lit=1.0,
                alpha=[(0.0, 0.0), (0.05, 0.75), (2.0, 0.62), (end - 0.8, 0.0)], scale=[(0.0, 0.45), (0.08, 1.0), (end - 0.8, 1.0)])
    model.layer("Marks", branches(3.4), GLOW, duration=end, strength=1.0, tint=(0.030, 0.028, 0.040), cover=True, lit=1.0,
                alpha=[(0.0, 0.0), (0.04, 0.95), (2.4, 0.85), (4.2, 0.38), (end, 0.0)])
    # The glow follows the same lines and throws a faint light on the floor around them.
    model.layer("Heat", raised(branches(2.0), 0.4), GLOW, duration=1.9, strength=2.1, tint=ARC_VOLT, alpha=[
        (0.0, 0.0), (0.04, 1.0), (0.16, 0.72), (0.24, 0.90), (0.45, 0.52), (0.60, 0.62), (0.95, 0.30), (1.40, 0.12), (1.9, 0.0)])
    model.layer("Halo", make_impact_disc(105.0, 2.2), GLOW, duration=1.3, strength=0.42, tint=VIOLET, soft=8.0, alpha=[(0.0, 0.0), (0.04, 1.0), (0.24, 0.70), (0.6, 0.34), (1.3, 0.0)])
    # Leftover charge jumps along the floor, less and less often.
    for part, (seed, reach, windows) in enumerate(((5, 74.0, ((0.52, 0.10, 0.9), (1.18, 0.07, 0.55))), (16, 58.0, ((0.74, 0.09, 0.8), (1.62, 0.07, 0.45))), (27, 46.0, ((0.96, 0.08, 0.65), (2.05, 0.06, 0.35))))):
        length = windows[-1][0] + windows[-1][1] + 0.05
        jumps = make_floor_runners(3, 9.0, reach, 1.7, seed)
        model.layer(f"Jumps{part}", jumps, GLOW, duration=length, strength=1.5, tint=ARC_VOLT, alpha=crackle(*windows, end=length))
    for part, (seed, length, top) in enumerate(((7, 1.1, 20.0), (19, 2.0, 12.0))):
        model.layer(f"Sparks{part}", make_flecks(13, 6.0, 82.0, 2.0, 9.0, 1.9, seed), SPARKS, duration=length, strength=2.8, tint=(0.74, 0.76, 1.0),
                    alpha=[(0.0, 0.0), (0.06, 1.0), (length * 0.35, 0.55), (length * 0.5, 0.9), (length * 0.7, 0.35), (length, 0.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (length * 0.25, (0.0, 0.0, top)), (length * 0.6, (0.0, 0.0, top * 0.35)), (length, (0.0, 0.0, -1.0))], scale=[(0.0, 0.5), (0.2, 0.92), (length, 1.05)])
    model.layer("Steam", lifted(make_puffs(7, 40.0, 40.0, 14, squash=0.8, tip=0.5), 15.0), SMOKE, duration=2.4, strength=1.0, tint=(0.40, 0.39, 0.46), soft=10.0, cover=True, lit=0.85, haze=True,
                alpha=[(0.0, 0.0), (0.10, 0.0), (0.4, 0.34), (1.1, 0.22), (2.4, 0.0)], scale=[(0.0, 0.6), (0.4, 0.9), (2.4, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (2.4, (0.0, 0.0, 26.0))])
    return build_after(model, "kStormScarSec")


def make_fallen_splinters(count: int, r_min: float, r_max: float, length: tuple[float, float], seed: int, *, width: tuple[float, float] = (0.13, 0.20)) -> Mesh:
    """Sharp slivers of ice lying about on the ground, pointing every way and hardly tipped up. width is half of theirs per unit of length."""
    rng = random.Random(seed)
    meshes = []
    for a, r, extra in scatter(count, seed):
        d, turn, size = r_min + (r_max - r_min) * r, a + rng.uniform(-1.2, 1.2), length[0] + (length[1] - length[0]) * extra ** 1.5
        wide = size * rng.uniform(*width)
        axis = normalize3((math.cos(turn), math.sin(turn), rng.uniform(0.02, 0.34)))
        meshes.append(make_splinter((math.cos(a) * d, math.sin(a) * d, 0.5 * wide + 0.35 * size * axis[2]), axis, (0.0, 0.0, 1.0), size, wide, wide * 0.6, rng.random(),
                                    bright=ICE_FACES["bright"], dark=ICE_FACES["dark"]))
    return merged(meshes)


def build_herald_ice() -> bytes:
    """Herald of Ice: the frozen body has burst. Its shell flies off in lumps, crumbs drop, powder snow hangs where it stood, and a low cold fog draws in."""
    model = EffectModel("HeraldIce", loop=False)
    end = AFTER_SEC["kHeraldIceSec"]
    model.layer("Rime", make_drift(112.0, 1.4, 4.4, 11), FROST_GRAIN, duration=2.4, strength=1.3, tint=(0.78, 0.84, 0.92), cover=True, lit=0.7,
                alpha=[(0.0, 0.0), (0.06, 0.6), (0.20, 1.0), (1.3, 0.85), (2.4, 0.0)], scale=[(0.0, 0.30), (0.10, 0.80), (0.22, 1.0), (2.4, 1.0)])
    mist = []
    for i in range(16):
        k, r = i * 2.39996, 22.0 + 52.0 * ((i * 7) % 11) / 10.0
        puff = make_puffs(1, 0.1, 64.0, 70 + i, squash=0.46, tip=0.4)
        mist.append(([((x + math.cos(k) * r, y + math.sin(k) * r, z), uv, c) for (x, y, z), uv, c in puff[0]], puff[1]))
    model.layer("Fog", lifted(merged(mist), 9.0), SMOKE, duration=2.2, strength=1.7, tint=COLD_FOG, soft=10.0, cover=True, lit=0.7, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.45), (0.18, 0.92), (0.7, 0.74), (1.4, 0.38), (2.2, 0.0)], scale=[(0.0, 0.45), (0.14, 1.0), (0.4, 1.04), (2.2, 0.72)])
    for part, (seed, length, fall) in enumerate(((13, 1.8, 26.0), (29, end, 34.0))):
        model.layer(f"Snow{part}", make_flecks(40, 5.0, 84.0, 8.0, 66.0, 2.1, seed), SPARKS, duration=length, strength=2.2, tint=(0.80, 0.91, 1.0), soft=2.0,
                    alpha=[(0.0, 0.0), (0.08, 0.0), (0.18, 1.0), (length * 0.55, 0.85), (length, 0.0)], spin=(0.0, 0.0, 0.07 * (1 - 2 * part)),
                    scale=[(0.0, 0.25), (0.09, 0.45), (0.28, 0.94), (length, 1.10)], move=[(0.0, (0.0, 0.0, 6.0)), (0.30, (0.0, 0.0, 9.0)), (length, (0.0, 0.0, -fall))])
    # Needles burst out of the body every way, longer than it is wide, and are gone within a third of a second. Splinters are left of them.
    needles = [make_clear(tuple(9.0 * c for c in way), way, 34.0 + 30.0 * ((i * 0.618) % 1.0), 2.9 + 1.5 * ((i * 0.414) % 1.0), NEEDLE, 60 + i, sides=5, rough=0.24, bend=0.06) for i, way in enumerate(sphere_directions(20, -0.30, 0.92, 5))]
    add_ice(model, "Needles", merged(needles), duration=0.34, at=(0.0, 0.0, 44.0), alpha=[(0.0, 1.0), (0.18, 1.0), (0.34, 0.0)], edge=1.1, scale=[(0.0, 0.18), (0.06, 1.0), (0.18, 1.18), (0.34, 1.45)])
    model.layer("Flash", make_glow_at((0.0, 0.0, 44.0), 150.0), GLOW, duration=0.22, strength=0.9, tint=(0.62, 0.80, 1.0), soft=14.0, haze=True, alpha=[(0.0, 1.0), (0.06, 0.9), (0.22, 0.0)])
    model.face_camera("Burst", [model.layer("Ring", torn_ring(make_ring(78.0, 92.0, 0.0, 0.0, segments=64), 5), GLOW, duration=0.32, strength=0.8, tint=(0.62, 0.80, 1.0), soft=6.0, alpha=[(0.0, 0.9), (0.12, 0.6), (0.32, 0.0)],
                                            scale=[(0.0, 0.15), (0.10, 0.75), (0.32, 1.15)])], at=(0.0, 0.0, 44.0))
    for part, (count, size, seed, land) in enumerate(((16, (1.7, 3.4), 4, 0.40), (24, (1.0, 2.0), 15, 0.52))):
        gone = 1.9 + 0.4 * part
        add_ice(model, f"Splinters{part}", make_chunks(count, 12.0, 80.0, size[0] * 0.4, size[0] * 0.8, size, seed, long=3.2, sides=4, clear=True), duration=gone, edge=0.5,
                alpha=[(0.0, 0.0), (0.02, 1.0), (gone - 0.6, 1.0), (gone, 0.0)], scale=[(0.0, 0.25), (land * 0.5, 0.80), (land, 1.0), (gone, 1.0)],
                move=[(0.0, (0.0, 0.0, 34.0)), (land * 0.35, (0.0, 0.0, 44.0)), (land * 0.7, (0.0, 0.0, 26.0)), (land, (0.0, 0.0, 0.0)), (gone, (0.0, 0.0, -0.5))])
    return build_after(model, "kHeraldIceSec")


def make_flakes(count: int, r_min: float, r_max: float, low: float, high: float, size: float, seed: int, *, tones: tuple[int, int] = (98, 210)) -> Mesh:
    """Thin torn scraps over a disc, each tipped its own way, in greys that differ. They do not shine like flecks."""
    rng = random.Random(seed)
    meshes = []
    for a, r, _ in scatter(count, seed):
        d, turn, tip = r_min + (r_max - r_min) * r, rng.uniform(0.0, math.tau), rng.uniform(-1.1, 1.1)
        at = (math.cos(a) * d, math.sin(a) * d, rng.uniform(low, high))
        side = (math.cos(turn), math.sin(turn), 0.0)
        up = (-side[1] * math.cos(tip), side[0] * math.cos(tip), math.sin(tip))
        tone = rng.randrange(*tones)
        ring = [(k * math.tau / 5 + rng.uniform(-0.4, 0.4), 0.5 * size * rng.uniform(0.45, 1.15)) for k in range(5)]
        verts = [(tuple(at[j] + s * (side[j] * math.cos(b) + up[j] * 0.62 * math.sin(b)) for j in range(3)), FLAT, (tone, tone, tone, 255)) for b, s in ring]
        meshes.append((verts, [(0, 1, 2), (0, 2, 3), (0, 3, 4)]))
    return merged(meshes)


def build_herald_ash() -> bytes:
    """Herald of Ash: the body has burnt out. Grey flakes sink, embers climb out of them, and ash lies where it stood."""
    model = EffectModel("HeraldAsh", loop=False)
    end = AFTER_SEC["kHeraldAshSec"]
    model.layer("Ash", make_drift(100.0, 1.4, 3.8, 13, uneven=0.5), FROST_GRAIN, duration=2.6, strength=2.2, tint=(0.60, 0.575, 0.55), cover=True, lit=1.0,
                alpha=[(0.0, 0.0), (0.08, 0.6), (0.25, 1.0), (1.3, 0.75), (2.6, 0.0)], scale=[(0.0, 0.35), (0.14, 0.95), (0.25, 1.0), (2.6, 1.0)])
    model.layer("Glow", make_impact_disc(86.0, 2.6), GLOW, duration=1.3, strength=0.32, tint=(1.0, 0.52, 0.22), soft=8.0, alpha=[(0.0, 0.0), (0.06, 1.0), (0.4, 0.5), (1.3, 0.0)])
    model.layer("Cloud", lifted(make_puffs(11, 46.0, 66.0, 17, squash=0.8, tip=0.5), 32.0), SMOKE, duration=1.9, strength=1.7, tint=(0.46, 0.43, 0.41), soft=14.0, cover=True, lit=0.8, haze=True,
                alpha=[(0.0, 0.0), (0.08, 0.0), (0.25, 0.90), (0.75, 0.82), (1.2, 0.42), (1.9, 0.0)], scale=[(0.0, 0.5), (0.22, 0.88), (1.9, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (1.9, (0.0, 0.0, 34.0))])
    model.layer("Heat", lifted(make_puffs(5, 26.0, 50.0, 23, squash=0.9), 28.0), SMOKE, duration=0.55, strength=1.1, tint=(1.0, 0.34, 0.08), soft=12.0, haze=True,
                alpha=[(0.0, 0.0), (0.06, 0.3), (0.16, 0.45), (0.32, 0.15), (0.55, 0.0)], scale=[(0.0, 0.5), (0.2, 0.9), (0.55, 1.05)])
    for part, (count, seed, length, climb) in enumerate(((22, 6, 1.9, 58.0), (18, 25, end, 74.0))):
        model.layer(f"Embers{part}", make_flecks(count, 4.0, 66.0, 6.0, 40.0, 3.4, seed), SPARKS, duration=length, strength=3.6, tint=EMBER, soft=2.0, spin=(0.0, 0.0, 0.16 * (1 - 2 * part)),
                    alpha=[(0.0, 0.0), (0.05, 0.9), (0.4, 1.0), (length * 0.4, 0.55), (length * 0.55, 0.85), (length * 0.8, 0.35), (length, 0.0)],
                    scale=[(0.0, 0.2), (0.12, 0.62), (0.35, 0.86), (length, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, climb * 0.28)), (length, (0.0, 0.0, climb))])
    for part, (count, seed, length, high) in enumerate(((30, 9, 2.1, 46.0), (32, 33, end, 74.0))):
        # A few large pale ones among them tell ash from dust.
        flakes = merged([make_flakes(count, 4.0, 90.0, 4.0, high, 4.4, seed), make_flakes(3, 12.0, 62.0, 14.0, high, 7.4, seed + 2, tones=(222, 256))])
        model.layer(f"Flakes{part}", flakes, GLOW, duration=length, strength=1.0, tint=(0.65, 0.63, 0.61), soft=1.5, cover=True, lit=0.9,
                    alpha=[(0.0, 0.0), (0.10, 0.0), (0.25, 1.0), (length * 0.7, 0.9), (length, 0.0)], spin=(0.0, 0.0, 0.11 * (2 * part - 1)),
                    scale=[(0.0, 0.3), (0.25, 0.85), (length, 1.08)], move=[(0.0, (0.0, 0.0, 6.0)), (0.35, (0.0, 0.0, 14.0)), (length, (0.0, 0.0, -high * 0.45))])
    coals = clustered(make_flecks(24, 4.0, 74.0, 1.6, 2.8, 3.4, 21, flat=True), 12, 5, 5, dim=0.6)
    model.layer("Coals", coals, SPARKS, duration=2.2, strength=3.4, tint=EMBER, alpha=[(0.0, 0.0), (0.12, 1.0), (0.5, 0.6), (0.8, 0.85), (1.2, 0.4), (1.6, 0.45), (2.2, 0.0)])
    return build_after(model, "kHeraldAshSec")


def stream_strands(throws: Sequence[tuple[float, float, float]], total: int, seed: int) -> list[list[tuple[tuple[float, float, float], float]]]:
    """Strands of liquid from the origin to (0, 100, 0) as points with a radius. A throw is (bulge to the side, bulge upwards, radius).

    Each strand coils on its way and gathers unevenly into beads with thin necks between them, as thick liquid does.
    """
    rng = random.Random(seed)
    strands = []
    for side, high, radius in throws:
        a, b = rng.uniform(0.0, math.tau), rng.uniform(0.0, math.tau)
        # They leave from all over the body and go in at different spots: ends that meet in one point would look like a leaf.
        start = (11.0 * math.cos(a), 6.0 * math.sin(a), 5.0 * math.sin(b))
        goal = (6.0 * math.cos(b), 0.0, 10.0 * math.sin(a + b))
        strand = []
        for k in range(total + 1):
            t = k / total
            bow, coil, turn = 4.0 * t * (1.0 - t), 6.0 * math.sin(math.pi * t) ** 0.7, 10.0 * t + a
            bead = 0.5 + 0.30 * math.sin(37.0 * t + b + 2.0 * math.sin(6.0 * t + a)) + 0.20 * math.sin(71.0 * t + 2.0 * a)
            near = min(1.0, 14.0 * min(t, 1.0 - t))
            strand.append(((start[0] * (1.0 - t) + goal[0] * t + side * bow + coil * math.cos(turn), start[1] * (1.0 - t) + 100.0 * t,
                            start[2] * (1.0 - t) + goal[2] * t + high * bow + coil * math.sin(turn)),
                           radius * (0.34 + 0.80 * bead ** 2) * (0.12 + 0.88 * math.sqrt(max(0.0, 1.0 - (1.0 - near) ** 2)))))
        strands.append(strand)
    return strands


def wet_color(n: Sequence[float], glint: float) -> tuple[int, int, int, int]:
    """Thick poison lit from above: nearly black below, dark olive on the sides, and a narrow wet highlight that comes and goes."""
    lit = max(0.0, 0.5 + 0.5 * (0.30 * n[0] - 0.30 * n[1] + 0.905 * n[2]))
    shine = glint * lit ** 16
    return (*(round(255 * min(1.0, low + (high - low) * lit ** 1.6 + gleam * shine)) for low, high, gleam in ((0.035, 0.27, 0.62), (0.05, 0.33, 0.62), (0.005, 0.02, 0.34))), 236)


def make_wet_tube(points: Sequence[tuple[tuple[float, float, float], float]], first: int, last: int, sides: int = 8, wet: float = 0.0) -> Mesh:
    """The stretch of a strand between two of its points as a round tube. wet shifts where along it the light catches."""
    verts, tris = [], []
    for k in range(first, last + 1):
        p, q = points[max(0, k - 1)][0], points[min(len(points) - 1, k + 1)][0]
        d = normalize3(tuple(q[j] - p[j] for j in range(3)))
        across = normalize3(cross3(d, (0.0, 0.0, 1.0)))
        up = cross3(across, d)
        at, r = points[k]
        glint = max(0.0, 0.45 + 0.75 * math.sin(1.9 * k + wet))
        for s in range(sides):
            b = (s + 0.5 * (k % 2)) / sides * math.tau
            n = tuple(across[j] * math.cos(b) + up[j] * math.sin(b) for j in range(3))
            verts.append((tuple(at[j] + n[j] * r for j in range(3)), FLAT, wet_color(n, glint)))
    for ring in range(last - first):
        for s in range(sides):
            c, e = ring * sides + s, ring * sides + (s + 1) % sides
            tris += [(c, c + sides, e), (e, c + sides, e + sides)]
    return verts, tris


def build_plague_stream() -> bytes:
    """Herald of Plague: liquid poison leaves the dead, reaches the next victim, who stands 100 away along +Y, and is pulled into them."""
    model = EffectModel("PlagueStream", loop=False)
    end, parts, steps = AFTER_SEC["kPlagueStreamSec"], 6, 7
    thick = stream_strands(((-9.0, 15.0, 3.3), (12.0, 20.0, 2.5), (4.0, 5.0, 2.8)), parts * steps, 4)
    thin = stream_strands(((-18.0, 25.0, 1.3), (17.0, 9.0, 1.1), (-3.0, 27.0, 1.0), (-13.0, 4.0, 1.2)), parts * steps, 9)
    reach, leave = 0.22, 0.34
    pull = (end - leave) / (parts + 1)

    def sag(at: float) -> float:
        return -6.0 * max(0.0, at - reach) / (end - reach)  # The same for every part, or they would come apart.

    for part in range(parts):
        shown, gone = reach * part / parts, leave + pull * part
        last = min(end, gone + 2.0 * pull)
        tubes = [make_wet_tube(s, part * steps, (part + 1) * steps, 8, 2.0 * i) for i, s in enumerate(thick)] + [make_wet_tube(s, part * steps, (part + 1) * steps, 5, 2.0 * i) for i, s in enumerate(thin)]
        model.layer(f"Strand{part}", merged(tubes), GLOW, strength=1.0, cover=True, solid=True, lit=0.7, duration=last,
                    alpha=[(0.0, 0.0), (shown + 0.005, 0.0), (shown + 0.035, 1.0), (gone, 1.0), (last, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (reach, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, sag(last)))])
    for i, strand in enumerate(thick):
        # A round drop rides on the front of each strand while it grows, so that it never ends in a cut.
        path = [strand[k * steps // 2][0] for k in range(2 * parts + 1)]
        size = 1.05 * max(r for _, r in strand)
        drop = [((0.0, size * u, 0.0), size * w) for u, w in ((-3.4, 0.10), (-2.2, 0.36), (-1.1, 0.72), (-0.3, 0.97), (0.3, 0.96), (0.75, 0.68), (0.97, 0.26), (1.0, 0.02))]
        model.layer(f"Head{i}", make_wet_tube(drop, 0, len(drop) - 1, 9, 1.0), GLOW, duration=reach + 0.06, strength=1.0, cover=True, solid=True, lit=0.7,
                    alpha=[(0.0, 0.0), (0.012, 1.0), (reach, 1.0), (reach + 0.06, 0.0)],
                    move=[*((reach * k / (2.0 * parts), p) for k, p in enumerate(path)), (reach + 0.06, path[-1])])
    model.layer("Drops", make_drops(12, 2.0, 14.0, 6.0, 3, low=-1.0, high=1.0), DROPS, duration=reach + 0.02, strength=1.1, tint=TOXIC, cover=True, lit=0.5,
                alpha=[(0.0, 0.0), (0.02, 1.0), (reach - 0.01, 1.0), (reach + 0.02, 0.0)],
                move=[*((reach * k / 4.0, (0.0, 25.0 * k, 13.0 * k * (4 - k) / 4.0)) for k in range(5)), (reach + 0.02, (0.0, 100.0, 0.0))])
    # What the strands shed on the way falls straight down.
    shed = []
    for i in range(16):
        at, r = (thick + thin)[i % 7][3 + (i * 11) % (parts * steps - 6)]
        half = 1.6 + 1.5 * ((i * 5) % 7) / 6.0
        for across in ((half * 0.55, 0.0, 0.0), (0.0, half * 0.55, 0.0)):
            shed.append(make_card((at[0], at[1], at[2] - r), across, (0.0, 0.0, half), ((i % 4) / 4 + 0.01, 0.02, (i % 4) / 4 + 0.24, 0.48)))
    model.layer("Shed", merged(shed), DROPS, duration=end, strength=0.9, tint=(0.70, 0.80, 0.16), cover=True, lit=0.6,
                alpha=[(0.0, 0.0), (reach, 0.0), (reach + 0.04, 0.95), (end - 0.12, 0.8), (end, 0.0)],
                move=[(0.0, (0.0, 0.0, 0.0)), (reach, (0.0, 0.0, 0.0)), (reach + 0.16, (0.0, 0.0, -5.0)), (reach + 0.32, (0.0, 0.0, -19.0)), (end, (0.0, 0.0, -42.0))])
    return build_after(model, "kPlagueStreamSec")


def build_plague_splash() -> bytes:
    """Where the poison goes in: it spatters off the body, hangs around it and runs down. Origin in the chest."""
    model = EffectModel("PlagueSplash", loop=False)
    end, hit = AFTER_SEC["kPlagueSplashSec"], 0.18
    model.layer("Drops", make_drops(18, 9.0, 34.0, 7.0, 5, low=-0.6), DROPS, duration=0.85, strength=1.4, tint=TOXIC, soft=2.0, cover=True, lit=0.4,
                alpha=[(0.0, 0.0), (hit - 0.01, 0.0), (hit + 0.01, 1.0), (0.55, 0.9), (0.85, 0.0)], scale=[(0.0, 0.25), (hit, 0.25), (hit + 0.12, 0.9), (0.85, 1.2)],
                move=[(0.0, (0.0, 0.0, 0.0)), (hit, (0.0, 0.0, 0.0)), (hit + 0.12, (0.0, 0.0, 4.0)), (0.85, (0.0, 0.0, -48.0))])
    model.layer("Light", make_glow_ball(66.0, 66.0, 0.0), GLOW, duration=0.5, strength=0.7, tint=TOXIC, soft=8.0, haze=True,
                alpha=[(0.0, 0.0), (hit - 0.02, 0.0), (hit + 0.03, 1.0), (0.34, 0.3), (0.5, 0.0)])
    model.layer("Cloud", make_puffs(9, 22.0, 52.0, 12), SMOKE, duration=end - 0.2, strength=1.5, tint=MURK, soft=8.0, cover=True, lit=0.8, haze=True,
                alpha=[(0.0, 0.0), (hit - 0.01, 0.0), (hit + 0.10, 0.62), (0.6, 0.42), (end - 0.2, 0.0)], scale=[(0.0, 0.4), (hit, 0.4), (hit + 0.12, 0.9), (end - 0.2, 1.3)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.5, (0.0, 0.0, 0.0)), (end - 0.2, (0.0, 0.0, -12.0))])
    for part, (first, top) in enumerate(((0.26, 4.0), (0.42, 16.0))):
        runs = []
        for i in range(5):
            a = (i + 0.5 * part) / 5.0 * math.tau + 0.3
            out, half = (math.cos(a), math.sin(a)), 6.0 + 2.0 * ((i * 3 + part) % 4)
            runs.append(make_card((out[0] * 15.0, out[1] * 15.0, top - 6.0 * ((i * 7 + part) % 3)), (0.0, 0.0, -half), (-out[1] * 3.6, out[0] * 3.6, 0.0),
                                  (0.05, 0.5 * (i % 2) + 0.02, 0.95, 0.5 * (i % 2) + 0.48), 90, 255))
        model.layer(f"Runs{part}", merged(runs), LIQUID, duration=end, strength=1.15, tint=(0.47, 0.51, 0.09), cover=True, lit=0.65, soft=2.0,
                    alpha=[(0.0, 0.0), (first - 0.04, 0.0), (first + 0.06, 0.95), (0.90, 0.7), (end, 0.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (first, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -42.0))])
    return build_after(model, "kPlagueSplashSec")


# ---------------------------------------------------------------------------
# Persistent buffs, meta triggers and Cyclone
# ---------------------------------------------------------------------------
# These play on the player, whose own camera stands in the middle of them in first person. Bright layers stay below the
# eyes or pass them quickly, and whatever repeats is made of small separate pieces.
STEEL = (0.80, 0.86, 0.95)
MANA = (0.30, 0.50, 1.0)
VERDANT = (0.42, 1.0, 0.38)
BLIGHT = (0.66, 0.86, 0.18)
GILT = (1.0, 0.84, 0.50)
AURA_TINTS = {"silver": (STEEL,), "blue": (MANA,), "cold": (FROST,), "fire": (EMBER,), "lightning": (VOLT,), "green": (VERDANT,),
              "plague": (BLIGHT,), "gold": (GILT,), "elemental": (EMBER, FROST, VOLT), "blood": ((1.0, 0.10, 0.08),)}
# How long each one-shot lasts. core/BuffShow.h must say the same (--check compares them).
SHOW_SEC = {"kAuraOnSec": 1.3, "kMetaFlashSec": 0.45, "kIronNovaSec": 2.4, "kArcticBurstSec": 1.0, "kRenewalSec": 1.5,
            "kBannerPlantSec": 1.4, "kMarkBurstSec": 0.8, "kOfferingRaiseSec": 1.2, "kOfferingBreakSec": 1.3, "kTailwindSec": 1.2,
            "kFragmentShotSec": 0.7, "kFragmentShatterSec": 0.9,
            "kEviscerateSec": 0.6, "kEngageRiposteSec": 1.1, "kSandBurstSec": 1.3, "kShockAweSec": 0.9, "kRendDashSec": 1.1,
            "kHeraldBloodSec": 1.6, "kSmokeScreenSec": 1.9, "kEclipseOnSec": 2.0, "kDaggerDashSec": 0.7, "kLeapLaunchSec": 0.9,
            "kLeapLandSec": 2.4, "kIntimidateSec": 1.2, "kBarrageReadySec": 0.6, "kGasBurstSec": 1.5, "kSnipeReadySec": 0.6,
            "kSnipeBurstSec": 0.9, "kIceMarkBurstSec": 1.0, "kFrostPulseSec": 0.85, "kArrowStreakSec": 0.35, "kBoltStreakSec": 0.4, "kBoltLaunchSec": 0.55, "kOilSplashSec": 0.9, "kIcePuffSec": 0.9, "kFrostCrustSec": 1.5, "kIceRubbleSec": 2.0, "kDartPuffSec": 0.7, "kWallBreakSec": 1.9, "kFrostBombBurstSec": 2.6, "kCurseHitSec": 0.9,
            "kWindDanceSec": 1.0, "kGhostDanceSec": 1.4, "kFrostBurstSec": 1.6, "kArcHitSec": 1.3, "kCometBurstSec": 2.8, "kRendBladesSec": 1.3,
            "kRendCrackSec": 1.5, "kEarthBurstSec": 1.7, "kShockRingSec": 0.8, "kFireCrySec": 1.3, "kFireStreakSec": 0.45, "kBreakerHitSec": 0.9, "kArmourShatterSec": 1.1,
            "kEvisOpenSec": 0.6, "kEvisMarkSec": 1.0, "kEvisGlintSec": 0.24, "kEvisFinishSec": 1.2, "kEvisGoreSec": 0.7, "kEvisBloomSec": 1.4, "kEvisPoolSec": 5.0, "kEvisDashSec": 0.2, "kEvisGhostSec": 0.36, "kEvisBurstSec": 0.8, "kEvisDustSec": 1.1, "kEvisStepSec": 0.9,
            "kKnifeHitSec": 0.45, "kKnifeThrowSec": 0.3, "kShadowBurstSec": 0.9, "kShadeRiseSec": 0.9, "kShadeDashSec": 0.5, "kWeaponCutSec": 0.3, "kSpendSec": 0.7, "kGloryReadySec": 1.5, "kShadowSlashSec": 0.75, "kEchoSlashSec": 0.9, "kAvatarRiseSec": 1.5, "kWhisperLinkSec": 0.5, "kMirageShotSec": 0.7, "kFrostNockSec": 0.8, "kWolfRiseSec": 1.0,
            "kHitMarkSec": 0.6, "kFireballBurstSec": 1.0, "kFireballHandSec": 1.1, "kFireballFeetSec": 1.0, "kFireboltHitSec": 0.8, "kFireballFizzleSec": 0.9, "kCometSurgeSec": 1.1, "kCometHandSec": 0.8}
# How far above the chest the spent mark starts its fall. The runtime scales the model so that this is where the mark hung (core/BuffShow.h).
MARK_FALL = 84.0


def build_show(model: EffectModel, field: str) -> bytes:
    """The finished model, if its longest layer ends when SHOW_SEC says."""
    if model.length != SHOW_SEC[field]:
        raise ValueError(f"{model.name} lasts {model.length} s, but {field} is {SHOW_SEC[field]}")
    return model.build()


WHITE_LIGHT = (1.0, 1.0, 1.0)


def paled(tint: Sequence[float], amount: float) -> tuple[float, ...]:
    return tuple(c + (1.0 - c) * amount for c in tint)


def raised(mesh: Mesh, height: float) -> Mesh:
    return [((x, y, z + height), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1]


def make_glow_at(at: tuple[float, float, float], size: float) -> Mesh:
    """A round light away from the origin."""
    return [(tuple(p[j] + at[j] for j in range(3)), uv, c) for p, uv, c in make_glow_ball(size, size, 0.0)[0]], make_glow_ball(size, size, 0.0)[1]


def make_sweep(profile: Sequence[tuple[float, float]], start: float, turns: float, *, alpha: int = 255, climb: float = 0.0, narrow: float = 0.0,
               head: float = 0.06, power: float = 1.4, steps: int = 40, grain: tuple[float, float, float, float] | None = None) -> Mesh:
    """A ribbon round the z axis. profile gives (radius, height) across it, start and turns are turns from +X.

    It is brightest just behind its start and fades towards its end. climb raises the end, narrow draws it to the ribbon's middle.
    Plain, it is a soft glow. grain = (u0, u1, v0, tiles) lays a texture whose grain runs along V into it, clear at both edges.
    """
    verts, tris = [], []
    n = len(profile)
    middle = tuple(sum(p[j] for p in profile) / n for j in (0, 1))
    for i in range(steps + 1):
        k = i / steps
        a = (start + turns * k) * math.tau
        fade = min(1.0, k / head) * (1.0 - k) ** power if head else (1.0 - k) ** power
        for j, point in enumerate(profile):
            r, z = (p + (m - p) * narrow * k for p, m in zip(point, middle))
            across = j / (n - 1)
            uv = (0.5, across) if grain is None else (grain[0] + (grain[1] - grain[0]) * across, grain[2] + grain[3] * k)
            edge = 1.0 if grain is None else 0.0 if j in (0, n - 1) else 1.0
            verts.append(((math.cos(a) * r, math.sin(a) * r, z + climb * k), uv, (255, 255, 255, round(alpha * fade * edge))))
    for i in range(steps):
        for j in range(n - 1):
            p = i * n + j
            tris += [(p, p + 1, p + n + 1), (p, p + n + 1, p + n)]
    return verts, tris


def make_gusts(count: int, radius: float, z: float, width: float, seed: int, *, turns: tuple[float, float] = (0.28, 0.50), rise: float = 5.0,
               thin: float = 1.0, play: float = 0.12, flare: float = 0.0, tints: Sequence[Sequence[float]] = ()) -> tuple[Mesh, Mesh]:
    """A ring made of separate gusts that chase each other: their bright front lines, and the streaked air behind them.

    A whole ring reads as a hoop. These differ in length, distance, height and strength and fade out along their tails.
    play is how far inwards some of them run, flare how far their upper edge leans out. With tints they take turns in those colours.
    """
    lines, air = [], []
    for i, (_, r, extra) in enumerate(scatter(count, seed)):
        mix = ((i * 47 + seed * 13) % 100) / 100.0
        begin, back = (i + 0.55 * extra) / count, -(turns[0] + (turns[1] - turns[0]) * mix)
        at, high, level = radius * (1.0 - play + play * r), z + rise * (extra - 0.5) * 2.0, round(255 * (0.55 + 0.45 * extra))
        w = 0.055 * width * thin * (0.7 + 0.6 * mix)
        first = len(lines), len(air)
        for profile in (((at - w, high), (at, high), (at + w, high)), ((at, high - w), (at, high), (at, high + w))):
            lines.append(make_sweep(profile, begin, back, alpha=level, climb=-rise * 0.8, narrow=0.5, head=0.16, power=1.3, steps=20))
        lane = (i * 0.29 + seed * 0.17) % 1.0
        for profile in (((at - width, high + 1.0), (at - width * 0.45, high), (at - width * 0.12, high), (at + width * 0.08, high)),
                        ((at - 1.0 - flare, high - width * 0.42), (at - 0.3 * flare, high - width * 0.12), (at + 0.3 * flare, high + width * 0.12),
                         (at - 1.0 + flare, high + width * 0.42))):
            air.append(make_sweep(profile, begin, back * 1.15, alpha=level, climb=-rise * 0.8, head=0.14, power=1.1, steps=20,
                                  grain=(lane, lane + 0.30, lane, 1.3)))
        if tints:
            for meshes, start in zip((lines, air), first):
                meshes[start:] = [tinted(mesh, *tints[i % len(tints)]) for mesh in meshes[start:]]
    return merged(lines), merged(air)


def add_gusts(model: EffectModel, label: str, gusts: tuple[Mesh, Mesh], *, tint: Sequence[float], strength: float, soft: float = 8.0, line: float = 0.5, **timing) -> None:
    """line is how bright the front lines are against the air: strong ones cut, weak ones only guide the eye."""
    lines, air = gusts
    model.layer(f"{label}Line", lines, GLOW, strength=strength * line, tint=paled(tint, 0.25), soft=soft, **timing)
    model.layer(f"{label}Air", air, SWIRL, strength=strength * 1.6, tint=paled(tint, 0.08), soft=soft, **timing)


def place_shards(count: int, r_min: float, r_max: float, low: float, high: float, seed: int) -> list[tuple[float, tuple[float, float, float]]]:
    """Angle and middle of each splinter. Even spacing with some play: scattered pieces bunch up and leave the other side bare."""
    placed = []
    for i, (_, r, extra) in enumerate(scatter(count, seed)):
        a, d = (i + 0.7 * extra) / count * math.tau, r_min + (r_max - r_min) * r
        placed.append((a, (math.cos(a) * d, math.sin(a) * d, low + (high - low) * ((i * 0.618 + seed * 0.21) % 1.0))))
    return placed


def make_splinter(center: Sequence[float], axis: tuple[float, float, float], face_to: Sequence[float], size: float, width: float, thick: float, mix: float, *,
                  bright: tuple[int, int, int], dark: tuple[int, int, int]) -> Mesh:
    """A closed four-sided splinter along axis with a point at both ends. face_to is where its broad side looks, mix how crooked it is."""
    verts, tris = [], []
    side = normalize3(cross3(axis, tuple(face_to)))
    out = cross3(side, axis)

    def at(u: float, s: float, o: float) -> tuple[float, float, float]:
        return tuple(center[j] + axis[j] * u * size + side[j] * s * width + out[j] * o * thick for j in range(3))

    top, bottom = at(0.62, 0.12 - 0.3 * mix, 0.0), at(-0.38, 0.2 * mix, 0.0)
    waist = [at(0.10, 1.0, 0.0), at(0.04, 0.0, 1.0), at(-0.06, -0.8, 0.0), at(0.0, 0.0, -1.0)]
    for k in range(4):
        for tip in (top, bottom):
            face = (waist[k], waist[(k + 1) % 4], tip)
            n = normalize3(cross3(tuple(face[1][j] - face[0][j] for j in range(3)), tuple(face[2][j] - face[0][j] for j in range(3))))
            if sum(n[j] * (sum(p[j] for p in face) / 3.0 - center[j]) for j in range(3)) < 0.0:
                n = tuple(-c for c in n)
            lit = 0.36 + 0.30 * n[2] + 0.30 * n[0] - 0.22 * n[1] + 0.16 * (k % 2)
            b = len(verts)
            # Each corner has its own shade: a face of one colour looks like paper.
            for p, gleam in zip(face, (0.24 if k % 2 else -0.20, -0.20 if k % 2 else 0.24, 0.10 if tip is top else -0.16)):
                shade = min(1.0, max(0.0, lit + gleam))
                verts.append((p, FLAT, (*(round(lo + (hi - lo) * shade) for lo, hi in zip(dark, bright)), 255)))
            tris.append((b, b + 1, b + 2))
    return verts, tris


def make_shards(count: int, r_min: float, r_max: float, low: float, high: float, length: tuple[float, float], width: float, seed: int, *,
                bright: tuple[int, int, int], dark: tuple[int, int, int], flat: float = 0.35, outward: float = 0.35) -> Mesh:
    """Closed splinters standing around the axis between two heights. outward tips them away from it, flat is thickness to width."""
    meshes = []
    for i, ((_, _, extra), (a, center)) in enumerate(zip(scatter(count, seed), place_shards(count, r_min, r_max, low, high, seed))):
        mix = ((i * 37 + seed * 11) % 100) / 100.0
        lean = outward * (0.4 + 1.2 * extra)
        axis = normalize3((math.cos(a) * lean - math.sin(a) * (mix - 0.5) * 0.7, math.sin(a) * lean + math.cos(a) * (mix - 0.5) * 0.7, 1.0))
        meshes.append(make_splinter(center, axis, (math.cos(a), math.sin(a), 0.0), length[0] + (length[1] - length[0]) * mix, width * (0.7 + 0.6 * extra), width * flat, mix,
                                    bright=bright, dark=dark))
    return merged(meshes)


def make_plates(count: int, r_min: float, r_max: float, low: float, high: float, length: tuple[float, float], width: float, seed: int, *,
                outward: float = 0.35, dark: tuple[int, int, int] = (17, 19, 23), bright: tuple[int, int, int] = (226, 233, 244)) -> Mesh:
    """Torn pieces of steel plate around the axis: dark wedges, broken off square at one end, with one ground edge that catches the light."""
    verts, tris = [], []
    for i, ((_, _, extra), (a, center)) in enumerate(zip(scatter(count, seed), place_shards(count, r_min, r_max, low, high, seed))):
        mix = ((i * 37 + seed * 11) % 100) / 100.0
        size = length[0] + (length[1] - length[0]) * mix
        lean = outward * (0.4 + 1.2 * extra)
        axis = normalize3((math.cos(a) * lean - math.sin(a) * (mix - 0.5) * 1.3, math.sin(a) * lean + math.cos(a) * (mix - 0.5) * 1.3, 1.0 if i % 3 else -1.0))
        side = normalize3(cross3(axis, (math.cos(a), math.sin(a), 0.0)))
        out = cross3(side, axis)
        w = width * (0.75 + 0.6 * extra)

        def ring(u: float, wide: float, slant: float) -> list[tuple[float, float, float]]:
            # The ground edge is the short side between the first two corners.
            return [tuple(center[j] + axis[j] * (u + slant * s) * size + side[j] * s * w * wide + out[j] * o * w * wide for j in range(3))
                    for s, o in ((1.0, 0.02), (0.50, 0.27), (-0.90, 0.19), (-0.80, -0.22), (0.66, -0.20))]

        rows = [ring(-0.55, 0.08, 0.0), ring(-0.05 - 0.2 * mix, 1.0, 0.12), ring(0.45, 0.42 + 0.3 * extra, 0.26 * (1.0 if i % 2 else -1.0) * (0.5 + mix))]
        faces = [((*pair[0], *pair[1]), k) for low_row, high_row in zip(rows, rows[1:]) for k in range(5)
                 for pair in (((low_row[k], low_row[(k + 1) % 5]), (high_row[(k + 1) % 5], high_row[k])),)]
        for corners, k in faces:
            n = normalize3(cross3(tuple(corners[1][j] - corners[0][j] for j in range(3)), tuple(corners[3][j] - corners[0][j] for j in range(3))))
            if sum(n[j] * (sum(p[j] for p in corners) / 4.0 - center[j]) for j in range(3)) < 0.0:
                n = tuple(-c for c in n)
            lit = 0.78 + 0.22 * n[2] if k == 0 else 0.16 + 0.15 * n[2] + 0.12 * n[0] - 0.08 * n[1] + 0.05 * (k % 2)
            b = len(verts)
            for p, gleam in zip(corners, (-0.07, 0.03, 0.12, 0.0)):
                shade = min(1.0, max(0.0, lit + gleam))
                verts.append((p, FLAT, (*(round(lo + (hi - lo) * shade) for lo, hi in zip(dark, bright)), 255)))
            tris += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
        b = len(verts)  # the break: rough and paler than the rolled faces
        verts += [(p, FLAT, (*(round(lo + (hi - lo) * shade) for lo, hi in zip(dark, bright)), 255)) for p, shade in zip(rows[2], (0.62, 0.50, 0.30, 0.22, 0.36))]
        tris += [(b, b + k, b + k + 1) for k in range(1, 4)]
    return verts, tris


def build_aura_on(kind: str) -> bytes:
    """A persistent buff is switched on: a flash in the chest, a wave of air that leaves the body, streams that wind up around it, motes that follow.

    Fits a standing body, origin at the feet. The colour says what was switched on, the shape is the same for all.
    """
    model = EffectModel("AuraOn", loop=False)
    tints, end = AURA_TINTS[kind], SHOW_SEC["kAuraOnSec"]
    # The gusts take turns in the colours, so three elements stay three colours instead of adding up to white.
    core = tuple(sum(t[j] for t in tints) / len(tints) for j in range(3))
    model.layer("Flare", raised(merged([tinted(make_star(9, 54.0, 9.0, 5 + 4 * i), *paled(t, 0.30)) for i, t in enumerate(tints)] + [tinted(make_glow_ball(108.0, 108.0, 0.0), *paled(core, 0.30))]), 76.0),
                GLOW, duration=0.34, strength=1.3, soft=6.0, alpha=[(0.0, 0.0), (0.03, 1.0), (0.10, 0.8), (0.34, 0.0)], scale=[(0.0, 0.8), (0.34, 1.0)])
    model.layer("Glow", make_glow_ball(210.0, 230.0, 66.0), GLOW, duration=0.80, strength=0.62, tint=core, soft=24.0,
                alpha=[(0.0, 0.0), (0.05, 1.0), (0.25, 0.60), (0.80, 0.0)])
    for part, (height, seed) in enumerate(((58.0, 3), (20.0, 8))):
        begin, last = 0.05 + 0.06 * part, 0.58 + 0.08 * part
        add_gusts(model, f"Wave{part}", make_gusts(5 if len(tints) == 1 else 6, 100.0, height, 34.0, seed, flare=5.0, tints=tints), tint=WHITE_LIGHT, strength=1.1 - 0.3 * part, duration=last,
                  alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.04, 1.0), (begin + 0.18, 0.7), (last, 0.0)], spin=(0.0, 0.0, 0.30),
                  scale=[(0.0, 0.18), (begin, 0.18), (begin + 0.10, 0.62), (begin + 0.22, 0.88), (last, 1.08)])
    for part in range(3):
        begin, last = 0.10 + 0.08 * part, 0.80 + 0.10 * part
        # Leaning ribbons of different widths and lengths: upright ones line up into a glass cylinder.
        streams = make_gusts(3, (55.0, 46.0, 61.0)[part], 14.0 + 9.0 * part, (22.0, 30.0, 18.0)[part], 4 + 5 * part, turns=(0.26, 0.46), rise=13.0, thin=0.8,
                             play=0.30, flare=(8.0, 4.0, 6.0)[part], tints=tints)
        add_gusts(model, f"Stream{part}", streams, tint=WHITE_LIGHT, strength=1.1, soft=5.0, duration=last,
                  alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.08, 1.0), (last - 0.30, 0.80), (last, 0.0)], spin=(0.0, 0.0, 1.15 - 0.15 * part),
                  scale=[(0.0, 1.15), (begin, 1.15), (last, 0.84)], move=[(0.0, (0.0, 0.0, 0.0)), (begin, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 92.0 + 34.0 * part))])
    for part in range(2 if len(tints) == 1 else 3):
        cards = make_orbiting_sparks(count=13, r_min=22.0, r_max=56.0, size=6.0, color=WHITE, seed=5 + part * 7)
        flat = [((x, y, z * 0.5 + 34.0), uv, c) for (x, y, z), uv, c in cards[0]]
        begin = 0.14 + 0.12 * part
        model.layer(f"Motes{part}", (flat, cards[1]), SPARKS, duration=end, strength=2.6, tint=paled(tints[part % len(tints)], 0.15),
                    alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.10, 1.0), (0.80, 0.7), (end, 0.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (begin, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 62.0))])
    return build_show(model, "kAuraOnSec")


def build_meta_flash() -> bytes:
    """A meta gem casts what it holds: a blue star and one thin gust, gone before the spell lands. Origin in the chest, reach about 80."""
    model = EffectModel("MetaFlash", loop=False)
    end = SHOW_SEC["kMetaFlashSec"]
    for part, (count, length, width, seed) in enumerate(((11, 54.0, 9.0, 3), (8, 68.0, 5.5, 12))):
        model.layer(f"Star{part}", make_star(count, length, width, seed), GLOW, duration=0.26, strength=1.8, tint=(0.34, 0.54, 1.0), soft=4.0,
                    alpha=[(0.0, 0.0), (0.02 + 0.02 * part, 1.0), (0.10, 0.8), (0.26, 0.0)], scale=[(0.0, 0.45), (0.07, 1.0), (0.26, 1.12)],
                    spin=(0.0, 0.0, 0.05 - 0.1 * part))
    model.layer("Core", make_glow_ball(110.0, 110.0, 0.0), GLOW, duration=0.26, strength=1.1, tint=(0.44, 0.62, 1.0), soft=8.0,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.09, 0.7), (0.26, 0.0)])
    add_gusts(model, "Ring", make_gusts(4, 86.0, 0.0, 22.0, 6, turns=(0.22, 0.42), rise=5.0), tint=(0.28, 0.50, 1.0), strength=1.7, soft=5.0, line=0.8, duration=end,
              alpha=[(0.0, 0.0), (0.03, 0.9), (0.16, 0.8), (end, 0.0)], scale=[(0.0, 0.22), (0.10, 0.66), (0.24, 0.90), (end, 1.0)], spin=(0.0, 0.0, 0.35))
    return build_show(model, "kMetaFlashSec")


ICE_FACES = {"bright": (226, 246, 255), "dark": (72, 122, 170)}


def build_iron_shards() -> bytes:
    """Stored damage: broken steel that circles the hips. The runtime turns up to three of these against each other."""
    model = EffectModel("IronShards", loop=True)
    for part, (seed, low, high, r, turn) in enumerate(((3, 34.0, 62.0, 45.0, 3.4), (8, 50.0, 84.0, 52.0, 4.6))):
        plates = 7, r - 4.0, r + 6.0, low, high, (8.0, 17.0), 3.1, seed
        shards = make_plates(*plates, outward=0.5)
        model.body(f"Shards{part}", shards, STEEL_MATTER, duration=turn, alpha=[(0.0, 1.0), (turn, 1.0)],
                    spin=(0.0, 0.0, 1.0 if part == 0 else -1.0))
        glint = [((x * 1.02, y * 1.02, z), uv, c) for (x, y, z), uv, c in make_plates(*plates, outward=0.5, bright=(255, 255, 255), dark=(0, 0, 0))[0]]
        model.layer(f"Glint{part}", (glint, shards[1]), GLOW, duration=turn, strength=0.55, tint=STEEL,
                    alpha=[(0.0, 0.10), (turn * 0.2, 0.55), (turn * 0.32, 0.08), (turn * 0.6, 0.4), (turn * 0.75, 0.05), (turn, 0.10)],
                    spin=(0.0, 0.0, 1.0 if part == 0 else -1.0))
    return model.build()


def build_iron_nova() -> bytes:
    """The stored damage bursts out: a hard flash, a steel ring, splinters that fly to the edge and drop, and the dust they raise. Radius 100."""
    model = EffectModel("IronNova", loop=False)
    end = SHOW_SEC["kIronNovaSec"]
    model.layer("Core", raised(merged([make_star(18, 34.0, 5.0, 9), make_glow_ball(40.0, 34.0, 0.0)]), 24.0), GLOW, duration=0.22, strength=1.5,
                tint=(0.94, 0.96, 1.0), soft=8.0, alpha=[(0.0, 0.0), (0.02, 1.0), (0.09, 0.75), (0.22, 0.0)], scale=[(0.0, 0.5), (0.06, 1.0), (0.22, 1.3)])
    for part, (height, start, last, level, seed) in enumerate(((17.0, 0.02, 0.42, 1.0, 5), (7.0, 0.07, 0.54, 0.7, 14))):
        add_gusts(model, f"Wave{part}", make_gusts(9, 98.0, height, 30.0, seed, turns=(0.13, 0.24), rise=4.0, thin=1.4), tint=STEEL, strength=1.6 * level, soft=6.0, line=0.95,
                  duration=last, alpha=[(0.0, 0.0), (start, 0.0), (start + 0.02, 1.0), (start + 0.18, 0.75), (last, 0.0)],
                  scale=[(0.0, 0.10), (start, 0.10), (start + 0.08, 0.60), (start + 0.18, 0.90), (last, 1.04)], spin=(0.0, 0.0, 0.10 if part else -0.08))
    model.layer("Wind", make_spray(8.0, 100.0, 0.22, 5, 4), SWIRL, duration=0.42, strength=1.7, tint=(0.72, 0.78, 0.88), soft=8.0,
                alpha=[(0.0, 0.0), (0.03, 0.9), (0.18, 0.6), (0.42, 0.0)], scale=[(0.0, 0.15), (0.12, 0.78), (0.42, 1.08)], scroll=(SHADER_VAR_V_OFFSET, -0.5))
    # The plates that circled the hips go out: they start where they hung and pass over the wave before they drop.
    for part, (count, reach, top, land, seed) in enumerate(((13, 92.0, 25.0, 0.40, 4), (12, 74.0, 30.0, 0.50, 11), (9, 54.0, 35.0, 0.58, 23))):
        shards = make_plates(count, reach * 0.72, reach, 1.0, 5.0, (5.0, 10.0), 1.8, seed, outward=1.9)
        model.body(f"Shards{part}", shards, STEEL_MATTER, duration=1.7,
                    alpha=[(0.0, 1.0), (1.35, 1.0), (1.7, 0.0)], scale=[(0.0, 22.0 / reach), (land * 0.35, 0.70), (land, 1.0), (1.7, 1.0)],
                    move=[(0.0, (0.0, 0.0, 26.0)), (land * 0.35, (0.0, 0.0, top)), (land * 0.7, (0.0, 0.0, top * 0.62)), (land, (0.0, 0.0, 0.0)),
                          (land + 0.07, (0.0, 0.0, 2.5)), (land + 0.14, (0.0, 0.0, 0.0)), (1.7, (0.0, 0.0, -1.5))])
    sparks = make_spark_debris_cloud(22, 60.0, 98.0, 4.0, 30.0, 5.0, 1.6, WHITE, WHITE, 6)
    model.layer("Sparks", sparks, SPARKS, duration=0.55, strength=2.0, tint=(1.0, 0.86, 0.66),
                alpha=[(0.0, 0.0), (0.03, 1.0), (0.2, 0.7), (0.55, 0.0)], scale=[(0.0, 0.12), (0.14, 0.78), (0.55, 1.06)],
                move=[(0.0, (0.0, 0.0, 4.0)), (0.55, (0.0, 0.0, -9.0))])
    model.layer("Dust", lifted(make_puffs(22, 88.0, 50.0, 8, squash=0.5, tip=0.35, flat=6), 10.0), SMOKE, duration=end, strength=1.6, tint=(0.46, 0.45, 0.45),
                soft=12.0, cover=True, lit=0.9, haze=True, alpha=[(0.0, 0.0), (0.05, 0.0), (0.14, 0.85), (0.7, 0.50), (end, 0.0)],
                scale=[(0.0, 0.25), (0.06, 0.40), (0.24, 0.90), (end, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 9.0))])
    return build_show(model, "kIronNovaSec")


def build_arctic_shards() -> bytes:
    """Stages of Arctic Armour: thin flat plates of ice and falling frost round the body. The runtime turns up to three of these against each other."""
    model = EffectModel("ArcticShards", loop=True)
    for part, (seed, low, high, r, turn) in enumerate(((5, 30.0, 66.0, 46.0, 5.2), (13, 52.0, 88.0, 53.0, 7.0))):
        spots = [(at, (math.cos(a) + 0.35 * math.sin(3.0 * a), math.sin(a) + 0.35 * math.cos(2.0 * a), 0.30 * math.sin(5.0 * a)), 6.2 + 3.6 * ((i * 0.618) % 1.0)) for i, (a, at) in enumerate(place_shards(5, r - 4.0, r + 5.0, low, high, seed))]
        shards = make_flakes_of_ice(spots, 1.7, seed)
        model.body(f"Shards{part}", shards, ICE_MATTER, duration=turn, alpha=[(0.0, 1.0), (turn, 1.0)],
                    spin=(0.0, 0.0, -1.0 if part else 1.0))
        halo = merged([make_glow_at(p, 22.0) for _, p in place_shards(4, r - 4.0, r + 5.0, low, high, seed)])
        model.layer(f"Halo{part}", halo, GLOW, duration=turn, strength=0.32, tint=FROST, soft=6.0, alpha=pulse(turn, 0.6, 1.0),
                    spin=(0.0, 0.0, -1.0 if part else 1.0))
    for part in range(2):
        length = 1.9 + 0.7 * part
        flecks = make_flecks(9, 30.0, 58.0, 0.0, 40.0, 3.2, 4 + 9 * part)
        model.layer(f"Frost{part}", flecks, SPARKS, duration=length, strength=1.7, tint=(0.72, 0.90, 1.0),
                    alpha=[(0.0, 0.0), (length * 0.25, 0.9), (length * 0.7, 0.7), (length, 0.0)],
                    spin=(0.0, 0.0, 0.25), move=[(0.0, (0.0, 0.0, 58.0)), (length, (0.0, 0.0, 14.0))])
    return model.build()


def make_tail(length: float, width: float, plane: int) -> Mesh:
    """A soft streak that ends in the origin and thins out along -Y. The two planes cross."""
    verts, tris = [], []
    for i, (back, wide, level) in enumerate(((0.0, 0.5, 0.0), (0.10, 1.0, 1.0), (0.45, 0.7, 0.55), (1.0, 0.1, 0.0))):
        for s, u in ((-1.0, 0.0), (1.0, 1.0)):
            off = s * width * wide * 0.5
            verts.append((((off, -length * back, 0.0) if plane == 0 else (0.0, -length * back, off)), (u, 0.5), (255, 255, 255, round(255 * level))))
        if i:
            b = 2 * i - 2
            tris += [(b, b + 1, b + 3), (b, b + 3, b + 2)]
    return verts, tris


def aimed(mesh: Mesh, way: Sequence[float]) -> Mesh:
    """The mesh with its +Y turned to way."""
    f = normalize3(tuple(way))
    side = normalize3(cross3(f, (0.0, 0.0, 1.0)))
    up = cross3(side, f)
    return [(tuple(side[j] * x + f[j] * y + up[j] * z for j in range(3)), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1]


def build_arctic_burst() -> bytes:
    """The ice answers a blow: splinters leave both sides of the body, meet in the attacker and shatter there.

    Origin in the chest, +Y is the attacker, who stands about 105 away. Seen from behind, the body hides the middle, so the ice starts beside it.
    """
    model = EffectModel("ArcticBurst", loop=False)
    end, reach = SHOW_SEC["kArcticBurstSec"], 105.0
    for part, (x, z, delay, size) in enumerate(((44.0, 4.0, 0.0, 1.0), (-44.0, -4.0, 0.015, 0.94), (56.0, -18.0, 0.035, 0.80), (-54.0, 16.0, 0.045, 0.84), (38.0, 26.0, 0.06, 0.74))):
        goal = (x * 0.14, reach, z * 0.35)
        begin, hit = (x, -14.0, z), delay + 0.135
        way = tuple(g - b for g, b in zip(goal, begin))
        move = [(0.0, begin), (delay + 0.025, tuple(b + w * 0.05 for b, w in zip(begin, way))), (hit, goal)]
        lance = make_splinter((0.0, -26.0 * size, 0.0), (0.0, 1.0, 0.0), (math.cos(1.3 * part), 0.0, math.sin(1.3 * part)), 42.0 * size, 3.4 * size, 2.3 * size, 0.2 * part, **ICE_FACES)
        model.body(f"Lance{part}", aimed(lance, way), ICE_MATTER, duration=hit + 0.03,
                    alpha=[(0.0, 0.0), (delay + 0.001, 0.0), (delay + 0.012, 1.0), (hit, 1.0), (hit + 0.03, 0.0)], move=move)
        streak = merged([make_tail(104.0 * size, 15.0 * size, axis) for axis in range(2)])
        model.layer(f"Streak{part}", aimed(streak, way), GLOW, duration=hit + 0.10, strength=1.7, tint=(0.40, 0.72, 1.0), soft=4.0,
                    alpha=[(0.0, 0.0), (delay + 0.001, 0.0), (delay + 0.03, 1.0), (hit, 0.9), (hit + 0.10, 0.0)], move=[*move, (hit + 0.10, goal)])
    hit = 0.15
    flash = merged([make_star(11, 40.0, 7.0, 6), make_glow_ball(70.0, 70.0, 0.0)])
    model.layer("Flash", flash, GLOW, duration=hit + 0.20, strength=1.4, tint=(0.56, 0.82, 1.0), soft=6.0, at=(0.0, reach - 14.0, 0.0),
                alpha=[(0.0, 0.0), (hit - 0.02, 0.0), (hit, 1.0), (hit + 0.06, 0.7), (hit + 0.20, 0.0)], scale=[(0.0, 0.4), (hit - 0.02, 0.4), (hit + 0.04, 1.0), (hit + 0.20, 1.15)])
    for part in range(2):
        chips = []
        for i, (a, r, extra) in enumerate(scatter(11, 9 + 8 * part)):
            at = (math.cos(a) * (12.0 + 26.0 * r), math.sin(a) * (10.0 + 18.0 * r), 26.0 * extra - 10.0)
            axis = normalize3((math.cos(a * 3.1 + i), math.sin(a * 2.3 + i), 0.8 * math.cos(i * 1.7)))
            chips.append((at, axis, 3.4 + 3.2 * extra))
        fall, y = 0.80 + 0.12 * part, reach - 14.0
        model.body(f"Pieces{part}", make_flakes_of_ice(chips, 1.2, 5 + part), ICE_MATTER, duration=fall,
                    alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.01, 1.0), (fall - 0.2, 1.0), (fall, 0.0)], scale=[(0.0, 0.25), (hit, 0.25), (hit + 0.16, 0.85), (fall, 1.25)],
                    move=[(0.0, (0.0, y, 0.0)), (hit, (0.0, y, 0.0)), (hit + 0.12, (0.0, y, 12.0 - 5.0 * part)), (hit + 0.34, (0.0, y, -8.0)), (fall, (0.0, y - 4.0, -68.0))])
    puffs = make_puffs(9, 24.0, 40.0, 5, squash=0.9, tip=0.7)
    model.layer("Cloud", puffs, SMOKE, duration=end, strength=0.85, tint=COLD_FOG, soft=14.0, haze=True, at=(0.0, reach - 12.0, 0.0),
                alpha=[(0.0, 0.0), (hit - 0.01, 0.0), (hit + 0.05, 0.55), (0.45, 0.34), (end, 0.0)], scale=[(0.0, 0.35), (hit, 0.35), (hit + 0.10, 0.9), (end, 1.35)])
    sparks = make_spark_debris_cloud(16, 10.0, 48.0, -24.0, 28.0, 6.0, 1.8, WHITE, WHITE, 6)
    model.layer("Sparks", sparks, SPARKS, duration=0.6, strength=2.4, tint=(0.70, 0.90, 1.0), at=(0.0, reach - 14.0, 0.0),
                alpha=[(0.0, 0.0), (hit - 0.01, 0.0), (hit, 1.0), (0.32, 0.7), (0.6, 0.0)], scale=[(0.0, 0.2), (hit, 0.2), (hit + 0.11, 0.85), (0.6, 1.2)])
    return build_show(model, "kArcticBurstSec")


def build_renewal() -> bytes:
    """Time of Need restores life: warm air is drawn in from around the body to the chest, which lights up once, and gold drifts down off it. Origin at the feet.

    Switching a buff on goes out and up. This comes in, so that the two are not mistaken for each other.
    """
    model = EffectModel("Renewal", loop=False)
    end, chest, full = SHOW_SEC["kRenewalSec"], 76.0, 0.46
    for part, (delay, radius, height, level) in enumerate(((0.0, 66.0, 16.0, 1.0), (0.05, 60.0, 62.0, 0.85), (0.10, 54.0, 100.0, 0.7))):
        last = full + 0.02 * part
        gusts = make_gusts(3, radius, 0.0, 26.0, 3 + 6 * part, turns=(0.30, 0.52), rise=8.0, thin=0.9, play=0.25, flare=6.0)
        add_gusts(model, f"Gather{part}", gusts, tint=GILT, strength=1.35 * level, soft=5.0, duration=last,
                  alpha=[(0.0, 0.0), (delay + 0.01, 0.0), (delay + 0.09, 1.0), (last - 0.08, 0.8), (last, 0.0)],
                  scale=[(0.0, 1.0), (delay + 0.06, 0.98), (last - 0.12, 0.52), (last, 0.20)], spin=(0.0, 0.0, 1.1),
                  move=[(0.0, (0.0, 0.0, height)), (delay + 0.06, (0.0, 0.0, height)), (last, (0.0, 0.0, chest))])
    begin = full - 0.04
    model.layer("Heart", make_glow_ball(150.0, 150.0, chest), GLOW, duration=0.95, strength=1.15, tint=(1.0, 0.80, 0.44), soft=14.0,
                alpha=[(0.0, 0.0), (0.12, 0.12), (begin, 0.35), (begin + 0.07, 1.0), (begin + 0.17, 0.75), (0.95, 0.0)])
    model.layer("Warmth", make_glow_ball(150.0, 230.0, 64.0), GLOW, duration=1.25, strength=0.55, tint=GILT, soft=24.0,
                alpha=[(0.0, 0.0), (begin, 0.15), (begin + 0.12, 1.0), (1.25, 0.0)])
    cards = make_orbiting_sparks(count=17, r_min=34.0, r_max=70.0, size=6.5, color=WHITE, seed=9)
    model.layer("MotesIn", (raised(cards, -30.0)[0], cards[1]), SPARKS, duration=full + 0.04, strength=2.6, tint=paled(GILT, 0.1), spin=(0.0, 0.0, 0.45),
                alpha=[(0.0, 0.0), (0.04, 0.9), (full - 0.04, 1.0), (full + 0.04, 0.0)], scale=[(0.0, 1.0), (0.14, 0.86), (full + 0.04, 0.12)],
                move=[(0.0, (0.0, 0.0, chest)), (full + 0.04, (0.0, 0.0, chest))])
    for part in range(2):
        cards = make_orbiting_sparks(count=13, r_min=16.0, r_max=42.0, size=5.5, color=WHITE, seed=15 + part * 6)
        flat = [((x, y, z * 0.7), uv, c) for (x, y, z), uv, c in cards[0]]
        shown = begin + 0.04 + 0.10 * part
        model.layer(f"Motes{part}", (flat, cards[1]), SPARKS, duration=end, strength=2.5, tint=paled(GILT, 0.1),
                    alpha=[(0.0, 0.0), (shown, 0.0), (shown + 0.08, 1.0), (1.05, 0.7), (end, 0.0)], scale=[(0.0, 0.35), (shown, 0.35), (shown + 0.25, 0.9), (end, 1.1)],
                    move=[(0.0, (0.0, 0.0, 44.0)), (shown, (0.0, 0.0, 44.0)), (shown + 0.25, (0.0, 0.0, 52.0)), (end, (0.0, 0.0, 26.0))])
    return build_show(model, "kRenewalSec")


# ---------------------------------------------------------------------------
# Skills on the shout key and the crossbow gem of the 1.0 equipment: War Banner, Sniper's Mark, Soul Offering, Tailwind, Fragmentation Rounds
# ---------------------------------------------------------------------------
# Times, counts and colours follow the PoE2 1.0 effect definitions; the shapes are ours.
# Colours over the pictures below, which are dark: both are drawn at BANNER_STRENGTH.
CLOTH_RED, CLOTH_DARK, CLOTH_GOLD = (100, 25, 31), (47, 14, 24), (204, 192, 139)
BANNER_STRENGTH = 2.4
LINEN = r"textures\clutter\ruins\ruinslinenwrapping01.dds"  # One whole piece of linen near its upper left corner. The banner pictures have holes in their alpha.
WOOD_IRON = r"textures\clutter\furniturewood01.dds"  # Upright grain along the left edge, black iron right of its upper half.
WARM = (1.0, 0.78, 0.50)
# Each banner has the hue of its light in the PoE2 1.0.0 materials: amber for war, pale blue for defiance, blood red for dread.
BANNER_LIGHT = {"War": WARM, "Defiance": (0.60, 0.76, 1.0), "Dread": (1.0, 0.34, 0.24)}
BANNER_CLOTH = {"War": (CLOTH_RED, CLOTH_DARK, CLOTH_GOLD), "Defiance": ((36, 58, 98), (20, 30, 54), (190, 200, 214)), "Dread": ((34, 27, 31), (74, 14, 16), (176, 160, 134))}
HUNT = (0.75, 1.0, 0.50)
SOUL = (0.50, 1.0, 0.68)
PALE_WIND = (0.82, 0.97, 0.98)
Strip = tuple[Sequence[tuple[float, float, float]], tuple[int, int, int], float]


def make_cloth(strips: Sequence[Strip], top: float, bottom: float, seed: float, *, depth: float = 2.6, wave: float = 0.21) -> Mesh:
    """The part of a hanging cloth between two heights, with its folds painted on. Its top edge is at z = 0.

    A strip is (rows, colour, side): rows are (height, left, right) going down, side is how far it lies in front of the cloth; one with a side
    is drawn on both faces. All strips share one set of folds, so an emblem follows the cloth it is sewn to.
    """
    def fold(x: float, z: float) -> float:
        phase = wave * x + 0.012 * z + seed + 0.32 * math.sin(0.086 * z + seed)
        return depth * (math.sin(phase) + 0.21 * math.sin(1.8 * phase + 0.06 * z)) * min(1.0, 0.25 - z / 70.0)
    verts, tris = [], []
    for rows, color, front in strips:
        if rows[0][0] <= bottom or rows[-1][0] >= top:
            continue
        # Sample steep, narrow borders more finely to keep their facets above the red backing.
        step = 1 if front and any(abs(r[1] - q[1]) > 0.65 * (q[0] - r[0]) for q, r in zip(rows, rows[1:])) else 4
        heights = sorted({min(top, rows[0][0]), max(bottom, rows[-1][0]), *(z for z, _, _ in rows if bottom < z < top), *(z for z in range(-240, 1, step) if max(bottom, rows[-1][0]) < z < min(top, rows[0][0]))}, reverse=True)
        columns = max(1, math.ceil(max(right - left for _, left, right in rows) / 2.45))
        for face in ((-1.0, 1.0) if front else (0.0,)):
            b = len(verts)
            for z in heights:
                i = next(k for k in range(1, len(rows)) if rows[k][0] <= z)
                (z0, l0, r0), (z1, l1, r1) = rows[i - 1], rows[i]
                t = (z0 - z) / max(z0 - z1, 1e-6)
                left, right = l0 + (l1 - l0) * t, r0 + (r1 - r0) * t
                for k in range(columns + 1):
                    x = left + (right - left) * k / columns
                    lean = (fold(x + 0.5, z) - fold(x - 0.5, z)) * (1.0 if front == 0.0 else 0.8)
                    light = 0.74 + 0.62 * lean + 0.10 * math.sin(0.9 * x + 0.31 * z)
                    verts.append(((x, fold(x, z) + face * front, z - top - (0.34 if z == bottom and rows[-1][0] < bottom else 0.0)), (0.245 + 0.0058 * x, 0.195 - 0.0051 * z), (*(max(0, min(255, round(c * light))) for c in color), 255)))
            for row in range(len(heights) - 1):
                for k in range(columns):
                    p = b + row * (columns + 1) + k
                    tris += [(p, p + 1, p + columns + 2), (p, p + columns + 2, p + columns + 1)]
    return verts, tris


def hang_cloth(model: EffectModel, label: str, strips: Sequence[Strip], at: tuple[float, float, float], drop: float, bands: int, seed: float, *,
               swing: float, lean: float, duration: float) -> None:
    """A cloth that ripples: each band hangs from the lower edge of the one above it and swings a little later.

    Every band leans that much further away from the pole behind it, which adds up towards the hem, so the ripple does not carry the cloth into the pole.
    """
    size, below = drop / bands, None
    for i in reversed(range(bands)):
        late, reach = 0.62 * i + seed, swing * (0.45 + 0.75 * i / bands)
        keys = [(duration * k / 16.0, (reach * (math.sin(math.tau * k / 16.0 - late) + 0.35 * math.sin(2.0 * math.tau * k / 16.0 - 1.7 * late)) - lean,
                                       (0.015 if i == 0 else 0.045 * reach) * math.sin(math.tau * k / 16.0 - late + 1.3), 0.0)) for k in range(17)]
        below = model.layer(f"{label}{i}", make_cloth(strips, -size * i, -size * (i + 1), seed), LINEN, duration=duration, strength=BANNER_STRENGTH, cover=True, solid=True, lit=0.80,
                            alpha=[(0.0, 1.0), (duration, 1.0)], at=at if i == 0 else (0.0, 0.0, -size), sway=keys, carry=() if below is None else (below,))


def make_beam(start: Sequence[float], end: Sequence[float], rows: Sequence[tuple[float, float, tuple[int, int, int]]], sides: int = 7) -> Mesh:
    """A faceted rod between two points. The heights of the rows run from 0 at the start to 1 at the end."""
    d = tuple(e - s for s, e in zip(start, end))
    length = math.sqrt(sum(c * c for c in d))
    f = normalize3(d)
    side = normalize3(cross3(f, (0.0, 1.0, 0.0) if abs(f[1]) < 0.9 else (1.0, 0.0, 0.0)))
    up = cross3(side, f)
    mesh = make_faceted_rod([(z * length, r, c) for z, r, c in rows], sides)
    return [(tuple(start[j] + side[j] * x + up[j] * y + f[j] * z for j in range(3)), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1]


def make_timber(low: float, high: float, wide: float, narrow: float, color: tuple[int, int, int], straps: Sequence[float], *, sides: int = 24, steps: int = 22) -> Mesh:
    """A turned pole of dark wood along z. Its grain runs along it in the vertex colours, and it is darker at the ground and beside the iron straps."""
    verts = []
    for i in range(sides + 1):
        a = math.tau * i / sides
        for j in range(steps + 1):
            z = low + (high - low) * j / steps
            r = wide + (narrow - wide) * j / steps
            streak = 1.0 + 0.14 * math.sin(9.0 * a + 0.034 * z) + 0.08 * math.sin(15.0 * a - 0.071 * z) + 0.055 * math.sin(3.0 * a + 0.27 * z)
            streak *= 0.68 if j == 0 else 0.82 if min(abs(z - s) for s in straps) < 3.4 else 1.0
            verts.append(((r * math.cos(a), r * math.sin(a), z), FLAT, shade(tuple(round(c * streak) for c in color), (math.cos(a), math.sin(a), 0.0))))
    row = steps + 1
    return verts, [t for i in range(sides) for j in range(steps) for q in (row * i + j,) for t in ((q, q + row, q + row + 1), (q, q + row + 1, q + 1))]


def clad(mesh: Mesh, axis: int) -> Mesh:
    """Lays WOOD_IRON over a part of the pole that runs along x (axis 0) or z (axis 2): iron where its colour is grey, wood elsewhere."""
    middle = [sum(p[k] for p, _, _ in mesh[0]) / len(mesh[0]) for k in range(3)]
    verts = []
    for p, _, c in mesh[0]:
        along, across = p[axis] - middle[axis], sum(p[k] - middle[k] for k in range(3) if k != axis)
        iron = c[2] >= c[0]
        u, reach = (0.35 + 0.012 * across, (0.23, 0.47)) if iron else (0.095 + 0.017 * across, (0.02, 0.17))
        verts.append((p, (min(max(u, reach[0]), reach[1]), 0.25 + 0.005 * along if iron else 0.5 + 0.006 * along), c))
    return verts, mesh[1]


OLD_BONE = r"textures\architecture\sovngarde\whalebonebridge01.dds"  # A long bone at its right edge, root down, leaning right.


def make_tusk(base: Sequence[float], tip: Sequence[float], bend: Sequence[float], width: float, seed: int, *, sides: int = 9, steps: int = 12, stain: float = 0.30,
              pale: tuple[int, int, int] = (221, 218, 204), dark: tuple[int, int, int] = (79, 62, 51)) -> Mesh:
    """A curved spike of old bone, stained near its root and worn pale towards its point. bend moves its middle, stain is how far up the stain reaches."""
    rng = random.Random(seed)
    middle = tuple((a + b) * 0.5 + c for a, b, c in zip(base, tip, bend))
    path = [tuple((1 - t) ** 2 * a + 2 * t * (1 - t) * m + t * t * b for a, m, b in zip(base, middle, tip)) for t in (i / steps for i in range(steps + 1))]
    groove, turn = [rng.uniform(0.80, 1.0) if k % 3 else rng.uniform(0.55, 0.72) for k in range(sides)], rng.uniform(0.0, math.tau)
    verts, tris, side = [], [], None
    for i, p in enumerate(path):
        d = normalize3(tuple(path[min(i + 1, steps)][j] - path[max(i - 1, 0)][j] for j in range(3)))
        if side is None:
            side = normalize3(cross3(d, (0.0, 1.0, 0.0) if abs(d[1]) < 0.9 else (1.0, 0.0, 0.0)))
        else:  # Carried along, so that the grooves run straight up the bone.
            along_d = sum(side[j] * d[j] for j in range(3))
            side = normalize3(tuple(side[j] - along_d * d[j] for j in range(3)))
        up, t = cross3(side, d), i / steps
        shoulder = math.exp(-((t - 0.19) / 0.061) ** 2) + 0.6 * math.exp(-((t - 0.70) / 0.04) ** 2)
        r = 0.5 * width * (1.0 - t) ** 0.64 * (0.93 + 0.32 * shoulder - 0.16 * math.exp(-((t - 0.31) / 0.06) ** 2)) + 0.04
        clean = min(1.0, t / max(stain, 1e-6)) ** 0.8 * rng.uniform(0.90, 1.0)
        for k in range(sides + 1):
            a = k / sides * math.tau + turn + 0.5 * t
            n = tuple(side[j] * math.cos(a) + up[j] * math.sin(a) for j in range(3))
            cut = groove[k % sides]
            wear = math.sin(i * 1.7 + (k % sides) * 2.9 + seed)
            fibre = 0.95 + 0.08 * wear - (0.06 + 0.065 * math.sin(10.0 * t + 2.0 * a)) * (cut < 0.75)
            # The knuckles bulge on one side, and the hollows are worn darker.
            ridge = max(0.0, math.sin(2.0 * a + seed)) ** 3 * shoulder
            pits = max(0.0, math.sin(3.0 * a + t * 14.0 + seed) * wear) ** 3
            fibre *= 1.0 + 0.12 * ridge - 0.32 * pits
            tone = tuple(round((lo + (hi - lo) * clean) * fibre) for lo, hi in zip(dark, pale))
            bevel = 0.75 + 0.28 * cut + 0.045 * wear + 0.19 * ridge - 0.07 * pits
            jag = 0.0 if i in (0, steps) else (tip[2] - base[2]) / steps * (0.16 * wear + 0.31 * math.cos(a + seed + t * 15.0))
            pos = tuple(p[j] + n[j] * r * bevel + d[j] * jag for j in range(3))
            # The picture goes up one side and is mirrored down the other, so that it has no seam.
            verts.append((pos, (0.80 + 0.064 * t + 0.10 * abs(2.0 * k / sides - 1.0), 0.74 - 0.66 * t), shade(tone, n)))
    row = sides + 1
    for i in range(steps):
        for k in range(sides):
            q = i * row + k
            tris += [(q, q + 1, q + row + 1), (q, q + row + 1, q + row)]
    b = len(verts)  # the broken root
    verts += [(path[0], FLAT, shade(dark, (0.0, 0.0, -1.0)))] + [(p, FLAT, shade(dark, (0.0, 0.0, -0.5))) for p, _, _ in verts[:row]]
    return verts, tris + [(b, b + k + 2, b + k + 1) for k in range(sides)]


def make_flat_line(path: Sequence[tuple[float, float]], width: float, *, taper: float = 1.0, fade_in: float = 0.2, fade_out: float = 0.2) -> Mesh:
    """A soft line in the XY plane, for layers that face the camera."""
    verts, tris, count = [], [], len(path)
    for i, p in enumerate(path):
        q0, q1 = path[max(0, i - 1)], path[min(count - 1, i + 1)]
        d = normalize3((q1[0] - q0[0], q1[1] - q0[1], 0.0))
        t = i / (count - 1)
        w, shown = 0.5 * width * (1.0 + (taper - 1.0) * t), min(1.0, t / fade_in if fade_in else 1.0, (1.0 - t) / fade_out if fade_out else 1.0)
        verts += [((p[0] - d[1] * s * w, p[1] + d[0] * s * w, 0.0), (u, 0.5), (255, 255, 255, round(255 * shown))) for s, u in ((-1.0, 0.0), (1.0, 1.0))]
    for i in range(0, 2 * (count - 1), 2):
        tris += [(i, i + 1, i + 3), (i, i + 3, i + 2)]
    return verts, tris


def make_arc(radius: float, start: float, turns: float, width: float, *, steps: int = 16, fade: float = 0.12) -> Mesh:
    """Part of a ring in the XY plane. start and turns are in turns from +X."""
    return make_flat_line([(math.cos(a) * radius, math.sin(a) * radius) for a in ((start + turns * i / steps) * math.tau for i in range(steps + 1))], width, fade_in=fade, fade_out=fade)


def turned(mesh: Mesh, angle: float) -> Mesh:
    ca, sa = math.cos(angle), math.sin(angle)
    return [((ca * x - sa * y, sa * x + ca * y, z), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1]


def build_banner_plant(kind: str = "War") -> bytes:
    """Ground hit at 0.10 s, quick ring, slower shimmer and dirt. Radius 100."""
    model, light = EffectModel(f"BannerPlant{kind}", loop=False), BANNER_LIGHT[kind]
    end = SHOW_SEC["kBannerPlantSec"]
    foot = raised(merged([make_star(13, 13.0, 1.6, 7), make_glow_ball(15.0, 11.0, 0.0)]), 1.15)
    model.layer("Flash", foot, GLOW, duration=0.35, strength=1.75, tint=paled(light, 0.25), soft=3.0,
                alpha=[(0.0, 0.0), (0.093, 0.0), (0.10, 1.0), (0.165, 0.87), (0.35, 0.0)], scale=[(0.0, 0.38), (0.093, 0.38), (0.10, 0.70), (0.165, 1.0), (0.35, 1.2)])
    for part, (height, begin, full, last, level, seed) in enumerate(((3.0, 0.094, 0.24, 0.58, 1.15, 6), (6.0, 0.13, 0.38, 1.13, 0.55, 15))):
        add_gusts(model, f"Ring{part}", make_gusts(11, 98.0, height, 9.0, seed, turns=(0.10, 0.19), rise=1.6, thin=1.1, play=0.05), tint=light, strength=1.45 * level, soft=8.0, line=0.9,
                  duration=last, alpha=[(0.0, 0.0), (begin, 0.0), (begin + (0.025 if part else 0.006), 1.0), (full, 0.45 if part else 0.8), (last, 0.0)],
                  scale=[(0.0, 0.10), (begin, 0.10), ((begin + full) / 2, 0.78), (full, 0.97), (last, 1.0)], spin=(0.0, 0.0, 0.05 if part else -0.04))
    model.layer("Floor", make_ground_disc(99.0, 0.6, 3.0, 40, 90), SWIRL, duration=0.80, strength=0.9, tint=light, soft=6.0,
                alpha=[(0.0, 0.0), (0.10, 0.0), (0.15, 0.75), (0.80, 0.0)], scale=[(0.0, 0.12), (0.10, 0.12), (0.22, 0.92), (0.80, 1.0)])
    for part, (count, top, last, seed) in enumerate(((9, 10.0, 0.62, 5), (8, 6.0, 0.48, 18))):
        model.layer(f"Dirt{part}", make_chips(count, 4.0, 13.0, 0.95, (112, 96, 78), seed, stretch=1.3, dark=(58, 48, 40)), GLOW, duration=1.1, strength=1.0,
                    cover=True, solid=True, lit=0.9, alpha=[(0.0, 0.0), (0.093, 0.0), (0.10, 1.0), (0.85, 1.0), (1.1, 0.0)], scale=[(0.0, 0.15), (0.093, 0.15), (last * 0.5, 0.75), (last, 1.0), (1.1, 1.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (0.093, (0.0, 0.0, 0.0)), (last * 0.45, (0.0, 0.0, top)), (last * 0.75, (0.0, 0.0, top * 0.62)), (last, (0.0, 0.0, 0.0)), (1.1, (0.0, 0.0, -0.4))])
    model.layer("Dust", lifted(make_puffs(13, 13.0, 13.0, 4, squash=0.55, tip=0.4, flat=4), 3.0, 0.5), SMOKE, duration=end, strength=1.15, tint=(0.56, 0.50, 0.43), soft=5.0,
                cover=True, lit=0.9, haze=True, alpha=[(0.0, 0.0), (0.10, 0.0), (0.19, 0.88), (0.55, 0.49), (end, 0.0)], scale=[(0.0, 0.3), (0.10, 0.3), (0.28, 0.95), (end, 1.35)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 3.0))])
    sparks = make_flecks(26, 4.0, 33.0, 0.6, 6.0, 1.3, 9)
    model.layer("Sparks", sparks, SPARKS, duration=0.40, strength=2.4, tint=paled(light, 0.1), alpha=[(0.0, 0.0), (0.098, 0.0), (0.12, 1.0), (0.235, 0.74), (0.40, 0.0)],
                scale=[(0.0, 0.2), (0.098, 0.2), (0.24, 0.84), (0.40, 1.02)], move=[(0.0, (0.0, 0.0, 0.0)), (0.10, (0.0, 0.0, 0.0)), (0.23, (0.0, 0.0, 4.0)), (0.40, (0.0, 0.0, 2.0))])
    return build_show(model, "kBannerPlantSec")


def banner_finial(kind: str, iron: tuple[int, int, int], shine: tuple[int, int, int]) -> list[Mesh]:
    """What stands on top of the pole: a spear head, a small round shield, or a spike between two horns."""
    if kind == "Defiance":
        plate = make_beam((0.0, -1.6, 187.0), (0.0, 1.6, 187.0), ((0.0, 0.0, shine), (0.001, 8.6, iron), (0.3, 9.6, shine), (0.7, 9.6, shine), (0.999, 8.6, iron), (1.0, 0.0, shine)), 16)
        boss = make_beam((0.0, -4.0, 187.0), (0.0, 4.0, 187.0), ((0.0, 0.0, shine), (0.12, 2.4, shine), (0.88, 2.4, shine), (1.0, 0.0, shine)), 10)
        return [make_beam((0.0, 0.0, 175.0), (0.0, 0.0, 179.0), ((0.0, 2.2, iron), (1.0, 1.8, iron)), 8), plate, boss]
    if kind == "Dread":
        horns = [make_beam((s * a, 0.0, za), (s * b, 0.0, zb), ((0.0, wa, iron), (1.0, wb, iron)), 6)
                 for s in (-1.0, 1.0) for (a, za, wa), (b, zb, wb) in (((0.0, 178.0, 2.0), (8.0, 180.5, 2.0)), ((7.4, 180.0, 2.05), (11.5, 187.0, 1.5)), ((11.2, 186.0, 1.55), (10.0, 197.0, 0.0)))]
        return [make_beam((0.0, 0.0, 176.0), (0.0, 0.0, 205.0), ((0.0, 2.2, iron), (0.12, 3.0, iron), (1.0, 0.0, shine)), 4), *horns]
    return [make_beam((0.0, 0.0, 176.0), (0.0, 0.0, 200.0), ((0.0, 2.2, iron), (0.18, 5.2, shine), (0.34, 4.4, shine), (1.0, 0.0, shine)), 4)]


def banner_emblem(kind: str, thread: tuple[int, int, int], dark: tuple[int, int, int], field: tuple[int, int, int]) -> list["Strip"]:
    """The picture sewn on the cloth, from strips with straight edges."""
    out: list[Strip] = []
    both = lambda rows, color, front: out.extend(([(z, min(s * a, s * b), max(s * a, s * b)) for z, a, b in rows], color, front) for s in (-1.0, 1.0))
    if kind == "Defiance":  # A kite shield with a rim, a cross and a boss.
        out += [([(-18.0, -13.0, 13.0), (-22.0, -15.0, 15.0), (-40.0, -14.0, 14.0), (-54.0, -8.5, 8.5), (-65.0, 0.0, 0.0)], thread, 0.55),
                ([(-20.6, -10.8, 10.8), (-23.4, -12.6, 12.6), (-39.4, -11.7, 11.7), (-52.6, -6.6, 6.6), (-61.0, 0.0, 0.0)], dark, 0.85),
                ([(-20.6, -1.7, 1.7), (-60.0, -1.1, 1.1)], thread, 1.15), ([(-33.2, -12.0, 12.0), (-36.6, -11.8, 11.8)], thread, 1.15),
                ([(-29.6, -2.4, 2.4), (-32.0, -5.0, 5.0), (-37.8, -5.0, 5.0), (-40.2, -2.4, 2.4)], thread, 1.4), ([(-32.6, -1.6, 1.6), (-34.9, -2.8, 2.8), (-37.2, -1.6, 1.6)], field, 1.7)]
    elif kind == "Dread":  # A horned skull.
        out += [([(-20.0, -6.0, 6.0), (-23.0, -10.5, 10.5), (-30.0, -13.0, 13.0), (-38.0, -12.4, 12.4), (-42.5, -10.4, 10.4), (-46.0, -7.0, 7.0), (-49.0, -6.4, 6.4), (-57.0, -5.6, 5.6), (-59.5, -4.0, 4.0)], thread, 0.55),
                ([(-41.0, 0.0, 0.0), (-46.2, -2.3, 2.3), (-46.8, -0.5, 0.5)], dark, 0.9), ([(-51.6, -6.0, 6.0), (-52.7, -5.8, 5.8)], field, 0.9)]
        both([(-31.6, 3.4, 8.4), (-34.0, 2.0, 10.0), (-38.6, 2.4, 9.0), (-40.8, 4.6, 6.4)], dark, 0.9)
        for x in (1.5, 4.2):
            both([(-48.6, x - 0.35, x + 0.35), (-58.0, x - 0.35, x + 0.35)], field, 0.9)
        both([(-11.0, 20.4, 20.8), (-17.0, 16.2, 20.0), (-23.0, 11.8, 17.4), (-27.0, 11.0, 13.6)], thread, 0.55)
    else:  # A sword, point down, between two bent wings.
        out += [([(-15.0, -0.4, 0.4), (-17.5, -3.0, 3.0), (-20.0, -0.4, 0.4)], thread, 0.6), ([(-19.5, -1.5, 1.5), (-29.0, -1.5, 1.5)], thread, 0.6),
                ([(-29.0, -13.0, 13.0), (-32.0, -12.0, 12.0)], thread, 0.6), ([(-32.0, -3.6, 3.6), (-68.0, -2.7, 2.7), (-79.0, 0.0, 0.0)], thread, 0.6),
                ([(-34.0, -0.6, 0.6), (-66.0, -0.5, 0.5)], dark, 0.9)]
        for k in range(3):
            a, b, z = 7.0 + 0.4 * k, 18.5 - 3.2 * k, -39.0 - 8.5 * k
            both([(z + 5.5, b - 1.6, b), (z, a + 3.0, b - 0.8), (z - 6.0, a, a + 1.4)], thread, 0.6)
    return out


def build_banner_pole(kind: str = "War") -> bytes:
    """A banner while it stands: a cloth on a tall pole, a narrow strip on either side, and a light in the cloth. War is red with a winged sword, Defiance blue with a shield, Dread black, torn at the hem, with a skull. Origin at the foot. The cloth hangs on the -Y side, towards whoever planted it."""
    model, light = EffectModel(f"BannerPole{kind}", loop=True), BANNER_LIGHT[kind]
    field, dark, thread = BANNER_CLOTH[kind]
    wood, iron, shine, rope = (135, 117, 90), (133, 135, 145), (250, 252, 255), (172, 170, 144)
    top, half, drop, notch = 162.0, 25.0, 98.0, 21.0
    straps = (46.0, 55.0, 98.0)
    pole = [make_timber(1.0, 162.7, 2.9, 2.1, wood, straps),
            make_faceted_rod(((-10.0, 0.04, iron), (-2.0, 2.8, iron), (1.4, 3.1, iron), (2.4, 3.0, shine), (2.6, 2.7, iron)), 12),
            make_faceted_rod(((162.0, 2.1, wood), (163.5, 3.2, iron), (167.6, 3.2, iron), (176.0, 2.2, iron)), 12),
            *banner_finial(kind, iron, shine),
            make_beam((-half - 17.0, -4.2, top + 2.0), (half + 17.0, -4.2, top + 2.0), ((0.0, 0.0, iron), (0.001, 3.0, iron), (0.035, 3.0, iron), (0.036, 1.9, wood), (0.964, 1.9, wood), (0.965, 3.0, iron), (0.999, 3.0, iron), (1.0, 0.0, iron)))]
    pole = [clad(part, 0 if n == len(pole) - 1 else 2) for n, part in enumerate(pole)]
    for side in (-1.0, 1.0):
        pole.append(clad(make_beam((side * 2.0, 0.0, 184.0), (side * (half + 13.0), -4.0, top + 3.5), ((0.0, 0.7, rope), (1.0, 0.7, rope)), 4), 0))
    for z in straps:
        pole.append(clad(raised(make_faceted_rod(((0.0, 2.2, iron), (0.35, 3.7, iron), (2.7, 3.7, iron), (3.2, 3.25, shine), (3.2, 0.0, iron)), 12), z), 2))
    for x in (-34.0, -21.0, -8.0, 8.0, 21.0, 34.0):
        pole.append(clad(make_beam((x, -4.2, top + 2.0), (x, -7.0, top - 1.7), ((0.0, 1.05, wood), (0.95, 1.1, rope), (1.0, 0.0, rope)), 6), 2))
    model.layer("Pole", merged(pole), WOOD_IRON, duration=6.0, strength=BANNER_STRENGTH, cover=True, solid=True, lit=0.90, alpha=[(0.0, 1.0), (6.0, 1.0)])
    neck = -(drop - notch)
    main: list[Strip] = [([(0.0, -half, half), (neck, -half, half)], field, 0.0),
                         ([(-3.0, -half + 4.5, half - 4.5), (-6.0, -half + 4.5, half - 4.5)], thread, 0.45)]
    if kind == "Dread":  # Four torn tails of uneven length, a dark red band above them instead of a hem.
        for left, right, low, lean in ((-half, -half + 11.0, 15.0, 1.5), (-half + 12.0, -2.0, -6.0, -2.0), (0.5, half - 12.5, 8.0, 2.5), (half - 11.0, half, -9.0, -1.5)):
            middle = 0.5 * (left + right) + lean
            main.append(([(neck, left, right), (neck - 0.5 * (drop - low + neck), left + 0.7, right - 1.4), (-drop + low, middle - 0.6, middle + 0.6)], field, 0.0))
        main += [([(neck + 9.0, -half + 2.0, half - 2.0), (neck + 5.5, -half + 2.0, half - 2.0)], dark, 0.45),
                 ([(neck + 3.5, -half + 2.0, half - 2.0), (neck + 2.3, -half + 2.0, half - 2.0)], dark, 0.45)]
    elif kind == "Defiance":  # One broad point.
        main.append(([(neck, -half, half), (-drop, -1.0, 1.0)], field, 0.0))
    else:
        main += [([(neck, -half, 0.0), (-drop, -half, -half + 3.0)], field, 0.0), ([(neck, 0.0, half), (-drop, half - 3.0, half)], field, 0.0)]
    for side in (-1.0, 1.0):
        edge = lambda a, b: (min(side * a, side * b), max(side * a, side * b))
        if kind != "Dread":
            main.append(([(-3.0, *edge(half - 4.5, half - 1.8)), (neck - 2.0, *edge(half - 4.5, half - 1.8)), *(((-drop + 9.0, *edge(half - 4.5, half - 1.8)),) if kind == "War" else ())], thread, 0.45))
        if kind == "War":
            main.append(([(neck + 5.0, *edge(0.0, 1.0)), (neck + 1.5, *edge(0.0, 5.0)), (-drop + 9.0, *edge(half - 6.5, half - 1.8))], thread, 0.64))
        elif kind == "Defiance":
            main.append(([(neck + 1.5, *edge(half - 6.5, half - 1.8)), (-drop + 6.0, *edge(0.0, 2.6))], thread, 0.64))
    main += banner_emblem(kind, thread, dark, field)
    hang_cloth(model, "Cloth", main, (0.0, -6.4, top), drop, 9, 0.4, swing=0.052, lean=0.015, duration=3.0)
    for n, side in enumerate((-1.0, 1.0)):
        length = 66.0 - 9.0 * n
        strip: list[Strip] = [([(0.0, -4.4, 4.4), (-length + 9.0, -4.4, 4.4), (-length, -0.3, 0.3)], dark, 0.0),
                              ([(-6.0, -0.9, 0.9), (-length + 14.0, -0.9, 0.9)], thread, 0.45)]
        hang_cloth(model, f"Side{n}", strip, (side * (half + 9.0), -6.0, top), length, 6, 1.9 + 2.3 * n, swing=0.075, lean=0.004, duration=2.4 + 0.5 * n)
    model.layer("Warmth", make_glow_cards(120.0, 150.0, 108.0), GLOW, duration=3.2, strength=0.30, tint=light, soft=24.0, alpha=pulse(3.2, 0.55, 1.0))
    add_rising_motes(model, tint=light, count=8, radius=34.0, height=130.0, size=4.0, duration=2.8, seed=21)
    return model.build()


def build_banner_ground(kind: str = "War") -> bytes:
    """The reach of a standing banner: a thin line of light at its edge with a low shimmer over it, embers that rise inside, a slow pulse at its foot. Radius 100.

    It lies there for ten seconds and is drawn four to eight times this size, so it stays faint and thin.
    """
    model, light = EffectModel(f"BannerGround{kind}", loop=True), BANNER_LIGHT[kind]
    contact = make_card((0.0, 0.0, 0.16), (2.35, 0.0, 0.0), (0.0, 2.35, 0.0), (0.0, 0.0, 1.0, 1.0))
    model.layer("Shade", contact, GLOW, duration=1.0, strength=0.0, cover=True, soft=1.0, alpha=[(0.0, 0.68), (1.0, 0.68)])
    edge = make_expanding_ring(97.6, 100.0, segments=72, z_height=0.5, jagged_outer=0.0, uv_repeats=18.0, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    model.layer("Edge", edge, SWIRL, duration=1.0, strength=1.35, tint=light, soft=2.0,
                alpha=[(0.0, 0.78), (0.24, 0.94), (0.60, 0.84), (1.0, 0.78)])
    for part, (count, height, turn, seed) in enumerate(((13, 2.2, 1.0, 4), (9, 4.6, -1.0, 17))):
        add_gusts(model, f"Shimmer{part}", make_gusts(count, 99.0, height, 5.0, seed, turns=(0.05, 0.11), rise=1.2, thin=0.7, play=0.02), tint=light, strength=0.62 - 0.14 * part, soft=4.0, line=0.5,
                  duration=11.0 + 5.0 * part, alpha=pulse(11.0 + 5.0 * part, 0.75, 1.0), spin=(0.0, 0.0, turn))
    for part in range(3):
        length = 2.6 + 0.7 * part
        model.layer(f"Embers{part}", make_flecks(14, 10.0, 97.0, 0.5, 3.0, 0.95, 6 + 7 * part), SPARKS, duration=length, strength=1.65, tint=paled(light, 0.05),
                    alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length * 0.6, 0.7), (length, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (length, (0.4, -0.3, 13.0))])
    model.layer("Heart", make_drift(17.0, 0.5, 2.0, 8), SWIRL, duration=2.2, strength=0.75, tint=light, soft=3.0, alpha=pulse(2.2, 0.35, 0.8), spin=(0.0, 0.0, 0.0))
    return model.build()


def make_reticle(radius: float, width: float) -> Mesh:
    """A sight in the XY plane: four arcs of a ring with gaps, and a tick that points inwards through each gap."""
    parts = [make_arc(radius, 0.032 + 0.25 * k, 0.186, width) for k in range(4)]
    for k in range(4):
        a = k * math.tau / 4
        parts.append(make_flat_line([(math.cos(a) * r, math.sin(a) * r) for r in (radius * 1.28, radius * 0.95, radius * 0.50)], width * 1.2, taper=0.45, fade_in=0.4, fade_out=0.3))
    return merged(parts)


def build_mark_sigil() -> bytes:
    """Sniper's Mark over an enemy: a sight that keeps facing the camera and stays upright inside a turning edge, with a steady tip. About 44 tall, origin in its middle."""
    model = EffectModel("MarkSigil", loop=True)
    bright = paled(HUNT, 0.30)
    faced = [model.layer("Sight", make_reticle(9.6, 2.3), GLOW, duration=8.0, strength=1.7, tint=HUNT, alpha=[(0.0, 0.85), (2.0, 1.0), (4.0, 0.8), (6.0, 1.0), (8.0, 0.85)]),
             model.layer("Core", make_reticle(9.6, 1.05), GLOW, duration=8.0, strength=1.3, tint=bright, alpha=[(0.0, 1.0), (8.0, 1.0)]),
             model.layer("Outer", merged([make_arc(13.8, 0.06 + k / 3.0, 0.14, 1.1) for k in range(3)]), GLOW, duration=10.0, strength=1.05, tint=HUNT, alpha=[(0.0, 0.6), (5.0, 0.85), (10.0, 0.6)],
                         spin=(0.0, 0.0, -1.0)),
             model.layer("Eye", make_flat_line([(0.0, 4.6), (0.0, 0.0), (0.0, -4.6)], 5.0, fade_in=0.5, fade_out=0.5), GLOW, duration=1.1, strength=1.9, tint=bright, alpha=pulse(1.1, 0.65, 1.0)),
             model.layer("Glow", make_flat_line([(0.0, 27.0), (0.0, 0.0), (0.0, -27.0)], 54.0, fade_in=0.5, fade_out=0.5), GLOW, duration=2.2, strength=0.42, tint=HUNT, soft=6.0,
                         alpha=pulse(2.2, 0.55, 1.0))]
    barbs = merged([make_flat_line([(s * 5.0, -15.0), (s * 2.4, -21.0), (0.0, -26.0)], 2.4, taper=0.65, fade_in=0.3, fade_out=0.0)
                    for s in (-1.0, 1.0)])
    faced.append(model.layer("Barbs", barbs, GLOW, duration=1.3, strength=2.1, tint=HUNT, alpha=[(0.0, 0.55), (0.40, 1.0), (1.3, 0.55)],
                             move=[(0.0, (0.0, 0.0, 0.0)), (0.40, (0.0, -3.0, 0.0)), (1.3, (0.0, 0.0, 0.0))]))
    model.face_camera("Face", faced)
    for part in range(2):
        length = 0.88 + 0.31 * part
        motes = make_spark_debris_cloud(7, 2.0, 10.0, -6.0, 7.0, 3.6, 1.65, WHITE, WHITE, 12 + part * 5)
        model.layer(f"Fall{part}", motes, SPARKS, duration=length, strength=2.6, tint=HUNT, alpha=[(0.0, 0.0), (length * 0.25, 0.85), (length * 0.72, 0.68), (length, 0.0)],
                    move=[(0.0, (0.0, 0.0, 2.0)), (length, (0.0, 0.0, -32.0))])
    return model.build()


def build_mark_burst() -> bytes:
    """A critical hit spends the mark: the sight drops from over the head, closes on the body, flashes and flies apart as embers. Lit from its first frame, so that it takes over from the held mark.

    Origin in the chest, reach about 60. The sight starts MARK_FALL above it.
    """
    model = EffectModel("MarkBurst", loop=False)
    end, hit = SHOW_SEC["kMarkBurstSec"], 0.12
    faced = [model.layer("Sight", make_reticle(9.6, 2.6), GLOW, duration=0.15, strength=2.4, tint=HUNT, alpha=[(0.0, 1.0), (hit, 1.0), (0.15, 0.0)],
                         scale=[(0.0, 0.85), (0.05, 0.80), (hit, 0.18), (0.15, 0.06)],
                         move=[(0.0, (0.0, MARK_FALL, 0.0)), (0.04, (0.0, 0.82 * MARK_FALL, 0.0)), (hit, (0.0, 0.0, 0.0)), (0.15, (0.0, 0.0, 0.0))]),
             model.layer("Drop", make_flat_line([(0.0, MARK_FALL), (0.0, 0.6 * MARK_FALL), (0.0, 0.0)], 3.8, taper=0.45), GLOW, duration=0.19, strength=1.6, tint=HUNT,
                         alpha=[(0.0, 0.0), (0.04, 0.42), (0.10, 1.0), (0.19, 0.0)]),
             model.layer("Wave", merged([make_arc(34.0, 0.25 * k + 0.02, 0.23, 9.0 - 3.0 * (k % 2), fade=0.35) for k in range(4)]), GLOW, duration=0.34, strength=1.6, tint=HUNT, soft=4.0,
                         alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.23, 0.45), (0.34, 0.0)], scale=[(0.0, 0.2), (hit, 0.2), (0.20, 1.05), (0.34, 1.26)], spin=(0.0, 0.0, -0.10))]
    model.face_camera("Face", faced)
    model.layer("Flash", merged([make_star(15, 58.0, 6.0, 13), make_glow_ball(46.0, 46.0, 0.0)]), GLOW, duration=0.32, strength=1.25, tint=paled(HUNT, 0.35), soft=6.0,
                alpha=[(0.0, 0.0), (hit - 0.02, 0.0), (hit, 1.0), (hit + 0.07, 0.7), (0.32, 0.0)], scale=[(0.0, 0.3), (hit - 0.02, 0.3), (hit + 0.05, 1.0), (0.32, 1.2)])
    sparks = make_spark_debris_cloud(32, 12.0, 49.0, -24.0, 27.0, 7.0, 1.9, WHITE, WHITE, 21)
    model.layer("Sparks", sparks, SPARKS, duration=0.24, strength=2.5, tint=HUNT,
                alpha=[(0.0, 0.0), (hit, 0.0), (0.13, 1.0), (0.24, 0.0)], scale=[(0.0, 0.18), (hit, 0.18), (0.18, 0.85), (0.24, 1.1)])
    for part, (count, reach, seed) in enumerate(((11, 48.0, 5), (9, 34.0, 19))):
        cards = make_spark_debris_cloud(count, reach * 0.35, reach, -reach * 0.5, reach * 0.6, 3.8, 1.65, WHITE, WHITE, seed)
        last = end - 0.14 * part
        model.layer(f"Embers{part}", cards, SPARKS, duration=last, strength=2.6, tint=paled(HUNT, 0.1), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.08, 1.0), (0.40, 0.85), (last, 0.0)],
                    scale=[(0.0, 0.12), (hit, 0.12), (hit + 0.10, 0.8), (last, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (hit + 0.10, (0.0, 0.0, 3.0)), (last, (0.0, 0.0, -26.0))])
    return build_show(model, "kMarkBurstSec")


def split_offering_bone(mesh: Mesh, sides: int, cuts: Sequence[int]) -> list[Mesh]:
    """Cut a bone across at the given steps of its length. The two faces of a cut share one jagged outline and are closed with marrow."""
    vertices, triangles = mesh
    row = sides + 1
    parts = []
    for low, high in zip(cuts, cuts[1:]):
        first = low * row
        v = vertices[first:(high + 1) * row]
        tri = [(i - first, j - first, k - first) for i, j, k in triangles[2 * sides * low:2 * sides * high]]
        for start in (0, (high - low) * row):
            edge = [p for p, _, _ in v[start:start + sides]]
            mid = tuple(sum(p[j] for p in edge) / sides for j in range(3))
            b = len(v)
            v.append((mid, FLAT, (60, 36, 25, 255)))
            for k, p in enumerate(edge):
                v.append((tuple(0.47 * a + 0.53 * c for a, c in zip(p, mid)), FLAT,
                          (136, 109, 84, 255) if k % 3 else (87, 65, 45, 255)))
                v.append((p, FLAT, (171, 151, 124, 255)))
            for k in range(sides):
                i, j = b + 1 + 2 * k, b + 1 + 2 * ((k + 1) % sides)
                face = [(b, i, j), (i, i + 1, j + 1), (i, j + 1, j)]
                tri.extend(face if start else [t[::-1] for t in face])
        parts.append((v, tri))
    return parts


BONE = dict(strength=2.2, tint=(0.78, 0.83, 1.0), cover=True, solid=True, lit=0.95)  # The grain is dark and yellow; this makes it dry, grey bone.


def offering_sides(n: int) -> int:
    """How many sides bone n of the offering has: the stake, its two spurs, then the ring."""
    return 18 if n == 0 else 12 if n < 3 else 9


def offering_parts(*, split: bool) -> list[list[Mesh]]:
    """The bones of the offering, whole or cut where they will break. Standing and breaking models share them, so that the one takes over from the other unseen."""
    bones: list[list[Mesh]] = []

    def bone(start: Sequence[float], tip: Sequence[float], bend: Sequence[float], width: float, seed: int, cuts: Sequence[int]) -> None:
        sides = offering_sides(len(bones))
        mesh = make_tusk(start, tip, bend, width, seed, sides=sides, steps=cuts[-1])
        bones.append(split_offering_bone(mesh, sides, cuts) if split else [mesh])

    bone((-13.0, 15.0, -14.0), (12.0, -15.0, 168.0), (6.0, 7.0, 0.0), 16.0, 3, (0, 6, 11, 18, 22, 29, 36))
    bone((-9.0, 9.0, -10.0), (-29.0, 19.0, 88.0), (4.0, 6.0, 0.0), 10.0, 8, (0, 4, 10, 16))
    bone((-6.0, 17.0, -10.0), (15.0, 30.0, 63.0), (-7.0, 3.0, 0.0), 8.5, 14, (0, 4, 8, 14))
    for i, (_, r, extra) in enumerate(scatter(8, 21)):
        a = (i + 0.6 * extra) / 8.0 * math.tau
        d, height = 25.0 + 12.0 * r, 26.0 + 32.0 * ((i * 0.618) % 1.0)
        ca, sa = math.cos(a), math.sin(a)
        bone((ca * d, sa * d, -8.0), (ca * (d - 8.0 - 9.0 * extra) - sa * 6.0, sa * (d - 8.0 - 9.0 * extra) + ca * 6.0, height),
             (ca * 9.0, sa * 9.0, 0.0), 6.0 + 2.5 * extra, 30 + i, (0, 4 + (i % 2), 12))
    return bones


def offering_bones() -> tuple[Mesh, Mesh]:
    """The stake that runs a standing minion through, and the smaller ones that close round its feet."""
    bones = offering_parts(split=False)
    return merged([m for chain in bones[:3] for m in chain]), merged([m for chain in bones[3:] for m in chain])


def offering_footing() -> tuple[Mesh, Mesh]:
    """Where the bones leave the ground: a soft shadow round each, and the earth they threw up."""
    cards = []
    for n, chain in enumerate(offering_parts(split=False)):
        row = offering_sides(n) + 1
        rows = [chain[0][0][k:k + row] for k in range(0, len(chain[0][0]) - row, row)]
        foot = min(rows, key=lambda ring: abs(sum(p[2] for p, _, _ in ring)))
        x, y = (sum(p[k] for p, _, _ in foot) / row for k in range(2))
        reach = 2.1 * max(math.dist((x, y), p[:2]) for p, _, _ in foot)
        cards.append(make_card((x, y, 0.3), (reach, 0.0, 0.0), (0.0, reach, 0.0), (0.0, 0.0, 1.0, 1.0)))
    return merged(cards), make_chips(20, 9.0, 47.0, 2.7, (112, 98, 80), 27, stretch=1.3, dark=(56, 47, 39))


def break_offering_bones(model: EffectModel, end: float) -> None:
    """Every piece starts where it stood, tips over and drops to the ground: first the stake, then its spurs and the ring. The roots sink."""
    bones = offering_parts(split=True)
    material = dict(duration=end, **BONE)
    origin = (0.0, 0.0, 0.0)
    model.layer("Roots", merged([chain[0] for chain in bones]), OLD_BONE, **material,
                alpha=[(0.0, 1.0), (0.23, 1.0), (0.44, 0.0), (end, 0.0)],
                move=[(0.0, origin), (0.10, origin), (0.21, (0.0, 0.0, -3.0)), (0.42, (0.0, 0.0, -24.0)), (end, (0.0, 0.0, -24.0))])
    shade, rubble = offering_footing()
    model.layer("Shade", shade, GLOW, duration=0.44, strength=0.0, cover=True, soft=1.0, alpha=[(0.0, 0.72), (0.12, 0.72), (0.44, 0.0)])
    model.body("Rubble", rubble, EARTH_MATTER, duration=end, alpha=[(0.0, 1.0), (0.80, 1.0), (end, 0.0)])
    rng, fading = random.Random(516), random.Random(551)
    for n, chain in enumerate(bones):
        for j, (verts, triangles) in enumerate(chain[1:], 1):
            # A cut piece ends in its two caps, each a centre and two rings.
            cap = 1 + 2 * offering_sides(n)
            p0, p1 = verts[-2 * cap][0], verts[-cap][0]
            center = tuple(0.5 * (min(p[k] for p, _, _ in verts) + max(p[k] for p, _, _ in verts)) for k in range(3))
            mesh = ([(tuple(a - b for a, b in zip(p, center)), uv, col) for p, uv, col in verts], triangles)
            x, y, z = center
            heading = j * 2.40 + 0.45 if n == 0 else math.atan2(y, x) + rng.uniform(-0.65, 0.65)
            reach = rng.uniform(22.0, 37.0) if n < 3 else rng.uniform(9.0, 19.0)
            dx, dy = math.cos(heading) * reach, math.sin(heading) * reach
            delay = (0.006 + 0.011 * abs(j - 3)) if n == 0 else rng.uniform(0.028, 0.093)
            axis = 1 if abs(dx) > abs(dy) else 0
            sign = math.copysign(1.0, dx if axis == 1 else -dy)
            # It comes to rest lying down.
            tilt = math.atan2((p1[0] - p0[0]) if axis == 1 else (p0[1] - p1[1]), p1[2] - p0[2])
            angle = sign * math.pi / 2 - tilt

            def contact(a: float) -> float:
                """The height of its middle when it is tipped by a and touches the ground."""
                return 0.15 - min(p[2] * math.cos(a) + (p[1] if axis == 0 else -p[0]) * math.sin(a) for p, _, _ in mesh[0])

            # A thick end and a thin one: the lowest of the poses near it is the one that rests on both.
            angle = min((angle + 0.025 * k for k in range(-12, 13)), key=contact)
            floor = contact(angle)
            fly = math.sqrt(2 * max(1.0, z - floor) / 1160.0) + rng.uniform(0.018, 0.049)
            land = delay + fly
            bounce = rng.uniform(1.0, 3.8)
            move, sway = [(0.0, center)], [(0.0, origin)]

            def key(t: float, u: float, h: float, a: float) -> None:
                move.append((t, (x + u * dx, y + u * dy, h)))
                sway.append((t, (a, 0.0, 0.0) if axis == 0 else (0.0, a, 0.0)))

            for u in (0.0, 0.16, 0.33, 0.5, 0.67, 0.84, 1.0):
                a = angle * u
                h = z + (floor - z) * u * u + 4 * u * (1 - u) * (1.5 if n == 0 else 2.6)
                key(delay + fly * u, u, max(h, contact(a)), a)
            tilt2 = angle - sign * 0.10
            key(land + 0.042, 1.045, contact(tilt2) + bounce, tilt2)
            key(land + 0.102, 1.08, floor, angle)
            key(end, 1.08, floor, angle)
            fade = max(land + 0.106, rng.uniform(0.54, 0.71) + fading.uniform(0.0, 0.28))
            gone = min(end, fade + 0.30)
            model.layer(f"Bones{n}_{j}", mesh, OLD_BONE, **material, move=move, sway=sway,
                        alpha=[(0.0, 1.0), (fade, 1.0), (gone, 0.0)] + ([(end, 0.0)] if gone < end else []))


def build_offering_spike() -> bytes:
    """Soul Offering while the bones stand: a stake through the minion, smaller spikes round it, and pale green spirits that climb off the ground. Origin at the feet."""
    model = EffectModel("OfferingSpike", loop=True)
    stake, ring = offering_bones()
    for label, mesh in (("Stake", stake), ("Ring", ring)):
        model.layer(label, mesh, OLD_BONE, duration=6.0, **BONE, alpha=[(0.0, 1.0), (6.0, 1.0)])
    shade, rubble = offering_footing()
    model.layer("Shade", shade, GLOW, duration=6.0, strength=0.0, cover=True, soft=1.0, alpha=[(0.0, 0.72), (6.0, 0.72)])
    model.body("Rubble", rubble, EARTH_MATTER, duration=6.0, alpha=[(0.0, 1.0), (6.0, 1.0)])
    model.layer("Pool", make_drift(54.0, 1.4, 2.4, 5), SWIRL, duration=7.0, strength=0.95, ramp="", tint=SOUL, soft=4.0, alpha=pulse(7.0, 0.55, 0.9), spin=(0.0, 0.0, 1.0))
    for part in range(3):
        length = 2.1 + 0.5 * part
        gusts = make_gusts(3, (30.0, 24.0, 35.0)[part], 6.0 + 5.0 * part, 17.0, 5 + 7 * part, turns=(0.24, 0.42), rise=9.0, thin=0.8, play=0.25, flare=4.0)
        add_gusts(model, f"Spirit{part}", gusts, tint=SOUL, strength=0.78, soft=5.0, duration=length, alpha=[(0.0, 0.0), (length * 0.22, 1.0), (length * 0.62, 0.75), (length, 0.0)],
                  spin=(0.0, 0.0, 0.55 if part % 2 else -0.45), scale=[(0.0, 1.05), (length, 0.62)], move=[(0.0, (0.0, 0.0, 0.0)), (length, (0.0, 0.0, 104.0 + 14.0 * part))])
    model.layer("Glow", make_glow_ball(96.0, 130.0, 52.0), GLOW, duration=2.6, strength=0.34, tint=SOUL, soft=18.0, alpha=pulse(2.6, 0.55, 1.0))
    add_rising_motes(model, tint=(0.593, 1.0, 0.662), count=10, radius=36.0, height=112.0, size=4.6, duration=2.3, seed=13)
    return model.build()


def build_offering_raise() -> bytes:
    """The bones break out of the ground: dirt and splinters fly, a column of spirit light shoots up and winds off into the air. Origin at the feet."""
    model = EffectModel("OfferingRaise", loop=False)
    end = SHOW_SEC["kOfferingRaiseSec"]
    model.layer("Floor", make_drift(64.0, 1.6, 2.2, 9), SWIRL, duration=0.9, strength=1.20, tint=SOUL, soft=4.0, alpha=[(0.0, 0.0), (0.027, 1.0), (0.30, 0.8), (0.9, 0.0)],
                scale=[(0.0, 0.25), (0.16, 0.9), (0.9, 1.1)], spin=(0.0, 0.0, 0.12))
    wave = raised(merged([make_arc(60.0, k / 3.0, 0.32, 6.5, steps=24, fade=0.19) for k in range(3)]), 3.0)
    model.layer("ShockRing", wave, GLOW, duration=0.725, strength=1.05, tint=SOUL, soft=2.,
                alpha=[(0.0, 0.0), (0.225, 0.0), (0.278, 0.85), (0.42, 0.61), (0.725, 0.0)],
                scale=[(0.0, 0.18), (0.225, 0.18), (0.47, 0.92), (0.725, 1.18)])
    column = merged([turned(make_path_ribbon(178.0, 40.0, 12.0, 255, tail=0.8), 0.5 * k) for k in range(3)])
    model.layer("Column", column, GLOW, duration=0.42, strength=0.66, tint=SOUL, soft=8.0, alpha=[(0.0, 0.0), (0.05, 0.0), (0.10, 1.0), (0.20, 0.65), (0.42, 0.0)],
                scale=[(0.0, 0.25), (0.05, 0.25), (0.15, 1.0), (0.42, 1.06)])
    model.layer("SpireBlast", column, GLOW, duration=0.475, strength=0.25, tint=SOUL, soft=7.,
                alpha=[(0.0, 0.0), (0.235, 0.0), (0.274, 1.0), (0.34, 0.64), (0.475, 0.0)],
                scale=[(0.0, 0.45), (0.235, 0.45), (0.35, 0.84), (0.475, 1.02)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.235, (0.0, 0.0, 0.0)), (0.475, (0.0, 0.0, 74.0))])
    for part, (radius, height, begin, last, seed) in enumerate(((42.0, 8.0, 0.05, 0.80, 3), (33.0, 22.0, 0.10, 0.96, 10), (25.0, 40.0, 0.16, 1.10, 16))):
        gusts = make_gusts(3, radius, height, 24.0, seed, turns=(0.30, 0.50), rise=10.0, thin=0.9, play=0.25, flare=6.0)
        add_gusts(model, f"Spirit{part}", gusts, tint=SOUL, strength=1.3, soft=5.0, duration=last, alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.05, 1.0), (last - 0.4, 0.75), (last, 0.0)],
                  spin=(0.0, 0.0, 0.95), scale=[(0.0, 0.5), (begin, 0.5), (begin + 0.12, 1.0), (last, 0.62)], move=[(0.0, (0.0, 0.0, 0.0)), (begin, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 96.0 + 12.0 * part))])
    for part, (count, reach, top, land, seed) in enumerate(((13, 66.0, 44.0, 0.52, 6), (11, 48.0, 62.0, 0.62, 22))):
        color, dark = ((116, 100, 82), (60, 50, 42)) if part == 0 else ((206, 194, 164), (112, 98, 78))
        model.layer(f"Pieces{part}", make_chips(count, reach * 0.4, reach, 4.6 - part, color, seed, stretch=1.6 + 0.6 * part, dark=dark), GLOW, duration=1.05, strength=1.0, cover=True, solid=True, lit=0.88,
                    alpha=[(0.0, 0.0), (0.02, 1.0), (0.85, 1.0), (1.05, 0.0)], scale=[(0.0, 0.2), (land * 0.5, 0.72), (land, 1.0), (1.05, 1.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (land * 0.42, (0.0, 0.0, top)), (land * 0.72, (0.0, 0.0, top * 0.66)), (land, (0.0, 0.0, 0.0)), (1.05, (0.0, 0.0, -1.5))])
    model.layer("Dust", lifted(make_puffs(13, 40.0, 46.0, 6, squash=0.6, tip=0.4, flat=4), 9.0), SMOKE, duration=1.1, strength=1.15, tint=(0.48, 0.46, 0.41), soft=12.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.06, 0.72), (0.45, 0.42), (1.1, 0.0)], scale=[(0.0, 0.35), (0.16, 0.92), (1.1, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (1.1, (0.0, 0.0, 12.0))])
    for part in range(2):
        begin = 0.10 + 0.10 * part
        cards = make_orbiting_sparks(count=13, r_min=14.0, r_max=48.0, size=5.6, color=WHITE, seed=31 + part * 6)
        flat = [((x, y, z * 0.5 + 24.0), uv, c) for (x, y, z), uv, c in cards[0]]
        model.layer(f"Motes{part}", (flat, cards[1]), SPARKS, duration=end, strength=2.5, tint=paled(SOUL, 0.15), alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.06, 1.0), (0.75, 0.7), (end, 0.0)],
                    scale=[(0.0, 0.5), (begin, 0.5), (end, 1.05)], move=[(0.0, (0.0, 0.0, 0.0)), (begin, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 74.0))])
    return build_show(model, "kOfferingRaiseSec")


def build_offering_break() -> bytes:
    """The bones give way: they crack apart and drop, and the spirits they held go out. Origin at the feet."""
    model = EffectModel("OfferingBreak", loop=False)
    end = SHOW_SEC["kOfferingBreakSec"]
    break_offering_bones(model, end)
    for part, (height, seed) in enumerate(((36.0, 7), (86.0, 15))):
        last = 0.55 + 0.12 * part
        add_gusts(model, f"Spirit{part}", make_gusts(5, 44.0, height, 22.0, seed, turns=(0.24, 0.42), rise=12.0, thin=0.9, play=0.25, flare=6.0), tint=SOUL, strength=1.05, soft=5.0, duration=last,
                  alpha=[(0.0, 0.0), (0.03, 1.0), (0.22, 0.7), (last, 0.0)], scale=[(0.0, 0.35), (0.12, 0.85), (last, 1.25)], spin=(0.0, 0.0, -0.30), move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 26.0))])
    model.layer("Flash", make_glow_ball(110.0, 160.0, 72.0), GLOW, duration=0.24, strength=0.72, tint=SOUL, soft=14.0, alpha=[(0.0, 0.28), (0.045, 1.0), (0.10, 0.6), (0.24, 0.0)])
    model.layer("Dust", lifted(make_puffs(10, 30.0, 42.0, 13, squash=0.7, tip=0.5, flat=3), 14.0), SMOKE, duration=end, strength=0.95, tint=(0.62, 0.58, 0.50), soft=12.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.08, 0.5), (0.45, 0.34), (end, 0.0)], scale=[(0.0, 0.5), (0.2, 0.9), (end, 1.2)])
    sparks = make_spark_debris_cloud(18, 14.0, 52.0, 20.0, 120.0, 5.0, 1.6, WHITE, WHITE, 23)
    model.layer("Motes", sparks, SPARKS, duration=0.8, strength=2.3, tint=paled(SOUL, 0.15), alpha=[(0.0, 0.0), (0.03, 1.0), (0.4, 0.7), (0.8, 0.0)], scale=[(0.0, 0.5), (0.2, 0.95), (0.8, 1.1)])
    return build_show(model, "kOfferingBreakSec")


def build_offering_aura() -> bytes:
    """Soul Offering on the caster: threads of spirit light that keep winding up round the body, so the player can tell the offering is still on. Origin at the feet."""
    model = EffectModel("OfferingAura", loop=True)
    # Alternate single wisps so a long cast never aligns both trails.
    for part, (radius, delay, seed) in enumerate(((41.0, 0.0, 6), (38.0, 1.5, 22))):
        gusts = make_gusts(2, radius, 14.0, 15.0, seed, turns=(0.30, 0.43), rise=8.0, thin=0.75, play=0.15, flare=4.0)
        alpha = [(0.0, 0.0)] + ([(delay, 0.0)] if delay else []) + [(delay + 0.29, 1.0), (delay + 0.92, 0.73), (delay + 1.5, 0.0)]
        if not delay:
            alpha.append((3.0, 0.0))
        scale = [(0.0, 1.0), (1.5, 0.76), (3.0, 0.76)] if not part else [(0.0, 1.0), (1.5, 1.0), (3.0, 0.76)]
        move = [(t, (0.0, 0.0, 84.0 * min(1.0, max(0.0, (t - delay) / 1.5)))) for t in (0.0, 1.5, 3.0)]
        add_gusts(model, f"Spirit{part}", gusts, tint=SOUL, strength=1.9, soft=5., duration=3., alpha=alpha,
                  spin=(0.0, 0.0, 1.34), start=(0.0, 0.0, 0.60 if not part else 3.50), scale=scale, move=move)
    add_rising_motes(model, tint=paled(SOUL, 0.2), count=14, radius=40.0, height=104.0, size=5.2, duration=2.4, seed=27)
    model.layer("Floor", make_drift(40.0, 1.4, 2.0, 12), SWIRL, duration=5.0, strength=1.1, tint=SOUL, soft=4.0, alpha=pulse(5.0, 0.6, 1.0), spin=(0.0, 0.0, 1.0))
    return model.build()


def build_tailwind() -> bytes:
    """A stack of Tailwind: a gust comes round the legs, lifts along the body and is gone. Origin at the feet. No flash, so that it does not read as a hit or a buff switched on."""
    model = EffectModel("Tailwind", loop=False)
    end = SHOW_SEC["kTailwindSec"]
    for part, (radius, low, high, begin, last, level, seed) in enumerate(((55.0, 16.0, 40.0, 0.0, 0.72, 1.0, 5), (46.0, 28.0, 68.0, 0.09, 0.93, 0.95, 12), (39.0, 50.0, 74.0, 0.20, end, 0.75, 24))):
        gusts = make_gusts(4 - part, radius, 0.0, 23.0 - 2.5 * part, seed, turns=(0.30, 0.50), rise=10.0, thin=0.75, play=0.21, flare=4.5)
        add_gusts(model, f"Wind{part}", gusts, tint=PALE_WIND, strength=1.18 * level, soft=6.0, line=0.35, duration=last,
                  alpha=[(0.0, 0.0), (begin + 0.001, 0.0), (begin + 0.10, 1.0), (last - 0.30, 0.68), (last, 0.0)], spin=(0.0, 0.0, 1.35 * last),
                  scale=[(0.0, 1.06), (begin + 0.001, 1.06), (last, 0.80)], move=[(0.0, (0.0, 0.0, low)), (begin + 0.001, (0.0, 0.0, low)), (last, (0.0, 0.0, low + high))])
    model.layer("Dust", lifted(make_puffs(7, 36.0, 26.0, 10, squash=0.45, tip=0.3, flat=4), 7.0), SMOKE, duration=0.80, strength=0.72, tint=(0.62, 0.62, 0.58), soft=10.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.10, 0.32), (0.38, 0.20), (0.80, 0.0)], scale=[(0.0, 0.7), (0.80, 1.15)], spin=(0.0, 0.0, 0.17))
    model.layer("Leaves", make_flecks(14, 22.0, 52.0, 12.0, 46.0, 2.8, 8), SPARKS, duration=1.05, strength=1.5, tint=paled(PALE_WIND, 0.2), alpha=[(0.0, 0.0), (0.12, 0.85), (0.6, 0.62), (1.05, 0.0)],
                spin=(0.0, 0.0, 0.85), move=[(0.0, (0.0, 0.0, 0.0)), (1.05, (0.0, 0.0, 48.0))])
    return build_show(model, "kTailwindSec")


def build_fragment_shot() -> bytes:
    """Fragmentation Rounds leave the crossbow: a hard white blink, a short tongue of sparks, and a fan of steel that is gone in a fifth of a second. +Y is ahead."""
    model = EffectModel("FragmentShot", loop=False)
    end = SHOW_SEC["kFragmentShotSec"]
    model.layer("Blink", merged([make_star(11, 24.0, 2.6, 5), make_glow_ball(26.0, 26.0, 0.0)]), GLOW, duration=0.11, strength=1.6, tint=(0.92, 0.95, 1.0), soft=4.0, at=(0.0, 10.0, 0.0),
                alpha=[(0.0, 1.0), (0.04, 0.9), (0.11, 0.0)], scale=[(0.0, 0.7), (0.04, 1.0), (0.11, 0.9)])

    def fan(count: int, seed: int) -> list[tuple[float, float, float]]:
        ways = []
        for i, (a, _, _) in enumerate(scatter(count, seed)):
            # The runtime scatters them with a standard deviation of 8 degrees sideways and 1.5 up and down; a little more height reads as a spray.
            side = math.radians((2.0 * (i + 0.5) / count - 1.0) * 17.0 + 3.0 * math.sin(a))
            pitch = 0.064 * math.sin(i * 2.4 + seed)
            ways.append((math.sin(side) * math.cos(pitch), math.cos(side) * math.cos(pitch), math.sin(pitch)))
        return ways

    tongue = merged([aimed(make_tail(28.0 + 19.0 * (i % 3), 6.5, plane), tuple(-c for c in way)) for i, way in enumerate(fan(7, 9)) for plane in range(2)])
    model.layer("Tongue", tongue, GLOW, duration=0.34, strength=1.65, tint=(1.0, 0.56, 0.29), soft=4.0, alpha=[(0.0, 0.9), (0.05, 1.0), (0.14, 0.3), (0.23, 0.11), (0.34, 0.0)], scale=[(0.0, 0.33), (0.06, 1.0), (0.34, 1.16)])
    # The short group keeps steel visible near the muzzle, even when the long streaks have left the frame.
    for part, (arrive, reach, count, seed) in enumerate(((0.14, 900.0, 4, 3), (0.17, 660.0, 4, 14), (0.15, 235.0, 5, 23))):
        heads, tails = [], []
        for i, way in enumerate(fan(count, seed)):
            far = reach * (0.82 + 0.18 * ((i * 0.618) % 1.0))
            at = tuple(c * far for c in way)
            heads.append(make_splinter(at, way, (0.3, 0.1, 1.0), 20.0 if part < 2 else 12.0, 3.6, 2.0, 0.2 * i % 1.0, bright=(236, 240, 248), dark=(52, 56, 64)))
            for plane in range(2):
                line = aimed(make_tail((195.0, 150.0, 62.0)[part], 9.5 if part < 2 else 7.0, plane), way)
                tails.append(([(tuple(p[j] + at[j] for j in range(3)), uv, c) for p, uv, c in line[0]], line[1]))
        last = arrive + 0.045
        grow_keys = [(0.0, 0.035), (arrive, 1.0), (last, 1.12)]
        model.body(f"Steel{part}", merged(heads), STEEL_MATTER, duration=arrive + 0.03, alpha=[(0.0, 0.0), (0.015, 1.0), (arrive, 1.0), (arrive + 0.03, 0.0)],
                    scale=[(0.0, 0.035), (arrive, 1.0), (arrive + 0.03, 1.06)])
        model.layer(f"Streak{part}", merged(tails), GLOW, duration=last, strength=2.1, tint=(0.92, 0.92, 0.94), alpha=[(0.0, 0.8), (arrive * 0.5, 1.0), (last, 0.0)], scale=grow_keys)
    puffs = make_puffs(7, 13.0, 27.0, 5, squash=0.8, tip=0.6)
    model.layer("Steam", ([((x, y * 1.6 + 26.0, z), uv, c) for (x, y, z), uv, c in puffs[0]], puffs[1]), SMOKE, duration=end, strength=0.75, tint=(0.60, 0.60, 0.62), soft=8.0,
                cover=True, lit=0.9, haze=True, alpha=[(0.0, 0.0), (0.05, 0.42), (0.25, 0.28), (end, 0.0)], scale=[(0.0, 0.5), (0.12, 0.9), (end, 1.45)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 16.0, 9.0))])
    return build_show(model, "kFragmentShotSec")


def build_fragment_shatter() -> bytes:
    """A fragment spends a freeze: the ice on the body bursts, and chipped ice flies and falls inside a wider wave. Origin in the middle of the body, radius 100."""
    model = EffectModel("FragmentShatter", loop=False)
    end = SHOW_SEC["kFragmentShatterSec"]
    model.layer("Flash", merged([make_star(15, 62.0, 6.0, 8), make_glow_ball(70.0, 70.0, 0.0)]), GLOW, duration=0.24, strength=1.6, tint=(0.64, 0.86, 1.0), soft=8.0,
                alpha=[(0.0, 0.0), (0.015, 1.0), (0.065, 0.60), (0.18, 0.13), (0.24, 0.0)], scale=[(0.0, 0.4), (0.05, 1.0), (0.24, 1.2)])
    for part, (count, low, high, seed, arrive) in enumerate(((9, -0.28, 0.75, 4, 0.13), (10, -0.42, 0.50, 12, 0.18))):
        lances, trails = [], []
        for i, way in enumerate(sphere_directions(count, low, high, seed)):
            far, size = 36.0 + 27.0 * ((i * 0.618 + 0.2 * part) % 1.0), 6.0 + 8.8 * ((i * 0.414) % 1.0)
            at = tuple(c * far for c in way)
            # Tilt each shard independently from its path. Keep the trailing glint radial.
            axis = normalize3((way[0] + 0.32 * math.sin(i * 1.9), way[1] + 0.25 * math.cos(i * 2.8), way[2] + 0.35 * math.sin(i * 2.1 + part)))
            lances.append(make_hewn(tuple(at[j] - 0.4 * size * axis[j] for j in range(3)), axis, size * 0.95, (0.20 + 0.03 * (i % 4)) * size, CHUNK, 60 * part + i, sides=5, rough=0.32, bend=0.1))
            line = aimed(make_tail(34.0, 4.2, 0), way)
            trails.append(([(tuple(p[j] + at[j] for j in range(3)), uv, c) for p, uv, c in line[0]], line[1]))
        fall = 0.49 + 0.13 * part
        model.body(f"Lances{part}", merged(lances), ICE_MATTER, duration=fall, alpha=[(0.0, 0.0), (0.025, 1.0), (arrive, 0.95), (fall - 0.13, 0.50), (fall, 0.0)],
                    scale=[(0.0, 0.14), (arrive * 0.5, 0.68), (arrive, 0.94), (fall, 1.09)], move=[(0.0, (0.0, 0.0, 0.0)), (arrive, (0.0, 0.0, 1.0)), (0.30, (0.0, 0.0, -6.0)), (fall, (0.0, 0.0, -24.0))])
        model.layer(f"Trails{part}", merged(trails), GLOW, duration=0.28, strength=1.5, tint=(0.44, 0.76, 1.0), soft=4.0, alpha=[(0.0, 0.0), (0.02, 1.0), (arrive, 0.7), (0.28, 0.0)],
                    scale=[(0.0, 0.14), (arrive * 0.5, 0.68), (arrive, 0.94), (0.28, 1.0)])
    add_gusts(model, "Wave", make_gusts(8, 94.0, -4.0, 26.0, 7, turns=(0.13, 0.24), rise=9.0, thin=1.1, play=0.15), tint=(0.52, 0.80, 1.0), strength=1.25, soft=8.0, line=0.8, duration=0.42,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.16, 0.7), (0.42, 0.0)], scale=[(0.0, 0.14), (0.08, 0.62), (0.20, 0.92), (0.42, 1.04)], spin=(0.0, 0.0, 0.10))
    chips = merged([make_splinter((math.cos(a) * (14.0 + 40.0 * r), math.sin(a) * (14.0 + 40.0 * r), 34.0 * extra - 14.0), normalize3((math.cos(a * 3.1 + i), math.sin(a * 2.3 + i), 0.8 * math.cos(i * 1.7))),
                                  (0.2, 1.0, 0.3), 2.4 + 3.6 * extra, 0.6 + 0.5 * r, 0.46 + 0.4 * r, extra, **ICE_FACES) for i, (a, r, extra) in enumerate(scatter(32, 15))])
    model.body("Chips", chips, ICE_MATTER, duration=0.8, alpha=[(0.0, 0.0), (0.02, 1.0), (0.32, 0.96), (0.58, 0.60), (0.8, 0.0)],
                scale=[(0.0, 0.2), (0.14, 0.8), (0.8, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (0.12, (0.0, 0.0, 7.0)), (0.36, (0.0, 0.0, -9.0)), (0.62, (0.0, 0.0, -32.0)), (0.8, (0.0, 0.0, -33.0))])
    model.layer("Cloud", make_puffs(11, 38.0, 58.0, 9, squash=0.8, tip=0.6), SMOKE, duration=end, strength=0.85, tint=COLD_FOG, soft=14.0, haze=True, alpha=[(0.0, 0.0), (0.05, 0.6), (0.35, 0.34), (end, 0.0)],
                scale=[(0.0, 0.3), (0.12, 0.85), (end, 1.35)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -10.0))])
    sparks = make_spark_debris_cloud(20, 26.0, 88.0, -30.0, 42.0, 4.2, 1.5, WHITE, WHITE, 14)
    model.layer("Sparks", sparks, SPARKS, duration=0.6, strength=2.4, tint=(0.72, 0.90, 1.0), alpha=[(0.0, 0.0), (0.02, 1.0), (0.25, 0.75), (0.6, 0.0)], scale=[(0.0, 0.16), (0.13, 0.85), (0.6, 1.12)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.6, (0.0, 0.0, -14.0))])
    return build_show(model, "kFragmentShatterSec")


# What the blade leaves in the air during Cyclone. The runtime puts it at the height of the blade's tip and turns it with the body, so
# +X is where the blade points and the body turns counter-clockwise. The tip is at radius 100. An element replaces the steel one.
#
# A sheet lying at this height covers the body whenever it passes in front of the camera and shrinks to a taut line behind it. So the wake
# is a wall round the path of the tip, drawn only from the inside: behind the body it is a tall crescent. With nothing at all in front of it
# the trail would blink once a turn, so thin streaks and two hairlines, drawn only from the outside, carry it across there: the cut stays
# sharp next to the blade and the body shows between them.
# The camera is about as high as the blade, so bands of one height would still look like beams: they fan out up and down behind the tip.
# The game turns these into linear light, and over a dim background thin glows of EMBER came out crimson; this one stays orange.
TRAIL_TINTS = {"steel": (0.86, 0.90, 0.98), "fire": (1.0, 0.60, 0.20), "cold": FROST, "lightning": VOLT}


def make_wake(radius: float, tall: float, back: float, *, lean: float = 0.0, sink: float = 0.0, level: float = 1.0, power: float = 1.5,
              swell: float = 0.22, steps: int = 40, outside: bool = False, grain: tuple[float, float, float, float] | None = None) -> Mesh:
    """A crescent standing on the path of the tip, facing the body (or away from it): it swells behind the blade and thins out over back turns.

    tall is half its height, lean how far its upper edge stands out, sink how far its tail bends down. Without grain it is a soft
    glow; grain = (u0, u1, v0, tiles) lays a texture whose grain runs along V into it, clear at both edges.
    """
    across = (-1.0, -0.45, 0.0, 0.45, 1.0)
    verts, tris, n = [], [], len(across)
    for i in range(steps + 1):
        k = i / steps
        a = (0.004 - back * k) * math.tau
        full = min(1.0, k / swell)
        size = tall * (0.45 + 0.55 * full * (2.0 - full)) * (1.0 - max(0.0, k - swell) / (1.0 - swell)) ** 0.8
        fade = min(1.0, k / 0.03) * (1.0 - k) ** power
        for j, h in enumerate(across):
            r = radius + lean * h * size / tall
            uv = (0.5, j / (n - 1)) if grain is None else (grain[0] + (grain[1] - grain[0]) * j / (n - 1), grain[2] + grain[3] * k)
            edge = 1.0 if grain is None or 0 < j < n - 1 else 0.0
            verts.append(((math.cos(a) * r, math.sin(a) * r, h * size - sink * k ** 1.5), uv, (255, 255, 255, round(255 * level * fade * edge))))
    for i in range(steps):
        for j in range(n - 1):
            p = i * n + j
            tris += [(p, p + 1, p + n + 1), (p, p + n + 1, p + n)] if outside else [(p, p + n + 1, p + 1), (p, p + n, p + n + 1)]
    return verts, tris


def make_front_streaks() -> Mesh:
    """What of the wake shows in front of the body: two thin streaks beside the lines."""
    return merged([make_wake(r, tall, back, sink=sink, level=level, power=0.8, outside=True, grain=(lane, lane + 0.22, 0.27 * i, 0.8))
                   for i, (r, tall, back, sink, level, lane) in enumerate(((98.0, 5.0, 0.56, 12.0, 1.0, 0.05), (94.0, 4.0, 0.46, -8.0, 0.8, 0.40)))])


def make_lines(lines: Sequence[tuple[float, float, float, float]], *, thick: float = 0.0, power: float = 1.7, narrow: float = 0.55) -> Mesh:
    """Speed lines behind the blade: (radius, half width, turns back, level) each. thick is how far they rise either side of the radius."""
    return merged([make_sweep(((r - w, -thick), (r, 0.0), (r + w, thick)), 0.004, -back, alpha=round(255 * level), narrow=narrow, head=0.05,
                              power=power, steps=44) for r, w, back, level in lines])


def make_trail(lines: Sequence[tuple[float, float, float, float]], *, thick: float) -> Mesh:
    """The same lines, one ribbon lying and one standing."""
    return merged([make_lines([(r, half, back, level)], thick=rise) for r, w, back, level in lines for half, rise in ((w, 0.0), (0.0, thick))])


def turned_in(mesh: Mesh) -> Mesh:
    """The same ribbons with their fronts up and towards the middle, for a one-sided layer."""
    verts, tris = mesh
    turned = []
    for tri in tris:
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = (verts[i][0] for i in tri)
        u, v = (bx - ax, by - ay, bz - az), (cx - ax, cy - ay, cz - az)
        nx, ny, nz = u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]
        x, y = ax + bx + cx, ay + by + cy
        turned.append(tri if nz - (nx * x + ny * y) / (math.hypot(x, y) or 1.0) >= 0.0 else (tri[0], tri[2], tri[1]))
    return verts, turned


def make_cut(back: float, *, inner: float = 46.0, level: float = 1.0) -> Mesh:
    """The air just behind the blade, from the hand to the tip."""
    return make_sweep(((inner, 0.0), (78.0, 0.0), (94.0, 0.0), (101.0, 0.0)), 0.004, -back, alpha=round(255 * level), narrow=0.15, head=0.10, power=1.3,
                      steps=14, grain=(0.08, 0.52, 0.0, 0.5))


CYCLONE_FADE_SEC = 0.35  # core/CycloneShow.h must say the same.


class FadingModel(EffectModel):
    """The layers of a looping model, played once and gone in CYCLONE_FADE_SEC: what hangs in the air when the spin ends."""

    def __init__(self, name: str) -> None:
        super().__init__(f"{name}End", loop=False)

    def layer(self, label: str, mesh: Mesh, texture: str, *, duration: float, alpha: Sequence[tuple[float, float]], scroll=None, spin=None,
              scale=(), move=(), **look) -> None:
        end, share = CYCLONE_FADE_SEC, CYCLONE_FADE_SEC / duration
        level = sum((b[0] - a[0]) * (a[1] + b[1]) / 2.0 for a, b in zip(alpha, alpha[1:])) / duration
        super().layer(label, mesh, texture, duration=end, alpha=[(0.0, level), (end * 0.4, level * 0.55), (end, 0.0)],
                      scroll=(scroll[0], scroll[1] * share) if scroll else None, spin=tuple(turns * share for turns in spin) if spin else None, **look)


def add_cyclone_arcs(model: EffectModel) -> None:
    for part, windows in enumerate((((0.0, 0.13, 1.0), (0.30, 0.41, 0.8)), ((0.12, 0.27, 1.0), (0.44, 0.55, 0.9)), ((0.05, 0.16, 0.8), (0.24, 0.37, 1.0)))):
        length = (0.47, 0.59, 0.43)[part]
        arcs = []
        for j in range(3):
            begin, back = 0.02 + 0.10 * j, 0.17 + 0.05 * ((part + j) % 3)
            r0, r1 = 94.0 - 9.0 * ((part * 2 + j) % 3), 78.0 - 10.0 * ((part + 2 * j) % 3)
            a0, a1 = -begin * math.tau, -(begin + back) * math.tau
            mid = ((a0 + a1) / 2.0, (r0 + r1) / 2.0 + 13.0)
            points = [(math.cos(a) * r, math.sin(a) * r, h) for a, r, h in ((a0, r0, 0.0), (*mid, 13.0 * (j - 1)), (a1, r1, 0.0))]
            # One path from the blade back: thick and bright at the weapon, a thread at the end, with thin forks.
            path = [*make_bolt_path(points[0], points[1], 0.22, 31 * part + 7 * j, levels=4), *make_bolt_path(points[1], points[2], 0.22, 31 * part + 7 * j + 1, levels=4)[1:]]
            level = (1.0, 0.62, 0.36)[j]
            arcs += [tinted(mesh, level, level, level) for mesh in (
                make_inner_bolt(path, 3.4, taper=0.22, fade_out=0.7), tinted(make_inner_bolt(path, 14.0, taper=0.35, fade_out=0.8), 0.20, 0.20, 0.32),
                make_bolt_branches(path, 3, 17.0, 1.2, 5 * part + j, ribbon=make_inner_bolt))]
        model.layer(f"Arcs{part}", merged(arcs), GLOW, duration=length, strength=1.9, tint=ARC_VOLT, alpha=crackle(*windows, end=length), one_sided=True)


def add_cyclone_flecks(model: EffectModel, kind: str) -> None:
    for part in range(2):
        length = 0.55 + 0.24 * part
        flecks = []
        rng = random.Random(part)
        for _, r, extra in scatter(14, 5 + 8 * part):
            back = -(0.03 + 0.40 * rng.random() ** 1.4) * math.tau  # bunched behind the blade, thinner further back
            flecks.append(make_glow_at((math.cos(back) * (66.0 + 38.0 * r), math.sin(back) * (66.0 + 38.0 * r), 14.0 * extra - 7.0), 1.4 + 1.6 * extra))
        model.layer(f"Flecks{part}", merged(flecks), GLOW, duration=length, strength=2.4, tint=(1.0, 0.62, 0.22) if kind == "fire" else (0.84, 0.95, 1.0),
                    alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length * 0.6, 0.7), (length, 0.0)], spin=(0.0, 0.0, -0.10),
                    move=[(0.0, (0.0, 0.0, 0.0)), (length, (0.0, 0.0, 17.0 if kind == "fire" else -19.0))])


def build_cyclone_trail(kind: str, ending: bool = False) -> bytes:
    """All there is to see behind the blade: lines that run on along the path of the tip, and what stands behind the body.

    Only the thin part passes in front of the body, so the turn reads without hiding the one who makes it.
    """
    model = FadingModel("CycloneTrail") if ending else EffectModel("CycloneTrail", loop=True)
    tint = TRAIL_TINTS[kind]
    # Lines of different length that thin out: one even circle reads as a hoop.
    lines = ((100.0, 3.6, 0.64, 1.0), (95.5, 2.0, 0.40, 0.6), (89.0, 1.8, 0.50, 0.42), (81.0, 1.6, 0.30, 0.34))
    model.layer("Lines", make_lines(lines, power=1.35, narrow=0.85), GLOW, duration=0.37, strength=1.0, tint=tint, soft=4.0, alpha=pulse(0.37, 0.85, 1.0),
                glance=True)
    # Rising outwards they are edge-on to a camera just outside and above them, where the near half would lie across the body.
    behind, front = (turned_in(make_lines([(r, 2.4, back, level * share) for r, _, back, level in lines], thick=2.4, power=1.35, narrow=0.85))
                     for share in (1.0, 0.4))
    model.layer("Edges", merged([behind, (front[0], [(a, c, b) for a, b, c in front[1]])]), GLOW, duration=0.37, strength=1.0, tint=tint, soft=4.0,
                alpha=pulse(0.37, 0.85, 1.0), one_sided=True)
    if kind == "fire":  # Without flames of its own the near half of the turn would be bare wire.
        sheet = make_sweep(((68.0, 0.0), (82.0, 0.0), (96.0, 0.0), (102.0, 0.0)), 0.006, -0.52, narrow=0.5, power=1.2, steps=36, grain=(0.04, 0.96, 0.2, 1.5))
        model.layer("Sheet", sheet, FLAME, ramp=FLAME_RAMP, row=0.42, duration=0.66, strength=0.9, soft=5.0, alpha=pulse(0.66, 0.85, 1.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0), glance=True)
    else:
        sheet = make_sweep(((76.0, 0.0), (86.0, 0.0), (96.0, 0.0), (102.0, 0.0)), 0.006, -0.50, narrow=0.5, power=1.3, steps=36, grain=(0.10, 0.46, 0.0, 1.3))
        model.layer("Sheet", sheet, SWIRL, duration=0.8, strength=0.85, tint=tint, soft=6.0, alpha=pulse(0.8, 0.85, 1.0), scroll=(SHADER_VAR_V_OFFSET, 1.0),
                    glance=True)
    model.layer("Front", make_front_streaks(), SWIRL, duration=0.8, strength=0.6, tint=tint, soft=6.0, alpha=pulse(0.8, 0.85, 1.0),
                scroll=(SHADER_VAR_V_OFFSET, 1.0), one_sided=True)
    if kind != "fire":
        model.layer("Cut", make_cut(0.24), SWIRL, duration=0.8, strength=1.0, tint=tint, soft=6.0, alpha=pulse(0.8, 0.8, 1.0), scroll=(SHADER_VAR_V_OFFSET, 1.0),
                    glance=True)
    if kind in ("steel", "lightning"):
        level = 1.0 if kind == "steel" else 0.8
        model.layer("Wake", make_wake(97.0, 17.0, 0.62, lean=7.0, sink=3.0, power=1.2), GLOW, duration=0.37, strength=0.34 * level, tint=tint, soft=6.0,
                    alpha=pulse(0.37, 0.82, 1.0), one_sided=True, haze=True)
        # Long grain: tiled more often the streaks tear into cloud.
        streaks = merged([make_wake(r, tall, back, lean=4.0, sink=sink, level=lv, power=1.0, grain=(lane, lane + 0.34, 0.31 * i, 0.8))
                          for i, (r, tall, back, sink, lv, lane) in enumerate(((99.0, 11.0, 0.72, 10.0, 1.0, 0.0), (96.0, 11.0, 0.64, -8.0, 0.9, 0.33),
                                                                               (92.0, 8.0, 0.56, 2.0, 0.8, 0.62)))])
        model.layer("Streaks", streaks, SWIRL, duration=0.8, strength=1.1 * level, tint=tint, soft=6.0, alpha=pulse(0.8, 0.85, 1.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0), one_sided=True, haze=True)
    if kind == "fire":
        model.layer("Heat", make_wake(92.0, 26.0, 0.48, lean=8.0, sink=-10.0), GLOW, duration=0.31, strength=0.55, tint=tint, soft=8.0,
                    alpha=pulse(0.31, 0.75, 1.0), one_sided=True, haze=True)
        # The flame texture is one long column that repeats along V, so it is wound round the path of the blade.
        flames = merged([make_wake(radius, tall, back, lean=lean, sink=sink, power=0.9, grain=(0.04, 0.96, v0, tiles))
                         for radius, tall, back, lean, sink, v0, tiles in ((98.0, 21.0, 0.62, 9.0, -28.0, 0.4, 1.7), (92.0, 17.0, 0.52, 7.0, 8.0, 0.1, 1.4),
                                                                           (84.0, 15.0, 0.44, 6.0, -12.0, 0.7, 1.1))])
        model.layer("Flames", flames, FLAME, ramp=FLAME_RAMP, row=0.42, duration=0.66, strength=0.85, soft=5.0, alpha=pulse(0.66, 0.85, 1.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0), one_sided=True, haze=True)
        licks = make_sweep(((58.0, 0.0), (74.0, 1.0), (90.0, 1.0), (104.0, 0.0)), 0.008, -0.20, narrow=0.25, head=0.08, power=1.2, steps=20,
                           grain=(0.04, 0.96, 0.0, 0.6))
        model.layer("Licks", licks, FLAME, ramp=FLAME_RAMP, row=0.42, duration=0.66, strength=0.60, soft=5.0, alpha=pulse(0.66, 0.85, 1.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0))
    elif kind == "cold":
        model.layer("Chill", make_wake(93.0, 25.0, 0.54, lean=8.0, sink=14.0), GLOW, duration=0.47, strength=0.34, tint=(0.26, 0.56, 1.0), soft=8.0,
                    alpha=pulse(0.47, 0.8, 1.0), one_sided=True, haze=True)
        breath = merged([make_wake(r, tall, back, lean=6.0, sink=sink, power=1.0, grain=(lane, lane + 0.5, lane, 1.2))
                         for r, tall, back, sink, lane in ((98.0, 17.0, 0.62, 34.0, 0.1), (91.0, 14.0, 0.52, -8.0, 0.5))])
        model.layer("Breath", breath, SWIRL, duration=0.94, strength=1.5, tint=(0.34, 0.66, 1.0), soft=6.0, alpha=pulse(0.94, 0.85, 1.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0), one_sided=True, haze=True)
    elif kind == "lightning":
        add_cyclone_arcs(model)
        model.layer("Charge", make_wake(92.0, 24.0, 0.44, lean=8.0), GLOW, duration=0.29, strength=0.32, tint=CHARGE_BLUE, soft=8.0,
                    alpha=pulse(0.29, 0.6, 1.0), one_sided=True, haze=True)
    if kind in ("fire", "cold"):
        add_cyclone_flecks(model, kind)
    return model.build()


def build_cyclone_low(kind: str, ending: bool = False) -> bytes:
    """The same trail for first person: it lies flat below the eyes, where what stands behind the body in the other view would be a wall."""
    model = FadingModel("CycloneLow") if ending else EffectModel("CycloneLow", loop=True)
    tint = TRAIL_TINTS[kind]
    lines = make_trail(((97.0, 3.0, 0.62, 1.0), (88.0, 2.2, 0.44, 0.55), (76.0, 2.0, 0.50, 0.45), (62.0, 2.4, 0.30, 0.40)), thick=2.4)
    model.layer("Lines", lines, GLOW, duration=0.37, strength=0.95, tint=tint, soft=4.0, alpha=pulse(0.37, 0.80, 1.0))
    sheet = lambda rows, tiles: merged([make_sweep(((r - w, z), (r - w * 0.3, z), (r + w * 0.3, z), (r + w, z)), 0.01, -back, alpha=round(255 * level), narrow=0.35,
                                                   power=1.2, steps=36, grain=(lane, lane + wide, 0.0, tiles)) for r, w, z, back, level, lane, wide in rows])
    if kind == "fire":
        model.layer("Heat", make_trail(((78.0, 25.0, 0.40, 0.7),), thick=9.0), GLOW, duration=0.31, strength=0.9, tint=(1.0, 0.54, 0.22), soft=8.0,
                    alpha=pulse(0.31, 0.75, 1.0))
        model.layer("Air", sheet(((85.0, 19.0, 0.0, 0.56, 1.0, 0.04, 0.92), (70.0, 15.0, 3.0, 0.42, 0.8, 0.04, 0.92)), 1.5), FLAME, ramp=FLAME_RAMP, row=0.42,
                    duration=0.66, strength=0.85, soft=5.0, alpha=pulse(0.66, 0.85, 1.0), scroll=(SHADER_VAR_V_OFFSET, 1.0))
    else:
        model.layer("Air", sheet(((76.0, 26.0, 0.0, 0.52, 1.0, 0.0, 0.42), (84.0, 20.0, 5.0, 0.44, 0.7, 0.45, 0.42), (68.0, 20.0, -5.0, 0.40, 0.6, 0.7, 0.42)), 1.6), SWIRL,
                    duration=0.8, strength=1.15, tint=tint, soft=6.0, alpha=pulse(0.8, 0.85, 1.0), scroll=(SHADER_VAR_V_OFFSET, 1.0))
    if kind == "lightning":
        add_cyclone_arcs(model)
    elif kind != "steel":
        add_cyclone_flecks(model, kind)
    return model.build()


def make_spin_sheet(inner: float, outer: float, z: float, tiles: float, seed: int, *, segments: int = 48) -> Mesh:
    """A shallow bowl of streaked air: solid towards its rim, gone at the middle and the edge, with uneven strength around the turn."""
    rng = random.Random(seed)
    waves = [(k, rng.uniform(0.0, math.tau)) for k in (1, 2, 3)]
    verts, tris, rows = [], [], ((0.0, 0.0), (0.35, 0.35), (0.72, 1.0), (0.90, 0.8), (1.0, 0.0))
    for i in range(segments + 1):
        a = math.tau * i / segments
        shown = 0.62 + 0.38 * sum(math.sin(k * a + turn) for k, turn in waves) / len(waves)
        for k, level in rows:
            r = inner + (outer - inner) * k
            verts.append(((math.cos(a) * r, math.sin(a) * r, z + 9.0 * k * k), (0.08 + 0.84 * k, tiles * i / segments), (255, 255, 255, round(255 * level * shown))))
    for i in range(segments):
        for j in range(len(rows) - 1):
            q = i * len(rows) + j
            tris += [(q, q + 1, q + len(rows) + 1), (q, q + len(rows) + 1, q + len(rows))]
    return verts, tris


def build_cyclone_wind(ending: bool = False) -> bytes:
    """The air round a spinning body: dust dragged along the floor and thin streaks at three heights. Radius 100, origin on the floor."""
    model = FadingModel("CycloneWind") if ending else EffectModel("CycloneWind", loop=True)
    for part, (turn, z, radius, level, seed) in enumerate(((0.46, 10.0, 98.0, 1.0, 4), (0.60, 22.0, 86.0, 0.75, 9), (0.40, 34.0, 95.0, 0.6, 15))):
        lines, air = make_gusts(4, radius, z, 24.0, seed, turns=(0.20, 0.46), rise=9.0, thin=0.7, play=0.38, flare=7.0)
        add_gusts(model, f"Air{part}", (turned_in(lines), turned_in(air)), tint=(0.90, 0.92, 0.96), strength=0.62 * level, soft=8.0, line=0.30, one_sided=True,
                  duration=turn, alpha=[(0.0, 1.0), (turn, 1.0)], spin=(0.0, 0.0, 1.0))
    for part, (turn, z, inner, outer, tiles, level) in enumerate(((0.52, 44.0, 26.0, 100.0, 2.0, 0.62), (0.68, 30.0, 34.0, 92.0, 3.0, 0.46))):
        model.layer(f"Sheet{part}", make_spin_sheet(inner, outer, z, tiles, 5 + part), SWIRL, duration=turn, strength=2.8, tint=(0.92, 0.93, 0.96), cover=True, lit=0.6, soft=8.0, alpha=steady(turn, min(1.0, level * 1.6)), spin=(0.0, 0.0, 1.0))
        verts, tris = make_spin_sheet(inner, outer, z - 1.0, 0.0, 11 + part)
        model.layer(f"Haze{part}", ([(p, FLAT, c) for p, _, c in verts], tris), GLOW, duration=turn, strength=1.0, tint=(0.80, 0.81, 0.84), cover=True, lit=0.8, soft=8.0, alpha=steady(turn, 0.30 * level), spin=(0.0, 0.0, 1.0))
    for part, turn in enumerate((1.05, 1.45)):
        puffs = lifted(make_puffs(12, 92.0, 46.0, 4 + 9 * part, squash=0.42, tip=0.3, flat=4), 10.0)
        model.layer(f"Dust{part}", puffs, SMOKE, duration=turn, strength=1.5, tint=(0.56, 0.50, 0.43), soft=12.0, cover=True, lit=0.9, haze=True,
                    alpha=[(0.0, 0.0), (turn * 0.3, 0.80), (turn * 0.65, 0.68), (turn, 0.0)], spin=(0.0, 0.0, 0.62),
                    scale=[(0.0, 0.72), (turn, 1.08)], move=[(0.0, (0.0, 0.0, -3.0)), (turn, (0.0, 0.0, 7.0))])
    grit = make_spark_debris_cloud(16, 62.0, 100.0, 3.0, 26.0, 2.6, 1.3, WHITE, WHITE, 8)
    model.layer("Grit", grit, GLOW, duration=0.62, strength=1.0, tint=(0.40, 0.35, 0.29), cover=True, lit=0.9,
                alpha=[(0.0, 0.0), (0.12, 0.9), (0.42, 0.7), (0.62, 0.0)], spin=(0.0, 0.0, 0.75), move=[(0.0, (0.0, 0.0, -2.0)), (0.62, (0.0, 0.0, 9.0))])
    return model.build()


# The retinue stands on z=0, facing +Y. Their outlines, armour and light sources
# are separate from the host's combat effects. No external creature meshes.
class Carved:
    """A batch of shaded, closed lofts. Keep connected pieces on one draw call."""

    def __init__(self) -> None:
        self.vertices = []
        self.triangles = []

    def mesh(self) -> Mesh:
        return self.vertices, self.triangles

    def tube(self, color, *rows, sides=7, phase=0.0, alpha=255):
        """Each row gives x,y,z, radius and optional second radius. Transport the
        section along the curve so sharp turns do not flip the texture or seam."""
        first = len(self.vertices)
        across = None
        for i, row in enumerate(rows):
            before = rows[max(0, i - 1)]
            after = rows[min(len(rows) - 1, i + 1)]
            axis = normalize3(tuple(b - a for a, b in zip(before[:3], after[:3])))
            if across is None or abs(sum(a*b for a, b in zip(axis, across))) > 0.995:
                across = (1, 0, 0) if abs(axis[0]) < 0.90 else (0, 1, 0)
            up = normalize3(cross3(axis, across))
            across = cross3(up, axis)
            rx, ry = row[3], row[4] if len(row) > 4 else row[3]
            dr = (before[3] - after[3]) / max(0.001, math.dist(before[:3], after[:3]))
            for j in range(sides):
                a = math.tau * j / sides + phase
                x, y = math.cos(a), math.sin(a)
                p = tuple(row[k] + rx*x*across[k] + ry*y*up[k] for k in range(3))
                normal = tuple(ry*x*across[k] + rx*y*up[k] + rx*dr*axis[k] for k in range(3))
                self.vertices.append((p, FLAT, shade(color, normal, alpha)))
                if i:
                    lo = first + (i - 1) * sides
                    p0, p1 = lo + j, lo + (j + 1) % sides
                    self.triangles.extend(((p0, p1, p1 + sides), (p0, p1 + sides, p0 + sides)))
        end = len(self.vertices) - sides
        for j in range(1, sides - 1):
            self.triangles.extend(((first, first + j + 1, first + j), (end, end + j, end + j + 1)))

    def oval(self, color, center, size, sides=8):
        x, y, z = center
        a, b, h = size
        self.tube(color, *((x, y, z + h*u, a*w, b*w)
                           for u, w in ((-0.98, 0.20), (-0.66, 0.75), (0, 1), (0.72, 0.69), (0.98, 0.20))), sides=sides)

    def hang(self, model, name, duration, matter, **options):
        return model.body(name, self.mesh(), matter, duration=duration, **options)


def retinue_shadow(model, width, depth, y=0):
    shadow = make_card((0, y, 0.8), (width, 0, 0), (0, depth, 0), (0, 0, 1, 1))
    model.layer("Shadow", shadow, GLOW, duration=2, strength=0, cover=True, soft=0.8, alpha=pulse(2, 0.58, 0.66))


def build_ravenous_swarm() -> bytes:
    """A cloud of locusts, 60 across: sixty dark brown insects as long as a hand is wide wheel in four banks through a murk of dust and spores, their wings a blur. The origin is midair, 55 units above the ground."""
    model = EffectModel("RavenousSwarm", loop=True)
    for band, (period, direction, count, radius, height) in enumerate(((1.17, 1, 18, 30, 8), (0.87, -1, 16, 23, -12), (1.03, 1, 14, 15, 3), (1.31, -1, 12, 26, 18))):
        shell, wing = Carved(), Carved()
        rng = random.Random(31 + band)
        for i in range(count):
            theta = math.tau * (i + rng.uniform(-0.35, 0.35)) / count
            x, y = math.cos(theta), math.sin(theta)
            z, r, big = height + rng.gauss(0.0, 7.0), radius + rng.gauss(0.0, 5.0), rng.uniform(1.15, 1.75)
            rise, aside = rng.gauss(0.0, 0.35), rng.gauss(0.0, 0.35)

            def part(dx, dy, dz, w, d):
                dx, dy, dz = big * (dx + aside * dy), big * dy, big * (dz + rise * dy)
                return (x*(r + dx) - direction*y*dy, y*(r + dx) + direction*x*dy, z + dz, big*w, big*d)

            shell.tube((58, 36, 18), part(0, -2.2, -0.5, 0.20, 0.20), part(0, -1.1, -0.2, 0.86, 0.74), part(0, 0.3, 0, 0.94, 0.90), part(0, 1.2, 0, 0.72, 0.72), part(0, 1.8, -0.15, 0.30, 0.30), sides=5)
            for side in (-1, 1):
                shell.tube((58, 38, 20), part(side*0.5, -0.2, -0.2, 0.16, 0.16), part(side*1.3, -1.5, 0.9, 0.13, 0.13), part(side*1.5, -2.7, -0.9, 0.07, 0.07), sides=3)
                wing.tube((206, 198, 168), part(side*0.4, 0.9, 0.5, 0.25, 0.08), part(side*2.3, -0.2, 1.4, 1.25, 0.08), part(side*3.9, -1.2, 1.9, 0.2, 0.05), sides=4, alpha=190)
        beat = 0.078 + 0.005*band
        wings = model.layer(f"Wings{band}", wing.mesh(), GLOW, strength=0.9, duration=beat, move=[(0, (0, 0, -0.6)), (beat/2, (0, 0, 0.3)), (beat, (0, 0, -0.6))], alpha=pulse(beat, 0.35, 0.9), cover=True, lit=0.9)
        # Bank and drift instead of rigid, concentric rings.
        flight = [(period*j/12, (4*math.cos(j*math.pi/6 + band), 4*math.sin(j*math.pi/6 + band), 5*math.sin(j*math.pi/3 + band))) for j in range(13)]
        shell.hang(model, f"Flight{band}", period, PAINTED_MATTER, spin=(0, 0, direction), move=flight, carry=[wings])
    for part, (turn, count, spread, size, seed) in enumerate(((2.3, 9, 20.0, 40.0, 4), (1.7, 7, 12.0, 32.0, 15))):
        model.layer(f"Murk{part}", make_puffs(count, spread, size, seed, squash=0.8, tip=0.7), SMOKE, duration=turn, strength=1.3, tint=(0.19, 0.27, 0.07), cover=True, lit=0.7, haze=True, soft=8.0, alpha=pulse(turn, 0.62, 0.80), spin=(0.0, 0.0, 1.0 - 2.0 * part))
    # A sickly light inside the cloud, so that brown insects still stand out from brown ground.
    model.layer("Glow", make_glow_ball(96.0, 84.0, 0.0), GLOW, duration=0.9, strength=0.42, tint=(0.52, 0.80, 0.16), haze=True, soft=10.0, alpha=pulse(0.9, 0.7, 1.0))
    specks = make_orbiting_sparks(count=60, r_min=8.0, r_max=46.0, y_span=(-28.0, 32.0), size=3.2, color=WHITE, seed=7)
    model.layer("Spores", falling(specks), SPARKS, duration=1.4, strength=2.7, tint=(0.72, 0.96, 0.24), alpha=pulse(1.4, 0.5, 1.0), spin=(0.0, 0.0, 1.0))
    return model.build()


def build_skeletal_storm_mage() -> bytes:
    """A hoodless skeleton under a broken copper crown. An arc closes the
    circuit between its staff forks; the free hand cradles a smaller charge."""
    model = EffectModel("SkeletalStormMage", loop=True)
    retinue_shadow(model, 34, 22)
    bone, ochre, cloth = (218, 208, 182), (194, 133, 70), (53, 52, 94)
    ink, blue = (28, 21, 35), (93, 102, 163)
    legs, trunk, skull, eyes, staff = (Carved() for _ in range(5))
    for side in (-1, 1):
        s = side
        step = s*5
        legs.oval(ink, (10*s, step + 4, 4), (5, 9, 4))
        legs.tube(bone, (10*s, step, 4, 3), (9*s, step + 1, 18, 1.5), (10*s, 3, 34, 3), sides=6)
        legs.tube(bone, (10*s, 3, 33, 4), (8*s, 1, 47, 2.2), (7*s, 0, 61, 4), sides=6)
        legs.tube(ochre, (10*s, step, 8, 3.3), (10*s, step, 13, 3.5), sides=8)
    # A split mantle with uneven panels; leave the spine and ribs exposed.
    for i in range(11):
        theta = 0.61 + i * (math.tau - 1.22) / 10
        x, y = math.sin(theta), math.cos(theta)
        legs.tube(blue if i in (0, 10) else cloth, (17*x, 18*y - 4, 13 + (i*11)%14, 1.1),
                  (16*x, 14*y - 2, 39, 5.7), (10*x, 8*y, 65, 4.8), sides=5)
    legs.oval(ochre, (0, 0, 62), (15, 11, 5))
    legs.hang(model, "Vestments", 2, CLOTH_MATTER)
    trunk.tube(bone, (0, 0, 59, 4), (0, -4, 88, 3), (0, 0, 107, 3.8))
    trunk.tube(ochre, (0, 8, 68, 1.4), (0, 10, 94, 2.5))
    for s in (-1, 1):
        for j in range(6):
            h = 71 + j*4
            width = 10.5 + 4.8*math.sin((j + 0.3)*0.54)
            trunk.tube(bone, (0, -4, h, 1.5), (width*s, -1, h + 0.8, 1.6),
                       (width*s*0.78, 6, h - 1, 1.35), (1.0*s, 9, h - 2.8, 1.05), sides=5)
        trunk.tube(bone, (0, 3, 95, 2.4), (18*s, 0, 96, 3))
        trunk.oval(cloth, (19*s, 0, 94), (8, 9, 6))
        trunk.tube(ochre, (15*s, -1, 99, 4), (21*s, -1, 99, 3), (26*s, -2, 104, 0.4))
        y = 17 if s > 0 else 13
        trunk.tube(bone, (18*s, 0, 94, 3.2), (23*s, 2, 78, 2), (25*s, 4, 77, 3.5))
        for dx in (-1, 1):
            trunk.tube(bone, (25*s + dx, 4, 77, 1.45), (28*s + dx, y, 92, 1.2))
        trunk.oval(bone, (28*s, y, 93), (3, 3.8, 3.5))
        for j in range(4):
            x = 28*s + j*1.45 - 2.2
            trunk.tube(bone, (x, y+1, 93, 0.7), (x, y+3, 96, 0.6), (x, y+1, 98, 0.42), sides=4)
    # Local skull coordinates pivot at the neck.
    skull.oval(bone, (0, 1, 10), (10, 9, 10))
    skull.oval(bone, (0, 4, 3), (7, 6, 4.2))
    skull.oval(ink, (0, 9.4, 3.4), (5, 1.5, 1.6))
    for i in range(-2, 3):
        skull.tube(bone, (1.6*i, 10.9, 4.5, 0.72), (1.6*i, 10.9, 2.4, 0.57), sides=4)
    for s in (-1, 1):
        skull.oval(ink, (4.1*s, 8.5, 10), (3.4, 2, 3.5))
        eyes.oval((92, 188, 255), (4.1*s, 10.4, 10), (1.5, 1, 1.3), sides=6)
        skull.tube(ochre, (0, 10, 14, 1.5), (8*s, 6, 16, 2.4), (10*s, -2, 20, 2), (11*s, -6, 27, 0.45))
    sockets = model.layer("Eyes", eyes.mesh(), GLOW, duration=1.1, strength=3.7, alpha=pulse(1.1, 0.66, 1))
    head = skull.hang(model, "Skull", 4.2, DRY_BONE_MATTER, at=(0, 0, 102), carry=[sockets],
                      sway=[(0, (-0.09, 0, -0.16)), (2.1, (0.08, 0, 0.2)), (4.2, (-0.09, 0, -0.16))])
    staff.tube((107, 75, 47), (-28, 13, 1, 1.55), (-28, 13, 118, 2.0))
    for z in (4, 78, 86, 108, 114):
        staff.tube(ochre, (-28, 13, z, 2.45), (-28, 13, z+2, 2.45))
    for s in (-1, 1):
        staff.tube(ochre, (-28, 13, 113, 2.7), (-28+7*s, 13, 119, 1.8), (-28+5*s, 13, 130, 0.4))
    staff.hang(model, "Staff", 2.2, PAINTED_MATTER)
    orb = model.layer("Palm", make_glow_ball(16, 20, 0), GLOW, duration=0.9, strength=1.5, tint=VOLT,
                      alpha=pulse(0.9, 0.5, 1.0), at=(28, 17, 103))
    trunk.hang(model, "Ribs", 2.6, DRY_BONE_MATTER, carry=[head, orb], move=[(0, (0, 0, 0)), (1.3, (0, 0, 1.2)), (2.6, (0, 0, 0))])
    for i in range(2):
        bolt = make_bolt_path((-33, 13, 128), (-23, 13, 128), 0.31, 59 + i, levels=3)
        length = 0.45 + 0.19*i
        model.layer(f"Arc{i}", make_bolt_ribbon(bolt, 1.4), GLOW, duration=length, strength=3.6, tint=VOLT,
                    alpha=[(0, 0.12), (0.09, 1), (0.14, 0.42), (0.18, 0.95), (length, 0.12)])
    return model.build()


def build_pounce_wolf() -> bytes:
    """Low, staggered stance facing +Y, with bent hocks, long forearms, a
    light underside, lifted hackles and split jaws. Feet stay planted."""
    model = EffectModel("PounceWolf", loop=True)
    retinue_shadow(model, 26, 62, 1)
    fur, sable, ruff, snow = (102, 119, 131), (44, 52, 64), (169, 176, 177), (224, 223, 205)
    black, gum = (22, 22, 31), (114, 45, 53)
    legs, body, head, eyes, tail = (Carved() for _ in range(5))
    for s in (-1, 1):
        # The hock bends back behind the knee. The wrist slopes into the toes.
        for front in (False, True):
            y = 30 + 4*s if front else -27 - 4*s
            x = 8.6*s
            if front:
                legs.tube(fur, (x, 22, 43, 7.7), (x, 15, 29, 4.5), (x, y-6, 10, 2.8), (x, y, 5, 3.6))
                legs.tube(ruff, (x, y-6, 10, 2.9), (x, y, 5, 3.8), sides=6)
            else:
                legs.tube(fur, (x, -24, 42, 9.2), (x, -16, 29, 7), (x, y-6, 18, 3.7), (x, y, 4, 3.5))
                legs.tube(sable, (x, y-6, 19, 2.8), (x, y, 4, 3.7), sides=6)
            legs.oval(ruff, (x, y, 4), (4.8, 6, 3.9))
            for j in (-1, 0, 1):
                legs.oval(fur, (x+2.7*j, y+4, 2.8), (1.9, 3, 2.6), sides=6)
                legs.tube(black, (x+2.7*j, y+6, 3, 0.95), (x+2.7*j, y+8.3, 1.1, 0.16), sides=4)
    legs.hang(model, "Paws", 2, FUR_MATTER)
    body.tube(fur, (0, -37, 40, 3, 4), (0, -28, 41, 13, 12), (0, -9, 40, 11, 10),
              (0, 10, 39, 14, 15), (0, 22, 41, 14, 16), (0, 30, 43, 10, 12), sides=12)
    body.tube(ruff, (0, -9, 34, 7, 4), (0, 13, 29, 10, 6), (0, 25, 33, 11, 9),
              (0, 35, 41, 10, 8), sides=9)
    body.tube(sable, (0, -33, 45, 4, 5), (0, -20, 51, 7, 3), (0, 8, 52, 7, 4), (0, 27, 54, 8, 6), sides=10)
    for s in (-1, 1):
        body.oval(fur, (8*s, -24, 39), (9.3, 13, 13.5))
        body.oval(fur, (8*s, 18, 42), (8, 13, 15))
        for j in range(6):
            y = 29 - j*3.4
            z = 50 - 3.8*(j%3)
            body.tube(ruff if j%2 else sable, (10*s, y, z, 4.2), (15*s, y-5, z+1, 2.9),
                      (17*s, y-12, z-3, 0.24), sides=5)
        for j in range(3):
            body.tube(sable, (4*s, 29-j*5, 53, 4), (5*s, 21-j*5, 63-j, 0.22), sides=5)
    # Local coordinates relative to the neck, not the scene origin.
    head.oval(fur, (0, 8, 1), (11.4, 13.5, 11.2), sides=11)
    head.tube(ruff, (0, 9, 1, 9, 6.5), (0, 19, 0, 6.8, 4.8), (0, 29, -2, 4.6, 3.2))
    head.oval(black, (0, 29, -1), (4.5, 3.4, 3.1))
    head.tube(gum, (0, 12, -4, 7, 4), (0, 24, -7, 4, 1.8))
    head.tube(snow, (0, 10, -7, 7, 3), (0, 24, -10, 4, 2))
    for s in (-1, 1):
        head.tube(sable, (7*s, 4, 6, 5.6, 4.5), (9*s, 2, 14, 3.7, 3.4), (10*s, -1, 22, 0.28), sides=6)
        head.tube(ruff, (7*s, 7, 8, 2.8, 2.1), (9*s, 5, 13, 2.4, 1.8), (10*s, 1, 19, 0.3), sides=5)
        head.tube(sable, (3*s, 20, 4, 1), (7*s, 16, 5, 3.5), (10*s, 10, 7, 1.5))
        eyes.oval((255, 163, 37), (7*s, 17.9, 5), (1.35, 1.7, 1), sides=6)
        head.tube(snow, (5*s, 22, -3, 1.1), (4.9*s, 21, -8, 0.23), sides=5)
        head.tube(snow, (7*s, 13, -3, 4.2), (12*s, 7, -5, 3.6), (14*s, -2, -9, 0.24), sides=6)
    gaze = model.layer("Eyes", eyes.mesh(), GLOW, duration=2.4, strength=2.8, alpha=pulse(2.4, 0.64, 1))
    muzzle = head.hang(model, "Head", 3.2, FUR_MATTER, carry=[gaze], at=(0, 30, 45),
                       sway=[(0, (0.05, 0, -0.16)), (1.2, (-0.09, 0, 0.04)), (1.75, (0.06, 0, 0.16)), (3.2, (0.05, 0, -0.16))])
    tail.tube(sable, (0, 0, 0, 5), (0, -13, -4, 6), (0, -23, -16, 6.5), (2, -32, -20, 4.7))
    tail.tube(ruff, (2, -30, -19, 5.1), (4, -41, -18, 0.3))
    brush = tail.hang(model, "Tail", 1.8, FUR_MATTER, at=(0, -31, 44),
                      sway=[(0, (0, 0, 0.2)), (0.9, (-0.11, 0, -0.32)), (1.8, (0, 0, 0.2))])
    body.hang(model, "Mantle", 1.75, FUR_MATTER, carry=[muzzle, brush],
              move=[(0, (0, 0, 0)), (0.75, (0, -0.5, 1.6)), (1.75, (0, 0, 0))])
    return model.build()


def build_pounce_spirit() -> bytes:
    """The spirit that leaps ahead of the player: a wolf at full stretch whose body is only light at its edges, with its
    coat torn off into streaks behind it. Faces +Y, paws 25 above the origin."""
    model = EffectModel("PounceSpirit", loop=True)
    pale, frost = (206, 224, 255), (0.50, 0.68, 1.0)
    coat, limbs, eyes = Carved(), Carved(), Carved()
    coat.tube(pale, (0, -40, 47, 3), (0, -31, 47, 10, 11), (0, -14, 48, 9.5, 10), (0, 6, 50, 12, 14), (0, 20, 53, 13, 15), (0, 33, 57, 12, 13.5), (0, 43, 61, 10, 10.5), (0, 50, 63, 6, 6), sides=14)
    coat.tube(pale, (0, 40, 63, 6), (0, 49, 65, 9.6, 8.6), (0, 57, 63, 8, 6.8), (0, 66, 60, 5.4, 4.4), (0, 76, 57.5, 4, 3.2), (0, 79, 57, 0.8), sides=12)
    coat.tube(pale, (0, 55, 58, 4), (0, 65, 53, 3, 1.8), (0, 71, 50.5, 0.8), sides=8)
    coat.tube(pale, (0, -37, 49, 4), (0, -52, 53, 5.6), (0, -68, 52, 5), (0, -88, 45, 0.4), sides=9)
    for s in (-1, 1):
        coat.tube(pale, (5.5*s, 47, 70, 3.8), (7*s, 42, 76, 2.6), (7.5*s, 37, 81, 0.4), sides=6)
        limbs.tube(pale, (8*s, 17, 47, 8), (9*s, 33, 40, 4.6), (9*s, 47+4*s, 36, 3), (9*s, 60+5*s, 31, 2.6), (9*s, 69+5*s, 27, 3.6), (9*s, 76+5*s, 26, 1), sides=9)
        limbs.tube(pale, (8*s, -26, 45, 9.4), (9*s, -39, 37, 6), (9*s, -48+3*s, 34, 3.8), (9*s, -63+4*s, 33, 2.8), (9*s, -76+4*s, 27, 3.2), (9*s, -83+4*s, 24, 0.9), sides=9)
        eyes.oval((255, 255, 255), (4.4*s, 60, 66), (1.5, 1.9, 1.2), sides=6)
    # Tufts of coat laid back by the wind break up the smooth outline of the tubes.
    rng = random.Random(7)
    for i in range(64):
        t = (i + rng.random()) / 64
        y, a = 58.0 - 104.0 * t, rng.uniform(-0.35, math.pi + 0.35)
        wide, tall, mid = (12.0, 14.0, 52.0 + 0.16 * y) if y > -30.0 else (6.0, 6.0, 51.0)
        root = (math.cos(a) * wide * 0.82, y, mid + math.sin(a) * tall * 0.82)
        long, spread = rng.uniform(11.0, 21.0), rng.uniform(0.25, 0.5)
        tip = (root[0] + math.cos(a) * long * spread, y - long, root[2] + math.sin(a) * long * spread)
        coat.tube(pale, (*root, 2.6), (*(0.55 * p + 0.45 * q for p, q in zip(root, tip)), 1.7), (*tip, 0.15), sides=4)
    fade = lambda mesh: ([(p, uv, (*c[:3], round(c[3] * min(1.0, max(0.0, (p[1] + 92.0) / 78.0))))) for p, uv, c in mesh[0]], mesh[1])
    model.layer("Coat", fade(coat.mesh()), GLOW, duration=0.7, strength=0.62, tint=frost, rim=True, one_sided=True, alpha=pulse(0.7, 0.82, 1.0))
    model.layer("Limbs", fade(limbs.mesh()), GLOW, duration=0.7, strength=0.58, tint=frost, rim=True, one_sided=True, alpha=pulse(0.7, 0.82, 1.0))
    model.layer("Eyes", eyes.mesh(), GLOW, duration=0.7, strength=3.2, tint=(0.82, 0.92, 1.0), alpha=pulse(0.7, 0.8, 1.0))
    # Each pair of streak sets slides back out of step, so that the flow never restarts all at once.
    for part, (length, seed) in enumerate(((0.36, 5), (0.27, 12))):
        rng = random.Random(seed)
        streaks = []
        for _ in range(15):
            y, a, r = rng.uniform(-46.0, 48.0), rng.random() * math.tau, rng.uniform(9.0, 15.0)
            x, z = math.cos(a) * r, 47.0 + 0.14 * y + math.sin(a) * r
            streaks.append(make_spear((x, y, z), (x * 1.25, y - rng.uniform(34.0, 62.0), z + rng.uniform(-3.0, 5.0)), rng.uniform(2.0, 3.6), full=0.3))
        model.layer(f"Streaks{part}", merged(streaks), GLOW, duration=length, strength=0.42, tint=frost, soft=4.0, alpha=[(0.0, 0.0), (length * 0.25, 1.0), (length, 0.0)],
                    move=[(0.0, (0.0, 14.0, 0.0)), (length, (0.0, -44.0, 0.0))])
    model.layer("Air", shifted(make_glow_ball(80.0, 74.0, 0.0), (0.0, -4.0, 48.0)), GLOW, duration=0.7, strength=0.34, tint=(0.34, 0.50, 1.0), haze=True, soft=12.0, alpha=pulse(0.7, 0.75, 1.0))
    return model.build()


def build_wolf_rise() -> bytes:
    """A wolf steps out of the ground: cold mist wells up, curls once around the spot and a few pale hairs of light rise off
    it. Low enough that the body itself is what the eye goes to. Origin on the floor, radius 60."""
    model = EffectModel("WolfRise", loop=False)
    end, frost = SHOW_SEC["kWolfRiseSec"], (0.56, 0.72, 1.0)
    for part, (seed, first) in enumerate(((5, 0.0), (17, 0.10))):
        puffs = lifted(make_puffs(11, 46.0, 50.0, seed, squash=0.5, tip=0.35, flat=3), 14.0)
        model.layer(f"Mist{part}", puffs, SMOKE, duration=end, strength=1.15, tint=(0.60, 0.68, 0.80), soft=12.0, cover=True, lit=0.8, haze=True,
                    alpha=[(0.0, 0.0), (first + 0.10, 0.75), (0.5, 0.5), (end, 0.0)], spin=(0.0, 0.0, 0.16), scale=[(0.0, 0.35), (first + 0.2, 0.85), (end, 1.2)],
                    move=[(0.0, (0.0, 0.0, -8.0)), (end, (0.0, 0.0, 16.0))])
    add_gusts(model, "Curl", make_gusts(9, 56.0, 9.0, 20.0, 8, turns=(0.20, 0.34), rise=9.0, thin=1.0, play=0.10), tint=frost, strength=1.0, soft=6.0, line=1.0, duration=0.62,
              alpha=[(0.0, 0.0), (0.08, 1.0), (0.32, 0.6), (0.62, 0.0)], spin=(0.0, 0.0, 0.3), scale=[(0.0, 0.45), (0.18, 0.9), (0.62, 1.12)])
    rng = random.Random(9)
    wisps = []
    for i in range(12):
        a, r, low = (i + rng.random()) / 12.0 * math.tau, rng.uniform(14.0, 44.0), rng.uniform(0.0, 22.0)
        x, y = math.cos(a) * r, math.sin(a) * r
        wisps.append(make_spear((x, y, low), (x * 1.08, y * 1.08, low + rng.uniform(26.0, 48.0)), rng.uniform(4.0, 7.0), full=0.4))
    model.layer("Wisps", merged(wisps), GLOW, duration=0.8, strength=0.30, tint=frost, soft=4.0, alpha=[(0.0, 0.0), (0.10, 1.0), (0.4, 0.6), (0.8, 0.0)], move=[(0.0, (0.0, 0.0, -16.0)), (0.8, (0.0, 0.0, 46.0))])
    model.layer("Light", raised(make_glow_ball(120.0, 70.0, 0.0), 18.0), GLOW, duration=0.6, strength=0.55, tint=(0.40, 0.56, 1.0), haze=True, soft=14.0, alpha=[(0.0, 0.0), (0.06, 1.0), (0.25, 0.5), (0.6, 0.0)])
    return build_show(model, "kWolfRiseSec")


def build_pain_offering_spike() -> bytes:
    """Four hooked thorns descend toward a red pulse along an ivory spine.
    The inward hooks and dark centre distinguish it from Soul Offering."""
    model = EffectModel("PainOfferingSpike", loop=True)
    retinue_shadow(model, 47, 47)
    ivory, dried, red = (222, 205, 179), (93, 45, 54), (247, 50, 27)
    stake, veins = Carved(), Carved()
    stake.tube(dried, (0, 0, -7, 15), (0, 0, 19, 12), (0, 0, 57, 7), (0, 0, 94, 6), (0, 0, 125, 0.6))
    for j in range(4):
        a = j*math.pi/2 + 0.34
        x, y = math.cos(a), math.sin(a)
        h = 68 + (j%2)*18
        stake.tube(ivory, (14*x, 14*y, -3, 6), (10*x, 10*y, 27, 5), (5*x, 5*y, 88, 3.1),
                   (2*x, 2*y, 112, 2), (0, 0, 126, 0.26), sides=6)
        stake.tube(ivory, (7*x, 7*y, h, 5.8), (20*x, 20*y, h-9, 4.6), (26*x, 26*y, h-25, 3.1),
                   (21*x, 21*y, h-37, 1.9), (14*x, 14*y, h-43, 0.2), sides=6)
        veins.tube(red, (10*x, 10*y, h, 1.4), (21*x, 21*y, h-7, 1.4),
                   (29*x, 29*y, h-25, 1.0), (21*x, 21*y, h-40, 0.22), sides=5)
        stake.tube(dried, (19*x, 19*y, -4, 8), (28*x, 28*y, 19, 4), (36*x, 36*y, 32, 0.3), sides=5)
    for j in range(8):
        h = 25 + 9*j
        stake.oval(dried, (0, 0, h), (16-j, 16-j, 3.9))
        veins.oval(red, (0, 0, h+1.6), (16-j, 16-j, 1.9))
    stake.hang(model, "Hooks", 2, PAINTED_MATTER)
    beat = [(0, 0.38), (0.09, 1), (0.18, 0.61), (0.28, 0.92), (0.8, 0.41), (1.45, 0.38)]
    model.layer("Veins", veins.mesh(), GLOW, duration=1.45, strength=2.8, alpha=beat)
    model.layer("Heart", make_glow_ball(72, 102, 51), GLOW, duration=1.45, strength=0.65,
                tint=(1, 0.09, 0.04), alpha=beat, soft=9)
    model.layer("Blood", make_ground_disc(39, 0.9, 1.4, 225, 73, segments=40, wobble=0.12), SWIRL, duration=4, strength=1.1,
                tint=(0.79, 0.045, 0.09), spin=(0, 0, -1), alpha=pulse(4, 0.43, 0.76), soft=1)
    return model.build()


def build_forge_hammer() -> bytes:
    """A broad steel face with a hot bevel, two straps and an ash haft.
    Plant the impact face on the ground to leave the handle visible."""
    model = EffectModel("ForgeHammer", loop=True)
    iron, basalt, brass = (92, 90, 95), (46, 40, 39), (112, 84, 58)
    metal, hot = Carved(), Carved()
    metal.tube(iron, (-24, 0, 12, 13), (-20, 0, 12, 16), (-10, 0, 12, 14.2),
               (10, 0, 12, 14.2), (20, 0, 12, 16), (24, 0, 12, 13), sides=4, phase=math.pi/4)
    for s in (-1, 1):
        for d in (8, 18):
            metal.tube(brass, (d*s, 0, 12, 16.6), ((d+2)*s, 0, 12, 16.6), sides=4, phase=math.pi/4)
        hot.tube((255, 95, 14), (20.4*s, 0, 12, 16.1), (22.5*s, 0, 12, 14.7), sides=4, phase=math.pi/4)
    metal.tube(basalt, (0, 0, 20, 4.5), (0, -7, 75, 3.5), (0, -8, 84, 4.3), sides=9)
    for z in (24, 30, 51, 72, 81):
        y = -(z-20)/8
        metal.tube(brass, (0, y, z, 4.9), (0, y-0.35, z+2.8, 4.9))
    # Dark binding at the socket, alternating leather wraps and a flared cap.
    metal.tube((67, 72, 79), (0, 0, 19, 7.3), (0, -0.7, 26, 6.2), (0, -1.8, 35, 4.9), sides=8)
    metal.tube(iron, (0, -7.8, 80, 5.1), (0, -8.25, 84, 6.5), (0, -8.7, 88, 4.4), sides=8)
    for i in range(10):
        z = 39 + i * 3.38
        y = -(z - 20) / 8
        leather = (117, 69, 46) if i % 3 else (90, 51, 38)
        metal.tube(leather, (0, y, z, 4.28), (0, y - 0.21, z + 1.7, 4.52),
                   (0, y - 0.37, z + 2.98, 4.2), sides=8, phase=0.05*i)
    # A plain boss on both cheeks: all the light of the hammer is in its two striking faces.
    for s in (-1, 1):
        metal.tube((51, 51, 64), (0, s*9, 12, 8.3), (0, s*11.6, 12, 8.8),
                   (0, s*12.6, 12, 7.9), sides=8, phase=math.pi/8)
        metal.tube(brass, (0, s*12.5, 12, 7.6), (0, s*13.3, 12, 7.1), sides=8, phase=math.pi/8)
        metal.tube(basalt, (0, s*13.2, 12, 6.4), (0, s*13.5, 12, 6), sides=8, phase=math.pi/8)
        for side in (-1, 1):
            for height in (6, 18):
                metal.tube(brass, (side*14, s*10.3, height, 1.6),
                           (side*14, s*11.8, height, 1.2), sides=6)
    metal.hang(model, "Anvil", 2, STEEL_MATTER)
    model.layer("Seams", hot.mesh(), GLOW, duration=1.3, strength=2.0, alpha=pulse(1.3, 0.61, 1))
    model.layer("Heat", make_glow_ball(74, 50, 14), GLOW, duration=1.3, strength=0.45,
                tint=EMBER, alpha=pulse(1.3, 0.5, 0.92))
    return model.build()


def build_earthen_pillar() -> bytes:
    """Strata thrust up at different angles from a fan of loose chips."""
    model = EffectModel("EarthenPillar", loop=True)
    retinue_shadow(model, 50, 50)
    shale, seam = Carved(), Carved()
    # Split planes and different crown heights keep a group of pillars readable
    # from above. The light sits in the fractures, below the overhanging lips.
    def facet(batch, tone, a, b, c):
        n = cross3(tuple(q-p for p, q in zip(a, b)), tuple(q-p for p, q in zip(a, c)))
        paint = shade(tone, n)
        start = len(batch.vertices)
        batch.vertices.extend((point, FLAT, paint) for point in (a, b, c))
        batch.triangles.append((start, start + 1, start + 2))

    def ledge(index, foot, lean, height, width, depth, breaks):
        # The same six corners follow a block through adjacent fractured surfaces.
        # Radii vary across the strata, while each fracture shares exactly one rim.
        bearing = 2.37 * index
        cs, sn = math.cos(bearing), math.sin(bearing)
        rim = []
        for j, (u, v) in enumerate(((1, 0.4), (0.22, 1), (-0.78, 0.78), (-1, -0.4), (-0.3, -1), (0.86, -0.63))):
            x, y = width*u, depth*v
            rim.append((cs*x-sn*y, sn*x+cs*y, math.sin(index*2.17+j*4.16)))

        def section(level, radius, off=0.0):
            result = []
            for j, (dx, dy, rough) in enumerate(rim):
                # A sloping fracture line that zigzags from one face to the next.
                lift = (0.43*dx - 0.29*dy + width*0.24*rough) * min(1, level*4)
                k = radius * (1 + 0.13*math.sin(4*level + 2.8*j + index))
                result.append((foot[0] + lean[0]*level + dx*k, foot[1] + lean[1]*level + dy*k,
                               -6 + level*height + lift + off))
            return result

        def connect(batch, a, b, tone):
            for j in range(len(rim)):
                facet(batch, tone, a[j-1], a[j], b[j])
                facet(batch, tone, a[j-1], b[j], b[j-1])

        tones = ((126, 99, 83), (88, 74, 70), (162, 122, 90), (108, 94, 88))
        cut = section(0.0, 1.15)
        for j in range(1, len(rim)-1):
            facet(shale, tones[1], cut[0], cut[j+1], cut[j])
        for j, level in enumerate(breaks):
            radius = 1.0 - 0.26*level
            lip = section(level, radius, -2.4)
            split = section(level, radius*0.87, -0.68)
            glow = section(level, radius*0.90, 0.85)
            cap = section(level, radius*1.09, 2.15)
            connect(shale, cut, lip, tones[(index+j) % 4])
            connect(shale, lip, split, tones[2])
            connect(seam, split, glow, (255, 122, 29))
            connect(shale, glow, cap, (72, 43, 38))
            cut = cap
        top = section(0.98, 0.65)
        crown = section(1.0, 0.5, 1.0)
        connect(shale, cut, top, tones[(index+len(breaks)) % 4])
        connect(shale, top, crown, (182, 145, 109))
        for j in range(1, len(rim)-1):
            facet(shale, (170, 133, 94), crown[0], crown[j], crown[j+1])

    ledge(0, (0, 1), (-11, 5), 103, 20, 12, (0.28, 0.59, 0.78))
    ledge(1, (14, -3), (10, -14), 73, 12, 10, (0.36, 0.71))
    ledge(2, (7, 13), (22, 12), 54, 14, 9, (0.47,))
    ledge(3, (-11, -6), (-22, -8), 55, 13, 11, (0.55,))
    ledge(4, (-6, 13), (-8, 9), 65, 14, 10, (0.32, 0.73))
    ledge(5, (17, 5), (14, 6), 28, 14, 7, ())
    ledge(6, (2, -17), (4, -18), 39, 12, 9, (0.52,))
    ledge(7, (-16, 7), (-20, 14), 30, 10, 7, ())
    shale.hang(model, "Strata", 2, STONE_MATTER)
    model.layer("Cracks", seam.mesh(), GLOW, duration=2.1, strength=1.65, alpha=pulse(2.1, 0.4, 0.84))
    model.body("Rubble", make_chips(19, 15, 42, 4.1, (131, 109, 87), 39, stretch=1.3, dark=(61, 55, 47)), STONE_MATTER, duration=2.1)
    return model.build()


# ---------------------------------------------------------------------------
# Sword, dagger, mace, bow, curse and spirit skills
# ---------------------------------------------------------------------------
# Every skill has its own outline as well as its own colour, so that they stay apart in a crowded fight. The times follow the PoE2
# effect definitions, the shapes are ours. Models that point somewhere point along +Y. Blood, sand, earth and smoke take the light
# of the scene; only edges, sparks and magic glow.
GORE = (0.52, 0.035, 0.03)
GORE_MIST = (0.40, 0.030, 0.026)
CRIMSON = (1.0, 0.13, 0.09)
SAND = (0.98, 0.76, 0.44)
SAND_DUST = (0.70, 0.56, 0.38)
SHADE = (0.15, 0.19, 0.17)
CORONA = (0.32, 0.76, 0.50)
# The light of a sword skill: white with a breath of gold in the cut itself, pale gold where it thins out.
BLADE_LIGHT = (1.0, 0.91, 0.76)
BLADE_EDGE = (1.0, 0.76, 0.52)
# The light of a shadow skill: emerald, and a pale green white in the cut itself.
NIGHT = (0.24, 0.80, 0.46)
NIGHT_LIGHT = (0.84, 1.0, 0.80)
DREAD = (0.62, 0.24, 1.0)
WHISPER = (0.55, 0.32, 0.92)
ACID = (0.74, 0.86, 0.34)
TO_Y = (-math.pi * 0.5, 0.0, 0.0)  # Turns a mesh built round +Z so that it runs along +Y.


def tipped_over(mesh: Mesh, angles: Sequence[float] = TO_Y) -> Mesh:
    turn = rot_matrix_xyz(*angles)
    return [(tuple(sum(turn[3 * r + c] * p[c] for c in range(3)) for r in range(3)), uv, c4) for p, uv, c4 in mesh[0]], mesh[1]


def shifted(mesh: Mesh, by: Sequence[float]) -> Mesh:
    return [(tuple(a + b for a, b in zip(p, by)), uv, c) for p, uv, c in mesh[0]], mesh[1]


def cone_directions(count: int, spread: float, seed: int, *, lift: float = 0.0) -> list[tuple[float, float, float]]:
    """Directions round +Y, up to spread radians away from it. lift raises them all."""
    found = []
    for i in range(count):
        a, off = i * 2.3999632297 + seed, spread * math.sqrt((i + 0.5) / count)
        found.append(normalize3((math.sin(off) * math.cos(a), math.cos(off), math.sin(off) * math.sin(a) + lift)))
    return found


def make_flung(directions: Sequence[tuple[float, float, float]], start: float, length: float, width: float, seed: int, *, cells: tuple[int, int] = (1, 1),
               tall: bool = False, near: int = 255, far: int = 255) -> Mesh:
    """Cards thrown along directions, each turned about its own path. cells are the columns and rows of the texture; tall ones grow along V."""
    rng = random.Random(seed)
    meshes = []
    for d in directions:
        size, roll = rng.uniform(0.55, 1.0), rng.uniform(0.0, math.pi)
        side = normalize3(cross3(d, (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)))
        up = cross3(side, d)
        across = tuple((side[k] * math.cos(roll) + up[k] * math.sin(roll)) * width * size * 0.5 for k in range(3))
        half, u, v = length * size * 0.5, rng.randrange(cells[0]) / cells[0], rng.randrange(cells[1]) / cells[1]
        du, dv = 1.0 / cells[0], 1.0 / cells[1]
        middle, reach = tuple(c * (start * rng.uniform(0.7, 1.0) + half) for c in d), tuple(c * half for c in d)
        cell = (u + 0.03 * du, v + 0.03 * dv, u + 0.97 * du, v + 0.97 * dv)
        meshes.append(make_card(middle, across, tuple(-c for c in reach), cell) if tall else make_card(middle, reach, across, cell, near, far))
    return merged(meshes)


def make_cone_sparks(count: int, spread: float, r_min: float, r_max: float, length: float, width: float, seed: int, *, lift: float = 0.0) -> Mesh:
    """Streaks flying out round +Y, on two crossed cards each."""
    rng = random.Random(seed)
    meshes = []
    for d in cone_directions(count, spread, seed, lift=lift):
        side = normalize3(cross3(d, (0.0, 0.0, 1.0)))
        r, half, wide = rng.uniform(r_min, r_max), length * rng.uniform(0.4, 1.0) * 0.5, width * rng.uniform(0.6, 1.2) * 0.5
        for across in (side, cross3(side, d)):
            meshes.append(make_card(tuple(c * r for c in d), tuple(c * half for c in d), tuple(c * wide for c in across), (0.02, 0.02, 0.48, 0.48)))
    return merged(meshes)


def make_crescent(radius: float, width: float, middle: float, turns: float, *, tall: float = 0.0, level: float = 1.0, front: float = 1.6, steps: int = 40,
                  grain: tuple[float, float, float, float] | None = None) -> Mesh:
    """The path of a blade round +Z: a hard outer edge that thins out inwards and towards both ends, fullest near its front.

    middle and turns are turns from +X. tall adds a band standing on the edge, so that the cut also shows from the side.
    grain = (u0, u1, v0, tiles) lays a texture whose grain runs along V into it.
    """
    parts = [((0.05, 0.0, 0.0), (0.0, 0.0, 1.0), (-0.30, 0.0, 0.55), (-1.0, 0.0, 0.0))]
    if tall:
        parts.append(((0.0, -1.0, 0.0), (0.0, 0.0, 0.8), (0.0, 1.0, 0.0)))
    verts, tris = [], []
    for rows in parts:
        first, n = len(verts), len(rows)
        for i in range(steps + 1):
            k = i / steps
            a, full = (middle + turns * (k - 0.5)) * math.tau, max(0.0, math.sin(math.pi * k ** front)) ** 0.8
            for j, (inward, up, shown) in enumerate(rows):
                r = radius + width * inward * full
                uv = FLAT if grain is None else (grain[0] + (grain[1] - grain[0]) * j / (n - 1), grain[2] + grain[3] * k)
                verts.append(((math.cos(a) * r, math.sin(a) * r, up * tall * full), uv, (255, 255, 255, round(255 * level * shown * full ** 0.6))))
        for i in range(steps):
            for j in range(n - 1):
                p = first + i * n + j
                tris += [(p, p + 1, p + n + 1), (p, p + n + 1, p + n)]
    return verts, tris


def make_spear(start: Sequence[float], end: Sequence[float], width: float, *, full: float = 0.7, level: float = 1.0, steps: int = 12,
               bow: Sequence[float] = (0.0, 0.0, 0.0)) -> Mesh:
    """A beam that swells from a point to its widest at full and closes to a point again, on two crossed ribbons. bow is how far its middle bends aside."""
    axis = normalize3(tuple(b - a for a, b in zip(start, end)))
    side = normalize3(cross3(axis, (0.0, 0.0, 1.0) if abs(axis[2]) < 0.9 else (1.0, 0.0, 0.0)))
    verts, tris = [], []
    for across in (side, cross3(side, axis)):
        first = len(verts)
        for i in range(steps + 1):
            k = i / steps
            size = (k / full) ** 0.8 if k < full else ((1.0 - k) / (1.0 - full)) ** 0.7
            at = tuple(a + (b - a) * k + c * 4.0 * k * (1.0 - k) for a, b, c in zip(start, end, bow))
            for s in (-1.0, 0.0, 1.0):
                verts.append((tuple(at[j] + across[j] * s * width * 0.5 * size for j in range(3)), FLAT, (255, 255, 255, 0 if s else round(255 * level * min(1.0, k * 3.0)))))
        for i in range(steps):
            for j in range(2):
                p = first + i * 3 + j
                tris += [(p, p + 1, p + 4), (p, p + 4, p + 3)]
    return verts, tris


def make_plumes(stems: Sequence[tuple[Sequence[float], Sequence[float], float, float]]) -> Mesh:
    """Jets of vapour, given as (foot, way, length, width): a puff of smoke drawn out along the way, on two crossed cards, with nothing sharp at either end."""
    meshes = []
    for foot, way, long, wide in stems:
        side = normalize3(cross3(way, (0.0, 0.0, 1.0) if abs(way[2]) < 0.9 else (1.0, 0.0, 0.0)))
        for across in (side, cross3(way, side)):
            verts, tris = [], []
            for row, (along, width, level) in enumerate(((0.0, 0.50, 0.0), (0.16, 0.80, 0.9), (0.45, 1.0, 1.0), (0.74, 0.95, 0.5), (1.0, 0.75, 0.0))):
                for s, u in ((-0.5, 0.0), (0.5, 1.0)):
                    verts.append((tuple(foot[k] + way[k] * long * along + across[k] * s * wide * width for k in range(3)), (u, 1.0 - along), (255, 255, 255, round(255 * level))))
                if row:
                    a = 2 * row - 2
                    tris += [(a, a + 1, a + 2), (a + 1, a + 3, a + 2)]
            meshes.append((verts, tris))
    return merged(meshes)


def make_ring(inner: float, outer: float, z: float, rough: float, *, segments: int = 56) -> Mesh:
    """A soft flat ring that takes its shape from the corners alone."""
    ring = make_expanding_ring(inner, outer, segments=segments, z_height=z, jagged_outer=rough, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0))
    return [(p, FLAT, c) for p, _, c in ring[0]], ring[1]


def make_dagger(at: Sequence[float], aim: tuple[float, float, float], size: float) -> Mesh:
    """A short straight blade with a dark grip, point along aim."""
    bright, dark = (232, 238, 250), (96, 102, 118)
    point = lambda along: tuple(a + d * along * size for a, d in zip(at, aim))
    return merged([make_beam(point(-0.02), point(0.72), ((0.0, 0.095 * size, dark), (0.04, 0.10 * size, bright), (0.70, 0.075 * size, bright), (1.0, 0.0, bright)), 4),
                   make_beam(point(-0.06), point(0.0), ((0.0, 0.17 * size, dark), (1.0, 0.17 * size, dark)), 4),
                   make_beam(point(-0.34), point(-0.06), ((0.0, 0.05 * size, (70, 52, 40)), (1.0, 0.045 * size, (84, 62, 46))), 5)])


def make_fine_cuts(count: int, radius: float, middle: float, turns: float, *, width: float = 1.8, depth: float = 27.0, seed: int = 3) -> Mesh:
    """The thin lines inside the path of a blade, each one shorter and paler than the one outside it."""
    cuts = []
    for i, (_, r, e) in enumerate(scatter(count, seed)):
        k = (i + 0.5 * e) / count
        cuts.append(tinted(make_crescent(radius - 5.0 - depth * k, width * (1.15 - 0.5 * k), middle + 0.03 * (r - 0.5), turns * (0.95 - 0.45 * k)), *(0.9 - 0.5 * k,) * 3))
    return merged(cuts)


def build_eviscerate() -> bytes:
    """One cut of Eviscerate round the player, laid flat: the runtime tips it to the stance the player lands in. A crescent of white gold wider than the player is tall, filled with light behind the edge, is gone before the cut after next. A hair-thin trace and a few sparks hang on, so that a chain weaves a web of gold lines."""
    model = EffectModel("Eviscerate", loop=False)
    end = SHOW_SEC["kEviscerateSec"]
    model.layer("Edge", merged([make_crescent(138.0, 11.0, 0.25, 0.70, tall=3.4), make_fine_cuts(6, 138.0, 0.25, 0.66, width=2.8, depth=44.0)]), GLOW, duration=0.21, strength=2.9, tint=BLADE_LIGHT, spin=(0.0, 0.0, 0.05),
                alpha=[(0.0, 0.7), (0.015, 1.0), (0.09, 0.8), (0.21, 0.0)])
    model.layer("Body", make_crescent(136.0, 58.0, 0.27, 0.60, front=1.9), GLOW, duration=0.17, strength=0.95, tint=BLADE_EDGE, soft=6.0, spin=(0.0, 0.0, 0.05),
                alpha=[(0.0, 0.5), (0.015, 1.0), (0.07, 0.6), (0.17, 0.0)])
    model.layer("Sheen", make_crescent(137.0, 84.0, 0.25, 0.68, grain=(0.05, 0.60, 0.0, 2.2)), SWIRL, duration=0.34, strength=1.7, tint=BLADE_EDGE, soft=6.0, spin=(0.0, 0.0, 0.07),
                alpha=[(0.0, 0.4), (0.02, 1.0), (0.12, 0.55), (0.34, 0.0)])
    model.layer("Trace", make_crescent(140.0, 3.4, 0.25, 0.60, tall=1.6), GLOW, duration=end, strength=1.4, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.08, 0.2), (0.17, 0.9), (0.36, 0.5), (end, 0.0)])
    model.layer("Sparks", make_cone_sparks(20, 1.9, 70.0, 158.0, 7.4, 2.4, 7, lift=0.15), SPARKS, duration=0.5, strength=2.5, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.02, 1.0), (0.24, 0.7), (0.5, 0.0)],
                scale=[(0.0, 0.66), (0.14, 0.98), (0.5, 1.14)], move=[(0.0, (0.0, 0.0, 0.0)), (0.5, (0.0, 0.0, -18.0))])
    return build_show(model, "kEviscerateSec")


def build_engage_riposte() -> bytes:
    """The answer to a blocked blow: a golden thrust along +Y whose air bursts in rings to radius 100. Origin at the point of contact, chest high."""
    model = EffectModel("EngageRiposte", loop=False)
    end, gold = SHOW_SEC["kEngageRiposteSec"], (1.0, 0.80, 0.40)
    model.layer("Thrust", merged([make_spear((0.0, -84.0, 0.0), (0.0, 116.0, 0.0), 13.0), tinted(make_spear((0.0, -70.0, 0.0), (0.0, 104.0, 0.0), 44.0), 0.28, 0.24, 0.16)]), GLOW,
                duration=0.21, strength=2.6, tint=paled(gold, 0.55), alpha=[(0.0, 1.0), (0.05, 1.0), (0.12, 0.45), (0.21, 0.0)], move=[(0.0, (0.0, -22.0, 0.0)), (0.05, (0.0, 0.0, 0.0)), (0.21, (0.0, 10.0, 0.0))])
    model.layer("Flash", merged([make_star(17, 66.0, 4.4, 9), make_glow_ball(64.0, 64.0, 0.0)]), GLOW, duration=0.20, strength=1.7, tint=paled(gold, 0.45), soft=6.0,
                alpha=[(0.0, 0.8), (0.03, 1.0), (0.09, 0.5), (0.20, 0.0)], scale=[(0.0, 0.5), (0.04, 1.0), (0.20, 1.15)])
    for part, (at, wide, last, level, seed) in enumerate(((-26.0, 34.0, 0.30, 1.0, 4), (12.0, 58.0, 0.38, 0.9, 11), (52.0, 84.0, 0.46, 0.75, 19))):
        lines, air = make_gusts(5, wide, 0.0, 22.0, seed, turns=(0.16, 0.30), rise=5.0, thin=0.8, play=0.10, flare=-9.0)
        begin = 0.012 * part
        add_gusts(model, f"Ring{part}", (tipped_over(lines), tipped_over(air)), tint=paled(gold, 0.35), strength=1.5 * level, soft=6.0, line=0.8, duration=last,
                  alpha=[(0.0, 0.0), (begin + 0.02, 1.0), (last * 0.45, 0.6), (last, 0.0)], scale=[(0.0, 0.25), (0.08 + begin, 0.86), (last, 1.06)],
                  move=[(0.0, (0.0, at - 34.0, 0.0)), (0.09, (0.0, at, 0.0)), (last, (0.0, at + 12.0, 0.0))])
    add_gusts(model, "Wave", make_gusts(9, 96.0, 0.0, 26.0, 7, turns=(0.12, 0.22), rise=7.0, thin=0.8, play=0.10), tint=STEEL, strength=1.1, soft=6.0, line=0.6, duration=0.44,
              alpha=[(0.0, 0.0), (0.03, 1.0), (0.18, 0.6), (0.44, 0.0)], scale=[(0.0, 0.14), (0.08, 0.66), (0.18, 0.94), (0.44, 1.05)], spin=(0.0, 0.0, 0.05))
    model.layer("Sparks", make_cone_sparks(34, 1.0, 30.0, 122.0, 22.0, 2.6, 6, lift=0.08), SPARKS, duration=0.44, strength=3.4, tint=gold,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.18, 0.8), (0.44, 0.0)], scale=[(0.0, 0.20), (0.07, 0.72), (0.18, 1.0), (0.44, 1.14)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.18, (0.0, 0.0, 0.0)), (0.44, (0.0, 0.0, -15.0))])
    model.layer("Embers", make_cone_sparks(20, 1.5, 34.0, 100.0, 4.0, 2.4, 14, lift=0.4), SPARKS, duration=end, strength=3.0, tint=paled(gold, 0.1),
                alpha=[(0.0, 0.0), (0.06, 1.0), (0.6, 0.8), (end, 0.0)], scale=[(0.0, 0.2), (0.14, 0.86), (end, 1.12)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.22, (0.0, 0.0, 9.0)), (end, (0.0, 0.0, -56.0))])
    model.layer("Dust", raised(make_puffs(10, 58.0, 54.0, 5, squash=0.42, tip=0.3, flat=4), -52.0), SMOKE, duration=end, strength=1.3, tint=(0.60, 0.54, 0.46), soft=10.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.07, 0.50), (0.4, 0.34), (end, 0.0)], scale=[(0.0, 0.62), (0.2, 0.96), (end, 1.15)])
    return build_show(model, "kEngageRiposteSec")


def build_sand_disc() -> bytes:
    """Sandblast while it turns: a low disc of driven sand of radius 100 round the player. Origin on the floor. It stays below the eyes."""
    model = EffectModel("SandDisc", loop=True)
    floor = make_ragged_disc(101.0, 2.0, 4.6, 5, spokes=72, reach=0.20, middle=0.20, uneven=0.55)
    model.layer("Floor", floor, FROST_GRAIN, duration=1.9, strength=1.7, tint=SAND, cover=True, lit=0.85, alpha=[(0.0, 0.85), (1.9, 0.85)], spin=(0.0, 0.0, 1.0))
    for part, (turn, z, radius, level, seed) in enumerate(((0.52, 9.0, 99.0, 1.0, 4), (0.68, 24.0, 90.0, 0.85, 9), (0.44, 42.0, 97.0, 0.65, 15))):
        lines, air = make_gusts(5, radius, z, 32.0, seed, turns=(0.22, 0.46), rise=8.0, thin=0.7, play=0.42, flare=9.0)
        add_gusts(model, f"Air{part}", (turned_in(lines), turned_in(air)), tint=SAND, strength=0.72 * level, soft=8.0, line=0.35, one_sided=True, duration=turn,
                  alpha=[(0.0, 1.0), (turn, 1.0)], spin=(0.0, 0.0, 1.0))
    for part, turn in enumerate((0.95, 1.30)):
        puffs = lifted(make_puffs(15, 90.0, 54.0, 4 + 9 * part, squash=0.46, tip=0.3, flat=5), 15.0)
        model.layer(f"Dust{part}", puffs, SMOKE, duration=turn, strength=1.7, tint=SAND_DUST, soft=12.0, cover=True, lit=0.85, haze=True,
                    alpha=[(0.0, 0.0), (turn * 0.3, 0.85), (turn * 0.65, 0.72), (turn, 0.0)], spin=(0.0, 0.0, 0.70), scale=[(0.0, 0.74), (turn, 1.08)],
                    move=[(0.0, (0.0, 0.0, -3.0)), (turn, (0.0, 0.0, 9.0))])
    for part, (turn, count, low, high, seed) in enumerate(((0.50, 46, 4.0, 40.0, 8), (0.72, 34, 14.0, 62.0, 21))):
        streaks = merged([make_sweep(((r - 0.9, z), (r, z), (r + 0.9, z)), a / math.tau, -(0.02 + 0.045 * e), head=0.0, power=1.0, steps=4)
                          for (a, k, e) in scatter(count, seed) for r, z in ((44.0 + 56.0 * k, low + (high - low) * ((a * 7.3) % 1.0)),)])
        model.layer(f"Grit{part}", streaks, GLOW, duration=turn, strength=1.5, tint=paled(SAND, 0.25), alpha=[(0.0, 0.8), (turn, 0.8)], spin=(0.0, 0.0, 1.0))
    return model.build()


def build_sand_burst() -> bytes:
    """Sandblast let go: the sand flies out to radius 100 and settles."""
    model = EffectModel("SandBurst", loop=False)
    end = SHOW_SEC["kSandBurstSec"]
    grow_out = [(0.0, 0.32), (0.08, 0.76), (0.20, 1.0), (end, 1.12)]
    for part, (z, last, level, seed) in enumerate(((10.0, 0.50, 1.0, 6), (30.0, 0.62, 0.8, 15), (54.0, 0.46, 0.55, 23))):
        add_gusts(model, f"Air{part}", make_gusts(9, 98.0, z, 36.0, seed, turns=(0.16, 0.28), rise=8.0, thin=0.8, play=0.16, flare=12.0), tint=SAND, strength=1.35 * level, soft=8.0, line=0.5, duration=last,
                  alpha=[(0.0, 0.0), (0.03, 1.0), (last * 0.45, 0.6), (last, 0.0)], scale=[(0.0, 0.30), (0.08, 0.76), (last, 1.05)], spin=(0.0, 0.0, 0.34))
    for part, (count, size, last, seed) in enumerate(((15, 62.0, end, 4), (12, 50.0, 0.9, 17))):
        model.layer(f"Dust{part}", lifted(make_puffs(count, 84.0, size, seed, squash=0.55, tip=0.35, flat=5), 18.0 + 14.0 * part), SMOKE, duration=last, strength=1.7, tint=SAND_DUST, soft=12.0,
                    cover=True, lit=0.85, haze=True, alpha=[(0.0, 0.0), (0.05, 0.85), (0.35, 0.60), (last, 0.0)], scale=[(0.0, 0.34), (0.10, 0.80), (0.26, 1.0), (last, 1.18)], spin=(0.0, 0.0, 0.10))
    model.layer("Fan", make_splash_crown(26, 92.0, 40.0, 0.9, 5), SPLASH, duration=0.42, strength=1.3, tint=SAND, soft=4.0, cover=True, lit=0.8, haze=True,
                alpha=[(0.0, 0.0), (0.03, 0.9), (0.18, 0.8), (0.42, 0.0)], scale=[(0.0, 0.32), (0.08, 0.76), (0.20, 1.0), (0.42, 1.08)])
    grit = make_spark_debris_cloud(56, 24.0, 112.0, 5.0, 70.0, 8.0, 1.9, WHITE, WHITE, 8)
    model.layer("Grit", grit, SPARKS, duration=0.95, strength=1.7, tint=paled(SAND, 0.15), alpha=[(0.0, 0.0), (0.03, 1.0), (0.4, 0.8), (0.95, 0.0)], scale=grow_out[:3] + [(0.95, 1.10)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 6.0)), (0.95, (0.0, 0.0, -48.0))])
    return build_show(model, "kSandBurstSec")


def build_shock_awe() -> bytes:
    """Shock and Awe taken up: lightning runs down the sword into the body and out over the floor. Origin in the chest, the floor is 78 below."""
    model = EffectModel("ShockAwe", loop=False)
    end, hit = SHOW_SEC["kShockAweSec"], 0.06
    main = make_bolt_path((14.0, -6.0, 190.0), (0.0, 0.0, 6.0), 0.05, 5, levels=6)
    second = make_bolt_path((-22.0, 10.0, 170.0), (3.0, 2.0, 0.0), 0.07, 17, levels=6)
    keys = [(0.0, 0.6), (hit, 1.0), (0.10, 0.30), (0.14, 0.9), (0.20, 0.35), (0.30, 0.0)]
    model.layer("Bolt", merged([make_bolt_ribbon(main, 7.0, fade_in=0.2), tinted(make_bolt_ribbon(main[::2], 30.0, fade_in=0.2), 0.20, 0.19, 0.30),
                                make_bolt_branches(main, 5, 60.0, 3.0, 5)]), GLOW, duration=0.30, strength=2.6, tint=PALE_VOLT, alpha=keys)
    model.layer("Late", merged([make_bolt_ribbon(second, 4.4, fade_in=0.2), tinted(make_bolt_ribbon(second[::2], 18.0, fade_in=0.2), 0.18, 0.17, 0.27)]), GLOW, duration=0.42, strength=2.2, tint=ARC_VOLT,
                alpha=[(0.0, 0.0), (0.09, 0.0), (0.11, 1.0), (0.17, 0.3), (0.24, 0.8), (0.30, 0.2), (0.34, 0.5), (0.42, 0.0)])
    model.layer("Core", make_glow_ball(110.0, 110.0, 0.0), GLOW, duration=0.34, strength=1.3, tint=PALE_VOLT, soft=16.0, haze=True,
                alpha=[(0.0, 0.2), (hit, 1.0), (0.13, 0.45), (0.17, 0.7), (0.34, 0.0)], scale=[(0.0, 0.4), (hit, 1.0), (0.34, 0.8)])
    for part, (seed, windows) in enumerate(((4, ((0.05, 0.15, 1.0), (0.24, 0.32, 0.8))), (9, ((0.13, 0.24, 1.0), (0.36, 0.44, 0.7))), (15, ((0.22, 0.34, 0.9), (0.50, 0.58, 0.8))))):
        last = windows[-1][1] + 0.03
        nest = merged([make_arc_ball(15, 62.0 + 6.0 * part, 2.3, seed), tinted(make_arc_ball(15, 62.0 + 6.0 * part, 13.0, seed, levels=3), 0.16, 0.15, 0.25)])
        model.layer(f"Arcs{part}", nest, GLOW, duration=last, strength=2.1, tint=ARC_VOLT, alpha=crackle(*windows, end=last))
    runners = raised(merged([make_floor_runners(9, 12.0, 120.0, 2.8, 5), tinted(make_floor_runners(9, 12.0, 120.0, 15.0, 5, levels=4), 0.15, 0.14, 0.22)]), -76.0)
    model.layer("Runners", runners, GLOW, duration=0.46, strength=1.7, tint=ARC_VOLT, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.01, 1.0), (0.13, 0.35), (0.18, 0.9), (0.28, 0.2), (0.33, 0.5), (0.46, 0.0)])
    model.layer("Floor", make_impact_disc(130.0, -75.0), GLOW, duration=0.60, strength=0.7, tint=VIOLET, soft=8.0, alpha=[(0.0, 0.0), (hit, 1.0), (0.2, 0.5), (0.60, 0.0)])
    model.layer("Ring", torn_ring(make_ring(90.0, 106.0, 0.0, 6.0), 3), GLOW, duration=0.36, strength=0.55, tint=ARC_VOLT, at=(0.0, 0.0, -73.0), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.36, 0.0)],
                scale=[(0.0, 0.15), (hit, 0.15), (0.16, 0.86), (0.36, 1.12)])
    sparks = make_spark_debris_cloud(34, 20.0, 92.0, -40.0, 70.0, 10.0, 2.4, WHITE, (225, 225, 255, 215), 4)
    model.layer("Sparks", sparks, SPARKS, duration=end, strength=2.8, tint=(0.78, 0.80, 1.0), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.4, 0.8), (end, 0.0)],
                scale=[(0.0, 0.15), (hit, 0.15), (0.2, 0.85), (end, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 6.0)), (end, (0.0, 0.0, -44.0))])
    return build_show(model, "kShockAweSec")


def build_rend_dash() -> bytes:
    """The path of a rending dash, 200 long along +Y with its middle at the origin, chest high: three gold cuts through the air, the dust they raise and a little of the blood they draw."""
    model = EffectModel("RendDash", loop=False)
    end = SHOW_SEC["kRendDashSec"]
    cuts = (((-7.0, -104.0, -10.0), (3.0, 110.0, 6.0), (5.0, 0.0, 15.0), 5.4, 1.0), ((10.0, -92.0, 12.0), (-5.0, 92.0, -3.0), (-9.0, 0.0, -9.0), 3.6, 0.7))
    model.layer("Edge", merged([tinted(make_spear(a, b, w, full=0.80, bow=c), k, k, k) for a, b, c, w, k in cuts]), GLOW, duration=0.19, strength=2.4, tint=BLADE_LIGHT,
                alpha=[(0.0, 0.8), (0.03, 1.0), (0.08, 0.6), (0.19, 0.0)])
    model.layer("Glow", merged([make_spear(a, b, w * 7.0, full=0.74, bow=c) for a, b, c, w, k in cuts]), GLOW, duration=0.36, strength=0.55, tint=BLADE_EDGE,
                alpha=[(0.0, 0.5), (0.04, 1.0), (0.16, 0.45), (0.36, 0.0)])
    lanes = []
    for i, (a, r, e) in enumerate(scatter(8, 7)):
        x, z = math.cos(a) * 17.0 * r, math.sin(a) * 17.0 * r
        y, half, wide = -78.0 + 156.0 * ((i * 0.618) % 1.0), 30.0 + 18.0 * e, 9.0 + 8.0 * e
        row, tilt = i % 4, e * 3.0
        lanes.append(make_card((x, y, z), (0.0, half, 0.0), (math.cos(tilt) * wide, 0.0, math.sin(tilt) * wide), (0.0, row / 4 + 0.01, 1.0, row / 4 + 0.24)))
    model.layer("Blood", merged(lanes), STREAMS, duration=0.78, strength=2.1, tint=GORE, cover=True, lit=0.6, soft=3.0, alpha=[(0.0, 0.0), (0.04, 1.0), (0.30, 0.85), (0.78, 0.0)],
                move=[(0.0, (0.0, -8.0, 0.0)), (0.12, (0.0, 0.0, 0.0)), (0.35, (0.0, 3.0, -4.0)), (0.78, (0.0, 4.0, -24.0))])
    drops = []
    for i, (a, r, e) in enumerate(scatter(24, 12)):
        at, half = (math.cos(a) * 22.0 * r, -98.0 + 196.0 * ((i * 0.618 + 0.1) % 1.0), math.sin(a) * 16.0 * r), 0.9 + 1.4 * e
        drops += [make_card(at, (half, 0.0, 0.0), (0.0, 0.0, half * 1.7), (0.02, 0.02, 0.48, 0.48)), make_card(at, (0.0, half * 1.5, 0.0), (0.0, 0.0, half * 1.2), (0.02, 0.02, 0.48, 0.48))]
    model.layer("Drops", merged(drops), SPARKS, duration=end, strength=1.6, tint=GORE, cover=True, lit=0.6, alpha=[(0.0, 0.0), (0.05, 1.0), (0.6, 0.9), (end, 0.0)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 0.0, 3.0)), (0.45, (0.0, 0.0, -9.0)), (end, (0.0, 0.0, -46.0))])
    for part, (y, last, seed) in enumerate(((-70.0, 0.44, 4), (0.0, 0.52, 9), (66.0, 0.60, 15))):
        lines, air = make_gusts(4, 17.0 + 4.0 * part, 0.0, 26.0, seed, turns=(0.3, 0.5), rise=9.0, thin=0.35, play=0.2, flare=-3.0)
        add_gusts(model, f"Wind{part}", (tipped_over(lines), tipped_over(air)), tint=(1.0, 0.84, 0.66), strength=0.9, soft=4.0, line=0.4, duration=last, spin=(0.0, 0.35, 0.0),
                  alpha=[(0.0, 0.0), (0.02 + 0.02 * part, 0.9), (last * 0.5, 0.5), (last, 0.0)], scale=[(0.0, 0.6), (last, 1.5)], at=(0.0, y, 0.0),
                  move=[(0.0, (0.0, y - 14.0, 0.0)), (last, (0.0, y + 8.0, 0.0))])
    model.layer("Mist", merged([shifted(make_puffs(3, 9.0, 34.0, 6 + i, squash=0.7), (0.0, y, 0.0)) for i, y in enumerate((-66.0, -22.0, 22.0, 66.0))]), SMOKE, duration=0.85, strength=1.2, tint=(0.56, 0.51, 0.45),
                cover=True, lit=0.75, haze=True, soft=8.0, alpha=[(0.0, 0.0), (0.06, 0.48), (0.3, 0.30), (0.85, 0.0)])
    return build_show(model, "kRendDashSec")


def build_herald_blood() -> bytes:
    """Herald of Blood and Gore: a body bursts. Gouts and torn sheets of blood to radius 100, a red wave on the floor, drops and a mist that hangs. Origin at the feet."""
    model = EffectModel("HeraldBlood", loop=False)
    end, heart = SHOW_SEC["kHeraldBloodSec"], 46.0
    grow_out = [(0.0, 0.30), (0.04, 0.66), (0.10, 0.90), (0.30, 1.0)]
    model.layer("Flash", raised(merged([make_star(15, 60.0, 4.6, 7), make_glow_ball(120.0, 120.0, 0.0)]), heart), GLOW, duration=0.16, strength=1.5, tint=paled(CRIMSON, 0.30), soft=14.0,
                alpha=[(0.0, 0.8), (0.03, 1.0), (0.08, 0.35), (0.16, 0.0)])
    model.layer("Skin", raised(make_torn_shell(14, 84.0, 74.0, 0.75, 5, low=-0.30, high=0.85), heart), FILM, duration=0.34, strength=2.4, tint=GORE, soft=5.0, cover=True, lit=0.55,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.12, 0.95), (0.20, 0.5), (0.34, 0.0)], scale=[(0.0, 0.30), (0.04, 0.72), (0.10, 0.95), (0.34, 1.14)], at=(0.0, 0.0, 0.0))
    model.layer("Gouts", raised(make_gouts(18, 86.0, 52.0, 5.0, 2, 3, low=-0.35), heart), LIQUID, duration=0.28, strength=1.5, tint=GORE, soft=8.0, cover=True, lit=0.6, haze=True,
                alpha=[(0.0, 0.6), (0.03, 1.0), (0.11, 0.85), (0.28, 0.0)], scale=[(0.0, 0.62), (0.05, 0.90), (0.28, 1.12)])
    model.layer("Streams", raised(make_gouts(20, 104.0, 26.0, 12.0, 4, 11, low=-0.25), heart), STREAMS, duration=0.62, strength=2.1, tint=GORE, soft=5.0, cover=True, lit=0.6,
                alpha=[(0.0, 0.0), (0.03, 1.0), (0.22, 0.9), (0.62, 0.0)], scale=[(0.0, 0.62), (0.07, 0.92), (0.62, 1.12)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.12, (0.0, 0.0, 0.0)), (0.62, (0.0, 0.0, -34.0))])
    model.layer("Runs", make_floor_gouts(11, 8.0, 98.0, 46.0, 2), LIQUID, duration=end, strength=1.1, tint=GORE, cover=True, lit=0.75,
                alpha=[(0.0, 0.0), (0.05, 0.95), (0.6, 0.85), (end, 0.0)], scale=grow_out + [(end, 1.02)])
    model.layer("Crown", make_splash_crown(26, 92.0, 34.0, 0.8, 8), SPLASH, duration=0.44, strength=1.25, tint=GORE, soft=4.0, cover=True, lit=0.6, haze=True,
                alpha=[(0.0, 0.0), (0.04, 0.95), (0.18, 0.9), (0.44, 0.0)], scale=grow_out)
    model.layer("Wave", torn_ring(make_ring(80.0, 102.0, 4.0, 8.0), 7), GLOW, duration=0.34, strength=0.42, tint=CRIMSON, alpha=[(0.0, 0.0), (0.03, 1.0), (0.14, 0.6), (0.34, 0.0)], scale=grow_out)
    model.layer("Drops", raised(make_drops(40, 40.0, 108.0, 9.0, 7), heart), DROPS, duration=1.0, strength=1.6, tint=GORE, soft=3.0, cover=True, lit=0.6,
                alpha=[(0.0, 0.0), (0.04, 1.0), (0.6, 0.9), (1.0, 0.0)], scale=[(0.0, 0.70), (0.08, 0.90), (1.0, 1.06)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 9.0)), (0.5, (0.0, 0.0, -20.0)), (1.0, (0.0, 0.0, -96.0))])
    model.layer("Mist", raised(make_puffs(11, 50.0, 88.0, 5, flat=2), heart - 4.0), SMOKE, duration=end, strength=1.3, tint=(0.42, 0.06, 0.05), soft=14.0, cover=True, lit=0.8, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.62), (0.3, 0.42), (0.8, 0.18), (end, 0.0)], scale=[(0.0, 0.66), (0.10, 0.94), (end, 1.20)])
    return build_show(model, "kHeraldBloodSec")

def build_smoke_screen() -> bytes:
    """Smoke Screen going off, radius 100: the air is drawn in for an instant, then a wall of dark smoke rolls out and hangs. Origin on the floor."""
    model = EffectModel("SmokeScreen", loop=False)
    end, hit = SHOW_SEC["kSmokeScreenSec"], 0.07
    add_gusts(model, "Draw", make_gusts(8, 92.0, 0.0, 26.0, 4, turns=(0.14, 0.24), rise=16.0, thin=0.8, play=0.2), tint=(0.60, 0.74, 0.66), strength=1.4, soft=6.0, line=0.5, duration=0.12,
              alpha=[(0.0, 0.0), (0.03, 1.0), (hit, 0.8), (0.12, 0.0)], scale=[(0.0, 1.0), (hit, 0.26), (0.12, 0.16)], at=(0.0, 0.0, 40.0), spin=(0.0, 0.0, 0.10))
    late = lambda *keys: [(0.0, 0.0), (hit - 0.01, 0.0), *keys]
    model.layer("Pop", make_glow_ball(104.0, 90.0, 40.0), GLOW, duration=0.24, strength=0.55, tint=(0.46, 0.90, 0.62), soft=14.0, alpha=late((hit, 1.0), (0.12, 0.45), (0.24, 0.0)))
    for part, (count, spread, size, high, shade, last, seed) in enumerate(((22, 50.0, 108.0, 50.0, 1.0, end, 5), (22, 84.0, 88.0, 28.0, 0.78, end - 0.35, 14))):
        model.layer(f"Smoke{part}", lifted(make_puffs(count, spread, size, seed, squash=0.72, tip=0.4, flat=3), high), SMOKE, duration=last, strength=2.0, tint=tuple(c * shade for c in SHADE),
                    cover=True, lit=0.55, haze=True, soft=14.0, alpha=late((hit + 0.03, 1.0), (0.45, 1.0), (1.0, 0.62), (last, 0.0)),
                    scale=[(0.0, 0.18), (hit, 0.18), (0.16, 0.74), (0.34, 0.96), (last, 1.18)], spin=(0.0, 0.0, 0.10 - 0.18 * part), move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 14.0))])
    wisps = lifted(make_wisp_cards_ring(9, 74.0, 74.0, 30.0, WHITE), 0.0)
    model.layer("Curl", wisps, WISPS, duration=1.15, strength=1.1, tint=(0.32, 0.74, 0.48), soft=8.0, alpha=late((0.12, 0.9), (0.5, 0.45), (1.15, 0.0)),
                scale=[(0.0, 0.2), (hit, 0.2), (0.2, 0.86), (1.15, 1.12)], spin=(0.0, 0.0, 0.22))
    add_gusts(model, "Wave", make_gusts(9, 98.0, 12.0, 24.0, 8, turns=(0.13, 0.22), rise=7.0, thin=0.8, play=0.08), tint=(0.60, 0.82, 0.70), strength=1.0, soft=8.0, line=0.5, duration=0.62,
              alpha=late((hit + 0.02, 1.0), (0.26, 0.55), (0.62, 0.0)), scale=[(0.0, 0.12), (hit, 0.12), (0.18, 0.80), (0.62, 1.04)], spin=(0.0, 0.0, -0.08))
    return build_show(model, "kSmokeScreenSec")


def build_smoke_cloak() -> bytes:
    """While the smoke hides the player: thin dark strands turn round the body. Radius 50, origin at the feet. It leaves the face free for first person."""
    model = EffectModel("SmokeCloak", loop=True)
    for part, (turn, high, spread, seed) in enumerate(((2.6, 16.0, 34.0, 4), (3.4, 46.0, 26.0, 9), (2.1, 74.0, 22.0, 17))):
        model.layer(f"Smoke{part}", lifted(make_puffs(9, spread, 48.0, seed, squash=0.9, tip=0.3), high), SMOKE, duration=turn, strength=1.8, tint=SHADE, cover=True, lit=0.55, haze=True, soft=10.0,
                    alpha=[(0.0, 0.0), (turn * 0.3, 0.75), (turn * 0.65, 0.62), (turn, 0.0)], spin=(0.0, 0.0, 0.45), move=[(0.0, (0.0, 0.0, -6.0)), (turn, (0.0, 0.0, 14.0))],
                    scale=[(0.0, 0.85), (turn, 1.12)])
    for part, (turn, z, radius, seed) in enumerate(((1.5, 20.0, 44.0, 5), (1.9, 58.0, 34.0, 12))):
        add_gusts(model, f"Strand{part}", make_gusts(3, radius, z, 16.0, seed, turns=(0.34, 0.52), rise=9.0, thin=0.5, play=0.25), tint=(0.32, 0.72, 0.48), strength=0.75, soft=6.0, line=0.35,
                  duration=turn, alpha=[(0.0, 1.0), (turn, 1.0)], spin=(0.0, 0.0, 1.0 - 2.0 * part))
    return model.build()


def make_corona(count: int, inner: float, length: float, width: float, seed: int) -> Mesh:
    """Uneven rays standing on a circle in the XY plane, bright at the foot."""
    rng = random.Random(seed)
    verts, tris = [], []
    for i in range(count):
        a, long, half = (i + rng.uniform(-0.35, 0.35)) / count * math.tau, length * rng.uniform(0.35, 1.0) ** 1.3, width * rng.uniform(0.6, 1.2) * 0.5
        c, s, lean, b = math.cos(a), math.sin(a), rng.uniform(-0.12, 0.12), len(verts)
        verts += [((c * inner - s * half, s * inner + c * half, 0.0), FLAT, WHITE), ((c * inner + s * half, s * inner - c * half, 0.0), FLAT, WHITE),
                  ((math.cos(a + lean) * (inner + long), math.sin(a + lean) * (inner + long), 0.0), FLAT, (255, 255, 255, 0))]
        tris.append((b, b + 1, b + 2))
    return verts, tris


def make_disc(radius: float, z: float, edge: float, *, steps: int = 40) -> Mesh:
    """A plain filled circle that closes softly over its last edge units."""
    verts, tris = [((0.0, 0.0, z), FLAT, WHITE)], []
    for i in range(steps):
        a = i / steps * math.tau
        verts += [((math.cos(a) * (radius - edge), math.sin(a) * (radius - edge), z), FLAT, WHITE), ((math.cos(a) * radius, math.sin(a) * radius, z), FLAT, (255, 255, 255, 0))]
        p, q = 1 + 2 * i, 1 + 2 * ((i + 1) % steps)
        tris += [(0, p, q), (p, p + 1, q + 1), (p, q + 1, q)]
    return verts, tris


SUN_HEIGHT = 178.0  # The dark sun hangs well over the head: out of the way of the eyes in first person, in sight in third.


def add_dark_sun(model: EffectModel, radius: float, *, timing: dict, level: float = 1.0) -> list[int]:
    """The black disc and the light that escapes round its rim, to be turned to the camera."""
    fan = merged([tinted(make_corona(54, radius * 0.94, radius * 1.5, radius * 0.17, 5), 0.8, 0.8, 0.8), make_corona(13, radius * 0.94, radius * 2.6, radius * 0.12, 11)])
    return [model.layer("SunHalo", make_ring(radius * 0.55, radius * 2.5, 0.0, 0.0, segments=44), GLOW, strength=0.26 * level, tint=CORONA, **timing),
            model.layer("SunRays", fan, GLOW, strength=0.45 * level, tint=paled(CORONA, 0.15), **timing),
            model.layer("SunRim", make_ring(radius * 0.93, radius * 1.17, 0.2, 0.0, segments=44), GLOW, strength=1.25 * level, tint=paled(CORONA, 0.45), **timing),
            model.layer("SunDisc", make_disc(radius, 0.6, 1.0), GLOW, strength=0.02, tint=(0.03, 0.07, 0.05), cover=True, lit=0.0, **timing)]


def build_eclipse_on() -> bytes:
    """Eclipse called down: a dark sun opens over the head, its light breaks out to all sides and a shadow runs over the floor. Origin at the feet."""
    model = EffectModel("EclipseOn", loop=False)
    end = SHOW_SEC["kEclipseOnSec"]
    faced = add_dark_sun(model, 21.0, timing=dict(duration=end, alpha=[(0.0, 0.0), (0.05, 0.8), (0.30, 1.0), (end - 0.5, 1.0), (end, 0.0)],
                                                 scale=[(0.0, 0.05), (0.16, 1.45), (0.34, 0.94), (0.5, 1.0), (end, 0.72)]), level=1.25)
    faced.append(model.layer("SunFlare", merged([make_star(17, 104.0, 5.0, 11), make_glow_ball(150.0, 150.0, 0.0)]), GLOW, duration=0.50, strength=0.55, tint=paled(CORONA, 0.35),
                             alpha=[(0.0, 0.0), (0.06, 1.0), (0.16, 0.6), (0.50, 0.0)], scale=[(0.0, 0.1), (0.10, 1.0), (0.50, 1.25)]))
    model.face_camera("Sun", faced, (0.0, 0.0, SUN_HEIGHT))
    for part, (last, level, begin, seed) in enumerate(((0.95, 1.0, 0.08, 6), (1.45, 0.6, 0.24, 15))):
        add_gusts(model, f"Wave{part}", make_gusts(10, 98.0, 7.0, 30.0, seed, turns=(0.13, 0.22), rise=4.0, thin=0.7, play=0.08), tint=CORONA, strength=1.25 * level, soft=8.0, line=0.7, duration=last,
                  alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.03, 1.0), (last * 0.5, 0.5), (last, 0.0)], scale=[(0.0, 0.08), (begin, 0.08), (begin + 0.24, 1.15), (last, 1.95)], spin=(0.0, 0.0, 0.06))
    model.layer("Shadow", make_ragged_disc(100.0, 1.5, 0.0, 5, spokes=72, reach=0.45), GLOW, duration=end, strength=0.03, tint=SHADE, cover=True, lit=0.2,
                alpha=[(0.0, 0.0), (0.08, 0.0), (0.18, 0.80), (0.8, 0.60), (end, 0.0)], scale=[(0.0, 0.1), (0.08, 0.1), (0.36, 1.25), (end, 1.6)], spin=(0.0, 0.0, 0.05))
    for part, (count, radius, low, last, seed) in enumerate(((4, 52.0, 6.0, 1.15, 5), (3, 40.0, 26.0, 1.45, 12))):
        add_gusts(model, f"Ribbon{part}", make_gusts(count, radius, 0.0, 20.0, seed, turns=(0.34, 0.52), rise=10.0, thin=0.55, play=0.2), tint=(0.30, 0.80, 0.48), strength=1.1, soft=6.0, line=0.5,
                  duration=last, alpha=[(0.0, 0.0), (0.10, 1.0), (last * 0.55, 0.7), (last, 0.0)], spin=(0.0, 0.0, 1.0 - 2.0 * part), scale=[(0.0, 1.2), (last, 0.55)],
                  move=[(0.0, (0.0, 0.0, low)), (last, (0.0, 0.0, low + 118.0))])
    model.layer("Smoke", lifted(make_puffs(13, 58.0, 62.0, 8, squash=0.6, tip=0.4, flat=4), 14.0), SMOKE, duration=end - 0.2, strength=1.5, tint=SHADE, cover=True, lit=0.5, haze=True, soft=12.0,
                alpha=[(0.0, 0.0), (0.10, 0.6), (0.6, 0.45), (end - 0.2, 0.0)], scale=[(0.0, 0.3), (0.2, 0.9), (end - 0.2, 1.35)], spin=(0.0, 0.0, 0.2))
    return build_show(model, "kEclipseOnSec")


def build_eclipse_sun() -> bytes:
    """While Eclipse lasts: the dark sun over the head, its shadow round the feet and embers of its light."""
    model = EffectModel("EclipseSun", loop=True)
    turn = 3.2
    faced = add_dark_sun(model, 15.0, timing=dict(duration=turn, alpha=pulse(turn, 0.78, 1.0)))
    model.face_camera("Sun", faced, (0.0, 0.0, SUN_HEIGHT))
    model.layer("Shadow", make_ragged_disc(74.0, 1.5, 0.0, 5, spokes=64, reach=0.40), GLOW, duration=7.0, strength=0.03, tint=SHADE, cover=True, lit=0.2, alpha=[(0.0, 0.52), (7.0, 0.52)], spin=(0.0, 0.0, 1.0))
    add_gusts(model, "Rim", make_gusts(5, 72.0, 4.0, 15.0, 7, turns=(0.16, 0.30), rise=2.0, thin=0.7, play=0.05), tint=CORONA, strength=0.55, soft=6.0, line=0.8, duration=5.0,
              alpha=[(0.0, 1.0), (5.0, 1.0)], spin=(0.0, 0.0, -1.0))
    add_rising_motes(model, tint=CORONA, count=8, radius=44.0, height=84.0, size=2.6, duration=2.0, seed=6)
    return model.build()


def build_whirling_daggers() -> bytes:
    """Whirling blades: five daggers circle the player once every 0.36 s, each with its own thin wake. Origin at mid height, radius about 70."""
    model = EffectModel("WhirlingDaggers", loop=True)
    turn, blades, wakes, lines = 0.36, [], [], []
    for i in range(5):
        a, r, z = -(i / 5.0) * math.tau, 70.0 + 7.0 * ((i * 2) % 3 - 1), 11.0 * ((i * 3) % 5 - 2)
        at = (math.cos(a) * r, math.sin(a) * r, z)
        blades.append(make_dagger(at, normalize3((-math.sin(a) * 0.94 + math.cos(a) * 0.34, math.cos(a) * 0.94 + math.sin(a) * 0.34, 0.0)), 30.0))
        for half, rise in ((1.5, 0.0), (0.0, 1.5)):
            lines.append(make_sweep(((r - half, z - rise), (r, z), (r + half, z + rise)), a / math.tau, -0.18, head=0.04, power=1.5, steps=14))
        wakes.append(make_sweep(((r - 9.0, z), (r - 3.0, z), (r + 3.0, z), (r + 9.0, z)), a / math.tau, -0.17, head=0.08, power=1.2, steps=14, grain=(0.1 * i, 0.1 * i + 0.3, 0.2 * i, 0.5)))
    model.body("Blades", merged(blades), STEEL_MATTER, duration=turn, spin=(0.0, 0.0, 1.0))
    model.layer("Lines", merged(lines), GLOW, duration=turn, strength=1.35, tint=(0.86, 1.0, 0.84), soft=3.0, spin=(0.0, 0.0, 1.0))
    model.layer("Wakes", merged(wakes), SWIRL, duration=turn, strength=1.7, tint=(0.62, 0.92, 0.70), soft=4.0, spin=(0.0, 0.0, 1.0))
    model.layer("Glints", make_flecks(10, 54.0, 82.0, -26.0, 26.0, 3.6, 5), SPARKS, duration=0.24, strength=2.4, tint=(0.92, 1.0, 0.90), alpha=[(0.0, 0.0), (0.06, 1.0), (0.24, 0.0)], spin=(0.0, 0.0, 0.5))
    return model.build()


def build_dagger_dash() -> bytes:
    """The start of a dagger dash along +Y: a pale green flash, splinters of steel, streaks of air and a low ring of dust. Origin at mid height, the floor is 62 below."""
    model = EffectModel("DaggerDash", loop=False)
    end, cold = SHOW_SEC["kDaggerDashSec"], (0.74, 1.0, 0.78)
    model.layer("Flash", merged([make_star(15, 46.0, 3.4, 5), make_glow_ball(58.0, 58.0, 0.0)]), GLOW, duration=0.17, strength=1.6, tint=paled(cold, 0.3), soft=5.0,
                alpha=[(0.0, 0.7), (0.03, 1.0), (0.17, 0.0)], scale=[(0.0, 0.5), (0.04, 1.0), (0.17, 1.2)])
    streaks = [tinted(make_spear((x, -40.0 + 62.0 * r, z), (x * 0.55, 34.0 + 78.0 * e, z * 0.7), 2.0 + 2.6 * e, full=0.8), 0.35 + 0.65 * e, 0.35 + 0.65 * e, 0.4 + 0.6 * e) for a, r, e in scatter(9, 6)
               for x, z in ((math.cos(a) * 34.0 * r, math.sin(a) * 42.0 * r),)]
    model.layer("Streaks", merged(streaks), GLOW, duration=0.26, strength=1.25, tint=cold, alpha=[(0.0, 0.0), (0.03, 1.0), (0.12, 0.6), (0.26, 0.0)],
                move=[(0.0, (0.0, -34.0, 0.0)), (0.08, (0.0, 6.0, 0.0)), (0.26, (0.0, 34.0, 0.0))])
    for part, (y, wide, last, seed) in enumerate(((-16.0, 34.0, 0.34, 4), (24.0, 46.0, 0.42, 11))):
        lines, air = make_gusts(5, wide, 0.0, 18.0, seed, turns=(0.16, 0.30), rise=5.0, thin=0.7, play=0.10, flare=-7.0)
        add_gusts(model, f"Ring{part}", (tipped_over(lines), tipped_over(air)), tint=cold, strength=1.2, soft=5.0, line=0.7, duration=last, alpha=[(0.0, 0.0), (0.03, 1.0), (last * 0.5, 0.5), (last, 0.0)],
                  scale=[(0.0, 0.35), (0.10, 0.9), (last, 1.25)], move=[(0.0, (0.0, y - 16.0, 0.0)), (last, (0.0, y + 10.0, 0.0))])
    shards = make_shards(11, 14.0, 50.0, -32.0, 30.0, (5.0, 11.0), 1.8, 7, bright=(236, 242, 252), dark=(110, 118, 136))
    model.body("Shards", shards, STEEL_MATTER, duration=end, alpha=[(0.0, 0.0), (0.01, 1.0), (end - 0.15, 1.0), (end, 0.0)],
                scale=[(0.0, 0.2), (0.10, 0.9), (end, 1.55)], move=[(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 4.0, 3.0)), (end, (0.0, 8.0, -36.0))], spin=(0.0, 0.0, 0.05))
    model.layer("Dust", raised(make_puffs(9, 34.0, 44.0, 5, squash=0.45, tip=0.3, flat=4), -54.0), SMOKE, duration=end, strength=1.3, tint=(0.60, 0.58, 0.55), soft=8.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.55), (0.3, 0.35), (end, 0.0)], scale=[(0.0, 0.6), (0.15, 0.95), (end, 1.2)])
    return build_show(model, "kDaggerDashSec")


def build_leap_launch() -> bytes:
    """Pushing off for a leap: the floor gives, dust is pressed outwards and air is drawn up after the body. Origin at the feet."""
    model = EffectModel("LeapLaunch", loop=False)
    end = SHOW_SEC["kLeapLaunchSec"]
    add_gusts(model, "Press", make_gusts(9, 70.0, 5.0, 26.0, 5, turns=(0.13, 0.22), rise=3.0, thin=0.9, play=0.1), tint=(0.92, 0.84, 0.70), strength=1.3, soft=6.0, line=0.6, duration=0.40,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.16, 0.6), (0.40, 0.0)], scale=[(0.0, 0.2), (0.08, 0.72), (0.40, 1.1)])
    for part, (radius, last, level, seed) in enumerate(((30.0, 0.50, 1.0, 8), (22.0, 0.62, 0.8, 19))):
        add_gusts(model, f"Climb{part}", make_gusts(4, radius, 0.0, 26.0, seed, turns=(0.34, 0.55), rise=14.0, thin=0.6, play=0.2), tint=(0.94, 0.90, 0.82), strength=1.25 * level, soft=6.0, line=0.45, duration=last,
                  alpha=[(0.0, 0.0), (0.04, 1.0), (last * 0.5, 0.6), (last, 0.0)], spin=(0.0, 0.0, 1.1), scale=[(0.0, 1.2), (last, 0.7)],
                  move=[(0.0, (0.0, 0.0, 6.0)), (last * 0.4, (0.0, 0.0, 74.0)), (last, (0.0, 0.0, 150.0))])
    model.layer("Fan", make_splash_crown(16, 36.0, 34.0, 0.7, 6), SPLASH, duration=0.40, strength=1.2, tint=(0.62, 0.54, 0.44), soft=4.0, cover=True, lit=0.85, haze=True,
                alpha=[(0.0, 0.0), (0.02, 0.95), (0.16, 0.8), (0.40, 0.0)], scale=[(0.0, 0.4), (0.08, 0.9), (0.40, 1.3)])
    chips = make_chips(18, 12.0, 44.0, 1.7, (124, 106, 86), 6, rise=9.0, stretch=1.3, dark=(60, 52, 44))
    model.body("Chips", chips, STONE_MATTER, duration=0.75, alpha=[(0.0, 0.0), (0.01, 1.0), (0.62, 1.0), (0.75, 0.0)], scale=[(0.0, 0.3), (0.18, 0.9), (0.75, 1.35)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.18, (0.0, 0.0, 26.0)), (0.38, (0.0, 0.0, 17.0)), (0.62, (0.0, 0.0, -8.0)), (0.75, (0.0, 0.0, -10.0))])
    model.layer("Dust", lifted(make_puffs(20, 48.0, 56.0, 5, squash=0.5, tip=0.35, flat=5), 13.0), SMOKE, duration=end, strength=1.7, tint=(0.60, 0.53, 0.45), soft=10.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.05, 1.0), (0.35, 0.7), (end, 0.0)], scale=[(0.0, 0.35), (0.14, 0.9), (end, 1.35)])
    return build_show(model, "kLeapLaunchSec")


def build_leap_land() -> bytes:
    """Leap Slam coming down, radius 100: a white-hot blow, earth thrown up in a wall, breaks in the floor, lumps that fall back and dust that stays. Origin on the floor."""
    model = EffectModel("LeapLand", loop=False)
    end = SHOW_SEC["kLeapLandSec"]
    grow_out = [(0.0, 0.24), (0.05, 0.62), (0.13, 0.90), (0.30, 1.0)]
    model.layer("Blow", raised(merged([make_star(17, 84.0, 5.5, 9), make_glow_ball(110.0, 80.0, 6.0)]), 6.0), GLOW, duration=0.17, strength=1.9, tint=paled((1.0, 0.74, 0.42), 0.35), soft=8.0,
                alpha=[(0.0, 1.0), (0.03, 1.0), (0.08, 0.35), (0.17, 0.0)], scale=[(0.0, 0.6), (0.04, 1.0), (0.17, 1.1)])
    model.layer("Heat", make_impact_disc(128.0, 2.5), GLOW, duration=0.55, strength=1.0, tint=(1.0, 0.52, 0.20), soft=6.0, alpha=[(0.0, 0.7), (0.03, 1.0), (0.18, 0.45), (0.55, 0.0)])
    cracks = make_ground_cracks(9, 8.0, 98.0, 7.0, 5)
    model.layer("Breaks", cracks, GLOW, duration=end, strength=0.05, tint=(0.16, 0.13, 0.10), cover=True, lit=0.4, alpha=[(0.0, 0.0), (0.02, 0.95), (end * 0.6, 0.85), (end, 0.0)], scale=[(0.0, 0.5), (0.07, 1.0), (end, 1.0)])
    model.layer("Hot", shifted(make_ground_cracks(9, 8.0, 98.0, 3.2, 5), (0.0, 0.0, 0.5)), GLOW, duration=0.75, strength=2.2, tint=(1.0, 0.48, 0.16), alpha=[(0.0, 0.0), (0.02, 1.0), (0.2, 0.7), (0.75, 0.0)],
                scale=[(0.0, 0.5), (0.07, 1.0), (0.75, 1.0)])
    for part, (count, radius, size, lean, last, seed) in enumerate(((26, 78.0, 62.0, 0.55, 0.52, 5), (18, 46.0, 74.0, 0.30, 0.66, 12))):
        model.layer(f"Wall{part}", make_splash_crown(count, radius, size, lean, seed), SPLASH, duration=last, strength=2.0, tint=(0.60, 0.50, 0.38), soft=5.0, cover=True, lit=0.85, haze=True,
                    alpha=[(0.0, 0.0), (0.02, 1.0), (0.22, 0.9), (last, 0.0)], scale=[(0.0, 0.30), (0.06, 0.78), (0.16, 1.0), (last, 1.12)],
                    move=[(0.0, (0.0, 0.0, -12.0)), (0.14, (0.0, 0.0, 0.0)), (0.26, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, -30.0))])
    up = [normalize3((math.cos(a) * (0.30 + 0.75 * r), math.sin(a) * (0.30 + 0.75 * r), 1.0)) for a, r, _ in scatter(22, 9)]
    model.layer("Plumes", make_flung(up, 10.0, 112.0, 62.0, 7, cells=(4, 4), tall=True), DUST, duration=0.95, strength=1.9, tint=(0.60, 0.51, 0.40), soft=8.0, cover=True, lit=0.85, haze=True,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.22, 0.95), (0.5, 0.5), (0.95, 0.0)], scale=[(0.0, 0.25), (0.06, 0.72), (0.18, 1.0), (0.95, 1.18)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.25, (0.0, 0.0, 0.0)), (0.95, (0.0, 0.0, -26.0))])
    add_gusts(model, "Shock", make_gusts(11, 98.0, 8.0, 30.0, 6, turns=(0.10, 0.18), rise=4.0, thin=1.0, play=0.06), tint=(1.0, 0.86, 0.66), strength=1.5, soft=8.0, line=0.8, duration=0.40,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.16, 0.7), (0.40, 0.0)], scale=[(0.0, 0.15), (0.06, 0.66), (0.15, 0.95), (0.40, 1.14)])
    # A group moves as one piece, so few big groups look like a drill. Five small ones come down apart.
    for part, (count, r0, r1, size, top, last, seed) in enumerate(((6, 12.0, 52.0, 5.6, 76.0, 0.94, 5), (6, 28.0, 72.0, 4.8, 50.0, 0.74, 27), (6, 44.0, 86.0, 4.0, 34.0, 0.60, 31),
                                                                   (7, 26.0, 98.0, 3.2, 62.0, 0.84, 18), (6, 56.0, 104.0, 2.8, 22.0, 0.48, 44))):
        lumps, _ = make_clods(count, r0, r1, size, (132, 110, 86), seed)
        model.body(f"Lumps{part}", lumps, STONE_MATTER, duration=end - 0.05 * part, alpha=[(0.0, 0.0), (0.01, 1.0), (end - 0.4, 1.0), (end - 0.05 * part, 0.0)],
                    scale=[(0.0, 0.35), (last * 0.5, 0.82), (last, 1.0), (end - 0.05 * part, 1.0)], move=[(0.0, (0.0, 0.0, 0.0)), (last * 0.22, (0.0, 0.0, top * 0.75)), (last * 0.45, (0.0, 0.0, top)),
                                                                                                          (last * 0.72, (0.0, 0.0, top * 0.62)), (last, (0.0, 0.0, 0.0)), (end - 0.05 * part, (0.0, 0.0, -3.0))])
    for part, (count, spread, size, high, last, seed) in enumerate(((20, 66.0, 90.0, 26.0, end, 4), (18, 92.0, 62.0, 13.0, 1.5, 17))):
        model.layer(f"Dust{part}", lifted(make_puffs(count, spread, size, seed, squash=0.55, tip=0.35, flat=4), high), SMOKE, duration=last, strength=1.5, tint=(0.56, 0.49, 0.41), soft=14.0, cover=True, lit=0.9, haze=True,
                    alpha=[(0.0, 0.0), (0.05, 0.95), (0.35, 0.78), (last * 0.6, 0.38), (last, 0.0)], scale=[(0.0, 0.30), (0.12, 0.82), (0.32, 1.0), (last, 1.20)], move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 12.0))])
    return build_show(model, "kLeapLandSec")


def build_intimidate() -> bytes:
    """Intimidating Cry, radius 100: three amber pulses run out over the floor from the shout, and the air shakes round the head. Origin at the feet."""
    model = EffectModel("Intimidate", loop=False)
    end, rage = SHOW_SEC["kIntimidateSec"], (1.0, 0.68, 0.34)
    mouth = 112.0
    for part, begin in enumerate((0.0, 0.10, 0.21)):
        last = begin + 0.62
        level = (1.0, 0.75, 0.55)[part]
        wave = torn_ring(make_expanding_ring(66.0, 100.0, segments=64, z_height=5.0 + 2.0 * part, jagged_outer=10.0, uv_repeats=7.0, c_in=(255, 255, 255, 0), c_mid=WHITE, c_out=(255, 255, 255, 0)), 5 + part * 4)
        model.layer(f"Wave{part}", wave, SWIRL, duration=last, strength=3.4 * level, tint=rage, soft=6.0, alpha=[(0.0, 0.0), (begin, 0.0) if begin else (0.005, 0.2), (begin + 0.03, 1.0), (begin + 0.28, 0.55), (last, 0.0)],
                    scale=[(0.0, 0.10), (begin, 0.10) if begin else (0.005, 0.10), (begin + 0.14, 0.72), (begin + 0.32, 0.96), (last, 1.06)], scroll=(SHADER_VAR_V_OFFSET, 0.6))
        ring = make_arc_ring(27.0, 2.6 - 0.5 * part, 5 + part)
        model.layer(f"Shout{part}", ring, GLOW, duration=begin + 0.34, strength=1.7 * level, tint=paled(rage, 0.25), alpha=[(0.0, 0.0), (begin, 0.0) if begin else (0.005, 0.2), (begin + 0.03, 1.0), (begin + 0.34, 0.0)],
                    scale=[(0.0, 0.3), (begin, 0.3) if begin else (0.005, 0.3), (begin + 0.16, 1.4), (begin + 0.34, 2.1)], at=(0.0, 0.0, mouth))
    model.layer("Floor", make_impact_disc(118.0, 2.0), GLOW, duration=0.85, strength=0.45, tint=(0.74, 0.42, 0.18), soft=6.0, alpha=[(0.0, 0.0), (0.06, 1.0), (0.3, 0.7), (0.85, 0.0)], scale=[(0.0, 0.3), (0.2, 0.95), (0.85, 1.05)])
    spikes = [tinted(make_spear((math.cos(a) * r0, math.sin(a) * r0, 26.0 + 34.0 * e), (math.cos(a) * r1, math.sin(a) * r1, 18.0 + 60.0 * e), 7.0 + 5.0 * e, full=0.6), *(0.4 + 0.6 * e,) * 3)
              for i, (_, r, e) in enumerate(scatter(17, 5)) for a, r0, r1 in (((i + 0.6 * r) / 17 * math.tau, 26.0 + 14.0 * r, 78.0 + 26.0 * e),)]
    model.layer("Echo", merged(spikes), GLOW, duration=0.42, strength=0.9, tint=rage, soft=5.0, alpha=[(0.0, 0.0), (0.04, 1.0), (0.18, 0.55), (0.42, 0.0)], scale=[(0.0, 0.35), (0.14, 0.92), (0.42, 1.12)])
    embers = make_spark_debris_cloud(34, 18.0, 98.0, 3.0, 30.0, 4.6, 2.2, WHITE, WHITE, 9)
    model.layer("Embers", embers, SPARKS, duration=end, strength=2.4, tint=(1.0, 0.62, 0.28), alpha=[(0.0, 0.0), (0.08, 1.0), (0.6, 0.8), (end, 0.0)], scale=[(0.0, 0.2), (0.25, 0.95), (end, 1.05)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 52.0))])
    model.layer("Gloom", lifted(make_puffs(12, 76.0, 56.0, 6, squash=0.45, tip=0.3, flat=5), 10.0), SMOKE, duration=end, strength=1.2, tint=(0.50, 0.44, 0.37), soft=10.0, cover=True, lit=0.6, haze=True,
                alpha=[(0.0, 0.0), (0.10, 0.55), (0.45, 0.36), (end, 0.0)], scale=[(0.0, 0.25), (0.24, 0.92), (end, 1.10)])
    return build_show(model, "kIntimidateSec")


def make_arc_ring(radius: float, width: float, seed: int) -> Mesh:
    """Broken arcs standing round the z axis, like a sound seen from the side."""
    parts = []
    for i in range(5):
        e = (i * 0.618 + seed * 0.21) % 1.0
        parts.append(make_sweep(((radius, -width - 3.0 * e), (radius, 0.0), (radius, width + 3.0 * e)), (i + 0.4 * e) / 5.0, 0.12 + 0.05 * e, head=0.45, power=0.8, steps=12))
        parts.append(make_sweep(((radius - width, 0.0), (radius, 0.0), (radius + width, 0.0)), (i + 0.4 * e) / 5.0, 0.12 + 0.05 * e, head=0.45, power=0.8, steps=12))
    return merged(parts)

def build_barrage_ready() -> bytes:
    """Barrage made ready: air and light coil in to the bow, then five faint arrows line up along +Y. Origin in the chest."""
    model = EffectModel("BarrageReady", loop=False)
    end, pale = SHOW_SEC["kBarrageReadySec"], (1.0, 0.93, 0.68)
    for part, (radius, last, seed) in enumerate(((62.0, 0.34, 5), (48.0, 0.42, 13))):
        lines, air = make_gusts(4, radius, 0.0, 18.0, seed, turns=(0.36, 0.58), rise=7.0, thin=0.6, play=0.25)
        add_gusts(model, f"Coil{part}", (tipped_over(lines), tipped_over(air)), tint=pale, strength=1.4, soft=5.0, line=0.6, duration=last, spin=(0.0, -0.9, 0.0) if part else (0.0, 0.9, 0.0),
                  alpha=[(0.0, 0.0), (0.05, 1.0), (last * 0.6, 0.8), (last, 0.0)], scale=[(0.0, 1.25), (last, 0.18)], move=[(0.0, (0.0, 8.0, 0.0)), (last, (0.0, 30.0, 0.0))])
    motes = make_spark_debris_cloud(22, 34.0, 74.0, -44.0, 44.0, 9.0, 2.0, WHITE, WHITE, 7)
    model.layer("Motes", motes, SPARKS, duration=0.36, strength=2.6, tint=pale, alpha=[(0.0, 0.0), (0.06, 1.0), (0.28, 0.9), (0.36, 0.0)], scale=[(0.0, 1.1), (0.36, 0.10)],
                move=[(0.0, (0.0, 10.0, 0.0)), (0.36, (0.0, 30.0, 0.0))])
    ghosts = []
    for i in range(5):
        a = math.radians(-26.0 + 13.0 * i)
        c, s, z = math.cos(a), math.sin(a), 4.0 * math.cos(i * math.pi) + 1.5 * i - 3.0
        tip = (s * 92.0, c * 92.0, z)
        ghosts += [make_spear((s * 26.0, c * 26.0, z), tip, 3.0, full=0.9), make_glow_at(tip, 7.0)]
    model.layer("Arrows", merged(ghosts), GLOW, duration=end, strength=2.1, tint=pale, alpha=[(0.0, 0.0), (0.24, 0.0), (0.32, 1.0), (0.42, 0.7), (end, 0.0)],
                move=[(0.0, (0.0, -14.0, 0.0)), (0.24, (0.0, -14.0, 0.0)), (0.34, (0.0, 0.0, 0.0)), (end, (0.0, 9.0, 0.0))])
    model.layer("Glint", merged([shifted(make_star(11, 30.0, 2.6, 5), (0.0, 32.0, 0.0)), make_glow_at((0.0, 32.0, 0.0), 40.0)]), GLOW, duration=0.46, strength=1.5, tint=paled(pale, 0.3), soft=4.0,
                alpha=[(0.0, 0.0), (0.26, 0.0), (0.30, 1.0), (0.46, 0.0)])
    return build_show(model, "kBarrageReadySec")


def build_arrow_streak(kind: str) -> bytes:
    """What a skill arrow leaves behind for a moment: a line of length 100 along +Y that ends where the arrow hit. The runtime scales it by the length, so it is thin."""
    model = EffectModel("ArrowStreak", loop=False)
    end = SHOW_SEC["kArrowStreakSec"]
    fade = [(0.0, 1.0), (0.10, 0.85), (0.22, 0.4), (end, 0.0)]
    if kind == "lightning":
        for part, (seed, first, last) in enumerate(((5, 0.0, 0.16), (18, 0.10, end))):
            keys = [(0.0, 1.0), (0.10, 0.8), (last, 0.0)] if not part else [(0.0, 0.0), (first, 0.0), (first + 0.01, 0.8), (0.22, 0.5), (last, 0.0)]
            add_bolt(model, f"Bolt{part}", make_bolt_path((0.0, 0.0, 0.0), (0.0, 100.0, 0.0), 0.035, seed, levels=5), 1.5, duration=last, alpha=keys, fade_in=0.35)
        model.layer("Air", make_spear((0.0, 0.0, 0.0), (0.0, 100.0, 0.0), 11.0, full=0.9), GLOW, duration=end, strength=0.7, tint=INDIGO, alpha=fade)
        sparks, tint = make_orbiting_sparks(count=16, r_min=0.4, r_max=3.0, y_span=(20.0, 98.0), size=0.8, color=WHITE, seed=9), (0.70, 0.68, 1.0)
    else:
        body, core, tint = {"cold": (SNOW_FOG, RIME, RIME), "poison": ((0.74, 0.76, 0.20), (0.96, 0.98, 0.42), (0.96, 0.98, 0.42))}[kind]
        model.layer("Core", make_spear((0.0, 6.0, 0.0), (0.0, 100.0, 0.0), 2.1, full=0.92), GLOW, duration=end, strength=2.0, tint=core, alpha=fade)
        model.layer("Body", make_spear((0.0, 0.0, 0.0), (0.0, 100.0, 0.0), 4.6, full=0.9), GLOW, duration=end, strength=1.3, tint=body, cover=True, lit=0.3, alpha=[(t, 0.8 * v) for t, v in fade])
        model.layer("Trail", make_trail_puffs(15, 96.0, 4.0, 7.0, 11.0, 5, spread=0.12), SMOKE, duration=end, strength=1.7, tint=body, cover=True, lit=0.5, haze=True, soft=3.0, alpha=[(0.0, 0.0), (0.04, 0.8), (0.22, 0.6), (end, 0.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 1.6))])
        sparks = make_orbiting_sparks(count=18, r_min=0.4, r_max=3.4, y_span=(16.0, 98.0), size=0.75, color=WHITE, seed=9)
    model.layer("Sparks", sparks, SPARKS, duration=end, strength=2.6, tint=tint, alpha=[(0.0, 0.0), (0.03, 1.0), (0.25, 0.7), (end, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -1.6))])
    return build_show(model, "kArrowStreakSec")


def build_bolt_streak() -> bytes:
    """A ballista bolt going by: a hard glint runs down a line of length 100 along +Y and leaves dusty air behind. The runtime scales it by the length of the shot, up to twelve times, so it is thinner than an arrow's."""
    model = EffectModel("BoltStreak", loop=False)
    end, there = SHOW_SEC["kBoltStreakSec"], 0.07
    steel, dust = (1.0, 0.93, 0.80), (0.72, 0.66, 0.57)
    model.layer("Head", make_spear((0.0, -30.0, 0.0), (0.0, 0.0, 0.0), 1.3, full=0.9), GLOW, duration=there + 0.03, strength=2.6, tint=steel, alpha=[(0.0, 1.0), (there, 1.0), (there + 0.03, 0.0)],
                move=[(0.0, (0.0, 22.0, 0.0)), (there, (0.0, 100.0, 0.0)), (there + 0.03, (0.0, 100.0, 0.0))])
    model.layer("Line", make_spear((0.0, 0.0, 0.0), (0.0, 100.0, 0.0), 1.1, full=0.9), GLOW, duration=0.24, strength=1.6, tint=steel, alpha=[(0.0, 0.2), (0.05, 1.0), (0.13, 0.5), (0.24, 0.0)])
    model.layer("Trail", make_trail_puffs(26, 97.0, 1.4, 3.6, 6.0, 7, spread=0.05), SMOKE, duration=end, strength=1.5, tint=dust, cover=True, lit=0.7, haze=True, soft=3.0, alpha=[(0.0, 0.0), (0.06, 0.95), (0.22, 0.6), (end, 0.0)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 0.8))])
    return build_show(model, "kBoltStreakSec")


def build_bolt_launch() -> bytes:
    """The bow of a ballista let go: a snap of light at the string, then dust thrown ahead (+Y) and off both sides. About 90 across. Origin at the muzzle."""
    model = EffectModel("BoltLaunch", loop=False)
    end = SHOW_SEC["kBoltLaunchSec"]
    spark, dust = (1.0, 0.80, 0.46), (0.88, 0.84, 0.77)
    model.layer("Flash", merged([make_star(7, 30.0, 2.6, 5), make_glow_ball(34.0, 34.0, 0.0)]), GLOW, duration=0.12, strength=1.5, tint=spark, soft=8.0, alpha=[(0.0, 1.0), (0.03, 1.0), (0.12, 0.0)], scale=[(0.0, 0.5), (0.04, 1.0), (0.12, 1.1)])
    ahead = [((0.0, 4.0, 0.0), normalize3((math.cos(a) * 0.34 * r, 1.0, math.sin(a) * 0.30 * r)), 34.0 + 26.0 * e, 15.0 + 8.0 * r) for a, r, e in scatter(8, 3)]
    aside = [((side * 8.0, 0.0, 0.0), normalize3((side, 0.30 + 0.25 * e, 0.10 + 0.25 * r)), 28.0 + 16.0 * e, 13.0 + 6.0 * r) for side in (-1.0, 1.0) for _, r, e in scatter(3, 9)]
    model.layer("Dust", make_plumes(ahead + aside), SMOKE, duration=end, strength=1.7, tint=dust, cover=True, lit=0.7, haze=True, soft=6.0, alpha=[(0.0, 0.0), (0.04, 0.9), (0.20, 0.55), (end, 0.0)],
                scale=[(0.0, 0.25), (0.09, 0.9), (end, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 8.0, 5.0))])
    model.layer("Sparks", make_cone_sparks(16, 0.45, 8.0, 62.0, 5.0, 1.4, 13), SPARKS, duration=0.32, strength=2.4, tint=spark, alpha=[(0.0, 1.0), (0.12, 0.8), (0.32, 0.0)], scale=[(0.0, 0.2), (0.10, 0.9), (0.32, 1.15)])
    return build_show(model, "kBoltLaunchSec")


def build_ice_puff() -> bytes:
    """An Ice Shot hits: the cold goes on through the body. A white cone opens ahead (+Y), steam rolls out of it and frost dust flies along. About 110 long. Origin at the point of impact."""
    model = EffectModel("IcePuff", loop=False)
    end = SHOW_SEC["kIcePuffSec"]
    model.layer("Flash", merged([make_star(9, 48.0, 3.4, 11), make_glow_ball(64.0, 64.0, 0.0)]), GLOW, duration=0.16, strength=0.9, tint=RIME, soft=10.0, alpha=[(0.0, 1.0), (0.04, 1.0), (0.09, 0.4), (0.16, 0.0)], scale=[(0.0, 0.5), (0.05, 1.0), (0.16, 1.1)])
    fan = [((0.0, 2.0, 0.0), normalize3((math.cos(a) * 0.50 * r, 1.0, math.sin(a) * 0.40 * r)), 78.0 + 48.0 * e, 26.0 + 16.0 * r) for a, r, e in scatter(11, 5)]
    model.layer("Cone", make_plumes(fan), SMOKE, duration=0.46, strength=1.7, tint=RIME, soft=5.0, alpha=[(0.0, 0.3), (0.03, 1.0), (0.16, 0.6), (0.46, 0.0)], scale=[(0.0, 0.2), (0.09, 0.85), (0.46, 1.14)])
    for part, (count, first, last, size, stay, level, seed) in enumerate(((13, 6.0, 58.0, (34.0, 62.0), 0.60, 1.0, 4), (13, 40.0, 112.0, (52.0, 84.0), end, 0.85, 15))):
        model.layer(f"Steam{part}", make_trail_puffs(count, first, last, *size, seed, spread=0.34), SMOKE, duration=stay, strength=1.35, tint=SNOW_FOG, cover=True, lit=0.4, haze=True, soft=6.0,
                    alpha=[(0.0, 0.0), (0.04, level), (0.18, level * 0.9), (stay * 0.55, level * 0.45), (stay, 0.0)], scale=[(0.0, 0.25), (0.09, 0.78), (0.24, 1.0), (stay, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (stay, (0.0, 14.0, 7.0))])
    for part, (count, wide, far, size, stay, seed) in enumerate(((26, 0.55, 104.0, 4.2, 0.45, 9), (30, 0.85, 88.0, 2.6, end, 17))):
        model.layer(f"Dust{part}", make_cone_sparks(count, wide, 14.0, far, size * 2.2, size * 0.7, seed), SPARKS, duration=stay, strength=2.3, tint=RIME, alpha=[(0.0, 0.0), (0.03, 1.0), (stay * 0.55, 0.7), (stay, 0.0)],
                    scale=[(0.0, 0.2), (0.10, 0.85), (stay, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (stay, (0.0, 0.0, -20.0 * part))])
    return build_show(model, "kIcePuffSec")


def build_gas_cloud() -> bytes:
    """The gas of a Gas Arrow while it hangs: a low bank of sour fog of radius 100, thick at the floor and drawn out into thin veils above the knee. Origin on the floor."""
    model = EffectModel("GasCloud", loop=True)
    sour = (0.52, 0.51, 0.29)  # Dull, as smoke is by daylight: a pure yellow looks painted on.
    model.layer("Pool", make_ragged_disc(100.0, 1.6, 2.6, 6, spokes=80, middle=0.95, uneven=0.6), SMOKE, duration=6.0, strength=1.1, tint=tuple(0.8 * c for c in sour), cover=True, lit=0.65, alpha=steady(6.0, 0.6))
    # Banks without a common beat: each one fades in and out while the others hold the cloud together. Low ones are dense, high ones let the view through.
    for part, (turn, count, spread, size, high, shade, level, seed) in enumerate(((3.1, 13, 78.0, 92.0, 13.0, 0.92, 0.95, 5), (3.7, 11, 60.0, 84.0, 34.0, 1.10, 0.62, 13), (2.6, 15, 90.0, 64.0, 9.0, 1.05, 0.90, 24),
                                                                                  (3.4, 9, 66.0, 96.0, 46.0, 1.22, 0.48, 37), (2.9, 13, 84.0, 72.0, 18.0, 0.80, 0.85, 48))):
        begin = turn * (0.5 if part % 2 else 0.0)
        keys = [(0.0, 0.0), (turn * 0.3, 1.0), (turn * 0.7, 1.0), (turn, 0.0)] if not begin else [(0.0, 1.0), (turn * 0.2, 1.0), (begin, 0.0), (turn * 0.8, 1.0), (turn, 1.0)]
        grow = [(0.0, 0.80), (turn, 1.10)] if not begin else [(0.0, 0.95), (begin, 1.10), (begin + 0.001, 0.80), (turn, 0.95)]
        rise = [(0.0, (0.0, 0.0, -6.0)), (turn, (0.0, 0.0, 14.0))] if not begin else [(0.0, (0.0, 0.0, 4.0)), (begin, (0.0, 0.0, 14.0)), (begin + 0.001, (0.0, 0.0, -6.0)), (turn, (0.0, 0.0, 4.0))]
        model.layer(f"Gas{part}", lifted(make_puffs(count, spread, size, seed, squash=0.42, tip=0.5, flat=4 if high < 20.0 else 0), high), SMOKE, duration=turn, strength=1.35, tint=tuple(c * shade for c in sour),
                    cover=True, lit=0.65, haze=True, soft=16.0, alpha=[(t, level * v) for t, v in keys], scale=grow, move=rise)
    for part, (turn, radius, size, high, way) in enumerate(((7.0, 58.0, 92.0, 30.0, 1.0), (9.0, 34.0, 78.0, 44.0, -1.0))):
        model.layer(f"Veil{part}", make_wisp_cards_ring(6, radius, size, high, WHITE), WISPS, duration=turn, strength=0.55, tint=(0.60, 0.62, 0.32), soft=12.0, haze=True, alpha=pulse(turn, 0.4, 0.65), spin=(0.0, 0.0, way))
    add_rising_motes(model, tint=(0.70, 0.72, 0.42), count=10, radius=84.0, height=58.0, size=1.8, duration=2.1, seed=5)
    return model.build()


def build_gas_burst() -> bytes:
    """The gas catches fire, radius 100: a yellow flash, dirty flames with a touch of green that roll outwards and up, then dirty smoke. Origin on the floor."""
    model = EffectModel("GasBurst", loop=False)
    end, heart, sour = SHOW_SEC["kGasBurstSec"], 34.0, (1.0, 0.82, 0.42)
    model.layer("Flash", make_glow_cards(190.0, 150.0, heart), GLOW, duration=0.18, strength=1.2, tint=paled(ACID, 0.4), soft=18.0, alpha=[(0.0, 0.8), (0.03, 1.0), (0.08, 0.4), (0.18, 0.0)],
                scale=[(0.0, 0.45), (0.04, 1.0), (0.18, 1.1)])
    model.layer("Floor", make_impact_disc(124.0, 2.0), GLOW, duration=0.75, strength=0.70, tint=(0.92, 0.66, 0.26), soft=6.0, alpha=[(0.0, 0.4), (0.05, 1.0), (0.25, 0.6), (0.75, 0.0)])
    model.layer("Ball", raised(make_fireballs(12, 56.0, 104.0, 4, flat=3), heart), FIREBALL, duration=0.52, strength=0.95, tint=(1.0, 0.76, 0.34), soft=14.0, haze=True,
                alpha=[(0.0, 0.5), (0.04, 1.0), (0.14, 0.8), (0.28, 0.4), (0.52, 0.0)], scale=[(0.0, 0.25), (0.07, 0.74), (0.18, 1.0), (0.52, 1.14)])
    for part, (count, start, length, width, seed, last) in enumerate(((20, 18.0, 84.0, 66.0, 3, 0.55), (18, 44.0, 72.0, 56.0, 8, 0.78))):
        model.layer(f"Licks{part}", raised(make_licks(count, start, length, width, seed, low=-0.05), 14.0), LICKS, duration=last, strength=1.35, tint=(0.96, 0.90, 0.58), soft=8.0,
                    alpha=[(0.0, 0.0), (0.03, 0.9), (0.14, 1.0), (last * 0.55, 0.55), (last, 0.0)], scale=[(0.0, 0.25), (0.07, 0.72), (0.18, 0.98), (last, 1.12)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 22.0))], spin=(0.0, 0.0, 0.03 - 0.06 * part))
    tongues = merged([make_flame_tongue(math.cos(a) * r * 86.0, math.sin(a) * r * 86.0, 0.0, 34.0 + 14.0 * e, 54.0 + 44.0 * e, a * 1.7, e, 0.18) for a, r, e in scatter(17, 6)])
    model.layer("Tongues", tongues, FLAME, duration=1.0, strength=0.85, tint=(0.98, 0.88, 0.52), soft=6.0, scroll=(SHADER_VAR_V_OFFSET, 1.2), alpha=[(0.0, 0.0), (0.06, 0.0), (0.14, 1.0), (0.5, 0.7), (1.0, 0.0)],
                scale=[(0.0, 0.5), (0.14, 0.95), (1.0, 1.04)])
    model.layer("Wave", torn_ring(make_ring(80.0, 102.0, 6.0, 8.0), 5), GLOW, duration=0.32, strength=0.6, tint=sour, alpha=[(0.0, 0.0), (0.03, 1.0), (0.14, 0.6), (0.32, 0.0)],
                scale=[(0.0, 0.2), (0.06, 0.72), (0.16, 0.96), (0.32, 1.06)])
    sparks = make_spark_debris_cloud(40, 24.0, 108.0, 6.0, 88.0, 9.0, 2.6, WHITE, WHITE, 5)
    model.layer("Sparks", sparks, SPARKS, duration=1.0, strength=2.8, tint=sour, alpha=[(0.0, 0.0), (0.03, 1.0), (0.45, 0.85), (1.0, 0.0)], scale=[(0.0, 0.2), (0.10, 0.8), (0.24, 1.0), (1.0, 1.08)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 10.0)), (1.0, (0.0, 0.0, 30.0))])
    model.layer("Smoke", lifted(make_puffs(20, 66.0, 84.0, 9, squash=0.7, tip=0.4, flat=3), 38.0), SMOKE, duration=end, strength=1.5, tint=(0.25, 0.27, 0.13), soft=14.0, cover=True, lit=0.75, haze=True,
                alpha=[(0.0, 0.0), (0.10, 0.0), (0.30, 0.75), (0.7, 0.5), (end, 0.0)], scale=[(0.0, 0.5), (0.2, 0.9), (end, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 44.0))])
    return build_show(model, "kGasBurstSec")


def build_snipe_ready() -> bytes:
    """The bow of Snipe at its full draw: dark air is pulled in to the arrow and its point lights up. Origin in the chest, aimed along +Y."""
    model = EffectModel("SnipeReady", loop=False)
    end, cold = SHOW_SEC["kSnipeReadySec"], (0.62, 0.90, 1.0)
    for part, (radius, last, seed) in enumerate(((46.0, 0.30, 5), (34.0, 0.40, 13))):
        lines, air = make_gusts(4, radius, 0.0, 15.0, seed, turns=(0.36, 0.55), rise=5.0, thin=0.6, play=0.25)
        add_gusts(model, f"Coil{part}", (tipped_over(lines), tipped_over(air)), tint=(0.42, 0.52, 0.78), strength=1.3, soft=4.0, line=0.45, duration=last, spin=(0.0, 1.0 - 2.0 * part, 0.0),
                  alpha=[(0.0, 0.0), (0.05, 1.0), (last * 0.6, 0.8), (last, 0.0)], scale=[(0.0, 1.2), (last, 0.14)], at=(0.0, 58.0, 0.0))
    point = (0.0, 62.0, 0.0)
    model.layer("Point", merged([shifted(make_star(9, 34.0, 2.2, 5), point), make_glow_at(point, 26.0), make_spear((0.0, 6.0, 0.0), (0.0, 92.0, 0.0), 3.4, full=0.66)]), GLOW, duration=end, strength=2.4,
                tint=paled(cold, 0.35), soft=3.0, alpha=[(0.0, 0.0), (0.18, 0.0), (0.24, 1.0), (0.32, 0.55), (end, 0.0)])
    model.layer("Ring", tipped_over(make_ring(15.0, 21.0, 0.0, 0.5, segments=36)), GLOW, duration=0.46, strength=1.5, tint=cold, alpha=[(0.0, 0.0), (0.20, 0.0), (0.23, 1.0), (0.46, 0.0)],
                scale=[(0.0, 0.2), (0.20, 0.2), (0.30, 1.1), (0.46, 1.6)], at=point)
    return build_show(model, "kSnipeReadySec")


def build_snipe_burst() -> bytes:
    """A perfectly drawn Snipe strikes, radius 100: one white needle of light through the target along +Y, the air torn into a cone behind it and dark splinters. Origin at the hit."""
    model = EffectModel("SnipeBurst", loop=False)
    end, cold = SHOW_SEC["kSnipeBurstSec"], (0.72, 0.92, 1.0)
    model.layer("Needle", merged([make_spear((0.0, -150.0, 0.0), (0.0, 130.0, 0.0), 8.0, full=0.55), tinted(make_spear((0.0, -120.0, 0.0), (0.0, 112.0, 0.0), 34.0, full=0.55), 0.22, 0.24, 0.28)]), GLOW,
                duration=0.20, strength=2.8, tint=paled(cold, 0.5), alpha=[(0.0, 1.0), (0.05, 0.9), (0.20, 0.0)])
    model.layer("Star", merged([make_star(19, 88.0, 4.4, 11), make_glow_ball(84.0, 84.0, 0.0)]), GLOW, duration=0.20, strength=1.7, tint=paled(cold, 0.4), soft=8.0, alpha=[(0.0, 1.0), (0.03, 1.0), (0.09, 0.4), (0.20, 0.0)],
                scale=[(0.0, 0.5), (0.04, 1.0), (0.20, 1.1)])
    for part, (y, wide, last, level, seed) in enumerate(((-14.0, 46.0, 0.32, 1.0, 4), (28.0, 72.0, 0.42, 0.85, 11), (66.0, 98.0, 0.54, 0.65, 19))):
        lines, air = make_gusts(6, wide, 0.0, 24.0, seed, turns=(0.13, 0.24), rise=4.0, thin=0.8, play=0.08, flare=-10.0)
        add_gusts(model, f"Cone{part}", (tipped_over(lines), tipped_over(air)), tint=cold, strength=1.5 * level, soft=6.0, line=0.7, duration=last, alpha=[(0.0, 0.0), (0.02 + 0.015 * part, 1.0), (last * 0.5, 0.5), (last, 0.0)],
                  scale=[(0.0, 0.2), (0.08, 0.84), (last, 1.08)], move=[(0.0, (0.0, y - 40.0, 0.0)), (0.09, (0.0, y, 0.0)), (last, (0.0, y + 18.0, 0.0))])
    splinters = make_shards(16, 14.0, 62.0, -46.0, 48.0, (7.0, 17.0), 2.0, 9, bright=(150, 164, 190), dark=(34, 38, 52))
    model.body("Splinters", splinters, STEEL_MATTER, duration=end, alpha=[(0.0, 0.0), (0.01, 1.0), (end - 0.2, 1.0), (end, 0.0)],
                scale=[(0.0, 0.2), (0.10, 0.85), (end, 1.5)], move=[(0.0, (0.0, 0.0, 0.0)), (0.15, (0.0, 14.0, 4.0)), (end, (0.0, 26.0, -58.0))])
    model.layer("Sparks", make_cone_sparks(30, 1.2, 26.0, 104.0, 18.0, 2.3, 6), SPARKS, duration=0.5, strength=3.2, tint=cold, alpha=[(0.0, 0.0), (0.02, 1.0), (0.2, 0.8), (0.5, 0.0)],
                scale=[(0.0, 0.2), (0.07, 0.75), (0.5, 1.15)])
    model.layer("Dark", make_puffs(13, 46.0, 72.0, 5, squash=0.9, tip=0.5), SMOKE, duration=end, strength=1.5, tint=(0.22, 0.24, 0.33), cover=True, lit=0.6, haze=True, soft=12.0,
                alpha=[(0.0, 0.0), (0.05, 0.7), (0.3, 0.5), (end, 0.0)], scale=[(0.0, 0.35), (0.12, 0.88), (end, 1.25)])
    return build_show(model, "kSnipeBurstSec")


def make_snowflake(reach: float, width: float) -> Mesh:
    """Six arms with two pairs of barbs each, in the XY plane, one arm upright."""
    parts = []
    for k in range(6):
        a = (k + 0.5) * math.tau / 6
        c, s = math.cos(a), math.sin(a)
        spot = lambda along, aside: (c * along - s * aside, s * along + c * aside)
        parts.append(make_flat_line([spot(0.0, 0.0), spot(reach * 0.5, 0.0), spot(reach, 0.0)], width, taper=0.6, fade_in=0.05, fade_out=0.15))
        for along, long in ((0.44, 0.27), (0.70, 0.19)):
            for side in (-1.0, 1.0):
                parts.append(make_flat_line([spot(reach * along, 0.0), spot(reach * (along + long * 0.6), side * reach * long * 0.8)], width * 0.8, taper=0.5, fade_in=0.02, fade_out=0.25))
    return merged(parts)


def build_ice_mark() -> bytes:
    """Freezing Mark over an enemy: a flake of ice that keeps facing the camera, splinters circling it and cold that sinks. About 44 tall, origin in its middle."""
    model = EffectModel("IceMark", loop=True)
    pale = paled(FROST, 0.45)
    faced = [model.layer("Flake", make_snowflake(14.5, 2.5), GLOW, duration=6.0, strength=1.5, tint=FROST, alpha=pulse(6.0, 0.8, 1.0)),
             model.layer("Core", make_snowflake(14.0, 1.1), GLOW, duration=6.0, strength=1.6, tint=pale, alpha=[(0.0, 1.0), (6.0, 1.0)]),
             model.layer("Edge", merged([make_arc(18.5, k / 6.0 + 0.02, 0.10, 1.2) for k in range(6)]), GLOW, duration=9.0, strength=1.1, tint=FROST, alpha=pulse(9.0, 0.6, 0.9), spin=(0.0, 0.0, 1.0)),
             model.layer("Glow", make_ring(1.0, 27.0, -0.3, 0.0, segments=32), GLOW, duration=2.4, strength=0.45, tint=(0.24, 0.52, 1.0), soft=6.0, alpha=pulse(2.4, 0.6, 1.0))]
    model.face_camera("Face", faced)
    crystals = merged([make_crystal((math.cos(a) * 19.0, math.sin(a) * 19.0, (e - 0.5) * 12.0 - 4.0), (0.25 * math.cos(a), 0.25 * math.sin(a), 1.0), 8.0 + 3.0 * e, 1.5) for a, _, e in scatter(5, 3)])
    model.layer("Crystals", crystals, GLOW, duration=3.4, strength=0.75, tint=(0.46, 0.78, 1.0), spin=(0.0, 0.0, 1.0))
    for part in range(2):
        length = 1.2 + 0.4 * part
        model.layer(f"Fall{part}", make_flecks(7, 2.0, 13.0, -8.0, 6.0, 1.7, 12 + part * 5), SPARKS, duration=length, strength=2.2, tint=(0.80, 0.93, 1.0), alpha=[(0.0, 0.0), (length * 0.25, 0.9), (length * 0.7, 0.7), (length, 0.0)],
                    move=[(0.0, (0.0, 0.0, 2.0)), (length, (0.0, 0.0, -34.0))])
    return model.build()


def build_ice_mark_burst() -> bytes:
    """The marked enemy freezes: the flake drops from over the head into the body and breaks into splinters. Lit from its first frame, so that it takes over from the held mark.

    Origin in the chest, reach about 60. The flake starts MARK_FALL above it.
    """
    model = EffectModel("IceMarkBurst", loop=False)
    end, hit = SHOW_SEC["kIceMarkBurstSec"], 0.12
    faced = [model.layer("Flake", make_snowflake(14.0, 2.8), GLOW, duration=0.15, strength=2.2, tint=paled(FROST, 0.3), alpha=[(0.0, 1.0), (hit, 1.0), (0.15, 0.0)], scale=[(0.0, 0.9), (0.05, 0.8), (hit, 0.2), (0.15, 0.06)],
                         move=[(0.0, (0.0, MARK_FALL, 0.0)), (0.04, (0.0, 0.82 * MARK_FALL, 0.0)), (hit, (0.0, 0.0, 0.0)), (0.15, (0.0, 0.0, 0.0))]),
             model.layer("Drop", make_flat_line([(0.0, MARK_FALL), (0.0, 0.6 * MARK_FALL), (0.0, 0.0)], 3.8, taper=0.45), GLOW, duration=0.19, strength=1.6, tint=FROST, alpha=[(0.0, 0.0), (0.04, 0.42), (0.10, 1.0), (0.19, 0.0)]),
             model.layer("Bloom", make_snowflake(48.0, 5.0), GLOW, duration=0.46, strength=1.3, tint=FROST, soft=4.0, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.24, 0.6), (0.46, 0.0)],
                         scale=[(0.0, 0.2), (hit, 0.2), (0.22, 1.0), (0.46, 1.2)])]
    model.face_camera("Face", faced)
    model.layer("Flash", merged([make_star(13, 50.0, 4.6, 13), make_glow_ball(58.0, 58.0, 0.0)]), GLOW, duration=0.30, strength=1.2, tint=paled(FROST, 0.35), soft=6.0, alpha=[(0.0, 0.0), (hit - 0.02, 0.0), (hit, 1.0), (hit + 0.07, 0.6), (0.30, 0.0)])
    splinters = make_flakes_of_ice([(tuple(c * (16.0 + 26.0 * ((i * 0.618) % 1.0)) for c in way), (way[0] + math.sin(2.1 * i), way[1] + math.cos(1.7 * i), way[2]), 3.2 + 3.4 * ((i * 0.414) % 1.0)) for i, way in enumerate(sphere_directions(18, -0.7, 0.8, 5))], 1.2, 5)
    model.body("Splinters", splinters, ICE_MATTER, duration=end, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.01, 1.0), (end - 0.2, 1.0), (end, 0.0)],
                scale=[(0.0, 0.2), (hit, 0.2), (0.24, 0.95), (end, 1.35)], move=[(0.0, (0.0, 0.0, 0.0)), (0.26, (0.0, 0.0, 6.0)), (end, (0.0, 0.0, -62.0))])
    model.layer("Mist", make_puffs(9, 30.0, 52.0, 5, squash=0.9), SMOKE, duration=end, strength=1.5, tint=COLD_FOG, cover=True, lit=0.7, haze=True, soft=8.0, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.05, 0.6), (0.4, 0.4), (end, 0.0)],
                scale=[(0.0, 0.3), (hit, 0.3), (0.26, 0.95), (end, 1.3)])
    model.layer("Snow", make_flecks(26, 8.0, 56.0, -34.0, 40.0, 1.9, 9), SPARKS, duration=end, strength=2.4, tint=(0.80, 0.93, 1.0), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.03, 1.0), (0.6, 0.8), (end, 0.0)],
                scale=[(0.0, 0.2), (hit, 0.2), (0.26, 0.92), (end, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (0.26, (0.0, 0.0, 3.0)), (end, (0.0, 0.0, -30.0))])
    return build_show(model, "kIceMarkBurstSec")


BOMB_HEIGHT = 36.0


def build_frost_bomb() -> bytes:
    """Frost Bomb while it waits: a dark block of clear ice with prisms grown out of it, over a patch of frost. Cold climbs past it in thin columns, and it beats like a heart. Origin on the floor."""
    model = EffectModel("FrostBomb", loop=True)
    core = (0.0, 0.0, BOMB_HEIGHT)
    prisms = [make_clear(tuple(c * 6.0 for c in way), way, 17.0 + 9.0 * ((i * 0.618) % 1.0), 4.6 + 2.6 * ((i * 0.414) % 1.0), PRISM, 8 + i, sides=5 + i % 2, rough=0.22) for i, way in enumerate(sphere_directions(13, -0.75, 0.9, 4))]
    rock = merged([make_clear((0.0, 0.0, -19.0), (0.08, 0.04, 1.0), 38.0, 18.0, BOULDER, 5, sides=8, rough=0.20, bend=0.12, thick=True), *prisms])
    add_ice(model, "Rock", rock, duration=6.0, spin=(0.0, 0.0, 1.0), at=core, alpha=[(0.0, 1.0), (6.0, 1.0)], edge=0.8)
    model.layer("Heart", make_glow_ball(88.0, 88.0, 0.0), GLOW, duration=0.9, strength=0.9, tint=(0.50, 0.74, 1.0), soft=12.0, haze=True, at=core, alpha=[(0.0, 0.45), (0.10, 1.0), (0.45, 0.55), (0.9, 0.45)])
    for part in range(3):  # Columns of cold on their way up, each round with its own beat.
        last = 1.1 + 0.27 * part
        stems = [((math.cos(a) * (10.0 + 24.0 * r), math.sin(a) * (10.0 + 24.0 * r), 2.0), (0.0, 0.0, 1.0), 58.0 + 44.0 * e, 15.0 + 9.0 * r) for a, r, e in scatter(5, 4 + 7 * part)]
        model.layer(f"Column{part}", make_plumes(stems), SMOKE, duration=last, strength=1.4, tint=SNOW_FOG, soft=8.0, cover=True, lit=0.45, haze=True, alpha=[(0.0, 0.0), (last * 0.3, 0.75), (last * 0.6, 0.55), (last, 0.0)], move=[(0.0, (0.0, 0.0, -10.0)), (last, (0.0, 0.0, 34.0))])
    drawn = make_spark_debris_cloud(20, 36.0, 74.0, -30.0, 48.0, 4.0, 1.9, WHITE, WHITE, 6)
    for part in range(2):
        last = 1.0 + 0.35 * part
        model.layer(f"Drawn{part}", drawn if part else turned(drawn, 0.7), SPARKS, duration=last, strength=2.1, tint=RIME, alpha=[(0.0, 0.0), (last * 0.3, 0.9), (last * 0.8, 0.8), (last, 0.0)], scale=[(0.0, 1.15), (last, 0.25)], at=core)
    model.layer("Frost", make_ragged_disc(62.0, 1.4, 3.0, 4, spokes=64, middle=0.8, uneven=0.5), FROST_GRAIN, duration=6.0, strength=1.9, tint=(0.80, 0.91, 1.0), cover=True, lit=0.65, alpha=[(0.0, 0.85), (6.0, 0.85)])
    for part, turn in enumerate((2.6, 3.4)):
        model.layer(f"Mist{part}", lifted(make_puffs(9, 40.0, 48.0, 5 + 7 * part, squash=0.42, tip=0.3, flat=4), 9.0), SMOKE, duration=turn, strength=1.4, tint=COLD_FOG, cover=True, lit=0.7, haze=True, soft=10.0,
                    alpha=[(0.0, 0.0), (turn * 0.3, 0.62), (turn * 0.65, 0.5), (turn, 0.0)], spin=(0.0, 0.0, 0.3), scale=[(0.0, 0.8), (turn, 1.12)])
    return model.build()


def build_frost_pulse() -> bytes:
    """One beat of a Frost Bomb: a small white plate of rime shoots out to radius 100, stays as a clear veined disc with a hard rim and fades before the next beat."""
    model = EffectModel("FrostPulse", loop=False)
    end = SHOW_SEC["kFrostPulseSec"]
    grow_out = [(0.0, 0.18), (0.12, 0.72), (0.28, 0.98), (end, 1.02)]
    hold = lambda level: [(0.0, 0.0), (0.03, level), (0.30, level * 0.85), (0.60, level * 0.6), (end, 0.0)]
    model.layer("Plate", make_ragged_disc(100.0, 1.6, 4.4, 6, spokes=84, middle=0.9, uneven=0.25), FROST_GRAIN, duration=end, strength=2.6, tint=SNOW_FOG, cover=True, lit=0.5, alpha=hold(1.0), scale=grow_out)
    model.layer("Glaze", make_ragged_disc(99.0, 1.2, 0.0, 6, spokes=84, middle=0.75, uneven=0.5), GLOW, duration=end, strength=1.0, tint=(0.80, 0.87, 0.95), cover=True, lit=0.6, alpha=hold(0.42), scale=grow_out)
    model.layer("Veins", make_ragged_disc(97.0, 2.2, 2.6, 8, spokes=84, middle=0.8, uneven=0.2), CRACKS, duration=end, strength=2.8, tint=RIME, cover=True, lit=0.3, alpha=hold(1.0), scale=grow_out)
    model.layer("Rim", torn_ring(make_ring(93.0, 102.0, 3.0, 3.0, segments=60), 4), GLOW, duration=end, strength=1.1, tint=RIME, cover=True, lit=0.4, alpha=hold(0.7), scale=grow_out)
    model.layer("Light", make_impact_disc(112.0, 2.6), GLOW, duration=0.55, strength=0.55, tint=RIME, soft=6.0, alpha=[(0.0, 0.0), (0.03, 1.0), (0.20, 0.5), (0.55, 0.0)], scale=grow_out[:3] + [(0.55, 1.0)])
    add_gusts(model, "Wave", make_gusts(10, 98.0, 6.0, 30.0, 6, turns=(0.12, 0.20), rise=4.0, thin=0.8, play=0.06), tint=RIME, strength=1.8, soft=6.0, line=1.0, duration=end,
              alpha=[(0.0, 0.0), (0.03, 1.0), (0.32, 0.5), (end, 0.0)], scale=grow_out, spin=(0.0, 0.0, 0.04))
    model.layer("Snow", make_flecks(30, 40.0, 100.0, 3.0, 26.0, 1.7, 6), SPARKS, duration=end, strength=2.3, tint=RIME, alpha=[(0.0, 0.0), (0.06, 1.0), (0.45, 0.8), (end, 0.0)], scale=grow_out,
                move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 9.0)), (end, (0.0, 0.0, 2.0))])
    model.layer("Mist", lifted(make_puffs(13, 84.0, 46.0, 4, squash=0.4, tip=0.3, flat=4), 8.0), SMOKE, duration=end, strength=1.6, tint=SNOW_FOG, cover=True, lit=0.55, haze=True, soft=8.0,
                alpha=[(0.0, 0.0), (0.08, 0.6), (0.4, 0.4), (end, 0.0)], scale=grow_out)
    return build_show(model, "kFrostPulseSec")


def build_frost_bomb_burst() -> bytes:
    """A Frost Bomb goes off, radius 100: the cold stands up in a column, a ring of smoke rolls out under it and pieces of the clear shell are thrown over a frozen crater. Origin on the floor."""
    model = EffectModel("FrostBombBurst", loop=False)
    end, heart = SHOW_SEC["kFrostBombBurstSec"], BOMB_HEIGHT
    grow_out = [(0.0, 0.22), (0.05, 0.62), (0.13, 0.92), (0.30, 1.0)]
    model.layer("Blow", raised(make_glow_ball(190.0, 170.0, 0.0), heart), GLOW, duration=0.28, strength=1.6, tint=RIME, soft=14.0, alpha=[(0.0, 1.0), (0.06, 1.0), (0.15, 0.4), (0.28, 0.0)], scale=[(0.0, 0.6), (0.05, 1.0), (0.28, 1.1)])
    # What the eye keeps: jets of vapour that shoot up out of the middle, the outer ones shorter and leaning away.
    for part, (count, near, far, high, wide, last, seed) in enumerate(((7, 2.0, 20.0, (130.0, 210.0), 44.0, 0.62, 5), (13, 26.0, 70.0, (60.0, 120.0), 36.0, 0.80, 12))):
        stems = []
        for a, r, e in scatter(count, seed):
            out, lean = near + (far - near) * r, 0.05 + 0.30 * part
            stems.append(((math.cos(a) * out, math.sin(a) * out, 0.0), normalize3((math.cos(a) * lean, math.sin(a) * lean, 1.0)), high[0] + (high[1] - high[0]) * e, wide * (0.8 + 0.5 * r)))
        model.layer(f"Jets{part}", make_plumes(stems), SMOKE, duration=last, strength=2.2, tint=RIME, soft=8.0, cover=True, lit=0.35, haze=True, alpha=[(0.0, 0.0), (0.03, 1.0), (last * 0.4, 0.75), (last, 0.0)],
                    move=[(0.0, (0.0, 0.0, -90.0)), (0.09, (0.0, 0.0, -6.0)), (last, (0.0, 0.0, 24.0))])
    add_gusts(model, "Shock", make_gusts(11, 98.0, 9.0, 34.0, 6, turns=(0.10, 0.18), rise=5.0, thin=1.0, play=0.06), tint=RIME, strength=1.4, soft=8.0, line=0.9, duration=0.50,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.2, 0.7), (0.50, 0.0)], scale=[(0.0, 0.15), (0.06, 0.66), (0.16, 0.95), (0.50, 1.12)])
    for part, (count, near, far, size, top, land, last, seed) in enumerate(((9, 26.0, 62.0, (5.0, 9.0), 92.0, 0.62, end, 5), (17, 40.0, 96.0, (3.0, 7.5), 70.0, 0.54, end - 0.3, 12), (26, 20.0, 112.0, (1.4, 3.2), 120.0, 0.74, end - 0.6, 19))):
        shards = make_chunks(count, near, far, size[0] * 0.4, size[0] * 0.8, size, seed, long=2.4, sides=5 - part % 2, flat=0.75, clear=True)
        add_ice(model, f"Shards{part}", shards, duration=last, alpha=[(0.0, 0.0), (0.02, 1.0), (last - 0.8, 1.0), (last, 0.0)], edge=0.65, scale=[(0.0, 0.12), (land * 0.3, 0.55), (land, 0.96), (land + 0.2, 1.0), (last, 1.0)],
                move=[(0.0, (0.0, 0.0, heart)), (land * 0.35, (0.0, 0.0, top)), (land * 0.7, (0.0, 0.0, top * 0.62)), (land, (0.0, 0.0, 0.0)), (land + 0.09, (0.0, 0.0, 5.0)), (land + 0.2, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, -1.0))])
    model.layer("Crater", make_ragged_disc(74.0, 1.7, 3.0, 8, spokes=84, middle=0.9, uneven=0.4), CRACKS, duration=end, strength=2.0, tint=(0.50, 0.62, 0.74), cover=True, lit=0.75, alpha=[(0.0, 0.0), (0.05, 1.0), (end - 0.9, 0.8), (end, 0.0)], scale=grow_out + [(end, 1.0)])
    model.layer("Frost", make_ragged_disc(104.0, 1.5, 4.4, 4, spokes=96, middle=0.8, uneven=0.5), FROST_GRAIN, duration=end, strength=2.0, tint=(0.84, 0.93, 1.0), cover=True, lit=0.7,
                alpha=[(0.0, 0.0), (0.06, 0.8), (0.18, 1.0), (1.4, 0.8), (end, 0.0)], scale=grow_out + [(end, 1.0)])
    model.layer("Roll", lifted(make_puffs(26, 92.0, 66.0, 15, squash=0.6, tip=0.5, flat=4), 13.0), SMOKE, duration=1.5, strength=1.85, tint=SNOW_FOG, soft=12.0, cover=True, lit=0.55, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.95), (0.35, 0.70), (0.9, 0.3), (1.5, 0.0)], scale=[(0.0, 0.20), (0.12, 0.80), (0.32, 1.0), (1.5, 1.3)])
    model.layer("Pillar", merged([shifted(make_puffs(1, 0.1, 74.0 - 9.0 * k, 21 + k, squash=1.0, tip=0.8), (6.0 * math.cos(2.4 * k), 6.0 * math.sin(2.4 * k), 24.0 + 25.0 * k)) for k in range(6)]), SMOKE, duration=1.7, strength=1.6, tint=SNOW_FOG, soft=12.0, cover=True, lit=0.5, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.9), (0.35, 0.65), (1.0, 0.3), (1.7, 0.0)], scale=[(0.0, 0.3), (0.10, 0.85), (1.7, 1.25)], move=[(0.0, (0.0, 0.0, -10.0)), (1.7, (0.0, 0.0, 34.0))])
    model.layer("Snow", make_flecks(56, 10.0, 104.0, 6.0, 128.0, 1.9, 9), SPARKS, duration=end, strength=2.3, tint=RIME, alpha=[(0.0, 0.0), (0.04, 1.0), (1.2, 0.8), (end, 0.0)], scale=[(0.0, 0.2), (0.14, 0.92), (end, 1.08)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.35, (0.0, 0.0, 14.0)), (end, (0.0, 0.0, -42.0))])
    return build_show(model, "kFrostBombBurstSec")


def ground_line(points: Sequence[tuple[float, float]], width: float, z: float = 2.4, **ends) -> Mesh:
    return raised(make_flat_line(points, width, **ends), z)


def ring_spot(radius: float, turn: float) -> tuple[float, float]:
    return math.cos(turn * math.tau) * radius, math.sin(turn * math.tau) * radius


def build_weakness_circle() -> bytes:
    """Elemental Weakness while it gathers, radius 100: three broken arcs in fire, cold and lightning turn round a cracked triangle. Flat on the floor."""
    model = EffectModel("WeaknessCircle", loop=True)
    tints = (EMBER, FROST, VOLT)
    for part, (radius, reach, width, turn) in enumerate(((97.0, 0.27, 5.0, 7.0), (86.0, 0.20, 2.4, -5.0))):
        arcs = merged([tinted(raised(make_arc(radius, k / 3.0 + 0.03 * part, reach, width), 2.0 + part), *tints[k]) for k in range(3)])
        model.layer(f"Arcs{part}", arcs, GLOW, duration=abs(turn), strength=2.0 - 0.5 * part, spin=(0.0, 0.0, math.copysign(1.0, turn)), alpha=[(0.0, 1.0), (abs(turn), 1.0)])
    sides, glyphs = [], []
    for k in range(3):
        a, b = ring_spot(74.0, k / 3.0 + 0.25), ring_spot(74.0, (k + 1) / 3.0 + 0.25)
        mid = tuple((p + q) * 0.5 for p, q in zip(a, b))
        gap = lambda t: tuple(p + (q - p) * t for p, q in zip(a, b))
        sides += [tinted(ground_line([gap(0.03), gap(0.22), gap(0.42)], 6.0, fade_in=0.05, fade_out=0.3), *tints[k]), tinted(ground_line([gap(0.97), gap(0.78), gap(0.56)], 6.0, fade_in=0.05, fade_out=0.3), *tints[(k + 1) % 3])]
        glyphs.append(tinted(raised(make_ring(5.0, 13.0, 0.0, 0.4, segments=24), 3.0), *tints[k]))
        glyphs[-1] = shifted(glyphs[-1], (*a, 0.0))
    model.layer("Triangle", merged(sides + glyphs), GLOW, duration=9.0, strength=2.1, spin=(0.0, 0.0, -1.0), alpha=pulse(9.0, 0.9, 1.0))
    glow = merged([shifted(tinted(make_impact_disc(62.0, 1.4), *tints[k]), (*ring_spot(56.0, k / 3.0 + 0.25), 0.0)) for k in range(3)])
    model.layer("Glow", glow, GLOW, duration=9.0, strength=0.50, soft=5.0, spin=(0.0, 0.0, -1.0), alpha=pulse(9.0, 0.8, 1.0))
    for k in range(3):
        last = 1.3 + 0.2 * k
        motes = make_spark_debris_cloud(9, 60.0, 98.0, 3.0, 14.0, 5.0, 2.2, WHITE, WHITE, 5 + k * 6)
        model.layer(f"Motes{k}", motes, SPARKS, duration=last, strength=2.5, tint=tints[k], alpha=[(0.0, 0.0), (last * 0.3, 0.9), (last * 0.7, 0.7), (last, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 34.0))], scale=[(0.0, 1.0), (last, 0.8)])
    return model.build()


def build_despair_circle() -> bytes:
    """Despair while it gathers, radius 100: a dark pool whose thorns point to the middle, a violet rim and smoke that sinks inwards. Flat on the floor."""
    model = EffectModel("DespairCircle", loop=True)
    model.layer("Pool", make_ragged_disc(98.0, 1.4, 0.0, 6, spokes=72, reach=0.18, middle=1.0), GLOW, duration=8.0, strength=0.09, tint=(0.24, 0.12, 0.40), cover=True, lit=0.2, alpha=pulse(8.0, 0.70, 0.82), spin=(0.0, 0.0, 1.0))
    thorns = []
    for k in range(13):
        turn, long = k / 13.0, 40.0 + 22.0 * ((k * 0.618) % 1.0)
        bend = 0.022 * (1 if k % 2 else -1)
        thorns.append(ground_line([ring_spot(97.0, turn), ring_spot(97.0 - long * 0.5, turn + bend), ring_spot(97.0 - long, turn + bend * 0.4)], 11.0, 2.2, taper=0.05, fade_in=0.05, fade_out=0.05))
    model.layer("Thorns", merged(thorns), GLOW, duration=11.0, strength=1.3, tint=(0.46, 0.22, 1.0), spin=(0.0, 0.0, -1.0), alpha=pulse(11.0, 0.75, 1.0))
    model.layer("Rim", merged([raised(make_arc(98.0, k / 4.0, 0.21, 4.2), 2.6) for k in range(4)]), GLOW, duration=11.0, strength=1.3, tint=(0.50, 0.28, 1.0), spin=(0.0, 0.0, -1.0), alpha=pulse(11.0, 0.8, 1.0))
    model.layer("Eye", merged([raised(make_arc(23.0, 0.02 + k / 2.0, 0.44, 2.6), 2.6) for k in range(2)] + [raised(make_ring(1.0, 11.0, 0.0, 0.0, segments=24), 2.8)]), GLOW, duration=1.4, strength=1.6, tint=(0.60, 0.34, 1.0),
                alpha=[(0.0, 0.5), (0.2, 1.0), (0.7, 0.7), (1.4, 0.5)])
    model.layer("Glow", make_impact_disc(104.0, 1.8), GLOW, duration=2.8, strength=0.42, tint=(0.44, 0.10, 0.86), soft=5.0, alpha=pulse(2.8, 0.6, 1.0))
    for part, turn in enumerate((2.0, 2.7)):
        model.layer(f"Smoke{part}", lifted(make_puffs(16, 80.0, 58.0, 4 + 9 * part, squash=0.5, tip=0.3, flat=4), 12.0), SMOKE, duration=turn, strength=1.7, tint=(0.22, 0.13, 0.42), cover=True, lit=0.3, haze=True, soft=10.0,
                    alpha=[(0.0, 0.0), (turn * 0.3, 0.68), (turn * 0.7, 0.5), (turn, 0.0)], spin=(0.0, 0.0, -0.3), scale=[(0.0, 1.12), (turn, 0.55)])
    add_rising_motes(model, tint=(0.76, 0.40, 1.0), count=9, radius=80.0, height=36.0, size=2.6, duration=1.7, seed=8)
    return model.build()


def build_curse_hit(name: str, tints: Sequence[Sequence[float]], shade: Sequence[float]) -> bytes:
    """A curse takes hold: spectral fire in the colours of the curse flares up round the body, sparks rush in and dark smoke climbs off it. Origin in the chest."""
    model = EffectModel(name, loop=False)
    end, hit = SHOW_SEC["kCurseHitSec"], 0.10
    for part in range(3):
        tint, last = tints[part % len(tints)], end - 0.10 * (2 - part)
        flames = make_wisp_cards_ring(5, 17.0 + 4.0 * part, 62.0 + 8.0 * part, -14.0 + 12.0 * part, WHITE)
        model.layer(f"Flame{part}", turned(flames, 0.42 * part), WISPS, duration=last, strength=2.2, tint=tint, soft=6.0, haze=True, spin=(0.0, 0.0, 0.16 - 0.30 * (part % 2)),
                    alpha=[(0.0, 0.0), (0.05 + 0.04 * part, 1.0), (last * 0.5, 0.75), (last, 0.0)], scale=[(0.0, 0.55), (hit, 1.0), (last, 1.18)], move=[(0.0, (0.0, 0.0, -22.0)), (hit, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 26.0))])
        licks = raised(make_licks(7, 6.0, 44.0, 30.0, 5 + part * 6, low=-0.2, high=0.95), -6.0)
        model.layer(f"Lick{part}", licks, SMOKE, duration=0.5, strength=1.5, tint=tint, soft=8.0, haze=True, alpha=[(0.0, 0.0), (0.03, 1.0), (0.18, 0.7), (0.5, 0.0)], scale=[(0.0, 0.35), (hit, 0.95), (0.5, 1.2)])
        rush = turned(make_spark_debris_cloud(12, 30.0, 66.0, -44.0, 46.0, 12.0, 2.4, WHITE, WHITE, 5 + part * 6), part)
        model.layer(f"Rush{part}", rush, SPARKS, duration=0.22, strength=2.8, tint=tint, alpha=[(0.0, 0.0), (0.03, 1.0), (0.18, 0.9), (0.22, 0.0)], scale=[(0.0, 1.1), (0.22, 0.15)])
        motes = make_spark_debris_cloud(9, 12.0, 34.0, -34.0, 34.0, 4.0, 2.2, WHITE, WHITE, 8 + part * 5)
        model.layer(f"Motes{part}", motes, SPARKS, duration=end, strength=2.5, tint=paled(tint, 0.2), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.04, 1.0), (0.5, 0.8), (end, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 44.0))])
    model.layer("Smoke", make_puffs(14, 20.0, 52.0, 5, squash=1.3, tip=0.3), SMOKE, duration=end, strength=1.8, tint=tuple(shade), cover=True, lit=0.3, haze=True, soft=8.0,
                alpha=[(0.0, 0.0), (0.05, 0.7), (0.30, 0.75), (0.6, 0.4), (end, 0.0)], scale=[(0.0, 0.6), (hit, 0.95), (end, 1.25)], move=[(0.0, (0.0, 0.0, -14.0)), (end, (0.0, 0.0, 26.0))])
    model.layer("Burst", make_glow_ball(96.0, 130.0, 0.0), GLOW, duration=0.42, strength=0.8, tint=tints[0], soft=12.0, haze=True, alpha=[(0.0, 0.0), (0.03, 1.0), (0.14, 0.6), (0.42, 0.0)])
    return build_show(model, "kCurseHitSec")


def build_oil_splash() -> bytes:
    """An Oil Grenade breaks open, radius 100: black gouts leap up and outwards, a crown of oil runs to the rim and heavy drops rain back. Origin on the floor."""
    model = EffectModel("OilSplash", loop=False)
    end, black, brown = SHOW_SEC["kOilSplashSec"], (0.07, 0.05, 0.03), (0.30, 0.20, 0.09)
    grow_out = [(0.0, 0.25), (0.05, 0.62), (0.16, 0.92), (0.36, 1.0)]
    for part, (count, reach, size, seed, tint, last) in enumerate(((22, 78.0, 62.0, 3, black, 0.42), (16, 96.0, 40.0, 9, brown, 0.50))):
        model.layer(f"Gouts{part}", raised(make_gouts(count, reach, size, 6.0, 2, seed, low=0.05), 10.0), LIQUID, duration=last, strength=1.5, tint=tint, soft=6.0, cover=True, lit=0.6, haze=True,
                    alpha=[(0.0, 0.7), (0.03, 1.0), (last * 0.5, 0.9), (last, 0.0)], scale=[(0.0, 0.35), (0.04, 0.72), (0.12, 1.0), (last, 1.14)], move=[(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 0.0, 8.0)), (last, (0.0, 0.0, -14.0))])
    model.layer("Crown", make_splash_crown(26, 96.0, 34.0, 0.8, 8), SPLASH, duration=0.46, strength=1.3, tint=brown, soft=4.0, cover=True, lit=0.6, haze=True, alpha=[(0.0, 0.5), (0.04, 1.0), (0.18, 1.0), (0.30, 0.6), (0.46, 0.0)], scale=grow_out)
    model.layer("Runs", make_floor_gouts(14, 8.0, 100.0, 56.0, 2), LIQUID, duration=end, strength=1.3, tint=black, cover=True, lit=0.6, alpha=[(0.0, 0.5), (0.04, 1.0), (0.4, 0.8), (end, 0.0)], scale=grow_out)
    model.layer("Drops", raised(make_drops(40, 30.0, 108.0, 9.0, 7), 24.0), DROPS, duration=end, strength=1.5, tint=black, soft=3.0, cover=True, lit=0.6, alpha=[(0.0, 0.0), (0.03, 1.0), (0.5, 1.0), (end, 0.0)],
                scale=[(0.0, 0.25), (0.06, 0.62), (0.2, 0.95), (end, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (0.16, (0.0, 0.0, 26.0)), (0.36, (0.0, 0.0, 14.0)), (end, (0.0, 0.0, -84.0))])
    model.layer("Gloss", raised(make_drops(24, 24.0, 100.0, 7.0, 12), 26.0), DROPS, duration=0.6, strength=1.1, tint=(0.95, 0.72, 0.36), soft=3.0, alpha=[(0.0, 0.0), (0.04, 0.8), (0.3, 0.5), (0.6, 0.0)],
                scale=[(0.0, 0.25), (0.06, 0.62), (0.2, 0.95), (0.6, 1.1)], move=[(0.0, (0.0, 0.0, 0.0)), (0.16, (0.0, 0.0, 26.0)), (0.6, (0.0, 0.0, -30.0))])
    model.layer("Smoke", lifted(make_puffs(14, 62.0, 66.0, 5, squash=0.6, tip=0.4, flat=4), 20.0), SMOKE, duration=end, strength=1.5, tint=(0.26, 0.22, 0.17), cover=True, lit=0.8, haze=True, soft=10.0, alpha=[(0.0, 0.0), (0.06, 0.6), (0.35, 0.4), (end, 0.0)], scale=grow_out)
    return build_show(model, "kOilSplashSec")


def build_wind_dance() -> bytes:
    """Wind Dancer lets go of its stacks, radius 100: three storeys of wind whip outwards from the body and leaves and dust go with them. Origin at the feet."""
    model = EffectModel("WindDance", loop=False)
    end = SHOW_SEC["kWindDanceSec"]
    for part, (z, radius, begin, last, level, seed) in enumerate(((9.0, 98.0, 0.0, 0.50, 1.0, 5), (40.0, 90.0, 0.03, 0.58, 0.9, 12), (76.0, 76.0, 0.06, 0.52, 0.7, 23))):
        gusts = make_gusts(8, radius, z, 38.0, seed, turns=(0.20, 0.36), rise=9.0, thin=0.8, play=0.2, flare=10.0)
        add_gusts(model, f"Wind{part}", gusts, tint=PALE_WIND, strength=1.65 * level, soft=8.0, line=0.7, duration=last, spin=(0.0, 0.0, 0.42 if part % 2 == 0 else 0.30),
                  alpha=[(0.0, 0.0), (begin + 0.001, 0.0), (begin + 0.03, 1.0), (last * 0.55, 0.6), (last, 0.0)], scale=[(0.0, 0.18), (begin + 0.001, 0.18), (begin + 0.10, 0.74), (last * 0.6, 0.98), (last, 1.08)])
    blades = merged([make_sweep(((r - 1.6, z - 1.2), (r, z), (r + 1.6, z + 1.2)), i / 7.0, 0.11 + 0.05 * e, head=0.4, power=0.7, steps=14) for i, (_, r0, e) in enumerate(scatter(7, 9)) for r, z in ((62.0 + 34.0 * r0, 18.0 + 58.0 * e),)])
    model.layer("Blades", blades, GLOW, duration=0.34, strength=1.9, tint=paled(PALE_WIND, 0.4), spin=(0.0, 0.0, 0.32), alpha=[(0.0, 0.0), (0.04, 1.0), (0.16, 0.7), (0.34, 0.0)], scale=[(0.0, 0.25), (0.10, 0.82), (0.34, 1.1)])
    model.layer("Press", make_ground_disc(99.0, 1.2, 3.0, 60, 150), SWIRL, duration=0.45, strength=1.1, tint=PALE_WIND, soft=6.0, alpha=[(0.0, 0.0), (0.03, 1.0), (0.45, 0.0)], scale=[(0.0, 0.2), (0.12, 0.85), (0.45, 1.05)])
    leaves = make_flakes(26, 26.0, 98.0, 6.0, 70.0, 4.6, 6, tones=(120, 220))
    model.layer("Leaves", leaves, GLOW, duration=end, strength=1.0, tint=(0.74, 0.88, 0.62), cover=True, lit=0.8, spin=(0.0, 0.0, 0.42), alpha=[(0.0, 0.0), (0.04, 1.0), (0.6, 0.9), (end, 0.0)],
                scale=[(0.0, 0.25), (0.14, 0.82), (end, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 14.0)), (end, (0.0, 0.0, 0.0))])
    model.layer("Dust", lifted(make_puffs(16, 86.0, 50.0, 5, squash=0.42, tip=0.3, flat=5), 10.0), SMOKE, duration=end, strength=1.5, tint=(0.62, 0.62, 0.58), soft=10.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.05, 0.8), (0.35, 0.5), (end, 0.0)], scale=[(0.0, 0.3), (0.12, 0.8), (end, 1.15)], spin=(0.0, 0.0, 0.12))
    return build_show(model, "kWindDanceSec")


def build_ghost_dance() -> bytes:
    """Ghost Dance spends a shroud: pale shapes peel off the body, coil up round it and thin out. Origin at the feet."""
    model = EffectModel("GhostDance", loop=False)
    end, soul = SHOW_SEC["kGhostDanceSec"], (0.50, 0.95, 0.90)
    model.layer("Breath", raised(make_glow_ball(96.0, 150.0, 0.0), 62.0), GLOW, duration=0.60, strength=0.55, tint=soul, soft=14.0, haze=True, alpha=[(0.0, 0.0), (0.08, 1.0), (0.25, 0.5), (0.60, 0.0)], scale=[(0.0, 0.8), (0.60, 1.1)])
    for part, (radius, low, high, begin, last, seed) in enumerate(((46.0, 8.0, 78.0, 0.0, 0.95, 5), (38.0, 34.0, 80.0, 0.08, 1.15, 12), (30.0, 60.0, 74.0, 0.18, end, 23))):
        gusts = make_gusts(3, radius, 0.0, 26.0, seed, turns=(0.40, 0.62), rise=14.0, thin=0.6, play=0.2, flare=5.0)
        add_gusts(model, f"Soul{part}", gusts, tint=soul, strength=1.5, soft=6.0, line=0.45, duration=last, spin=(0.0, 0.0, -1.15), scale=[(0.0, 1.15), (last, 0.55)],
                  alpha=[(0.0, 0.0), (begin + 0.001, 0.0), (begin + 0.08, 1.0), (last * 0.6, 0.6), (last, 0.0)], move=[(0.0, (0.0, 0.0, low)), (begin + 0.001, (0.0, 0.0, low)), (last, (0.0, 0.0, low + high))])
    for part, (spin, last, seed) in enumerate(((0.45, 1.0, 4), (-0.35, 1.25, 11))):
        wisps = raised(make_wisp_cards_ring(5, 27.0, 78.0, 0.0, WHITE), 0.0)
        model.layer(f"Shape{part}", turned(wisps, part * 0.6), WISPS, duration=last, strength=1.7, tint=(0.56, 1.0, 0.92), soft=6.0, spin=(0.0, 0.0, spin), alpha=[(0.0, 0.0), (0.10 + 0.08 * part, 1.0), (last * 0.5, 0.6), (last, 0.0)],
                    scale=[(0.0, 0.7), (last, 1.5)], move=[(0.0, (0.0, 0.0, 42.0)), (last, (0.0, 0.0, 112.0))])
    for part, (last, seed) in enumerate(((0.9, 5), (end, 16))):
        motes = make_spark_debris_cloud(20, 14.0, 52.0, 4.0, 96.0, 5.0, 2.2, WHITE, WHITE, seed)
        model.layer(f"Motes{part}", motes, SPARKS, duration=last, strength=2.6, tint=paled(soul, 0.2), spin=(0.0, 0.0, -0.4), alpha=[(0.0, 0.0), (0.10, 1.0), (last * 0.6, 0.8), (last, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 58.0))],
                    scale=[(0.0, 1.0), (last, 0.75)])
    return build_show(model, "kGhostDanceSec")


# ---------------------------------------------------------------------------
# Elemental spells redrawn against the original clips
# ---------------------------------------------------------------------------
# Ice is white and grey with a hint of blue and hides what is behind it; lightning is a deep violet trunk with a pale core.
# Light alone cannot show either in daylight, so both have a covering layer under the glowing one.
RIME = (0.88, 0.94, 1.0)
SNOW_FOG = (0.70, 0.75, 0.81)  # Cold air, not white paint: the ice in it has to stay the brightest thing.
ICE_LIGHT, ICE_DARK = (246, 250, 255), (132, 160, 196)
INDIGO = (0.21, 0.19, 0.98)
VIOLET_CORE = (0.60, 0.60, 1.0)
ARC_LENGTH = 200.0


def make_trail_puffs(count: int, first: float, last: float, size_from: float, size_to: float, seed: int, *, spread: float = 0.2) -> Mesh:
    """Smoke cards strung out behind a projectile that flies along +Y, larger and thinner with distance."""
    rng = random.Random(seed)
    parts = []
    for i in range(count):
        k = (i + rng.random() * 0.7) / count
        size = size_from + (size_to - size_from) * k
        verts, tris = make_puffs(1, 0.1, size, seed * 31 + i, squash=0.9, tip=1.0)
        a, off = rng.uniform(0.0, math.tau), size * spread * rng.random()
        at = (math.cos(a) * off, first + (last - first) * k, math.sin(a) * off)
        shown = min(1.0, (1.0 - k) * 1.5) * min(1.0, 0.45 + 2.5 * k)
        parts.append(([(tuple(p[j] + at[j] for j in range(3)), uv, (*c[:3], round(c[3] * shown))) for p, uv, c in verts], tris))
    return merged(parts)


def add_bolt(model: EffectModel, label: str, path: Sequence, width: float, *, duration: float, alpha: Sequence[tuple[float, float]], level: float = 1.0, **ends) -> None:
    """One stroke of lightning: a covering violet trunk, the air it lights up and a thin pale core."""
    dim = lambda k: [(t, v * k) for t, v in alpha]
    model.layer(f"{label}Air", make_bolt_ribbon(path[::2], width * 4.2, **ends), GLOW, duration=duration, strength=0.80 * level, tint=INDIGO, alpha=dim(1.0))
    model.layer(f"{label}Trunk", make_bolt_ribbon(path, width * 1.5, **ends), GLOW, duration=duration, strength=1.25, tint=(0.33, 0.30, 1.0), cover=True, lit=0.0, alpha=dim(min(1.0, 0.95 * level)))
    model.layer(f"{label}Core", make_bolt_ribbon(path, width * 0.46, **ends), GLOW, duration=duration, strength=2.3 * level, tint=(0.80, 0.80, 1.0), alpha=dim(1.0))


def make_coil(radius: tuple[float, float], length: tuple[float, float], turns: float, start: float, width: float, *, steps: int = 26) -> Mesh:
    """A soft strand wound round the Y axis, from the first radius and distance to the second."""
    path = []
    for i in range(steps + 1):
        k = i / steps
        a, r = (start + turns * k) * math.tau, radius[0] + (radius[1] - radius[0]) * k
        path.append((math.cos(a) * r, length[0] + (length[1] - length[0]) * k, math.sin(a) * r))
    return make_bolt_ribbon(path, width, taper=0.35, fade_in=0.12, fade_out=0.55)


def build_frost_bolt() -> bytes:
    """Frostbolt in flight along +Y: a cold light in a clear bubble with thin blades of ice whirling into it, and a long breath of frost behind."""
    model = EffectModel("FrostBolt", loop=True)
    cold = (0.56, 0.76, 1.0)
    model.layer("Heart", make_glow_ball(34.0, 34.0, 0.0), GLOW, duration=0.5, strength=1.5, tint=(0.80, 0.91, 1.0), alpha=pulse(0.5, 0.8, 1.0))
    model.layer("Halo", make_glow_ball(118.0, 118.0, 0.0), GLOW, duration=0.9, strength=0.42, tint=(0.36, 0.58, 1.0), haze=True, alpha=pulse(0.9, 0.75, 1.0))
    model.layer("Bubble", make_uv_sphere(17.0, 12, 18, WHITE, (2.0, 1.0), 0.8), SWIRL, duration=1.2, strength=1.5, tint=cold, rim=True, one_sided=True, alpha=steady(1.2, 0.9), spin=(0.0, 1.0, 0.0), scroll=(SHADER_VAR_V_OFFSET, 1.0))
    # The blades appear out at the rim, are drawn in to the light and melt there. The groups last differently long, so that some are always on their way.
    for part, (count, last, turns, seed) in enumerate(((10, 0.62, 0.55, 3), (9, 0.74, 0.60, 14), (10, 0.86, 0.70, 25), (8, 0.97, 0.75, 36))):
        blades = []
        for i, (a, r, e) in enumerate(scatter(count, seed)):
            d, y = 21.0 + 9.0 * r, -15.0 + 30.0 * e
            along = normalize3((-math.sin(a), -0.55 + 0.5 * r, math.cos(a)))
            mid = (math.cos(a) * d, y, math.sin(a) * d)
            long = 13.0 + 9.0 * e
            blade = make_clear(tuple(m - c * long * 0.5 for m, c in zip(mid, along)), along, long, 2.0 + 0.9 * r, SHARD, seed * 20 + i, sides=3 + i % 2, rough=0.30, bend=0.05)
            blades.append(blade)
        show = [(0.0, 0.0), (last * 0.22, 1.0), (last * 0.72, 1.0), (last, 0.0)]
        add_ice(model, f"Blades{part}", merged(blades), duration=last, alpha=show, edge=0.9, scale=[(0.0, 1.25), (last * 0.5, 0.95), (last, 0.35)], spin=(0.0, turns, 0.0))
    coils = merged([make_coil((25.0, 4.0), (10.0, -84.0), 0.95, k / 3.0, 11.0) for k in range(3)])
    model.layer("Coils", coils, SWIRL, duration=0.7, strength=0.9, tint=(0.60, 0.78, 1.0), alpha=steady(0.7), spin=(0.0, 1.0, 0.0))
    # Each bank drifts back and fades while the next one takes its place, so the loop has no seam.
    for part, begin in enumerate((0.0, 0.5)):
        keys = [(0.0, 0.0), (0.25, 1.0), (0.75, 1.0), (1.0, 0.0)] if begin == 0.0 else [(0.0, 1.0), (0.25, 1.0), (0.5, 0.0), (0.75, 1.0), (1.0, 1.0)]
        drift = [(0.0, (0.0, 14.0, 0.0)), (1.0, (0.0, -26.0, 0.0))] if begin == 0.0 else [(0.0, (0.0, -6.0, 0.0)), (0.5, (0.0, -26.0, 0.0)), (0.501, (0.0, 14.0, 0.0)), (1.0, (0.0, -6.0, 0.0))]
        model.layer(f"Mist{part}", make_trail_puffs(18, -22.0, -176.0, 34.0, 84.0, 5 + part * 8, spread=0.22), SMOKE, duration=1.0, strength=1.15, tint=(0.56, 0.68, 0.84), soft=8.0, cover=True, lit=0.45, haze=True,
                    alpha=[(t, 0.72 * v) for t, v in keys], move=drift)
        snow = make_orbiting_sparks(count=30, r_min=3.0, r_max=24.0, y_span=(-160.0, 10.0), size=2.6, color=WHITE, seed=9 + part * 5)
        model.layer(f"Snow{part}", snow, SPARKS, duration=1.0, strength=2.3, tint=RIME, alpha=keys, move=[(t, (x, y * 1.6, z - 4.0 * t)) for t, (x, y, z) in drift])
    model.layer("Wake", make_spear((0.0, -150.0, 0.0), (0.0, 12.0, 0.0), 44.0, full=0.86, level=0.6), GLOW, duration=0.7, strength=0.26, tint=(0.46, 0.66, 1.0), alpha=pulse(0.7, 0.75, 1.0), spin=(0.0, 1.0, 0.0))
    return model.build()


def add_frost_burst(model: EffectModel, end: float, *, hit: float = 0.0, high: float = 0.0) -> None:
    """Cold that goes off in the air, radius 100: a white blow, one thin ring, a bank of cloud and a great deal of powder snow. No ice is left of it."""
    at = lambda *keys: [(0.0, keys[0][1]), *((hit + t, v) for t, v in keys)] if hit else [*keys]
    hidden = lambda *keys: [(0.0, 0.0), *([(hit, 0.0)] if hit else []), *((hit + t, v) for t, v in keys)]
    lift = lambda mesh: raised(mesh, high)
    model.layer("Shock", lift(make_uv_sphere(92.0, 14, 24, WHITE, (3.0, 2.0), 2.0)), SWIRL, duration=hit + 0.42, strength=1.1, tint=(0.50, 0.72, 1.0), rim=True, one_sided=True, soft=8.0,
                alpha=hidden((0.01, 1.0), (0.14, 0.6), (0.42, 0.0)), scale=at((0.0, 0.12), (0.10, 0.70), (0.42, 1.08)))
    model.layer("Blow", lift(make_glow_ball(156.0, 156.0, 0.0)), GLOW, duration=hit + 0.20, strength=1.2, tint=RIME, soft=12.0,
                alpha=hidden((0.01, 1.0), (0.05, 0.9), (0.11, 0.3), (0.20, 0.0)), scale=at((0.0, 0.45), (0.05, 1.0), (0.20, 1.12)))
    model.face_camera("Face", [model.layer("Ring", torn_ring(make_ring(88.0, 98.0, 0.0, 0.0, segments=72), 5), GLOW, duration=hit + 0.30, strength=1.0, tint=RIME, soft=6.0,
                                           alpha=hidden((0.01, 0.9), (0.12, 0.6), (0.30, 0.0)), scale=at((0.0, 0.15), (0.08, 0.72), (0.30, 1.10)))], at=(0.0, 0.0, high))
    for part, (count, spread, size, last, level, seed) in enumerate(((13, 34.0, 88.0, 0.75, 0.62, 4), (18, 74.0, 74.0, end - hit, 0.50, 15))):
        model.layer(f"Cloud{part}", lift(make_puffs(count, spread, size, seed, squash=0.8, tip=0.8)), SMOKE, duration=hit + last, strength=1.4, tint=SNOW_FOG, soft=12.0, cover=True, lit=0.55, haze=True,
                    alpha=hidden((0.03, level), (0.20, level * 0.85), (last * 0.55, level * 0.42), (last, 0.0)), scale=at((0.0, 0.25), (0.10, 0.80), (0.28, 1.0), (last, 1.25)))
    # Powder: three crowds that thin out at different speeds, so that the snow hangs and does not fall as one sheet.
    for part, (count, last, size, sink, seed) in enumerate(((52, end - hit - 0.45, 3.4, 26.0, 9), (52, end - hit - 0.15, 2.6, 44.0, 21), (34, end - hit, 4.2, 60.0, 33))):
        model.layer(f"Snow{part}", lift(make_spark_debris_cloud(count, 10.0, 112.0, -56.0, 78.0, size * 1.2, size, WHITE, (255, 255, 255, 200), seed)), SPARKS, duration=hit + last, strength=2.3, tint=RIME,
                    alpha=hidden((0.02, 1.0), (last * 0.5, 0.8), (last, 0.0)), scale=at((0.0, 0.12), (0.12, 0.84), (last, 1.18)),
                    move=[(0.0, (0.0, 0.0, 0.0)), (hit + 0.2, (0.0, 0.0, 5.0)), (hit + last, (0.0, 0.0, -sink))])


def build_frost_crust() -> bytes:
    """Cold hits a body: the floor under it freezes over and a few clusters of clear prisms shoot up round the feet, all leaning the way the shot flew (+Y).
    Powder snow is thrown low and a mist creeps out. Radius 100, at most 60 high. Origin on the floor."""
    model = EffectModel("FrostCrust", loop=False)
    end = SHOW_SEC["kFrostCrustSec"]
    spread = [(0.0, 0.22), (0.08, 0.84), (0.18, 1.0), (end, 1.0)]
    model.layer("Rime", make_ragged_disc(98.0, 1.4, 4.0, 11, spokes=84, middle=0.7, uneven=0.7), FROST_GRAIN, duration=end, strength=1.6, tint=(0.76, 0.84, 0.92), cover=True, lit=0.8,
                alpha=[(0.0, 0.0), (0.05, 0.95), (0.7, 0.8), (end, 0.0)], scale=spread)
    model.layer("Veins", make_ragged_disc(92.0, 1.8, 2.8, 8, middle=0.7), CRACKS, duration=end, strength=1.7, tint=RIME, cover=True, lit=0.6, alpha=[(0.0, 0.0), (0.05, 0.8), (0.6, 0.6), (end, 0.0)], scale=spread)
    model.layer("Flash", raised(make_glow_ball(120.0, 50.0, 0.0), 12.0), GLOW, duration=0.14, strength=0.7, tint=RIME, soft=12.0, haze=True, alpha=[(0.0, 1.0), (0.05, 0.8), (0.14, 0.0)], scale=[(0.0, 0.5), (0.05, 1.0), (0.14, 1.1)])
    rng = random.Random(8)
    for part, (spots, first) in enumerate((((( -14.0, -20.0, 0.75), (20.0, -10.0, 0.85)), 0.0), (((-32.0, 16.0, 0.95), (14.0, 34.0, 1.25), (44.0, 22.0, 0.8)), 0.04), (((-20.0, 56.0, 0.9), (30.0, 66.0, 0.7)), 0.09))):
        prisms = []
        for n, (x, y, big) in enumerate(spots):
            for i in range(6):
                a, off = i * 2.39996 + n + part, (0.0 if i == 0 else 7.0 + 2.0 * i) * big
                tall = big * (50.0 if i == 0 else rng.uniform(17.0, 36.0))
                way = normalize3((math.cos(a) * (0.0 if i == 0 else 0.42) + 0.10 * rng.gauss(0.0, 1.0) + x * 0.004, math.sin(a) * (0.0 if i == 0 else 0.30) + 0.42, 1.0))
                prisms.append(make_clear((x + math.cos(a) * off, y + math.sin(a) * off, -4.0), way, tall, tall * 0.11 + 1.3, PRISM, 90 * part + 10 * n + i, sides=6, rough=0.14, bend=0.04))
        last = end - 0.06 * part
        add_ice(model, f"Prisms{part}", merged(prisms), duration=last, alpha=[(0.0, 0.0), (first, 0.0), (first + 0.01, 1.0), (last * 0.62, 1.0), (last, 0.0)], edge=0.8,
                move=[(0.0, (0.0, -14.0, -46.0)), (first + 0.001, (0.0, -14.0, -46.0)), (first + 0.07, (0.0, 1.0, 3.0)), (first + 0.14, (0.0, 0.0, 0.0)), (last * 0.62, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, -5.0))])
    add_gusts(model, "Wave", make_gusts(9, 96.0, 4.0, 18.0, 6, turns=(0.12, 0.22), rise=3.0, thin=0.8, play=0.10), tint=RIME, strength=0.9, soft=6.0, line=0.6, duration=0.38,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.18, 0.5), (0.38, 0.0)], scale=[(0.0, 0.18), (0.10, 0.80), (0.38, 1.10)])
    model.layer("Mist", lifted(make_puffs(16, 70.0, 70.0, 6, squash=0.4, tip=0.4, flat=5), 12.0), SMOKE, duration=end, strength=1.2, tint=SNOW_FOG, soft=10.0, cover=True, lit=0.8, haze=True,
                alpha=[(0.0, 0.0), (0.07, 0.6), (0.35, 0.45), (end, 0.0)], scale=[(0.0, 0.3), (0.12, 0.85), (end, 1.25)])
    model.layer("Snow", make_spark_debris_cloud(40, 14.0, 92.0, 3.0, 54.0, 3.0, 2.0, WHITE, WHITE, 14), SPARKS, duration=end, strength=1.9, tint=RIME, alpha=[(0.0, 0.0), (0.06, 1.0), (0.7, 0.7), (end, 0.0)],
                scale=[(0.0, 0.2), (0.12, 0.85), (end, 1.1)], move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 10.0)), (end, (0.0, 0.0, -22.0))])
    return build_show(model, "kFrostCrustSec")


def build_ice_rubble() -> bytes:
    """A frozen body bursts: clear broken pieces drop round its feet, bounce once and lie in rime until they melt away. Radius 100. Origin on the floor."""
    model = EffectModel("IceRubble", loop=False)
    end = SHOW_SEC["kIceRubbleSec"]
    model.layer("Rime", make_ragged_disc(90.0, 1.3, 3.8, 9, spokes=84, middle=0.75, uneven=0.6), FROST_GRAIN, duration=end, strength=1.7, tint=(0.80, 0.88, 0.95), cover=True, lit=0.75,
                alpha=[(0.0, 0.0), (0.10, 0.9), (end * 0.6, 0.8), (end, 0.0)], scale=[(0.0, 0.3), (0.14, 0.85), (0.3, 1.0), (end, 1.0)])
    for part, (count, near, far, size, drop, land, last, seed) in enumerate(((13, 10.0, 52.0, (4.6, 9.0), 66.0, 0.30, end, 3), (20, 30.0, 86.0, (2.8, 5.6), 44.0, 0.36, end - 0.2, 11), (30, 16.0, 98.0, (1.3, 3.0), 30.0, 0.44, end - 0.45, 19))):
        shards = make_chunks(count, near, far, size[0] * 0.5, size[0] * 0.9, size, seed, long=3.0, sides=4, flat=0.55, clear=True)
        add_ice(model, f"Shards{part}", shards, duration=last, alpha=[(0.0, 1.0), (last - 0.7, 1.0), (last, 0.0)], edge=0.6, scale=[(0.0, 0.18), (land * 0.5, 0.72), (land, 0.95), (land + 0.18, 1.0), (last, 1.0)],
                move=[(0.0, (0.0, 0.0, drop * 0.7)), (land * 0.4, (0.0, 0.0, drop)), (land * 0.75, (0.0, 0.0, drop * 0.45)), (land, (0.0, 0.0, 0.0)), (land + 0.08, (0.0, 0.0, 5.0 - part)), (land + 0.17, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, -1.0))])
    model.layer("Mist", lifted(make_puffs(15, 56.0, 72.0, 6, squash=0.5, tip=0.4, flat=4), 16.0), SMOKE, duration=1.3, strength=1.4, tint=SNOW_FOG, soft=10.0, cover=True, lit=0.65, haze=True,
                alpha=[(0.0, 0.0), (0.06, 0.75), (0.35, 0.5), (1.3, 0.0)], scale=[(0.0, 0.3), (0.12, 0.85), (1.3, 1.25)])
    model.layer("Snow", make_spark_debris_cloud(44, 10.0, 92.0, 4.0, 90.0, 3.4, 2.2, WHITE, WHITE, 14), SPARKS, duration=1.5, strength=2.0, tint=RIME, alpha=[(0.0, 0.0), (0.06, 1.0), (0.8, 0.7), (1.5, 0.0)],
                scale=[(0.0, 0.2), (0.12, 0.85), (1.5, 1.1)], move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 8.0)), (1.5, (0.0, 0.0, -40.0))])
    return build_show(model, "kIceRubbleSec")


def build_dart_puff() -> bytes:
    """A Frost Dart strikes: a pinprick of light, one soft ripple of air that opens back the way it came (+Y is the way it flew), powder snow and a breath of cold. Reach about 60. Origin at the point of impact."""
    model = EffectModel("DartPuff", loop=False)
    end = SHOW_SEC["kDartPuffSec"]
    model.layer("Point", merged([make_star(5, 26.0, 1.6, 4), make_glow_ball(30.0, 30.0, 0.0)]), GLOW, duration=0.12, strength=1.4, tint=RIME, soft=4.0, alpha=[(0.0, 1.0), (0.04, 0.9), (0.12, 0.0)], scale=[(0.0, 0.5), (0.03, 1.0), (0.12, 0.7)])
    model.layer("Ripple", tipped_over(make_ring(12.0, 38.0, 0.0, -9.0, segments=40)), SWIRL, duration=0.18, strength=0.7, tint=RIME, soft=4.0, haze=True, alpha=[(0.0, 0.0), (0.02, 1.0), (0.18, 0.0)], scale=[(0.0, 0.2), (0.08, 0.85), (0.18, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (0.18, (0.0, -14.0, 0.0))])
    model.layer("Breath", shifted(make_puffs(10, 17.0, 44.0, 5, squash=0.8, tip=0.8), (0.0, -10.0, 0.0)), SMOKE, duration=end, strength=1.5, tint=SNOW_FOG, cover=True, lit=0.45, haze=True, soft=6.0,
                alpha=[(0.0, 0.0), (0.03, 0.8), (0.25, 0.45), (end, 0.0)], scale=[(0.0, 0.35), (0.10, 0.85), (end, 1.35)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, -10.0, 6.0))])
    back = make_cone_sparks(34, 1.9, 6.0, 46.0, 3.4, 1.8, 9)
    model.layer("Snow", ([((x, -y, z), uv, c) for (x, y, z), uv, c in back[0]], back[1]), SPARKS, duration=end, strength=2.2, tint=RIME, alpha=[(0.0, 0.0), (0.03, 1.0), (0.4, 0.7), (end, 0.0)], scale=[(0.0, 0.2), (0.12, 0.8), (end, 1.15)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -20.0))])
    return build_show(model, "kDartPuffSec")


def build_frost_burst() -> bytes:
    """Where a Frostbolt or a frozen projectile breaks. Radius 100, origin at the point of impact."""
    model = EffectModel("FrostBurst", loop=False)
    add_frost_burst(model, SHOW_SEC["kFrostBurstSec"])
    return build_show(model, "kFrostBurstSec")


def build_ice_nova() -> bytes:
    """Ice Nova, radius 300: a torn sheet of frost runs out over the floor, pushed by a low wall of powder snow. The icicles come with build_ice_after. Origin at the feet."""
    model = EffectModel("IceNova", loop=False, size=3.0)
    end = 1.0
    out = [(0.0, 0.10), (0.06, 0.52), (0.14, 0.86), (0.28, 1.0)]
    model.layer("Flash", raised(make_glow_ball(110.0, 60.0, 0.0), 10.0), GLOW, duration=0.20, strength=1.0, tint=RIME, soft=8.0, alpha=[(0.0, 1.0), (0.04, 0.8), (0.20, 0.0)], scale=[(0.0, 0.35), (0.06, 1.0), (0.20, 1.2)])
    model.layer("Sheet", make_ragged_disc(102.0, 1.0, 3.4, 4, spokes=96, middle=0.55, uneven=0.45), FROST_GRAIN, duration=0.95, strength=1.9, tint=RIME, cover=True, lit=0.55, soft=2.0,
                alpha=[(0.0, 0.0), (0.04, 0.9), (0.30, 0.75), (0.95, 0.0)], scale=[*out, (0.95, 1.02)])
    add_gusts(model, "Front", make_gusts(14, 99.0, 4.0, 24.0, 6, turns=(0.08, 0.15), rise=4.0, thin=1.0, play=0.05), tint=RIME, strength=1.5, soft=4.0, line=1.0, duration=0.46,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.2, 0.75), (0.46, 0.0)], scale=[*out, (0.46, 1.10)])
    for part, (count, spread, size, high, level, seed) in enumerate(((17, 46.0, 62.0, 13.0, 0.85, 4), (36, 94.0, 50.0, 11.0, 1.0, 15))):
        model.layer(f"Cloud{part}", lifted(make_puffs(count, spread, size, seed, squash=0.55, tip=0.35, flat=3), high, 1.0), SMOKE, duration=end - 0.15 * (1 - part), strength=1.8, tint=SNOW_FOG, soft=6.0, cover=True, lit=0.55, haze=True,
                    alpha=[(0.0, 0.0), (0.05, level), (0.30, level * 0.7), (end - 0.15 * (1 - part), 0.0)], scale=[*out, (end - 0.15 * (1 - part), 1.18)])
    model.layer("Snow", make_spark_debris_cloud(72, 24.0, 104.0, 3.0, 40.0, 2.2, 1.3, WHITE, WHITE, 9), SPARKS, duration=end, strength=2.4, tint=RIME, alpha=[(0.0, 0.0), (0.04, 1.0), (0.5, 0.8), (end, 0.0)],
                scale=[*out, (end, 1.1)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 6.0)), (end, (0.0, 0.0, -10.0))])
    return model.build()


def build_snap(kind: str) -> bytes:
    """Snap: the consumed ailment draws in for an instant, then bursts to radius 100."""
    model = EffectModel(f"Snap{kind}", loop=False)
    hit, high = 0.07, 40.0  # The ring rushes inward before the burst, which stands at the height of a body.
    tint = {"Fire": (1.0, 0.60, 0.20), "Cold": RIME, "Lightning": VIOLET_CORE}[kind]
    model.layer("Draw", raised(make_ring(74.0, 100.0, 0.0, 6.0), 14.0), GLOW, duration=0.12, strength=1.6, tint=tint, alpha=[(0.0, 0.0), (0.03, 1.0), (hit, 0.8), (0.12, 0.0)], scale=[(0.0, 0.95), (hit, 0.18), (0.12, 0.10)])
    burst = [(0.0, 0.05), (hit, 0.08), (hit + 0.09, 0.82), (0.34, 1.0)]
    add_gusts(model, "Wave", make_gusts(13, 98.0, 8.0, 30.0, 6, turns=(0.09, 0.16), rise=5.0, thin=1.0, play=0.05), tint=tint, strength=1.6, soft=6.0, line=1.0, duration=0.52,
              alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.28, 0.7), (0.52, 0.0)], scale=[*burst, (0.52, 1.12)])
    if kind == "Cold":
        add_frost_burst(model, 1.3, hit=hit, high=high)
        model.layer("Rime", make_ragged_disc(98.0, 1.4, 3.8, 4, spokes=96, middle=0.8, uneven=0.5), FROST_GRAIN, duration=1.3, strength=2.0, tint=RIME, cover=True, lit=0.6, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.05, 0.95), (0.8, 0.7), (1.3, 0.0)],
                    scale=[*burst, (1.3, 1.0)])
        shell = make_uv_sphere(52.0, 14, 22, WHITE, (3.0, 2.0), 2.0)
        model.layer("Shell", raised(shell, high), CRACKS, duration=hit + 0.36, strength=2.4, tint=RIME, rim=True, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (hit + 0.16, 0.8), (hit + 0.36, 0.0)], scale=[(0.0, 0.5), (hit, 0.5), (hit + 0.05, 0.92), (hit + 0.36, 1.06)])
        return model.build()
    if kind == "Fire":
        model.layer("Blow", raised(merged([make_star(19, 100.0, 6.0, 11), make_glow_ball(150.0, 150.0, 0.0)]), high), GLOW, duration=0.30, strength=1.5, tint=(1.0, 0.72, 0.36), soft=12.0,
                    alpha=[(0.0, 0.0), (hit, 0.2), (hit + 0.02, 1.0), (0.15, 0.55), (0.30, 0.0)], scale=[(0.0, 0.3), (hit, 0.4), (hit + 0.05, 1.0), (0.30, 1.15)])
        model.layer("Balls", raised(make_fireballs(16, 44.0, 78.0, 5, squash=0.9), high), FIREBALL, duration=0.62, strength=1.5, tint=(1.0, 0.70, 0.34), soft=10.0,
                    alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.03, 1.0), (0.30, 0.7), (0.62, 0.0)], scale=[*burst, (0.62, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (hit, (0.0, 0.0, 0.0)), (0.62, (0.0, 0.0, 22.0))])
        model.layer("Licks", raised(make_licks(26, 14.0, 92.0, 46.0, 9), high * 0.7), LICKS, duration=0.55, strength=1.7, tint=(1.0, 0.62, 0.24), soft=6.0, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.28, 0.8), (0.55, 0.0)], scale=[*burst, (0.55, 1.18)])
        model.layer("Soot", raised(make_puffs(12, 52.0, 80.0, 6, squash=0.8), high), SMOKE, duration=1.3, strength=1.2, tint=SOOT, cover=True, lit=0.8, haze=True, soft=10.0,
                    alpha=[(0.0, 0.0), (0.20, 0.0), (0.36, 0.55), (0.8, 0.3), (1.3, 0.0)], scale=[(0.0, 0.5), (0.36, 1.0), (1.3, 1.3)], move=[(0.0, (0.0, 0.0, 0.0)), (1.3, (0.0, 0.0, 46.0))])
        for part, (last, seed) in enumerate(((0.8, 5), (1.3, 16))):
            model.layer(f"Embers{part}", make_spark_debris_cloud(36, 22.0, 118.0, 8.0, 112.0, 11.0, 3.6, WHITE, (255, 255, 255, 210), seed), SPARKS, duration=last, strength=2.7, tint=(1.0, 0.64, 0.24),
                        alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.03, 1.0), (last * 0.55, 0.85), (last, 0.0)], scale=[*burst, (last, 1.22)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 8.0)), (last, (0.0, 0.0, -28.0 * part))])
        return model.build()
    model.layer("Blow", raised(make_glow_ball(150.0, 150.0, 0.0), high), GLOW, duration=0.40, strength=0.95, tint=(0.44, 0.42, 1.0), soft=12.0, alpha=[(0.0, 0.0), (hit, 0.2), (hit + 0.02, 1.0), (0.18, 0.5), (0.40, 0.0)], scale=[(0.0, 0.3), (hit, 0.4), (hit + 0.05, 1.0), (0.40, 1.1)])
    model.layer("Ball", raised(make_uv_sphere(46.0, 12, 18, WHITE, (3.0, 2.0), 3.0), high), SWIRL, duration=0.34, strength=1.4, tint=(0.40, 0.36, 1.0), rim=True, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.34, 0.0)], scale=[*burst[:3], (0.34, 1.1)],
                scroll=(SHADER_VAR_V_OFFSET, 0.8))
    path = make_bolt_path((26.0, -10.0, 300.0), (0.0, 0.0, high), 0.05, 11, levels=5)
    add_bolt(model, "Strike", path, 13.0, duration=0.36, alpha=[(0.0, 0.0), (hit - 0.01, 0.0), (hit, 1.0), (0.13, 0.35), (0.16, 0.9), (0.36, 0.0)], fade_in=0.35)
    for part, (seed, first, last) in enumerate(((5, hit, 0.24), (13, 0.18, 0.40), (21, 0.34, 0.62))):
        arcs = raised(make_arc_ball(15, 104.0, 7.0, seed, levels=4), high)
        keys = [(0.0, 0.0), (first, 0.0), (first + 0.02, 1.0), ((first + last) * 0.5, 0.55), (last, 0.0)]
        model.layer(f"Trunks{part}", arcs, GLOW, duration=last, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True, lit=0.0, alpha=keys, scale=[(0.0, 0.6), (first, 0.6), (first + 0.05, 1.0), (last, 1.05)])
        model.layer(f"Arcs{part}", raised(make_arc_ball(15, 104.0, 2.6, seed, levels=4), high), GLOW, duration=last, strength=2.2, tint=(0.80, 0.80, 1.0), alpha=keys, scale=[(0.0, 0.6), (first, 0.6), (first + 0.05, 1.0), (last, 1.05)])
    model.layer("Runners", make_floor_runners(9, 10.0, 98.0, 5.0, 3), GLOW, duration=0.46, strength=1.6, tint=VIOLET_CORE, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.24, 0.5), (0.46, 0.0)])
    sparks = make_spark_debris_cloud(44, 24.0, 120.0, 5.0, 96.0, 13.0, 3.0, WHITE, (255, 255, 255, 205), 9)
    model.layer("Sparks", sparks, SPARKS, duration=1.0, strength=2.9, tint=(0.70, 0.68, 1.0), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.5, 0.8), (1.0, 0.0)], scale=[*burst, (1.0, 1.25)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 6.0)), (1.0, (0.0, 0.0, -46.0))])
    return model.build()


def build_arc_beam(seed: int) -> bytes:
    """One stretch of Arc from the origin to (0, 200, 0): a thick violet stroke that dims within a tenth of a second, so that the next
    enemy is struck by the brightest thing on the screen, and flickers twice on its way out."""
    model = EffectModel("ArcBeam", loop=False)
    start, end = (0.0, 0.0, 0.0), (0.0, ARC_LENGTH, 0.0)
    for part, (sway, width, keys) in enumerate(((0.060, 11.0, ((0.0, 1.0), (0.06, 1.0), (0.10, 0.25), (0.13, 0.0))),
                                                (0.075, 10.0, ((0.0, 0.0), (0.08, 0.0), (0.09, 0.55), (0.14, 0.40), (0.19, 0.0))),
                                                (0.085, 7.5, ((0.0, 0.0), (0.19, 0.0), (0.20, 0.45), (0.24, 0.15), (0.27, 0.30), (0.34, 0.0))))):
        add_bolt(model, f"Stroke{part}", make_bolt_path(start, end, sway, seed * 13 + part, levels=5), width, duration=keys[-1][0], alpha=keys)
    for part, (first, last) in enumerate(((0.05, 0.20), (0.11, 0.30), (0.18, 0.42))):
        wire = make_bolt_path(start, end, 0.11, seed * 29 + part, levels=5)
        model.layer(f"Wire{part}", merged([make_bolt_ribbon(wire, 3.0), tinted(make_bolt_ribbon(wire[::2], 15.0), 0.16, 0.14, 0.30)]), GLOW, duration=last, strength=1.5, tint=ARC_VOLT,
                    alpha=[(0.0, 0.0), (first, 0.0), (first + 0.02, 0.9), ((first + last) * 0.5, 0.45), (last, 0.0)])
    trunk = make_bolt_path(start, end, 0.060, seed * 13, levels=5)
    rng = random.Random(seed)
    forks = []
    for i in range(5):
        at = trunk[4 + i * 6]
        a, size = rng.uniform(0.0, math.tau), rng.uniform(18.0, 40.0)
        forks.append(make_bolt_ribbon(make_bolt_path(at, (at[0] + math.cos(a) * size, at[1] + size * 0.9, at[2] + math.sin(a) * size), 0.16, seed * 41 + i, levels=3), 5.0, taper=0.3, fade_out=0.6))
    model.layer("Forks", merged(forks), GLOW, duration=0.16, strength=1.7, tint=VIOLET_CORE, alpha=[(0.0, 1.0), (0.06, 0.8), (0.16, 0.0)])
    return model.build()


def build_arc_hit() -> bytes:
    """Where Arc strikes a body, about 60 across: a violet-white flash, short forks that jump about it and sparks that rain down.
    The flash is gone in a tenth of a second and the later forks are fewer, so the body can be seen to jerk."""
    model = EffectModel("ArcHit", loop=False)
    end = SHOW_SEC["kArcHitSec"]
    model.layer("Flash", merged([make_star(15, 74.0, 5.0, 9), make_glow_ball(84.0, 84.0, 0.0)]), GLOW, duration=0.10, strength=1.7, tint=(0.74, 0.74, 1.0), soft=8.0, alpha=[(0.0, 1.0), (0.03, 0.9), (0.10, 0.0)], scale=[(0.0, 0.7), (0.03, 1.0), (0.10, 0.6)])
    model.layer("Air", make_glow_ball(150.0, 150.0, 0.0), GLOW, duration=0.24, strength=0.55, tint=INDIGO, soft=14.0, haze=True, alpha=[(0.0, 1.0), (0.08, 0.6), (0.24, 0.0)])
    for part, (branches, seed, first, last, reach) in enumerate(((8, 5, 0.0, 0.13, 62.0), (6, 13, 0.09, 0.27, 56.0), (5, 21, 0.22, 0.44, 50.0))):
        keys = [(0.0, 0.0), (first + 0.001, 0.0), (first + 0.015, 1.0), ((first + last) * 0.5, 0.6), (last, 0.0)]
        model.layer(f"Trunks{part}", make_arc_ball(branches, reach, 7.5, seed, levels=4), GLOW, duration=last, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True, lit=0.0, alpha=keys)
        model.layer(f"Forks{part}", make_arc_ball(branches, reach, 2.8, seed, levels=4), GLOW, duration=last, strength=2.2, tint=(0.80, 0.80, 1.0), alpha=keys)
    for part, (count, last, drop, seed) in enumerate(((26, 0.7, 60.0, 4), (20, end, 110.0, 17))):
        model.layer(f"Sparks{part}", make_spark_debris_cloud(count, 10.0, 66.0, -16.0, 52.0, 7.0, 2.2, WHITE, WHITE, seed), SPARKS, duration=last, strength=2.8, tint=(0.66, 0.66, 1.0), alpha=[(0.0, 0.0), (0.02, 1.0), (last * 0.6, 0.9), (last, 0.0)],
                    scale=[(0.0, 0.15), (0.12, 0.8), (last, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 0.0, 9.0)), (last * 0.55, (0.0, 0.0, -drop * 0.25)), (last, (0.0, 0.0, -drop))])
    return build_show(model, "kArcHitSec")


def build_shock_burst() -> bytes:
    """Lightning that bursts over the floor, radius 220: a violet wave, runners to the rim and nests of arcs that take turns. Origin at the feet or in the body."""
    model = EffectModel("ShockBurst", loop=False, size=2.2)
    end = 0.8
    out = [(0.0, 0.10), (0.05, 0.60), (0.12, 0.90), (0.24, 1.0)]
    model.layer("Flash", raised(merged([make_star(15, 60.0, 3.0, 9), make_glow_ball(74.0, 60.0, 0.0)]), 8.0), GLOW, duration=0.16, strength=1.6, tint=(0.74, 0.74, 1.0), soft=6.0, alpha=[(0.0, 1.0), (0.04, 0.8), (0.16, 0.0)], scale=[(0.0, 0.5), (0.04, 1.0), (0.16, 0.8)])
    model.layer("Air", raised(make_glow_ball(190.0, 90.0, 0.0), 10.0), GLOW, duration=0.5, strength=0.55, tint=INDIGO, soft=14.0, haze=True, alpha=[(0.0, 1.0), (0.12, 0.6), (0.2, 0.85), (0.5, 0.0)], scale=[*out, (0.5, 1.05)])
    add_gusts(model, "Wave", make_gusts(12, 98.0, 5.0, 26.0, 6, turns=(0.09, 0.17), rise=4.0, thin=1.0, play=0.06), tint=(0.44, 0.42, 1.0), strength=1.9, soft=4.0, line=1.2, duration=0.42,
              alpha=[(0.0, 0.0), (0.02, 1.0), (0.18, 0.7), (0.42, 0.0)], scale=[*out, (0.42, 1.10)])
    for part, (seed, first, last) in enumerate(((3, 0.0, 0.17), (8, 0.12, 0.33), (15, 0.27, 0.52))):
        keys = [(0.0, 0.0), (first + 0.001, 0.0), (first + 0.02, 1.0), ((first + last) * 0.5, 0.55), (last, 0.0)]
        reach = [(0.0, 0.5), (first + 0.001, 0.5), (first + 0.06, 1.0), (last, 1.03)]
        model.layer(f"Trunks{part}", make_floor_runners(8, 6.0, 98.0, 5.4, seed), GLOW, duration=last, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True, lit=0.0, alpha=keys, scale=reach)
        model.layer(f"Runners{part}", make_floor_runners(8, 6.0, 98.0, 2.0, seed), GLOW, duration=last, strength=2.2, tint=(0.80, 0.80, 1.0), alpha=keys, scale=reach)
        model.layer(f"Nest{part}", make_arc_cloud(20, 52.0, 34.0, 26.0, 2.4, seed + 1), GLOW, duration=last, strength=2.0, tint=VIOLET_CORE, alpha=keys)
    model.layer("Sparks", make_spark_debris_cloud(46, 14.0, 104.0, 3.0, 40.0, 5.0, 1.5, WHITE, (255, 255, 255, 215), 4), SPARKS, duration=end, strength=2.8, tint=(0.66, 0.66, 1.0), alpha=[(0.0, 0.0), (0.02, 1.0), (0.4, 0.8), (end, 0.0)],
                scale=[*out, (end, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 6.0)), (end, (0.0, 0.0, -20.0))])
    return model.build()


def add_flicker(model: EffectModel, label: str, frames: Sequence[Mesh], *, step: float, strength: float, tint: Sequence[float], cover: bool = False) -> None:
    """Shapes that take turns, each for step seconds. All layers share the whole duration, so the loop closes."""
    total = step * len(frames)
    for i, mesh in enumerate(frames):
        on, off = i * step, (i + 1) * step
        keys = [(0.0, 1.0 if i == 0 else 0.0), *([(on - 0.004, 0.0), (on, 1.0)] if i else []), (off - 0.004 if i + 1 < len(frames) else total, 0.75), *([(off, 0.0), (total, 0.0)] if i + 1 < len(frames) else [])]
        model.layer(f"{label}{i}", mesh, GLOW, duration=total, strength=strength, tint=tuple(tint), alpha=keys, **({"cover": True, "lit": 0.0} if cover else {}))


def build_spark_proj() -> bytes:
    """Spark in flight along +Y: a long worm of violet lightning that never holds one course, with a bright head and sparks shed behind."""
    model = EffectModel("Spark", loop=True)
    tail, head = (0.0, -118.0, 0.0), (0.0, 30.0, 0.0)
    paths = [make_bolt_path((6.0 * math.sin(i * 2.1), tail[1] + 9.0 * (i % 3), 4.0 * math.cos(i * 1.7)), head, 0.13, 7 + i * 5, levels=4) for i in range(5)]
    second = [make_bolt_path((-10.0 * math.cos(i * 1.3), -84.0, 7.0 * math.sin(i * 2.9)), head, 0.17, 51 + i * 7, levels=4) for i in range(5)]
    add_flicker(model, "Air", [make_bolt_ribbon(p[::2], 40.0, fade_in=0.5) for p in paths], step=0.07, strength=0.85, tint=INDIGO)
    add_flicker(model, "Trunk", [make_bolt_ribbon(p, 13.0, fade_in=0.35) for p in paths], step=0.07, strength=1.25, tint=(0.33, 0.30, 1.0), cover=True)
    add_flicker(model, "Core", [merged([make_bolt_ribbon(p, 4.4, fade_in=0.35), make_bolt_ribbon(q, 2.6, fade_in=0.5)]) for p, q in zip(paths, second)], step=0.07, strength=2.3, tint=(0.80, 0.80, 1.0))
    model.layer("Head", make_glow_ball(34.0, 34.0, 0.0), GLOW, duration=0.24, strength=1.5, tint=(0.70, 0.70, 1.0), alpha=pulse(0.24, 0.7, 1.0), at=head)
    model.layer("Glow", make_glow_ball(96.0, 96.0, 0.0), GLOW, duration=0.31, strength=0.42, tint=INDIGO, haze=True, alpha=pulse(0.31, 0.65, 1.0), at=(0.0, 14.0, 0.0))
    for part in range(2):
        length = 0.35 + 0.14 * part
        sparks = make_orbiting_sparks(count=14, r_min=3.0, r_max=17.0, y_span=(-100.0, 10.0), size=3.0, color=WHITE, seed=5 + part * 7)
        model.layer(f"Sparks{part}", sparks, SPARKS, duration=length, strength=2.6, tint=(0.70, 0.68, 1.0), alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length * 0.6, 0.8), (length, 0.0)], move=[(0.0, (0.0, 10.0, 0.0)), (length, (0.0, -34.0, -9.0))])
    return model.build()


def build_ball_lightning() -> bytes:
    """Ball Lightning in flight along +Y: a dense violet ball with a white heart in a wide blue light, arcs leaping off its skin."""
    model = EffectModel("BallLightning", loop=True)
    model.layer("Light", make_glow_ball(230.0, 230.0, 0.0), GLOW, duration=0.62, strength=0.50, tint=(0.24, 0.30, 1.0), haze=True, soft=20.0, alpha=pulse(0.62, 0.8, 1.0))
    model.layer("Body", make_glow_ball(66.0, 66.0, 0.0), GLOW, duration=0.47, strength=1.2, tint=(0.40, 0.37, 1.0), cover=True, lit=0.0, alpha=pulse(0.47, 0.85, 1.0))
    model.layer("Heart", make_glow_ball(42.0, 42.0, 0.0), GLOW, duration=0.29, strength=1.7, tint=(0.82, 0.82, 1.0), alpha=pulse(0.29, 0.8, 1.0), scale=pulse(0.29, 0.92, 1.06))
    for part, (radius, turns) in enumerate(((30.0, 1.0), (25.0, -1.0))):
        model.layer(f"Skin{part}", make_uv_sphere(radius, 12, 18, WHITE, (3.0, 2.0), 2.0), SWIRL, duration=1.1 + 0.4 * part, strength=1.6, tint=(0.50, 0.47, 1.0), rim=True, alpha=[(0.0, 1.0), (1.1 + 0.4 * part, 1.0)], spin=(0.3 * 0, turns, 0.0),
                    scroll=(SHADER_VAR_V_OFFSET, 1.0))
    seeds = (5, 13, 21, 34)
    add_flicker(model, "Trunk", [make_arc_ball(9, 70.0, 7.0, seed, levels=4) for seed in seeds], step=0.09, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True)
    add_flicker(model, "Arc", [make_arc_ball(9, 70.0, 2.6, seed, levels=4) for seed in seeds], step=0.09, strength=2.2, tint=(0.80, 0.80, 1.0))
    for part in range(2):
        length = 0.6 + 0.25 * part
        model.layer(f"Sparks{part}", make_orbiting_sparks(count=14, r_min=16.0, r_max=58.0, size=3.2, color=WHITE, seed=5 + part * 7), SPARKS, duration=length, strength=2.6, tint=(0.70, 0.68, 1.0),
                    alpha=[(0.0, 0.0), (length * 0.25, 1.0), (length * 0.6, 0.8), (length, 0.0)], scale=[(0.0, 0.55), (length, 1.25)])
    return model.build()


def build_frost_dart() -> bytes:
    """Frost Darts in flight along +Y: a needle of clear ice drawn out into one thin white line, with a breath of frost behind it."""
    model = EffectModel("FrostDart", loop=True)
    needle = merged([make_splinter((0.0, 12.0, 0.0), (0.0, 1.0, 0.0), (1.0, 0.0, 0.0), 54.0, 4.2, 2.4, 0.5, bright=ICE_LIGHT, dark=ICE_DARK), make_splinter((2.2, 2.0, 1.4), (0.05, 1.0, 0.03), (0.0, 0.0, 1.0), 28.0, 2.4, 1.5, 0.2, bright=ICE_LIGHT, dark=ICE_DARK)])
    model.body("Needle", needle, ICE_MATTER, duration=0.6, alpha=[(0.0, 1.0), (0.6, 1.0)], spin=(0.0, 1.0, 0.0))
    line = merged([make_spear((0.0, -112.0, 0.0), (0.0, 42.0, 0.0), 3.6, full=0.88), tinted(make_spear((0.0, -80.0, 0.0), (0.0, 46.0, 0.0), 13.0, full=0.86), 0.16, 0.18, 0.21)])
    model.layer("Line", line, GLOW, duration=0.3, strength=1.5, tint=RIME, alpha=pulse(0.3, 0.85, 1.0))
    model.layer("Trail", make_spear((0.0, -165.0, 0.0), (0.0, 20.0, 0.0), 7.0, full=0.82, level=0.7), GLOW, duration=0.3, strength=1.1, tint=RIME, cover=True, lit=0.3, alpha=[(0.0, 0.8), (0.3, 0.8)])
    for part in range(2):
        length = 0.32 + 0.12 * part
        model.layer(f"Breath{part}", make_trail_puffs(7, -6.0, -128.0, 16.0, 34.0, 5 + part * 8), SMOKE, duration=length, strength=1.6, tint=SNOW_FOG, cover=True, lit=0.5, haze=True, alpha=[(0.0, 0.0), (length * 0.3, 0.45), (length * 0.7, 0.45), (length, 0.0)],
                    move=[(0.0, (0.0, 10.0, 0.0)), (length, (0.0, -24.0, 0.0))])
    model.layer("Snow", make_orbiting_sparks(count=16, r_min=1.0, r_max=8.0, y_span=(-120.0, 10.0), size=2.4, color=WHITE, seed=7), SPARKS, duration=0.4, strength=2.3, tint=RIME, alpha=[(0.0, 0.0), (0.1, 1.0), (0.28, 0.8), (0.4, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (0.4, (0.0, -30.0, -4.0))])
    return model.build()


# ---------------------------------------------------------------------------
# Skills that used to borrow the models of others
# ---------------------------------------------------------------------------
MOSS, SAP = (0.40, 0.56, 0.24), (0.72, 0.80, 0.44)
ROOT_DARK, ROOT_PALE = (66, 70, 34), (116, 142, 56)
MOLTEN = (1.0, 0.66, 0.26)


def falling(mesh: Mesh) -> Mesh:
    """A model that flies along +Y with its trail behind it, turned so that it drops: its front looks down."""
    return [((x, z, -y), uv, c4) for (x, y, z), uv, c4 in mesh[0]], mesh[1]


def steady(duration: float, level: float = 1.0) -> list[tuple[float, float]]:
    return [(0.0, level), (duration, level)]


def build_comet_fall(burning: bool = False) -> bytes:
    """Comet on its way down: a block of clear blue ice as wide as a man is tall with short icicles below, torn snow and a cold draught drawn out above it. Origin at its lower end.
    A burning one has used up a fire infusion: the ice stays, the trail is flame."""
    model = EffectModel("CometFallFire" if burning else "CometFall", loop=True)
    # One rough round block of deep blue ice with smaller ones frozen to it, and a crown of short icicles that points down.
    lumps = [make_clear((0.0, 0.0, 6.0), (0.06, 0.03, 1.0), 100.0, 43.0, BOULDER, 5, sides=11, rough=0.17, bend=0.12, thick=True)]
    for i, (t, k, e) in enumerate(scatter(7, 12)):
        r, z = 30.0 + 9.0 * k, 24.0 + 56.0 * e
        lumps.append(make_clear((math.cos(t) * r * 0.25, math.sin(t) * r * 0.25, z - 6.0), normalize3((math.cos(t), math.sin(t), 0.9 * (e - 0.4))), 37.0 + 11.0 * k, 25.0 + 9.0 * e, BOULDER, 60 + i, sides=6, rough=0.30, thick=True))
    add_ice(model, "Rock", merged(lumps), duration=1.6, alpha=steady(1.6), edge=0.75, spin=(0.0, 0.0, 1.0))
    teeth = []
    for i, (t, k, e) in enumerate(scatter(13, 5)):
        r = 6.0 + 26.0 * k
        teeth.append(make_clear((math.cos(t) * r, math.sin(t) * r, 24.0 + 7.0 * k), normalize3((math.cos(t) * 0.42 * k, math.sin(t) * 0.42 * k, -1.0)), 24.0 + 19.0 * e, 6.0 + 2.2 * e, NEEDLE, 90 + i, sides=5, rough=0.24, bend=0.08))
    add_ice(model, "Teeth", merged(teeth), duration=1.6, alpha=steady(1.6), edge=0.85, spin=(0.0, 0.0, 1.0))
    model.layer("Core", raised(make_glow_ball(116.0, 116.0, 0.0), 54.0), GLOW, duration=0.6, strength=0.85, tint=(1.0, 0.52, 0.22) if burning else (0.42, 0.68, 1.0), haze=True, alpha=pulse(0.6, 0.8, 1.0))
    model.layer("Light", raised(make_glow_ball(290.0, 330.0, 0.0), 70.0), GLOW, duration=0.5, strength=0.44, tint=(1.0, 0.50, 0.20) if burning else (0.66, 0.78, 0.92), haze=True, alpha=pulse(0.5, 0.85, 1.0))
    for part, begin in enumerate((0.0, 0.25)):
        keys = [(0.0, 0.0), (0.12, 1.0), (0.38, 1.0), (0.5, 0.0)] if begin == 0.0 else [(0.0, 1.0), (0.12, 1.0), (0.249, 0.0), (0.38, 1.0), (0.5, 1.0)]
        # Air torn off the edges: long and thin, laid round the lump, not a beam in its middle.
        drawn = [((math.cos(a) * (28.0 + 14.0 * r), math.sin(a) * (28.0 + 14.0 * r), 46.0 + 40.0 * e), normalize3((-math.cos(a) * 0.05, -math.sin(a) * 0.05, 1.0)), 210.0 + 190.0 * r, 34.0 + 22.0 * e) for a, r, e in scatter(9, 4 + part * 7)]
        model.layer(f"Draught{part}", make_plumes(drawn), SMOKE, duration=0.5, strength=1.5, tint=SOOT if burning else (0.80, 0.87, 0.95), cover=True, lit=0.55, haze=True, alpha=[(t, 0.55 * v) for t, v in keys],
                    move=[(0.0, (0.0, 0.0, -24.0)), (0.5, (0.0, 0.0, 60.0))])
        model.layer(f"Fog{part}", falling(make_trail_puffs(17, -40.0, -400.0, 104.0, 150.0, 5 + part * 8)), SMOKE, duration=0.5, strength=1.9, tint=SOOT if burning else SNOW_FOG, cover=True, lit=0.55, haze=True, alpha=[(t, 0.85 * v) for t, v in keys],
                    move=[(0.0, (0.0, 0.0, -20.0)), (0.5, (0.0, 0.0, 40.0))])
        model.layer(f"Snow{part}", falling(make_orbiting_sparks(count=40, r_min=16.0, r_max=66.0, y_span=(-400.0, -10.0), size=5.5, color=WHITE, seed=9 + part * 5)), SPARKS, duration=0.5, strength=2.2, tint=(1.0, 0.64, 0.26) if burning else RIME, alpha=keys,
                    move=[(0.0, (0.0, 0.0, -30.0)), (0.5, (0.0, 0.0, 90.0))])
        chips = [make_clear((math.cos(a) * (34.0 + 22.0 * r), math.sin(a) * (34.0 + 22.0 * r), 60.0 + 190.0 * e), normalize3((math.cos(a * 3.0), math.sin(a * 5.0), 0.6)), 9.0 + 10.0 * r, 2.4 + 2.2 * e, SHARD, 140 + 20 * part + i, sides=4) for i, (a, r, e) in enumerate(scatter(14, 21 + part))]
        # They break off, fly outwards and melt away.
        way = [(0.0, 0.40, -20.0), (0.5, 1.20, 80.0)] if begin == 0.0 else [(0.0, 0.80, 30.0), (0.249, 1.20, 80.0), (0.25, 0.40, -20.0), (0.5, 0.80, 30.0)]
        add_ice(model, f"Chips{part}", merged(chips), duration=0.5, alpha=keys, scale=[(t, s) for t, s, _ in way], move=[(t, (0.0, 0.0, z)) for t, _, z in way])
    if burning:
        rng = random.Random(5)
        fire = merged([shifted(make_fireballs(1, 0.1, 150.0 - 80.0 * k, 5 + i), (rng.uniform(-24.0, 24.0), rng.uniform(-24.0, 24.0), 70.0 + 330.0 * k)) for i, k in enumerate(j / 13.0 for j in range(13))])
        model.layer("Fire", fire, FIREBALL, duration=0.3, strength=0.95, ramp=FIRE_RAMP, row=0.20, haze=True, alpha=pulse(0.3, 0.8, 1.0), spin=(0.0, 0.0, 1.0))
        tongues = [make_flame_tongue(math.cos(a) * 34.0, math.sin(a) * 34.0, 24.0 + 20.0 * e, 44.0 + 16.0 * r, 150.0 + 90.0 * r, a * 1.7, e) for a, r, e in scatter(9, 14)]
        model.layer("Flames", merged(tongues), FLAME, duration=0.4, strength=1.05, ramp=FLAME_RAMP, row=0.42, scroll=(SHADER_VAR_V_OFFSET, 1.0), alpha=steady(0.4))
    return model.build()


def build_comet_surge() -> bytes:
    """Cold rushing in along the floor and climbing round the caster, once for each surge of a Comet being readied. Origin on the floor, radius 100."""
    model = EffectModel("CometSurge", loop=False)
    end = SHOW_SEC["kCometSurgeSec"]
    drawn = [(0.0, 1.30), (0.20, 0.80), (0.45, 0.60), (end, 0.52)]
    model.layer("Rime", make_ragged_disc(72.0, 1.4, 3.4, 9, spokes=84, middle=0.85, uneven=0.45), FROST_GRAIN, duration=end, strength=2.1, tint=RIME, cover=True, lit=0.55, soft=2.0,
                alpha=[(0.0, 0.0), (0.16, 0.95), (0.55, 0.75), (end, 0.0)], scale=[(0.0, 0.55), (0.22, 1.0), (end, 1.0)])
    model.layer("Light", make_impact_disc(96.0, 2.2), GLOW, duration=0.7, strength=0.42, tint=(0.56, 0.72, 1.0), soft=8.0, alpha=[(0.0, 0.0), (0.16, 1.0), (0.34, 0.5), (0.7, 0.0)])
    add_gusts(model, "Rush", make_gusts(9, 88.0, 7.0, 30.0, 8, turns=(0.14, 0.26), rise=6.0, thin=0.8, play=0.12), tint=RIME, strength=1.7, soft=6.0, line=0.9, duration=0.6,
              alpha=[(0.0, 0.0), (0.08, 1.0), (0.24, 0.8), (0.6, 0.0)], scale=drawn[:3] + [(0.6, 0.55)], spin=(0.0, 0.0, 0.22))
    # The draught that climbs the body. Each ring of it starts later and higher, so that it reads as one wave from the feet to the head.
    for part, (begin, foot, top, seed) in enumerate(((0.10, 6.0, 80.0, 5), (0.20, 26.0, 132.0, 12))):
        add_gusts(model, f"Climb{part}", make_gusts(5, 46.0, 0.0, 24.0, seed, turns=(0.20, 0.36), rise=10.0, thin=0.7, play=0.16), tint=RIME, strength=1.35, soft=8.0, line=0.7, duration=end,
                  alpha=[(0.0, 0.0), (begin, 0.0), (begin + 0.14, 0.9), (begin + 0.40, 0.55), (end, 0.0)], scale=[(0.0, 1.15), (begin, 1.15), (end, 0.72)], spin=(0.0, 0.0, 0.55 + 0.12 * part),
                  move=[(0.0, (0.0, 0.0, foot)), (begin, (0.0, 0.0, foot)), (end, (0.0, 0.0, top))])
    model.layer("Mist", lifted(make_puffs(14, 62.0, 52.0, 7, squash=0.5, tip=0.35, flat=4), 9.0), SMOKE, duration=end, strength=1.7, tint=SNOW_FOG, cover=True, lit=0.55, haze=True, soft=9.0,
                alpha=[(0.0, 0.0), (0.18, 0.55), (0.5, 0.36), (end, 0.0)], scale=[(0.0, 1.25), (0.3, 0.92), (end, 1.0)], spin=(0.0, 0.0, 0.06), move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 16.0))])
    for part, (count, seed, turn) in enumerate(((26, 6, 0.35), (22, 17, 0.55))):
        model.layer(f"Snow{part}", make_flecks(count, 26.0, 84.0, 4.0, 34.0 + 20.0 * part, 1.9, seed), SPARKS, duration=end, strength=2.5, tint=RIME, spin=(0.0, 0.0, turn),
                    alpha=[(0.0, 0.0), (0.10, 1.0), (0.6, 0.85), (end, 0.0)], scale=[(0.0, 1.2), (0.4, 0.75), (end, 0.6)], move=[(0.0, (0.0, 0.0, 0.0)), (0.25, (0.0, 0.0, 8.0)), (end, (0.0, 0.0, 74.0 + 26.0 * part))])
    return build_show(model, "kCometSurgeSec")


def build_comet_charge() -> bytes:
    """Cold gathering in the palm while a Comet is readied: a white-blue heart of light, wisps that circle it and snow that is drawn in. The runtime grows it over the wind-up."""
    model = EffectModel("CometCharge", loop=True)
    model.layer("Glow", make_glow_cards(76.0, 72.0, 0.0), GLOW, duration=0.50, strength=0.34, tint=(0.44, 0.64, 1.0), soft=8.0, alpha=pulse(0.50, 0.75, 1.0))
    model.face_camera("Heart", [
        model.layer("Halo", make_facing_glow(34.0, 3.0), GLOW, duration=0.42, strength=0.95, tint=(0.56, 0.74, 1.0), soft=5.0, alpha=pulse(0.42, 0.8, 1.0)),
        model.layer("Core", make_facing_glow(17.0, 5.0), GLOW, duration=0.30, strength=1.9, tint=(0.90, 0.95, 1.0), soft=3.0, alpha=pulse(0.30, 0.85, 1.0), scale=pulse(0.30, 0.92, 1.06))])
    model.layer("Rays", make_star(13, 24.0, 1.6, 7), GLOW, duration=0.9, strength=0.9, tint=(0.74, 0.86, 1.0), soft=2.0, alpha=pulse(0.9, 0.55, 0.9), spin=(0.0, 1.0, 0.0))
    for part, (radius, tilt, turn, length, seed) in enumerate(((15.0, (0.45, 0.0, 0.0), (0.0, 0.0, 1.0), 0.62, 4), (19.0, (1.25, 0.5, 0.0), (0.0, 0.0, -1.0), 0.84, 9))):
        for mesh, name, texture, level, thin in zip(make_gusts(3, radius, 0.0, 9.0, seed, turns=(0.34, 0.50), rise=2.0, thin=1.0, play=0.25), ("Line", "Air"), (GLOW, SWIRL), (1.3, 2.0), (0.25, 0.08)):
            model.layer(f"Wisp{part}{name}", mesh, texture, duration=length, strength=level, tint=paled(RIME, thin), soft=2.0, alpha=steady(length), spin=turn, start=tilt)
    for part, (seed, turn, length) in enumerate(((3, 0.5, 0.44), (19, -0.4, 0.60), (31, 0.3, 0.76))):
        snow = make_orbiting_sparks(count=16, r_min=20.0, r_max=46.0, y_span=(-26.0, 30.0), size=2.3, color=WHITE, seed=seed)
        model.layer(f"Drawn{part}", snow, SPARKS, duration=length, strength=2.6, tint=RIME, soft=1.0, spin=(0.0, 0.0, turn),
                    alpha=[(0.0, 0.0), (length * 0.25, 1.0), (length * 0.7, 0.9), (length, 0.0)], scale=[(0.0, 1.0), (length, 0.14)])
    model.layer("Breath", make_puffs(6, 11.0, 26.0, 5, squash=0.7, tip=0.3), SMOKE, duration=1.4, strength=1.6, tint=SNOW_FOG, cover=True, lit=0.5, haze=True, soft=4.0,
                alpha=pulse(1.4, 0.22, 0.34), spin=(0.0, 0.0, 1.0))
    return model.build()


def build_comet_hand() -> bytes:
    """The moment a Comet is called down: the gathered cold breaks out of the hand in a ring that faces where it was thrown (+Y), with snow and splinters of ice."""
    model = EffectModel("CometHand", loop=False)
    end = SHOW_SEC["kCometHandSec"]
    forward = lambda mesh: ([((x, z, y), uv, c) for (x, y, z), uv, c in mesh[0]], mesh[1])
    out = [(0.0, 0.16), (0.06, 0.60), (0.16, 0.90), (0.4, 1.12)]
    model.face_camera("Flare", [model.layer("Flash", make_facing_glow(108.0, 6.0), GLOW, duration=0.22, strength=1.25, tint=(0.80, 0.90, 1.0), soft=6.0,
                                            alpha=[(0.0, 1.0), (0.06, 0.8), (0.22, 0.0)], scale=[(0.0, 0.5), (0.05, 1.0), (0.22, 0.8)])])
    lines, air = make_gusts(8, 52.0, 2.0, 22.0, 6, turns=(0.12, 0.22), rise=3.0, thin=0.9, play=0.10)
    add_gusts(model, "Nova", (forward(lines), forward(air)), tint=RIME, strength=1.9, soft=5.0, line=1.0, duration=0.40, alpha=[(0.0, 0.0), (0.02, 1.0), (0.16, 0.7), (0.40, 0.0)], scale=out, spin=(0.0, 0.12, 0.0))
    model.layer("Snow", make_spark_debris_cloud(34, 6.0, 52.0, -24.0, 30.0, 2.8, 1.5, WHITE, WHITE, 11), SPARKS, duration=end, strength=2.6, tint=RIME, soft=1.0,
                alpha=[(0.0, 0.0), (0.04, 1.0), (0.4, 0.8), (end, 0.0)], scale=[(0.0, 0.2), (0.12, 0.8), (end, 1.15)], move=[(0.0, (0.0, 2.0, 0.0)), (0.3, (0.0, 12.0, 2.0)), (end, (0.0, 15.0, -14.0))])
    splinters = [make_clear((math.cos(a) * (8.0 + 20.0 * r), 6.0 + 8.0 * e, math.sin(a) * (8.0 + 20.0 * r)), normalize3((math.cos(a), 0.7, math.sin(a))), 7.0 + 7.0 * e, 1.3 + 1.0 * r, SHARD, 210 + i, sides=4) for i, (a, r, e) in enumerate(scatter(11, 8))]
    add_ice(model, "Splinters", merged(splinters), duration=0.5, alpha=[(0.0, 0.0), (0.02, 1.0), (0.3, 0.9), (0.5, 0.0)], edge=0.8, scale=[(0.0, 0.3), (0.14, 1.1), (0.5, 1.9)], move=[(0.0, (0.0, 0.0, 0.0)), (0.5, (0.0, 10.0, -9.0))])
    model.layer("Mist", make_puffs(9, 20.0, 40.0, 4, squash=0.8, tip=0.3), SMOKE, duration=end, strength=1.7, tint=SNOW_FOG, cover=True, lit=0.55, haze=True, soft=6.0,
                alpha=[(0.0, 0.0), (0.06, 0.6), (0.3, 0.35), (end, 0.0)], scale=[(0.0, 0.4), (0.16, 0.95), (end, 1.4)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 14.0, 4.0))])
    return build_show(model, "kCometHandSec")


def build_comet_burst() -> bytes:
    """Comet striking the ground, radius 100: a white blink, a cone of shock and a spray of clear ice, then a cracked crater with splinters strewn round it that melt away. Origin on the floor."""
    model = EffectModel("CometBurst", loop=False)
    end = SHOW_SEC["kCometBurstSec"]
    out = [(0.0, 0.20), (0.05, 0.62), (0.13, 0.90), (0.30, 1.0)]
    model.layer("Blast", raised(merged([make_star(19, 142.0, 6.0, 11), make_glow_ball(190.0, 150.0, 0.0)]), 30.0), GLOW, duration=0.28, strength=1.7, tint=(0.86, 0.92, 1.0), soft=16.0,
                alpha=[(0.0, 1.0), (0.05, 1.0), (0.12, 0.45), (0.28, 0.0)], scale=[(0.0, 0.45), (0.06, 1.0), (0.28, 1.14)])
    model.layer("Light", raised(make_glow_ball(360.0, 240.0, 0.0), 30.0), GLOW, duration=0.7, strength=0.42, tint=(0.62, 0.76, 0.94), haze=True, soft=20.0, alpha=[(0.0, 1.0), (0.16, 0.8), (0.7, 0.0)])
    model.layer("Rime", make_ragged_disc(106.0, 1.2, 3.6, 4, spokes=110, middle=0.9, uneven=0.45), FROST_GRAIN, duration=end, strength=1.9, tint=RIME, cover=True, lit=0.65, soft=2.0, alpha=[(0.0, 0.0), (0.05, 1.0), (end * 0.65, 0.9), (end, 0.0)], scale=[*out, (end, 1.0)])
    add_gusts(model, "Front", make_gusts(13, 100.0, 8.0, 36.0, 6, turns=(0.09, 0.16), rise=8.0, thin=1.0, play=0.05), tint=RIME, strength=1.8, soft=8.0, line=1.0, duration=0.46, alpha=[(0.0, 0.0), (0.02, 1.0), (0.2, 0.7), (0.46, 0.0)],
              scale=[*out, (0.46, 1.22)])
    model.layer("Crater", make_ragged_disc(66.0, 1.9, 3.2, 8, spokes=84, middle=1.0, uneven=0.35), CRACKS, duration=end, strength=2.2, tint=(0.44, 0.56, 0.70), cover=True, lit=0.8, alpha=[(0.0, 0.0), (0.05, 1.0), (end - 0.8, 0.9), (end, 0.0)], scale=[*out, (end, 1.0)])
    model.layer("Cracks", make_ground_cracks(11, 6.0, 104.0, 7.0, 7), GLOW, duration=end, strength=1.0, tint=(0.05, 0.075, 0.11), cover=True, lit=0.9, alpha=[(0.0, 0.0), (0.04, 0.95), (end - 1.0, 0.8), (end, 0.0)], scale=[(0.0, 0.25), (0.08, 1.0), (end, 1.0)])
    model.layer("Chill", raised(make_ground_cracks(11, 6.0, 104.0, 3.0, 7), 0.4), GLOW, duration=1.3, strength=1.3, tint=(0.46, 0.70, 1.0), alpha=[(0.0, 0.0), (0.04, 1.0), (0.35, 0.7), (1.3, 0.0)], scale=[(0.0, 0.25), (0.08, 1.0), (1.3, 1.0)])
    wall = [((math.cos(k / 28 * math.tau) * r, math.sin(k / 28 * math.tau) * r, z), (k / 7.0, v), (255, 255, 255, shown)) for r, z, v, shown in ((26.0, 0.0, 1.0, 0), (54.0, 30.0, 0.6, 255), (96.0, 74.0, 0.1, 0)) for k in range(29)]
    model.layer("Cone", (wall, [f for row in range(2) for k in range(28) for p in (row * 29 + k,) for f in ((p, p + 1, p + 30), (p, p + 30, p + 29))]), SWIRL, duration=0.5, strength=2.0, tint=(0.62, 0.80, 1.0), soft=8.0,
                alpha=[(0.0, 0.0), (0.02, 1.0), (0.18, 0.75), (0.5, 0.0)], scale=[(0.0, 0.20), (0.10, 0.86), (0.5, 1.45)], spin=(0.0, 0.0, 0.08))
    # Long pieces of its shell that are flung out low and flat, then crowds of splinters that go high and rain down.
    for part, (count, near, far, size, long, top, land, last, seed) in enumerate(((11, 52.0, 96.0, (5.0, 8.5), 3.0, 46.0, 0.54, end, 9), (15, 40.0, 112.0, (2.6, 5.4), 3.0, 78.0, 0.68, end - 0.1, 16), (17, 30.0, 126.0, (2.0, 4.4), 3.0, 112.0, 0.82, end - 0.2, 23), (20, 22.0, 134.0, (1.3, 3.0), 3.0, 146.0, 0.94, end - 0.3, 31), (20, 16.0, 120.0, (1.1, 2.6), 3.0, 186.0, 1.08, end - 0.4, 38))):
        shards = make_chunks(count, near, far, size[0] * 0.3, size[0] * 0.7, size, seed, long=long, sides=4, flat=0.7, clear=True)
        add_ice(model, f"Shards{part}", shards, duration=last, alpha=[(0.0, 0.0), (0.02, 1.0), (last - 0.9, 1.0), (last, 0.0)], edge=0.65, scale=[(0.0, 0.12), (land * 0.3, 0.55), (land, 0.96), (land + 0.2, 1.0), (last, 1.0)],
                move=[(0.0, (0.0, 0.0, 12.0)), (land * 0.35, (0.0, 0.0, top)), (land * 0.7, (0.0, 0.0, top * 0.62)), (land, (0.0, 0.0, 0.0)), (land + 0.09, (0.0, 0.0, 6.0 - part)), (land + 0.2, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, -1.0))])
    # The block itself, split into three heavy pieces that lie deep in the crater and rubble that rolled away from them.
    lumps = [make_clear((math.cos(t) * r, math.sin(t) * r, -deep), normalize3((math.cos(t + lean), math.sin(t + lean), up)), long, wide, BOULDER, 300 + i, sides=6, rough=0.34, bend=0.14, thick=True)
             for i, (t, lean, r, deep, up, long, wide) in enumerate(((0.5, 0.3, 24.0, 12.0, 0.9, 74.0, 26.0), (2.9, -0.5, 30.0, 10.0, 0.45, 60.0, 21.0), (4.6, 0.8, 34.0, 9.0, 0.30, 52.0, 17.0)))]
    lumps += [make_clear((math.cos(t) * (48.0 + 44.0 * k), math.sin(t) * (48.0 + 44.0 * k), -3.0), normalize3((math.cos(t * 3.0), math.sin(t * 5.0), 0.5)), 12.0 + 16.0 * e * e, 5.0 + 6.5 * e * e, BOULDER, 320 + i, sides=5, rough=0.34, thick=True) for i, (t, k, e) in enumerate(scatter(13, 44))]
    add_ice(model, "Lumps", merged(lumps), duration=end, alpha=[(0.0, 0.0), (0.03, 1.0), (end - 0.9, 1.0), (end, 0.0)], edge=0.75, scale=[(0.0, 0.35), (0.06, 0.85), (0.16, 1.0), (end, 1.0)])
    # Ice dust that stays low and clears within half a second, so that the lumps and the cracks show.
    for part, (count, spread, size, high, last, thick, seed) in enumerate(((16, 74.0, 74.0, 12.0, end - 0.6, 0.62, 4), (22, 108.0, 62.0, 9.0, end - 1.0, 0.70, 17))):
        model.layer(f"Cloud{part}", lifted(make_puffs(count, spread, size, seed, squash=0.5, tip=0.4, flat=4), high), SMOKE, duration=last, strength=1.6, tint=SNOW_FOG, soft=14.0, cover=True, lit=0.6, haze=True,
                    alpha=[(0.0, 0.0), (0.05, thick), (0.25, thick * 0.6), (0.6, thick * 0.3), (last, 0.0)], scale=[*out, (last, 1.30)])
    model.layer("Snow", make_spark_debris_cloud(80, 20.0, 128.0, 6.0, 120.0, 6.0, 3.4, WHITE, WHITE, 9), SPARKS, duration=end, strength=2.4, tint=RIME, alpha=[(0.0, 0.0), (0.04, 1.0), (end * 0.5, 0.8), (end, 0.0)], scale=[*out, (end, 1.12)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 14.0)), (end, (0.0, 0.0, -60.0))])
    return build_show(model, "kCometBurstSec")


def build_storm_orb() -> bytes:
    """Orb of Storms hanging in the air: a white-hot core inside a clear blue shell, with arcs that crawl over it. Radius 40, origin in its middle."""
    model = EffectModel("StormOrb", loop=True)
    model.layer("Light", make_glow_ball(330.0, 330.0, 0.0), GLOW, duration=0.9, strength=0.52, tint=(0.22, 0.32, 1.0), haze=True, soft=24.0, alpha=pulse(0.9, 0.82, 1.0))
    model.layer("Body", make_glow_ball(104.0, 104.0, 0.0), GLOW, duration=0.7, strength=1.1, tint=(0.34, 0.38, 1.0), cover=True, lit=0.0, alpha=pulse(0.7, 0.8, 0.95))
    model.layer("Heart", make_glow_ball(56.0, 56.0, 0.0), GLOW, duration=0.37, strength=2.1, tint=(0.84, 0.88, 1.0), alpha=pulse(0.37, 0.85, 1.0), scale=pulse(0.37, 0.93, 1.05))
    shell = [make_arc(42.0, k / 4.0 + 0.02 * k, 0.21, 4.2, fade=0.2) for k in range(4)]
    model.face_camera("Shell", [model.layer("Rim", merged(shell), GLOW, duration=1.4, strength=1.5, tint=(0.56, 0.66, 1.0), alpha=pulse(1.4, 0.75, 1.0), spin=(0.0, 0.0, 1.0)),
                                model.layer("Rim2", make_ring(33.0, 45.0, 0.0, 0.0), GLOW, duration=1.1, strength=0.75, tint=(0.36, 0.44, 1.0), alpha=pulse(1.1, 0.7, 1.0))])
    for part, (radius, turns) in enumerate(((40.0, 1.0), (35.0, -1.0))):
        model.layer(f"Skin{part}", make_uv_sphere(radius, 12, 18, WHITE, (3.0, 2.0), 2.0), SWIRL, duration=2.1 + 0.6 * part, strength=1.5, tint=(0.46, 0.52, 1.0), rim=True, alpha=steady(2.1 + 0.6 * part), spin=(0.0, 0.0, turns), scroll=(SHADER_VAR_V_OFFSET, 1.0))
    seeds = (5, 13, 21, 34, 55)
    add_flicker(model, "Trunk", [make_arc_ball(8, 78.0, 6.0, seed, levels=4) for seed in seeds], step=0.10, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True)
    add_flicker(model, "Arc", [make_arc_ball(8, 78.0, 2.4, seed, levels=4) for seed in seeds], step=0.10, strength=2.2, tint=(0.80, 0.82, 1.0))
    return model.build()


def rim_arcs(count: int, radius: float, width: float, seed: int) -> Mesh:
    """Short strokes of lightning that lie on the floor along a circle, with gaps between them."""
    rng = random.Random(seed)
    parts = []
    for i in range(count):
        a = (i + rng.uniform(-0.3, 0.3)) / count * math.tau
        b, r0, r1 = a + rng.uniform(0.25, 0.55), radius * rng.uniform(0.86, 1.0), radius * rng.uniform(0.86, 1.0)
        path = make_bolt_path((math.cos(a) * r0, math.sin(a) * r0, 3.0), (math.cos(b) * r1, math.sin(b) * r1, 3.0 + 7.0 * rng.random()), 0.14, seed * 17 + i, levels=4, floor=1.5)
        parts.append(make_bolt_ribbon(path, width, fade_in=0.2, fade_out=0.3))
    return merged(parts)


def build_storm_ground() -> bytes:
    """Charged ground, radius 100: scorched floor with small bolts that jump out of it, crawl a little way and die, and sparks that hop where they strike. For Orb of Storms and Blade Conduit."""
    model = EffectModel("StormGround", loop=True)
    model.layer("Scorch", make_ragged_disc(98.0, 1.4, 2.4, 6, spokes=84, middle=0.75, uneven=0.7), SMOKE, duration=6.0, strength=0.35, tint=(0.16, 0.15, 0.17), cover=True, lit=0.7, soft=1.5, alpha=steady(6.0, 0.62))
    rng = random.Random(9)
    # Eight pictures of a tenth of a second or so each. In every one a few bolts leave the floor at new places, and the edge gets its share so that the radius can be read.
    frames, halos = [], []
    for s in range(8):
        thin, wide = [], []
        for i in range(6):
            a, r = rng.uniform(0.0, math.tau), 92.0 * math.sqrt(rng.uniform(0.70, 1.0) if i < 3 else rng.uniform(0.02, 0.60))
            b, long = (a + math.pi * 0.5 + rng.gauss(0.0, 0.3) if i < 3 else rng.uniform(0.0, math.tau)), rng.uniform(22.0, 46.0)
            foot, end = (math.cos(a) * r, math.sin(a) * r, 1.0), (math.cos(a) * r + math.cos(b) * long, math.sin(a) * r + math.sin(b) * long, 1.0)
            top = tuple(0.5 * (p + q) for p, q in zip(foot[:2], end[:2])) + (rng.uniform(7.0, 22.0),)
            path = make_bolt_path(foot, top, 0.16, s * 31 + i, levels=3, floor=0.8) + make_bolt_path(top, end, 0.16, s * 47 + i, levels=3, floor=0.8)[1:]
            thin.append(make_bolt_ribbon(path, 1.25, fade_in=0.10, fade_out=0.35))
            wide.append(tinted(make_bolt_ribbon(path[::2], 9.0, fade_in=0.15, fade_out=0.35), 0.34, 0.34, 0.50))
            spot = make_glow_ball(20.0, 12.0, 0.0)
            wide.append(tinted(([(tuple(c + f for c, f in zip(p, foot)), uv, c4) for p, uv, c4 in spot[0]], spot[1]), 0.30, 0.32, 0.46))
        frames.append(merged(thin))
        halos.append(merged(wide))
    add_flicker(model, "Bolt", frames, step=0.115, strength=2.4, tint=(0.86, 0.90, 1.0))
    add_flicker(model, "Halo", halos, step=0.115, strength=0.8, tint=(0.66, 0.72, 1.0))
    for part, (last, count, seed) in enumerate(((0.55, 12, 5), (0.7, 10, 16), (0.45, 8, 27))):
        model.layer(f"Sparks{part}", make_spark_debris_cloud(count, 8.0, 96.0, 1.0, 12.0, 6.0, 1.1, WHITE, WHITE, seed), SPARKS, duration=last, strength=2.6, tint=(0.80, 0.84, 1.0), alpha=[(0.0, 0.0), (0.04, 1.0), (last * 0.6, 0.8), (last, 0.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (last * 0.4, (0.0, 0.0, 14.0)), (last, (0.0, 0.0, -4.0))])
    return model.build()


def grained(face: Sequence[Sequence[float]], points: Sequence[Sequence[float]], tile: float) -> list[tuple[float, float]]:
    """Where a grained texture lies on points of one flat face when it is laid on from the side.

    A face that runs along that side view would smear the grain into parallel lines, so it takes the grain from the front, the end or above instead."""
    a, b, c = face
    n = normalize3(cross3(tuple(q - p for p, q in zip(a, b)), tuple(q - p for p, q in zip(a, c))))
    if abs(0.7 * n[0] - n[1]) > 0.45:
        return [((x + 0.7 * y) / tile, z / tile) for x, y, z in points]
    u, v = max(((1, 2), (0, 2), (0, 1)), key=lambda pair: abs(n[3 - sum(pair)]))
    return [(p[u] / tile, p[v] / tile) for p in points]


def rimed(mesh: Mesh, tile: float, grow: float = 1.02) -> Mesh:
    """A skin just outside the mesh for a grained texture, so that plain faces look like frosted ice."""
    verts, tris = [], []
    for face in mesh[1]:
        points = [(x * grow, y * grow + (0.6 if y > 0.0 else -0.6), z) for x, y, z in (mesh[0][i][0] for i in face)]
        tris.append((len(verts), len(verts) + 1, len(verts) + 2))
        verts += [(p, uv, (255, 255, 255, mesh[0][i][2][3])) for i, p, uv in zip(face, points, grained(points, points, tile))]
    return verts, tris


def foot_rime(mesh: Mesh, tile: float) -> Mesh:
    """Frost on the feet of closed pieces that stand on the floor. It clings to their faces and ends in an uneven line 8 to 16 up."""
    skin, faces = swollen(outward(mesh), 0.24)
    verts, tris = [], []
    for face in faces:
        points = [skin[i][0] for i in face]
        left = [12.0 + 2.5 * math.sin(x * 0.28) + 1.5 * math.cos(y * 0.51) - z for x, y, z in points]
        kept = []
        for i in range(3):
            a, b = left[i - 1], left[i]
            if (a > 0.0) != (b > 0.0):
                kept.append((tuple(p + (q - p) * a / (a - b) for p, q in zip(points[i - 1], points[i])), 0))
            if b > 0.0:
                kept.append((points[i], round(255 * min(1.0, b / 10.0))))
        first = len(verts)
        verts += [(p, uv, (255, 255, 255, shown)) for (p, shown), uv in zip(kept, grained(points, [p for p, _ in kept], tile))]
        tris += [(first, first + i - 1, first + i) for i in range(2, len(kept))]
    return verts, tris


def build_ice_wall(seed: int) -> bytes:
    """One stretch of Frost Wall, 78 wide along X and up to 165 tall: a few thick pillars of old glacier ice grown into one another, broad at the foot and blunt at the top. Origin on the floor; +Y is the caster's forward."""
    rng = random.Random(seed)
    model = EffectModel("IceWall", loop=True)
    pillars, stubs = [], []
    for i in range(4):
        x, high = -31.0 + 20.6 * i + rng.uniform(-3.0, 3.0), rng.uniform(118.0, 165.0) if i in (1, 2) else rng.uniform(84.0, 138.0)
        pillars.append(make_hewn((x, rng.uniform(-5.0, 5.0), -5.0), (rng.uniform(-0.10, 0.10), rng.uniform(-0.08, 0.08), 1.0), high, rng.uniform(17.0, 21.5), PILLAR, seed * 5 + i, sides=7, rough=0.20, bend=0.45))
    for i in range(6):
        side = 1.0 if i % 2 else -1.0
        stubs.append(make_hewn((-34.0 + 13.6 * i + rng.uniform(-3.0, 3.0), side * rng.uniform(11.0, 17.0), -4.0), (rng.uniform(-0.12, 0.12), side * rng.uniform(0.10, 0.30), 1.0), rng.uniform(30.0, 68.0), rng.uniform(8.5, 13.0), PILLAR, seed * 11 + i, sides=6, rough=0.24, bend=0.3))
    wall = merged(pillars)
    # Solid, unlike the other ice. See-through walls showed the enemies behind them and looked like tinted plastic next to this one (compared in game at noon, against the sun, at dusk and at night, 2026-12-31).
    model.body("Pillars", wall, GLACIER_MATTER, duration=2.0, alpha=steady(2.0))
    model.body("Stubs", merged(stubs), GLACIER_MATTER, duration=2.0, alpha=steady(2.0))
    # Rime lies on the upper parts only: it fades out towards the foot, where the ice is dark.
    coat = rimed(wall, 54.0, 1.015)
    model.layer("Grain", ([(p, uv, (255, 255, 255, round(255 * min(1.0, max(0.0, (p[2] - 24.0) / 90.0))))) for p, uv, _ in coat[0]], coat[1]), FROST_GRAIN, duration=2.0, strength=1.4, tint=RIME, cover=True, lit=0.6, alpha=steady(2.0, 0.8))
    # A flat patch of frost on the floor showed as a white line wherever the ground fell away under the wall, so it clings to the ice instead.
    model.layer("Rime", foot_rime(merged([*pillars, *stubs]), 30.0), FROST_GRAIN, duration=2.0, strength=1.9, tint=RIME, cover=True, lit=0.65, alpha=steady(2.0, 0.55))
    for part, begin in enumerate((0.0, 1.0)):
        keys = [(0.0, 0.0), (0.5, 1.0), (1.5, 1.0), (2.0, 0.0)] if begin == 0.0 else [(0.0, 1.0), (0.5, 1.0), (0.999, 0.0), (1.5, 1.0), (2.0, 1.0)]
        model.layer(f"Breath{part}", lifted(make_puffs(7, 36.0, 48.0, seed + part * 9, squash=0.5, tip=0.3), 12.0), SMOKE, duration=2.0, strength=1.7, tint=SNOW_FOG, soft=8.0, cover=True, lit=0.6, haze=True, alpha=[(t, 0.42 * v) for t, v in keys])
    return model.build()


def build_wall_break() -> bytes:
    """One stretch of Frost Wall comes down: thick blocks topple outwards from where the pillars stood, 78 wide along X, in a bank of ice dust. Origin on the floor."""
    model = EffectModel("WallBreak", loop=False)
    end = SHOW_SEC["kWallBreakSec"]
    rng = random.Random(8)
    # Three heights of block. The top ones start highest, are flung furthest and land last.
    for part, (count, low, size, out, land, last) in enumerate(((8, 24.0, (11.0, 17.0), 0.85, 0.34, end), (8, 66.0, (8.0, 13.0), 1.15, 0.46, end - 0.1), (9, 108.0, (5.0, 9.0), 1.45, 0.58, end - 0.2))):
        blocks = []
        for i in range(count):
            x, y, s = -36.0 + 72.0 * (i + rng.uniform(0.1, 0.9)) / count, rng.choice((-1.0, 1.0)) * rng.uniform(12.0, 44.0) * out, rng.uniform(*size)
            way = normalize3((rng.gauss(0.0, 1.0), rng.gauss(0.0, 1.0), rng.gauss(0.0, 0.5)))
            blocks.append(make_hewn((x * (1.0 + 0.25 * out) - way[0] * s, y - way[1] * s, s * 0.45 - way[2] * s), way, s * 2.6, s * 0.85, BLOCK if i % 2 else CHUNK, 40 * part + i, sides=6 - part % 2, rough=0.30, bend=0.1))
        deep = max(p[2] for p, _, _ in merged(blocks)[0]) + 4.0
        # The slab's picture keeps its gloss in the alpha channel, so this ice cannot fade. The blocks sink into the floor instead.
        model.body(f"Blocks{part}", merged(blocks), GLACIER_MATTER, duration=last, alpha=steady(last), scale=[(0.0, 0.62), (land, 0.97), (land + 0.2, 1.0), (last, 1.0)],
                   move=[(0.0, (0.0, 0.0, low)), (land * 0.35, (0.0, 0.0, low * 0.93)), (land * 0.7, (0.0, 0.0, low * 0.55)), (land, (0.0, 0.0, 0.0)), (land + 0.09, (0.0, 0.0, 6.0)), (land + 0.19, (0.0, 0.0, 0.0)), (last - 0.8, (0.0, 0.0, 0.0)), (last - 0.4, (0.0, 0.0, -0.3 * deep)), (last, (0.0, 0.0, -deep))])
    model.body("Crumbs", make_chunks(38, 8.0, 70.0, 1.0, 3.0, (1.6, 4.2), 23), ICE_MATTER, duration=end - 0.3, alpha=[(0.0, 0.0), (0.02, 1.0), (end - 0.8, 1.0), (end - 0.3, 0.0)], scale=[(0.0, 0.25), (0.40, 0.95), (0.60, 1.0), (end - 0.3, 1.0)],
               move=[(0.0, (0.0, 0.0, 50.0)), (0.16, (0.0, 0.0, 62.0)), (0.40, (0.0, 0.0, 20.0)), (0.54, (0.0, 0.0, 0.0)), (end - 0.8, (0.0, 0.0, 0.0)), (end - 0.3, (0.0, 0.0, -5.0))])
    model.layer("Flash", raised(make_glow_ball(120.0, 160.0, 0.0), 70.0), GLOW, duration=0.16, strength=0.7, tint=RIME, soft=12.0, haze=True, alpha=[(0.0, 1.0), (0.05, 0.7), (0.16, 0.0)])
    bank = merged([shifted(make_puffs(5, 30.0, 62.0 + 8.0 * k, 5 + k, squash=0.8, tip=0.6), (0.0, 0.0, 22.0 + 40.0 * k)) for k in range(4)])
    model.layer("Dust", bank, SMOKE, duration=1.4, strength=1.6, tint=SNOW_FOG, soft=12.0, cover=True, lit=0.6, haze=True, alpha=[(0.0, 0.0), (0.05, 0.9), (0.4, 0.6), (1.4, 0.0)], scale=[(0.0, 0.55), (0.16, 0.92), (1.4, 1.3)], move=[(0.0, (0.0, 0.0, 0.0)), (1.4, (0.0, 0.0, -26.0))])
    model.layer("Snow", make_spark_debris_cloud(56, 6.0, 84.0, 6.0, 150.0, 3.6, 2.3, WHITE, WHITE, 14), SPARKS, duration=end, strength=2.0, tint=RIME, alpha=[(0.0, 0.0), (0.05, 1.0), (0.8, 0.7), (end, 0.0)], scale=[(0.0, 0.5), (0.16, 0.92), (end, 1.12)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -60.0))])
    model.layer("Rime", make_ragged_disc(84.0, 1.3, 3.8, 9, spokes=84, middle=0.8, uneven=0.6), FROST_GRAIN, duration=end, strength=1.7, tint=(0.80, 0.88, 0.95), cover=True, lit=0.7, alpha=[(0.0, 0.6), (0.2, 0.95), (end * 0.6, 0.8), (end, 0.0)], scale=[(0.0, 0.6), (0.3, 1.0), (end, 1.0)])
    return build_show(model, "kWallBreakSec")


def twisted_roots(strands: Sequence[Sequence[Sequence[float]]], batch: Carved, tones: Sequence[tuple[int, int, int]]) -> None:
    for i, rows in enumerate(strands):
        batch.tube(tones[i % len(tones)], *rows, sides=6, phase=0.7 * i)


def add_leaves(batch: Carved, spots: Sequence[tuple[Sequence[float], float]], size: float) -> None:
    """Pointed leaves standing off a root; each is a thin closed splinter so that it shows from both sides."""
    for i, (at, turn) in enumerate(spots):
        axis = normalize3((math.cos(turn), math.sin(turn), 0.55 + 0.4 * ((i * 7) % 5) / 5.0))
        verts, tris = make_splinter(tuple(a + b * size * 0.45 for a, b in zip(at, axis)), axis, (axis[1], -axis[0], 0.4), size * (0.8 + 0.4 * ((i * 3) % 4) / 4.0), size * 0.24, 0.16, 0.3, bright=(150, 186, 66), dark=(58, 92, 30))
        first = len(batch.vertices)
        batch.vertices.extend(verts)
        batch.triangles.extend(tuple(k + first for k in t) for t in tris)


def build_vine() -> bytes:
    """A stretch of Entangle, 100 along +Y from the origin: thick roots wound round each other over torn ground, with leaves and flowers that glow."""
    model = EffectModel("Vine", loop=True)
    batch = Carved()
    strands = []
    for i, (reach, thick, waves, high) in enumerate(((13.0, 5.4, 1.0, 9.0), (17.0, 4.2, 1.5, 13.0), (21.0, 3.0, 2.0, 16.0), (27.0, 2.2, 1.5, 20.0), (9.0, 4.4, 2.0, 17.0), (31.0, 1.8, 2.5, 13.0), (15.0, 1.8, 3.0, 24.0))):
        phase = i * 1.31
        strands.append([(math.sin(phase + waves * math.tau * t) * reach * (0.35 + 0.65 * math.sin(math.pi * min(1.0, max(0.0, t)))), -8.0 + 116.0 * t,
                         1.0 + high * math.sin(phase * 1.7 + (waves + 0.5) * math.pi * t) ** 2, thick * (1.0 - 0.35 * abs(2.0 * t - 1.0) ** 2)) for t in (k / 22.0 for k in range(23))])
    twisted_roots(strands, batch, (ROOT_DARK, (84, 104, 42), ROOT_PALE))
    rng = random.Random(4)
    spots = [(strands[i % 7][2 + (i * 5) % 19][:3], rng.uniform(0.0, math.tau)) for i in range(38)]
    add_leaves(batch, spots, 13.0)
    batch.hang(model, "Roots", 2.0, BARK_MATTER, alpha=steady(2.0))
    model.layer("Soil", make_ground_cracks(6, 4.0, 46.0, 7.0, 5), GLOW, duration=2.0, strength=0.05, tint=(0.14, 0.12, 0.09), cover=True, lit=0.4, alpha=steady(2.0, 0.8), at=(0.0, 50.0, 0.0))
    blooms = [spots[i][0] for i in (1, 6, 11, 16, 20, 27, 33)]
    model.layer("Blooms", merged([make_glow_at((x, y, z + 9.0), 17.0) for x, y, z in blooms]), GLOW, duration=1.6, strength=0.8, tint=(1.0, 0.86, 0.42), alpha=pulse(1.6, 0.7, 1.0))
    model.layer("Glow", raised(make_glow_ball(120.0, 60.0, 0.0), 12.0), GLOW, duration=2.2, strength=0.16, tint=MOSS, haze=True, soft=8.0, alpha=pulse(2.2, 0.7, 1.0), at=(0.0, 50.0, 0.0))
    motes = make_orbiting_sparks(count=16, r_min=6.0, r_max=30.0, y_span=(0.0, 100.0), size=3.8, color=WHITE, seed=9)
    model.layer("Motes", motes, SPARKS, duration=1.4, strength=2.4, tint=(1.0, 0.84, 0.36), alpha=[(0.0, 0.0), (0.35, 1.0), (0.9, 0.8), (1.4, 0.0)], move=[(0.0, (0.0, 0.0, 6.0)), (1.4, (0.0, 0.0, 34.0))])
    return model.build()


def build_vine_bind(kind: int = 0) -> bytes:
    """Roots that hold a body, radius 30 and 110 tall, with leaves and glowing flowers. Origin at the feet. Kind 0 climbs round the legs to the chest, 1 ties the legs
    in thick loops and sends thin shoots up one side, 2 grips the hips from both sides and lets go above them."""
    model = EffectModel("VineBind", loop=True)
    batch = Carved()
    # Turns, top, thickness, distance and how steeply the root starts: below 1 it is up at once, above 1 it lies in loops first.
    roots = (((1.6, 112.0, 3.9, 23.0, 0.9), (-1.3, 92.0, 3.4, 27.0, 0.9), (1.9, 74.0, 3.8, 29.0, 0.9), (-1.7, 104.0, 2.6, 24.0, 0.9), (1.2, 60.0, 4.2, 31.0, 0.9), (-2.3, 118.0, 1.9, 22.0, 0.9), (2.6, 96.0, 1.7, 26.0, 0.9)),
             ((2.7, 46.0, 5.2, 27.0, 1.5), (-2.2, 38.0, 4.8, 30.0, 1.4), (1.6, 58.0, 4.0, 26.0, 1.2), (0.45, 116.0, 2.2, 22.0, 0.7), (0.30, 104.0, 1.8, 25.0, 0.6), (-0.40, 92.0, 2.4, 24.0, 0.7), (3.2, 30.0, 3.4, 33.0, 1.3)),
             ((-0.8, 72.0, 5.0, 25.0, 0.6), (0.8, 70.0, 4.6, 26.0, 0.6), (-1.1, 82.0, 3.2, 24.0, 0.7), (1.1, 64.0, 3.6, 28.0, 0.7), (-0.5, 56.0, 4.2, 30.0, 0.5), (0.6, 88.0, 2.0, 27.0, 0.8), (-1.6, 78.0, 1.8, 29.0, 1.0)))[kind]
    strands = []
    for i, (turns, top, thick, wide, steep) in enumerate(roots):
        phase = i * math.tau / 7.0 * 3.0 + 1.3 * kind
        wide += 2.4 * math.sin(2.0 * i)
        # The roots of the third kind arch away from the body at the tips.
        far = lambda t: wide + 20.0 * (1.0 - t) ** 5 + 2.6 * math.sin(17.0 * t + i) + (15.0 * max(0.0, t - 0.7) / 0.3 if kind == 2 else 0.0)
        strands.append([(math.cos(phase + turns * math.tau * t) * far(t), math.sin(phase + turns * math.tau * t) * far(t) * 0.86, -4.0 + top * t ** steep + 5.0 * math.sin(9.0 * t + i),
                         thick * (1.0 - 0.66 * t)) for t in (k / 34.0 for k in range(35))])
    twisted_roots(strands, batch, (ROOT_DARK, (84, 104, 42), ROOT_PALE))
    rng = random.Random(8 + kind)
    spots = [(strands[i % 7][2 + (i * 5) % 31][:3], rng.uniform(0.0, math.tau)) for i in range(46)]
    add_leaves(batch, spots, 12.0)
    batch.hang(model, "Roots", 2.0, BARK_MATTER, alpha=steady(2.0))
    model.layer("Blooms", merged([make_glow_at(spots[i][0], 15.0) for i in (2, 7, 9, 14, 19, 23, 26)]), GLOW, duration=1.4, strength=0.8, tint=(1.0, 0.86, 0.42), alpha=pulse(1.4, 0.7, 1.0))
    model.layer("Glow", raised(make_glow_ball(110.0, 130.0, 0.0), 52.0), GLOW, duration=1.9, strength=0.14, tint=MOSS, haze=True, soft=10.0, alpha=pulse(1.9, 0.7, 1.0))
    add_rising_motes(model, tint=(1.0, 0.84, 0.36), count=16, radius=42.0, height=92.0, size=4.0, duration=1.3, seed=11)
    return model.build()


def add_sword(batch: "Carved", foot: Sequence[float], way: Sequence[float], tall: float, wide: float, turn: float) -> None:
    """The upper part of a broadsword from foot along way: a flat body with a groove of darker steel, ground edges and a short point. turn sets which way the flat faces."""
    side = normalize3(cross3(way, (math.sin(turn), -math.cos(turn), 0.0)))
    at = lambda t, off=0.0: tuple(foot[k] + way[k] * tall * t + side[k] * off for k in range(3))
    rows = ((0.0, 1.0), (0.45, 0.94), (0.80, 0.82), (0.92, 0.55), (1.0, 0.03))
    for sign in (-1.0, 1.0):
        # Each half is a thin wedge from the thick middle out to the edge, so that the light breaks along the middle and on both bevels.
        batch.tube((126, 130, 138), *((*at(t, sign * wide * 0.23 * w), wide * 0.27 * w, wide * 0.13 * max(w, 0.2)) for t, w in rows), sides=5)
        batch.tube((206, 211, 219), *((*at(t, sign * wide * 0.47 * w), wide * 0.08 * w, wide * 0.045 * max(w, 0.2)) for t, w in rows), sides=4)
    batch.tube((74, 77, 85), *((*at(t), wide * 0.07 * w, wide * 0.15) for t, w in rows[:4]), sides=4)


def build_rend_blades() -> bytes:
    """Earthrend breaking out of the ground, radius 100: old swords stab up through the floor with their edges still hot, throw sparks and earth, and are drawn down again. Origin on the floor."""
    model = EffectModel("RendBlades", loop=False)
    end = SHOW_SEC["kRendBladesSec"]
    model.layer("Flash", raised(merged([make_star(15, 84.0, 5.0, 9), make_glow_ball(120.0, 96.0, 0.0)]), 22.0), GLOW, duration=0.20, strength=1.7, tint=(1.0, 0.80, 0.46), soft=10.0, alpha=[(0.0, 1.0), (0.05, 0.9), (0.20, 0.0)], scale=[(0.0, 0.5), (0.05, 1.0), (0.20, 1.1)])
    # Old swords, each at its own slant and turn. They stab up through the floor, stand for a moment with their edges still hot, and are drawn down again.
    for part, (count, near, far, long, wide, first, gone, seed) in enumerate(((6, 8.0, 40.0, (92.0, 132.0), 10.5, 0.0, 1.05, 7), (8, 48.0, 88.0, (54.0, 88.0), 8.0, 0.04, 0.92, 19))):
        steel, hot = Carved(), []
        for i, (a, r, e) in enumerate(scatter(count, seed)):
            a = (i + 0.5 * r) / count * math.tau
            out, tall = near + (far - near) * e, long[0] + (long[1] - long[0]) * ((i * 0.618) % 1.0)
            foot, way = (math.cos(a) * out, math.sin(a) * out, -12.0), normalize3((math.cos(a) * (0.18 + 0.22 * r), math.sin(a) * (0.18 + 0.22 * r), 1.0))
            add_sword(steel, foot, way, tall, wide * (0.85 + 0.3 * r), a + 0.9 * (i % 3))
            hot.append(make_spear(foot, tuple(f + w * (tall + 5.0) for f, w in zip(foot, way)), wide * 2.6, full=0.5))
        rise = [(0.0, (0.0, 0.0, -long[1] - 14.0)), *([(first, (0.0, 0.0, -long[1] - 14.0))] if first else []), (first + 0.07, (0.0, 0.0, 6.0)), (first + 0.13, (0.0, 0.0, 0.0)), (gone - 0.22, (0.0, 0.0, -2.0)), (gone, (0.0, 0.0, -long[1] - 14.0))]
        steel.hang(model, f"Swords{part}", gone, STEEL_MATTER, alpha=[(0.0, 1.0), (gone - 0.02, 1.0), (gone, 0.0)], move=rise)
        model.layer(f"Hot{part}Edge", merged(hot), GLOW, duration=0.62, strength=1.0, tint=(1.0, 0.72, 0.34), soft=4.0, alpha=[(0.0, 0.0), (first + 0.03, 0.9), (first + 0.14, 0.7), (0.62, 0.0)], move=[(t, p) for t, p in rise[:-2]] + [(0.62, (0.0, 0.0, -1.0))])
    model.layer("Breaks", make_ground_cracks(9, 6.0, 98.0, 7.0, 5), GLOW, duration=end, strength=0.05, tint=(0.14, 0.11, 0.08), cover=True, lit=0.4, alpha=[(0.0, 0.0), (0.02, 0.95), (end * 0.6, 0.8), (end, 0.0)])
    model.layer("Hot", shifted(make_ground_cracks(9, 6.0, 98.0, 3.4, 5), (0.0, 0.0, 0.5)), GLOW, duration=0.9, strength=2.3, tint=MOLTEN, alpha=[(0.0, 0.0), (0.02, 1.0), (0.35, 0.8), (0.9, 0.0)])
    for part, (count, last, top, seed) in enumerate(((40, 0.75, 34.0, 5), (34, end, 12.0, 16))):
        model.layer(f"Sparks{part}", make_spark_debris_cloud(count, 14.0, 112.0, 8.0, 128.0, 12.0, 2.6, WHITE, (255, 255, 255, 210), seed), SPARKS, duration=last, strength=2.9, tint=(1.0, 0.76, 0.36), alpha=[(0.0, 0.0), (0.03, 1.0), (last * 0.6, 0.85), (last, 0.0)],
                    scale=[(0.0, 0.25), (0.10, 0.85), (last, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (last * 0.35, (0.0, 0.0, top)), (last, (0.0, 0.0, -70.0))])
    model.layer("Dust", lifted(make_puffs(18, 74.0, 74.0, 4, squash=0.55, tip=0.35, flat=3), 18.0), SMOKE, duration=end, strength=1.5, tint=(0.52, 0.45, 0.37), soft=12.0, cover=True, lit=0.9, haze=True, alpha=[(0.0, 0.0), (0.06, 0.8), (0.4, 0.5), (end, 0.0)],
                scale=[(0.0, 0.3), (0.12, 0.85), (end, 1.15)])
    return build_show(model, "kRendBladesSec")


def build_buried_blade() -> bytes:
    """The blade Earthrend leaves standing: a huge broken sword of old steel driven up through the floor, gold light in its fuller. 150 tall, origin on the floor."""
    model = EffectModel("BuriedBlade", loop=True)
    blade = Carved()
    steel, edge = (112, 116, 124), (196, 202, 212)
    rows = [(0.0, 0.0, -10.0), (1.0, 0.5, 34.0), (3.0, 1.0, 78.0), (6.0, 1.5, 118.0), (10.0, 2.0, 150.0)]
    width = (17.0, 16.0, 14.0, 11.0, 1.2)
    blade.tube(steel, *((x, y, z, w, w * 0.26) for (x, y, z), w in zip(rows, width)), sides=4, phase=0.0)
    blade.tube(edge, *((x + w * 0.80, y, z, 2.4, 1.2) for (x, y, z), w in zip(rows[:4], width)), sides=4)
    blade.tube(edge, *((x - w * 0.80, y, z, 2.4, 1.2) for (x, y, z), w in zip(rows[:4], width)), sides=4)
    for i, (a, r, e) in enumerate(scatter(7, 3)):
        foot = (math.cos(a) * (14.0 + 16.0 * r), math.sin(a) * (14.0 + 16.0 * r), -4.0)
        tip = (foot[0] * (1.4 + 0.4 * e), foot[1] * (1.4 + 0.4 * e), 20.0 + 34.0 * e)
        blade.tube(steel if i % 2 else (88, 92, 100), (*foot, 6.0, 2.2), (*(0.5 * (p + q) for p, q in zip(foot, tip)), 4.6, 1.6), (*tip, 0.5, 0.4), sides=4, phase=a)
    blade.hang(model, "Steel", 2.0, STEEL_MATTER, alpha=steady(2.0))
    lumps, shadow = make_clods(14, 14.0, 44.0, 6.0, (118, 100, 80), 6, sunk=0.4)
    model.body("Lumps", lumps, EARTH_MATTER, duration=2.0, alpha=steady(2.0))
    model.layer("Shade", shadow, GLOW, duration=2.0, strength=0.0, cover=True, soft=1.0, alpha=steady(2.0, 0.6))
    model.layer("Breaks", make_ground_cracks(7, 6.0, 66.0, 6.0, 5), GLOW, duration=2.0, strength=0.05, tint=(0.14, 0.11, 0.08), cover=True, lit=0.4, alpha=steady(2.0, 0.9))
    model.layer("Hot", shifted(make_ground_cracks(7, 6.0, 66.0, 2.6, 5), (0.0, 0.0, 0.5)), GLOW, duration=1.8, strength=1.6, tint=MOLTEN, alpha=pulse(1.8, 0.55, 1.0))
    fuller = merged([make_spear((0.0, y, 6.0), (7.0, y, 138.0), 5.0, full=0.35) for y in (-5.4, 6.4)])
    model.layer("Fuller", fuller, GLOW, duration=1.8, strength=2.0, tint=(1.0, 0.78, 0.40), alpha=pulse(1.8, 0.6, 1.0))
    model.layer("Glow", raised(make_glow_ball(110.0, 170.0, 0.0), 70.0), GLOW, duration=1.8, strength=0.34, tint=MOLTEN, haze=True, soft=12.0, alpha=pulse(1.8, 0.65, 1.0))
    add_rising_motes(model, tint=(1.0, 0.76, 0.36), count=12, radius=34.0, height=120.0, size=2.8, duration=1.2, seed=5)
    return model.build()


def build_rend_crack() -> bytes:
    """The split that Earthrend cuts ahead of itself, 100 along +Y from the origin: a bright seam in broken ground out of which short blades stab, with sparks and dust."""
    model = EffectModel("RendCrack", loop=False)
    end = SHOW_SEC["kRendCrackSec"]
    seam = make_bolt_path((0.0, -4.0, 0.0), (0.0, 104.0, 0.0), 0.07, 6, levels=4)
    flat = [(x + z, y) for x, y, z in seam]
    model.layer("Split", ground_line(flat, 15.0, fade_in=0.05, fade_out=0.05), GLOW, duration=end, strength=0.05, tint=(0.12, 0.10, 0.08), cover=True, lit=0.4, alpha=[(0.0, 1.0), (end * 0.6, 0.9), (end, 0.0)])
    model.layer("Seam", ground_line(flat, 5.0, 3.0, fade_in=0.05, fade_out=0.05), GLOW, duration=0.9, strength=2.4, tint=(1.0, 0.76, 0.38), alpha=[(0.0, 1.0), (0.2, 0.9), (0.9, 0.0)])
    model.layer("Light", ground_line(flat, 44.0, 4.0, fade_in=0.1, fade_out=0.1), GLOW, duration=0.6, strength=0.8, tint=MOLTEN, soft=4.0, alpha=[(0.0, 1.0), (0.2, 0.6), (0.6, 0.0)])
    # Short blades stab up out of the split one after another and are drawn down again: the big one at the end is still to come.
    for part, (begin, picks) in enumerate(((0.0, flat[1:len(flat) // 2:3]), (0.07, flat[len(flat) // 2::3]))):
        steel, hot = Carved(), []
        for i, (x, y) in enumerate(picks):
            side, tall = -1.0 if (i + part) % 2 else 1.0, 34.0 + 20.0 * ((i * 0.618 + 0.3 * part) % 1.0)
            foot, way = (x, y, -8.0), normalize3((0.42 * side, 0.30, 1.0))
            add_sword(steel, foot, way, tall, 6.5, 0.8 * side)
            hot.append(make_spear(foot, tuple(f + w * (tall + 3.0) for f, w in zip(foot, way)), 13.0, full=0.5))
        rise = [(0.0, (0.0, 0.0, -56.0)), *([(begin, (0.0, 0.0, -56.0))] if begin else []), (begin + 0.05, (0.0, 0.0, 4.0)), (begin + 0.10, (0.0, 0.0, 0.0)), (0.52, (0.0, 0.0, -2.0)), (0.72, (0.0, 0.0, -56.0))]
        steel.hang(model, f"Blades{part}", 0.72, STEEL_MATTER, alpha=[(0.0, 1.0), (0.70, 1.0), (0.72, 0.0)], move=rise)
        model.layer(f"Hot{part}Edge", merged(hot), GLOW, duration=0.36, strength=0.9, tint=(1.0, 0.72, 0.34), soft=4.0, alpha=[(0.0, 0.0), (begin + 0.03, 0.9), (0.36, 0.0)], move=rise[:-2] + [(0.36, (0.0, 0.0, 0.0))])
    lumps, _ = make_clods(12, 4.0, 48.0, 4.4, (124, 104, 82), 5)
    model.body("Lumps", lumps, EARTH_MATTER, duration=end, alpha=[(0.0, 1.0), (end - 0.3, 1.0), (end, 0.0)], move=[(0.0, (0.0, 50.0, 0.0)), (0.14, (0.0, 50.0, 30.0)), (0.42, (0.0, 50.0, 0.0)), (end, (0.0, 50.0, -3.0))])
    model.layer("Dust", shifted(lifted(make_puffs(9, 42.0, 52.0, 4, squash=0.55, tip=0.3), 12.0), (0.0, 50.0, 0.0)), SMOKE, duration=end, strength=1.5, tint=(0.52, 0.45, 0.37), soft=10.0, cover=True, lit=0.9, haze=True,
                alpha=[(0.0, 0.0), (0.06, 0.7), (0.4, 0.45), (end, 0.0)])
    model.layer("Sparks", shifted(make_spark_debris_cloud(24, 4.0, 52.0, 4.0, 62.0, 9.0, 2.2, WHITE, WHITE, 5), (0.0, 50.0, 0.0)), SPARKS, duration=0.7, strength=2.9, tint=(1.0, 0.76, 0.36), alpha=[(0.0, 0.0), (0.03, 1.0), (0.4, 0.8), (0.7, 0.0)],
                move=[(0.0, (0.0, 0.0, -20.0)), (0.2, (0.0, 0.0, 14.0)), (0.7, (0.0, 0.0, -36.0))])
    return build_show(model, "kRendCrackSec")


def build_mana_tempest() -> bytes:
    """Mana Tempest, radius 100: a wheel of dark blue storm cloud turns round the caster, a violet light in its eye, lightning running through it. Origin on the floor."""
    model = EffectModel("ManaTempest", loop=True)
    for part, (turn, high, near, far, size, seed) in enumerate(((3.2, 11.0, 0.52, 0.94, 58.0, 4), (2.4, 20.0, 0.42, 0.84, 46.0, 9), (4.0, 7.0, 0.70, 1.0, 50.0, 17))):
        rng = random.Random(seed)
        puffs = []
        for i in range(18):
            a, r = i / 18.0 * math.tau + rng.uniform(-0.12, 0.12), 100.0 * rng.uniform(near, far) - size * 0.22
            wide = size * rng.uniform(0.85, 1.2)
            # Long flat cards laid along the wheel, so that the cloud streams round instead of standing in puffs.
            puffs.append(make_card((math.cos(a) * r, math.sin(a) * r, high * rng.uniform(0.6, 1.3)), (-math.sin(a) * wide * 0.85, math.cos(a) * wide * 0.85, 0.0), (math.cos(a) * wide * 0.42, math.sin(a) * wide * 0.42, rng.uniform(-0.2, 0.2) * wide), (0.0, 0.0, 1.0, 1.0)))
        model.layer(f"Cloud{part}", merged(puffs), SMOKE, duration=turn, strength=1.5, tint=((0.21, 0.21, 0.29), (0.28, 0.27, 0.38), (0.16, 0.16, 0.22))[part], cover=True, lit=0.45, soft=6.0, alpha=steady(turn, 0.80), spin=(0.0, 0.0, 1.0))
    for part, (turn, radius, z, seed) in enumerate(((1.5, 92.0, 16.0, 5), (1.1, 66.0, 24.0, 12))):
        add_gusts(model, f"Wind{part}", make_gusts(5, radius, z, 20.0, seed, turns=(0.22, 0.4), rise=8.0, thin=0.6, play=0.2), tint=(0.56, 0.58, 0.84), strength=0.7, soft=6.0, line=0.5, duration=turn, alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    model.layer("Eye", make_impact_disc(78.0, 3.0), GLOW, duration=1.3, strength=0.12, tint=(0.46, 0.42, 1.0), soft=4.0, alpha=pulse(1.3, 0.75, 1.0))
    model.layer("Shaft", raised(make_glow_ball(70.0, 120.0, 0.0), 40.0), GLOW, duration=1.7, strength=0.16, tint=(0.44, 0.40, 1.0), haze=True, soft=12.0, alpha=pulse(1.7, 0.7, 1.0))
    seeds = (3, 8, 15, 27, 41)
    def bolts(width: float, s: int) -> Mesh:
        return merged([rim_arcs(3, 84.0, width, s), raised(rim_arcs(2, 58.0, width, s + 1), 22.0)])
    add_flicker(model, "Trunk", [bolts(7.0, s) for s in seeds], step=0.13, strength=1.2, tint=(0.33, 0.30, 1.0), cover=True)
    add_flicker(model, "Arc", [bolts(2.8, s) for s in seeds], step=0.13, strength=2.3, tint=(0.82, 0.82, 1.0))
    add_rising_motes(model, tint=(0.60, 0.52, 1.0), count=14, radius=80.0, height=70.0, size=2.8, duration=1.2, seed=7)
    return model.build()


def funnel(z0: float, z1: float, r0: float, r1: float, bow: float, *, sides: int = 28, rows: int = 10, tiles: float = 2.0, turns: float = 0.35) -> Mesh:
    """An open tube that widens between two heights and leans to one side, its texture wound round it. It fades towards both ends."""
    verts, tris = [], []
    for j in range(rows + 1):
        t = j / rows
        r, z, off = r0 + (r1 - r0) * t ** 1.5, z0 + (z1 - z0) * t, bow * math.sin(math.pi * t)
        level = round(255 * min(1.0, t * 5.0) * min(1.0, (1.0 - t) * 2.6))
        for i in range(sides + 1):
            a = i / sides * math.tau
            verts.append(((math.cos(a) * r + off, math.sin(a) * r, z), (i / sides * tiles + turns * t * tiles, t * 1.6), (255, 255, 255, level)))
    for j in range(rows):
        for i in range(sides):
            p = j * (sides + 1) + i
            tris += [(p, p + 1, p + sides + 2), (p, p + sides + 2, p + sides + 1)]
    return verts, tris


def build_tornado() -> bytes:
    """Tornado, radius 100 at the floor: a leaning funnel of sand 340 tall, narrow at its foot and wide above, ribbed where the wind winds round it, that stands in a skirt of dust. Streaks of air and scraps are carried round it."""
    model = EffectModel("Tornado", loop=True)

    def coil(low: float, high: float, foot: float, head: float, ribs: int, depth: float, wind: float, tiles: float, seed: int) -> Mesh:
        """The skin of the funnel. Its ribs climb it as a screw does, so when it turns they seem to run up."""
        rng, sides, rows, verts, tris = random.Random(seed), 60, 26, [], []
        lean = [(9.0 * math.sin(2.2 * t + seed), 7.0 * math.sin(2.9 * t + 1.7 * seed)) for t in (j / rows for j in range(rows + 1))]
        ragged = [rng.uniform(0.55, 1.0) for _ in range(sides)]
        ragged.append(ragged[0])
        for j in range(rows + 1):
            t = j / rows
            for i in range(sides + 1):
                a = i / sides * math.tau
                rib = math.sin(ribs * a - wind * math.tau * t)
                r = (foot + (head - foot) * t ** 1.55) * (1.0 + depth * rib)
                fade = min(1.0, t * 7.0) * min(1.0, (1.0 - t) * (1.6 + 2.6 * ragged[i]))
                tone = round(178 + 70 * rib)
                verts.append(((math.cos(a) * r + lean[j][0] * t, math.sin(a) * r + lean[j][1] * t, low + (high - low) * t), (i / sides * tiles - wind / ribs * tiles * t, t * 2.2), (tone, tone, tone, round(255 * fade))))
        for j in range(rows):
            for i in range(sides):
                p = j * (sides + 1) + i
                tris += [(p, p + 1, p + sides + 2), (p, p + sides + 2, p + sides + 1)]
        return verts, tris

    # The dense inside first, then the ribbed skin over it. Both take the light of the scene.
    for part, (turn, foot, head, ribs, depth, wind, level, tone, seed) in enumerate(((0.50, 11.0, 62.0, 2, 0.10, 1.4, 0.92, (0.43, 0.36, 0.29), 3), (0.66, 16.0, 88.0, 3, 0.13, 2.2, 0.80, (0.58, 0.50, 0.41), 5), (0.85, 24.0, 112.0, 4, 0.10, 2.8, 0.42, (0.66, 0.59, 0.51), 8))):
        skin = coil(0.0, 340.0 - 14.0 * (2 - part), foot, head, ribs, depth, wind, 3.0 + part, seed)
        model.layer(f"Skin{part}", skin, SMOKE if part == 0 else SWIRL, duration=turn, strength=2.2 if part == 0 else 1.7, tint=tone, cover=True, lit=0.95, haze=True, soft=12.0, alpha=steady(turn, level), spin=(0.0, 0.0, 1.0))
    for part, (turn, count, low, high, size, seed) in enumerate(((0.62, 22, 8.0, 150.0, 40.0, 6), (0.74, 26, 130.0, 325.0, 66.0, 21))):
        rng, puffs = random.Random(seed), []
        for i in range(count):
            z = low + (high - low) * (i + rng.random()) / count
            a, r = i * 2.39996 + rng.uniform(-0.4, 0.4), (14.0 + 78.0 * (z / 340.0) ** 1.55) * rng.uniform(0.75, 1.02)
            wide = size * rng.uniform(0.75, 1.15)
            # Drawn out along the turn, and leaning up it, as dust is that has been spun for a while.
            puffs.append(make_card((math.cos(a) * r, math.sin(a) * r, z), (-math.sin(a) * wide * 0.72, math.cos(a) * wide * 0.72, wide * 0.22), (math.cos(a) * wide * 0.10, math.sin(a) * wide * 0.10, -wide * 0.34), (0.0, 0.0, 1.0, 1.0)))
        model.layer(f"Column{part}", merged(puffs), SMOKE, duration=turn, strength=1.6, tint=((0.48, 0.41, 0.33), (0.57, 0.50, 0.42))[part], cover=True, lit=0.95, soft=12.0, alpha=steady(turn, (0.80, 0.62)[part]), spin=(0.0, 0.0, 1.0))
    for part, (turn, radius, z, width, seed) in enumerate(((0.55, 96.0, 10.0, 30.0, 5), (0.48, 56.0, 30.0, 20.0, 12), (0.42, 30.0, 86.0, 15.0, 23), (0.46, 44.0, 160.0, 18.0, 31), (0.50, 74.0, 244.0, 22.0, 44))):
        add_gusts(model, f"Gust{part}", make_gusts(4, radius, z, width, seed, turns=(0.24, 0.46), rise=20.0, thin=0.6, play=0.16), tint=(0.76, 0.71, 0.64), strength=0.50, soft=8.0, line=0.4, duration=turn, alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    for part, (turn, spread, size, high, seed) in enumerate(((1.1, 84.0, 70.0, 15.0, 4), (0.85, 46.0, 60.0, 26.0, 15))):
        model.layer(f"Dust{part}", lifted(make_puffs(17, spread, size, seed, squash=0.5, tip=0.3, flat=4), high), SMOKE, duration=turn, strength=1.6, tint=(0.51, 0.44, 0.36), soft=12.0, cover=True, lit=0.9, haze=True, alpha=steady(turn, 0.72), spin=(0.0, 0.0, 1.0))
    for part, (turn, radius, z, seed) in enumerate(((0.7, 74.0, 24.0, 5), (0.6, 42.0, 96.0, 9), (0.66, 64.0, 200.0, 13))):
        scraps, _ = make_clods(9, radius * 0.7, radius * 1.1, 3.0, (112, 98, 82), seed)
        model.body(f"Scraps{part}", scraps, EARTH_MATTER, duration=turn, alpha=steady(turn), spin=(0.0, 0.0, 1.0), at=(0.0, 0.0, z))
    return model.build()


def build_contagion() -> bytes:
    """Contagion on a body, 120 tall: dark smoke clings to it in patches and violet vapour climbs off it, with bright motes. Origin at the feet."""
    model = EffectModel("Contagion", loop=True)
    for part, (length, begin, high, size, seed) in enumerate(((1.5, 0.0, 34.0, 44.0, 4), (1.5, 0.5, 66.0, 38.0, 9), (1.1, 0.0, 92.0, 30.0, 17), (1.1, 0.5, 16.0, 40.0, 23))):
        keys = [(0.0, 0.0), (length * 0.3, 1.0), (length * 0.65, 0.85), (length, 0.0)] if begin == 0.0 else [(0.0, 1.0), (length * 0.15, 0.85), (length * 0.499, 0.0), (length * 0.8, 1.0), (length, 1.0)]
        cloud = lifted(make_puffs(5, 22.0, size, seed, squash=1.0, tip=0.6), high)
        model.layer(f"Smoke{part}", cloud, SMOKE, duration=length, strength=1.5, tint=(0.23, 0.17, 0.27), cover=True, lit=0.6, haze=True, soft=10.0, alpha=[(t, 0.55 * v) for t, v in keys], move=[(0.0, (0.0, 0.0, -8.0)), (length, (0.0, 0.0, 22.0))])
        # Thin tongues of vapour that climb off the shoulders and the arms.
        stems = [((math.cos(a) * 17.0, math.sin(a) * 13.0, high - 12.0), normalize3((math.cos(a) * 0.3, math.sin(a) * 0.3, 1.0)), 30.0 + 26.0 * e, 9.0 + 6.0 * r) for a, r, e in scatter(4, seed + 3)]
        model.layer(f"Stems{part}", make_plumes(stems), SMOKE, duration=length, strength=1.25, tint=DREAD, haze=True, soft=8.0, alpha=[(t, 0.6 * v) for t, v in keys], move=[(0.0, (0.0, 0.0, -10.0)), (length, (0.0, 0.0, 30.0))])
    model.layer("Glow", raised(make_glow_ball(120.0, 170.0, 0.0), 62.0), GLOW, duration=0.9, strength=0.10, tint=DREAD, haze=True, soft=12.0, alpha=pulse(0.9, 0.7, 1.0))
    add_rising_motes(model, tint=(0.70, 0.52, 0.88), count=16, radius=42.0, height=110.0, size=3.4, duration=1.1, seed=7)
    return model.build()


def build_earth_burst() -> bytes:
    """Ground broken by a slam that runs on, radius 100: earth thrown up in a wall, black breaks, lumps that fall back and brown dust. Origin on the floor."""
    model = EffectModel("EarthBurst", loop=False)
    end = SHOW_SEC["kEarthBurstSec"]
    out = [(0.0, 0.24), (0.05, 0.62), (0.13, 0.90), (0.30, 1.0)]
    model.layer("Breaks", make_ground_cracks(10, 5.0, 98.0, 9.0, 5), GLOW, duration=end, strength=0.05, tint=(0.13, 0.11, 0.09), cover=True, lit=0.4, alpha=[(0.0, 0.0), (0.02, 1.0), (end * 0.65, 0.9), (end, 0.0)], scale=[(0.0, 0.5), (0.07, 1.0), (end, 1.0)])
    model.layer("Torn", make_ragged_disc(88.0, 1.0, 3.0, 6, spokes=80, middle=0.95, uneven=0.5), SMOKE, duration=end, strength=0.45, tint=(0.36, 0.30, 0.24), cover=True, lit=0.9, alpha=[(0.0, 0.0), (0.04, 0.85), (end * 0.6, 0.7), (end, 0.0)], scale=[*out, (end, 1.0)])
    for part, (count, radius, size, lean, last, seed) in enumerate(((22, 70.0, 60.0, 0.55, 0.50, 5), (15, 38.0, 74.0, 0.30, 0.62, 12))):
        model.layer(f"Wall{part}", make_splash_crown(count, radius, size, lean, seed), SPLASH, duration=last, strength=1.8, tint=(0.52, 0.43, 0.33), soft=5.0, cover=True, lit=0.85, haze=True, alpha=[(0.0, 0.0), (0.02, 1.0), (0.22, 0.9), (last, 0.0)],
                    scale=[(0.0, 0.30), (0.06, 0.78), (0.16, 1.0), (last, 1.12)], move=[(0.0, (0.0, 0.0, -12.0)), (0.14, (0.0, 0.0, 0.0)), (0.26, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, -30.0))])
    up = [normalize3((math.cos(a) * (0.25 + 0.6 * r), math.sin(a) * (0.25 + 0.6 * r), 1.0)) for a, r, _ in scatter(17, 9)]
    model.layer("Plumes", make_flung(up, 8.0, 104.0, 58.0, 7, cells=(4, 4), tall=True), DUST, duration=0.85, strength=1.8, tint=(0.54, 0.46, 0.36), soft=8.0, cover=True, lit=0.85, haze=True, alpha=[(0.0, 0.0), (0.02, 1.0), (0.22, 0.9), (0.5, 0.45), (0.85, 0.0)],
                scale=[(0.0, 0.25), (0.06, 0.72), (0.18, 1.0), (0.85, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (0.25, (0.0, 0.0, 0.0)), (0.85, (0.0, 0.0, -24.0))])
    for part, (count, r0, r1, size, top, last, seed) in enumerate(((14, 8.0, 60.0, 7.5, 66.0, 0.74, 5), (18, 30.0, 92.0, 4.6, 42.0, 0.60, 18))):
        lumps, _ = make_clods(count, r0, r1, size, (118, 98, 76), seed)
        model.body(f"Lumps{part}", lumps, STONE_MATTER, duration=end, alpha=[(0.0, 0.0), (0.01, 1.0), (end - 0.3, 1.0), (end, 0.0)], scale=[(0.0, 0.35), (last * 0.5, 0.82), (last, 1.0), (end, 1.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (last * 0.22, (0.0, 0.0, top * 0.75)), (last * 0.45, (0.0, 0.0, top)), (last * 0.72, (0.0, 0.0, top * 0.62)), (last, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -3.0))])
    for part, (count, spread, size, high, last, seed) in enumerate(((16, 58.0, 84.0, 24.0, end, 4), (15, 90.0, 60.0, 12.0, end - 0.3, 17))):
        model.layer(f"Dust{part}", lifted(make_puffs(count, spread, size, seed, squash=0.55, tip=0.35, flat=3), high), SMOKE, duration=last, strength=1.5, tint=(0.50, 0.43, 0.35), soft=14.0, cover=True, lit=0.9, haze=True,
                    alpha=[(0.0, 0.0), (0.05, 0.9), (0.35, 0.7), (last * 0.6, 0.34), (last, 0.0)], scale=[*out, (last, 1.20)])
    return build_show(model, "kEarthBurstSec")


def build_shock_ring() -> bytes:
    """A shock wave through the air, radius 100: a low wall of dust races outwards behind a brief thin line of light. Origin at the feet."""
    model = EffectModel("ShockRing", loop=False)
    end = SHOW_SEC["kShockRingSec"]
    race = [(0.0, 0.10), (0.05, 0.48), (0.12, 0.80), (0.22, 0.96), (0.34, 1.04)]
    line = torn_ring(merged([make_arc_ring(97.0, 3.0, 5), make_ring(95.0, 98.0, 0.0, 3.0)]), 6)
    model.layer("Line", raised(line, 9.0), GLOW, duration=0.24, strength=0.85, tint=(1.0, 0.84, 0.66), soft=5.0, alpha=[(0.0, 0.0), (0.02, 1.0), (0.10, 0.7), (0.24, 0.0)], scale=[*race[:3], (0.24, 0.97)])
    model.layer("Air", raised(make_ring(58.0, 100.0, 0.0, 4.0), 14.0), SWIRL, duration=0.34, strength=0.45, tint=(0.80, 0.72, 0.62), soft=5.0, alpha=[(0.0, 0.0), (0.02, 1.0), (0.16, 0.6), (0.34, 0.0)], scale=race)
    add_gusts(model, "Dust", make_gusts(14, 94.0, 7.0, 34.0, 6, turns=(0.08, 0.15), rise=7.0, thin=1.0, play=0.07), tint=(0.70, 0.60, 0.49), strength=1.0, soft=8.0, line=0.0, duration=0.45, alpha=[(0.0, 0.0), (0.03, 1.0), (0.2, 0.7), (0.45, 0.0)],
              scale=[*race[:-1], (0.45, 1.12)])
    model.layer("Cloud", lifted(make_puffs(34, 88.0, 56.0, 4, squash=0.55, tip=0.3, flat=3), 14.0), SMOKE, duration=end, strength=1.9, tint=(0.52, 0.44, 0.36), soft=10.0, cover=True, lit=0.9, haze=True, alpha=[(0.0, 0.0), (0.06, 0.75), (0.3, 0.5), (end, 0.0)],
                scale=[*race[:-1], (end, 1.15)])
    return build_show(model, "kShockRingSec")


def build_fire_cry() -> bytes:
    """A war cry that burns, radius 100: red light bursts from the chest, a torn ring of fire runs out over the floor and embers hang in the air. Origin at the feet."""
    model = EffectModel("FireCry", loop=False)
    end = SHOW_SEC["kFireCrySec"]
    race = [(0.0, 0.08), (0.08, 0.42), (0.18, 0.74), (0.32, 0.95), (0.50, 1.04)]
    model.layer("Shout", raised(make_glow_ball(46.0, 46.0, 0.0), 24.0), GLOW, duration=0.5, strength=0.55, tint=(1.0, 0.54, 0.24), soft=8.0, alpha=[(0.0, 1.0), (0.12, 0.8), (0.5, 0.0)], scale=[(0.0, 0.5), (0.08, 1.0), (0.5, 1.3)])
    model.layer("Line", raised(merged([make_arc_ring(97.0, 2.8, 5), torn_ring(make_ring(94.0, 99.0, 0.0, 4.0), 4)]), 5.0), GLOW, duration=0.50, strength=2.4, tint=(1.0, 0.58, 0.22), soft=3.0, alpha=[(0.0, 0.0), (0.02, 1.0), (0.28, 0.9), (0.50, 0.0)], scale=race)
    # A wall of flame that runs outwards. Its tongues are drawn from the inside dark red to yellow, so they never look like one flat colour.
    for part, (count, radius, tall, last, seed) in enumerate(((22, 90.0, 46.0, 0.62, 4), (16, 66.0, 62.0, 0.74, 11))):
        tongues = [make_flame_tongue(math.cos(a) * radius * (0.9 + 0.2 * r), math.sin(a) * radius * (0.9 + 0.2 * r), -4.0, 24.0 + 12.0 * e, tall * (0.6 + 0.7 * r), a * 1.7, e) for i, (_, r, e) in enumerate(scatter(count, seed)) for a in ((i + 0.6 * r) / count * math.tau,)]
        model.layer(f"Wall{part}", merged(tongues), FLAME, duration=last, strength=1.15, ramp=FLAME_RAMP, row=0.42, soft=5.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), alpha=[(0.0, 0.0), (0.04, 1.0), (last * 0.5, 0.9), (last, 0.0)], scale=race[:-1] + [(last, 1.04)])
    model.layer("Fire", raised(make_fireballs(10, 24.0, 42.0, 5, squash=0.9), 16.0), FIREBALL, duration=0.40, strength=1.0, tint=(1.0, 0.66, 0.34), soft=6.0, haze=True, alpha=[(0.0, 0.0), (0.03, 0.9), (0.16, 0.5), (0.40, 0.0)], scale=[(0.0, 0.3), (0.10, 0.9), (0.40, 1.3)])
    model.layer("Floor", make_impact_disc(104.0, 1.5), GLOW, duration=0.8, strength=0.30, tint=(1.0, 0.52, 0.22), soft=3.0, alpha=[(0.0, 0.8), (0.1, 1.0), (0.8, 0.0)])
    for part, (last, seed) in enumerate(((0.9, 5), (end, 16))):
        model.layer(f"Embers{part}", make_spark_debris_cloud(46, 10.0, 100.0, 2.0, 44.0, 3.4, 1.3, WHITE, WHITE, seed), SPARKS, duration=last, strength=2.7, tint=(1.0, 0.56, 0.20), alpha=[(0.0, 0.0), (0.05, 1.0), (last * 0.6, 0.85), (last, 0.0)],
                    scale=[*race, (last, 1.08)], move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 20.0))])
    model.layer("Soot", lifted(make_puffs(14, 74.0, 34.0, 6, squash=0.6, tip=0.3), 9.0), SMOKE, duration=end, strength=1.2, tint=SOOT, cover=True, lit=0.8, haze=True, soft=6.0, alpha=[(0.0, 0.0), (0.2, 0.0), (0.4, 0.5), (end, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 14.0))])
    return build_show(model, "kFireCrySec")


def add_burning_rock(model: EffectModel, size: float, tail: float) -> None:
    lumps, _ = make_clods(5, 0.0, size * 0.35, size, (74, 52, 42), 7)
    model.body("Rock", lumps, STONE_MATTER, duration=0.6, alpha=steady(0.6), spin=(1.0, 0.0, 0.0))
    model.layer("Heart", make_glow_ball(size * 5.0, size * 5.0, 0.0), GLOW, duration=0.24, strength=1.7, tint=(1.0, 0.66, 0.28), alpha=pulse(0.24, 0.85, 1.0))
    model.layer("Tail", falling(merged([make_spear((0.0, -tail, 0.0), (0.0, size, 0.0), size * 3.4, full=0.90), make_spear((0.0, -tail * 0.6, 0.0), (0.0, size * 0.6, 0.0), size * 1.5, full=0.86)])), GLOW, duration=0.2, strength=1.4, tint=(1.0, 0.52, 0.16), alpha=pulse(0.2, 0.8, 1.0))
    rng = random.Random(5)
    fire = merged([shifted(make_fireballs(1, 0.1, size * (4.4 - 2.4 * k), 5 + i), (rng.uniform(-1.0, 1.0) * size * 0.5, rng.uniform(-1.0, 1.0) * size * 0.5, tail * 0.75 * k)) for i, k in enumerate(j / 9.0 for j in range(9))])
    model.layer("Fire", fire, FIREBALL, duration=0.3, strength=1.4, tint=(1.0, 0.62, 0.28), alpha=pulse(0.3, 0.8, 1.0), spin=(0.0, 0.0, 1.0))
    model.layer("Sparks", falling(make_orbiting_sparks(count=22, r_min=size * 0.4, r_max=size * 2.0, y_span=(-tail, 0.0), size=size * 0.34, color=WHITE, seed=9)), SPARKS, duration=0.4, strength=2.6, tint=(1.0, 0.64, 0.24), alpha=[(0.0, 0.0), (0.1, 1.0), (0.28, 0.8), (0.4, 0.0)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.4, (0.0, 0.0, tail * 0.3))])


def build_ember_rock() -> bytes:
    """A burning rock in the air, 20 across, its trail above it. Origin in its middle; it is looped along its flight."""
    model = EffectModel("EmberRock", loop=True)
    add_burning_rock(model, 10.0, 120.0)
    return model.build()


def build_fire_streak(cold: bool = False) -> bytes:
    """A bolt of Firestorm that has just come down: a slanting ribbon of flame 430 long, thick and torn at its foot in the origin and frayed out above, with a clot of fire at its head. The burst itself is another model.
    A cold infusion adds bolts of frost of the same shape."""
    model = EffectModel("FrostStreak" if cold else "FireStreak", loop=False)
    end = SHOW_SEC["kFireStreakSec"]
    lean = lambda mesh: tilted(mesh, math.radians(24.0))
    fade = [(0.0, 1.0), (0.08, 0.95), (0.20, 0.55), (0.36, 0.0)]
    rng = random.Random(12)
    if cold:
        shards = [make_clear((0.0, 0.0, 2.0), (0.05, 0.02, 1.0), 74.0, 8.5, SHARD, 31, sides=6, rough=0.22, bend=0.08)]
        shards += [make_clear((rng.uniform(-13.0, 13.0), rng.uniform(-13.0, 13.0), 60.0 + 26.0 * i), normalize3((rng.gauss(0.0, 0.3), rng.gauss(0.0, 0.3), 1.0)), rng.uniform(12.0, 24.0), rng.uniform(2.0, 3.8), SHARD, 40 + i, sides=4) for i in range(9)]
        add_ice(model, "Shards", lean(merged(shards)), duration=0.24, edge=0.8, alpha=[(0.0, 1.0), (0.10, 1.0), (0.24, 0.0)])
        for part, (seed, wide) in enumerate(((5, 1.0), (17, 0.7))):
            model.layer(f"Fog{part}", lean(falling(make_trail_puffs(16, -6.0, -390.0, 58.0 * wide, 30.0 * wide, seed))), SMOKE, duration=end, strength=1.9, tint=SNOW_FOG, cover=True, lit=0.55, haze=True, soft=6.0, alpha=[(0.0, 0.95), (0.12, 0.8), (end, 0.0)])
        model.layer("Core", lean(falling(make_spear((0.0, -230.0, 0.0), (0.0, 0.0, 0.0), 10.0, full=0.92))), GLOW, duration=0.16, strength=1.3, tint=(0.80, 0.90, 1.0), alpha=[(0.0, 1.0), (0.05, 0.8), (0.16, 0.0)])
    else:
        # Tongues of the same flame, one inside the other and each a little out of line, so that the edge is torn and never straight.
        tongues = [make_flame_tongue(rng.uniform(-6.0, 6.0) * (1.0 + k), rng.uniform(-6.0, 6.0) * (1.0 + k), 78.0 * k - 4.0, 74.0 - 9.0 * k, 210.0 + 18.0 * k, rng.uniform(0.0, math.pi), rng.random(), lean=rng.uniform(-0.05, 0.05)) for k in range(4)]
        model.layer("Flame", lean(merged(tongues)), FLAME, duration=0.36, strength=1.25, ramp=FLAME_RAMP, row=0.42, soft=5.0, scroll=(SHADER_VAR_V_OFFSET, 0.9), alpha=fade)
        clots = [shifted(make_fireballs(1, 0.1, 64.0 - 8.5 * k, 7 + k), (rng.uniform(-5.0, 5.0), rng.uniform(-5.0, 5.0), 10.0 + 30.0 * k)) for k in range(6)]
        model.layer("Head", lean(merged(clots)), FIREBALL, duration=0.30, strength=0.95, ramp=FIRE_RAMP, row=0.20, soft=6.0, haze=True, alpha=[(0.0, 1.0), (0.06, 0.9), (0.16, 0.45), (0.30, 0.0)])
        model.layer("Core", lean(falling(make_spear((0.0, -150.0, 0.0), (0.0, 0.0, 0.0), 11.0, full=0.90))), GLOW, duration=0.14, strength=0.9, tint=(1.0, 0.74, 0.42), alpha=[(0.0, 1.0), (0.05, 0.8), (0.14, 0.0)])
        model.layer("Soot", lean(falling(make_trail_puffs(10, -60.0, -400.0, 44.0, 26.0, 9))), SMOKE, duration=end, strength=1.2, tint=SOOT, cover=True, lit=0.8, haze=True, alpha=[(0.0, 0.0), (0.10, 0.35), (0.22, 0.45), (end, 0.0)])
    model.layer("Sparks", lean(falling(make_orbiting_sparks(count=36, r_min=4.0, r_max=34.0, y_span=(-400.0, 0.0), size=4.2, color=WHITE, seed=9))), SPARKS, duration=end, strength=2.5, tint=RIME if cold else (1.0, 0.60, 0.22), alpha=[(0.0, 1.0), (end * 0.5, 0.8), (end, 0.0)],
                move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -26.0))])
    return build_show(model, "kFireStreakSec")


def build_snipe_draw() -> bytes:
    """While a Snipe shot is drawn: thin white crescents of wind wheel round the archer and close in. Radius 70, origin at the chest, +Y ahead. The view ahead stays clear."""
    model = EffectModel("SnipeDraw", loop=True)
    for part, (length, begin, radius, z, seed, tip) in enumerate(((0.9, 0.0, 66.0, -20.0, 5, (0.30, 0.10)), (0.9, 0.5, 58.0, 6.0, 12, (-0.34, 0.16)), (0.7, 0.0, 72.0, -44.0, 23, (0.12, -0.26)))):
        keys = [(0.0, 0.0), (length * 0.25, 1.0), (length * 0.7, 0.9), (length, 0.0)] if begin == 0.0 else [(0.0, 1.0), (length * 0.2, 0.9), (length * 0.499, 0.0), (length * 0.75, 1.0), (length, 1.0)]
        gusts = make_gusts(3, radius, 0.0, 13.0, seed, turns=(0.20, 0.36), rise=3.0, thin=0.6, play=0.16)
        lean = lambda mesh: tipped_over(mesh, (tip[0], tip[1], 0.0))
        add_gusts(model, f"Wind{part}", (lean(gusts[0]), lean(gusts[1])), tint=(0.94, 0.97, 1.0), strength=1.8, soft=6.0, line=1.1, duration=length, alpha=keys, spin=(0.0, 0.0, 0.6), scale=[(0.0, 1.15), (length, 0.72)] if begin == 0.0 else
                  [(0.0, 0.93), (length * 0.499, 0.72), (length * 0.5, 1.15), (length, 0.93)], at=(0.0, 0.0, z))
    specks = make_orbiting_sparks(count=16, r_min=34.0, r_max=74.0, size=2.4, color=WHITE, seed=7)
    model.layer("Specks", specks, SPARKS, duration=0.6, strength=2.2, tint=(0.92, 0.95, 1.0), alpha=[(0.0, 0.0), (0.2, 0.9), (0.45, 0.7), (0.6, 0.0)], scale=[(0.0, 1.1), (0.6, 0.45)])
    return model.build()


def build_breaker_hit() -> bytes:
    """Armour Breaker on a body: a white-hot blow, bent scraps of armour no larger than a hand thrown off, sparks and the pale air of the swing round it. Radius 100, origin at the chest, +Y the way of the blow."""
    model = EffectModel("BreakerHit", loop=False)
    end = SHOW_SEC["kBreakerHitSec"]
    model.layer("Blow", merged([make_star(21, 96.0, 6.0, 11), make_glow_ball(120.0, 120.0, 0.0)]), GLOW, duration=0.20, strength=1.9, tint=(1.0, 0.90, 0.74), soft=10.0, alpha=[(0.0, 1.0), (0.05, 0.9), (0.10, 0.35), (0.20, 0.0)], scale=[(0.0, 0.5), (0.04, 1.0), (0.20, 1.1)])
    ghost = [(0.0, 0.0), (0.02, 1.0), (0.14, 0.8), (0.42, 0.0)]
    for part, (lean, radius, turn) in enumerate(((0.5, 82.0, 0.10), (-0.6, 70.0, 0.62))):
        arc = tipped_over(make_crescent(radius, 26.0, turn, 0.42, front=1.8), (lean, 0.25, 0.0))
        model.layer(f"Ghost{part}", arc, SWIRL, duration=0.42, strength=0.8, tint=(0.92, 0.88, 0.82), alpha=[(t + 0.05 * part if t else 0.0, v) for t, v in ghost[:-1]] + [(0.42, 0.0)], spin=(0.0, 0.0, 0.12), scale=[(0.0, 0.8), (0.12, 1.0), (0.42, 1.08)])
    # Bent scraps of plate, no larger than a hand, on three different paths.
    for part, (count, radius, low, high, far, up, seed) in enumerate(((6, 20.0, -26.0, 2.0, 2.3, 16.0, 5), (6, 24.0, -2.0, 30.0, 2.9, 30.0, 14), (5, 16.0, 10.0, 40.0, 3.6, 8.0, 23))):
        # Each piece is cut from the shell of a chest, so it is only slightly bent, and then moved in to where the blow lands.
        scraps = []
        for i, (a, r, e) in enumerate(scatter(count, seed)):
            piece = make_scrap(1, 46.0, -2.0, 2.0, seed * 10 + i, dark=(52, 54, 60), bright=(186, 192, 202))
            middle = [sum(p[k] for p, _, _ in piece[0]) / len(piece[0]) for k in range(3)]
            spot = (math.cos(a) * radius, math.sin(a) * radius, low + (high - low) * e)
            scraps.append(([(tuple(at + 0.40 * (p[k] - middle[k]) for k, at in enumerate(spot)), uv, c) for p, uv, c in piece[0]], piece[1]))
        scraps = merged(scraps)
        model.body(f"Plates{part}", scraps, STEEL_MATTER, duration=end, alpha=[(0.0, 0.0), (0.01, 1.0), (end - 0.2, 1.0), (end, 0.0)], scale=[(0.0, 0.5), (0.10, 0.5 + 0.22 * far), (end, 0.5 * far)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (0.16, (0.0, 8.0 + 4.0 * part, up)), (0.45, (0.0, 16.0 + 7.0 * part, up - 26.0)), (end, (0.0, 26.0 + 9.0 * part, -100.0))], spin=(0.30 - 0.25 * part, 0.12 * part, 0.15))
    model.layer("Sparks", make_spark_debris_cloud(40, 12.0, 104.0, -40.0, 70.0, 13.0, 2.2, WHITE, (255, 255, 255, 210), 5), SPARKS, duration=0.6, strength=2.9, tint=(1.0, 0.82, 0.52), alpha=[(0.0, 0.0), (0.02, 1.0), (0.3, 0.85), (0.6, 0.0)], scale=[(0.0, 0.2), (0.10, 0.85), (0.6, 1.2)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.15, (0.0, 0.0, 6.0)), (0.6, (0.0, 0.0, -50.0))])
    model.layer("Wisps", merged([make_puffs(6, 40.0, 56.0, 5, tip=0.8)]), SMOKE, duration=end, strength=1.0, tint=(0.50, 0.44, 0.37), cover=True, lit=0.9, haze=True, soft=10.0, alpha=[(0.0, 0.0), (0.08, 0.7), (0.3, 0.45), (end, 0.0)], scale=[(0.0, 0.5), (0.15, 1.0), (end, 1.25)])
    return build_show(model, "kBreakerHitSec")


def build_armour_shatter() -> bytes:
    """The last of a foe's armour gives way: a blink of white needles, short streaks, a thin ring and a burst of steel flakes that tumble off every side of the body and fall. Radius 100, origin at the chest."""
    model = EffectModel("ArmourShatter", loop=False)
    end = SHOW_SEC["kArmourShatterSec"]
    model.layer("Needles", merged([make_star(9, 128.0, 3.4, 23), make_glow_ball(58.0, 58.0, 0.0)]), GLOW, duration=0.22, strength=1.9, tint=(0.90, 0.95, 1.0), soft=10.0, alpha=[(0.0, 1.0), (0.05, 0.9), (0.12, 0.3), (0.22, 0.0)], scale=[(0.0, 0.45), (0.04, 1.0), (0.22, 1.08)])
    model.layer("Ring", torn_ring(make_ring(58.0, 64.0, 0.0, 0.3, segments=64), 6), GLOW, duration=0.25, strength=0.5, tint=(0.84, 0.90, 1.0), alpha=[(0.0, 0.0), (0.03, 1.0), (0.25, 0.0)], scale=[(0.0, 0.35), (0.12, 1.1), (0.25, 1.35)])
    # Flakes no longer than a finger, three clouds of them on their own paths.
    for part, (count, radius, reach, up, seed) in enumerate(((16, 17.0, 3.6, 10.0, 6), (16, 15.0, 4.8, 34.0, 17), (14, 13.0, 6.2, 20.0, 29))):
        flakes = []
        for i, (a, r, e) in enumerate(scatter(count, seed)):
            piece = make_scrap(1, 46.0, -2.0, 2.0, seed * 20 + i, dark=(58, 60, 66), bright=(176, 182, 192))
            middle = [sum(p[k] for p, _, _ in piece[0]) / len(piece[0]) for k in range(3)]
            spot, size = (math.cos(a) * radius, math.sin(a) * radius, -24.0 + 48.0 * e), (0.10 + 0.13 * r * r) / reach * 2.0
            flakes.append(([(tuple(at + size * (p[k] - middle[k]) for k, at in enumerate(spot)), uv, c) for p, uv, c in piece[0]], piece[1]))
        model.body(f"Flakes{part}", merged(flakes), STEEL_MATTER, duration=end, alpha=[(0.0, 0.0), (0.01, 1.0), (end - 0.25, 1.0), (end, 0.0)], scale=[(0.0, 0.8), (0.12, 0.62 * reach), (0.4, 0.86 * reach), (end, reach)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (0.16, (0.0, 0.0, up)), (0.45, (0.0, 0.0, up - 14.0)), (end, (0.0, 0.0, -88.0))], spin=(0.12 - 0.1 * part, 0.10 * part, 0.22 - 0.18 * part))
    model.layer("Sparks", make_spark_debris_cloud(34, 10.0, 96.0, -36.0, 60.0, 11.0, 1.8, WHITE, (255, 255, 255, 210), 8), SPARKS, duration=0.55, strength=2.6, tint=(1.0, 0.86, 0.62), alpha=[(0.0, 0.0), (0.02, 1.0), (0.25, 0.8), (0.55, 0.0)], scale=[(0.0, 0.2), (0.10, 0.85), (0.55, 1.2)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.15, (0.0, 0.0, 6.0)), (0.55, (0.0, 0.0, -44.0))])
    model.layer("Dust", merged([make_puffs(6, 24.0, 44.0, 13, tip=0.8)]), SMOKE, duration=end, strength=0.9, tint=(0.46, 0.45, 0.44), cover=True, lit=0.9, haze=True, soft=10.0, alpha=[(0.0, 0.0), (0.08, 0.5), (0.3, 0.3), (end, 0.0)], scale=[(0.0, 0.5), (0.15, 1.0), (end, 1.3)])
    return build_show(model, "kArmourShatterSec")


def build_tornado_element(cold: bool) -> bytes:
    """What a Tornado picks up from the ground it crosses, laid over the plain model: flames, or snow and rime. Radius 100, 330 tall."""
    model = EffectModel("TornadoCold" if cold else "TornadoFire", loop=True)
    tint, glow = (RIME, (0.62, 0.76, 0.94)) if cold else ((1.0, 0.48, 0.17), (1.0, 0.44, 0.15))
    for part, (z1, r0, r1, bow, turn) in enumerate(((300.0, 24.0, 84.0, 10.0, 0.55), (210.0, 32.0, 68.0, -6.0, 0.70))):
        model.layer(f"Body{part}", funnel(0.0, z1, r0, r1, bow, tiles=3.0, turns=0.6), SMOKE if cold else FLAME, duration=turn, strength=0.8 if cold else 1.6, tint=tint, soft=10.0, haze=cold, alpha=steady(turn, 0.5 if cold else 0.8), spin=(0.0, 0.0, 1.0))
    for part, (turn, radius, z, seed) in enumerate(((0.50, 92.0, 12.0, 6), (0.44, 48.0, 90.0, 13), (0.50, 70.0, 200.0, 27))):
        add_gusts(model, f"Gust{part}", make_gusts(4, radius, z, 30.0, seed, turns=(0.24, 0.46), rise=18.0, thin=0.6, play=0.2), tint=tint, strength=1.8, soft=8.0, line=1.0, duration=turn, alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    model.layer("Glow", raised(make_glow_ball(220.0, 330.0, 0.0), 130.0), GLOW, duration=0.6, strength=0.36, tint=glow, haze=True, soft=14.0, alpha=pulse(0.6, 0.75, 1.0))
    model.layer("Motes", make_spark_debris_cloud(50, 20.0, 84.0, 6.0, 280.0, 6.0, 3.0, WHITE, WHITE, 9), SPARKS, duration=0.8, strength=2.6, tint=tint, alpha=steady(0.8), spin=(0.0, 0.0, 1.0))
    return model.build()


def build_rainfall() -> bytes:
    """A downpour, radius 100 and 420 tall: thin slanting drops, rings where they land and spray on the floor. Origin on the floor."""
    model = EffectModel("Rainfall", loop=True)
    for part, (length, begin, seed) in enumerate(((0.42, 0.0, 5), (0.35, 0.10, 12), (0.47, 0.20, 23), (0.39, 0.15, 31))):
        rng = random.Random(seed)
        drops = []
        for _ in range(34):
            a, r, z = rng.random() * math.tau, 98.0 * math.sqrt(rng.random()), rng.uniform(0.0, 420.0)
            drops.append(make_spear((math.cos(a) * r, math.sin(a) * r, z), (math.cos(a) * r + 5.0, math.sin(a) * r, z + rng.uniform(34.0, 60.0)), 1.5, full=0.5))
        fall = [(0.0, (0.0, 0.0, 200.0 * (1.0 - begin / length))), (length, (0.0, 0.0, -200.0 - 200.0 * begin / length))]
        model.layer(f"Drops{part}", merged(drops), GLOW, duration=length, strength=0.75, tint=(0.62, 0.72, 0.88), soft=2.0, alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length * 0.8, 1.0), (length, 0.0)], move=fall)
    for part, (length, seed) in enumerate(((0.5, 7), (0.38, 19))):
        rng = random.Random(seed)
        rings = []
        for _ in range(20):
            a, r = rng.random() * math.tau, 96.0 * math.sqrt(rng.random())
            rings.append(shifted(make_ring(2.6, 4.6, 0.0, 0.2, segments=10), (math.cos(a) * r, math.sin(a) * r, 1.6)))
        model.layer(f"Rings{part}", merged(rings), GLOW, duration=length, strength=0.9, tint=(0.66, 0.76, 0.90), soft=1.0, alpha=[(0.0, 0.0), (length * 0.15, 1.0), (length, 0.0)])
    model.layer("Wet", make_ragged_disc(104.0, 1.0, 3.0, 6, spokes=60, middle=1.0, uneven=0.3), SMOKE, duration=2.0, strength=0.4, tint=(0.16, 0.19, 0.24), cover=True, lit=0.8, soft=2.0, alpha=steady(2.0, 0.55))
    model.layer("Spray", lifted(make_puffs(16, 88.0, 46.0, 6, squash=0.4, tip=0.3, flat=3), 8.0), SMOKE, duration=1.6, strength=1.1, tint=(0.60, 0.68, 0.78), cover=True, lit=0.8, haze=True, soft=8.0, alpha=pulse(1.6, 0.22, 0.38))
    return model.build()


CONFLUX_TINTS = {"Fire": ((1.0, 0.72, 0.34), (1.0, 0.40, 0.10)), "Cold": ((0.86, 0.95, 1.0), (0.42, 0.68, 1.0)), "Lightning": ((0.80, 0.82, 1.0), (0.30, 0.30, 1.0))}


def build_conflux(kind: str) -> bytes:
    """The element Elemental Conflux favours now: three small motes of it that circle the waist, 44 out, each with a short tail. Origin at the waist."""
    model = EffectModel(f"Conflux{kind}", loop=True)
    core, glow = CONFLUX_TINTS[kind]
    spots = [(math.cos(k / 3.0 * math.tau) * 44.0, math.sin(k / 3.0 * math.tau) * 44.0, 6.0 * (k - 1)) for k in range(3)]
    turn = dict(duration=1.8, alpha=steady(1.8), spin=(0.0, 0.0, 1.0))
    model.layer("Heart", merged([make_glow_at(p, 7.0) for p in spots]), GLOW, strength=2.0, tint=core, **turn)
    model.layer("Glow", merged([make_glow_at(p, 24.0) for p in spots]), GLOW, strength=0.8, tint=glow, **turn)
    tails = [shifted(make_arc(44.0, k / 3.0 - 0.17, 0.17, 3.6, fade=0.95), (0.0, 0.0, 6.0 * (k - 1))) for k in range(3)]
    model.layer("Tail", merged(tails), GLOW, strength=1.3, tint=glow, **turn)
    if kind == "Lightning":
        for part, seed in enumerate((3, 11)):
            strokes = [make_bolt_ribbon(make_bolt_path(p, (p[0] * 0.72, p[1] * 0.72, p[2] + (12.0 if (k + part) % 2 else -12.0)), 0.3, seed + k, levels=3), 1.2, fade_out=0.6) for k, p in enumerate(spots)]
            model.layer(f"Arc{part}", merged(strokes), GLOW, strength=2.0, tint=core, duration=1.8, alpha=crackle(*((0.12 * part + 0.36 * k, 0.12 * part + 0.36 * k + 0.16, 1.0) for k in range(5)), end=1.8), spin=(0.0, 0.0, 1.0))
    else:
        rows = make_orbiting_sparks(count=14, r_min=36.0, r_max=52.0, y_span=(-10.0, 10.0), size=2.4, color=WHITE, seed=7)
        model.layer("Specks", rows, SPARKS, strength=2.2, tint=core, **turn)
    return model.build()


# ---------------------------------------------------------------------------
# What a skill shows while its condition holds, or when it uses one up
# ---------------------------------------------------------------------------
FRENZY, ENDURANCE, POWER = (0.46, 1.0, 0.30), (1.0, 0.50, 0.18), (0.36, 0.52, 1.0)
RUST_DARK, RUST_PALE = (44, 32, 25), (214, 178, 138)


def solid_fill(mesh: Mesh) -> Mesh:
    """The mesh without a texture: every corner takes the solid middle of GLOW, so that a patch covers what is under it."""
    return [(p, FLAT, c) for p, _, c in mesh[0]], mesh[1]


def soft_shafts(feet: Sequence[tuple[float, float, float]], tips: Sequence[tuple[float, float, float]], width: float) -> tuple[Mesh, Mesh]:
    """Shafts of light: a thin heart and a wide veil for each, so that they glow instead of cutting."""
    return (merged([make_spear(a, b, width * 0.5, full=0.30, level=0.8) for a, b in zip(feet, tips)]), merged([make_spear(a, b, width * 3.2, full=0.30, level=0.6) for a, b in zip(feet, tips)]))


def rolled(mesh: Mesh, angle: float) -> Mesh:
    """Turned about +Y, the way ahead."""
    return tipped_over(mesh, (0.0, angle, 0.0))


def build_evis_open() -> bytes:
    """The blow that opens Eviscerate: two long gold cuts cross in front of the player, and streaks of air shoot out past the target. Origin at the player's chest, +Y ahead, reach 110."""
    model = EffectModel("EvisOpen", loop=False)
    end, hit = SHOW_SEC["kEvisOpenSec"], (0.0, 74.0, 0.0)
    for part, (tilt, begin) in enumerate(((0.80, 0.0), (-0.80, 0.045))):
        keys = lambda *k, b=begin: [(0.0, 0.0), *([(b, 0.0)] if b else []), *((b + t, v) for t, v in k)]
        model.layer(f"Edge{part}", rolled(merged([make_crescent(108.0, 9.0, 0.25, 0.46, tall=3.2), make_fine_cuts(5, 108.0, 0.25, 0.45, width=2.6, depth=38.0, seed=3 + part)]), tilt), GLOW, duration=begin + 0.21, strength=2.7,
                    tint=BLADE_LIGHT, alpha=keys((0.012, 1.0), (0.08, 0.8), (0.21, 0.0)))
        model.layer(f"Sheen{part}", rolled(make_crescent(106.0, 50.0, 0.25, 0.47, grain=(0.05, 0.45, 0.3 * part, 1.6)), tilt), SWIRL, duration=begin + 0.34, strength=1.35, tint=BLADE_EDGE, soft=5.0, alpha=keys((0.02, 1.0), (0.12, 0.5), (0.34, 0.0)))
        model.layer(f"Mark{part}", shifted(rolled(make_spear((-100.0, 0.0, 0.0), (100.0, 0.0, 0.0), 4.4, full=0.5), tilt), hit), GLOW, duration=end, strength=2.0, tint=BLADE_LIGHT, alpha=keys((0.012, 1.0), (0.20, 0.6), (end - begin, 0.0)))
    model.layer("Flash", shifted(merged([make_star(17, 92.0, 3.0, 9), make_glow_ball(48.0, 48.0, 0.0)]), hit), GLOW, duration=0.18, strength=2.0, tint=BLADE_LIGHT, soft=6.0, alpha=[(0.0, 0.2), (0.05, 1.0), (0.10, 0.45), (0.18, 0.0)])
    streaks = [tinted(make_spear((x, 48.0 + 26.0 * r, z), (x * 2.1, 118.0 + 62.0 * e, z * 2.1), 2.4 + 1.8 * r, full=0.7), *(0.45 + 0.55 * e,) * 3)
               for a, r, e in scatter(16, 8) for x, z in ((math.cos(a) * (14.0 + 26.0 * r), math.sin(a) * (12.0 + 22.0 * r)),)]
    model.layer("Streaks", merged(streaks), GLOW, duration=0.26, strength=1.4, tint=BLADE_LIGHT, alpha=[(0.0, 0.0), (0.05, 1.0), (0.12, 0.6), (0.26, 0.0)], move=[(0.0, (0.0, -26.0, 0.0)), (0.10, (0.0, 0.0, 0.0)), (0.26, (0.0, 30.0, 0.0))])
    model.layer("Sparks", shifted(make_cone_sparks(24, 1.4, 20.0, 104.0, 6.6, 2.4, 11, lift=0.35), hit), SPARKS, duration=0.58, strength=2.5, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.05, 0.0), (0.08, 1.0), (0.3, 0.75), (0.58, 0.0)],
                scale=[(0.0, 0.6), (0.05, 0.6), (0.18, 0.95), (0.58, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 6.0)), (0.58, (0.0, 0.0, -22.0))])
    return build_show(model, "kEvisOpenSec")


def build_evis_mark() -> bytes:
    """Where a cut of Eviscerate went through the target: a flash of needles and sparks, and a straight gold line far longer than the body. It is broad for a tenth of a second, then a thread that hangs in the air for a second, so that one target wears several at once. Origin on the target's skin, +Y the way of the blow, the line along X. EvisGore brings the blood."""
    model = EffectModel("EvisMark", loop=False)
    end, across = SHOW_SEC["kEvisMarkSec"], ((-146.0, -4.0, 0.0), (146.0, -4.0, 0.0))
    model.layer("Mark", make_spear(*across, 5.2, full=0.5), GLOW, duration=end, strength=2.6, tint=BLADE_LIGHT, alpha=[(0.0, 0.3), (0.012, 1.0), (0.12, 0.8), (0.42, 0.5), (0.72, 0.22), (end, 0.0)], scale=[(0.0, 0.45), (0.05, 0.9), (0.16, 1.0), (end, 1.02)])
    model.layer("Heat", make_spear(*across, 30.0, full=0.5), GLOW, duration=0.36, strength=0.75, tint=BLADE_EDGE, soft=3.0, alpha=[(0.0, 0.6), (0.015, 1.0), (0.12, 0.45), (0.36, 0.0)])
    model.layer("Needles", shifted(merged([make_star(13, 74.0, 2.6, 5), make_glow_ball(30.0, 30.0, 0.0)]), (0.0, -5.0, 0.0)), GLOW, duration=0.13, strength=2.4, tint=BLADE_LIGHT, soft=3.0, alpha=[(0.0, 0.7), (0.015, 1.0), (0.06, 0.5), (0.13, 0.0)])
    model.layer("Sparks", make_cone_sparks(18, 1.3, 16.0, 112.0, 6.0, 2.2, 7, lift=0.2), SPARKS, duration=0.44, strength=2.5, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.015, 1.0), (0.2, 0.7), (0.44, 0.0)],
                scale=[(0.0, 0.60), (0.12, 0.96), (0.44, 1.10)], move=[(0.0, (0.0, 0.0, 0.0)), (0.44, (0.0, 0.0, -18.0))])
    return build_show(model, "kEvisMarkSec")


def build_evis_glint() -> bytes:
    """The blade catches the light: as the strong attack that opens Eviscerate is drawn back, and as the sword is swung clean at the end. Origin on the blade."""
    model = EffectModel("EvisGlint", loop=False)
    end = SHOW_SEC["kEvisGlintSec"]
    glint = merged([make_flat_line(((0.0, -44.0), (0.0, 0.0), (0.0, 44.0)), 3.0, fade_in=0.5, fade_out=0.5), make_flat_line(((-26.0, 0.0), (0.0, 0.0), (26.0, 0.0)), 2.4, fade_in=0.5, fade_out=0.5)])
    model.face_camera("Glint", [model.layer("Gleam", glint, GLOW, duration=end, strength=2.8, tint=BLADE_LIGHT, alpha=[(0.0, 0.0), (0.05, 1.0), (0.11, 0.7), (end, 0.0)], scale=[(0.0, 0.3), (0.06, 1.0), (end, 0.7)]),
                                model.layer("GleamGlow", make_glow_ball(30.0, 30.0, 0.0), GLOW, duration=end, strength=0.9, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.05, 1.0), (end, 0.0)])], (0.0, 0.0, 0.0))
    return build_show(model, "kEvisGlintSec")


def build_evis_finish() -> bytes:
    """The cut that kills: one long gold line where the body was cut through, sheets of blood thrown every way, and a red cloud that swells round the body and sinks. Origin in the target's chest, +Y the way of the blow, radius 130."""
    model = EffectModel("EvisFinish", loop=False)
    end = SHOW_SEC["kEvisFinishSec"]
    through = ((-128.0, 0.0, -50.0), (126.0, 6.0, 70.0))
    model.layer("Mist", merged([make_puffs(9, 46.0, 88.0, 3, squash=0.8, tip=0.8), shifted(make_puffs(5, 34.0, 70.0, 12, squash=0.7, tip=0.6), (0.0, 44.0, -8.0))]), SMOKE, duration=1.1, strength=1.05, tint=GORE_MIST, cover=True, lit=0.85, haze=True, soft=12.0,
                alpha=[(0.0, 0.0), (0.05, 0.82), (0.30, 0.58), (1.1, 0.0)], scale=[(0.0, 0.30), (0.14, 0.88), (0.45, 1.12), (1.1, 1.30)], move=[(0.0, (0.0, 0.0, 0.0)), (1.1, (0.0, 14.0, -26.0))], spin=(0.0, 0.0, 0.03))
    model.layer("Cut", make_spear(*through, 6.4, full=0.5), GLOW, duration=0.42, strength=2.6, tint=BLADE_LIGHT, alpha=[(0.0, 0.8), (0.015, 1.0), (0.12, 0.6), (0.42, 0.0)], scale=[(0.0, 0.7), (0.04, 1.0), (0.42, 1.03)])
    model.layer("Heat", make_spear(*through, 30.0, full=0.5), GLOW, duration=0.20, strength=0.7, tint=BLADE_EDGE, soft=4.0, alpha=[(0.0, 1.0), (0.07, 0.5), (0.20, 0.0)])
    model.layer("Needles", merged([make_star(13, 84.0, 2.4, 9), make_glow_ball(38.0, 38.0, 0.0)]), GLOW, duration=0.10, strength=2.1, tint=BLADE_LIGHT, soft=6.0, alpha=[(0.0, 0.8), (0.015, 1.0), (0.05, 0.4), (0.10, 0.0)], scale=[(0.0, 0.6), (0.03, 1.0), (0.10, 1.1)])
    model.layer("Sparks", make_cone_sparks(20, 2.6, 16.0, 118.0, 5.4, 2.0, 5, lift=0.2), SPARKS, duration=0.5, strength=2.2, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.02, 1.0), (0.24, 0.7), (0.5, 0.0)], scale=[(0.0, 0.6), (0.14, 0.95), (0.5, 1.1)],
                move=[(0.0, (0.0, 0.0, 0.0)), (0.5, (0.0, 0.0, -18.0))])
    model.layer("Streams", merged([make_gouts(17, 108.0, 27.0, 6.0, 4, 11, low=-0.3), make_spurts(9, 0.8, 132.0, 32.0, 8.0, 4, 4, lift=0.25)]), STREAMS, duration=0.72, strength=1.9, tint=GORE, soft=5.0, cover=True, lit=0.8, alpha=[(0.0, 0.0), (0.03, 1.0), (0.32, 0.9), (0.72, 0.0)],
                scale=[(0.0, 0.40), (0.09, 0.90), (0.72, 1.14)], move=[(0.0, (0.0, 0.0, 0.0)), (0.16, (0.0, 0.0, 5.0)), (0.72, (0.0, 0.0, -56.0))])
    model.layer("Drops", make_drops(46, 26.0, 126.0, 8.0, 7), DROPS, duration=end, strength=1.5, tint=GORE, soft=3.0, cover=True, lit=0.8, alpha=[(0.0, 0.0), (0.04, 1.0), (0.85, 0.9), (end, 0.0)],
                scale=[(0.0, 0.5), (0.11, 0.90), (end, 1.08)], move=[(0.0, (0.0, 0.0, 0.0)), (0.24, (0.0, 0.0, 14.0)), (0.60, (0.0, 0.0, -24.0)), (end, (0.0, 0.0, -96.0))])
    return build_show(model, "kEvisFinishSec")


def build_evis_gore() -> bytes:
    """The blood that every cut of Eviscerate throws out behind the target: torn sheets that follow the blade, drops that fall, and a red breath of mist. Origin on the target's skin, +Y the way of the blow, the blade ran along X."""
    model = EffectModel("EvisGore", loop=False)
    end = SHOW_SEC["kEvisGoreSec"]
    model.layer("Mist", shifted(make_puffs(5, 24.0, 58.0, 9, squash=0.7, tip=0.9), (0.0, 26.0, 0.0)), SMOKE, duration=0.5, strength=1.0, tint=GORE_MIST, cover=True, lit=0.85, haze=True, soft=8.0,
                alpha=[(0.0, 0.0), (0.03, 0.78), (0.18, 0.50), (0.5, 0.0)], scale=[(0.0, 0.35), (0.10, 0.85), (0.5, 1.30)], move=[(0.0, (0.0, 0.0, 0.0)), (0.5, (0.0, 22.0, -8.0))])
    model.layer("Streams", make_spurts(11, 0.95, 92.0, 25.0, 3.0, 4, 6, lift=0.18), STREAMS, duration=0.5, strength=1.8, tint=GORE, soft=4.0, cover=True, lit=0.8, alpha=[(0.0, 0.0), (0.02, 1.0), (0.22, 0.9), (0.5, 0.0)],
                scale=[(0.0, 0.35), (0.07, 0.88), (0.5, 1.16)], move=[(0.0, (0.0, 0.0, 0.0)), (0.12, (0.0, 4.0, 3.0)), (0.5, (0.0, 14.0, -40.0))])
    model.layer("Drops", shifted(make_drops(22, 16.0, 78.0, 6.4, 5), (0.0, 30.0, 4.0)), DROPS, duration=end, strength=1.5, tint=GORE, soft=3.0, cover=True, lit=0.8, alpha=[(0.0, 0.0), (0.03, 1.0), (0.5, 0.9), (end, 0.0)],
                scale=[(0.0, 0.45), (0.09, 0.90), (end, 1.10)], move=[(0.0, (0.0, 0.0, 0.0)), (0.16, (0.0, 12.0, 9.0)), (0.42, (0.0, 26.0, -22.0)), (end, (0.0, 36.0, -78.0))])
    return build_show(model, "kEvisGoreSec")


def build_evis_bloom() -> bytes:
    """The sword is swung clean and every wound of the flurry bursts open late: a thin white line parts the body, then blood fountains up and outwards at once, then a second time, over a thick red cloud. Origin in the target's chest, +Y away from the swordsman, radius 170."""
    model = EffectModel("EvisBloom", loop=False)
    end = SHOW_SEC["kEvisBloomSec"]
    parts = merged([make_spear((-92.0, 0.0, -26.0), (92.0, 0.0, 34.0), 4.6, full=0.5), make_spear((-70.0, 0.0, 44.0), (74.0, 0.0, -40.0), 3.8, full=0.5)])
    model.layer("Lines", parts, GLOW, duration=0.16, strength=2.8, tint=BLADE_LIGHT, alpha=[(0.0, 0.6), (0.015, 1.0), (0.07, 0.8), (0.16, 0.0)], scale=[(0.0, 0.6), (0.05, 1.0), (0.16, 1.05)])
    model.layer("Mist", merged([make_puffs(12, 62.0, 112.0, 21, squash=0.8, tip=0.8), shifted(make_puffs(5, 34.0, 84.0, 30, squash=0.9, tip=0.5), (0.0, 0.0, 56.0))]), SMOKE, duration=1.3, strength=1.1, tint=GORE_MIST, cover=True, lit=0.85, haze=True, soft=14.0,
                alpha=[(0.0, 0.0), (0.02, 0.0), (0.09, 0.88), (0.42, 0.62), (1.3, 0.0)], scale=[(0.0, 0.25), (0.02, 0.25), (0.18, 0.90), (0.55, 1.14), (1.3, 1.34)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 10.0)), (1.3, (0.0, 12.0, -30.0))], spin=(0.0, 0.0, 0.03))
    for part, (count, low, long, wide, begin, seed) in enumerate(((20, -0.1, 138.0, 34.0, 0.0, 17), (12, 0.55, 176.0, 38.0, 0.11, 29))):
        last, grown = 0.86 + begin, begin + (0.13 if part else 0.07)  # the first wave comes with the swing of the sword itself
        wait = [(0.0, 0.0), (begin, 0.0)] if part else [(0.0, 0.7)]
        model.layer(f"Streams{part}", make_gouts(count, long, wide, 6.0, 4, seed, low=low), STREAMS, duration=last, strength=1.95, tint=GORE, soft=5.0, cover=True, lit=0.8,
                    alpha=[*wait, (begin + 0.03, 1.0), (begin + 0.40, 0.9), (last, 0.0)], scale=[*([(0.0, 0.25)] if part else []), (begin, 0.25), (grown, 0.92), (last, 1.16)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (begin + 0.20, (0.0, 0.0, 12.0)), (last, (0.0, 0.0, -66.0))])
    model.layer("Drops", make_drops(64, 34.0, 168.0, 9.0, 19, low=-0.1), DROPS, duration=end, strength=1.5, tint=GORE, soft=3.0, cover=True, lit=0.8, alpha=[(0.0, 0.0), (0.04, 0.0), (0.08, 1.0), (1.05, 0.9), (end, 0.0)],
                scale=[(0.0, 0.3), (0.04, 0.3), (0.20, 0.90), (end, 1.10)], move=[(0.0, (0.0, 0.0, 0.0)), (0.32, (0.0, 0.0, 26.0)), (0.75, (0.0, 0.0, -24.0)), (end, (0.0, 0.0, -118.0))])
    return build_show(model, "kEvisBloomSec")


def build_evis_pool() -> bytes:
    """Under a body that Eviscerate cut through: the blood that fell runs far out over the floor, stays while the fight goes on, and soaks away. Origin on the floor, +Y the way of the blow."""
    model = EffectModel("EvisPool", loop=False)
    end = SHOW_SEC["kEvisPoolSec"]
    model.layer("Runs", merged([make_floor_gouts(13, 6.0, 132.0, 50.0, 2), make_floor_gouts(7, 0.0, 58.0, 54.0, 5)]), LIQUID, duration=end, strength=1.0, tint=GORE, cover=True, lit=0.9, alpha=[(0.0, 0.0), (0.12, 0.0), (0.24, 0.95), (3.4, 0.88), (end, 0.0)],
                scale=[(0.0, 0.30), (0.12, 0.30), (0.46, 0.96), (1.6, 1.04), (end, 1.05)])
    return build_show(model, "kEvisPoolSec")


def build_evis_dash() -> bytes:
    """The step between two cuts of Eviscerate, 200 long along +Y from the origin, chest high: a sheaf of fine lines over a soft band of gold that swells towards where the player now stands."""
    model = EffectModel("EvisDash", loop=False)
    end = SHOW_SEC["kEvisDashSec"]
    lines = []
    for i, (a, r, e) in enumerate(scatter(15, 6)):
        x, z = math.cos(a) * (5.0 + 16.0 * r), -10.0 + 56.0 * math.sin(a) * (0.3 + 0.7 * r)
        begin = 86.0 * ((i * 0.382) % 1.0)
        lines.append(tinted(make_spear((x, begin, z), (x * 0.8, min(205.0, begin + 56.0 + 80.0 * e), z * 0.9), 1.3 + 1.1 * r, full=0.70), *(0.35 + 0.65 * e,) * 3))
    model.layer("Lines", merged(lines), GLOW, duration=0.13, strength=1.7, tint=paled(BLADE_LIGHT, 0.4), alpha=[(0.0, 0.8), (0.02, 1.0), (0.06, 0.6), (0.13, 0.0)], move=[(0.0, (0.0, -13.0, 0.0)), (0.13, (0.0, 20.0, 0.0))])
    model.layer("Body", merged([make_spear((x, 0.0, z), (x * 0.7, 204.0, z * 0.8), w, full=0.90) for x, z, w in ((0.0, 14.0, 42.0), (-4.0, -26.0, 30.0))]), GLOW, duration=end, strength=0.42, tint=BLADE_EDGE, soft=6.0, alpha=[(0.0, 1.0), (0.07, 0.55), (end, 0.0)])
    return build_show(model, "kEvisDashSec")


# Where the body is halfway through each of the four cuts of the skill_evis clips, in game units from the feet: hip, neck, head,
# right shoulder, elbow and hand, the left three, right hip, knee and ankle, the left three, right and left toe, then the hilt and
# the point of the right and the left blade.
EVIS_STANCES = {
    "one": (
        ((-9, 8, 61), (-19, 15, 101), (-23, 17, 106), (-15, 31, 95), (-21, 40, 75), (-28, 47, 62), (-24, 2, 97), (-41, 1, 82), (-52, 12, 84), (-4, 12, 60), (-15, 13, 26), (-9, -14, 22), (-13, 3, 62), (-28, 19, 34), (-30, 15, 6), (-7, -16, 12), (-35, 22, 0), (-34, 47, 58), (-41, 114, 51), (-54, 19, 87), (-56, -12, 148)),
        ((0, -10, 60), (3, -5, 103), (6, 0, 108), (15, -13, 106), (37, -8, 105), (52, -4, 105), (-8, 3, 97), (-17, 16, 81), (-8, 28, 75), (6, -12, 60), (28, -7, 32), (24, -19, 7), (-6, -8, 60), (-18, 8, 31), (-34, 8, 8), (33, -17, 1), (-33, 16, 2), (59, -6, 102), (79, 58, 98), (-2, 31, 72), (21, 29, 137)),
        ((0, 0, 40), (2, 18, 79), (-2, 21, 84), (2, 33, 73), (-20, 35, 72), (-36, 31, 74), (-3, 5, 83), (-2, -17, 81), (-7, -32, 80), (5, 3, 38), (17, 16, 6), (33, -7, 8), (-5, -3, 43), (-30, 21, 34), (-30, 16, 7), (38, -2, 0), (-35, 23, 0), (-42, 30, 79), (-60, 95, 76), (-12, -38, 78), (-67, 1, 79)),
        ((0, 4, 42), (8, 23, 79), (10, 28, 84), (22, 15, 77), (41, 27, 82), (49, 41, 85), (-5, 27, 76), (-20, 27, 59), (-21, 40, 50), (5, 0, 42), (29, 10, 18), (19, -15, 10), (-6, 9, 42), (-9, 41, 28), (-15, 24, 7), (23, -14, 0), (-14, 33, 0), (56, 42, 83), (42, 108, 91), (-20, 44, 43), (25, 86, 72)),
    ),
    "dual": (
        ((3, -8, 67), (-7, -9, 109), (-13, -11, 113), (-8, 5, 100), (-12, 16, 80), (-21, 23, 69), (-8, -25, 108), (-29, -31, 103), (-44, -30, 107), (0, -2, 67), (-10, -10, 34), (0, -9, 8), (6, -14, 68), (-11, -27, 39), (-15, -29, 12), (-5, -13, -1), (-20, -35, 5), (-26, 24, 66), (-51, 87, 61), (-51, -28, 106), (-35, 33, 133)),
        ((3, -7, 53), (-3, 4, 94), (0, 10, 98), (-1, -7, 100), (6, -25, 112), (14, -33, 123), (-8, 16, 87), (-25, 19, 72), (-37, 22, 62), (6, -13, 54), (30, -18, 28), (20, -33, 7), (0, -1, 52), (-15, 21, 28), (-33, 13, 8), (28, -29, 0), (-37, 20, 1), (20, -38, 124), (73, 1, 141), (-41, 20, 56), (-51, 84, 36)),
        ((4, -18, 59), (0, -11, 103), (-4, -6, 107), (13, -3, 100), (14, 18, 90), (14, 33, 96), (-11, -18, 102), (-17, -34, 88), (-30, -41, 80), (11, -17, 59), (18, -24, 25), (17, -48, 10), (-2, -19, 59), (-7, 3, 32), (-9, 2, 4), (22, -46, 1), (-13, 11, -1), (13, 37, 100), (-35, 41, 52), (-35, -41, 75), (-36, -108, 70)),
        ((-36, 6, 53), (-45, 12, 94), (-49, 16, 99), (-30, 12, 94), (-13, -2, 87), (0, 4, 81), (-59, 14, 85), (-51, 32, 74), (-55, 47, 71), (-30, 9, 55), (-3, 20, 35), (20, 18, 19), (-42, 4, 52), (-70, 3, 31), (-87, -5, 10), (27, 24, 13), (-95, -3, 3), (5, 5, 75), (-15, 70, 79), (-51, 53, 67), (-102, 97, 76)),
    ),
    "two": (
        ((2, 0, 66), (-12, 0, 108), (-17, 1, 113), (-2, 13, 109), (-4, 23, 88), (-17, 30, 82), (-25, -5, 97), (-33, 8, 80), (-27, 23, 78), (7, 3, 67), (10, -3, 32), (17, -28, 22), (-4, -3, 65), (-10, 13, 34), (-9, 11, 6), (21, -34, 14), (-16, 18, 2), (-23, 33, 79), (-15, 85, 123), (-23, 28, 73), (-11, 71, 124)),
        ((0, -22, 57), (21, -16, 96), (28, -16, 98), (14, -25, 103), (35, -29, 94), (47, -20, 92), (29, -9, 81), (46, -17, 68), (54, -24, 80), (0, -28, 58), (23, -35, 32), (18, -31, 5), (0, -15, 56), (-17, -17, 25), (-42, -19, 12), (26, -36, 0), (-45, -14, 4), (54, -19, 89), (48, 48, 86), (54, -27, 87), (53, 36, 113)),
        ((0, 1, 58), (-4, 3, 103), (-10, 4, 107), (-5, 21, 97), (-18, 22, 78), (-33, 18, 82), (-12, -9, 98), (-29, -10, 83), (-35, 5, 83), (3, 7, 59), (18, 11, 26), (37, 2, 8), (-3, -4, 58), (-26, 7, 33), (-30, 7, 6), (35, 10, 1), (-40, 8, 5), (-41, 17, 83), (-51, 83, 88), (-41, 8, 79), (-9, 68, 87)),
        ((-7, -4, 66), (-8, 2, 109), (-4, 1, 115), (-6, -12, 112), (15, -13, 103), (27, -1, 104), (-2, 15, 97), (17, 4, 91), (29, -6, 94), (-4, -10, 65), (19, -11, 39), (19, -15, 11), (-9, 2, 66), (-15, 14, 33), (-32, 14, 11), (20, -11, 1), (-33, 23, 4), (34, -1, 102), (31, 67, 106), (33, -9, 100), (33, 52, 131)),
    ),
}


def build_evis_ghost(grip: str, cut: int) -> bytes:
    """The body Eviscerate leaves behind when it steps on: the stance of the cut it has just made, drawn in strokes of gold light that run along the limbs and overshoot them, over a faint glow that fills the shape. Origin at the feet, +Y the way it faced."""
    model = EffectModel("EvisGhost", loop=False)
    end = SHOW_SEC["kEvisGhostSec"]
    j, rng, strokes, shape = EVIS_STANCES[grip][cut], random.Random(11 + cut), [], []
    mix = lambda a, b, t: tuple(p + (q - p) * t for p, q in zip(a, b))

    def limb(a, b, wide_a, wide_b, count, level=1.0):
        """Strokes round the way from a to b, thicker and brighter on the outline, and one soft beam for the mass between them."""
        axis = normalize3(tuple(q - p for p, q in zip(a, b)))
        across = normalize3(cross3(axis, (0.31, 0.88, 0.36)))
        up = cross3(axis, across)
        for i in range(count):
            turn = math.tau * (i + rng.uniform(-0.3, 0.3)) / count
            c, d, edge = math.cos(turn), math.sin(turn), rng.uniform(0.72, 1.0)
            near = lambda t, wide: tuple(p + wide * edge * (c * u + d * v) for p, u, v in zip(mix(a, b, t), across, up))
            begin, stop = rng.uniform(-0.12, 0.25), rng.uniform(0.80, 1.18)
            bright = level * rng.uniform(0.45, 1.0)
            strokes.append(tinted(make_spear(near(begin, wide_a), near(stop, wide_b), rng.uniform(1.8, 3.4), full=rng.uniform(0.4, 0.7), steps=6), bright, bright, bright))
        shape.append(tinted(make_spear(mix(a, b, -0.22), mix(a, b, 1.22), (wide_a + wide_b) * 1.7, full=0.5, steps=8), level, level, level))

    hip, neck, head = j[:3]
    limb(hip, neck, 10.0, 14.0, 16)
    limb(j[6], j[3], 6.0, 6.0, 6)
    crown = normalize3(tuple(b - a for a, b in zip(neck, head)))
    limb(mix(neck, head, 0.6), tuple(h + 17.0 * c for h, c in zip(head, crown)), 6.0, 6.6, 9)
    for a, b, c in ((3, 4, 5), (6, 7, 8)):
        limb(j[a], j[b], 6.0, 4.6, 6)
        limb(j[b], j[c], 4.6, 3.2, 5)
    for a, b, c, d in ((9, 10, 11, 15), (12, 13, 14, 16)):
        limb(j[a], j[b], 8.6, 6.0, 7, 0.9)
        limb(j[b], j[c], 6.0, 3.8, 6, 0.7)
        limb(j[c], j[d], 3.6, 2.4, 3, 0.5)
    blades = [make_spear(hilt, mix(hilt, point, 1.12), 5.4, full=0.35) for hilt, point in ((j[17], j[18]), (j[19], j[20]))[:2 if grip == "dual" else 1]]
    drift = [(0.0, (0.0, 0.0, 0.0)), (end, (0.0, -7.0, 3.0))]
    model.layer("Strokes", merged(strokes), GLOW, duration=end, strength=1.7, tint=BLADE_LIGHT, alpha=[(0.0, 0.0), (0.025, 1.0), (0.12, 0.65), (0.24, 0.25), (end, 0.0)], move=drift)
    model.layer("Shape", merged(shape), GLOW, duration=end, strength=0.34, tint=BLADE_EDGE, soft=5.0, alpha=[(0.0, 0.0), (0.025, 1.0), (0.10, 0.6), (0.26, 0.2), (end, 0.0)], move=drift)
    model.layer("Blades", merged(blades), GLOW, duration=end, strength=2.0, tint=BLADE_LIGHT, alpha=[(0.0, 0.0), (0.025, 1.0), (0.14, 0.6), (end, 0.0)], move=drift)
    return build_show(model, "kEvisGhostSec")


def build_evis_burst() -> bytes:
    """The sword is swung clean after the last cut of Eviscerate and what is left of the frenzy bursts out: a star of needles at the chest, cuts that flash all round the player, a thin ring that races over the ground and sparks that rise. Origin at the feet, +Y ahead."""
    model = EffectModel("EvisBurst", loop=False)
    end, chest = SHOW_SEC["kEvisBurstSec"], (0.0, 0.0, 78.0)
    model.layer("Needles", shifted(merged([make_star(23, 128.0, 3.2, 13), make_glow_ball(64.0, 64.0, 0.0)]), chest), GLOW, duration=0.20, strength=2.1, tint=BLADE_LIGHT, soft=6.0, alpha=[(0.0, 0.5), (0.02, 1.0), (0.08, 0.5), (0.20, 0.0)], scale=[(0.0, 0.5), (0.05, 1.0), (0.20, 1.12)])
    for part, (tilt, turn) in enumerate(((0.55, 0.12), (-0.62, 0.45), (0.10, 0.78))):
        model.layer(f"Cut{part}", shifted(rolled(merged([make_crescent(118.0, 7.0, turn, 0.42, tall=2.6), make_fine_cuts(3, 118.0, turn, 0.40, width=2.2, seed=5 + part)]), tilt), chest), GLOW, duration=0.24, strength=2.1, tint=BLADE_LIGHT,
                    alpha=[(0.0, 0.0), (0.012 + 0.02 * part, 1.0), (0.10, 0.7), (0.24, 0.0)])
    model.layer("Ring", torn_ring(make_ring(88.0, 102.0, 3.0, 0.5, segments=72), 9), GLOW, duration=0.42, strength=1.3, tint=BLADE_EDGE, soft=3.0, alpha=[(0.0, 0.0), (0.02, 1.0), (0.18, 0.6), (0.42, 0.0)], scale=[(0.0, 0.25), (0.10, 0.95), (0.42, 1.65)])
    model.layer("Sparks", shifted(make_star(30, 104.0, 2.0, 21), chest), GLOW, duration=0.12, strength=1.2, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.03, 1.0), (0.12, 0.0)])
    for part, way in enumerate((0.0, math.tau / 3, 2 * math.tau / 3)):
        flying = make_cone_sparks(13, 1.25, 26.0, 132.0, 6.8, 2.3, 17 + part, lift=0.55)
        c, s = math.cos(way), math.sin(way)
        flying = ([((x * c - y * s, x * s + y * c, z), uv, colour) for (x, y, z), uv, colour in flying[0]], flying[1])
        model.layer(f"Embers{part}", shifted(flying, chest), SPARKS, duration=end, strength=2.4, tint=BLADE_EDGE, alpha=[(0.0, 0.0), (0.03, 1.0), (0.4, 0.7), (end, 0.0)],
                    scale=[(0.0, 0.4), (0.16, 0.92), (end, 1.14)], move=[(0.0, (0.0, 0.0, 0.0)), (0.22, (0.0, 0.0, 8.0)), (end, (0.0, 0.0, -34.0))])
    return build_show(model, "kEvisBurstSec")


def build_evis_step() -> bytes:
    """Where Eviscerate left the ground: a breath of pale air at the height of the shoulders and hips is drawn after the body (+Y is the way it went) and gone at once, and a burst of dust rolls outwards and hangs, so that a chain leaves the whole field in haze. Origin at the feet."""
    model = EffectModel("EvisStep", loop=False)
    end = SHOW_SEC["kEvisStepSec"]
    ghost = make_plumes([((x, -12.0, z), normalize3((0.0, 1.0, lift)), long, wide) for x, z, lift, long, wide in
                         ((-7.0, 46.0, 0.03, 62.0, 24.0), (8.0, 72.0, 0.0, 74.0, 30.0), (-3.0, 98.0, -0.03, 60.0, 24.0))])
    model.layer("Ghost", ghost, SMOKE, duration=0.14, strength=0.9, tint=paled(BLADE_LIGHT, 0.45), soft=4.0, alpha=[(0.0, 0.9), (0.05, 0.6), (0.14, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 24.0, 0.0))])
    model.layer("Dust", lifted(make_puffs(10, 34.0, 52.0, 5, squash=0.55, tip=0.35, flat=3), 9.0), SMOKE, duration=end, strength=1.3, tint=(0.60, 0.56, 0.51), cover=True, lit=0.95, haze=True, soft=9.0,
                alpha=[(0.0, 0.0), (0.03, 0.62), (0.22, 0.40), (end, 0.0)], scale=[(0.0, 0.30), (0.10, 0.85), (0.32, 1.16), (end, 1.50)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, -12.0, 5.0))], spin=(0.0, 0.0, 0.05))
    return build_show(model, "kEvisStepSec")


def build_evis_dust() -> bytes:
    """The start and the end of the flurry: dust is kicked off the floor all round. Origin at the feet, +Y ahead, radius 100."""
    model = EffectModel("EvisDust", loop=False)
    end = SHOW_SEC["kEvisDustSec"]
    for part, (count, spread, size, high, last, seed) in enumerate(((14, 58.0, 54.0, 12.0, end, 5), (11, 82.0, 42.0, 8.0, end - 0.25, 14))):
        model.layer(f"Dust{part}", lifted(make_puffs(count, spread, size, seed, squash=0.5, tip=0.35, flat=3), high), SMOKE, duration=last, strength=1.5, tint=(0.60, 0.56, 0.51), cover=True, lit=0.95, haze=True, soft=10.0,
                    alpha=[(0.0, 0.0), (0.04, 0.75), (0.30, 0.48), (last, 0.0)], scale=[(0.0, 0.25), (0.10, 0.72), (0.30, 0.96), (last, 1.22)], spin=(0.0, 0.0, 0.05 - 0.09 * part))
    add_gusts(model, "Wave", make_gusts(8, 98.0, 7.0, 22.0, 8, turns=(0.13, 0.24), rise=4.0, thin=0.7, play=0.10), tint=(1.0, 0.88, 0.72), strength=0.9, soft=6.0, line=0.6, duration=0.40,
              alpha=[(0.0, 0.0), (0.03, 1.0), (0.16, 0.55), (0.40, 0.0)], scale=[(0.0, 0.18), (0.12, 0.80), (0.40, 1.08)])
    return build_show(model, "kEvisDustSec")


def build_evis_zone() -> bytes:
    """How far the flurry reaches: a fine gold line on the floor that never closes, with brighter runs that chase each other along it. Origin on the floor, radius 100."""
    model = EffectModel("EvisZone", loop=True)
    model.layer("Line", torn_ring(make_ring(98.6, 100.4, 2.0, 0.3, segments=96), 4), GLOW, duration=4.0, strength=0.45, tint=BLADE_EDGE, soft=2.0, alpha=steady(4.0), spin=(0.0, 0.0, 0.25))
    runs = [make_sweep(((98.6, 2.0), (99.6, 2.3), (100.6, 2.0)), i / 3.0, -0.20, head=0.03, power=1.3, steps=24) for i in range(3)]
    model.layer("Runs", merged(runs), GLOW, duration=1.3, strength=0.8, tint=BLADE_LIGHT, soft=2.0, alpha=steady(1.3), spin=(0.0, 0.0, 1.0))
    model.layer("Glow", torn_ring(make_ring(90.0, 100.6, 1.2, 0.4, segments=72), 9), GLOW, duration=1.3, strength=0.07, tint=BLADE_EDGE, soft=3.0, alpha=pulse(1.3, 0.7, 1.0))
    return model.build()


SPEND_LOOKS = {"Frenzy": (FRENZY, 3), "Endurance": (ENDURANCE, 3), "Power": (POWER, 3), "Fire": ((1.0, 0.52, 0.16), 2), "Cold": ((0.62, 0.84, 1.0), 2), "Lightning": ((0.62, 0.60, 1.0), 2)}


def build_spend(kind: str) -> bytes:
    """A charge or an infusion is used up: what circled the body snaps into the chest and its force goes out as one thin ring.
    Frenzy is a pair of barbs, Endurance broken plates, Power round lights, an infusion its own element. Origin in the chest, reach 80."""
    model = EffectModel(f"Spend{kind}", loop=False)
    end, hit = SHOW_SEC["kSpendSec"], 0.15
    tint, count = SPEND_LOOKS[kind]
    spots = [(math.cos(a) * 58.0, math.sin(a) * 58.0, 14.0 * math.sin(2.1 * i + 0.6)) for i, a in ((i, (i + 0.25) / count * math.tau) for i in range(count))]
    gone = [(0.0, 0.0), (0.02, 1.0), (hit, 1.0), (hit + 0.02, 0.0)]
    rush = dict(duration=hit + 0.02, spin=(0.0, 0.0, 0.22), scale=[(0.0, 1.0), (0.05, 0.92), (hit, 0.10), (hit + 0.02, 0.05)])
    if kind in ("Frenzy", "Endurance", "Cold"):
        parts = []
        for i, p in enumerate(spots):
            inward = normalize3(tuple(-c for c in p))
            bright, dark = {"Frenzy": ((208, 255, 160), (62, 128, 40)), "Endurance": ((255, 196, 120), (120, 48, 18)), "Cold": (ICE_LIGHT, ICE_DARK)}[kind]
            for k in range(3):
                off = tuple(c + d for c, d in zip(p, (6.0 * math.cos(2.1 * k + i), 6.0 * math.sin(2.1 * k + i), 6.0 * (k - 1))))
                size, wide, thick = {"Frenzy": (30.0, 2.8, 1.8), "Endurance": (17.0, 6.6, 3.4), "Cold": (24.0, 3.8, 2.6)}[kind]
                parts.append(make_splinter(off, inward, (0.0, 0.0, 1.0), size * (1.0 - 0.18 * k), wide, thick, 0.3 * k, bright=bright, dark=dark))
        model.layer("Pieces", merged(parts), GLOW, strength=1.4, cover=True, solid=True, lit=0.15, alpha=gone, **rush)
    elif kind == "Fire":
        balls = merged([shifted(make_fireballs(3, 5.0, 28.0, 5 + i), p) for i, p in enumerate(spots)])
        model.layer("Pieces", balls, FIREBALL, strength=1.6, tint=(1.0, 0.70, 0.34), alpha=gone, **rush)
    elif kind == "Lightning":
        balls = merged([shifted(make_arc_ball(8, 21.0, 2.6, 5 + 8 * i, levels=3), p) for i, p in enumerate(spots)])
        model.layer("Pieces", balls, GLOW, strength=2.2, tint=(0.82, 0.82, 1.0), alpha=gone, **rush)
    else:
        model.layer("Pieces", merged([make_glow_at(p, 15.0) for p in spots]), GLOW, strength=2.4, tint=paled(tint, 0.55), alpha=gone, **rush)
    model.layer("Halo", merged([make_glow_at(p, 46.0) for p in spots]), GLOW, strength=1.0, tint=tint, soft=5.0, alpha=gone, **rush)
    streaks = merged([make_spear(p, tuple(0.08 * c for c in p), 7.0, full=0.25) for p in spots])
    model.layer("Streaks", streaks, GLOW, duration=0.24, strength=1.5, tint=paled(tint, 0.25), spin=(0.0, 0.0, 0.05), soft=3.0, alpha=[(0.0, 0.0), (0.06, 0.0), (hit, 1.0), (0.24, 0.0)])
    model.layer("Flash", merged([make_star(13, 62.0, 4.4, 9), make_glow_ball(74.0, 74.0, 0.0)]), GLOW, duration=0.36, strength=1.5, tint=paled(tint, 0.38), soft=6.0, alpha=[(0.0, 0.0), (hit - 0.02, 0.0), (hit, 1.0), (0.22, 0.4), (0.36, 0.0)],
                scale=[(0.0, 0.4), (hit, 0.5), (0.19, 1.0), (0.36, 1.15)])
    add_gusts(model, "Ring", make_gusts(6, 80.0, 0.0, 17.0, 6, turns=(0.14, 0.24), rise=4.0, thin=0.9, play=0.08), tint=tint, strength=1.8, soft=5.0, line=2.2, duration=0.44, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.30, 0.75), (0.44, 0.0)],
              scale=[(0.0, 0.15), (hit, 0.15), (0.26, 0.86), (0.44, 1.06)], spin=(0.0, 0.0, 0.10))
    model.layer("Motes", make_spark_debris_cloud(24, 16.0, 62.0, -30.0, 36.0, 5.0, 2.0, WHITE, WHITE, 9), SPARKS, duration=end, strength=2.8, tint=paled(tint, 0.10), alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.45, 0.85), (end, 0.0)],
                scale=[(0.0, 0.1), (hit, 0.1), (0.28, 0.85), (end, 1.12)], move=[(0.0, (0.0, 0.0, 0.0)), (0.3, (0.0, 0.0, 4.0)), (end, (0.0, 0.0, 22.0 if kind == "Fire" else -22.0))])
    return build_show(model, "kSpendSec")


def build_glory_ready() -> bytes:
    """Glory is full: a ring of gold runs out from the feet, thin shafts of light rise round the body and sparks climb after them. Origin at the feet."""
    model = EffectModel("GloryReady", loop=False)
    end = SHOW_SEC["kGloryReadySec"]
    spots = [(math.cos(a) * (30.0 + 16.0 * r), math.sin(a) * (30.0 + 16.0 * r), e) for a, r, e in scatter(9, 5)]
    hearts, veils = soft_shafts([(x, y, -10.0) for x, y, _ in spots], [(x * 1.08, y * 1.08, 66.0 + 64.0 * e) for x, y, e in spots], 7.0)
    climb = [(0.0, (0.0, 0.0, -44.0)), (0.10, (0.0, 0.0, -44.0)), (0.34, (0.0, 0.0, 6.0)), (1.0, (0.0, 0.0, 38.0))]
    keys = [(0.0, 0.0), (0.10, 0.0), (0.20, 1.0), (0.55, 0.8), (1.0, 0.0)]
    model.layer("Shafts", hearts, GLOW, duration=1.0, strength=0.95, tint=GILT, soft=5.0, alpha=keys, move=climb, spin=(0.0, 0.0, 0.10))
    model.layer("Veils", veils, GLOW, duration=1.0, strength=0.55, tint=(1.0, 0.70, 0.28), soft=6.0, alpha=keys, move=climb, spin=(0.0, 0.0, 0.10))
    model.layer("Light", raised(make_glow_ball(120.0, 190.0, 0.0), 60.0), GLOW, duration=0.95, strength=0.55, tint=GILT, haze=True, soft=16.0, alpha=[(0.0, 0.0), (0.14, 1.0), (0.4, 0.6), (0.95, 0.0)])
    for part, (last, begin, level, seed) in enumerate(((0.62, 0.0, 1.0, 5), (0.86, 0.16, 0.6, 14))):
        add_gusts(model, f"Ring{part}", make_gusts(8, 88.0, 5.0, 24.0, seed, turns=(0.12, 0.20), rise=3.0, thin=0.9, play=0.06), tint=GILT, strength=1.7 * level, soft=5.0, line=1.1, duration=last,
                  alpha=[(0.0, 0.0), (begin + 0.001, 0.0), (begin + 0.03, 1.0), (last * 0.6, 0.6), (last, 0.0)], scale=[(0.0, 0.14), (begin + 0.001, 0.14), (begin + 0.20, 0.82), (last, 1.05)], spin=(0.0, 0.0, 0.08))
    model.layer("Star", raised(merged([make_star(13, 44.0, 3.6, 7), make_glow_ball(48.0, 48.0, 0.0)]), 82.0), GLOW, duration=0.52, strength=1.5, tint=paled(GILT, 0.35), soft=5.0, alpha=[(0.0, 0.0), (0.22, 0.0), (0.26, 1.0), (0.34, 0.5), (0.52, 0.0)],
                scale=[(0.0, 0.4), (0.22, 0.4), (0.30, 1.0), (0.52, 1.2)])
    for part, (last, seed) in enumerate(((1.1, 5), (end, 16))):
        model.layer(f"Motes{part}", make_spark_debris_cloud(22, 20.0, 58.0, 0.0, 70.0, 5.2, 2.2, WHITE, WHITE, seed), SPARKS, duration=last, strength=2.8, tint=GILT, alpha=[(0.0, 0.0), (0.12, 0.0), (0.24, 1.0), (last * 0.6, 0.8), (last, 0.0)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (0.12, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 72.0))], spin=(0.0, 0.0, 0.18))
    return build_show(model, "kGloryReadySec")


def crossed_sword(lean: float, length: float, width: float) -> Mesh:
    """A sword drawn flat, point up, leaning by lean radians about its middle."""
    s, c = math.sin(lean), math.cos(lean)
    at = lambda along, side=0.0: (s * along * length + c * side, c * along * length - s * side)
    return merged([make_flat_line([at(-0.34), at(0.0), at(0.30), at(0.62)], width, taper=0.25, fade_in=0.05, fade_out=0.05), make_flat_line([at(-0.34, -6.0), at(-0.34, 0.0), at(-0.34, 6.0)], width * 0.8, fade_in=0.3, fade_out=0.3),
                   make_flat_line([at(-0.56), at(-0.44), at(-0.34)], width * 0.7, fade_in=0.3, fade_out=0.0)])


def flat_arcs(count: int, radius: float, width: float, gap: float, start: float = 0.0) -> Mesh:
    return merged([make_arc(radius, start + (k + gap * 0.5) / count, (1.0 - gap) / count, width) for k in range(count)])


SIGN_TINTS = {"Parry": (1.0, 0.80, 0.42), "Cull": (1.0, 0.14, 0.09), "Sense": (0.56, 0.92, 0.66), "Grasp": (0.62, 0.24, 1.0), "Prey": (1.0, 0.48, 0.16)}


def build_sign(kind: str) -> bytes:
    """A sign over an enemy that faces the camera, about 44 tall, origin in its middle, one shape for each meaning.
    Parry: two crossed swords. Cull: a blade that hangs point down. Sense: an open eye. Grasp: claws that close. Prey: the marks of three claws."""
    model = EffectModel(f"Sign{kind}", loop=True)
    tint = SIGN_TINTS[kind]
    bright = paled(tint, 0.45)
    beat = {"Parry": 0.7, "Cull": 0.55, "Sense": 2.4, "Grasp": 1.3, "Prey": 1.6}[kind]
    if kind == "Parry":
        body = lambda w: merged([crossed_sword(0.72, 30.0, w), crossed_sword(-0.72, 30.0, w)])
        extra = flat_arcs(2, 19.0, 1.5, 0.42, 0.25)
    elif kind == "Cull":
        body = lambda w: merged([make_flat_line([(0.0, 12.0), (0.0, 2.0), (0.0, -10.0), (0.0, -23.0)], w * 1.5, taper=0.15, fade_in=0.05, fade_out=0.05), make_flat_line([(-9.0, 12.0), (0.0, 13.0), (9.0, 12.0)], w, fade_in=0.25, fade_out=0.25),
                                 make_flat_line([(0.0, 12.0), (0.0, 17.0), (0.0, 21.0)], w * 0.8, fade_in=0.0, fade_out=0.3)])
        extra = flat_arcs(3, 15.5, 1.6, 0.36, 0.08)
    elif kind == "Sense":
        lid = lambda up: [(x, up * 9.0 * (1.0 - (x / 18.0) ** 2)) for x in (18.0 * (k / 8.0 - 1.0) for k in range(17))]
        body = lambda w: merged([make_flat_line(lid(1.0), w, fade_in=0.15, fade_out=0.15), make_flat_line(lid(-1.0), w, fade_in=0.15, fade_out=0.15), make_flat_line([(0.0, 6.6), (0.0, 0.0), (0.0, -6.6)], w * 1.9, fade_in=0.45, fade_out=0.45)])
        extra = flat_arcs(1, 5.6, 1.2, 0.0)
    elif kind == "Grasp":
        claw = lambda a: [(math.cos(a + 0.9 * t * t) * (19.0 - 14.0 * t), math.sin(a + 0.9 * t * t) * (19.0 - 14.0 * t)) for t in (k / 6.0 for k in range(7))]
        body = lambda w: merged([make_flat_line(claw(k / 5.0 * math.tau + 0.3), w * 1.4, taper=0.15, fade_in=0.2, fade_out=0.05) for k in range(5)])
        extra = flat_arcs(5, 20.0, 1.3, 0.5, 0.05)
    else:
        body = lambda w: merged([make_flat_line([(x - 5.0, h), (x + 0.6, 1.0), (x + 4.0, -h)], w * 1.7, taper=0.35, fade_in=0.12, fade_out=0.12) for x, h in ((-8.0, 12.0), (0.5, 16.0), (9.0, 12.0))])
        extra = flat_arcs(2, 21.0, 1.3, 0.55, 0.12)
    faced = [model.layer("Glow", make_flat_line([(0.0, 28.0), (0.0, 0.0), (0.0, -28.0)], 56.0, fade_in=0.5, fade_out=0.5), GLOW, duration=beat * 2.0, strength=0.45, tint=tint, soft=6.0, alpha=pulse(beat * 2.0, 0.6, 1.0)),
             model.layer("Shade", body(6.4), GLOW, duration=beat, strength=0.05, tint=tuple(0.15 * c for c in tint), cover=True, lit=0.0, alpha=steady(beat, 0.55)),
             model.layer("Body", body(3.4), GLOW, duration=beat, strength=1.9, tint=tint, alpha=pulse(beat, 0.8, 1.0)),
             model.layer("Core", body(1.3), GLOW, duration=beat, strength=1.7, tint=bright, alpha=steady(beat)),
             model.layer("Edge", extra, GLOW, duration=9.0, strength=1.1, tint=tint, alpha=steady(9.0, 0.8), spin=None if kind in ("Parry", "Sense", "Prey") else (0.0, 0.0, 1.0))]
    model.face_camera("Face", faced)
    for part in range(2):
        length = 0.9 + 0.33 * part
        motes = make_spark_debris_cloud(7, 2.0, 13.0, -8.0, 7.0, 3.4, 1.6, WHITE, WHITE, 12 + part * 5)
        model.layer(f"Fall{part}", motes, SPARKS, duration=length, strength=2.5, tint=tint, alpha=[(0.0, 0.0), (length * 0.25, 0.85), (length * 0.7, 0.65), (length, 0.0)], move=[(0.0, (0.0, 0.0, 2.0)), (length, (0.0, 0.0, 18.0 if kind in ("Sense", "Grasp") else -26.0))])
    return model.build()


def build_shadow_slash() -> bytes:
    """A dagger skill struck from ambush: a wide crescent of darkness with an emerald edge, smoke that is torn along with it and black splinters. Origin at the player's waist, +Y ahead, radius 100."""
    model = EffectModel("ShadowSlash", loop=False)
    end = SHOW_SEC["kShadowSlashSec"]
    model.layer("Dark", make_crescent(100.0, 64.0, 0.25, 0.56, tall=22.0), GLOW, duration=0.46, strength=0.05, tint=(0.02, 0.05, 0.035), cover=True, lit=0.0, soft=5.0, spin=(0.0, 0.0, 0.07), alpha=[(0.0, 0.5), (0.03, 0.95), (0.18, 0.75), (0.46, 0.0)])
    model.layer("Edge", make_crescent(101.0, 12.0, 0.25, 0.54, tall=5.0), GLOW, duration=0.24, strength=2.7, tint=NIGHT_LIGHT, spin=(0.0, 0.0, 0.05), alpha=[(0.0, 0.5), (0.02, 1.0), (0.10, 0.8), (0.24, 0.0)])
    model.layer("Glow", make_crescent(103.0, 36.0, 0.25, 0.56, tall=30.0), GLOW, duration=0.40, strength=0.42, tint=NIGHT, soft=5.0, spin=(0.0, 0.0, 0.06), alpha=[(0.0, 0.4), (0.03, 1.0), (0.16, 0.5), (0.40, 0.0)])
    model.layer("Wake", make_crescent(97.0, 62.0, 0.24, 0.60, tall=16.0, grain=(0.05, 0.55, 0.0, 1.1)), SWIRL, duration=0.58, strength=1.9, tint=(0.32, 0.86, 0.54), soft=6.0, spin=(0.0, 0.0, 0.10), alpha=[(0.0, 0.0), (0.05, 0.9), (0.25, 0.5), (0.58, 0.0)], scale=[(0.0, 0.98), (0.58, 1.08)])
    arc = [(math.cos(a) * 88.0, math.sin(a) * 88.0) for a in ((0.02 + 0.46 * k / 8.0) * math.tau for k in range(9))]
    model.layer("Smoke", merged([shifted(make_puffs(2, 8.0, 48.0, 4 + i, squash=0.8), (x, y, 0.0)) for i, (x, y) in enumerate(arc)]), SMOKE, duration=end, strength=1.7, tint=(0.09, 0.14, 0.115), cover=True, lit=0.4, haze=True, soft=9.0,
                spin=(0.0, 0.0, 0.10), alpha=[(0.0, 0.0), (0.05, 0.8), (0.30, 0.5), (end, 0.0)], scale=[(0.0, 0.92), (end, 1.14)])
    chips = merged([make_splinter((x * 0.98, y * 0.98, 9.0 * math.sin(3.1 * i)), normalize3((-y, x, 14.0 * math.cos(2.0 * i))), (0.0, 0.0, 1.0), 15.0 + 7.0 * (i % 3), 2.2, 1.2, 0.3, bright=(98, 150, 118), dark=(12, 26, 19)) for i, (x, y) in enumerate(arc[1:-1])])
    model.layer("Chips", chips, GLOW, duration=0.55, strength=1.1, cover=True, solid=True, lit=0.3, spin=(0.0, 0.0, 0.16), alpha=[(0.0, 0.0), (0.02, 1.0), (0.4, 1.0), (0.55, 0.0)], scale=[(0.0, 0.9), (0.55, 1.22)])
    return build_show(model, "kShadowSlashSec")


def build_echo_slash() -> bytes:
    """A blow of the ancestors that repeats yours: three gold crescents, each fainter than the last, that spread and dissolve into mist. Origin at the player's waist, +Y ahead, radius 100."""
    model = EffectModel("EchoSlash", loop=False)
    end, pale = SHOW_SEC["kEchoSlashSec"], (1.0, 0.70, 0.44)
    for part, (begin, tilt, level) in enumerate(((0.0, 0.10, 1.0), (0.10, -0.14, 0.62), (0.21, 0.05, 0.36))):
        late = lambda *k, b=begin: [(0.0, 0.0), *([(b, 0.0)] if b else []), *((b + t, v) for t, v in k)]
        grow_on = [(0.0, 0.94 + 0.07 * part), (begin + 0.40, 1.04 + 0.11 * part)]
        model.layer(f"Edge{part}", rolled(make_crescent(98.0, 10.0, 0.25, 0.52, tall=5.0), tilt), GLOW, duration=begin + 0.40, strength=2.3 * level, tint=paled(pale, 0.5), spin=(0.0, 0.0, 0.05), alpha=late((0.03, 1.0), (0.14, 0.7), (0.40, 0.0)), scale=grow_on)
        model.layer(f"Veil{part}", rolled(make_crescent(97.0, 58.0, 0.25, 0.54, tall=26.0, grain=(0.05, 0.55, 0.3 * part, 0.9)), tilt), SWIRL, duration=begin + 0.40, strength=2.0 * level, tint=pale, soft=6.0, spin=(0.0, 0.0, 0.07), alpha=late((0.05, 1.0), (0.18, 0.6), (0.40, 0.0)), scale=grow_on)
    arc = [(math.cos(a) * 84.0, math.sin(a) * 84.0) for a in ((0.03 + 0.44 * k / 6.0) * math.tau for k in range(7))]
    model.layer("Mist", merged([shifted(make_puffs(2, 9.0, 52.0, 4 + i, squash=0.8), (x, y, 4.0)) for i, (x, y) in enumerate(arc)]), SMOKE, duration=end, strength=0.9, tint=(0.66, 0.53, 0.40), haze=True, soft=10.0, alpha=[(0.0, 0.0), (0.10, 0.55), (0.40, 0.36), (end, 0.0)],
                scale=[(0.0, 0.85), (end, 1.2)], spin=(0.0, 0.0, 0.06))
    model.layer("Motes", merged([make_glow_at((x, y, 16.0 * math.sin(2.3 * i)), 4.4) for i, (x, y) in enumerate((math.cos(a) * r, math.sin(a) * r) for a, r in ((0.02 * math.tau + 0.46 * math.tau * ((k * 0.618) % 1.0), 70.0 + 34.0 * ((k * 0.37) % 1.0)) for k in range(24)))]), GLOW,
                duration=end, strength=2.2, tint=paled(pale, 0.3), alpha=[(0.0, 0.0), (0.08, 1.0), (0.5, 0.7), (end, 0.0)], scale=[(0.0, 0.9), (end, 1.16)], spin=(0.0, 0.0, 0.08), move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 16.0))])
    return build_show(model, "kEchoSlashSec")


def build_arc_surge(seed: int) -> bytes:
    """Arc after it has eaten a lightning infusion, from the origin to (0, 200, 0): two thick strokes twined round each other, hot knots where they meet and arcs that jump off sideways."""
    model = EffectModel("ArcSurge", loop=False)
    start, end = (0.0, 0.0, 0.0), (0.0, ARC_LENGTH, 0.0)
    for part, (sway, width, keys) in enumerate(((0.050, 17.0, ((0.0, 1.0), (0.05, 1.0), (0.085, 0.35), (0.13, 0.0))), (0.090, 13.0, ((0.0, 0.8), (0.04, 1.0), (0.10, 0.6), (0.15, 0.0))),
                                                (0.065, 16.0, ((0.0, 0.0), (0.09, 0.0), (0.105, 0.75), (0.16, 0.5), (0.21, 0.0))), (0.100, 12.0, ((0.0, 0.0), (0.12, 0.0), (0.13, 0.7), (0.19, 0.4), (0.24, 0.0))),
                                                (0.075, 11.0, ((0.0, 0.0), (0.21, 0.0), (0.22, 0.6), (0.28, 0.2), (0.31, 0.4), (0.38, 0.0))))):
        add_bolt(model, f"Stroke{part}", make_bolt_path(start, end, sway, seed * 13 + part, levels=5), width, duration=keys[-1][0], alpha=keys, level=1.1)
    trunk = make_bolt_path(start, end, 0.050, seed * 13, levels=5)
    model.layer("Knots", merged([make_glow_at(trunk[k], 44.0 - 6.0 * (i % 2)) for i, k in enumerate(range(3, len(trunk) - 2, 6))]), GLOW, duration=0.26, strength=1.3, tint=(0.72, 0.74, 1.0), soft=5.0, alpha=[(0.0, 1.0), (0.08, 0.5), (0.12, 0.8), (0.26, 0.0)])
    rng = random.Random(seed)
    for part, (first, last) in enumerate(((0.0, 0.14), (0.12, 0.30))):
        forks = []
        for i in range(7):
            at = trunk[2 + i * 4]
            a, size = rng.uniform(0.0, math.tau), rng.uniform(34.0, 68.0)
            forks.append(make_bolt_ribbon(make_bolt_path(at, (at[0] + math.cos(a) * size, at[1] + size * 0.5, at[2] + math.sin(a) * size), 0.18, seed * 41 + i + 9 * part, levels=4), 7.0, taper=0.3, fade_out=0.6))
        keys = [(0.0, 1.0 if not first else 0.0), *([(first, 0.0), (first + 0.015, 1.0)] if first else []), ((first + last) * 0.5, 0.6), (last, 0.0)]
        model.layer(f"Forks{part}", merged(forks), GLOW, duration=last, strength=2.0, tint=VIOLET_CORE, alpha=keys)
    sparks = make_orbiting_sparks(count=34, r_min=4.0, r_max=30.0, y_span=(0.0, 200.0), size=4.2, color=WHITE, seed=seed)
    model.layer("Sparks", sparks, SPARKS, duration=0.42, strength=2.9, tint=(0.72, 0.72, 1.0), alpha=[(0.0, 0.0), (0.05, 1.0), (0.22, 0.8), (0.42, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (0.2, (0.0, 0.0, 2.0)), (0.42, (0.0, 0.0, -14.0))])
    return model.build()


def build_remnant_mana() -> bytes:
    """A mana remnant: one heavy drop of blue water that hangs over the floor and turns, with a low light. Smaller than an infusion, and without its tall beam."""
    model = EffectModel("RemnantMana", loop=True)
    core = (0.0, 0.0, 32.0)
    drop = [((x * (1.0 if z < 0.0 else (1.0 - z / 24.0) ** 0.8), y * (1.0 if z < 0.0 else (1.0 - z / 24.0) ** 0.8), z * (0.9 if z < 0.0 else 1.75)), uv, c) for (x, y, z), uv, c in make_uv_sphere(12.0, 12, 16, WHITE, (2.0, 1.0), 0.6)[0]]
    tris = make_uv_sphere(12.0, 12, 16, WHITE, (2.0, 1.0), 0.6)[1]
    bob = [(0.0, (0.0, 0.0, 30.0)), (0.9, (0.0, 0.0, 35.0)), (1.8, (0.0, 0.0, 30.0))]
    model.layer("Body", (drop, tris), GLOW, duration=1.8, strength=0.5, tint=(0.05, 0.12, 0.62), cover=True, solid=True, lit=0.2, alpha=steady(1.8), move=bob)
    model.layer("Water", (drop, tris), SWIRL, duration=1.8, strength=1.9, tint=(0.26, 0.52, 1.0), alpha=steady(1.8), scroll=(SHADER_VAR_V_OFFSET, 1.0), move=bob)
    model.layer("Skin", (drop, tris), GLOW, duration=1.8, strength=1.8, tint=(0.56, 0.78, 1.0), rim=True, alpha=steady(1.8), move=bob, scale=[(0.0, 1.05), (1.8, 1.05)])
    model.layer("Glint", merged([make_glow_at((4.0, 5.0, 6.0), 7.0)]), GLOW, duration=1.8, strength=1.7, tint=(0.86, 0.94, 1.0), alpha=steady(1.8, 0.9), move=bob)
    model.layer("Heart", make_glow_cards(62.0, 66.0, 0.0), GLOW, duration=1.8, strength=0.75, tint=MANA, soft=10.0, alpha=pulse(1.8, 0.65, 1.0), at=core)
    model.layer("Pool", make_impact_disc(38.0, 2.0), GLOW, duration=1.8, strength=0.8, tint=(0.16, 0.34, 1.0), alpha=pulse(1.8, 0.6, 1.0))
    for part, begin in enumerate((0.0, 0.9)):
        keys = [(0.0, 0.0), (0.12, 0.9), (0.9, 0.0), (1.8, 0.0)] if not part else [(0.0, 0.0), (0.9, 0.0), (1.02, 0.9), (1.8, 0.0)]
        grow_on = [(0.0, 0.25), (0.9, 1.0), (1.8, 1.0)] if not part else [(0.0, 0.25), (0.9, 0.25), (1.8, 1.0)]
        model.layer(f"Ripple{part}", make_ring(30.0, 35.0, 2.4, 0.4, segments=36), GLOW, duration=1.8, strength=1.1, tint=(0.36, 0.60, 1.0), alpha=keys, scale=grow_on)
    add_rising_motes(model, tint=(0.44, 0.68, 1.0), count=7, radius=20.0, height=58.0, size=3.0, duration=1.6, seed=5)
    return model.build()


def build_remnant_night() -> bytes:
    """What a Nightblade leaves for the player to take up: an emerald crescent that faces the camera inside a curl of darkness. Origin on the floor."""
    model = EffectModel("RemnantNight", loop=True)
    outer = [(math.cos(a) * 15.0, math.sin(a) * 15.0) for a in (math.radians(62.0 + 236.0 * k / 20.0) for k in range(21))]
    moon = lambda w: make_flat_line(outer, w, fade_in=0.35, fade_out=0.35)
    faced = [model.layer("Shade", moon(15.0), GLOW, duration=2.4, strength=0.04, tint=(0.02, 0.05, 0.035), cover=True, lit=0.0, alpha=steady(2.4, 0.75)),
             model.layer("Moon", moon(9.0), GLOW, duration=2.4, strength=1.7, tint=NIGHT, alpha=pulse(2.4, 0.8, 1.0)), model.layer("Edge", moon(3.0), GLOW, duration=2.4, strength=1.9, tint=NIGHT_LIGHT, alpha=steady(2.4)),
             model.layer("Glow", make_flat_line([(0.0, 40.0), (0.0, 0.0), (0.0, -40.0)], 80.0, fade_in=0.5, fade_out=0.5), GLOW, duration=2.4, strength=0.42, tint=NIGHT, soft=8.0, alpha=pulse(2.4, 0.6, 1.0))]
    model.face_camera("Face", faced, (0.0, 0.0, 42.0))
    for part, (turn, high, spread, seed) in enumerate(((2.6, 12.0, 24.0, 4), (3.3, 34.0, 15.0, 9))):
        model.layer(f"Smoke{part}", lifted(make_puffs(7, spread, 36.0, seed, squash=0.7, tip=0.3), high), SMOKE, duration=turn, strength=1.6, tint=(0.09, 0.14, 0.115), cover=True, lit=0.4, haze=True, soft=8.0,
                    alpha=[(0.0, 0.0), (turn * 0.3, 0.7), (turn * 0.65, 0.6), (turn, 0.0)], spin=(0.0, 0.0, 0.4), move=[(0.0, (0.0, 0.0, -4.0)), (turn, (0.0, 0.0, 12.0))])
    add_gusts(model, "Curl", make_gusts(3, 27.0, 8.0, 13.0, 6, turns=(0.30, 0.48), rise=5.0, thin=0.6, play=0.2), tint=NIGHT, strength=1.1, soft=4.0, line=0.7, duration=1.9, alpha=steady(1.9), spin=(0.0, 0.0, 1.0))
    add_rising_motes(model, tint=(0.50, 1.0, 0.68), count=8, radius=24.0, height=80.0, size=3.0, duration=1.7, seed=8)
    return model.build()


def make_scrap(count: int, radius: float, low: float, high: float, seed: int, *, dark: tuple[int, int, int], bright: tuple[int, int, int], size: float = 1.0) -> Mesh:
    """Bent pieces of old armour round the axis: shallow shells with bitten corners, a beaten face, a pale worn rim and three rivets each."""
    rng = random.Random(seed)
    verts, tris = [], []
    for i, (a0, (_, _, z0)) in enumerate(place_shards(count, radius, radius, low, high, seed)):
        half, tall, lean = size * rng.uniform(0.17, 0.30), size * rng.uniform(7.0, 11.0), rng.uniform(-0.5, 0.5)
        r0, bulge = radius + rng.uniform(-3.0, 4.0), size * rng.uniform(2.0, 4.0)
        cut = [rng.uniform(0.55, 1.0) for _ in range(4)]

        def at(u: float, v: float, out: float) -> tuple[float, float, float]:
            corner = cut[(u > 0.0) + 2 * (v > 0.0)]
            k = 1.0 - (1.0 - corner) * abs(u) * abs(v)
            x, y = u * half * k, v * tall * k
            a, z = a0 + x * math.cos(lean) - y / radius * math.sin(lean), z0 + y * math.cos(lean) + x * radius * math.sin(lean)
            r = r0 + bulge * (1.0 - u * u) * (1.0 - 0.5 * v * v) + out
            return math.cos(a) * r, math.sin(a) * r, z

        n = 5
        for out, back in ((0.9, False), (-0.9, True)):
            first = len(verts)
            for j in range(n):
                for k in range(n):
                    u, v = k / (n - 1) * 2.0 - 1.0, j / (n - 1) * 2.0 - 1.0
                    rim = max(abs(u), abs(v)) > 0.99
                    lit = 0.95 if rim and not back else 0.12 if back else 0.30 + 0.16 * v + 0.12 * ((j * 7 + k * 5 + i) % 3)
                    verts.append((at(u, v, out), FLAT, (*(round(lo + (hi - lo) * min(1.0, lit)) for lo, hi in zip(dark, bright)), 255)))
            for j in range(n - 1):
                for k in range(n - 1):
                    p = first + j * n + k
                    tris += [(p, p + 1, p + n + 1), (p, p + n + 1, p + n)]
        for u, v in ((-0.6, 0.55), (0.6, 0.55), (0.0, -0.6)):
            knob = shifted(make_uv_sphere(1.15, 5, 6, WHITE, (1.0, 1.0), 0.0), at(u, v, 1.2))
            first = len(verts)
            verts += [(p, FLAT, (*(round(lo + (hi - lo) * 0.8) for lo, hi in zip(dark, bright)), 255)) for p, _, _ in knob[0]]
            tris += [tuple(q + first for q in t) for t in knob[1]]
    return verts, tris


def build_scrap_plates() -> bytes:
    """Scavenged Plating: rusted scraps of armour, each smaller than a hand, that circle the ribs, with a dull glint and flakes of rust. The runtime turns up to three of these against each other. Origin at the feet."""
    model = EffectModel("ScrapPlates", loop=True)
    for part, (seed, low, high, r, turn) in enumerate(((6, 38.0, 72.0, 36.0, 6.4), (15, 64.0, 106.0, 41.0, -8.2))):
        spin, length = (0.0, 0.0, 1.0 if turn > 0.0 else -1.0), abs(turn)
        model.body(f"Plates{part}", make_scrap(6, r, low, high, seed, dark=(58, 54, 54), bright=(118, 112, 110), size=0.55), WORN_STEEL, duration=length, alpha=steady(length), spin=spin)
        shine = make_scrap(6, r, low, high, seed, dark=(0, 0, 0), bright=(255, 255, 255), size=0.55)
        model.layer(f"Glint{part}", ([((x * 1.01, y * 1.01, z), uv, c) for (x, y, z), uv, c in shine[0]], shine[1]), GLOW, duration=length, strength=0.26, tint=(1.0, 0.78, 0.56), spin=spin, alpha=[(0.0, 0.1), (length * 0.2, 0.55), (length * 0.34, 0.08), (length * 0.6, 0.4), (length, 0.1)])
    model.layer("Rust", make_flecks(9, 34.0, 52.0, 0.0, 44.0, 2.4, 5), SPARKS, duration=1.8, strength=1.3, tint=(0.92, 0.52, 0.26), alpha=[(0.0, 0.0), (0.4, 0.8), (1.2, 0.6), (1.8, 0.0)], spin=(0.0, 0.0, 0.2), move=[(0.0, (0.0, 0.0, 44.0)), (1.8, (0.0, 0.0, 14.0))])
    return model.build()


def build_rage_aura() -> bytes:
    """Rage at its height: red heat that beats round the body, licks of it at the shoulders and sparks. It stays below the eyes. Origin at the feet."""
    model = EffectModel("RageAura", loop=True)
    red = (1.0, 0.17, 0.08)
    beat = 0.8
    model.layer("Heat", raised(make_glow_ball(110.0, 130.0, 0.0), 48.0), GLOW, duration=beat, strength=0.42, tint=red, haze=True, soft=14.0, alpha=[(0.0, 0.55), (0.10, 1.0), (0.22, 0.7), (0.32, 0.95), (beat, 0.55)])
    tongues = merged([make_flame_tongue(math.cos(a) * r, math.sin(a) * r, 2.0 + 20.0 * e, 17.0 + 6.0 * e, 34.0 + 26.0 * e, a, e, 0.12) for i in range(9) for a, r, e in ((i / 9.0 * math.tau, 27.0 + 6.0 * ((i * 0.37) % 1.0), (i * 0.618) % 1.0),)])
    model.layer("Licks", tongues, FLAME, duration=0.9, strength=0.75, ramp=FLAME_RAMP, row=0.24, soft=5.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), alpha=steady(0.9, 0.85))
    add_gusts(model, "Wind", make_gusts(3, 40.0, 26.0, 18.0, 6, turns=(0.24, 0.40), rise=12.0, thin=0.6, play=0.25), tint=red, strength=1.0, soft=6.0, line=0.5, duration=1.1, alpha=steady(1.1), spin=(0.0, 0.0, 1.0))
    add_rising_motes(model, tint=(1.0, 0.36, 0.16), count=12, radius=38.0, height=92.0, size=3.0, duration=0.9, seed=7)
    model.layer("Floor", make_impact_disc(52.0, 1.6), GLOW, duration=beat, strength=0.3, tint=red, alpha=[(0.0, 0.5), (0.10, 1.0), (0.22, 0.65), (0.32, 0.9), (beat, 0.5)])
    return model.build()


def build_avatar_flame() -> bytes:
    """The player as the avatar of an ancestor: a mantle of pale gold fire that streams up off the back and shoulders. Origin at the feet, eyes left free."""
    model = EffectModel("AvatarFlame", loop=True)
    gold = (1.0, 0.70, 0.30)
    for part, (count, radius, low, tall, wide, length, level, seed) in enumerate(((10, 25.0, 0.0, 62.0, 24.0, 1.0, 1.0, 5), (8, 21.0, 38.0, 58.0, 21.0, 0.8, 0.9, 12))):
        tongues = merged([make_flame_tongue(math.cos(a) * radius, math.sin(a) * radius, low + 10.0 * e, wide * (0.8 + 0.4 * e), tall * (0.7 + 0.5 * e), a, e + 0.1 * seed, 0.10) for i in range(count) for a, e in (((i + 0.2 * math.sin(3.0 * i)) / count * math.tau, (i * 0.618 + 0.13 * seed) % 1.0),)])
        model.layer(f"Fire{part}", tongues, FLAME, duration=length, strength=1.05 * level, tint=gold, soft=5.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), alpha=steady(length, 0.9))
    model.layer("Light", raised(make_glow_ball(130.0, 180.0, 0.0), 58.0), GLOW, duration=0.7, strength=0.40, tint=(1.0, 0.60, 0.22), haze=True, soft=14.0, alpha=pulse(0.7, 0.8, 1.0))
    add_gusts(model, "Mantle", make_gusts(3, 34.0, 62.0, 24.0, 9, turns=(0.30, 0.46), rise=10.0, thin=0.5, play=0.2, flare=8.0), tint=gold, strength=1.1, soft=6.0, line=0.5, duration=1.6, alpha=steady(1.6), spin=(0.0, 0.0, -1.0))
    add_rising_motes(model, tint=(1.0, 0.76, 0.40), count=15, radius=36.0, height=118.0, size=3.4, duration=1.0, seed=5)
    model.layer("Ring", torn_ring(make_ring(41.0, 44.0, 2.0, 0.4), 5), GLOW, duration=1.4, strength=0.4, tint=gold, alpha=pulse(1.4, 0.55, 1.0))
    return model.build()


def build_avatar_rise() -> bytes:
    """Ancestral Cry takes hold: a column of pale gold fire shoots up through the body, the shape of its light stands for a moment and the ground rings with it. Origin at the feet, radius 100."""
    model = EffectModel("AvatarRise", loop=False)
    end, gold = SHOW_SEC["kAvatarRiseSec"], (1.0, 0.74, 0.36)
    tongues = merged([make_flame_tongue(math.cos(a) * r, math.sin(a) * r, -4.0, 40.0 + 14.0 * e, 130.0 + 90.0 * e, a, e, 0.05) for i in range(12) for a, r, e in ((i / 12.0 * math.tau, 16.0 + 16.0 * ((i * 0.37) % 1.0), (i * 0.618) % 1.0),)])
    model.layer("Column", tongues, FLAME, duration=0.95, strength=1.25, tint=gold, soft=8.0, scroll=(SHADER_VAR_V_OFFSET, 1.4), alpha=[(0.0, 0.0), (0.05, 1.0), (0.18, 0.45), (0.45, 0.35), (0.95, 0.0)], scale=[(0.0, 0.35), (0.12, 1.0), (0.95, 1.12)])  # flares, then thins so that the shout is seen
    spots = scatter(8, 4)
    hearts, veils = soft_shafts([(math.cos(a) * (18.0 + 20.0 * r), math.sin(a) * (18.0 + 20.0 * r), -6.0) for a, r, _ in spots], [(math.cos(a) * (22.0 + 26.0 * r), math.sin(a) * (22.0 + 26.0 * r), 150.0 + 120.0 * e) for a, r, e in spots], 9.0)
    up = dict(duration=0.70, soft=6.0, alpha=[(0.0, 0.0), (0.04, 1.0), (0.30, 0.7), (0.70, 0.0)], move=[(0.0, (0.0, 0.0, -80.0)), (0.12, (0.0, 0.0, 0.0)), (0.70, (0.0, 0.0, 34.0))])
    model.layer("Shafts", hearts, GLOW, strength=0.9, tint=paled(gold, 0.2), **up)
    model.layer("Veils", veils, GLOW, strength=0.6, tint=gold, **up)
    model.layer("Light", raised(make_glow_ball(230.0, 330.0, 0.0), 100.0), GLOW, duration=0.9, strength=0.65, tint=(1.0, 0.62, 0.24), haze=True, soft=18.0, alpha=[(0.0, 0.0), (0.06, 1.0), (0.3, 0.6), (0.9, 0.0)])
    add_gusts(model, "Wave", make_gusts(12, 98.0, 6.0, 32.0, 6, turns=(0.10, 0.17), rise=5.0, thin=1.0, play=0.05), tint=gold, strength=1.9, soft=6.0, line=1.2, duration=0.60, alpha=[(0.0, 0.0), (0.02, 1.0), (0.3, 0.7), (0.60, 0.0)], scale=[(0.0, 0.10), (0.10, 0.62), (0.24, 0.92), (0.60, 1.08)])
    model.layer("Breaks", make_ground_cracks(9, 8.0, 96.0, 4.2, 5), GLOW, duration=end, strength=2.1, tint=(1.0, 0.62, 0.24), alpha=[(0.0, 0.0), (0.05, 1.0), (0.5, 0.8), (end, 0.0)])
    model.layer("Dust", lifted(make_puffs(16, 84.0, 60.0, 5, squash=0.45, tip=0.3, flat=4), 12.0), SMOKE, duration=end, strength=1.4, tint=(0.52, 0.45, 0.37), soft=12.0, cover=True, lit=0.9, haze=True, alpha=[(0.0, 0.0), (0.08, 0.7), (0.4, 0.45), (end, 0.0)], scale=[(0.0, 0.25), (0.18, 0.85), (end, 1.14)])
    for part, (last, seed) in enumerate(((1.0, 5), (end, 16))):
        model.layer(f"Embers{part}", make_spark_debris_cloud(34, 12.0, 84.0, 0.0, 90.0, 7.0, 2.6, WHITE, WHITE, seed), SPARKS, duration=last, strength=2.8, tint=gold, alpha=[(0.0, 0.0), (0.06, 1.0), (last * 0.6, 0.85), (last, 0.0)], scale=[(0.0, 0.3), (0.2, 0.9), (last, 1.1)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, 0.0, 96.0))], spin=(0.0, 0.0, 0.15))
    return build_show(model, "kAvatarRiseSec")


def build_ember_coat() -> bytes:
    """Smouldering: embers and short flames that cling to a body or a weapon hand. Radius 26, 70 tall, origin at its foot."""
    model = EffectModel("EmberCoat", loop=True)
    tongues = merged([make_flame_tongue(math.cos(a) * r, math.sin(a) * r, 4.0 + 34.0 * e, 13.0 + 5.0 * e, 24.0 + 12.0 * e, a, e, 0.1) for i in range(8) for a, r, e in ((i * 2.4, 13.0 + 9.0 * ((i * 0.37) % 1.0), (i * 0.618) % 1.0),)])
    model.layer("Flames", tongues, FLAME, duration=0.8, strength=0.95, ramp=FLAME_RAMP, row=0.36, soft=4.0, scroll=(SHADER_VAR_V_OFFSET, 1.0), alpha=steady(0.8, 0.95))
    model.layer("Glow", raised(make_glow_ball(78.0, 100.0, 0.0), 36.0), GLOW, duration=0.62, strength=0.30, tint=(1.0, 0.52, 0.22), haze=True, soft=10.0, alpha=pulse(0.62, 0.65, 1.0))
    add_rising_motes(model, tint=(1.0, 0.56, 0.20), count=13, radius=26.0, height=88.0, size=3.4, duration=0.95, seed=9)
    model.layer("Soot", lifted(make_puffs(6, 14.0, 34.0, 6, squash=0.9), 52.0), SMOKE, duration=1.5, strength=1.0, tint=(0.14, 0.11, 0.10), cover=True, lit=0.7, haze=True, soft=6.0, alpha=[(0.0, 0.0), (0.5, 0.42), (1.5, 0.0)], move=[(0.0, (0.0, 0.0, -6.0)), (1.5, (0.0, 0.0, 34.0))])
    return model.build()


def build_drenched() -> bytes:
    """A soaked body, radius 26 and 110 tall: runs of water slide down it, drops fall off and rings spread at its feet. Origin at the feet."""
    model = EffectModel("Drenched", loop=True)
    for part, (length, seed) in enumerate(((0.9, 5), (0.7, 12))):
        rng = random.Random(seed)
        runs = []
        for i in range(9):
            a, z, long = (i + rng.random()) / 9.0 * math.tau, rng.uniform(44.0, 96.0), rng.uniform(16.0, 30.0)
            x, y = math.cos(a) * 21.0, math.sin(a) * 21.0
            runs.append(make_spear((x, y, z), (x * 1.04, y * 1.04, z - long), 2.6, full=0.85))
        model.layer(f"Runs{part}", merged(runs), GLOW, duration=length, strength=0.62, tint=(0.44, 0.62, 0.95), soft=2.0, alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length * 0.75, 0.8), (length, 0.0)], move=[(0.0, (0.0, 0.0, 6.0)), (length, (0.0, 0.0, -36.0))])
        drops = merged([make_spear((math.cos(a) * r, math.sin(a) * r, z), (math.cos(a) * r, math.sin(a) * r, z - 9.0), 2.2, full=0.8) for a, r, z in ((rng.random() * math.tau, rng.uniform(18.0, 32.0), rng.uniform(30.0, 84.0)) for _ in range(10))])
        model.layer(f"Drops{part}", drops, GLOW, duration=length * 0.7, strength=0.75, tint=(0.52, 0.70, 1.0), soft=2.0, alpha=[(0.0, 0.0), (length * 0.12, 1.0), (length * 0.6, 0.9), (length * 0.7, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (length * 0.35, (0.0, 0.0, -16.0)), (length * 0.7, (0.0, 0.0, -62.0))])
        rings = merged([shifted(make_ring(5.0, 7.6, 0.0, 0.2, segments=14), (math.cos(a) * r, math.sin(a) * r, 1.6)) for a, r in ((rng.random() * math.tau, rng.uniform(10.0, 34.0)) for _ in range(5))])
        model.layer(f"Rings{part}", rings, GLOW, duration=length, strength=0.45, tint=(0.56, 0.70, 0.92), soft=1.0, alpha=[(0.0, 0.0), (length * 0.2, 1.0), (length, 0.0)])
    model.layer("Pool", solid_fill(make_drift(40.0, 1.0, 2.0, 6, uneven=0.1)), GLOW, duration=1.4, strength=0.10, tint=(0.10, 0.14, 0.20), cover=True, lit=0.5, soft=2.0, alpha=steady(1.4, 0.5))
    model.layer("Sheen", raised(make_glow_ball(70.0, 130.0, 0.0), 56.0), GLOW, duration=1.4, strength=0.22, tint=(0.40, 0.60, 1.0), haze=True, soft=10.0, alpha=pulse(1.4, 0.7, 1.0))
    return model.build()


def build_vine_over() -> bytes:
    """Overgrowth on a stretch of Entangle, 100 along +Y from the origin: thick thorned stems that arch out of the roots, with large open flowers that burn bright."""
    model = EffectModel("VineOver", loop=True)
    batch = Carved()
    heads = []
    for i, (x, y, reach, high, thick) in enumerate(((-14.0, 8.0, 34.0, 62.0, 3.6), (16.0, 30.0, -38.0, 74.0, 4.1), (-10.0, 56.0, 30.0, 54.0, 3.3), (13.0, 78.0, -30.0, 66.0, 3.7))):
        rows = [(x + reach * t, y + 9.0 * math.sin(3.0 * t + i), -6.0 + high * math.sin(math.pi * min(1.0, 0.72 * t + 0.02)), thick * (1.0 - 0.72 * t)) for t in (k / 12.0 for k in range(13))]
        batch.tube((78, 92, 40) if i % 2 else (92, 104, 46), *rows, sides=7)
        for k in range(1, 12, 1):
            px, py, pz, w = rows[k]
            a = 2.4 * k + i
            out = normalize3((math.cos(a) * 0.4, math.sin(a), 0.9 * math.cos(a)))
            batch.tube((150, 128, 74), (px, py, pz, w * 0.62), (*(p + o * (w + 5.0) for p, o in zip((px, py, pz), out)), w * 0.26), (*(p + o * (w + 11.0) for p, o in zip((px, py, pz), out)), 0.2), sides=5)
        heads.append(rows[-1][:3])
        heads.append(rows[6][:3])
    batch.hang(model, "Stems", 2.0, BARK_MATTER, alpha=steady(2.0))
    petals = []
    for i, at in enumerate(heads):
        size = 13.0 if i % 2 == 0 else 9.0
        for k in range(6):
            a = k / 6.0 * math.tau + i
            d = normalize3((math.cos(a), math.sin(a), 0.55))
            petals.append(make_splinter(tuple(p + c * size * 0.5 for p, c in zip(at, d)), d, (0.0, 0.0, 1.0), size, size * 0.26, 0.5, 0.2, bright=(255, 214, 120), dark=(190, 84, 30)))
    model.body("Petals", merged(petals), PETAL_MATTER, duration=2.0)
    model.layer("Pollen", merged([make_glow_at(at, 34.0 if i % 2 == 0 else 22.0) for i, at in enumerate(heads)]), GLOW, duration=1.2, strength=0.26, tint=(1.0, 0.82, 0.44), soft=4.0, alpha=pulse(1.2, 0.65, 1.0))
    motes = make_orbiting_sparks(count=18, r_min=8.0, r_max=44.0, y_span=(0.0, 100.0), size=3.2, color=WHITE, seed=9)
    model.layer("Motes", motes, SPARKS, duration=1.3, strength=1.4, tint=(1.0, 0.86, 0.50), alpha=[(0.0, 0.0), (0.3, 1.0), (0.8, 0.8), (1.3, 0.0)], move=[(0.0, (0.0, 0.0, 14.0)), (1.3, (0.0, 0.0, 58.0))])
    return model.build()


def build_wind_stage() -> bytes:
    """One stage of Wind Dancer: a single loop of wind round the body with a few leaves in it. The runtime stacks up to three at different heights. Origin in the middle of the loop, radius 46."""
    model = EffectModel("WindStage", loop=True)
    add_gusts(model, "Wind", make_gusts(3, 46.0, 0.0, 17.0, 5, turns=(0.24, 0.42), rise=6.0, thin=0.7, play=0.14, flare=4.0), tint=PALE_WIND, strength=1.35, soft=5.0, line=0.7, duration=0.95, alpha=steady(0.95), spin=(0.0, 0.0, 1.0))
    model.layer("Leaves", make_flakes(5, 38.0, 54.0, -7.0, 8.0, 3.8, 6, tones=(130, 220)), GLOW, duration=0.95, strength=1.0, tint=(0.72, 0.90, 0.58), cover=True, lit=0.8, alpha=steady(0.95), spin=(0.0, 0.0, 1.0))
    return model.build()


def build_ghost_stage() -> bytes:
    """One shroud of Ghost Dance: a small pale spirit that circles the body and drags its veil behind it. Origin in the middle of the circle, radius 48."""
    model = EffectModel("GhostStage", loop=True)
    soul, turn = (0.50, 0.95, 0.90), 2.6
    at = (48.0, 0.0, 0.0)
    model.layer("Heart", make_glow_at(at, 11.0), GLOW, duration=turn, strength=2.0, tint=paled(soul, 0.5), alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    model.layer("Glow", make_glow_at(at, 36.0), GLOW, duration=turn, strength=0.75, tint=soul, soft=5.0, alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    veil = merged([make_sweep(((48.0 - w, z), (48.0, z * 0.6), (48.0 + w, z)), 0.0, -0.24, head=0.02, power=1.3, steps=24, climb=c) for w, z, c in ((6.0, 0.0, -9.0), (4.0, 5.0, 6.0))] + [make_sweep(((48.0, -8.0), (48.0, 0.0), (48.0, 8.0)), 0.0, -0.20, head=0.02, power=1.3, steps=24, climb=-5.0)])
    model.layer("Veil", veil, GLOW, duration=turn, strength=1.1, tint=soul, soft=4.0, alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    model.layer("Motes", merged([make_glow_at((math.cos(a) * 48.0, math.sin(a) * 48.0, 6.0 * math.sin(9.0 * a)), 3.4) for a in (-0.35, -0.7, -1.0, -1.4, -1.8)]), GLOW, duration=turn, strength=1.8, tint=paled(soul, 0.2), alpha=steady(turn, 0.8), spin=(0.0, 0.0, 1.0))
    return model.build()


def build_living_bomb() -> bytes:
    """A Living Bomb inside a body: a seed of molten rock throbs behind the ribs while fire breaks out round the chest. It grows with what it has swallowed. Origin in the chest, radius 43."""
    model = EffectModel("LivingBomb", loop=True)
    hot, beat = (1.0, 0.44, 0.12), 0.9
    throb = [(0.0, 0.90), (0.10, 1.08), (0.22, 0.95), (0.32, 1.04), (beat, 0.90)]
    lumps, _ = make_clods(9, 0.0, 9.0, 8.0, (66, 44, 36), 7)
    model.body("Rock", shifted(lumps, (0.0, 0.0, 1.0)), STONE_MATTER, duration=beat, alpha=steady(beat), scale=throb)
    model.layer("Heart", make_glow_ball(44.0, 44.0, 0.0), GLOW, duration=beat, strength=2.0, tint=(1.0, 0.72, 0.34), alpha=[(0.0, 0.7), (0.10, 1.0), (0.22, 0.75), (0.32, 0.95), (beat, 0.7)], scale=throb)
    model.layer("Glow", make_glow_ball(130.0, 130.0, 0.0), GLOW, duration=beat, strength=0.65, tint=hot, haze=True, soft=12.0, alpha=[(0.0, 0.55), (0.10, 1.0), (0.22, 0.65), (0.32, 0.9), (beat, 0.55)])
    # The seed itself is hidden by the clothes, so the fire shows outside the body: a burning skin round the chest, torn flames that climb off it, and two hot rings.
    model.layer("Skin", make_uv_sphere(33.0, 12, 18, WHITE, (3.0, 2.0), 3.0), FIRE_TILE, duration=1.8, strength=1.25, ramp=FIRE_RAMP, row=0.40, rim=True, one_sided=True, soft=6.0, alpha=[(0.0, 0.55), (0.2, 1.0), (0.44, 0.6), (0.64, 0.9), (0.9, 0.55), (1.1, 1.0), (1.34, 0.6), (1.54, 0.9), (1.8, 0.55)],
                spin=(0.0, 0.0, 1.0), scroll=(SHADER_VAR_V_OFFSET, 1.0))
    for part, (radius, tilt, turn) in enumerate(((38.0, (0.5, 0.2, 0.0), 1.1), (43.0, (-0.7, 0.5, 0.0), 1.5))):
        ring = merged([make_arc(radius, k / 3.0, 0.24, 6.5) for k in range(3)] + [raised(make_arc(radius, k / 3.0, 0.24, 2.0), 0.3) for k in range(3)])
        inner = model.layer(f"Ring{part}", ring, GLOW, duration=turn, strength=1.6, tint=(1.0, 0.46, 0.14), alpha=steady(turn), spin=(0.0, 0.0, 1.0 - 2.0 * part))
        model.layer(f"Lean{part}", make_glow_at((0.0, 0.0, 0.0), 1.0), GLOW, duration=turn, strength=0.0, tint=hot, alpha=steady(turn, 0.0), sway=[(0.0, tilt), (turn, tilt)], carry=[inner])
    for part, (count, last, seed) in enumerate(((8, 0.62, 5), (7, 0.80, 16))):
        fire = merged([shifted(make_fireballs(1, 0.1, 22.0 + 12.0 * e, seed * 9 + i), (math.cos(a) * 25.0, math.sin(a) * 25.0, -14.0 + 20.0 * r)) for i, (a, r, e) in enumerate(scatter(count, seed))])
        model.layer(f"Fire{part}", fire, FIREBALL, duration=last, strength=1.3, tint=(1.0, 0.62, 0.28), soft=4.0, haze=True, alpha=[(0.0, 0.0), (last * 0.25, 1.0), (last * 0.6, 0.7), (last, 0.0)], scale=[(0.0, 0.85), (last, 1.12)], move=[(0.0, (0.0, 0.0, -6.0)), (last, (0.0, 0.0, 26.0))])
    model.layer("Sparks", make_spark_debris_cloud(26, 26.0, 54.0, -22.0, 30.0, 6.0, 2.3, WHITE, WHITE, 5), SPARKS, duration=0.7, strength=2.9, tint=(1.0, 0.62, 0.24), alpha=[(0.0, 0.0), (0.15, 1.0), (0.5, 0.8), (0.7, 0.0)], scale=[(0.0, 0.5), (0.7, 1.15)], move=[(0.0, (0.0, 0.0, 0.0)), (0.7, (0.0, 0.0, 22.0))])
    return model.build()


def make_flesh(bones: Sequence[tuple[Sequence[float], Sequence[float]]], holes: Sequence[tuple[Sequence[float], Sequence[float]]] = (), *, cell: float = 2.6, melt: float = 1.6) -> Mesh:
    """One smooth skin round a set of bones that melt into each other. A bone is two ends (x, y, z, radius); a hole is an ellipsoid (centre, radii) pressed into the result.

    The skin is cut out of a grid of distances (surface nets): one corner per cell it passes through, one square per grid edge that crosses it.
    """
    low = [min(e[k] - e[3] for bone in bones for e in bone) - 2.0 * cell for k in range(3)]
    size = [math.ceil((max(e[k] + e[3] for bone in bones for e in bone) + 2.0 * cell - low[k]) / cell) + 1 for k in range(3)]
    ready = []
    for a, b in bones:
        d = tuple(q - p for p, q in zip(a[:3], b[:3]))
        ready.append((a, d, max(1e-9, sum(c * c for c in d)), b[3] - a[3]))

    def distance(x: float, y: float, z: float) -> float:
        total = 0.0
        for (ax, ay, az, ar), (dx, dy, dz), square, wider in ready:
            px, py, pz = x - ax, y - ay, z - az
            t = min(1.0, max(0.0, (px * dx + py * dy + pz * dz) / square))
            total += math.exp(min(60.0, (ar + wider * t - math.sqrt((px - dx * t) ** 2 + (py - dy * t) ** 2 + (pz - dz * t) ** 2)) / melt))
        near_ = -melt * math.log(max(total, 1e-24))
        for (cx, cy, cz), (rx, ry, rz) in holes:
            near_ = max(near_, (1.0 - math.sqrt(((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 + ((z - cz) / rz) ** 2)) * min(rx, ry, rz))
        return near_

    nx, ny, nz = size
    field = [distance(low[0] + i * cell, low[1] + j * cell, low[2] + k * cell) for i in range(nx) for j in range(ny) for k in range(nz)]
    at = lambda i, j, k: (i * ny + j) * nz + k
    corners = [(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)]
    edges = [(p, q) for p in range(8) for q in range(p + 1, 8) if sum(a != b for a, b in zip(corners[p], corners[q])) == 1]
    spots, number = [], {}
    for i in range(nx - 1):
        for j in range(ny - 1):
            for k in range(nz - 1):
                value = [field[at(i + a, j + b, k + c)] for a, b, c in corners]
                if min(value) >= 0.0 or max(value) < 0.0:
                    continue
                crossed = []
                for p, q in edges:
                    if (value[p] < 0.0) != (value[q] < 0.0):
                        t = value[p] / (value[p] - value[q])
                        crossed.append(tuple(a + (b - a) * t for a, b in zip(corners[p], corners[q])))
                number[(i, j, k)] = len(spots)
                spots.append(tuple(low[n] + cell * (base + sum(c[n] for c in crossed) / len(crossed)) for n, base in enumerate((i, j, k))))
    tris = []
    for i in range(1, nx - 1):
        for j in range(1, ny - 1):
            for k in range(1, nz - 1):
                here = field[at(i, j, k)] < 0.0
                for there, ring in ((field[at(i + 1, j, k)] < 0.0, ((i, j - 1, k - 1), (i, j, k - 1), (i, j, k), (i, j - 1, k))),
                                    (field[at(i, j + 1, k)] < 0.0, ((i - 1, j, k - 1), (i - 1, j, k), (i, j, k), (i, j, k - 1))),
                                    (field[at(i, j, k + 1)] < 0.0, ((i - 1, j - 1, k), (i, j - 1, k), (i, j, k), (i - 1, j, k)))):
                    if here == there:
                        continue
                    a, b, c, d = (number[spot] for spot in ring)
                    tris += [(a, b, c), (a, c, d)] if here else [(a, c, b), (a, d, c)]
    return [(p, FLAT, WHITE) for p in spots], tris


def swollen(mesh: Mesh, by: float) -> Mesh:
    """The mesh with every corner moved outwards along its normal."""
    normals = [[0.0, 0.0, 0.0] for _ in mesh[0]]
    for t in mesh[1]:
        a, b, c = (mesh[0][i][0] for i in t)
        n = cross3(tuple(q - p for p, q in zip(a, b)), tuple(q - p for p, q in zip(a, c)))
        for i in t:
            for k in range(3):
                normals[i][k] += n[k]
    return [(tuple(c + by * d for c, d in zip(p, normalize3(tuple(n)))), uv, color) for (p, uv, color), n in zip(mesh[0], normals)], mesh[1]


MIRAGE_TINT = (0.46, 1.0, 0.70)
MIRAGE_LINE = (7.5, 103.0)  # Where the arrow lies: to the archer's front and at shoulder height.
MIRAGE_NOCK, MIRAGE_DRAWN = 35.0, -3.0  # The string along +Y, at rest and drawn to the cheek.


def add_flesh(model: EffectModel, label: str, mesh: Mesh, *, duration: float, alpha: Sequence[tuple[float, float]] = (), carry: Sequence[int] = (), **options) -> int:
    """The see-through skin of the mirage: a dark body that hides its own far side, a faint light on it and a bright edge."""
    keys = list(alpha) or steady(duration)
    share = lambda level: [(t, level * v) for t, v in keys]
    outer = swollen(mesh, 0.25)  # Just outside the body, whose depth would swallow a light on the same surface.
    lights = [model.layer(f"{label}Shape", outer, GLOW, duration=duration, strength=0.13, tint=(0.36, 1.0, 0.66), one_sided=True, alpha=share(0.9)),
              model.layer(f"{label}Rim", outer, GLOW, duration=duration, strength=0.85, tint=MIRAGE_TINT, rim=True, one_sided=True, alpha=share(1.0))]
    return model.layer(f"{label}Body", mesh, GLOW, duration=duration, strength=0.30, tint=(0.10, 0.42, 0.27), cover=True, solid=True, one_sided=True, lit=0.0, alpha=share(0.62), carry=[*lights, *carry], **options)


def build_mirage_archer() -> bytes:
    """The mirage that shoots for the player: a hooded, cloaked archer of pale green light standing side-on, the bow held out along +Y, its lower half dissolving in the wind.

    The arm that draws, the string and the arrow are in build_mirage_shot, which the runtime plays anew for every shot. Origin at the feet, 128 tall.
    """
    model = EffectModel("MirageArcher", loop=True)
    x, z = MIRAGE_LINE
    skin = make_flesh([((-1.0, 17.0, 3.0, 2.6), (0.0, 13.0, 34.0, 4.2)), ((0.0, 13.0, 34.0, 4.6), (-1.0, 4.0, 62.0, 7.4)), ((1.0, 23.0, 2.6, 2.0), (-1.0, 16.0, 3.4, 2.8)),
                       ((5.0, -19.0, 3.0, 2.6), (3.0, -13.0, 34.0, 4.2)), ((3.0, -13.0, 34.0, 4.6), (-1.0, -4.0, 62.0, 7.4)), ((11.0, -18.0, 2.6, 2.0), (4.0, -19.0, 3.4, 2.8)),
                       ((-1.0, 0.0, 62.0, 8.2), (0.0, 0.0, 76.0, 7.4)), ((0.0, 0.0, 78.0, 7.6), (0.0, 1.0, 94.0, 9.4)), ((0.0, 10.0, 99.5, 5.2), (0.0, -9.0, 99.5, 5.2)),
                       ((0.0, 10.0, 100.5, 4.6), (3.0, 31.0, 102.0, 3.4)), ((3.0, 31.0, 102.0, 3.5), (x, 53.0, z, 2.3)), ((x, 54.5, z - 1.6, 2.7), (x, 55.5, z + 1.8, 2.6)),
                       ((0.0, 1.0, 104.0, 4.6), (0.0, 2.0, 112.0, 4.8)), ((-0.5, 1.5, 117.0, 9.2), (-0.8, -1.5, 119.0, 9.6)), ((-1.0, -5.0, 121.0, 6.6), (-1.5, -13.0, 121.0, 1.8)),
                       ((-6.0, 6.0, 100.0, 4.0), (-14.0, 7.0, 58.0, 6.6)), ((-6.0, -7.0, 100.0, 4.4), (-16.0, -10.0, 58.0, 7.4)), ((-14.0, 7.0, 58.0, 6.6), (-22.0, 8.0, 18.0, 8.0)), ((-16.0, -10.0, 58.0, 7.4), (-26.0, -15.0, 18.0, 9.0)),
                       ((-9.0, -1.0, 98.0, 4.0), (-24.0, -4.0, 18.0, 8.0)), ((6.8, -7.0, 90.0, 1.7), (-6.0, 8.0, 74.0, 2.2))],
                      [((3.0, 10.5, 115.5), (6.0, 6.4, 7.4))])
    fade = lambda mesh: ([(p, uv, (*c[:3], round(c[3] * min(1.0, max(0.0, (p[2] - 6.0) / 54.0)) ** 1.3))) for p, uv, c in mesh[0]], mesh[1])
    add_flesh(model, "Skin", fade(skin), duration=1.6, alpha=pulse(1.6, 0.85, 1.0))
    model.layer("Face", make_uv_sphere(5.4, 8, 12, WHITE, (0.0, 0.0), 0.0), GLOW, duration=1.6, strength=0.02, tint=(0.02, 0.06, 0.05), cover=True, lit=0.0, alpha=steady(1.6, 0.55), at=(1.2, 5.0, 115.4))
    model.layer("Eyes", merged([make_glow_at((ex, 11.4, 116.6), 2.6) for ex in (-0.4, 4.4)]), GLOW, duration=1.6, strength=1.5, tint=paled(MIRAGE_TINT, 0.4), alpha=pulse(1.6, 0.7, 1.0))
    bow = [(x, 56.0 - 5.0 * abs(t) ** 1.4 - 20.0 * abs(t) ** 4 + 4.0 * abs(t) ** 9, z + 38.0 * t) for t in (k / 12.0 - 1.0 for k in range(25))]
    limbs = merged([make_beam(p, q, ((0.0, wide(k), (120, 235, 170)), (1.0, wide(k + 1), (120, 235, 170))), 6) for k, (p, q) in enumerate(zip(bow, bow[1:])) for wide in (lambda n: 1.7 - 1.15 * abs(n / 12.0 - 1.0),)])
    model.layer("Bow", limbs, GLOW, duration=1.6, strength=0.55, tint=(0.40, 1.0, 0.66), cover=True, solid=True, lit=0.0, alpha=steady(1.6, 0.95))
    model.layer("Gleam", make_bolt_ribbon(bow, 5.0), GLOW, duration=1.6, strength=0.9, tint=(0.56, 1.0, 0.74), alpha=pulse(1.6, 0.75, 1.0))
    for part, (radius, height, seed, turn) in enumerate(((30.0, 10.0, 5, 1.1), (25.0, 34.0, 12, 1.4))):
        add_gusts(model, f"Wind{part}", make_gusts(3, radius, height, 18.0, seed, turns=(0.28, 0.44), rise=9.0, thin=0.6, play=0.2), tint=(0.50, 1.0, 0.72), strength=1.0, soft=5.0, line=0.6, duration=turn, alpha=steady(turn), spin=(0.0, 0.0, 1.0))
    add_rising_motes(model, tint=(0.62, 1.0, 0.76), count=12, radius=30.0, height=112.0, size=3.0, duration=1.5, seed=6)
    return model.build()


def add_mirage_shot(model: EffectModel) -> None:
    """One shot of the mirage: the string snaps back, the hand fetches the next arrow and draws it to the cheek, where the last keys hold it."""
    end = SHOW_SEC["kMirageShotSec"]
    x, z = MIRAGE_LINE
    shoulder, upper, fore = (0.0, -10.0, 100.5), 20.0, 27.0
    nock, seize, pull = 0.42 * end, 0.52 * end, 0.94 * end
    ease = lambda t: t * t * (3.0 - 2.0 * t)

    def hand(t: float) -> float:
        if t < nock:
            return MIRAGE_DRAWN + (MIRAGE_NOCK - MIRAGE_DRAWN) * ease(max(0.0, t - 0.06 * end) / (nock - 0.06 * end))
        return MIRAGE_NOCK + (MIRAGE_DRAWN - MIRAGE_NOCK) * ease(min(1.0, max(0.0, t - seize) / (pull - seize)))

    times = [end * k / 24.0 for k in range(25)]
    arm, elbow = [], []
    for t in times:
        ax, ay = x - shoulder[0], hand(t) - shoulder[1]
        reach = math.hypot(ax, ay)
        first = math.atan2(ay, ax) - math.acos(max(-1.0, min(1.0, (upper * upper + reach * reach - fore * fore) / (2.0 * upper * reach))))
        bend = math.atan2(ay - upper * math.sin(first), ax - upper * math.cos(first)) - first
        arm.append((t, (0.0, 0.0, first)))
        elbow.append((t, (0.0, 0.0, bend % math.tau)))
    options = dict(duration=end, alpha=steady(end))
    # A sleeve hangs from the forearm. A bare one points at the viewer behind the bow and looks like a rod.
    lower = add_flesh(model, "Fore", make_flesh([((0.0, 0.0, 0.0, 3.6), (9.0, 0.0, 0.5, 3.0)), ((9.0, 0.0, 0.5, 2.2), (fore - 4.0, 0.0, 2.0, 1.7)), ((fore - 4.0, 0.0, 2.0, 2.4), (fore, -1.0, 2.5, 2.7)),
                                                     *(((k * 2.6, 0.0, -1.5, 2.6), (k * 2.2 - 1.0, 0.0, -17.0 + k * 2.2, 1.5)) for k in range(6))], cell=1.5, melt=2.2), at=(upper, 0.0, 0.0), sway=elbow, **options)
    add_flesh(model, "Upper", make_flesh([((0.0, 0.0, 0.0, 4.9), (upper, 0.0, 0.0, 3.5))], cell=1.7, melt=0.8), at=shoulder, sway=arm, carry=[lower], **options)
    # Each half of the string turns about its end of the bow and grows as it is drawn.
    drawn = lambda t: 0.0 if t < seize else MIRAGE_NOCK - hand(t)
    shiver = [(0.0, MIRAGE_NOCK - MIRAGE_DRAWN), (0.03, -5.0), (0.06, 3.5), (0.09, -2.2), (0.12, 1.2), (0.15, 0.0)]
    string = shiver + [(t, drawn(t)) for t in times if t > 0.16]
    for s in (-1.0, 1.0):
        model.layer(f"String{'Up' if s > 0 else 'Down'}", make_bolt_ribbon([(0.0, 0.0, 0.0), (0.0, 0.0, -38.0 * s)], 1.5), GLOW, duration=end, strength=1.3, tint=(0.70, 1.0, 0.82), at=(x, MIRAGE_NOCK, z + 38.0 * s),
                    alpha=steady(end), sway=[(t, (-s * math.atan2(p, 38.0), 0.0, 0.0)) for t, p in string], scale=[(t, math.hypot(p, 38.0) / 38.0) for t, p in string])
    path = [(0.0, (x, MIRAGE_NOCK, z)), *((t, (x, hand(t), z)) for t in times if t >= nock)]
    shown = [(0.0, 0.0), (nock - 0.05, 0.0), (nock + 0.08, 1.0), (end, 1.0)]
    model.layer("Arrow", merged([make_spear((0.0, -1.0, 0.0), (0.0, 64.0, 0.0), 2.6, full=0.88), make_spear((0.0, -2.0, 0.0), (0.0, 12.0, 0.0), 4.6, full=0.5)]), GLOW, duration=end, strength=2.0, tint=(0.80, 1.0, 0.86), alpha=shown, move=path)
    model.layer("Point", make_glow_at((0.0, 60.0, 0.0), 12.0), GLOW, duration=end, strength=1.6, tint=(0.80, 1.0, 0.86), alpha=[(0.0, 0.0), (seize, 0.0), (pull, 1.0), (end, 0.8)], move=path)
    model.layer("Release", merged([make_glow_at((x, 60.0, z), 26.0), make_spear((x, 30.0, z), (x, 118.0, z), 7.0, full=0.3)]), GLOW, duration=end, strength=1.4, tint=(0.70, 1.0, 0.80), alpha=[(0.0, 1.0), (0.05, 0.7), (0.14, 0.0), (end, 0.0)])


def build_mirage_shot() -> bytes:
    """The right arm of the mirage, the string and its arrow through one shot. It is laid over mirage_archer with the same origin."""
    model = EffectModel("MirageShot", loop=False)
    add_mirage_shot(model)
    return build_show(model, "kMirageShotSec")


def build_oil_pool() -> bytes:
    """Spilt oil, radius 100: a black patch with an uneven edge, a slow sheen of brown and violet on it and slick lumps where it is thick. Origin on the floor."""
    model = EffectModel("OilPool", loop=True)
    model.layer("Pool", solid_fill(make_drift(104.0, 1.0, 3.0, 5, spokes=80, uneven=0.04)), GLOW, duration=3.0, strength=0.03, tint=(0.05, 0.035, 0.02), cover=True, lit=0.3, soft=2.0, alpha=steady(3.0, 0.94))
    model.layer("Thick", raised(solid_fill(make_drift(84.0, 1.0, 2.0, 11, spokes=60, uneven=0.05)), 0.8), GLOW, duration=3.0, strength=0.02, tint=(0.02, 0.015, 0.01), cover=True, lit=0.2, soft=2.0, alpha=steady(3.0, 0.8))
    for part, (radius, tint, turn, seed) in enumerate(((94.0, (0.80, 0.56, 0.26), 9.0, 4), (78.0, (0.48, 0.34, 0.72), 12.0, 13), (60.0, (0.30, 0.52, 0.50), 10.0, 27))):
        model.layer(f"Sheen{part}", raised(make_drift(radius, 2.4 + 0.3 * part, 1.6, seed, uneven=0.6), 0.0), SWIRL, duration=turn, strength=0.62, tint=tint, soft=2.0, alpha=pulse(turn, 0.45, 0.8), spin=(0.0, 0.0, 1.0 - 2.0 * (part % 2)))
    blobs = []
    for i, (a, r, e) in enumerate(scatter(16, 7)):
        blobs.append(shifted(make_uv_sphere(4.0 + 5.0 * e, 6, 10, WHITE, (1.0, 1.0), 0.0), (math.cos(a) * 82.0 * r, math.sin(a) * 82.0 * r, -1.6 - 2.0 * e)))
    model.layer("Blobs", merged(blobs), GLOW, duration=3.0, strength=0.05, tint=(0.05, 0.035, 0.02), cover=True, solid=True, lit=0.4, alpha=steady(3.0))
    model.layer("Gloss", merged(blobs), GLOW, duration=3.0, strength=0.9, tint=(0.86, 0.66, 0.40), rim=True, alpha=steady(3.0, 0.8), scale=[(0.0, 1.004), (3.0, 1.004)])
    return model.build()


def build_oil_coat() -> bytes:
    """A body covered in oil, radius 26 and 110 tall: black runs slide down it and drip, with a brown gloss. Origin at the feet."""
    model = EffectModel("OilCoat", loop=True)
    for part, (length, seed) in enumerate(((1.8, 5), (1.4, 12))):
        rng = random.Random(seed)
        runs, glosses = [], []
        for i in range(9):
            a, z, long, w = (i + rng.random()) / 9.0 * math.tau, rng.uniform(46.0, 102.0), rng.uniform(24.0, 46.0), rng.uniform(3.4, 6.0)
            x, y = math.cos(a) * 20.0, math.sin(a) * 20.0
            runs.append(make_spear((x, y, z), (x * 1.08, y * 1.08, z - long), w * 1.6, full=0.88))
            glosses.append(make_spear((x * 1.05, y * 1.05, z - 3.0), (x * 1.12, y * 1.12, z - long * 0.94), w * 0.36, full=0.9))
        keys, fall = [(0.0, 0.0), (length * 0.2, 1.0), (length * 0.8, 1.0), (length, 0.0)], [(0.0, (0.0, 0.0, 6.0)), (length, (0.0, 0.0, -22.0))]
        model.layer(f"Runs{part}", merged(runs), GLOW, duration=length, strength=0.03, tint=(0.04, 0.028, 0.016), cover=True, lit=0.3, alpha=keys, move=fall)
        model.layer(f"Gloss{part}", merged(glosses), GLOW, duration=length, strength=0.38, tint=(0.80, 0.56, 0.30), alpha=[(t, 0.7 * v) for t, v in keys], move=fall)
        drops = merged([make_spear((math.cos(a) * r, math.sin(a) * r, z), (math.cos(a) * r, math.sin(a) * r, z - 11.0), 5.0, full=0.8) for a, r, z in ((rng.random() * math.tau, rng.uniform(16.0, 28.0), rng.uniform(20.0, 70.0)) for _ in range(7))])
        model.layer(f"Drops{part}", drops, GLOW, duration=length * 0.5, strength=0.03, tint=(0.04, 0.028, 0.016), cover=True, lit=0.3, alpha=[(0.0, 0.0), (length * 0.1, 1.0), (length * 0.45, 1.0), (length * 0.5, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (length * 0.25, (0.0, 0.0, -10.0)), (length * 0.5, (0.0, 0.0, -48.0))])
    model.layer("Pool", solid_fill(make_drift(36.0, 1.0, 2.0, 6, uneven=0.05)), GLOW, duration=2.0, strength=0.03, tint=(0.05, 0.035, 0.02), cover=True, lit=0.3, soft=2.0, alpha=steady(2.0, 0.9))
    return model.build()


def build_whisper_link() -> bytes:
    """The bond of a cursed whisper, 200 along +Y from the origin: threads of dark smoke with a violet gleam that writhe between two bodies, with a pulse that runs down them."""
    model = EffectModel("WhisperLink", loop=False)
    end = SHOW_SEC["kWhisperLinkSec"]
    threads = [[(7.0 * (1 + i % 2) * math.sin(math.pi * t) * math.cos(9.0 * t + 2.1 * i), 200.0 * t, 7.0 * (1 + i % 2) * math.sin(math.pi * t) * math.sin(7.0 * t + 1.7 * i) - 10.0 * math.sin(math.pi * t)) for t in (k / 24.0 for k in range(25))] for i in range(4)]
    keys = [(0.0, 0.0), (0.12, 1.0), (end * 0.65, 0.8), (end, 0.0)]
    model.layer("Shade", merged([make_bolt_ribbon(p, 15.0, fade_in=0.1, fade_out=0.1) for p in threads]), GLOW, duration=end, strength=0.05, tint=(0.06, 0.02, 0.12), cover=True, lit=0.0, alpha=[(t, 0.75 * v) for t, v in keys], spin=(0.0, 0.25, 0.0))
    model.layer("Glow", merged([make_bolt_ribbon(p, 9.0, fade_in=0.1, fade_out=0.1) for p in threads]), GLOW, duration=end, strength=0.30, tint=WHISPER, alpha=keys, spin=(0.0, 0.25, 0.0))
    model.layer("Core", merged([make_bolt_ribbon(p, 2.4, fade_in=0.1, fade_out=0.1) for p in threads]), GLOW, duration=end, strength=0.70, tint=paled(WHISPER, 0.25), alpha=keys, spin=(0.0, 0.25, 0.0))
    model.layer("Pulse", merged([make_glow_at((0.0, 0.0, 0.0), 16.0), make_spear((0.0, -40.0, 0.0), (0.0, 8.0, 0.0), 9.0, full=0.85)]), GLOW, duration=end, strength=0.75, tint=paled(WHISPER, 0.30), alpha=keys, move=[(0.0, (0.0, 14.0, 0.0)), (end, (0.0, 190.0, 0.0))])
    return build_show(model, "kWhisperLinkSec")


def build_stance_ring(blood: bool = False) -> bytes:
    """A blade held ready, radius 60: two bright lines of steel that chase each other round the knees over a faint ring on the floor. After a strike that drew blood they run red. Origin on the floor."""
    model = EffectModel("StanceRingBlood" if blood else "StanceRing", loop=True)
    bright, air, floor = ((1.0, 0.20, 0.14), (0.62, 0.10, 0.08), (0.86, 0.08, 0.05)) if blood else ((1.0, 0.92, 0.76), STEEL, (1.0, 0.84, 0.56))
    edge = lambda z, r, start: make_sweep(((r - 1.2, z), (r, z + 0.4), (r + 1.2, z)), start, -0.30, head=0.03, power=1.2, steps=26)
    model.layer("Lines", merged([edge(24.0, 58.0, 0.0), edge(24.0, 58.0, 0.5), edge(40.0, 50.0, 0.25), edge(40.0, 50.0, 0.75)]), GLOW, duration=1.1, strength=2.2, tint=bright, soft=3.0, alpha=steady(1.1), spin=(0.0, 0.0, 1.0))
    add_gusts(model, "Air", make_gusts(4, 57.0, 28.0, 19.0, 6, turns=(0.24, 0.38), rise=7.0, thin=0.6, play=0.16), tint=air, strength=1.05, soft=5.0, line=0.35, duration=1.1, alpha=steady(1.1), spin=(0.0, 0.0, 1.0))
    model.layer("Floor", torn_ring(make_ring(51.0, 61.0, 2.0, 0.3), 4), GLOW, duration=1.6, strength=0.7, tint=floor, soft=2.0, alpha=pulse(1.6, 0.55, 1.0))
    model.layer("Dust", lifted(make_puffs(8, 50.0, 26.0, 5, squash=0.4, tip=0.3, flat=3), 6.0), SMOKE, duration=1.6, strength=1.0, tint=(0.60, 0.55, 0.47), soft=6.0, cover=True, lit=0.9, haze=True, alpha=pulse(1.6, 0.20, 0.36), spin=(0.0, 0.0, 0.5))
    return model.build()


def build_vortex_blade() -> bytes:
    """One blade drawn out of Blade Vortex: a leaf-shaped knife of cold steel flying point first along +Y, with a bent streak behind it. Origin in the middle of the blade, 46 long."""
    model = EffectModel("VortexBlade", loop=True)
    knife = Carved()
    steel, edge, grip = (126, 132, 142), (206, 214, 226), (62, 50, 44)
    knife.tube(steel, (0.0, -8.0, 0.0, 4.0, 1.5), (0.0, 4.0, 0.0, 5.6, 1.7), (0.0, 16.0, 0.0, 4.2, 1.3), (0.0, 26.0, 0.0, 0.4, 0.3), sides=4, phase=0.0)
    knife.tube(edge, (5.0, -7.0, 0.0, 0.9, 0.7), (6.6, 4.0, 0.0, 0.9, 0.7), (4.6, 17.0, 0.0, 0.7, 0.6), (0.0, 27.0, 0.0, 0.3), sides=4)
    knife.tube(edge, (-5.0, -7.0, 0.0, 0.9, 0.7), (-6.6, 4.0, 0.0, 0.9, 0.7), (-4.6, 17.0, 0.0, 0.7, 0.6), (0.0, 27.0, 0.0, 0.3), sides=4)
    knife.tube(grip, (0.0, -20.0, 0.0, 1.9), (0.0, -8.0, 0.0, 1.9), sides=6)
    knife.tube(steel, (-7.0, -8.0, 0.0, 1.5), (7.0, -8.0, 0.0, 1.5), sides=5)
    knife.hang(model, "Knife", 1.0, STEEL_MATTER, alpha=steady(1.0))
    trail = [(0.0036 * (y - 20.0) ** 2, y, 0.0) for y in (20.0, 4.0, -14.0, -34.0, -56.0, -80.0)]
    model.layer("Streak", make_bolt_ribbon(trail, 5.0, fade_in=0.05, fade_out=0.75), GLOW, duration=1.0, strength=1.5, tint=(0.74, 1.0, 0.80), soft=3.0, alpha=steady(1.0))
    model.layer("Air", make_bolt_ribbon(trail, 17.0, fade_in=0.05, fade_out=0.8), GLOW, duration=1.0, strength=0.42, tint=NIGHT, soft=5.0, alpha=steady(1.0))
    model.layer("Glint", make_glow_at((0.0, 20.0, 0.0), 20.0), GLOW, duration=0.6, strength=1.0, tint=(0.88, 1.0, 0.88), alpha=pulse(0.6, 0.45, 1.0))
    return model.build()


def build_frost_nock() -> bytes:
    """A shard of ice is set on the bow: frost gathers at the arrow, closes into a point and rings. Origin in the chest, aimed along +Y."""
    model = EffectModel("FrostNock", loop=False)
    end, hit, point = SHOW_SEC["kFrostNockSec"], 0.20, (0.0, 60.0, 0.0)
    shards = merged([make_splinter(tuple(c * 34.0 for c in d), tuple(-c for c in d), (d[1], -d[0], 0.2), 17.0, 2.6, 1.6, 0.3, bright=ICE_LIGHT, dark=ICE_DARK) for d in sphere_directions(12, -0.8, 0.9, 5)])
    model.body("Shards", shards, ICE_MATTER, duration=hit + 0.02, at=point, alpha=[(0.0, 0.0), (0.03, 1.0), (hit, 1.0), (hit + 0.02, 0.0)], scale=[(0.0, 1.2), (hit, 0.15), (hit + 0.02, 0.1)])
    head = merged([make_splinter((0.0, 66.0, 0.0), (0.0, 1.0, 0.0), (1.0, 0.0, 0.0), 46.0, 5.0, 3.4, 0.4, bright=ICE_LIGHT, dark=ICE_DARK), make_splinter((3.0, 56.0, 2.0), (0.16, 1.0, 0.1), (0.0, 0.0, 1.0), 24.0, 3.0, 2.0, 0.2, bright=ICE_LIGHT, dark=ICE_DARK), make_splinter((-3.0, 54.0, -2.0), (-0.18, 1.0, -0.1), (0.0, 0.0, 1.0), 22.0, 2.8, 1.8, 0.7, bright=ICE_LIGHT, dark=ICE_DARK)])
    model.body("Head", head, ICE_MATTER, duration=end, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.01, 1.0), (end - 0.15, 1.0), (end, 0.0)])
    model.layer("Flash", merged([shifted(make_star(13, 44.0, 3.4, 7), point), make_glow_at(point, 60.0)]), GLOW, duration=0.42, strength=1.6, tint=RIME, soft=4.0, alpha=[(0.0, 0.0), (hit - 0.02, 0.0), (hit, 1.0), (0.28, 0.4), (0.42, 0.0)])
    model.layer("Ring", tipped_over(make_ring(20.0, 27.0, 0.0, 0.6, segments=36)), GLOW, duration=0.48, strength=1.6, tint=RIME, at=point, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.01, 1.0), (0.48, 0.0)], scale=[(0.0, 0.2), (hit, 0.2), (0.32, 1.1), (0.48, 1.5)])
    model.layer("Mist", shifted(make_puffs(8, 18.0, 44.0, 5), (0.0, 48.0, 0.0)), SMOKE, duration=end, strength=1.5, tint=SNOW_FOG, cover=True, lit=0.5, haze=True, soft=6.0, alpha=[(0.0, 0.0), (hit, 0.5), (0.4, 0.35), (end, 0.0)], scale=[(0.0, 1.1), (hit, 0.8), (end, 1.2)])
    model.layer("Snow", shifted(make_spark_debris_cloud(20, 6.0, 40.0, -28.0, 28.0, 4.0, 1.9, WHITE, WHITE, 9), point), SPARKS, duration=end, strength=2.4, tint=RIME, alpha=[(0.0, 0.0), (hit, 0.0), (hit + 0.02, 1.0), (0.5, 0.8), (end, 0.0)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, -16.0))])
    return build_show(model, "kFrostNockSec")


# Emerald for the blades of the Shadow, violet once they are thrown out of the dark, orange where steel meets steel.
DIRK, DIRK_LIGHT = (0.46, 0.22, 1.0), (0.80, 0.66, 1.0)


def build_knife_shadow() -> bytes:
    """A knife thrown from ambush: the blade itself is only a violet outline round something black, and it drags dark threads behind it. Origin in the middle of the blade, 46 long, point along +Y."""
    model = EffectModel("KnifeShadow", loop=True)
    outline = [make_flat_line([(s * x, y) for x, y in ((0.0, 27.0), (4.6, 17.0), (6.6, 4.0), (5.0, -7.0), (7.0, -8.0), (1.8, -9.0), (1.8, -21.0))], 2.2, fade_in=0.02, fade_out=0.1) for s in (-1.0, 1.0)]
    blade = make_spear((0.0, -20.0, 0.0), (0.0, 28.0, 0.0), 11.0, full=0.6)
    model.layer("Dark", blade, GLOW, duration=1.0, strength=0.05, tint=(0.05, 0.02, 0.12), cover=True, lit=0.0, alpha=steady(1.0))
    model.layer("Outline", merged([*outline, *(rolled(part, math.pi / 2) for part in outline)]), GLOW, duration=1.0, strength=2.0, tint=DIRK_LIGHT, alpha=steady(1.0))
    model.layer("Heart", blade, GLOW, duration=0.4, strength=0.55, tint=DIRK, soft=3.0, alpha=pulse(0.4, 0.7, 1.0))
    trails = [[(w * math.sin(0.05 * y + turn), y, w * math.cos(0.043 * y + turn)) for y in (14.0, 0.0, -16.0, -34.0, -54.0, -76.0, -100.0)] for w, turn in ((2.0, 0.0), (5.0, 2.1), (5.0, 4.2))]
    model.layer("Shade", merged([make_bolt_ribbon(path, 13.0, fade_in=0.1, fade_out=0.8) for path in trails]), GLOW, duration=1.0, strength=0.05, tint=(0.04, 0.02, 0.09), cover=True, lit=0.0, soft=4.0, alpha=steady(1.0, 0.7), spin=(0.0, 1.0, 0.0))
    model.layer("Threads", merged([make_bolt_ribbon(path, 3.0, fade_in=0.05, fade_out=0.8) for path in trails]), GLOW, duration=1.0, strength=1.2, tint=DIRK, soft=3.0, alpha=steady(1.0), spin=(0.0, 1.0, 0.0))
    return model.build()


def build_knife_hit(dark: bool = False) -> bytes:
    """A thrown knife strikes, +Y on through the target: a needle flash, orange splinters of steel and a thin emerald ring. From ambush all of it is violet and smoke bursts out. Reach about 60."""
    model = EffectModel("KnifeHitShadow" if dark else "KnifeHit", loop=False)
    end = SHOW_SEC["kKnifeHitSec"]
    light, air, spark = (DIRK_LIGHT, DIRK, DIRK_LIGHT) if dark else (NIGHT_LIGHT, NIGHT, (1.0, 0.52, 0.22))
    model.layer("Needles", merged([make_star(9, 40.0, 1.7, 5), make_glow_ball(20.0, 20.0, 0.0), make_spear((0.0, -44.0, 0.0), (0.0, 52.0, 0.0), 4.0, full=0.45)]), GLOW, duration=0.12, strength=2.0, tint=light, soft=3.0, alpha=[(0.0, 0.8), (0.02, 1.0), (0.12, 0.0)])
    model.layer("Sparks", make_cone_sparks(16, 1.0, 12.0, 58.0, 7.0, 1.5, 7, lift=0.25), SPARKS, duration=end, strength=2.6, tint=spark, alpha=[(0.0, 0.0), (0.02, 1.0), (0.2, 0.7), (end, 0.0)],
                scale=[(0.0, 0.45), (0.10, 0.92), (end, 1.10)], move=[(0.0, (0.0, 0.0, 0.0)), (0.12, (0.0, 0.0, 2.0)), (end, (0.0, 0.0, -22.0))])
    lines, streaks = make_gusts(4, 30.0, 0.0, 13.0, 9, turns=(0.16, 0.30), rise=4.0, thin=0.6, play=0.12, flare=-6.0)
    add_gusts(model, "Ring", (tipped_over(lines), tipped_over(streaks)), tint=air, strength=1.3, soft=4.0, line=0.8, duration=0.28, alpha=[(0.0, 0.0), (0.02, 1.0), (0.12, 0.6), (0.28, 0.0)], scale=[(0.0, 0.3), (0.07, 0.85), (0.28, 1.15)])
    if dark:
        model.layer("Smoke", make_puffs(6, 14.0, 34.0, 8, squash=0.8), SMOKE, duration=end, strength=1.4, tint=(0.11, 0.08, 0.17), cover=True, lit=0.4, haze=True, soft=7.0, alpha=[(0.0, 0.0), (0.05, 0.8), (0.2, 0.5), (end, 0.0)], scale=[(0.0, 0.5), (0.12, 1.0), (end, 1.35)])
    return build_show(model, "kKnifeHitSec")


FRESH_BLOOD = (0.80, 0.035, 0.028)  # In the air and in the light. GORE is what has soaked in.


def make_side_splash(count: int, start: float, length: tuple[float, float], width: tuple[float, float], spread: float, seed: int, *, rows: int, turn: float = 0.35) -> Mesh:
    """Liquid torn out to both sides of a cut: cards along X that face along Y, the way the blow came from."""
    rng = random.Random(seed)
    meshes = []
    for i in range(count):
        side, a = 1.0 if i % 2 else -1.0, rng.uniform(-spread, spread)
        way = (side * math.cos(a), rng.uniform(-0.25, 0.25), math.sin(a))
        lean = rng.uniform(-turn, turn)
        across = (-side * math.sin(a) * math.cos(lean), math.sin(lean), math.cos(a) * math.cos(lean))
        half, wide, near = 0.5 * rng.uniform(*length), 0.5 * rng.uniform(*width), start * rng.uniform(0.2, 1.0)
        row = (i * 3 + seed) % rows
        meshes.append(make_card(tuple(c * (near + half) for c in way), tuple(c * half for c in way), tuple(c * wide for c in across), (0.0, row / rows + 0.01, 1.0, (row + 1) / rows - 0.01), 235, 255))
    return merged(meshes)


def build_hit_mark(kind: str) -> bytes:
    """The moment a blow lands, for every skill that has no mark of its own: a white-hot heart in the colour of the damage and what the body gives off. Origin in the wound, +Y the way of the blow, reach about 70.

    Cut and Crush draw blood. Hard is a body without any: bone, metal, stone, chitin. These three flash in straight needles, the way a weapon does.
    An element has no needles. Fire throws flames back, cold bursts into splinters and a ring of frost, lightning only forks, chaos curls.
    """
    model = EffectModel(f"Hit{kind}", loop=False)
    end = SHOW_SEC["kHitMarkSec"]
    core, air = {"Cut": ((1.0, 0.86, 0.80), (1.0, 0.09, 0.06)), "Crush": ((1.0, 0.86, 0.80), (1.0, 0.09, 0.06)), "Hard": ((1.0, 0.92, 0.78), (1.0, 0.56, 0.26)), "Fire": ((1.0, 0.84, 0.56), (1.0, 0.44, 0.14)),
                 "Cold": ((0.90, 0.96, 1.0), (0.40, 0.62, 1.0)), "Lightning": ((0.86, 0.86, 1.0), (0.30, 0.28, 1.0)), "Chaos": ((0.96, 0.86, 1.0), (0.52, 0.16, 0.86))}[kind]
    long, weapon = kind == "Cut", kind in ("Cut", "Crush", "Hard")
    needles = [make_glow_ball(34.0, 34.0, 0.0) if weapon else make_glow_ball(74.0, 74.0, 0.0)]
    if weapon:
        needles.append(make_star(11 if long else 17, 40.0 if long else 58.0, 4.4, 5))
        rays = [make_star(13, 66.0 if long else 80.0, 5.0, 18)]
        if long:  # A blade leaves a line, not a point.
            needles.append(make_spear((-36.0, 0.0, 0.0), (42.0, 0.0, 0.0), 8.0, full=0.35))
            rays.append(make_spear((-56.0, 0.0, 0.0), (68.0, 0.0, 0.0), 10.0, full=0.35))
        model.layer("Rays", merged(rays), GLOW, duration=0.15, strength=1.7, tint=air, soft=6.0, alpha=[(0.0, 0.8), (0.03, 1.0), (0.08, 0.6), (0.15, 0.0)], scale=[(0.0, 0.6), (0.04, 1.0), (0.15, 1.1)])
    if weapon:
        model.layer("Air", make_glow_ball(150.0, 150.0, 0.0), GLOW, duration=0.16, strength=0.85, tint=air, soft=14.0, haze=True, alpha=[(0.0, 0.8), (0.03, 1.0), (0.08, 0.6), (0.16, 0.0)])
        model.layer("Needles", merged(needles), GLOW, duration=0.12, strength=2.6, tint=core, soft=6.0, alpha=[(0.0, 1.0), (0.05, 0.9), (0.12, 0.0)], scale=[(0.0, 0.6), (0.03, 1.0), (0.12, 0.85)])
    else:  # No needles carry the flash, so the light itself has to be as large as a weapon's.
        model.layer("Air", make_glow_ball(230.0, 230.0, 0.0), GLOW, duration=0.26, strength=1.15, tint=air, soft=14.0, haze=True, alpha=[(0.0, 0.8), (0.03, 1.0), (0.12, 0.6), (0.26, 0.0)])
        model.layer("Heart", merged(needles), GLOW, duration=0.18, strength=3.2, tint=core, soft=6.0, alpha=[(0.0, 1.0), (0.08, 0.9), (0.18, 0.0)], scale=[(0.0, 0.6), (0.03, 1.0), (0.18, 0.8)])
    fall = [(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 0.0, 5.0)), (0.34, (0.0, 0.0, -12.0)), (end, (0.0, 0.0, -56.0))]
    if kind in ("Cut", "Crush"):
        burst = [(0.0, 0.0), (0.02, 0.6), (0.05, 1.0), (0.16, 0.95), (0.36, 0.0)]
        if long:
            sheets, streams = make_side_splash(8, 6.0, (44.0, 74.0), (18.0, 32.0), 0.26, 4, rows=2), make_side_splash(9, 12.0, (56.0, 92.0), (12.0, 20.0), 0.42, 9, rows=4)
        else:
            sheets, streams = make_gouts(13, 52.0, 34.0, 4.0, 2, 3, low=-0.6, high=0.9), make_gouts(13, 74.0, 18.0, 8.0, 4, 11, low=-0.5, high=0.95)
        model.layer("Sheets", sheets, LIQUID, duration=0.36, strength=1.5, tint=FRESH_BLOOD, soft=4.0, cover=True, lit=0.45, alpha=burst, scale=[(0.0, 0.35), (0.05, 0.85), (0.12, 1.0), (0.36, 1.12)])
        model.layer("Streams", streams, STREAMS, duration=0.44, strength=2.2, tint=FRESH_BLOOD, soft=4.0, cover=True, lit=0.45, alpha=[*burst[:-1], (0.26, 0.7), (0.44, 0.0)], scale=[(0.0, 0.30), (0.06, 0.80), (0.14, 1.0), (0.44, 1.18)],
                    move=[(0.0, (0.0, 0.0, 0.0)), (0.14, (0.0, 2.0, 1.0)), (0.44, (0.0, 6.0, -16.0))])
        drops = merged([make_drops(16 if long else 24, 16.0, 70.0, 6.4, 7, low=-0.5), make_cone_sparks(10, 1.4, 18.0, 74.0, 6.0, 3.2, 11, lift=0.25)])
        model.layer("Drops", drops, DROPS, duration=end, strength=1.7, tint=FRESH_BLOOD, soft=2.0, cover=True, lit=0.6, alpha=[(0.0, 0.0), (0.03, 1.0), (0.42, 0.9), (end, 0.0)], scale=[(0.0, 0.30), (0.10, 0.90), (end, 1.15)], move=fall)
        return build_show(model, "kHitMarkSec")
    if kind in ("Hard", "Lightning"):
        sparks = make_cone_sparks(18, 2.4, 14.0, 72.0, 8.0, 2.0, 6, lift=0.25)
        model.layer("Sparks", sparks, SPARKS, duration=end, strength=2.7, tint=paled(air, 0.35), alpha=[(0.0, 0.0), (0.02, 1.0), (0.3, 0.8), (end, 0.0)], scale=[(0.0, 0.25), (0.08, 0.85), (end, 1.2)], move=fall)
    if kind == "Hard":
        model.layer("Dust", make_puffs(9, 20.0, 46.0, 8), SMOKE, duration=end, strength=1.6, tint=(0.60, 0.56, 0.50), cover=True, lit=0.9, haze=True, soft=8.0, alpha=[(0.0, 0.0), (0.06, 0.6), (0.24, 0.4), (end, 0.0)], scale=[(0.0, 0.4), (0.12, 1.0), (end, 1.4)])
    elif kind == "Fire":
        for part, (count, long_, wide, seed, last) in enumerate(((13, 84.0, 46.0, 7, 0.30), (9, 62.0, 38.0, 19, 0.44))):
            model.layer(f"Licks{part}", make_licks(count, 6.0, long_, wide, seed, low=-0.5), LICKS, duration=last, strength=1.8, tint=(1.0, 0.62, 0.26), soft=6.0,
                        alpha=[(0.0, 0.0), (0.02 + part * 0.05, 1.0), (last * 0.6, 0.8), (last, 0.0)], scale=[(0.0, 0.25), (0.05 + part * 0.05, 0.9), (last, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (last, (0.0, -6.0, 14.0))])
        model.layer("Balls", make_fireballs(10, 30.0, 66.0, 5), FIREBALL, duration=0.42, strength=1.5, tint=(1.0, 0.66, 0.30), soft=8.0, haze=True, alpha=[(0.0, 0.0), (0.03, 1.0), (0.16, 0.75), (0.42, 0.0)], scale=[(0.0, 0.3), (0.07, 0.9), (0.42, 1.25)], move=[(0.0, (0.0, 0.0, 0.0)), (0.42, (0.0, 0.0, 16.0))])
        model.layer("Embers", make_spark_debris_cloud(22, 12.0, 62.0, -30.0, 44.0, 7.0, 2.4, WHITE, (255, 255, 255, 210), 5), SPARKS, duration=end, strength=2.6, tint=(1.0, 0.60, 0.24), alpha=[(0.0, 0.0), (0.03, 1.0), (0.36, 0.85), (end, 0.0)], scale=[(0.0, 0.25), (0.10, 0.9), (end, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 12.0))])
    elif kind == "Cold":
        splinters = merged([make_splinter(tuple(c * reach for c in d), d, (d[1], -d[0], 0.2), size, size * 0.15, size * 0.09, 0.3, bright=ICE_LIGHT, dark=ICE_DARK)
                            for n, d in enumerate(sphere_directions(18, -0.7, 0.95, 11)) for reach, size in ((36.0 + 18.0 * (n * 5 % 7) / 7.0, 18.0 + 15.0 * (n * 3 % 5) / 5.0),)])
        model.body("Splinters", splinters, ICE_MATTER, duration=end, alpha=[(0.0, 1.0), (0.36, 1.0), (end, 0.0)], scale=[(0.0, 0.25), (0.06, 0.85), (0.16, 1.15), (end, 1.55)], move=fall)
        model.layer("Ring", tipped_over(torn_ring(make_ring(46.0, 64.0, 0.0, 0.5, segments=40), 3)), GLOW, duration=0.26, strength=2.0, tint=RIME, soft=4.0, alpha=[(0.0, 0.0), (0.02, 1.0), (0.12, 0.6), (0.26, 0.0)], scale=[(0.0, 0.25), (0.06, 0.9), (0.26, 1.45)])
        model.layer("Snow", make_puffs(9, 26.0, 60.0, 8), SMOKE, duration=end, strength=1.6, tint=SNOW_FOG, cover=True, lit=0.7, haze=True, soft=8.0, alpha=[(0.0, 0.0), (0.05, 0.7), (0.24, 0.45), (end, 0.0)], scale=[(0.0, 0.4), (0.12, 1.0), (end, 1.35)])
        model.layer("Flecks", make_drops(30, 18.0, 88.0, 6.0, 5, low=-0.4), SPARKS, duration=end, strength=2.4, tint=RIME, cover=True, lit=0.4, alpha=[(0.0, 0.0), (0.03, 1.0), (0.4, 0.9), (end, 0.0)], scale=[(0.0, 0.3), (0.10, 0.9), (end, 1.2)], move=fall)
    elif kind == "Lightning":
        for part, (seed, first, last) in enumerate(((5, 0.0, 0.12), (13, 0.08, 0.22), (21, 0.18, 0.32))):
            keys = [(0.0, 0.0), (first + 0.001, 0.0), (first + 0.012, 1.0), ((first + last) * 0.5, 0.6), (last, 0.0)]
            model.layer(f"Trunks{part}", make_arc_ball(14 - part * 3, 116.0 - part * 14.0, 14.0, seed), GLOW, duration=last, strength=1.5, tint=(0.36, 0.32, 1.0), cover=True, lit=0.0, alpha=keys)
            model.layer(f"Forks{part}", make_arc_ball(14 - part * 3, 116.0 - part * 14.0, 6.0, seed), GLOW, duration=last, strength=2.8, tint=(0.80, 0.80, 1.0), alpha=keys)
    elif kind == "Chaos":
        model.layer("Smoke", make_puffs(9, 24.0, 58.0, 8), SMOKE, duration=end, strength=1.5, tint=(0.20, 0.10, 0.26), cover=True, lit=0.5, haze=True, soft=8.0, alpha=[(0.0, 0.0), (0.05, 0.75), (0.24, 0.5), (end, 0.0)], scale=[(0.0, 0.4), (0.12, 1.0), (end, 1.4)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 14.0))])
        model.layer("Wisps", make_puffs(13, 38.0, 60.0, 5), SMOKE, duration=0.4, strength=2.5, tint=(0.60, 0.22, 0.95), soft=6.0, haze=True, alpha=[(0.0, 0.0), (0.02, 1.0), (0.16, 0.7), (0.4, 0.0)], scale=[(0.0, 0.3), (0.08, 0.95), (0.4, 1.25)])
        model.layer("Motes", make_drops(20, 14.0, 64.0, 5.0, 5, low=-0.4), SPARKS, duration=end, strength=2.4, tint=(0.74, 0.40, 1.0), alpha=[(0.0, 0.0), (0.03, 1.0), (0.36, 0.8), (end, 0.0)], scale=[(0.0, 0.3), (0.10, 0.9), (end, 1.2)], move=[(0.0, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 10.0))])
    return build_show(model, "kHitMarkSec")


def build_knife_throw(dark: bool = False) -> bytes:
    """The arm lets a fan of knives go: a thin arc swept across the chest and short streaks that leave it. Origin in the chest, +Y ahead."""
    model = EffectModel("KnifeThrowShadow" if dark else "KnifeThrow", loop=False)
    end = SHOW_SEC["kKnifeThrowSec"]
    light, air = (DIRK_LIGHT, DIRK) if dark else (NIGHT_LIGHT, NIGHT)
    model.layer("Edge", merged([make_crescent(50.0, 3.4, 0.25, 0.36, tall=2.0), make_fine_cuts(3, 50.0, 0.25, 0.34, width=1.3, depth=13.0)]), GLOW, duration=0.16, strength=2.2, tint=light, spin=(0.0, 0.0, 0.06), alpha=[(0.0, 0.5), (0.02, 1.0), (0.07, 0.7), (0.16, 0.0)])
    model.layer("Air", make_crescent(49.0, 24.0, 0.25, 0.38, tall=8.0, grain=(0.05, 0.40, 0.0, 1.0)), SWIRL, duration=end, strength=1.5, tint=air, soft=5.0, spin=(0.0, 0.0, 0.08), alpha=[(0.0, 0.3), (0.03, 1.0), (0.12, 0.5), (end, 0.0)], scale=[(0.0, 0.96), (end, 1.12)])
    streaks = [tinted(make_spear((math.sin(a) * near, math.cos(a) * near, z), (math.sin(a) * far, math.cos(a) * far, z), 1.7, full=0.8), *(0.5 + 0.5 * e,) * 3)
               for i, (_, r, e) in enumerate(scatter(9, 4)) for a, near, far, z in ((math.radians(-26.0 + 6.5 * i), 40.0 + 12.0 * r, 78.0 + 34.0 * e, 7.0 * math.sin(2.4 * i)),)]
    model.layer("Streaks", merged(streaks), GLOW, duration=0.18, strength=1.6, tint=light, alpha=[(0.0, 0.0), (0.03, 1.0), (0.09, 0.6), (0.18, 0.0)], move=[(0.0, (0.0, -16.0, 0.0)), (0.18, (0.0, 26.0, 0.0))])
    if dark:
        arc = [(math.cos(a) * 44.0, math.sin(a) * 44.0) for a in ((0.09 + 0.32 * k / 5.0) * math.tau for k in range(6))]
        model.layer("Smoke", merged([shifted(make_puffs(2, 5.0, 27.0, 4 + i, squash=0.8), (x, y, 0.0)) for i, (x, y) in enumerate(arc)]), SMOKE, duration=end, strength=1.4, tint=(0.11, 0.08, 0.17), cover=True, lit=0.4, haze=True, soft=7.0,
                    alpha=[(0.0, 0.0), (0.04, 0.8), (0.16, 0.5), (end, 0.0)], scale=[(0.0, 0.92), (end, 1.2)])
    return build_show(model, "kKnifeThrowSec")


def build_shadow_burst() -> bytes:
    """Darkness that was held in one place lets go, radius 100 on the floor: black smoke and violet threads thrown outwards, low and flat. Origin at the feet."""
    model = EffectModel("ShadowBurst", loop=False)
    end = SHOW_SEC["kShadowBurstSec"]
    model.layer("Flash", merged([make_star(13, 62.0, 2.6, 7), make_glow_ball(52.0, 52.0, 0.0)]), GLOW, duration=0.18, strength=1.6, tint=DIRK_LIGHT, soft=5.0, at=(0.0, 0.0, 42.0), alpha=[(0.0, 0.7), (0.03, 1.0), (0.18, 0.0)], scale=[(0.0, 0.4), (0.05, 1.0), (0.18, 1.2)])
    threads = []
    for i, (a, r, e) in enumerate(scatter(26, 6)):
        near, far, bend = 14.0 + 40.0 * r * e, 52.0 + 46.0 * r, 0.9 * (e - 0.5)
        threads.append([(math.cos(a + bend * k + 0.10 * math.sin(9.0 * k + i)) * (near + (far - near) * k), math.sin(a + bend * k + 0.10 * math.sin(9.0 * k + i)) * (near + (far - near) * k),
                         7.0 + (4.0 + 9.0 * e) * math.sin(math.pi * k) + 3.0 * math.sin(7.0 * k + 2.0 * i)) for k in (j / 8.0 for j in range(9))])
    keys = [(0.0, 0.0), (0.04, 1.0), (0.24, 0.7), (0.55, 0.0)]
    grow_out = [(0.0, 0.20), (0.10, 0.80), (0.55, 1.0)]
    model.layer("Shade", merged([make_bolt_ribbon(path, 9.0, fade_in=0.3, fade_out=0.5) for path in threads]), GLOW, duration=0.55, strength=0.05, tint=(0.05, 0.02, 0.11), cover=True, lit=0.0, soft=5.0, alpha=keys, scale=grow_out)
    model.layer("Threads", merged([tinted(make_bolt_ribbon(path, 1.5 + 1.6 * ((i * 0.382) % 1.0), fade_in=0.3, fade_out=0.5), *(0.45 + 0.55 * ((i * 0.618) % 1.0),) * 3) for i, path in enumerate(threads)]), GLOW, duration=0.55, strength=1.7, tint=DIRK, alpha=keys, scale=grow_out)
    add_gusts(model, "Wave", make_gusts(8, 92.0, 10.0, 20.0, 7, turns=(0.12, 0.24), rise=6.0, thin=0.7, play=0.12), tint=DIRK, strength=1.2, soft=6.0, line=0.7, duration=0.42, alpha=[(0.0, 0.0), (0.03, 1.0), (0.18, 0.6), (0.42, 0.0)], scale=[(0.0, 0.15), (0.10, 0.75), (0.42, 1.04)], spin=(0.0, 0.0, 0.05))
    model.layer("Smoke", lifted(make_puffs(14, 44.0, 62.0, 11, squash=0.45), 24.0), SMOKE, duration=end, strength=1.5, tint=(0.10, 0.075, 0.15), cover=True, lit=0.4, haze=True, soft=10.0, alpha=[(0.0, 0.0), (0.06, 0.85), (0.35, 0.5), (end, 0.0)], scale=[(0.0, 0.35), (0.14, 0.9), (end, 1.25)])
    return build_show(model, "kShadowBurstSec")


def build_shade_rise() -> bytes:
    """A shade is left standing: smoke pours up from the floor into the shape of a body, held together by a few emerald threads. Origin at the feet, 120 tall."""
    model = EffectModel("ShadeRise", loop=False)
    end = SHOW_SEC["kShadeRiseSec"]
    for part, (z, wide, size, seed) in enumerate(((16.0, 26.0, 46.0, 4), (52.0, 17.0, 42.0, 9), (88.0, 13.0, 34.0, 15))):
        begin = 0.07 * part
        model.layer(f"Smoke{part}", lifted(make_puffs(7, wide, size, seed, squash=1.0), z), SMOKE, duration=end, strength=1.6, tint=(0.085, 0.125, 0.105), cover=True, lit=0.45, haze=True, soft=8.0, spin=(0.0, 0.0, 0.18),
                    alpha=[(0.0, 0.0), *([(begin, 0.0)] if begin else []), (begin + 0.12, 0.9), (0.5, 0.65), (end, 0.0)], move=[(0.0, (0.0, 0.0, -22.0)), (begin + 0.22, (0.0, 0.0, 0.0)), (end, (0.0, 0.0, 9.0))], scale=[(0.0, 0.8), (end, 1.12)])
    helix = [[(math.cos(a0 + 3.6 * k) * (30.0 - 15.0 * k), math.sin(a0 + 3.6 * k) * (30.0 - 15.0 * k), 6.0 + 112.0 * k) for k in (j / 12.0 for j in range(13))] for a0 in (0.0, 2.2, 4.1)]
    model.layer("Threads", merged([make_bolt_ribbon(path, 2.4, fade_in=0.25, fade_out=0.35) for path in helix]), GLOW, duration=0.65, strength=1.5, tint=NIGHT, soft=3.0, spin=(0.0, 0.0, 0.45), alpha=[(0.0, 0.0), (0.10, 1.0), (0.35, 0.7), (0.65, 0.0)], move=[(0.0, (0.0, 0.0, -14.0)), (0.65, (0.0, 0.0, 10.0))])
    add_gusts(model, "Foot", make_gusts(6, 40.0, 7.0, 15.0, 5, turns=(0.16, 0.30), rise=4.0, thin=0.6, play=0.15), tint=NIGHT, strength=0.8, soft=5.0, line=0.5, duration=0.45, alpha=[(0.0, 0.0), (0.05, 1.0), (0.2, 0.5), (0.45, 0.0)], scale=[(0.0, 1.35), (0.45, 0.7)], spin=(0.0, 0.0, 0.2))
    return build_show(model, "kShadeRiseSec")


def build_shade_dash() -> bytes:
    """A shade cuts through to the far side, 100 along +Y from the origin, chest high: a streak of black smoke with emerald edges."""
    model = EffectModel("ShadeDash", loop=False)
    end = SHOW_SEC["kShadeDashSec"]
    model.layer("Dark", merged([make_spear((x, 0.0, z), (x * 0.6, 102.0, z * 0.8), w, full=0.85) for x, z, w in ((0.0, 14.0, 40.0), (-4.0, -24.0, 30.0))]), GLOW, duration=0.36, strength=0.05, tint=(0.02, 0.05, 0.035), cover=True, lit=0.0, soft=5.0, alpha=[(0.0, 0.9), (0.10, 0.8), (0.36, 0.0)])
    lines = []
    for i, (a, r, e) in enumerate(scatter(11, 6)):
        x, z, begin = math.cos(a) * (5.0 + 13.0 * r), -8.0 + 44.0 * math.sin(a) * (0.3 + 0.7 * r), 22.0 * ((i * 0.382) % 1.0)
        lines.append(tinted(make_spear((x, begin, z), (x * 0.8, min(104.0, begin + 48.0 + 48.0 * e), z * 0.9), 1.3 + 1.4 * r, full=0.82), *(0.4 + 0.6 * e,) * 3))
    model.layer("Lines", merged(lines), GLOW, duration=0.20, strength=1.9, tint=NIGHT_LIGHT, alpha=[(0.0, 0.7), (0.02, 1.0), (0.09, 0.6), (0.20, 0.0)], move=[(0.0, (0.0, -8.0, 0.0)), (0.20, (0.0, 8.0, 0.0))])
    model.layer("Smoke", merged([shifted(make_puffs(3, 8.0, 34.0, 4 + i, squash=0.9), (0.0, 12.0 + 26.0 * i, -6.0)) for i in range(4)]), SMOKE, duration=end, strength=1.4, tint=(0.085, 0.125, 0.105), cover=True, lit=0.4, haze=True, soft=8.0, alpha=[(0.0, 0.0), (0.04, 0.8), (0.2, 0.5), (end, 0.0)], scale=[(0.0, 0.95), (end, 1.1)])
    return build_show(model, "kShadeDashSec")


def build_weapon_cut(dagger: bool = False) -> bytes:
    """One swing of a sword, or of a dagger: a hair-thin bright edge, the finer lines inside its path and a breath of torn air. Origin at the waist, +Y ahead, radius 100."""
    model = EffectModel("DaggerCut" if dagger else "BladeCut", loop=False)
    end = SHOW_SEC["kWeaponCutSec"]
    light, air = (NIGHT_LIGHT, NIGHT) if dagger else (BLADE_LIGHT, BLADE_EDGE)
    turns = 0.36 if dagger else 0.46
    model.layer("Edge", merged([make_crescent(100.0, 5.5, 0.25, turns, tall=2.5), make_fine_cuts(4, 100.0, 0.25, turns - 0.02)]), GLOW, duration=0.17, strength=2.3, tint=light, spin=(0.0, 0.0, 0.05), alpha=[(0.0, 0.6), (0.02, 1.0), (0.07, 0.75), (0.17, 0.0)])
    model.layer("Sheen", make_crescent(99.0, 40.0, 0.25, turns, tall=7.0, grain=(0.05, 0.40, 0.0, 1.4)), SWIRL, duration=end, strength=1.2, tint=air, soft=5.0, spin=(0.0, 0.0, 0.07), alpha=[(0.0, 0.3), (0.03, 1.0), (0.12, 0.5), (end, 0.0)], scale=[(0.0, 0.98), (end, 1.05)])
    return build_show(model, "kWeaponCutSec")


def build_decay_coat() -> bytes:
    """Rot that keeps building up on a body: thin violet flames lick up round the chest out of a dark haze. Origin in the chest, reach about 45."""
    model = EffectModel("DecayCoat", loop=True)
    model.layer("Haze", make_puffs(9, 20.0, 40.0, 6, squash=1.2), SMOKE, duration=1.6, strength=1.2, tint=(0.09, 0.07, 0.12), cover=True, lit=0.4, haze=True, soft=8.0, spin=(0.0, 0.0, 0.2), alpha=[(0.0, 0.0), (0.5, 0.6), (1.1, 0.5), (1.6, 0.0)], move=[(0.0, (0.0, 0.0, -10.0)), (1.6, (0.0, 0.0, 14.0))])
    for part, (turn, seed) in enumerate(((0.9, 3), (1.2, 11))):
        flames = []
        for i, (a, r, e) in enumerate(scatter(7, seed)):
            x, y, tall = math.cos(a) * (15.0 + 13.0 * r), math.sin(a) * (15.0 + 13.0 * r), 26.0 + 22.0 * e
            flames.append(make_bolt_ribbon([(x + 4.0 * math.sin(4.0 * k + a), y + 4.0 * math.cos(3.4 * k + a), -26.0 + 18.0 * r + tall * k) for k in (j / 7.0 for j in range(8))], 5.0, fade_in=0.35, fade_out=0.6))
        model.layer(f"Flames{part}", merged(flames), GLOW, duration=turn, strength=0.85, tint=WHISPER, soft=4.0, spin=(0.0, 0.0, 0.25 - 0.5 * part), alpha=[(0.0, 0.0), (turn * 0.35, 1.0), (turn * 0.6, 0.8), (turn, 0.0)], move=[(0.0, (0.0, 0.0, -8.0)), (turn, (0.0, 0.0, 20.0))])
    return model.build()


ALL_BUILDERS = (
    ("knife_shadow.nif", build_knife_shadow),
    *((f"hit_{kind.lower()}.nif", lambda kind=kind: build_hit_mark(kind)) for kind in ("Cut", "Crush", "Hard", "Fire", "Cold", "Lightning", "Chaos")),
    ("knife_hit.nif", build_knife_hit),
    ("knife_hit_shadow.nif", lambda: build_knife_hit(True)),
    ("knife_throw.nif", build_knife_throw),
    ("knife_throw_shadow.nif", lambda: build_knife_throw(True)),
    ("shadow_burst.nif", build_shadow_burst),
    ("shade_rise.nif", build_shade_rise),
    ("shade_dash.nif", build_shade_dash),
    ("blade_cut.nif", build_weapon_cut),
    ("dagger_cut.nif", lambda: build_weapon_cut(True)),
    ("decay_coat.nif", build_decay_coat),
    ("evis_open.nif", build_evis_open),
    ("evis_mark.nif", build_evis_mark),
    ("evis_glint.nif", build_evis_glint),
    ("evis_finish.nif", build_evis_finish),
    ("evis_pool.nif", build_evis_pool),
    ("evis_bloom.nif", build_evis_bloom),
    ("evis_gore.nif", build_evis_gore),
    ("evis_dash.nif", build_evis_dash),
    ("evis_dust.nif", build_evis_dust),
    ("evis_step.nif", build_evis_step),
    ("evis_burst.nif", build_evis_burst),
    *((f"evis_ghost_{grip}_{cut}.nif", lambda grip=grip, cut=cut: build_evis_ghost(grip, cut)) for grip in EVIS_STANCES for cut in range(4)),
    ("evis_zone.nif", build_evis_zone),
    ("glory_ready.nif", build_glory_ready),
    ("shadow_slash.nif", build_shadow_slash),
    ("echo_slash.nif", build_echo_slash),
    ("remnant_mana.nif", build_remnant_mana),
    ("remnant_night.nif", build_remnant_night),
    ("scrap_plates.nif", build_scrap_plates),
    ("rage_aura.nif", build_rage_aura),
    ("avatar_flame.nif", build_avatar_flame),
    ("avatar_rise.nif", build_avatar_rise),
    ("ember_coat.nif", build_ember_coat),
    ("drenched.nif", build_drenched),
    ("vine_over.nif", build_vine_over),
    ("wind_stage.nif", build_wind_stage),
    ("ghost_stage.nif", build_ghost_stage),
    ("living_bomb.nif", build_living_bomb),
    ("mirage_archer.nif", build_mirage_archer),
    ("mirage_shot.nif", build_mirage_shot),
    ("oil_pool.nif", build_oil_pool),
    ("oil_splash.nif", build_oil_splash),
    ("oil_coat.nif", build_oil_coat),
    ("whisper_link.nif", build_whisper_link),
    ("stance_ring.nif", build_stance_ring),
    ("stance_ring_blood.nif", lambda: build_stance_ring(True)),
    ("vortex_blade.nif", build_vortex_blade),
    ("frost_nock.nif", build_frost_nock),
    ("spend_frenzy.nif", lambda: build_spend("Frenzy")),
    ("spend_endurance.nif", lambda: build_spend("Endurance")),
    ("spend_power.nif", lambda: build_spend("Power")),
    ("spend_fire.nif", lambda: build_spend("Fire")),
    ("spend_cold.nif", lambda: build_spend("Cold")),
    ("spend_lightning.nif", lambda: build_spend("Lightning")),
    ("sign_parry.nif", lambda: build_sign("Parry")),
    ("sign_cull.nif", lambda: build_sign("Cull")),
    ("sign_sense.nif", lambda: build_sign("Sense")),
    ("sign_grasp.nif", lambda: build_sign("Grasp")),
    ("sign_prey.nif", lambda: build_sign("Prey")),
    ("arc_surge_a.nif", lambda: build_arc_surge(5)),
    ("arc_surge_b.nif", lambda: build_arc_surge(18)),
    ("ball_lightning.nif", build_ball_lightning),
    ("spark_proj.nif", build_spark_proj),
    ("ice_nova.nif", build_ice_nova),
    ("fireball_proj.nif", build_fireball_proj),
    ("fireball_infused.nif", lambda: build_fireball_proj(True)),
    ("firebolt_proj.nif", build_firebolt_proj),
    *((f"fireball_burst{blast}.nif", partial(build_fireball_burst, blast)) for blast in BLASTS),
    ("fireball_hand.nif", build_fireball_hand),
    ("fireball_feet.nif", build_fireball_feet),
    ("fireball_charge.nif", build_fireball_charge),
    ("firebolt_hit.nif", build_firebolt_hit),
    ("fireball_fizzle.nif", build_fireball_fizzle),
    ("fire_burst.nif", build_fire_burst),
    ("shock_burst.nif", build_shock_burst),
    ("slam_burst.nif", build_slam_burst),
    ("arc_bolt.nif", lambda: build_arc_beam(3)),
    ("arc_bolt_b.nif", lambda: build_arc_beam(8)),
    ("arc_bolt_c.nif", lambda: build_arc_beam(17)),
    ("arc_hit.nif", build_arc_hit),
    ("frost_bolt.nif", build_frost_bolt),
    ("frost_burst.nif", build_frost_burst),
    ("frost_crust.nif", build_frost_crust),
    ("ice_rubble.nif", build_ice_rubble),
    ("dart_puff.nif", build_dart_puff),
    ("wall_break.nif", build_wall_break),
    ("comet_fall.nif", build_comet_fall),
    ("comet_surge.nif", build_comet_surge),
    ("comet_charge.nif", build_comet_charge),
    ("comet_hand.nif", build_comet_hand),
    ("comet_burst.nif", build_comet_burst),
    ("storm_orb.nif", build_storm_orb),
    ("storm_ground.nif", build_storm_ground),
    ("vine.nif", build_vine),
    ("vine_bind.nif", build_vine_bind),
    ("vine_bind_b.nif", lambda: build_vine_bind(1)),
    ("vine_bind_c.nif", lambda: build_vine_bind(2)),
    ("rend_blades.nif", build_rend_blades),
    ("buried_blade.nif", build_buried_blade),
    ("rend_crack.nif", build_rend_crack),
    ("mana_tempest.nif", build_mana_tempest),
    ("tornado.nif", build_tornado),
    ("contagion.nif", build_contagion),
    ("earth_burst.nif", build_earth_burst),
    ("shock_ring.nif", build_shock_ring),
    ("fire_cry.nif", build_fire_cry),
    ("ember_rock.nif", build_ember_rock),
    ("fire_streak.nif", build_fire_streak),
    ("snipe_draw.nif", build_snipe_draw),
    ("breaker_hit.nif", build_breaker_hit),
    ("armour_shatter.nif", build_armour_shatter),
    ("comet_fall_fire.nif", lambda: build_comet_fall(burning=True)),
    ("frost_streak.nif", lambda: build_fire_streak(cold=True)),
    ("tornado_fire.nif", lambda: build_tornado_element(False)),
    ("tornado_cold.nif", lambda: build_tornado_element(True)),
    ("rainfall.nif", build_rainfall),
    ("conflux_fire.nif", lambda: build_conflux("Fire")),
    ("conflux_cold.nif", lambda: build_conflux("Cold")),
    ("conflux_lightning.nif", lambda: build_conflux("Lightning")),
    ("ice_wall_a.nif", lambda: build_ice_wall(3)),
    ("ice_wall_b.nif", lambda: build_ice_wall(11)),
    ("ice_wall_c.nif", lambda: build_ice_wall(26)),
    ("frost_dart.nif", build_frost_dart),
    ("arrow_rain.nif", build_arrow_rain),
    ("hailstorm.nif", build_hailstorm),
    ("arrow_volley.nif", lambda: build_volley(ice=False)),
    ("hail_volley.nif", lambda: build_volley(ice=True)),
    ("sky_bolt.nif", build_sky_bolt),
    ("bolt_impact.nif", build_bolt_impact),
    ("storm_spark.nif", build_storm_spark),
    ("storm_charge.nif", build_storm_charge),
    ("arrow_streak_lightning.nif", lambda: build_arrow_streak("lightning")),
    ("arrow_streak_cold.nif", lambda: build_arrow_streak("cold")),
    ("arrow_streak_poison.nif", lambda: build_arrow_streak("poison")),
    ("bolt_streak.nif", build_bolt_streak),
    ("bolt_launch.nif", build_bolt_launch),
    ("ice_puff.nif", build_ice_puff),
    ("poison_burst.nif", build_poison_burst),
    ("poison_ring.nif", build_poison_ring),
    ("ice_after.nif", build_ice_after),
    ("fire_smoke.nif", build_fire_smoke),
    ("fire_embers.nif", build_fire_embers),
    *((f"fireball_smoke{blast}.nif", partial(build_fireball_smoke, blast)) for blast in BLASTS),
    ("fireball_embers.nif", lambda: build_fire_embers(True)),
    ("frost_after.nif", build_frost_after),
    ("slam_after.nif", build_slam_after),
    ("storm_scar.nif", build_storm_scar),
    ("herald_ice.nif", build_herald_ice),
    ("herald_ash.nif", build_herald_ash),
    ("plague_stream.nif", build_plague_stream),
    ("plague_splash.nif", build_plague_splash),
    ("aura_silver.nif", lambda: build_aura_on("silver")),
    ("aura_blue.nif", lambda: build_aura_on("blue")),
    ("aura_cold.nif", lambda: build_aura_on("cold")),
    ("aura_fire.nif", lambda: build_aura_on("fire")),
    ("aura_lightning.nif", lambda: build_aura_on("lightning")),
    ("aura_green.nif", lambda: build_aura_on("green")),
    ("aura_plague.nif", lambda: build_aura_on("plague")),
    ("aura_gold.nif", lambda: build_aura_on("gold")),
    ("aura_elemental.nif", lambda: build_aura_on("elemental")),
    ("aura_blood.nif", lambda: build_aura_on("blood")),
    ("meta_flash.nif", build_meta_flash),
    ("iron_shards.nif", build_iron_shards),
    ("iron_nova.nif", build_iron_nova),
    ("arctic_shards.nif", build_arctic_shards),
    ("arctic_burst.nif", build_arctic_burst),
    ("renewal.nif", build_renewal),
    ("banner_plant.nif", build_banner_plant),
    ("banner_pole.nif", build_banner_pole),
    ("banner_ground.nif", build_banner_ground),
    *((f"banner_{part}_{kind.lower()}.nif", lambda build=build, kind=kind: build(kind)) for kind in ("Defiance", "Dread")
      for part, build in (("plant", build_banner_plant), ("pole", build_banner_pole), ("ground", build_banner_ground))),
    ("mark_sigil.nif", build_mark_sigil),
    ("mark_burst.nif", build_mark_burst),
    ("offering_raise.nif", build_offering_raise),
    ("offering_spike.nif", build_offering_spike),
    ("ravenous_swarm.nif", build_ravenous_swarm),
    ("skeletal_storm_mage.nif", build_skeletal_storm_mage),
    ("pounce_wolf.nif", build_pounce_wolf),
    ("pounce_spirit.nif", build_pounce_spirit),
    ("wolf_rise.nif", build_wolf_rise),
    ("pain_offering_spike.nif", build_pain_offering_spike),
    ("forge_hammer.nif", build_forge_hammer),
    ("earthen_pillar.nif", build_earthen_pillar),
    ("offering_break.nif", build_offering_break),
    ("offering_aura.nif", build_offering_aura),
    ("tailwind.nif", build_tailwind),
    ("fragment_shot.nif", build_fragment_shot),
    ("fragment_shatter.nif", build_fragment_shatter),
    ("cyclone_wind.nif", build_cyclone_wind),
    ("cyclone_steel.nif", lambda: build_cyclone_trail("steel")),
    ("cyclone_steel_low.nif", lambda: build_cyclone_low("steel")),
    ("cyclone_fire.nif", lambda: build_cyclone_trail("fire")),
    ("cyclone_fire_low.nif", lambda: build_cyclone_low("fire")),
    ("cyclone_cold.nif", lambda: build_cyclone_trail("cold")),
    ("cyclone_cold_low.nif", lambda: build_cyclone_low("cold")),
    ("cyclone_lightning.nif", lambda: build_cyclone_trail("lightning")),
    ("cyclone_lightning_low.nif", lambda: build_cyclone_low("lightning")),
    ("cyclone_wind_end.nif", lambda: build_cyclone_wind(True)),
    ("cyclone_steel_end.nif", lambda: build_cyclone_trail("steel", True)),
    ("cyclone_steel_low_end.nif", lambda: build_cyclone_low("steel", True)),
    ("cyclone_fire_end.nif", lambda: build_cyclone_trail("fire", True)),
    ("cyclone_fire_low_end.nif", lambda: build_cyclone_low("fire", True)),
    ("cyclone_cold_end.nif", lambda: build_cyclone_trail("cold", True)),
    ("cyclone_cold_low_end.nif", lambda: build_cyclone_low("cold", True)),
    ("cyclone_lightning_end.nif", lambda: build_cyclone_trail("lightning", True)),
    ("cyclone_lightning_low_end.nif", lambda: build_cyclone_low("lightning", True)),
    ("remnant_fire.nif", lambda: build_remnant("Fire")),
    ("remnant_cold.nif", lambda: build_remnant("Cold")),
    ("remnant_lightning.nif", lambda: build_remnant("Lightning")),
    ("ground_ignited.nif", build_ignited_ground),
    ("ground_chilled.nif", build_chilled_ground),
    ("snap_fire.nif", lambda: build_snap("Fire")),
    ("snap_cold.nif", lambda: build_snap("Cold")),
    ("snap_lightning.nif", lambda: build_snap("Lightning")),
    ("infused_spark.nif", build_infused_spark),
    ("infused_ball.nif", build_infused_ball),
    ("lodged_dart.nif", build_lodged_dart),
    ("eviscerate.nif", build_eviscerate),
    ("engage_riposte.nif", build_engage_riposte),
    ("sand_disc.nif", build_sand_disc),
    ("sand_burst.nif", build_sand_burst),
    ("shock_awe.nif", build_shock_awe),
    ("rend_dash.nif", build_rend_dash),
    ("herald_blood.nif", build_herald_blood),
    ("smoke_screen.nif", build_smoke_screen),
    ("smoke_cloak.nif", build_smoke_cloak),
    ("eclipse_on.nif", build_eclipse_on),
    ("eclipse_sun.nif", build_eclipse_sun),
    ("whirling_daggers.nif", build_whirling_daggers),
    ("dagger_dash.nif", build_dagger_dash),
    ("leap_launch.nif", build_leap_launch),
    ("leap_land.nif", build_leap_land),
    ("intimidate.nif", build_intimidate),
    ("barrage_ready.nif", build_barrage_ready),
    ("gas_cloud.nif", build_gas_cloud),
    ("gas_burst.nif", build_gas_burst),
    ("snipe_ready.nif", build_snipe_ready),
    ("snipe_burst.nif", build_snipe_burst),
    ("ice_mark.nif", build_ice_mark),
    ("ice_mark_burst.nif", build_ice_mark_burst),
    ("frost_bomb.nif", build_frost_bomb),
    ("frost_pulse.nif", build_frost_pulse),
    ("frost_bomb_burst.nif", build_frost_bomb_burst),
    ("weakness_circle.nif", build_weakness_circle),
    ("despair_circle.nif", build_despair_circle),
    ("weakness_hit.nif", lambda: build_curse_hit("WeaknessHit", (EMBER, (0.36, 0.52, 1.0), (0.52, 0.34, 1.0)), (0.22, 0.17, 0.24))),
    ("despair_hit.nif", lambda: build_curse_hit("DespairHit", ((0.40, 0.20, 1.0), (0.62, 0.24, 1.0), (0.34, 0.26, 1.0)), (0.13, 0.08, 0.24))),
    ("wind_dance.nif", build_wind_dance),
    ("ghost_dance.nif", build_ghost_dance),
)


def generate_all(out_dir: Path) -> list[Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for filename, fn in ALL_BUILDERS:
        dest = out_dir / filename
        dest.write_bytes(fn())
        written.append(dest)
    return written


def timing_mismatches() -> list[str]:
    """The runtime starts some models a fixed time before the hit, so the headers and the models have to agree."""
    core = Path(__file__).resolve().parents[2] / "plugin/src/core"
    wrong = []
    for name, field, expected in (("ArrowRain.h", "fallSec", [RAIN_FALL_SEC, HAIL_FALL_SEC]), ("StormCharge.h", "kStormChargeSec", [STORM_CHARGE_SEC]),
                                  ("CycloneShow.h", "kCycloneFadeSec", [CYCLONE_FADE_SEC]),
                                  *(("Linger.h", field, [seconds]) for field, seconds in AFTER_SEC.items()),
                                  ("BuffShow.h", "kMarkFall", [MARK_FALL]), ("BuffShow.h", "kFireballTrail", [FIREBALL_TRAIL]), ("BuffShow.h", "kFireballBody", [FIREBALL_BODY]), *(("BuffShow.h", field, [seconds]) for field, seconds in SHOW_SEC.items())):
        found = [float(value) for value in re.findall(rf"\b{field} = ([0-9.]+)f?;", (core / name).read_text(encoding="utf-8"))]
        if found != expected:
            wrong.append(f"{name} {field} {found} != {expected}")
    return wrong


def main() -> int:
    parser = argparse.ArgumentParser(description="Build procedural SkyrimPoE VFX NIFs.")
    parser.add_argument("--out-dir", type=Path, default=Path("data/vfx"))
    parser.add_argument("--check", action="store_true", help="Fail if files differ from generated output.")
    args = parser.parse_args()

    expected = {name: fn() for name, fn in ALL_BUILDERS}
    if args.check:
        mismatches = timing_mismatches()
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
