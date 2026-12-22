"""Audit changing Genesis 9 widths against Daz at identical animation times."""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from AuditMotion import surface
from CompareArmPoses import JOINTS, WIDTHS, distance, read, stats

MODES = ("chest", "shoulders", "together", "opposed", "waves", "steps")
BONES = JOINTS + ["spine3", "spine4", "l_pectoral", "r_pectoral"]


def weights(mode, frame):
    t = frame / 30
    ramp = 1 - abs(t % 2 - 1)
    if mode == "chest":
        return [ramp, 0]
    if mode == "shoulders":
        return [0, ramp]
    if mode == "together":
        return [ramp, ramp]
    if mode == "opposed":
        return [min(1, frame / 15, (180 - frame) / 15) * ramp,
                min(1, frame / 15, (180 - frame) / 15) * (1 - ramp)]
    if mode == "waves":
        return [round(math.sin(math.pi * frame / period)**2, 8) for period in (90, 60)]
    if mode == "steps":
        return [int(13 <= frame < 44 or 83 <= frame < 99 or 132 <= frame < 170),
                int(25 <= frame < 62 or 83 <= frame < 99 or 112 <= frame < 144)]
    raise ValueError(mode)


def curves():
    return [[weights(mode, f) for f in range(181)] for mode in MODES]


def mapped_indices(folder, root):
    rest = np.array(read(folder / "body_0_0.json"))
    dist, ids = cKDTree(surface(root / "play/0", 0)).query(rest)
    assert rest.shape == (5933, 3) and np.isfinite(rest).all()
    assert len(set(ids)) == len(ids) and dist.max() < .001
    return ids


def audit(folder, fixed, root):
    ids = mapped_indices(folder, root)
    angle_control = read(fixed / "refs_0.json")
    results = []
    transitions = []
    for wi, track in enumerate(curves()):
        path = root / "play" / str(wi)
        refs = read(folder / f"refs_{wi}.json")
        playback = read(path / "samples.json")
        check = wi in (4, 5)
        if check:
            other = root / "repeat" / str(wi)
            repeat = read(other / "samples.json")
            assert len(repeat) == 181
        assert len(refs) == len(playback) == len(angle_control) == 181
        rows = []
        prev_daz = prev_ue = None
        for f, (d, u, expected) in enumerate(zip(refs, playback, track)):
            assert d["wi"] == wi and d["f"] == u["f"] == f
            assert np.allclose(d["angles"], angle_control[f]["angles"], atol=1e-5, rtol=0)
            assert np.allclose(d["w"], expected, atol=1e-6, rtol=0)
            assert abs(u["time"] - f/30) < .0001
            if f:
                assert abs(u["time"] - playback[f-1]["time"] - 1/30) < .00001
            assert d["c"].keys() <= u["c"].keys() and len(u["c"]) == 12
            weights = max(abs(d["c"].get(k, 0) - v) for k, v in u["c"].items())
            width_error = float(np.max(np.abs(np.array([u["w"], u["active"]]) - d["w"])))
            joints = {k: float(distance(d["j"][k], u["j"][k])) for k in BONES}
            daz = np.asarray(read(folder / f"body_{wi}_{f}.json"))
            assert daz.shape == (len(ids), 3) and np.isfinite(daz).all()
            ue = surface(path, f)[ids]
            if check:
                assert all(u[k] == repeat[f][k] for k in ("w", "active", "j", "c", "time"))
                assert np.array_equal(ue, surface(other, f)[ids])
            errors = distance(daz, ue)
            step = 0 if not f else float(distance(daz-prev_daz, ue-prev_ue).max())
            rows.append(dict(w=d["w"], joints=joints, jcm=weights, width_error=width_error,
                             arm=stats(errors[:4154]), chest=stats(errors[4154:]),
                             vertex=int(errors.argmax()), step=step))
            if MODES[wi] == "steps" and f and expected != track[f-1]:
                # Isolate a one-frame width delay without shifting the arm animation.
                stale = WIDTHS.index(tuple(track[f-1]))
                stale_daz = np.array(read(fixed / f"arm_{stale}_{f}.json"))
                transitions.append(dict(frame=f, current_max=float(errors[:4154].max()),
                                        stale_max=float(distance(stale_daz, ue[:4154]).max())))
            prev_daz, prev_ue = daz, ue
        results.append(rows)
        columns = np.array([[max(r["joints"].values()), r["width_error"], r["jcm"],
                             r["arm"]["max"], r["chest"]["max"], r["step"]] for r in rows])
        print(MODES[wi], columns.max(0).round(6), columns.argmax(0), flush=True)
    (root / "metrics.json").write_text(json.dumps(dict(runs=results, transitions=transitions)), encoding="utf-8")
    print("Current vs previous width at each switch (mm)", transitions)
    return results, transitions


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("fixed", type=Path)
    parser.add_argument("playback", type=Path)
    parser.add_argument("--report-only", action="store_true", help="Allow the uncorrected controls")
    args = parser.parse_args()
    runs, steps = audit(args.folder, args.fixed, args.playback)
    if not args.report_only:
        assert len(steps) == 10 and all(t["current_max"] < 1 < t["stale_max"] for t in steps)
        for mode, rows in zip(MODES, runs):
            assert max(max(r["joints"].values()) for r in rows) < .01
            assert max(r["width_error"] for r in rows) < .000001
            assert max(r["jcm"] for r in rows) < .0001
            assert max(r["arm"]["max"] for r in rows) < 1
            assert max(r["chest"]["max"] for r in rows) < .5
            assert max(r["step"] for r in rows) < (.2 if mode == "steps" else .1)
