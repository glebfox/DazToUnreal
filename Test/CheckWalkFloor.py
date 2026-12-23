"""Audit 30 Hz UE GPU foot heights against the top of the flat studio floor."""
import argparse
import json
from pathlib import Path
import numpy as np
from scipy.spatial import cKDTree

from AuditMotion import surface
from CompareArmPoses import read


def hand_groups(base, lower):
    geo = read(base)['geometry_library'][0]
    groups = geo['polygon_groups']['values']
    hand, hip = set(), set()
    for group, _, *face in geo['polylist']['values']:
        name = groups[group]
        if name == 'pelvis' or name.endswith('_thigh'):
            hip.update(face)
        if name.startswith(('l_', 'r_')) and name[2:].startswith(('hand','thumb','index','mid','ring','pinky')) and 'toe' not in name:
            hand.update(face)
    neutral = np.asarray(read(lower.parent / 'PoseTrial/check2_neutral_0.json'))
    assert neutral.shape == (25182, 3) and hip and hand and not hip.intersection(hand)
    rest = cKDTree(surface(lower / 'recorder/play/0', 0))
    def match(indices):
        dist, result = rest.query(neutral[sorted(indices)])
        assert dist.max() < .001 and len(set(result)) == len(indices)
        return result
    return match(hand), match(hip)


def gap(vertices, hand, hip):
    return float(10 * cKDTree(vertices[hip]).query(vertices[hand])[0].min())


def measure(lower, grounding, frames, profile, base, relaxed):
    hands, hips = hand_groups(base, lower)
    rest = np.asarray(read(lower / 'body_0_0.json'))
    groups = read(lower / 'groups.json')
    dist, ids = cKDTree(surface(lower / 'recorder/play/0', 0)).query(rest)
    assert len(set(ids)) == 10853 and dist.max() < .001
    start = len(rest) - len(groups['left']) - len(groups['right'])
    mid = start + len(groups['left'])
    feet = [ids[start:mid], ids[mid:]]
    samples = read(frames / 'world.json')
    plan = read(grounding / 'walk/plan.json')
    previous = grounding / 'corrected/walk/on' / str(profile)
    assert len(samples) == 181
    rows = []
    regions = ids[len(groups["spine"]):] if relaxed else ids
    for f, x in enumerate(samples):
        assert x['f'] == f and np.allclose(x['controls'], plan['tracks'][profile][f], rtol=0, atol=1e-6)
        positions = surface(frames, f)
        bx, by, ex, ey = x['bounds']
        tx, ty, tz = x['root']
        # The mesh is upright at yaw +90. surface() returns the Daz XYZ convention.
        heights = []
        for foot in feet:
            pts = positions[foot]
            assert np.max(np.abs(tx - pts[:, 2] - bx)) < ex
            assert np.max(np.abs(ty + pts[:, 0] - by)) < ey
            heights.append(float(10 * (tz + pts[:, 1].min() - x['floor'])))
        contact = [g[3] for g in plan['goals'][f]]
        error = 10 * np.linalg.norm(positions[regions] - surface(previous, f)[regions], axis=1).max()
        rows.append(dict(frame=f, contact=contact, gap=gap(positions, hands, hips), heights=heights, drift=float(error)))
    h = np.array([x['heights'] for x in rows])
    stance = h[np.array([x['contact'] for x in rows])]
    print('stance count', len(stance), 'min/max mm', stance.min(), stance.max(),
          'minimum including swing', h.min(), 'body change mm', max(x['drift'] for x in rows))
    print('min hand to thigh or pelvis vertex distance (mm)', min(x['gap'] for x in rows))
    assert len(stance) == 226 and abs(stance).max() < .5 and h.min() > -.1
    assert max(x['drift'] for x in rows) < .001
    if relaxed:
        assert min(x['gap'] for x in rows) > 20.
    return rows


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lower', type=Path)
    parser.add_argument('grounding', type=Path)
    parser.add_argument('frames', type=Path)
    parser.add_argument('profile', type=int)
    parser.add_argument('base', type=Path)
    parser.add_argument('--relaxed', action='store_true')
    args = parser.parse_args()
    rows = measure(args.lower, args.grounding, args.frames, args.profile, args.base, args.relaxed)
    (args.frames / 'heights.json').write_text(json.dumps(rows, allow_nan=False), encoding='utf-8')
