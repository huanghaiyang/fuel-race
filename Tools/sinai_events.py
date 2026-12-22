"""Sinai 40 km x 40 km multi-event route library (single source of truth for Python tools).

Coordinates are LOCAL metres (lx, ly) in [-20000, 20000], matching world cm
(2200000 + lx*100, ly*100).  The C++ mirror lives in Source/FuelRace/FuelTypes.cpp
BuildEvents(); keep the four local routes and gate lists in sync (check script
Tools/check_sinai_events.py).

Events (C++ event index in brackets):
  [0] SINAI RALLY RAID      10 stages, NW coast -> north erg -> east mountains -> south dunes -> SE Sharm
  [1] SINAI ENDURANCE      10 stages, reverse crossing SE Sharm -> east mountains -> north erg -> NW coast
  [2] SINAI SPRINT CUP      4 stages, south-east / central corridor sprint
  [3] KHAMSIN RUSH          8 stages, north rim -> east mountains -> south dunes (sandstorm)
"""
import numpy as np

HALF_M = 20000.0
OX_M = 22000.0  # world metres X of local lx=0 (FuelConst::SinaiOriginXCm * 0.01)

EVENTS = {
    0: {
        'name': 'SINAI RALLY RAID',
        'gates': [3, 6, 9, 13, 17, 21, 25, 29, 33, 36],
        'ctrl': [
            (-1500, 17000), (-500, 16500), (500, 16200), (1400, 15800),
            (2300, 15300), (3800, 14600), (7000, 13700),
            (8000, 12600), (9200, 11500), (10400, 10700),
            (11600, 9900), (12600, 8600), (13400, 7500), (14200, 6600),
            (15000, 5600), (15800, 4600), (16600, 3900), (17200, 3000),
            (17000, 2300), (16600, 1500), (17100, 700), (16400, 200),
            (16000, -700), (15200, -1300), (14400, -2400), (13400, -3300),
            (13000, -4100), (13000, -5900), (13500, -6800), (12500, -7400),
            (12700, -8400), (13400, -9200), (15100, -11100), (15900, -12000),
            (17000, -13000), (17900, -14600), (18350, -16800),
        ],
    },
    1: {
        'name': 'SINAI ENDURANCE',
        'gates': [3, 7, 11, 15, 19, 23, 27, 31, 35, 39],
        'ctrl': [
            (17600, -18200), (16800, -17000), (17500, -15800), (17000, -14400),
            (16600, -13200), (15800, -12000), (15100, -11200), (14600, -10200),
            (14100, -9200), (13400, -8300), (13900, -7100), (13200, -6100),
            (12800, -5300), (12100, -4500), (12600, -3300), (13400, -2600),
            (14200, -1800), (15000, -1000), (15600, -100), (16000, 800),
            (15800, 1600), (15000, 2400), (14200, 3000), (13800, 4000),
            (14100, 5000), (14700, 6000), (14500, 7200), (13800, 8000),
            (13200, 8800), (12200, 9400), (11600, 10400), (10600, 10800),
            (9800, 11600), (8800, 12200), (8000, 13000), (7000, 13600),
            (5600, 14200), (3200, 15400),
        ],
    },
    2: {
        'name': 'SINAI SPRINT CUP',
        'gates': [3, 7, 11, 15],
        'ctrl': [
            (17600, -17600), (17000, -16200), (17600, -14800), (17100, -13500),
            (16500, -12300), (15800, -11300), (15000, -10400), (14400, -9200),
            (13600, -8000), (14200, -6800), (13400, -5600), (12800, -4400),
            (13600, -3200), (14600, -2200), (15400, -1200), (16200, -200),
        ],
    },
    3: {
        'name': 'KHAMSIN RUSH',
        'gates': [3, 7, 11, 15, 19, 23, 27, 32],
        'ctrl': [
            (-2000, 16800), (-800, 16000), (600, 16200), (1800, 15600),
            (2800, 14800), (4000, 14200), (5200, 14800), (6400, 14000),
            (7200, 13000), (7800, 11800), (9000, 11400), (9800, 10400),
            (10400, 9600), (11400, 9200), (12200, 8400), (12600, 7400),
            (13000, 6600), (14000, 6400), (14400, 5400), (15200, 4800),
            (15800, 4000), (16800, 3400), (17200, 2200), (16600, 1200),
            (16800, 200), (16200, -800), (15200, -1400), (14600, -2400),
            (13800, -3000), (13200, -4000), (13800, -5200), (13000, -6200), (12400, -7200),
        ],
    },
}

# Stage half-widths (metres) by stage index; shared across events (last stage city = 8.5 m).
STAGE_HALF_W_M = [6.0, 5.0, 4.2, 4.5, 5.5, 5.0, 4.5, 5.0, 5.5, 8.5]
# Legacy terrain clearance radius per stage (used only by the old route-mask helper).
STAGE_CLEAR_M = [150.0, 175.0, 34.0, 130.0, 72.0, 205.0, 26.0, 110.0, 95.0, 170.0]

# C++ event indices in FFuelEvents order: 0 = Sinai Rally Raid, 1 Storm, 2 Whiteout, 3 Endurance, 4 Sprint, 5 Khamsin.
SINAI_CPP_EVENTS = {0: 0, 1: 3, 2: 4, 3: 5}
DEFAULT_CPP_EVENT = 0


def catmull(p0, p1, p2, p3, t):
    t2 = t * t
    t3 = t2 * t
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                  (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3)


def route_samples_for(event_id=0, steps=16, cpp_index=False):
    """Returns (N,2) local-metre curve samples and (N,) stage index per sample for one event."""
    eid = event_id
    if cpp_index:
        eid = {v: k for k, v in SINAI_CPP_EVENTS.items()}[event_id]
    ev = EVENTS[eid]
    ctrl = ev['ctrl']
    gates = ev['gates']
    pts, stages = [], []
    n = len(ctrl)
    for i in range(n - 1):
        p0 = np.array(ctrl[max(i - 1, 0)], float)
        p1 = np.array(ctrl[i], float)
        p2 = np.array(ctrl[i + 1], float)
        p3 = np.array(ctrl[min(i + 2, n - 1)], float)
        stage = len(gates) - 1
        for k, g in enumerate(gates):
            if i + 1 <= g:
                stage = k
                break
        for j in range(steps):
            pts.append(catmull(p0, p1, p2, p3, j / steps))
            stages.append(stage)
    pts.append(np.array(ctrl[-1], float))
    stages.append(len(gates) - 1)
    return np.array(pts), np.array(stages, int)


def stage_lengths_m(event_id=0):
    pts, st = route_samples_for(event_id, 16)
    seg = np.linalg.norm(np.diff(pts, axis=0), axis=1)
    L = np.concatenate([[0.0], np.cumsum(seg)])
    nst = int(st.max()) + 1
    out = []
    for k in range(nst):
        idx = np.where(st == k)[0]
        out.append(float(L[idx[-1]] - L[idx[0]]))
    return out, float(L[-1])


if __name__ == '__main__':
    for eid in EVENTS:
        lens, total = stage_lengths_m(eid)
        print('Event %d %-18s %2d stages, %5.1f km: %s' % (
            eid, EVENTS[eid]['name'], len(lens), total / 1000.0,
            ' '.join('%.1f' % (x / 1000.0) for x in lens)))