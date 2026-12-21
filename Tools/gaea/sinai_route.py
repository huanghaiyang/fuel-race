"""Sinai Rally Raid route geometry (Python mirror of Source/FuelRace/FuelTypes.cpp BuildEvents) + route mask generator.

All route coordinates are local metres (lx, ly) in a square [-2000, 2000]^2 that maps onto the
4000 m x 4000 m Sinai terrain (world cm = (SinaiOriginXCm + lx*100, ly*100)).
"""
import os
import sys
import numpy as np

HALF_M = 2000.0

# Control points of the 10-stage point-to-point rally (identical to BuildEvents() in FuelTypes.cpp).
CONTROLS = [
    # SS1 Gulf of Suez highway start
    (-1220, 1320), (-1092, 1192), (-964, 1064), (-836, 936),
    # SS2 high-speed dunes
    (-700, 1010), (-540, 1080), (-380, 1000), (-230, 1090), (-60, 1070), (90, 1150), (250, 1090), (400, 1080),
    # SS3 rock canyon
    (520, 980), (480, 840), (600, 760), (740, 800), (800, 660), (930, 620), (1040, 560),
    # SS4 Red Sea coastal gravel
    (1060, 420), (1000, 280), (900, 180), (780, 120), (650, 90), (520, 40), (440, -40), (390, -130), (330, -220),
    (450, -330), (560, -420), (680, -510),
    # SS5 dry riverbed
    (760, -420), (860, -350), (880, -230), (990, -190), (1030, -90), (1080, 10), (1170, 80),
    # SS6 salt flat
    (1235, 180), (1295, 300), (1350, 420), (1400, 540),
    # SS7 mountain climb
    (1500, 610), (1620, 570), (1700, 660), (1780, 560), (1750, 430), (1640, 390), (1580, 280), (1520, 320),
    # SS8 dune maze
    (1430, 250), (1510, 170), (1430, 100), (1530, 30), (1460, -50), (1390, -70),
    # SS9 gravel attack
    (1350, -190), (1280, -290), (1330, -410), (1400, -530), (1440, -650),
    # SS10 Sharm El-Sheikh finish sprint
    (1470, -770), (1450, -890), (1410, -1000), (1360, -1090), (1320, -1180),
]
GATE_CONTROLS = [4, 12, 19, 31, 38, 42, 50, 56, 61, 65]
STAGE_HALF_W_M = [6.0, 5.0, 4.2, 4.5, 5.5, 5.0, 4.5, 5.0, 5.5, 8.5]

# Terrain "keep clear of big mountains" radius around each stage (metres). SS2 dune field / SS6 salt pan /
# SS10 city shelf stay open; SS3 canyon and SS7 mountain climb let the massif hug the road.
STAGE_CLEAR_M = [150.0, 175.0, 34.0, 130.0, 72.0, 205.0, 26.0, 110.0, 95.0, 170.0]


def _catmull(p0, p1, p2, p3, t):
    t2 = t * t
    t3 = t2 * t
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3)


def route_samples(steps=16):
    """Returns (N,2) array of the racing curve in local metres and (N,) stage index per sample."""
    pts = []
    stages = []
    n = len(CONTROLS)
    for i in range(n - 1):
        p0 = np.array(CONTROLS[max(i - 1, 0)], float)
        p1 = np.array(CONTROLS[i], float)
        p2 = np.array(CONTROLS[i + 1], float)
        p3 = np.array(CONTROLS[min(i + 2, n - 1)], float)
        # stage index of span i: the stage that ends at the first gate >= i+1
        stage = 0
        for k, g in enumerate(GATE_CONTROLS):
            if i + 1 <= g:
                stage = k
                break
        for j in range(steps):
            pts.append(_catmull(p0, p1, p2, p3, j / steps))
            stages.append(stage)
    pts.append(np.array(CONTROLS[-1], float))
    stages.append(len(GATE_CONTROLS) - 1)
    return np.array(pts), np.array(stages, int)


def build_route_mask(size=1024, ramp=230.0, flip_y=False):
    """Grayscale mask: 0 = near the route (inside the stage clearance) -> 1 = far from the route.
    Pixel (col,row): lx = -HALF + (col+0.5)/size*2*HALF ; ly = +HALF - (row+0.5)/size*2*HALF (north up)."""
    pts, stages = route_samples()
    clear = np.array([STAGE_CLEAR_M[s] for s in stages])  # (N,)
    cols = (np.arange(size) + 0.5) / size * (2 * HALF_M) - HALF_M
    rows = HALF_M - (np.arange(size) + 0.5) / size * (2 * HALF_M)
    if flip_y:
        rows = -rows
    px_per_m = size / (2 * HALF_M)
    # world rect (metres) touched by one sample's influence: clearance + ramp
    reach = clear + ramp
    mask = np.ones((size, size), np.float32)
    # pixel-space bounding box per sample, vectorised via candidate window
    for (px, py), c, r in zip(pts, clear, reach):
        x0 = int(np.floor((px - r + HALF_M) * px_per_m))
        x1 = int(np.ceil((px + r + HALF_M) * px_per_m)) + 1
        # rows are ordered from +HALF (top) downwards
        y0 = int(np.floor((HALF_M - (py + r)) * px_per_m))
        y1 = int(np.ceil((HALF_M - (py - r)) * px_per_m)) + 1
        x0 = max(x0, 0); x1 = min(x1, size); y0 = max(y0, 0); y1 = min(y1, size)
        if x1 <= x0 or y1 <= y0:
            continue
        gx = cols[x0:x1][None, :] - px
        gy = rows[y0:y1][:, None] - py
        d = np.sqrt(gx * gx + gy * gy)
        t = np.clip((d - c) / ramp, 0.0, 1.0)
        s = t * t * (3.0 - 2.0 * t)
        sub = mask[y0:y1, x0:x1]
        np.minimum(sub, s, out=sub)
    return mask


def save_mask_png(path, size=1024, ramp=230.0, flip_y=False):
    from PIL import Image
    m = build_route_mask(size, ramp, flip_y)
    img = np.clip(m * 255.0 + 0.5, 0, 255).astype(np.uint8)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # Gaea's File node decodes 8-bit grayscale PNGs as 16-bit and rejects them; write RGB.
    Image.fromarray(np.stack([img, img, img], axis=-1), 'RGB').save(path)
    return path


if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), 'RouteMask.png')
    sav = os.path.join(os.path.dirname(__file__), 'RouteMask.png')
    if os.path.exists(sav) and os.path.abspath(sav) != os.path.abspath(out):
        save_mask_png(sav)
    save_mask_png(out)
    print('wrote', out)