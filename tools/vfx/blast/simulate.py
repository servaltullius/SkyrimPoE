"""Burn the fireball's blast: a gas simulation in Blender (Mantaflow), written out as one npz per frame.

    blender -b --factory-startup -P simulate.py -- <work folder> <seed>

Every seed throws the gas another way. The sheets in data/vfx come from seeds 9 and 23.
One unit is 100 game units (the radius the burst model is built for), 60 frames a second. The grids keep the axes of Blender:
x to the right, y away from the viewer, z up. draw.py turns them into pictures.
"""
import math
import random
import shutil
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
import openvdb
from mathutils import Vector, noise

FRAMES, CELLS = 80, 176
SIZE, UP = 6.6, 0.6                     # Edge of the simulated cube, and how far its middle is above the blast.
LUMPS, JETS = 110, 14                   # Lumps of burning fuel thrown out every way, and the faster ones that break the round outline.
NEAR, FAR, REACH = 0.45, 1.05, 1.35     # How far the lumps and the jets get before the air stops them.
STOP = 0.045                            # How fast it stops them, in seconds.
FEED = 0.085                            # How long a lump gives off fuel.
WIDE, THIN = 0.20, 0.08                 # Radius of a lump at the start and when it is spent.
KEYS = 12                               # Frames in which the lumps move.


def throw(rng: random.Random, sphere: list[Vector]) -> list[list[tuple]]:
    """Three groups of lumps: (direction, reach, feeding time, size, shape). The groups burn lean, even and rich."""
    def shape() -> list[Vector]:
        # Smooth balls look like a bunch of grapes in the first 0.1 s.
        at = Vector((rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(-50, 50)))
        outer = [v * (1 + 0.65 * (noise.noise(v * 1.3 + at) + 0.6 * noise.noise(v * 3.1 + at))) for v in sphere]
        return outer + [v * 0.5 for v in outer]

    groups: list[list[tuple]] = [[], [], []]
    for i in range(LUMPS):
        z = 1 - 2 * (i + 0.5) / LUMPS
        a, r = i * 2.39996 + rng.uniform(-0.35, 0.35), math.sqrt(1 - z * z)
        reach = rng.uniform(NEAR, FAR) * (0.5 if i % 4 == 3 else 1.0)
        groups[i % 3].append(((math.cos(a) * r, math.sin(a) * r, z * 0.92), reach, FEED * rng.uniform(0.6, 1.5), rng.uniform(0.55, 1.3), shape()))
    for i in range(JETS):
        z, a = rng.uniform(-0.55, 1.0), math.tau * (i + rng.uniform(-0.4, 0.4)) / JETS
        r = math.sqrt(1 - z * z)
        groups[i % 3].append(((math.cos(a) * r, math.sin(a) * r, z * 0.92), REACH * rng.uniform(0.8, 1.1), FEED * rng.uniform(0.7, 1.2), rng.uniform(0.35, 0.6), shape()))
    return groups


def place(lump: tuple, frame: int) -> list[tuple[float, float, float]]:
    way, reach, feed, size, shape = lump
    t = max(0.0, (frame - 1) / 60.0)
    go = reach * (1 - math.exp(-t / STOP))
    size *= (WIDE + (THIN - WIDE) * min(1.0, t / feed)) * (1.0 if t <= feed else 0.02)  # A spent lump shrinks below a cell of the grid.
    return [(way[0] * go + v.x * size, way[1] * go + v.y * size, way[2] * go + 0.15 * t + v.z * size) for v in shape]


def curves_of(action):
    if hasattr(action, "fcurves"):
        return list(action.fcurves)
    return [c for layer in action.layers for strip in layer.strips for bag in strip.channelbags for c in bag.fcurves]


