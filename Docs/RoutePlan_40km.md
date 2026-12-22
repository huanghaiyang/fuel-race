# Sinai 40 km multi-event route notes

Source: Tools/sinai_events.py; C++ mirror: Source/FuelRace/FuelTypes.cpp BuildEvents().
Local metres lx,ly in [-20000,20000]; world cm = (2200000 + lx*100, ly*100).

![Route plan](RoutePlan_40km.png)

| C++ event | Name | Stages | km |
|---|---|---|---|
| 0 | SINAI RALLY RAID | 10 | 48.74 |
| 3 | SINAI ENDURANCE | 10 | 44.66 |
| 4 | SINAI SPRINT CUP | 4 | 20.69 |
| 5 | KHAMSIN RUSH | 8 | 38.49 |

Regions: E0 NW coast -> north erg -> canyon -> east wadi -> gravel -> salt -> pass -> south dunes -> SE finish.
E1 reverse crossing: SE launch -> east mountains -> salt -> canyon -> north erg -> NW coast.
E2 four-stage SE/corridor sprint. E3 eight-stage north-rim to south-dune route.

Corridor: Tools/compose_sinai_height.py samples all four curves (1924 points, 32 stages), smooths the profile (~200 m),
blends 19.5 m -> 81.5 m into the DEM and writes Content/Data/SinaiHeight.bin (FSHR v2 int32, 4097 square).
Splat masks SinaiSplatA/B cover all routes. No hard grade clamp (it carved dark trenches).

Runtime: FFuelTracks::SetActiveEvent(SelectedEvent) in AFuelGameMode::StartEvent; samplers, stage points, grip/layer lookups,
minimap, checkpoints, AI targets, spawn and route-clear logs follow the active event. Road ribbon and detail corridor are rebuilt
for the active event on ShowRoute. Start/finish gantry and flag chute added for events 3/4/5.
Dev QA grid: 40x40, 1 km cells, columns A..AN, rows 1..40 over +/-20 km (-Cell S4, AA12, AN40).

QA evidence so far: Screenshots/QA_d40_multi_S4/Cell_S4.png (ground, event 0 new SS1); Screenshots/QA_d40_multi_ov9/*.png.

Open blockers (not signed off):
- Aerial road views still show dark strips along ribbons where they meet the 19.5 m base mesh; ground close-up is clean.
- Horizon skirt still shows horizontal banding and the 40 km edge reads straight in Overview_Erg_40km.png.
- Art supervisor has not re-approved this build; old Docs/ArtSupervision_40km.md is from the prior round.
