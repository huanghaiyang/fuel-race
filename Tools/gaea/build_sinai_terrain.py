"""Builds Tools/gaea/SinaiDesert.terrain — the Gaea 2.3 terrain graph for the Sinai desert of FuelRace.

Graph (4 km x 4 km):
  DuneSea "Dunes" ──────────────────────────────┐
  MountainRange "Massif" → Erosion2 "MassifErode" → Combine(Multiply, RouteMask) "MountainsMasked"
  File "RouteMask" (RouteMask.png, black=route corridor) ──┘
  Combine(Add) "Base" = Dunes + MountainsMasked → Thermal2 "Talus" → export PNG16 "SinaiHeight"

Usage: python build_sinai_terrain.py [resolution]
The exported PNG is copied to Content/Sinai/Gaea/SinaiHeight.png and converted to raw uint16 by
Tools/gaea/export_heightfield.py (run after building in Gaea).
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from gaea_json import GaeaProject  # noqa: E402
import sinai_route  # noqa: E402

RESOLUTION = int(sys.argv[1]) if len(sys.argv) > 1 else 2048
OUT = os.path.join(HERE, 'SinaiDesert.terrain')
ENVELOPE = os.path.join(HERE, 'envelope.terrain')


def build(resolution=RESOLUTION):
    # route-aware mask input (black = close to the racing line, white = open desert)
    sinai_route.save_mask_png(os.path.join(HERE, 'RouteMask.png'), size=1024)

    p = GaeaProject(ENVELOPE)
    # 101 main dune sea (Erg) -------------------------------------------------------------
    p.node(101, 'DuneSea', {
        'Scale': 0.36, 'DuneType': 'B', 'Chaos': 'Medium', 'Undulation': 'Medium',
        'Direction': 38, 'Height': 0.58, 'Softness': 11, 'Sharpness': 0.62, 'Seed': 4701,
    }, pos=(0, 0))
    # 102 rocky massif layer --------------------------------------------------------------
    p.node(102, 'MountainRange', {
        'Scale': 0.42, 'Height': 0.95, 'Style': 'Alpine', 'Bulk': 'High', 'Seed': 9301,
    }, pos=(0, 1))
    # 103 hydraulic + thermal erosion of the massif ----------------------------------------
    p.node(103, 'Erosion2', {
        'Duration': 0.42, 'Downcutting': 0.55, 'ErosionScale': 130.0, 'Seed': 5510,
        'Shape': 0.65, 'ShapeSharpness': 0.55, 'ShapeDetailScale': 0.5,
        'SuspendedLoadDischargeAmount': 0.25, 'CoarseSedimentsDischargeAmount': 0.35,
        'BedLoadDischargeAmount': 0.2, 'DepositionBoost': 0.1, 'Version': 2,
    }, inputs={'In': (102, 'Out')}, primary_in_type='PrimaryIn, Required', pos=(1, 1))
    # 104 route mask file -------------------------------------------------------------------
    p.node(104, 'File', {'FileName': 'RouteMask.png', 'RelativePath': True, 'IsRGB': False}, pos=(0, 2))
    # 105 mountains * route mask (zero out massifs near the racing line) --------------------
    p.node(105, 'Combine', {'PortCount': 2, 'Mode': 'Multiply', 'Ratio': 1.0, 'Output': 'None', 'Enhance': 'None'},
           inputs={'In': (103, 'Out'), 'Input2': (104, 'Out')}, extra_ports=[('Input2', 'In', 'in')], pos=(2, 1))
    # 106 dunes + masked massifs ------------------------------------------------------------
    p.node(106, 'Combine', {'PortCount': 2, 'Mode': 'Add', 'Ratio': 1.0, 'Output': 'None', 'Enhance': 'None'},
           inputs={'In': (101, 'Out'), 'Input2': (105, 'Out')}, extra_ports=[('Input2', 'In', 'in')], pos=(3, 1))
    # 107 light thermal talus pass + final export -------------------------------------------
    p.node(107, 'Thermal2', {'Duration': 0.22, 'Strength': 1.0},
           inputs={'In': (106, 'Out')}, primary_in_type='PrimaryIn, Required',
           export={'Filename': 'SinaiHeight', 'Format': 'PNG16'}, pos=(4, 1))
    p.save(OUT, resolution=resolution, bake=resolution)
    return OUT


if __name__ == '__main__':
    print('wrote', build(), 'resolution', RESOLUTION)