def set_up(cache: Path, seed: int):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps, scene.frame_start, scene.frame_end = 60, 1, FRAMES
    bpy.ops.mesh.primitive_cube_add(size=SIZE, location=(0, 0, UP))
    box = bpy.context.object
    fluid = box.modifiers.new("Fluid", "FLUID")
    fluid.fluid_type = "DOMAIN"
    d = fluid.domain_settings
    d.domain_type, d.resolution_max = "GAS", CELLS
    d.cache_directory, d.cache_type, d.cache_data_format = str(cache), "ALL", "OPENVDB"
    d.cache_frame_start, d.cache_frame_end = 1, FRAMES
    d.use_adaptive_timesteps, d.timesteps_min, d.timesteps_max, d.cfl_condition = True, 1, 4, 4
    d.alpha, d.beta, d.vorticity = -0.06, 1.5, 0.2
    d.burning_rate, d.flame_smoke, d.flame_vorticity, d.flame_ignition, d.flame_max_temp = 1.05, 5.0, 0.7, 1.3, 3.2
    for side in ("front", "back", "left", "right", "top", "bottom"):
        setattr(d, f"use_collision_border_{side}", False)

    ball = bmesh.new()
    bmesh.ops.create_icosphere(ball, subdivisions=2, radius=1.0)
    sphere, faces = [v.co.copy() for v in ball.verts], [[v.index for v in f.verts] for f in ball.faces]
    # Gas comes off the skin of a lump and of a smaller one inside it. Asking Mantaflow for what is inside a mesh leaks fuel in
    # straight lines wherever its test ray grazes an outline.
    faces += [[i + len(sphere) for i in f] for f in faces]
    ball.free()
    # One mesh per group, its movement in shape keys: a fluid source per lump would cost minutes a frame.
    for g, lumps in enumerate(throw(random.Random(seed), sphere)):
        mesh = bpy.data.meshes.new(f"Lumps{g}")
        mesh.from_pydata([p for lump in lumps for p in place(lump, 0)], [], [[i + k * 2 * len(sphere) for i in f] for k in range(len(lumps)) for f in faces])
        source = bpy.data.objects.new(f"Lumps{g}", mesh)
        scene.collection.objects.link(source)
        source.shape_key_add(name="Basis")
        for frame in range(1, KEYS + 1):
            key = source.shape_key_add(name=f"k{frame}")
            key.data.foreach_set("co", [x for lump in lumps for p in place(lump, frame) for x in p])
            for at, value in ((frame - 1, 0.0), (frame, 1.0), (frame + 1, 0.0 if frame < KEYS else 1.0)):
                key.value = value
                key.keyframe_insert("value", frame=at)
        for curve in curves_of(mesh.shape_keys.animation_data.action):
            for point in curve.keyframe_points:
                point.interpolation = "LINEAR"
        fluid = source.modifiers.new("Fluid", "FLUID")
        fluid.fluid_type = "FLOW"
        flow = fluid.flow_settings
        flow.flow_type, flow.flow_behavior, flow.flow_source = "BOTH", "INFLOW", "MESH"
        flow.fuel_amount, flow.temperature, flow.density = 1.6 * (0.45, 1.0, 1.55)[g], 2.2, 0.35
        flow.subframes, flow.surface_distance, flow.volume_density = 4, 2.6, 0.0
        flow.use_initial_velocity, flow.velocity_factor, flow.velocity_normal = True, 1.0, 0.0
        for frame, on in ((0, False), (1, True), (int(FEED * 1.5 * 60) + 2, False)):
            flow.use_inflow = on
            flow.keyframe_insert("use_inflow", frame=frame)
    return scene, box


def unpack(cache: Path, grids: Path) -> None:
    """Keep density, flame and temperature of the cells that hold gas. lo and hi are where the first and the last cell are, from the middle of the blast."""
    home = np.array([-SIZE / 2, -SIZE / 2, UP - SIZE / 2])  # The grids start at the corner of the cube.
    for path in sorted((cache / "data").glob("*.vdb")):
        found = {grid.name: grid for grid in openvdb.readAll(str(path))[0]}
        boxes = [found[k].evalActiveVoxelBoundingBox() for k in ("density", "flame") if k in found and found[k].activeVoxelCount()]
        if not boxes:
            continue
        lo, hi = np.min([b[0] for b in boxes], 0), np.max([b[1] for b in boxes], 0)
        out = {}
        for name in ("density", "flame", "temperature"):
            cells = np.zeros(tuple(hi - lo + 1), np.float32)
            if name in found:
                found[name].copyToArray(cells, ijk=tuple(int(x) for x in lo))
            out[name] = cells.astype(np.float16)
        to_world = found["density"].transform.indexToWorld
        np.savez(grids / f"{int(path.stem.split('_')[-1]):04d}.npz", lo=np.array(to_world(tuple(map(float, lo)))) + home, hi=np.array(to_world(tuple(map(float, hi)))) + home, **out)


def main() -> None:
    folder, seed = sys.argv[sys.argv.index("--") + 1:][:2]
    seed = int(seed)  # Before anything is deleted.
    work = Path(folder).resolve()
    cache, grids = work / "cache", work / "grids"
    if (cache.exists() or grids.exists()) and not (work / "blast.blend").is_file():
        raise SystemExit(f"{work} already holds a cache or grids folder that this script did not make")
    for old in (cache, grids):
        if old.exists():
            shutil.rmtree(old)
    grids.mkdir(parents=True)
    scene, box = set_up(cache, seed)
    bpy.ops.wm.save_as_mainfile(filepath=str(work / "blast.blend"))  # Mantaflow only writes its cache for a saved file.
    bpy.context.view_layer.objects.active = box
    with bpy.context.temp_override(object=box, active_object=box, selected_objects=[box], scene=scene):
        bpy.ops.fluid.bake_all()
    unpack(cache, grids)
    print("frames", len(list(grids.glob("*.npz"))))


main()
