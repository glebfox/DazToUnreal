"""Audit animated Genesis 9 lengths, lower-body joint positions and supporting feet."""
import argparse
import json
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from AuditMotion import surface
from CompareArmPoses import distance, read, stats
from LowerTracks import JOINTS, MODES, curves


def audit(folder, root):
    groups = read(folder / "groups.json")
    rest = np.array(read(folder / "body_0_0.json"))
    dist, ids = cKDTree(surface(root / "play/0", 0)).query(rest)
    assert rest.shape == (10853, 3) and np.isfinite(rest).all()
    assert len(set(ids)) == len(ids) and dist.max() < .001, dist.max()
    regions = {}
    start = 0
    for name, group in groups.items():
        regions[name] = slice(start, start + len(group))
        start += len(group)
    assert start == len(ids) and sum(groups.values(), []) == read(folder / "plan.json")["indices"]
    neutral = read(folder / "refs_0.json")
    active = set()
    results = []
    feet = ("left", "right")
    floor = [rest[regions[k], 1].min() for k in feet]

    def heights(body):
        return [float(10 * (body[regions[k], 1].min() - base)) for k, base in zip(feet, floor)]

    for wi, track in enumerate(curves()):
        path = root / "play" / str(wi)
        refs = read(folder / f"refs_{wi}.json")
        playback = read(path / "samples.json")
        check = wi in (4, 5)
        if check:
            other = root / "repeat" / str(wi)
            repeat = read(other / "samples.json")
            assert len(repeat) == 181
        assert len(refs) == len(playback) == len(neutral) == 181
        rows = []
        prev_daz = prev_ue = None
        for f, (d, u, expected) in enumerate(zip(refs, playback, track)):
            assert d["wi"] == wi and d["f"] == u["f"] == f
            assert np.allclose(d["angles"], neutral[f]["angles"], atol=1e-5, rtol=0)
            assert np.allclose(d["w"], expected, atol=1e-6, rtol=0)
            assert abs(u["time"] - f/30) < .0001
            if f:
                assert abs(u["time"] - playback[f-1]["time"] - 1/30) < .00001
            assert d["c"].keys() <= u["c"].keys() and len(u["c"]) == 35
            active.update(d["c"])
            weights = max(abs(d["c"].get(k, 0) - v) for k, v in u["c"].items())
            shape = float(np.max(np.abs(np.array([u["w"], u["active"]]) - d["w"])))
            joints = {k: float(distance(d["j"][k], u["j"][k])) for k in JOINTS}
            daz = np.asarray(read(folder / f"body_{wi}_{f}.json"))
            assert daz.shape == (len(ids), 3) and np.isfinite(daz).all()
            vertices = surface(path, f)[ids]
            if check:
                assert all(u[k] == repeat[f][k] for k in ("w", "active", "c", "time"))
                # Actor placement is reconstructed by subtracting world positions in cm.
                assert abs(u["lift"] - repeat[f]["lift"]) < 1e-10
                assert all(distance(u["j"][k], repeat[f]["j"][k]) < 1e-8 for k in JOINTS)
                assert np.array_equal(vertices, surface(other, f)[ids])
            ue = vertices + [0., u["lift"], 0.]
            errors = distance(daz, ue)
            step = 0 if not f else float(distance(daz-prev_daz, ue-prev_ue).max())
            rows.append(dict(w=d["w"], joints=joints, jcm=weights, shape=shape, step=step,
                             daz=heights(daz), ue=heights(ue), vertex=int(errors.argmax()),
                             regions={k: stats(errors[s]) for k, s in regions.items()}))
            prev_daz, prev_ue = daz, ue
        results.append(rows)
        print(MODES[wi], "joints", max(max(x["joints"].values()) for x in rows),
              "JCM", max(x["jcm"] for x in rows), "shape", max(x["shape"] for x in rows),
              "step", max(x["step"] for x in rows),
              {k: round(max(x["regions"][k]["max"] for x in rows), 5) for k in regions})
    print("Active correctives", len(active))
    return results


def control(folder, root):
    rest = np.array(read(folder / "body_0_0.json"))
    dist, ids = cKDTree(surface(root / "play/0", 0)).query(rest)
    assert len(set(ids)) == 10853 and dist.max() < .001
    for wi in (0, 4, 5):
        path = root / "play" / str(wi)
        other = root / "off" / str(wi)
        samples = read(other / "samples.json")
        assert len(samples) == 181
        peak = 0.
        for f, u in enumerate(samples):
            if wi:
                assert (path / f"{f}.bin").read_bytes() == (root / "restart" / str(wi) / f"{f}.bin").read_bytes()
            assert not any(u["c"].values()) and abs(u["time"] - f/30) < .0001
            daz = np.asarray(read(folder / f"body_{wi}_{f}.json"))
            ue = surface(other, f)[ids] + [0., u["lift"], 0.]
            peak = max(peak, float(distance(daz, ue).max()))
        print(MODES[wi], "peak without body correctives (mm)", peak)
        assert peak > 5.


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--control", action="store_true")
    args = parser.parse_args()
    output = audit(args.folder, args.root)
    rows = sum(output, [])
    assert max(x["shape"] for x in rows) < 1e-6
    assert max(x["jcm"] for x in rows) < .00002
    assert max(max(x["joints"].values()) for x in rows) < .01
    assert max(x["step"] for x in rows) < .2
    assert max(s["max"] for x in rows for s in x["regions"].values()) < 1.2
    assert max(abs(min(x["ue"]) - min(x["daz"])) for x in rows) < .01
    if args.control:
        control(args.folder, args.root)
    (args.root / "audit.json").write_text(json.dumps(output, allow_nan=False), encoding="utf-8")
