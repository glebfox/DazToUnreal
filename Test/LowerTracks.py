"""Shared input tracks for the Genesis 9 lower body trial."""
import math

MODES = ("reference", "torso", "legs", "together", "waves", "steps")
JOINTS = ["hip", "pelvis", "spine1", "spine2", "spine3", "spine4", "neck1", "head"] + [
    side + "_" + part for side in "lr" for part in ("thigh", "shin", "foot", "toes")]
GROUPS = {"spine": JOINTS[2:6], "pelvis": ["pelvis"], "legs": ["l_thigh","r_thigh","l_shin","r_shin"],
          "left": ["l_foot","l_toes"], "right": ["r_foot","r_toes"]}


def curves():
    tracks = [[] for _ in MODES]
    for f in range(181):
        a = round(math.sin(math.pi*f/60), 7)
        b = round(.4*math.sin(math.pi*f/45), 7)
        c = .4*int(12 <= f < 45 or 75 <= f < 103 or 122 <= f < 152)
        d = int(25 <= f < 58 or 75 <= f < 103 or 137 <= f < 170)
        for t, w in zip(tracks, [(0,0), (a,0), (0,b), (a,.4*a), (a,b), (d,c)]):
            t.append(list(w))
    return tracks


def vertex_groups(geo):
    names = geo["polygon_groups"]["values"]
    result = {}
    seen = set()
    for region, groups in GROUPS.items():
        ids = {i for group, _, *face in geo["polylist"]["values"] if names[group] in groups for i in face}
        result[region] = sorted(ids-seen)
        seen |= ids
    return result


if __name__ == "__main__":
    import argparse
    import json
    from pathlib import Path
    from CompareArmPoses import read

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="Genesis9.dsf")
    parser.add_argument("scene", type=Path, help="Private transfer DUF")
    parser.add_argument("figure", help="Figure label in the scene")
    parser.add_argument("folder", type=Path, help="New capture directory")
    args = parser.parse_args()
    groups = vertex_groups(read(args.base)["geometry_library"][0])
    plan = dict(joints=JOINTS, indices=sum(groups.values(), []), tracks=curves())
    assert len(plan["indices"]) == len(set(plan["indices"])) == 10853
    script = Path(__file__).with_name("LowerMotion.dsa.in").read_text(encoding="utf-8")
    script = script.replace("__PLAN__", json.dumps(plan))
    script = script.replace("__SCENE__", json.dumps(args.scene.resolve(strict=True).as_posix()))
    script = script.replace("__FIGURE__", json.dumps(args.figure))
    script = script.replace("__OUTPUT__", json.dumps(args.folder.resolve().as_posix() + "/"))
    args.folder.mkdir(parents=True, exist_ok=False)
    for name, metadata in (("groups", groups), ("plan", plan)):
        (args.folder / (name + ".json")).write_text(json.dumps(metadata), encoding="utf-8")
    (args.folder / "Capture.dsa").write_text(script, encoding="utf-8")
