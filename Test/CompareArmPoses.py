"""Compare posed UE render vertices and joint centres to local Genesis 9 captures."""
import argparse
import gzip
import json
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree


POSES = ("neutral", "elbow", "raise", "turn", "twist", "combined")
WIDTHS = [(0, 0), (0.5, 0), (1, 0), (0, 0.5), (0, 1), (0.5, 0.5), (1, 1)]
JOINTS = [side + "_" + bone for side in ("l", "r")
          for bone in ("shoulder", "upperarm", "forearm", "hand")]


def read(path):
    raw = path.read_bytes()
    return json.loads(gzip.decompress(raw) if raw.startswith(b"\x1f\x8b") else raw)


def arm_indices(base):
    geom = read(base)["geometry_library"][0]
    groups = geom["polygon_groups"]["values"]
    indices = sorted({i for group, material, *face in geom["polylist"]["values"]
                      if groups[group] in JOINTS for i in face})
    assert len(indices) == 4154, "Unexpected Genesis 9 topology"
    return indices


def distance(a, b):
    return 10 * np.linalg.norm(np.subtract(a, b), axis=-1)


def stats(errors):
    return dict(zip(("median", "p95", "max"), np.percentile(errors, [50, 95, 100]).tolist()))


def compare(folder, base):
    daz = read(folder / "checked2.json")
    linear = read(folder / "linearStates.json")
    ue = read(folder / "ue_states.json")
    repeat = read(folder / "reloaded.json")
    assert len(daz) == len(linear) == len(ue) == len(repeat) == len(POSES) * len(WIDTHS)
    assert read(folder / "skin.json") == read(folder / "restored.json")
    indices = arm_indices(base)

    def vertices(prefix, key):
        if prefix in ("ue", "control"):
            # UE component axes to Daz figure axes. All input lengths are cm.
            raw = np.fromfile(folder / f"{prefix}_{key}.bin", "<f4").reshape(-1, 3)
            return raw[:, [0, 2, 1]].astype(float)
        return np.array(read(folder / f"{prefix}_{key}.json"))[indices]

    # Fix correspondence once. Matching again after posing would hide drift.
    mesh = vertices("ue", "neutral_0")
    distances, mapping = cKDTree(mesh).query(vertices("check2", "neutral_0"))
    assert distances.max() < 0.001 and len(set(mapping)) == len(indices)
    rows = []
    for i, (src, alternate, run, reloaded) in enumerate(zip(daz, linear, ue, repeat)):
        pose, wi = divmod(i, len(WIDTHS))
        key = f"{POSES[pose]}_{wi}"
        assert key == run["key"] == reloaded["key"]
        assert src["key"] == alternate["key"] == POSES[pose] and src["wi"] == alternate["wi"] == wi
        assert src["weights"] == alternate["weights"] == run["weights"] == reloaded["weights"] == list(WIDTHS[wi])
        for bone, (_, rotation) in src["bones"].items():
            assert np.allclose(rotation, daz[pose * len(WIDTHS)]["bones"][bone][1], atol=1e-6)
        reference = [src["bones"][bone][0] for bone in JOINTS]
        actual = [run["bones"][bone] for bone in JOINTS]
        control = [reloaded["control"][bone] for bone in JOINTS]
        assert distance(actual, [reloaded["bones"][bone] for bone in JOINTS]).max() < 0.001
        joint_errors = distance(reference, actual)
        assert joint_errors.max() < 0.03, (key, joint_errors)
        source = vertices("check2", key)
        assert distance(source, vertices("daz", key)).max() < 0.001
        render = vertices("ue", key)[mapping]
        surfaces = {
            "daz": stats(distance(render, source)),
            "no_correctives": stats(distance(render, vertices("off2", key))),
            "linear": stats(distance(render, vertices("linear", key))),
            "linear_no_correctives": stats(distance(render, vertices("linearOff", key))),
            "original_ue": stats(distance(vertices("control", key)[mapping], source)),
        }
        rows.append(dict(pose=POSES[pose], widths=WIDTHS[wi], joints_mm=dict(zip(JOINTS, joint_errors.tolist())),
                         original_joint_max_mm=float(distance(reference, control).max()), surfaces_mm=surfaces,
                         correctives=len(src["correctives"])))
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("genesis9_dsf", type=Path)
    args = parser.parse_args()
    rows = compare(args.folder, args.genesis9_dsf)
    (args.folder / "pose_metrics.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
    print("Maxima in mm for each pose across all seven width settings")
    print("pose | joints | old joints | p95 skin | skin | no correctives | linear | linear only | old skin")
    for pose in POSES:
        subset = [r for r in rows if r["pose"] == pose]
        maxima = [max(max(r["joints_mm"].values()) for r in subset),
                  max(r["original_joint_max_mm"] for r in subset),
                  max(r["surfaces_mm"]["daz"]["p95"] for r in subset)]
        maxima.extend(max(r["surfaces_mm"][mode]["max"] for r in subset)
                      for mode in rows[0]["surfaces_mm"])
        print(pose, *[round(value, 4) for value in maxima])
