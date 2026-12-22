"""Audit continuous 30 Hz UE GPU readbacks against the Daz timeline."""
import json
import argparse
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from CompareArmPoses import JOINTS, WIDTHS, distance, read, stats


def surface(folder, frame):
    vertices = np.fromfile(folder / f"{frame}.bin", "<f4").reshape(-1, 3)
    assert vertices.shape == (27092, 3) and np.isfinite(vertices).all()
    return vertices[:, [0, 2, 1]].astype(float)


def audit(folder, label, count):
    rest = np.array(read(folder / "arm_0_0.json"))
    distances, mapping = cKDTree(surface(folder / label / "0", 0)).query(rest)
    assert rest.shape == (4154, 3) and len(set(mapping)) == 4154 and distances.max() < .001, distances.max()
    all_rows = []
    for wi in range(count):
        ref = read(folder / f"refs_{wi}.json")
        playback = folder / label / str(wi)
        run = read(playback / "samples.json")
        assert len(ref) == len(run) == 181
        rows = []
        last_ref = last_ue = None
        for f, (d, u) in enumerate(zip(ref, run)):
            assert f == u["f"] == d["f"] and d["wi"] == wi
            assert u["w"] == d["w"] == list(WIDTHS[wi])
            assert abs(u["time"] - f/30) < .0001
            if f:
                assert abs(u["time"] - run[f-1]["time"] - 1/30) < .00001
            assert d["c"].keys() <= u["c"].keys() and len(u["c"]) == 12
            weights = {k: abs(d["c"].get(k, 0) - v) for k, v in u["c"].items()}
            joints = {k: float(distance(d["j"][k], u["j"][k])) for k in JOINTS}
            daz = np.array(read(folder / f"arm_{wi}_{f}.json"))
            assert daz.shape == rest.shape and np.isfinite(daz).all()
            ue = surface(playback, f)[mapping]
            errors = distance(daz, ue)
            # Compare displacement over one frame to catch changes in timing.
            step = 0 if not f else float(distance(daz-last_ref, ue-last_ue).max())
            rows.append(dict(frame=f, joints=joints, weights=weights, surface=stats(errors),
                             step=step, vertex=int(errors.argmax())))
            last_ref, last_ue = daz, ue
        all_rows.append(rows)
        columns = np.array([[max(r["joints"].values()), max(r["weights"].values()),
                             r["surface"]["p95"], r["surface"]["max"], r["step"]] for r in rows])
        print(label, wi, "peaks", columns.max(0).round(6), "frames", columns.argmax(0), flush=True)
    (folder / label / "metrics.json").write_text(json.dumps(all_rows), encoding="utf-8")
    return all_rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("label", help="Subfolder containing the UE captures")
    parser.add_argument("--count", type=int, choices=range(1, 8), default=7)
    parser.add_argument("--report-only", action="store_true", help="Measure the sparse or pre-fix control")
    args = parser.parse_args()
    runs = audit(args.folder, args.label, args.count)
    if not args.report_only:
        for run in runs:
            assert max(max(r["joints"].values()) for r in run) < .05
            assert max(max(r["weights"].values()) for r in run) < .0001
            assert max(r["surface"]["max"] for r in run) < 1.
            assert max(r["step"] for r in run) < .3
