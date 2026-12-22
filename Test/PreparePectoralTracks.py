"""Add the two Genesis 9 pectoral translation channels to a zero-width arm capture."""
import argparse
import json
from pathlib import Path

from CompareArmPoses import read


def tracks(base, samples):
    """Use the native arm capture's clavicle angles. No measured target positions."""
    result = [dict(sample["q"]) for sample in samples]
    for side, index in (("l", 4), ("r", 9)):
        name = f"body_ctrl_pecmovement_{side}"
        source = base / "Morphs" / "Daz 3D" / "Base Correctives" / (name + ".dsf")
        modifier, = read(source)["modifier_library"]
        assert modifier["channel"]["min"] == 0 and modifier["channel"]["max"] == 1
        rules = {rule["output"].split("#")[-1]: rule["operations"] for rule in modifier["formulas"]
                 if rule.get("stage") != "mult"}

        def scalar(target, driver):
            control, factor, operation = rules[target]
            assert control["url"].endswith("#" + driver) and operation["op"] == "mult"
            return factor["val"]

        bone = side + "_pectoral"
        scale = scalar(name + "?value", side + "_shoulder?rotation/z")
        offsets = [scalar(bone + "?translation/" + axis, name + "?value") for axis in "xy"]
        for frame, sample in zip(result, samples):
            assert sample["w"] == [0, 0]
            value = max(0., min(1., sample["angles"][index] * scale))
            frame[bone + "_delta"] = [value * offsets[0], value * offsets[1], 0.]
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("capture", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_text(json.dumps(tracks(args.base, read(args.capture))), encoding="utf-8")
