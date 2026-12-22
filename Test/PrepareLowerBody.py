"""Prepare native Genesis 9 torso and leg lengths and the lower-body correctives."""
import argparse
import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

from CompareArmPoses import read

BONES = ["pelvis","spine1","spine2","spine3"] + [
    side + "_" + part for side in "lr" for part in ("thigh","shin","foot","toes")]


def prepare(base, reference):
    library = base / "Morphs"
    correctives = library / "Daz 3D" / "Base Correctives"
    bases = {}
    for node in read(base / "Genesis9.dsf")["node_library"]:
        if node["id"] in BONES:
            expected = "ZYX" if node["id"].endswith(("foot","toes")) else "YZX"
            assert node["rotation_order"] == expected
            bases[node["id"]] = Rotation.from_euler("xyz", [a["value"] for a in node["orientation"]],
                                                    degrees=True).as_quat().tolist()
    assert set(bases) == set(BONES)
    positions = np.array(read(reference))[:, [0,2,1]]
    assert positions.shape == (25182,3)
    targets = {}
    channels = {}
    lift = None
    for part in ("Legs","Torso"):
        name = f"body_bs_Proportion{part}Length"
        path, = library.rglob(name + ".dsf")
        mod, = read(path)["modifier_library"]
        assert mod["id"] == name
        centers = {}
        for formula in mod["formulas"]:
            target = formula["output"].split("#")[-1]
            bone, prop = target.split("?")
            source, factor, op = formula["operations"]
            assert source["url"].endswith("#" + name + "?value") and op["op"] == "mult"
            if prop.startswith("end_point/"):
                continue
            if target == "hip?translation/y":
                assert part == "Legs" and lift is None
                lift = factor["val"]
                continue
            assert prop.startswith("center_point/")
            vector = centers.setdefault(bone, [0.,0.,0.])
            vector["xzy".index(prop[-1])] = factor["val"]
        channels[part] = centers
        targets[name] = mod
    assert lift is not None
    for path in sorted(correctives.glob("body_cbs_*.dsf")):
        if path.stem.split("_")[2] in ("pelvis","spine1","spine2","spine3","thigh","shin","foot","toes"):
            mod, = read(path)["modifier_library"]
            assert mod["id"] == path.stem
            targets[path.stem] = mod
    result = {}
    for name, mod in targets.items():
        deltas = np.array(mod["morph"]["deltas"]["values"])
        ids = deltas[:,0].astype(int)
        assert np.all((0 <= ids) & (ids < len(positions))) and len(set(ids)) == len(ids)
        result[name] = [[int(i),*p,*delta] for i,p,delta in
                        zip(ids, positions[ids].tolist(), deltas[:,[1,3,2]].tolist())]
    return dict(targets=result, bases=bases, lift=lift, **channels)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base",type=Path)
    parser.add_argument("reference",type=Path)
    parser.add_argument("output",type=Path)
    args = parser.parse_args()
    args.output.write_text(json.dumps(prepare(args.base,args.reference)),encoding="utf-8")
