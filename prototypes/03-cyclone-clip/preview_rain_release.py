"""Render the authored release HKX on the local Skyrim test rig."""

import argparse
from pathlib import Path
import sys
import tempfile

import numpy as np

from gen_rain_release import contract, convert
from hkxanim import Animation, Skeleton, qrot


def weapon_outline(node, position, rotation, right_hand, crossbow, drawn):
    def points(local):
        return np.array([position[node] + qrot(rotation[node], p) for p in local])

    if crossbow:
        return (
            points([(0, -8, 2), (0, 30, 2)]),
            points([(-18, 16, 2), (0, 20, 2), (18, 16, 2)]),
            points([(-18, 16, 2), (18, 16, 2)]),
        )
    tips = points([(0, -7, -34), (0, 0, -24), (0, 0, 24), (0, -7, 34)])
    string_middle = right_hand if drawn else (tips[0] + tips[-1]) * 0.5
    return tips, np.array([tips[0], string_middle, tips[-1]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("clip", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--motion-gen", type=Path, required=True)
    parser.add_argument("--hkxc", type=Path, required=True)
    args = parser.parse_args()
    sys.path.append(str(args.motion_gen))
    import qa_render
    from skin import SkinMesh

    with tempfile.TemporaryDirectory(dir=args.out.parent) as scratch:
        xml = Path(scratch) / "release.xml"
        convert(args.hkxc, args.clip, xml, "xml")
        _, _, annotations, release = contract(xml.read_text(encoding="ascii"))
        clip = Animation.load_interleaved(xml)
    crossbow = "crossbow" in args.clip.stem
    sk = Skeleton(args.motion_gen / "data/skeleton.xml")
    mesh = SkinMesh(sk)
    qa_render.SWORDS = {}
    views = ("right", "3/4")
    if crossbow:
        attach = next(time for time, name in annotations if name == "arrowAttach")
        steps = [("Ready", 0), ("Release", release), ("Recoil", release + 0.067),
                 ("Attach", attach), ("Reload", release + 1.167), ("Recover", clip.duration)]
    else:
        steps = [("Ready", 0), ("Release", release), ("Follow-through", release + 0.1),
                 ("Lower", release + 0.4), ("Recover", clip.duration)]
    fig, axes = qa_render.plt.subplots(len(views), len(steps), figsize=(2 * len(steps), 5))
    for column, (label, time) in enumerate(steps):
        frame = round(time / clip.duration * (clip.nframes - 1))
        verts, points, rotations = mesh.pose(clip.t[frame], clip.q[frame])
        node = sk.index["Weapon" if crossbow else "Shield"]
        lines = weapon_outline(node, points, rotations, points[sk.idx("R Hand")], crossbow,
                               time <= release)
        for row, view in enumerate(views):
            axes_item = axes[row, column]
            qa_render.draw(axes_item, mesh, verts, points, rotations, view,
                           center=np.array([0, 8, 72]), half=77, sk=sk)
            right, up, _ = qa_render.basis(*qa_render.VIEWS[view])
            for line in lines:
                axes_item.plot(line @ right, line @ up, color="#356F93", linewidth=1.2)
            if row == 0:
                axes_item.set_title(f"{label} • {time:.2f}s", fontsize=9)
    fig.suptitle(f"{args.clip.stem} • procedural pose and weapon guide")
    fig.tight_layout()
    fig.savefig(args.out, dpi=110)


if __name__ == "__main__":
    main()
