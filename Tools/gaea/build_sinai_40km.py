"""Build ArtSource/Gaea/Sinai40km.terrain — Gaea 2.3 40 km x 40 km Sinai graph.

Input : DEM_Base.png (Copernicus GLO-30 crop, 2049^2, rotated so land NE / sea SW)
Nodes : 301 File(DEM_Base)                     -> exported SinaiDEM_File
        302 Erosion2(DEM)                      -> exported SinaiDEM_Eroded
        303 DuneSea (40 km barchan/transverse erg) -> exported SinaiDunes40
        304 MountainRange (40 km rocky massifs)    -> exported SinaiMassifs40
        305 Erosion2(MountainRange)            -> exported SinaiRidges40
        306 Thermal2(DEM eroded)               -> exported SinaiTalus40

Built headlessly with Gaea.Swarm.exe (see Tools/gaea/build_40km.ps1).
Run: python Tools/gaea/build_sinai_40km.py
"""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
from gaea_json import GaeaProject  # noqa: E402

RES = int(sys.argv[1]) if len(sys.argv) > 1 else 2048
SRC_DIR = os.path.join(ROOT, 'ArtSource', 'Gaea')
OUT = os.path.join(SRC_DIR, 'Sinai40km.terrain')
ENVELOPE = os.path.join(HERE, 'envelope.terrain')


def main():
    os.makedirs(SRC_DIR, exist_ok=True)
    dem_png = os.path.join(HERE, 'DEM_Base.png')
    if not os.path.exists(dem_png):
        raise FileNotFoundError(dem_png + ' (run Tools/prepare_sinai_dem.py)')
    shutil.copyfile(dem_png, os.path.join(SRC_DIR, 'DEM_Base.png'))
    p = GaeaProject(ENVELOPE)
    # 301 real Copernicus DEM as the base heightfield
    p.node(301, 'File', {'FileName': os.path.join(SRC_DIR, 'DEM_Base.png').replace('\\', '/'), 'RelativePath': False, 'IsRGB': False},
           export={'Filename': 'SinaiDEM_File', 'Format': 'PNG16'}, pos=(0, 0))
    # 302 hydraulic erosion of the real relief (gullies / wadi washes)
    p.node(302, 'Erosion2', {
        'Duration': 0.32, 'Downcutting': 0.42, 'ErosionScale': 140.0, 'Seed': 8102,
        'Shape': 0.62, 'ShapeSharpness': 0.55, 'ShapeDetailScale': 0.5,
        'SuspendedLoadDischargeAmount': 0.22, 'CoarseSedimentsDischargeAmount': 0.32,
        'BedLoadDischargeAmount': 0.18, 'DepositionBoost': 0.08, 'Version': 2,
    }, inputs={'In': (301, 'Out')}, primary_in_type='PrimaryIn, Required',
        export={'Filename': 'SinaiDEM_Eroded', 'Format': 'PNG16'}, pos=(1, 0))
    # 303 giant dune sea: barchan/transverse chains generated natively by Gaea across the full 40 km
    p.node(303, 'DuneSea', {
        'Scale': 0.52, 'DuneType': 'B', 'Chaos': 'Medium', 'Undulation': 'Medium',
        'Direction': 38, 'Height': 0.50, 'Softness': 6, 'Sharpness': 0.82, 'Seed': 7703,
    }, export={'Filename': 'SinaiDunes40', 'Format': 'PNG16'}, pos=(0, 1))
    # 304 rocky massifs (ridges / mesas)
    p.node(304, 'MountainRange', {
        'Scale': 0.48, 'Height': 0.72, 'Style': 'Alpine', 'Bulk': 'High', 'Seed': 9301,
    }, export={'Filename': 'SinaiMassifs40', 'Format': 'PNG16'}, pos=(0, 2))
    # 305 eroded ridges: strata / talus on the massifs
    p.node(305, 'Erosion2', {
        'Duration': 0.40, 'Downcutting': 0.52, 'ErosionScale': 160.0, 'Seed': 5510,
        'Shape': 0.68, 'ShapeSharpness': 0.60, 'ShapeDetailScale': 0.5,
        'SuspendedLoadDischargeAmount': 0.22, 'CoarseSedimentsDischargeAmount': 0.32,
        'BedLoadDischargeAmount': 0.18, 'DepositionBoost': 0.08, 'Version': 2,
    }, inputs={'In': (304, 'Out')}, primary_in_type='PrimaryIn, Required',
        export={'Filename': 'SinaiRidges40', 'Format': 'PNG16'}, pos=(1, 2))
    # 306 thermal talus on the DEM-eroded relief
    p.node(306, 'Thermal2', {'Duration': 0.18, 'Strength': 1.0},
           inputs={'In': (302, 'Out')}, primary_in_type='PrimaryIn, Required',
           export={'Filename': 'SinaiTalus40', 'Format': 'PNG16'}, pos=(2, 0))
    p.save(OUT, resolution=RES, bake=RES)
    print('wrote', OUT, 'resolution', RES)


if __name__ == '__main__':
    main()