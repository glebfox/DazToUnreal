"""Match Daz follower samples against a private UE mesh description in source order."""
import argparse
import json
from pathlib import Path

import numpy as np


def prepare(folder, source, lift):
    rest = np.fromfile(source, '<f4').reshape(-1, 3)
    labels = json.loads((folder / 'matchedLabels.json').read_bytes())

    def points(p, i):
        chunks = sorted(folder.glob(f'matched_{p}_{i}_*.json'), key=lambda f: int(f.stem.split('_')[-1]))
        data = np.vstack([np.asarray(json.loads(f.read_bytes())) for f in chunks])
        return data[:, [0, 2, 1]]

    first = 25182
    rows = []
    for i, label in enumerate(labels):
        base, torso, legs = [points(p, i) for p in range(3)]
        legs[:, 2] -= .4 * lift
        count = len(base)
        target = rest[first:first+count]
        if not (target.shape == base.shape == torso.shape == legs.shape):
            raise ValueError(f'Unexpected vertex count at {label}')
        # At zero the hair can return a cached smoothed pose. The leg-only
        # sample must match every imported hair vertex after removing lift.
        if 'hair' in label.lower() and np.max(np.abs(legs - target)) < .0001:
            base = legs.copy()
        error = np.max(np.abs(base-target))
        if not error < .001:
            raise ValueError(f'Rest mismatch at {label} ({error} cm)')
        delta = np.hstack((torso - base, (legs - base) / .4))
        delta[np.abs(delta) < .0001] = 0.
        print(label, count, 'rest error (cm)', round(float(error), 7))
        rows.append(np.hstack((target, delta)))
        first += count
    if first != len(rest):
        raise ValueError('Unmatched trailing vertices')
    data = np.vstack(rows).astype('<f4')
    if not np.isfinite(data).all():
        raise ValueError('Invalid follower data')
    return b'G9LF0001' + data.tobytes()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--scene', type=Path)
    parser.add_argument('--figure')
    parser.add_argument('source', type=Path, nargs='?')
    parser.add_argument('shapes', type=Path, nargs='?')
    args = parser.parse_args()
    if args.scene:
        if not args.figure:
            parser.error('--scene needs --figure')
        script = Path(__file__).with_name('CaptureFollowers.dsa.in').read_text(encoding='utf-8')
        script = script.replace('__OUTPUT__', json.dumps(args.folder.resolve().as_posix() + '/'))
        script = script.replace('__SCENE__', json.dumps(args.scene.resolve(strict=True).as_posix()))
        script = script.replace('__FIGURE__', json.dumps(args.figure))
        args.folder.mkdir(parents=True, exist_ok=False)
        (args.folder / 'Capture.dsa').write_text(script, encoding='utf-8')
        raise SystemExit(0)
    if not args.source or not args.shapes:
        parser.error('expected the mesh rest positions and shape JSON')
    lift = json.loads(args.shapes.read_bytes())['lift']
    result = prepare(args.folder, args.source, lift)
    (args.folder / 'Followers.bin').write_bytes(result)
