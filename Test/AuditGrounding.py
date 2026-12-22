"""Audit flat-ground Daz and UE motion with and without stance goals. Units are mm."""
import argparse
import json
from pathlib import Path
import numpy as np
from scipy.spatial import cKDTree

from AuditMotion import surface
from CompareArmPoses import distance, read


def measure(lower, folder, root):
    rest = np.asarray(read(lower / 'body_0_0.json'))
    groups = read(lower / 'groups.json')
    goals = read(folder / 'goals.json')
    d, ids = cKDTree(surface(lower / 'recorder/play/0', 0)).query(rest)
    assert len(set(ids)) == 10853 and d.max() < .001
    start = len(rest) - len(groups['left']) - len(groups['right'])
    mid = start + len(groups['left'])
    feet = [slice(start, mid), slice(mid, None)]
    # Keep one fixed heel and forefoot marker per side. The latter is the
    # lowest rest vertex anterior to the figure's coronal plane.
    heel = [region.start + rest[region, 1].argmin() for region in feet]
    ball = [region.start + np.where(rest[region, 2] > 0, rest[region, 1], np.inf).argmin() for region in feet]
    floor = np.array([rest[region, 1].min() for region in feet])
    result = {}
    for trial, count in [('squat', 6), ('walk', 4)]:
        source = lower if trial == 'squat' else folder / 'walk'
        plans = read(source / 'plan.json')['tracks']
        result[trial] = []
        for wi in range(count):
            refs = read(source / f'refs_{wi}.json')
            path = root / trial / 'on' / str(wi)
            baseline = lower / 'recorder/play' / str(wi) if trial == 'squat' else root / trial / 'off' / str(wi)
            raw = read(baseline / 'samples.json')
            solved = read(path / 'samples.json')
            assert len(solved) == len(raw) == len(refs) == 181
            repeat = root / trial / 'repeat' / str(wi)
            rows = []
            for f, (a, b, c) in enumerate(zip(refs, raw, solved)):
                assert f == a['f'] == b['f'] == c['f']
                for x in (b, c):
                    assert abs(x['time']-f/30) < .0001
                    assert np.allclose(x['active'], plans[wi][f], atol=1e-6, rtol=0)
                    assert np.allclose(x['active'], a['w'], atol=1e-6, rtol=0)
                if trial == 'walk' and wi in (2, 3):
                    assert (path / f'{f}.bin').read_bytes() == (repeat / f'{f}.bin').read_bytes()
                daz = np.asarray(read(source / f'body_{wi}_{f}.json'))
                ue = surface(baseline, f)[ids] + [0., b['lift'], 0.]
                ik = surface(path, f)[ids] + [0., c['lift'], 0.]
                assert daz.shape == ik.shape and np.isfinite(daz).all()
                target = np.array(goals[trial][f])
                active = target[:, 3] == 1
                assert active.any()
                height = np.array([[body[region, 1].min() for region in feet] for body in (daz, ue, ik)])
                height = 10 * (height - floor)
                ankles = np.array([[x['j'][s + '_foot'] for s in 'lr'] for x in (a, b, c)])
                drift = distance(ankles[:, :, [0, 2]], target[:, :2])
                travel = target[:, :2] - np.array(goals[trial][0])[:, :2]
                def marker(indices):
                    xyz = np.array([x[indices] for x in (daz, ue, ik)])
                    return distance(xyz[:, :, [0, 2]], rest[indices][:, [0, 2]] + travel).tolist()
                segments = []
                for side in 'lr':
                    for top, bottom in [('thigh', 'shin'), ('shin', 'foot')]:
                        segments.append([distance(x['j'][side+'_'+top], x['j'][side+'_'+bottom]) for x in (b, c)])
                delta = np.diff(np.asarray(segments), axis=1)
                shift = 10 * (c['j']['hip'][1] - b['j']['hip'][1])
                rows.append(dict(heel=marker(heel), ball=marker(ball), contact=active.tolist(), height=height.tolist(), drift=drift.tolist(),
                                 pelvis=shift, length=float(abs(delta).max()),
                                 raw_joints=max(float(distance(a['j'][n], b['j'][n])) for n in a['j']),
                                 raw_feet=float(distance(daz[start:], ue[start:]).max()),
                                 raw_body=float(distance(daz, ue).max())))
            result[trial].append(rows)
            stats = summary(rows)
            print(trial, wi, stats, flush=True)
            assert stats['raw_joints'] < .011 and stats['raw_body'] < 1.6
            assert stats['length'] < .001 and stats['slip'][2] < .001
            assert stats['sole'][2] < (.5 if trial == 'walk' else .9)
            assert stats['minimum'] > -1.
            assert stats['ball'][2] < .4 and stats['heel'][2] < 10.5
    return result


def summary(rows):
    mask = np.array([x['contact'] for x in rows])
    h = np.array([x['height'] for x in rows]).transpose(1, 0, 2)
    drift = np.array([x['drift'] for x in rows]).transpose(1, 0, 2)
    def peak(a):
        return abs(a[:, mask]).max(axis=1).round(4).tolist()
    def marker(k):
        return peak(np.array([x[k] for x in rows]).transpose(1, 0, 2))
    return dict(sole=peak(h), slip=peak(drift), heel=marker("heel"), ball=marker("ball"),
                minimum=round(float(h[2].min()), 4),
                **{k: round(max(abs(x[k]) for x in rows), 5)
                   for k in ('pelvis','length','raw_joints','raw_feet','raw_body')})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lower', type=Path)
    parser.add_argument('folder', type=Path)
    parser.add_argument('root', type=Path)
    parser.add_argument('--restart', action='store_true')
    args = parser.parse_args()
    output = measure(args.lower, args.folder, args.root)
    if args.restart:
        for i in ('2', '3'):
            for f in range(181):
                walk = args.root / 'walk'
                actual = (walk / 'restart' / i / f'{f}.bin').read_bytes()
                assert actual == (walk / 'on' / i / f'{f}.bin').read_bytes()
    (args.root / 'contact.json').write_text(json.dumps(output, allow_nan=False), encoding='utf-8')
