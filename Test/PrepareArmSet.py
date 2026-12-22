"""Prepare Genesis 9 arm targets for a privately imported figure."""
import argparse
import gzip
import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation


def read(path):
    data = path.read_bytes()
    return json.loads(gzip.decompress(data) if data.startswith(b"\x1f\x8b") else data)


def prepare(base, reference, lowered=False):
    bones = {f"{side}_{joint}" for side in "lr" for joint in ("shoulder", "upperarm", "forearm")}
    bases = {}
    for node in read(base / "Genesis9.dsf")["node_library"]:
        if node["id"] in bones:
            xyz = [axis["value"] for axis in node["orientation"]]
            bases[node["id"]] = Rotation.from_euler("xyz", xyz, degrees=True).as_quat().tolist()
    if set(bases) != bones:
        raise ValueError("Missing arm bones")

    daz = np.asarray(read(reference))[:, [0, 2, 1]]
    if daz.shape != (25182, 3) or not np.isfinite(daz).all():
        raise ValueError("Expected 25,182 Genesis 9 base positions in Daz order")
    targets = {}
    for side, sign, reverse in (("l", "p", "n"), ("r", "n", "p")):
        stems = (f"shoulder_z55{sign}", f"upperarm_z90{sign}", f"upperarm_y110{reverse}",
                     f"upperarm_y110{reverse}_z90{sign}", f"forearm_y75{reverse}", f"forearm_y135{reverse}")
        if lowered:
            stems = (f"upperarm_z40{reverse}", f"upperarm_y110{reverse}_z40{reverse}")
        for stem in stems:
            name = f"body_cbs_{stem}_{side}"
            source = base / "Morphs" / "Daz 3D" / "Base Correctives" / (name + ".dsf")
            mod, = read(source)["modifier_library"]
            if mod["id"] != name:
                raise ValueError(f"Unexpected modifier in {source}")
            deltas = np.array(mod["morph"]["deltas"]["values"])
            ids = deltas[:, 0].astype(int)
            if not np.all((0 <= ids) & (ids < len(daz))) or len(set(ids)) != len(ids):
                raise ValueError(f"Invalid source indices for {name}")
            targets[name] = [[int(j), *xyz, *delta] for j, xyz, delta in
                             zip(ids, daz[ids].tolist(), deltas[:, [1, 3, 2]].tolist())]
    return dict(bases=bases, targets=targets)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--lowered", action="store_true", help="Only the four additional arm-down shapes")
    args = parser.parse_args()
    args.destination.write_text(json.dumps(prepare(args.base, args.reference, args.lowered)), encoding="utf-8")
