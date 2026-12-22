"""Audit UE 5.9 Deformer Graph readbacks against the original Daz arm captures."""
import json
import sys
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from CompareArmPoses import JOINTS, POSES, WIDTHS, arm_indices, distance, read, stats


def audit(base, pose, run):
    indices = arm_indices(base)
    reference = read(pose / "checked2.json")
    samples = read(run / "samples.json")
    modes = {"dqJ": "check2", "dq": "off2", "lb": "linearOff", "lbJ": "linear"}

    def daz(mode, key):
        return np.array(read(pose / f"{mode}_{key}.json"))[indices]

    def ue(key):
        raw = np.fromfile(run / f"{key}.bin", "<f4").reshape(-1, 3)
        assert raw.shape == (27092, 3) and np.isfinite(raw).all()
        return raw[:, [0, 2, 1]].astype(float)

    rest = daz("check2", "neutral_0")
    distances, mapping = cKDTree(ue("dqJ_neutral_0")).query(rest)
    print("Max initial error in mm", distances.max()*10, "unique", len(set(mapping)))
    assert distances.max() < .001 and len(set(mapping)) == len(indices)
    rows = []
    for i, sample in enumerate(samples):
        mi, j = divmod(i, 43)
        mode = list(modes)[mi]
        src = reference[j % 42]
        key = f"{src['key']}_{src['wi']}"
        assert sample["key"] == f"{mode}_" + ("reset" if j == 42 else key)
        assert sample["widths"] == src["weights"] == list(WIDTHS[src["wi"]])
        joint = {n: float(distance(sample["bones"][n], src["bones"][n][0])) for n in JOINTS}
        target = src["correctives"] if mode.endswith("J") else {}
        assert target.keys() <= sample["weights"].keys() and len(sample["weights"]) == 12
        error = max(abs(v - target.get(n, 0)) for n, v in sample["weights"].items())
        rendered = ue(sample["key"])[mapping]
        native = daz("check2", key)
        errors = distance(rendered, native)
        same = distance(rendered, daz(modes[mode], key))
        rows.append(dict(mode=mode, pose=src["key"] if j < 42 else "reset", widths=src["weights"],
                         joints_mm=joint, weight_error=error, native_mm=stats(errors),
                         matched_mode_mm=stats(same), peak_vertex=indices[int(errors.argmax())]))
    for mode in modes:
        for name in (*POSES, "reset"):
            part = [r for r in rows if r["mode"] == mode and r["pose"] == name]
            if not part:
                continue
            values = [max(max(r["joints_mm"].values()) for r in part),
                      max(r["weight_error"] for r in part),
                      *(max(r["native_mm"][k] for r in part) for k in ("median","p95","max")),
                      max(r["matched_mode_mm"]["max"] for r in part)]
            print(mode, name, len(part), *[round(v, 6) for v in values])
    assert len(rows) == 172
    (run / "metrics.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
    assert max(max(r["joints_mm"].values()) for r in rows) < .03
    assert max(r["weight_error"] for r in rows) < .001
    assert max(r["native_mm"]["max"] for r in rows if r["mode"] == "dqJ") < 1.
    assert max(r["native_mm"]["max"] for r in rows if r["pose"] == "reset") < .01


if __name__ == "__main__":
    audit(*map(Path, sys.argv[1:]))
