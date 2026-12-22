"""Prepare explicit flat-floor ankle anchors and stance weights for the two fixtures."""
import argparse
import json
from pathlib import Path


def goals(rest, walk, shapes):
    tracks = {}
    for trial in ('squat', 'walk'):
        rows = []
        for f in range(181):
            pair = []
            for side, s in enumerate('lr'):
                if trial == 'walk':
                    x, y, z, fixed = walk[f][side]
                    # Ease out over five frames at each edge of swing.
                    t = min(5, min(abs(f-j) for j in range(181) if walk[j][side][3])) / 5
                else:
                    x, y, z = rest[s + '_foot']
                    start = 110 + 35 * side
                    t = max(0, min(1, (f-start)/6, (start+35-f)/6))
                pair.append([x, z, y, 1 - t*t*(3-2*t)])
            rows.append(pair)
        tracks[trial] = rows
    # Change of ankle height above the standing sole per unit of leg length.
    # Feet on this base figure translate almost rigidly under this channel.
    for side in 'lr':
        assert side + '_foot' in shapes['Legs']
    return tracks


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lower', type=Path)
    parser.add_argument('folder', type=Path)
    args = parser.parse_args()
    def read(path):
        return json.loads(path.read_bytes())
    rest = read(args.lower / 'refs_0.json')[0]['j']
    walk = read(args.folder / 'walk/plan.json')['goals']
    shapes = read(args.lower / 'Shapes.json')
    result = goals(rest, walk, shapes)
    groups = read(args.lower / 'groups.json')
    body = read(args.lower / 'body_0_0.json')
    positions = dict(zip(sum(groups.values(), []), body))
    offsets = {row[0]: row[-1] for row in shapes['targets']['body_bs_ProportionLegsLength']}
    ankle = []
    for side, region in zip('lr', ('left', 'right')):
        sole = min(groups[region], key=lambda k: positions[k][1])
        ankle.append(shapes['Legs'][side + '_foot'][2] - offsets[sole])
    result['ankle'] = ankle
    (args.folder / 'goals.json').write_text(json.dumps(result), encoding='utf-8')
