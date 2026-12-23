"""Generate an eight-step flat-ground DAZ walk from the lower-body fixture."""
import argparse
import json
from pathlib import Path

import numpy as np
from scipy.optimize import least_squares
from scipy.spatial.transform import Rotation as R

from LowerTracks import curves
from CompareArmPoses import read


def gait(lower, relaxed=False):
    rest = {k: np.array(v) for k, v in read(lower / 'refs_0.json')[0]['j'].items()}
    axes = {k: R.from_quat(v) for k, v in read(lower / 'Shapes.json')['bases'].items()}
    path, goals, channels = [], [], {}
    guesses = {s: [-10., 0., 18.] for s in 'lr'}
    distance = 40.

    def add(bone, axis, value):
        channels.setdefault((bone, axis), []).append(float(value))

    for f in range(181):
        # Eight steps, a half stride at each end and four frames of double support.
        phase = np.clip((f - 2) / 22., 0., 8.)
        t = min(7, int(phase))
        p = phase - t
        swing = np.clip((22 * p - 2) / 18, 0., 1.)
        s = swing ** 3 * (10. - 15. * swing + 6. * swing ** 2)
        a = np.sin(np.pi * phase)
        gain = min(phase, 8. - phase, 1.)
        travel = (phase - .5 + .5 * max(1. - phase, 0.)**2 - .5 * max(phase - 7., 0.)**2)
        hip = np.array([-4.8 * a, (-7.5 + 4.5 * a**2) * min(1., gain*2), distance * travel])
        path.append(hip.tolist())
        yaw = -5. * np.cos(np.pi * phase) * gain
        pelvis = R.from_euler('y', yaw, degrees=True)
        add('pelvis', 1, yaw)
        add('spine2', 1, -1.7 * yaw)
        add('spine1', 0, 4. * gain)
        targets = []
        for i, side in enumerate('lr'):
            thigh, shin, foot = [side + '_' + k for k in ('thigh', 'shin', 'foot')]
            moving = t % 2 == i
            sign = 1 if i == 0 else -1
            prev = max(0, t - int(moving))
            following = min(7, t + int(moving))
            lift = np.sin(np.pi * swing)**2 if moving else 0.
            target = rest[foot] + [0., 9. * lift, distance * ((1-s) * prev + s * following)]
            targets.append([*target.tolist(), bool(lift < 1e-8)])
            base = hip + rest['pelvis'] + pelvis.apply(rest[thigh] - rest['pelvis'])
            upper, lower_leg = rest[shin]-rest[thigh], rest[foot]-rest[shin]
            bt, bs, bf = [axes[k] for k in (thigh, shin, foot)]

            def rotations(v):
                thigh_q = pelvis * bt * R.from_euler('zx', [v[1], v[0]], degrees=True) * bt.inv()
                shin_q = thigh_q * bs * R.from_euler('x', v[2], degrees=True) * bs.inv()
                return thigh_q, shin_q

            def error(v):
                q, r = rotations(v)
                return base + q.apply(upper) + r.apply(lower_leg) - target

            result = least_squares(error, guesses[side], bounds=([-110., -20., -2.], [35., 20., 145.]))
            assert np.linalg.norm(result.fun) < .001, (f, side, result.fun)
            guesses[side] = result.x
            add(thigh, 0, result.x[0])
            add(thigh, 2, result.x[1])
            add(shin, 0, result.x[2])
            pitch = R.from_euler('x', 9. * lift * (1.-s), degrees=True)
            foot_angles = (bf.inv() * rotations(result.x)[1].inv() * pitch * bf).as_euler('zyx', degrees=True)
            for axis, value in enumerate(foot_angles[::-1]):
                add(foot, axis, value)
            # Genesis 9 clamps the original 61-degree request to 40 degrees.
            # The relaxed pass preserves every lower-body channel and contact.
            if relaxed:
                add(side + '_upperarm', 2, -sign * (31. + 1.5 * (1. - a*a)))
                add(side + '_upperarm', 1, yaw * 2.8)
                add(side + '_forearm', 1, -sign * (15. - sign * yaw * .65))
                for finger, bend in zip(('index', 'mid', 'ring', 'pinky'), (12., 16., 21., 25.)):
                    for j, scale in enumerate((.65, 1., .48), 1):
                        add(f'{side}_{finger}{j}', 2, -sign * bend * scale)
            else:
                add(side + '_upperarm', 2, -sign * 61.)
                add(side + '_upperarm', 1, yaw * 3.)
                add(side + '_forearm', 1, -sign * 16.)
        goals.append(targets)
    return dict(path=path, goals=goals, keys=[[bone, axis, *values] for (bone, axis), values in channels.items()])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lower', type=Path)
    parser.add_argument('scene', type=Path)
    parser.add_argument('figure')
    parser.add_argument('folder', type=Path)
    parser.add_argument('--relaxed', action='store_true', help='Use wider arm clearance and relaxed fingers')
    args = parser.parse_args()
    motion = gait(args.lower, args.relaxed)
    plan = read(args.lower / 'plan.json')
    plan['tracks'] = [curves()[i] for i in (0, 3, 4, 5)]
    plan.update(motion)
    source = Path(__file__).with_name('Walk.dsa.in').read_text(encoding='utf-8')
    source = source.replace('__PLAN__', json.dumps(plan))
    source = source.replace('__SCENE__', json.dumps(args.scene.resolve(strict=True).as_posix()))
    source = source.replace('__FIGURE__', json.dumps(args.figure))
    source = source.replace('__OUTPUT__', json.dumps(args.folder.resolve().as_posix() + '/'))
    args.folder.mkdir(parents=True, exist_ok=True)
    (args.folder / 'Capture.dsa').write_text(source, encoding='utf-8')
    (args.folder / 'plan.json').write_text(json.dumps(plan), encoding='utf-8')
    for k in plan['keys']:
        print(k[:2], round(min(k[2:]), 3), round(max(k[2:]), 3))
