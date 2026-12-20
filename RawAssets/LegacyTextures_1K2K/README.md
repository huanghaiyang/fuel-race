# Legacy textures (pre-4K set, 1K / 2K)

This folder is the **archived original texture set** shipped before the 4K upgrade (commit `0e6aa32`, v1.0):

- `Sinai/` — 1K ground overlays (`T_Sinai_WadiMud`, `T_Sinai_SaltPan`, `T_Sinai_GravelField`, `T_Sinai_CityPaving`, `T_Sinai_Cliff*`), 2K Poly Haven-derived overlays, 2K×1K road textures, 1K banners / boards / flags / crowd / barriers.
- `Vehicles/`, `Wheels/` — 2K / 1K baked PBR vehicle and wheel sets.
- `T_TerrainDetail.png`, `T_TrackDetail.png` (1K), `T_Noise.png` (512).

These files are kept for reference and rollback only — the game does **not** load them. The live 4K sets live in `RawAssets/Textures/` (and the 2K/4K Poly Haven sources in `RawAssets/PolyHaven/`).

In-game texture clarity is a runtime setting: **OPTIONS → TEXTURE CLARITY (1K / 2K / 4K)** maps to `r.Streaming.MipBias` (2 / 1 / 0) and the streaming pool budget over the 4K sets, so the 1K / 2K tiers are produced by the texture streamer without keeping three copies of every asset resident.