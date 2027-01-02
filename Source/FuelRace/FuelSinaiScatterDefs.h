// ============================================================================
// 文件：FuelSinaiScatterDefs.h
// 所属模块：西奈地图 / 外部散布资产目录（PolyForge 下载的 Poly Haven CC0 模型）
// 文件职责：
//   定义散布物件描述结构 FFHScatterDef 以及 6 张静态资产表（岩石、植物、树、草、地表杂物、
//   前哨站道具）。地图静态构建与 P24 运行时流式散布（FuelSinaiScatterStream.cpp）共用这一份表。
// 数据约定：
//   - SM_FH_* 网格都以“底面中心”为轴心（经 ArtSource/Blender/ph_forge_gltf2fbx.py 转换），
//     实例落位时按足迹内最低地形高度再下沉 Sink×高度 → 永不浮空；
//   - W/H/D = 模型原始包围盒（米，缩放 1 时）；Sink = 下沉比例（占缩放后高度）；
//   - CullCm = HISM 最大绘制距离（厘米）：P24 把草/杂物/小石头从 100–250m 缩到 45–90m，
//     灌木/岩石/岩壁 140–420m，树保留 700–900m 剪影；
//   - MinSc/MaxSc 为原始缩放区间；P25/P29 后实际缩放区间由 FHScaleRange() 统一放大（上限 ×5）；
//   - P27 拆分：多物体 glb 拆成若干 SM_FH_<Name>V<k> 变体，共享父模型贴图 TexBase；
//   - P31：每个 FBX 的尺寸/密度/放置方式可由 ScatterPerAsset.ini 覆盖（见 FuelSinaiScatterStream.cpp）。
//   注意：GFH_Cliffs（薄壳未闭合崖壁）已按 P14 要求不再放置（资源仍保留在工程中）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

// =================================================================================================
// P11 / P22 / P23 / P24 / P25 — PolyForge (Poly Haven, CC0) desert scatter catalogue for the Sinai map.
// Extracted from FuelSinaiScatter.cpp so both the map builder (component factory) and the P24 runtime
// streamer (FuelSinaiScatterStream.cpp) share one table.
//
//   * SM_FH_* meshes are converted bottom-centre pivots (ArtSource/Blender/ph_forge_gltf2fbx.py), so every
//     instance is planted at the lowest terrain sample under its footprint minus a sink fraction -> never floats.
//   * W/H/D = mesh bbox in metres at scale 1; Sink = fraction of the scaled height buried under the terrain.
//   * CullCm = HISM max draw distance (cm).  P24 trimmed the tiny stuff (grass / clutter / small rocks) from
//     100-250 m down to 45-90 m and shrubs/rocks/faces to 140-420 m: a 16k-triangle tuft is invisible detail
//     beyond a few dozen metres, and the frame budget is better spent on the dense NEAR field the streamer
//     generates around the camera.  Trees keep 700-900 m silhouettes.
//   * P25 (user: "树木太小，应该随机放大，还有其他物体也一样"): MinSc / MaxSc widened and raised for every
//     table.  Trees now grow to 9-24 m (was 6-12 m); boulders / shrubs / grass / clutter roll the same wide
//     range, and the P22 "wide set <= 1.0" clamp in Place() is gone (it pinned the big shrubs, rock faces and
//     grass rows to scale <= 1 - those were the objects that still read as small in the field).
// =================================================================================================
// ============================================================================
// 单条散布资产定义
//   Mesh   网格名（SM_FH_xxx，资产位于 /Game/FuelRace/Scatter/ 下）
//   W/H/D  原始包围盒宽/高/深（米）
//   Weight 选取权重（越大越常出现；P30 后枯树/树墩权重减半）
//   MinSc/MaxSc 原始缩放下限/上限（米制 1 倍基准；实际用 FHScaleRange 扩展到 ×5 上限）
//   Sink   埋入地面的高度比例（防止悬空、贴合坡面）
//   CullCm 最大绘制距离（厘米）
//   TexCount 材质槽/贴图数量（1 = T_FH_<Name>_diff；>1 为 _diff1..）
//   bFoliage 是否使用带 Alpha 的植被母材质（有 T_FH_<Name>_diff_alpha 遮罩）
//   TexBase  拆分变体的父贴图基准名（nullptr 时按 Mesh 名推断）
// ============================================================================
struct FFHScatterDef
{
	const TCHAR* Mesh;
	float W, H, D;   // mesh bbox in metres (Tools/ph_forge_models.json)
	float Weight;
	float MinSc, MaxSc;
	// 下沉比例：实例埋入地下的高度占缩放后总高的比例（0.05–0.35），用于贴地、消除坡面缝隙
	float Sink;      // fraction of the scaled height buried under the terrain surface
	// 最大绘制距离（厘米）：超出后 HISM 不再渲染该实例（草 45–90m，灌木/岩石 140–420m，树 700–900m）
	float CullCm;    // end cull distance (cm)
	int32 TexCount;  // material slots / diffuse textures (1 = T_FH_<Name>_diff, extra _diff1..)
	bool bFoliage;   // masked foliage master (has T_FH_<Name>_diff_alpha)
	// P27: split variant meshes (SM_FH_<Name>V<k>, one FBX per specimen inside a multi-object glb) re-use their
	// parent model's texture set -> TexBase = TEXT("T_FH_<Parent>_diff").  nullptr = derive from Mesh as before.
	// P27 拆分变体（SM_FH_<Name>V<k>）复用父模型贴图集：填写 "T_FH_<Parent>_diff"；nullptr 表示按 Mesh 名推断
	const TCHAR* TexBase = nullptr;
};

namespace FuelScatterDefs
{
	// GFH_Cliffs (scanned thin-shell cliff shells, SM_FH_NamaqualandCliff01/02) are deliberately NOT placed
	// anywhere any more (P14: "s3赛道旁出现的薄壳未闭合岩石，需要去掉"); the uassets stay in the project.
	// ── 岩石类：Namaqualand 巨石/圆石、Boulder、RockFace 岩壁、SandRocks 沙地碎石（不含已弃用的薄壳崖壁）──
	inline const FFHScatterDef GFH_Rocks[] = {
		{ TEXT("SM_FH_NamaqualandBoulder02"), 2.53f, 0.88f, 1.23f, 1.15f, 0.95f, 2.30f, 0.16f, 34000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder03"), 2.41f, 1.47f, 3.07f, 1.15f, 0.85f, 2.10f, 0.18f, 36000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder04"), 2.52f, 1.90f, 2.50f, 1.05f, 0.85f, 2.10f, 0.16f, 36000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder05"), 1.36f, 0.54f, 0.75f, 1.25f, 1.00f, 2.60f, 0.18f, 28000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder06"), 0.67f, 0.65f, 1.21f, 1.20f, 1.00f, 2.80f, 0.20f, 22000.f, 1, false },
		{ TEXT("SM_FH_Boulder01"),            1.27f, 1.00f, 1.83f, 1.05f, 0.95f, 2.40f, 0.16f, 28000.f, 1, false },
		{ TEXT("SM_FH_RockFace02"),           2.71f, 2.47f, 2.13f, 0.65f, 1.00f, 2.10f, 0.20f, 44000.f, 1, false },
		{ TEXT("SM_FH_RockFace01"),           4.95f, 3.56f, 3.83f, 0.35f, 1.00f, 2.00f, 0.20f, 52000.f, 1, false },
		{ TEXT("SM_FH_SandRocksSmall01"),     4.63f, 0.53f, 3.88f, 0.75f, 1.00f, 2.10f, 0.24f, 30000.f, 1, false },
		// P27-SPLIT-PARENT { TEXT("SM_FH_NamaqualandBoulders01"), 1.06f, 0.25f, 0.59f, 0.95f, 1.00f, 2.80f, 0.22f, 16000.f, 1, false }
		{ TEXT("SM_FH_NamaqualandBoulders01V1"), 0.36f, 0.25f, 0.55f, 0.4750f, 1.00f, 2.80f, 0.22f, 16000.0f, 1, false, TEXT("T_FH_NamaqualandBoulders01_diff") },
		{ TEXT("SM_FH_NamaqualandBoulders01V2"), 0.34f, 0.21f, 0.59f, 0.4750f, 1.20f, 3.35f, 0.22f, 16000.0f, 1, false, TEXT("T_FH_NamaqualandBoulders01_diff") },
	};

	// P88：真实地貌山体崖壁（本地 PolyForge 新下载的 mountainside / coastal_cliff_02，10.5m / 10.05m 高岩块）。
	// 与 P14 弃用的 NamaqualandCliff 薄壳不同，这两块岩体本身有约 5.25m / 8.65m 厚的扫描体量；仍按“岩面朝下坡、
	// 背面深埋山体、按足迹最低点加重下沉”定向放置，避免任何浮空或背面穿帮。由远层独立崖壁通道定向放置。
	inline const FFHScatterDef GFH_MountainCliffs[] = {
		{ TEXT("SM_FH_Mountainside"),    10.21f, 10.52f, 5.25f, 1.00f, 1.00f, 2.00f, 0.24f, 110000.f, 1, false },
		{ TEXT("SM_FH_CoastalCliff02"),  40.93f, 10.05f, 8.65f, 0.35f, 1.00f, 2.00f, 0.22f, 110000.f, 1, false },
	};

	// P86：植物根部沙堆——程序化生成的 2m 直径 × 0.30m 高沙丘（底心枢轴），由 Code 在各植物/棕榈实例
	// 根部按植株冠幅比例附带实例化（不进随机选取池，无碰撞、不投影）；贴图 /Game/FuelRace/Textures/T_FH_SandMound_diff[_N]
	inline const FFHScatterDef GFH_SandMound = {
		TEXT("SM_FH_SandMound"), 2.00f, 0.30f, 2.00f, 1.0f, 1.0f, 1.0f, 0.10f, 16000.f, 1, false
	};

	// medium / large desert plants (alpha-masked foliage where Poly Haven ships an opacity map)
	// ── 中大型沙漠植物：灌木（Shrub / Rooibos / Searsia / Othonna / Didelta）、箭袋树、花、枯树、树桩、棕榈树（谷地专用） ──
	inline const FFHScatterDef GFH_Plants[] = {
		// P27-SPLIT-PARENT { TEXT("SM_FH_Shrub02"),              6.05f, 1.70f, 2.29f, 1.10f, 0.85f, 2.00f, 0.05f, 20000.f, 1, true }
		{ TEXT("SM_FH_Shrub02V1"), 1.31f, 1.69f, 1.64f, 0.2750f, 0.86f, 2.01f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_Shrub02_diff") },
		{ TEXT("SM_FH_Shrub02V2"), 1.11f, 1.51f, 1.28f, 0.2750f, 0.96f, 2.26f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_Shrub02_diff") },
		{ TEXT("SM_FH_Shrub02V3"), 1.77f, 1.31f, 2.29f, 0.2750f, 1.10f, 2.59f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_Shrub02_diff") },
		{ TEXT("SM_FH_Shrub02V4"), 1.08f, 1.23f, 1.10f, 0.2750f, 1.18f, 2.77f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_Shrub02_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_WildRooibosBush"),      2.28f, 0.54f, 0.84f, 1.35f, 0.95f, 2.20f, 0.05f, 14000.f, 1, true }
		{ TEXT("SM_FH_WildRooibosBushV1"), 0.70f, 0.54f, 0.84f, 0.2700f, 0.95f, 2.20f, 0.05f, 14000.0f, 1, true, TEXT("T_FH_WildRooibosBush_diff") },
		{ TEXT("SM_FH_WildRooibosBushV2"), 0.52f, 0.54f, 0.47f, 0.2700f, 0.95f, 2.20f, 0.05f, 14000.0f, 1, true, TEXT("T_FH_WildRooibosBush_diff") },
		{ TEXT("SM_FH_WildRooibosBushV3"), 0.42f, 0.45f, 0.47f, 0.2700f, 1.15f, 2.65f, 0.05f, 14000.0f, 1, true, TEXT("T_FH_WildRooibosBush_diff") },
		{ TEXT("SM_FH_WildRooibosBushV4"), 0.33f, 0.42f, 0.38f, 0.2700f, 1.22f, 2.83f, 0.05f, 14000.0f, 1, true, TEXT("T_FH_WildRooibosBush_diff") },
		{ TEXT("SM_FH_WildRooibosBushV5"), 0.28f, 0.31f, 0.17f, 0.2700f, 1.68f, 3.88f, 0.05f, 14000.0f, 1, true, TEXT("T_FH_WildRooibosBush_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_SearsiaLucida"),        4.78f, 2.34f, 2.84f, 0.95f, 0.80f, 1.90f, 0.05f, 24000.f, 1, true }
		{ TEXT("SM_FH_SearsiaLucidaV1"), 1.81f, 2.34f, 1.97f, 0.1357f, 0.80f, 1.90f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		{ TEXT("SM_FH_SearsiaLucidaV2"), 1.46f, 1.99f, 1.52f, 0.1357f, 0.94f, 2.23f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		{ TEXT("SM_FH_SearsiaLucidaV3"), 1.51f, 1.68f, 1.25f, 0.1357f, 1.11f, 2.65f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		{ TEXT("SM_FH_SearsiaLucidaV4"), 1.09f, 1.42f, 0.95f, 0.1357f, 1.31f, 3.12f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		{ TEXT("SM_FH_SearsiaLucidaV5"), 1.03f, 1.02f, 0.72f, 0.1357f, 1.83f, 4.34f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		{ TEXT("SM_FH_SearsiaLucidaV6"), 0.66f, 0.74f, 0.48f, 0.1357f, 2.53f, 6.02f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		{ TEXT("SM_FH_SearsiaLucidaV7"), 0.38f, 0.79f, 0.33f, 0.1357f, 2.38f, 5.65f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_SearsiaLucida_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_OthonnaCerarioides"),   3.97f, 1.97f, 1.80f, 0.95f, 0.85f, 2.00f, 0.05f, 24000.f, 1, true }
		{ TEXT("SM_FH_OthonnaCerarioidesV1"), 1.10f, 1.97f, 1.03f, 0.1357f, 0.85f, 2.00f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		{ TEXT("SM_FH_OthonnaCerarioidesV2"), 1.01f, 1.77f, 1.05f, 0.1357f, 0.95f, 2.23f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		{ TEXT("SM_FH_OthonnaCerarioidesV3"), 0.72f, 1.44f, 0.95f, 0.1357f, 1.17f, 2.75f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		{ TEXT("SM_FH_OthonnaCerarioidesV4"), 0.66f, 1.15f, 0.57f, 0.1357f, 1.45f, 3.42f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		{ TEXT("SM_FH_OthonnaCerarioidesV5"), 0.56f, 0.96f, 0.46f, 0.1357f, 1.75f, 4.11f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		{ TEXT("SM_FH_OthonnaCerarioidesV6"), 0.39f, 0.68f, 0.46f, 0.1357f, 2.46f, 5.79f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		{ TEXT("SM_FH_OthonnaCerarioidesV7"), 0.50f, 0.46f, 0.44f, 0.1357f, 3.40f, 8.00f, 0.05f, 24000.0f, 1, true, TEXT("T_FH_OthonnaCerarioides_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_DideltaSpinosa"),       2.12f, 2.07f, 4.56f, 0.55f, 0.80f, 1.80f, 0.05f, 28000.f, 1, true }
		{ TEXT("SM_FH_DideltaSpinosaV1"), 2.12f, 2.07f, 1.86f, 0.1833f, 0.80f, 1.80f, 0.05f, 28000.0f, 1, true, TEXT("T_FH_DideltaSpinosa_diff") },
		{ TEXT("SM_FH_DideltaSpinosaV2"), 1.27f, 1.30f, 1.57f, 0.1833f, 1.27f, 2.86f, 0.05f, 28000.0f, 1, true, TEXT("T_FH_DideltaSpinosa_diff") },
		{ TEXT("SM_FH_DideltaSpinosaV3"), 0.82f, 0.94f, 1.06f, 0.1833f, 1.77f, 3.99f, 0.05f, 28000.0f, 1, true, TEXT("T_FH_DideltaSpinosa_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_SearsiaBurchellii"),    8.36f, 3.25f, 5.05f, 0.40f, 0.75f, 1.60f, 0.05f, 38000.f, 1, true }
		{ TEXT("SM_FH_SearsiaBurchelliiV1"), 4.16f, 3.24f, 5.05f, 0.1333f, 0.75f, 1.61f, 0.05f, 38000.0f, 1, true, TEXT("T_FH_SearsiaBurchellii_diff") },
		{ TEXT("SM_FH_SearsiaBurchelliiV2"), 3.58f, 2.59f, 2.61f, 0.1333f, 0.94f, 2.01f, 0.05f, 38000.0f, 1, true, TEXT("T_FH_SearsiaBurchellii_diff") },
		{ TEXT("SM_FH_SearsiaBurchelliiV3"), 1.66f, 1.94f, 2.27f, 0.1333f, 1.26f, 2.69f, 0.05f, 38000.0f, 1, true, TEXT("T_FH_SearsiaBurchellii_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_LeipoldtiaSchultzei"),  2.31f, 0.32f, 0.81f, 0.65f, 0.85f, 1.90f, 0.05f, 20000.f, 1, true }
		{ TEXT("SM_FH_LeipoldtiaSchultzeiV1"), 0.93f, 0.31f, 0.81f, 0.2167f, 0.88f, 1.97f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_LeipoldtiaSchultzei_diff") },
		{ TEXT("SM_FH_LeipoldtiaSchultzeiV2"), 0.57f, 0.18f, 0.64f, 0.2167f, 1.55f, 3.45f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_LeipoldtiaSchultzei_diff") },
		{ TEXT("SM_FH_LeipoldtiaSchultzeiV3"), 0.59f, 0.20f, 0.61f, 0.2167f, 1.35f, 3.02f, 0.05f, 20000.0f, 1, true, TEXT("T_FH_LeipoldtiaSchultzei_diff") },
		{ TEXT("SM_FH_QuiverTree01"),         1.18f, 2.72f, 0.97f, 1.00f, 1.20f, 2.80f, 0.04f, 34000.f, 2, false },
		{ TEXT("SM_FH_QuiverTree02"),         0.87f, 1.47f, 0.88f, 0.90f, 1.00f, 2.30f, 0.04f, 26000.f, 1, true },
		// P27-SPLIT-PARENT { TEXT("SM_FH_FlowerGazania"),        1.48f, 0.17f, 0.70f, 0.60f, 0.80f, 1.80f, 0.04f, 14000.f, 1, true }
		{ TEXT("SM_FH_FlowerGazaniaV1"), 0.14f, 0.04f, 0.13f, 0.0750f, 3.02f, 6.80f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV2"), 0.21f, 0.05f, 0.27f, 0.0750f, 2.83f, 6.38f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV3"), 0.24f, 0.07f, 0.19f, 0.0750f, 1.97f, 4.43f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV4"), 0.25f, 0.10f, 0.27f, 0.0750f, 1.36f, 3.06f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV5"), 0.24f, 0.11f, 0.19f, 0.0750f, 1.27f, 2.86f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV6"), 0.31f, 0.11f, 0.31f, 0.0750f, 1.24f, 2.78f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV7"), 0.27f, 0.12f, 0.29f, 0.0750f, 1.10f, 2.47f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		{ TEXT("SM_FH_FlowerGazaniaV8"), 0.34f, 0.17f, 0.33f, 0.0750f, 0.82f, 1.84f, 0.04f, 14000.0f, 1, true, TEXT("T_FH_FlowerGazania_diff") },
		// P30 (user: "棕榈树和枯树、树墩的数量都减半"): weights of the dead-tree trunks / stump halved vs P27
		// (DeadTreeTrunk02 0.40->0.20, TreeStump01 0.50->0.25, DeadTreeTrunk 0.55->0.275, DeadQuiverTrunk 0.85->0.425).
		{ TEXT("SM_FH_DeadTreeTrunk02"),      4.05f, 1.06f, 1.06f, 0.20f, 0.80f, 1.70f, 0.08f, 22000.f, 1, false },
		{ TEXT("SM_FH_TreeStump01"),          1.43f, 0.57f, 1.59f, 0.25f, 0.80f, 1.70f, 0.08f, 16000.f, 1, false },
		{ TEXT("SM_FH_DeadTreeTrunk"),        3.05f, 0.29f, 0.28f, 0.275f, 0.90f, 1.90f, 0.08f, 16000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverTrunk"),      0.31f, 1.99f, 0.27f, 0.425f, 0.90f, 2.00f, 0.06f, 14000.f, 1, false },
		// P27-SPLIT-PARENT { TEXT("SM_FH_DryBranchesMedium01"),  1.06f, 0.34f, 1.30f, 0.75f, 0.90f, 2.00f, 0.08f, 10000.f, 1, false }
		{ TEXT("SM_FH_DryBranchesMedium01V1"), 0.32f, 0.34f, 1.30f, 0.2500f, 0.90f, 2.00f, 0.08f, 10000.0f, 1, false, TEXT("T_FH_DryBranchesMedium01_diff") },
		{ TEXT("SM_FH_DryBranchesMedium01V2"), 0.15f, 0.14f, 1.04f, 0.2500f, 2.15f, 4.79f, 0.08f, 10000.0f, 1, false, TEXT("T_FH_DryBranchesMedium01_diff") },
		{ TEXT("SM_FH_DryBranchesMedium01V3"), 0.13f, 0.14f, 0.78f, 0.2500f, 2.14f, 4.76f, 0.08f, 10000.0f, 1, false, TEXT("T_FH_DryBranchesMedium01_diff") },
	};

	// P22/P23/P25: external Poly Haven trees replace the retired built-in SM_Sinai_Palm.  3 material slots per tree
	// (bark / leaves / branches), opaque leaves -> M_SinaiGround, TexCount = 3.  Planted only on the flat floor
	// of deep valleys ("不要在坡上放置，要放置到谷地") and grown to real wadi-tree stature (P25: 9 - 24 m tall).
	// ── 外部 Poly Haven 树木（替代已删除的内置 SM_Sinai_Palm）：每棵 3 个材质槽（树皮/树叶/枝干），
	// 不透明叶片 -> M_SinaiGround，TexCount = 3；仅种在深谷平坦谷底（不在坡上），P25 起可长到 9–24m ──
	inline const FFHScatterDef GFH_Trees[] = {
		{ TEXT("SM_FH_IslandTree01"),   4.75f, 5.03f, 4.82f, 1.00f, 2.80f, 4.80f, 0.03f, 92000.f, 3, false }, // 14.1 - 24.1 m
		{ TEXT("SM_FH_IslandTree02"),   4.13f, 3.41f, 4.07f, 1.10f, 3.00f, 5.20f, 0.03f, 84000.f, 3, false }, // 10.2 - 17.7 m
		{ TEXT("SM_FH_IslandTree03"),   2.97f, 2.62f, 2.91f, 1.05f, 3.40f, 5.80f, 0.03f, 76000.f, 3, false }, // 8.9 - 15.2 m
		{ TEXT("SM_FH_TreeSmall02"),    2.92f, 4.56f, 4.30f, 0.90f, 3.00f, 5.00f, 0.03f, 84000.f, 3, false }, // 13.7 - 22.8 m
	};

	// grass tufts / weeds / low shrubs (alpha-masked M_SinaiFoliage; no shadow casting, short cull distance)
	// ── 草丛/杂草/低矮灌木（Alpha 遮罩植被材质 M_SinaiFoliage，不投射阴影，裁切距离较短）──
	inline const FFHScatterDef GFH_Grass[] = {
		// P27-SPLIT-PARENT { TEXT("SM_FH_GrassMedium01"),   5.61f, 0.33f, 0.34f, 1.00f, 0.90f, 1.90f, 0.06f, 8000.f, 1, true }
		{ TEXT("SM_FH_GrassMedium01V1"), 0.32f, 0.15f, 0.33f, 0.0588f, 2.02f, 4.27f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V2"), 0.28f, 0.17f, 0.28f, 0.0588f, 1.76f, 3.71f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V3"), 0.28f, 0.14f, 0.26f, 0.0588f, 2.09f, 4.42f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V4"), 0.22f, 0.22f, 0.22f, 0.0588f, 1.36f, 2.88f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V5"), 0.19f, 0.18f, 0.20f, 0.0588f, 1.67f, 3.52f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V6"), 0.19f, 0.14f, 0.20f, 0.0588f, 2.05f, 4.32f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V7"), 0.18f, 0.14f, 0.16f, 0.0588f, 2.12f, 4.48f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V8"), 0.17f, 0.10f, 0.19f, 0.0588f, 2.97f, 6.27f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V9"), 0.16f, 0.32f, 0.16f, 0.0588f, 0.92f, 1.94f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V10"), 0.15f, 0.29f, 0.14f, 0.0588f, 1.04f, 2.19f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V11"), 0.15f, 0.24f, 0.13f, 0.0588f, 1.26f, 2.66f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V12"), 0.07f, 0.11f, 0.07f, 0.0588f, 2.65f, 5.60f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V13"), 0.02f, 0.06f, 0.03f, 0.0588f, 3.60f, 7.60f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V14"), 0.02f, 0.08f, 0.03f, 0.0588f, 3.60f, 7.60f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V15"), 0.04f, 0.05f, 0.09f, 0.0588f, 3.60f, 7.60f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V16"), 0.09f, 0.05f, 0.07f, 0.0588f, 3.60f, 7.60f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		{ TEXT("SM_FH_GrassMedium01V17"), 0.06f, 0.05f, 0.07f, 0.0588f, 3.60f, 7.60f, 0.06f, 8000.0f, 1, true, TEXT("T_FH_GrassMedium01_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_GrassMedium02"),   1.31f, 0.43f, 0.41f, 1.10f, 0.95f, 2.00f, 0.06f, 6500.f, 1, true }
		{ TEXT("SM_FH_GrassMedium02V1"), 0.12f, 0.16f, 0.12f, 0.2200f, 2.60f, 5.48f, 0.06f, 6500.0f, 1, true, TEXT("T_FH_GrassMedium02_diff") },
		{ TEXT("SM_FH_GrassMedium02V2"), 0.18f, 0.18f, 0.20f, 0.2200f, 2.27f, 4.78f, 0.06f, 6500.0f, 1, true, TEXT("T_FH_GrassMedium02_diff") },
		{ TEXT("SM_FH_GrassMedium02V3"), 0.26f, 0.23f, 0.25f, 0.2200f, 1.76f, 3.71f, 0.06f, 6500.0f, 1, true, TEXT("T_FH_GrassMedium02_diff") },
		{ TEXT("SM_FH_GrassMedium02V4"), 0.32f, 0.26f, 0.36f, 0.2200f, 1.57f, 3.31f, 0.06f, 6500.0f, 1, true, TEXT("T_FH_GrassMedium02_diff") },
		{ TEXT("SM_FH_GrassMedium02V5"), 0.36f, 0.40f, 0.43f, 0.2200f, 1.01f, 2.13f, 0.06f, 6500.0f, 1, true, TEXT("T_FH_GrassMedium02_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_GrassBermuda01"),  1.69f, 0.14f, 0.16f, 1.00f, 1.00f, 2.20f, 0.06f, 5000.f, 1, false }
		{ TEXT("SM_FH_GrassBermuda01V1"), 0.07f, 0.03f, 0.08f, 0.0476f, 4.00f, 8.80f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V2"), 0.07f, 0.04f, 0.06f, 0.0476f, 3.26f, 7.16f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V3"), 0.04f, 0.04f, 0.07f, 0.0476f, 3.18f, 7.00f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V4"), 0.04f, 0.10f, 0.03f, 0.0476f, 1.43f, 3.14f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V5"), 0.05f, 0.07f, 0.02f, 0.0476f, 1.87f, 4.11f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V6"), 0.06f, 0.07f, 0.09f, 0.0476f, 2.09f, 4.60f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V7"), 0.06f, 0.10f, 0.02f, 0.0476f, 1.37f, 3.02f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V8"), 0.07f, 0.08f, 0.04f, 0.0476f, 1.69f, 3.71f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V9"), 0.04f, 0.11f, 0.03f, 0.0476f, 1.24f, 2.73f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V10"), 0.07f, 0.15f, 0.05f, 0.0476f, 1.00f, 2.20f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V11"), 0.08f, 0.13f, 0.05f, 0.0476f, 1.10f, 2.43f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V12"), 0.04f, 0.09f, 0.04f, 0.0476f, 1.52f, 3.35f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V13"), 0.07f, 0.15f, 0.08f, 0.0476f, 1.00f, 2.20f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V14"), 0.00f, 0.15f, 0.01f, 0.0476f, 1.00f, 2.20f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V15"), 0.00f, 0.15f, 0.01f, 0.0476f, 1.00f, 2.20f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V16"), 0.08f, 0.03f, 0.03f, 0.0476f, 4.00f, 8.80f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V17"), 0.08f, 0.05f, 0.04f, 0.0476f, 3.04f, 6.70f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V18"), 0.05f, 0.06f, 0.04f, 0.0476f, 2.55f, 5.60f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V19"), 0.06f, 0.06f, 0.03f, 0.0476f, 2.55f, 5.60f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V20"), 0.03f, 0.09f, 0.02f, 0.0476f, 1.54f, 3.38f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		{ TEXT("SM_FH_GrassBermuda01V21"), 0.04f, 0.07f, 0.03f, 0.0476f, 2.03f, 4.46f, 0.06f, 5000.0f, 1, false, TEXT("T_FH_GrassBermuda01_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_Dandelion01"),     4.21f, 0.17f, 0.26f, 0.60f, 0.95f, 1.90f, 0.06f, 5500.f, 1, true }
		{ TEXT("SM_FH_Dandelion01V1"), 0.22f, 0.16f, 0.26f, 0.1200f, 0.98f, 1.97f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_Dandelion01_diff") },
		{ TEXT("SM_FH_Dandelion01V2"), 0.20f, 0.11f, 0.22f, 0.1200f, 1.42f, 2.83f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_Dandelion01_diff") },
		{ TEXT("SM_FH_Dandelion01V3"), 0.17f, 0.10f, 0.17f, 0.1200f, 1.60f, 3.20f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_Dandelion01_diff") },
		{ TEXT("SM_FH_Dandelion01V4"), 0.12f, 0.06f, 0.14f, 0.1200f, 2.94f, 5.87f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_Dandelion01_diff") },
		{ TEXT("SM_FH_Dandelion01V5"), 0.21f, 0.05f, 0.20f, 0.1200f, 3.44f, 6.87f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_Dandelion01_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_WeedPlant02"),     2.12f, 0.07f, 0.29f, 0.90f, 1.00f, 2.20f, 0.06f, 4500.f, 1, true }
		{ TEXT("SM_FH_WeedPlant02V1"), 0.22f, 0.07f, 0.29f, 0.1800f, 1.00f, 2.20f, 0.06f, 4500.0f, 1, true, TEXT("T_FH_WeedPlant02_diff") },
		{ TEXT("SM_FH_WeedPlant02V2"), 0.19f, 0.07f, 0.20f, 0.1800f, 1.03f, 2.26f, 0.06f, 4500.0f, 1, true, TEXT("T_FH_WeedPlant02_diff") },
		{ TEXT("SM_FH_WeedPlant02V3"), 0.14f, 0.06f, 0.14f, 0.1800f, 1.27f, 2.80f, 0.06f, 4500.0f, 1, true, TEXT("T_FH_WeedPlant02_diff") },
		{ TEXT("SM_FH_WeedPlant02V4"), 0.15f, 0.04f, 0.11f, 0.1800f, 1.79f, 3.95f, 0.06f, 4500.0f, 1, true, TEXT("T_FH_WeedPlant02_diff") },
		{ TEXT("SM_FH_WeedPlant02V5"), 0.12f, 0.04f, 0.06f, 0.1800f, 1.75f, 3.85f, 0.06f, 4500.0f, 1, true, TEXT("T_FH_WeedPlant02_diff") },
		{ TEXT("SM_FH_Shrub04"),         0.58f, 0.22f, 0.15f, 0.95f, 0.95f, 2.00f, 0.06f, 6000.f, 1, true },
	};

	// low ground cover: tiny stones / leaves / succulents / flowers (cheap, short cull distance, no shadow)
	// ── 地被杂物：小石子、落叶、多肉、小花等（开销低、裁切距离短、不投影）──
	inline const FFHScatterDef GFH_Clutter[] = {
		// P27-SPLIT-PARENT { TEXT("SM_FH_NamaqualandRocks01"),   1.45f, 0.15f, 0.22f, 1.10f, 1.00f, 2.60f, 0.25f, 8000.f, 1, false }
		{ TEXT("SM_FH_NamaqualandRocks01V1"), 0.23f, 0.15f, 0.22f, 0.2750f, 1.00f, 2.60f, 0.25f, 8000.0f, 1, false, TEXT("T_FH_NamaqualandRocks01_diff") },
		{ TEXT("SM_FH_NamaqualandRocks01V2"), 0.22f, 0.08f, 0.16f, 0.2750f, 1.81f, 4.70f, 0.25f, 8000.0f, 1, false, TEXT("T_FH_NamaqualandRocks01_diff") },
		{ TEXT("SM_FH_NamaqualandRocks01V3"), 0.21f, 0.09f, 0.17f, 0.2750f, 1.76f, 4.59f, 0.25f, 8000.0f, 1, false, TEXT("T_FH_NamaqualandRocks01_diff") },
		{ TEXT("SM_FH_NamaqualandRocks01V4"), 0.20f, 0.12f, 0.16f, 0.2750f, 1.21f, 3.15f, 0.25f, 8000.0f, 1, false, TEXT("T_FH_NamaqualandRocks01_diff") },
		{ TEXT("SM_FH_Rock07"),               0.17f, 0.14f, 0.32f, 0.95f, 1.00f, 2.60f, 0.25f, 7000.f, 1, false },
		{ TEXT("SM_FH_Rock09"),               0.07f, 0.03f, 0.14f, 0.80f, 1.00f, 2.90f, 0.25f, 5500.f, 1, false },
		{ TEXT("SM_FH_Stone01"),              0.15f, 0.07f, 0.09f, 0.85f, 1.00f, 2.60f, 0.25f, 5500.f, 1, false },
		// P27-SPLIT-PARENT { TEXT("SM_FH_NamaqualandStones01"),  1.02f, 0.08f, 0.11f, 0.65f, 0.90f, 2.20f, 0.35f, 9000.f, 1, false }
		{ TEXT("SM_FH_NamaqualandStones01V1"), 0.08f, 0.04f, 0.06f, 0.1300f, 1.89f, 4.63f, 0.35f, 9000.0f, 1, false, TEXT("T_FH_NamaqualandStones01_diff") },
		{ TEXT("SM_FH_NamaqualandStones01V2"), 0.15f, 0.08f, 0.08f, 0.1300f, 0.90f, 2.20f, 0.35f, 9000.0f, 1, false, TEXT("T_FH_NamaqualandStones01_diff") },
		{ TEXT("SM_FH_NamaqualandStones01V3"), 0.10f, 0.06f, 0.10f, 0.1300f, 1.26f, 3.09f, 0.35f, 9000.0f, 1, false, TEXT("T_FH_NamaqualandStones01_diff") },
		{ TEXT("SM_FH_NamaqualandStones01V4"), 0.12f, 0.04f, 0.08f, 0.1300f, 1.95f, 4.76f, 0.35f, 9000.0f, 1, false, TEXT("T_FH_NamaqualandStones01_diff") },
		{ TEXT("SM_FH_NamaqualandStones01V5"), 0.11f, 0.08f, 0.11f, 0.1300f, 0.94f, 2.29f, 0.35f, 9000.0f, 1, false, TEXT("T_FH_NamaqualandStones01_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_BarkDebris01"),         1.21f, 0.11f, 0.67f, 0.55f, 0.90f, 2.00f, 0.15f, 7000.f, 1, false }
		{ TEXT("SM_FH_BarkDebris01V1"), 0.19f, 0.07f, 0.40f, 0.1375f, 1.50f, 3.33f, 0.15f, 7000.0f, 1, false, TEXT("T_FH_BarkDebris01_diff") },
		{ TEXT("SM_FH_BarkDebris01V2"), 0.20f, 0.09f, 0.47f, 0.1375f, 1.12f, 2.50f, 0.15f, 7000.0f, 1, false, TEXT("T_FH_BarkDebris01_diff") },
		{ TEXT("SM_FH_BarkDebris01V3"), 0.15f, 0.10f, 0.57f, 0.1375f, 1.01f, 2.24f, 0.15f, 7000.0f, 1, false, TEXT("T_FH_BarkDebris01_diff") },
		{ TEXT("SM_FH_BarkDebris01V4"), 0.14f, 0.11f, 0.61f, 0.1375f, 0.91f, 2.02f, 0.15f, 7000.0f, 1, false, TEXT("T_FH_BarkDebris01_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_CheiridopsisSucculent"), 2.16f, 0.27f, 0.96f, 0.90f, 1.00f, 2.20f, 0.05f, 7000.f, 1, false }
		{ TEXT("SM_FH_CheiridopsisSucculentV1"), 0.20f, 0.18f, 0.18f, 0.1000f, 1.46f, 3.21f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV2"), 0.24f, 0.17f, 0.24f, 0.1000f, 1.62f, 3.56f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV3"), 0.24f, 0.20f, 0.26f, 0.1000f, 1.37f, 3.02f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV4"), 0.35f, 0.26f, 0.35f, 0.1000f, 1.06f, 2.33f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV5"), 0.39f, 0.23f, 0.35f, 0.1000f, 1.18f, 2.61f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV6"), 0.45f, 0.23f, 0.40f, 0.1000f, 1.17f, 2.57f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV7"), 0.51f, 0.27f, 0.42f, 0.1000f, 1.00f, 2.21f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV8"), 0.60f, 0.24f, 0.53f, 0.1000f, 1.13f, 2.50f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		{ TEXT("SM_FH_CheiridopsisSucculentV9"), 0.51f, 0.27f, 0.55f, 0.1000f, 1.02f, 2.23f, 0.05f, 7000.0f, 1, false, TEXT("T_FH_CheiridopsisSucculent_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_CrystallineIceplant"),  1.69f, 0.08f, 0.74f, 0.80f, 1.00f, 2.40f, 0.06f, 5500.f, 1, true }
		{ TEXT("SM_FH_CrystallineIceplantV1"), 0.28f, 0.08f, 0.32f, 0.1000f, 1.00f, 2.40f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV2"), 0.28f, 0.07f, 0.31f, 0.1000f, 1.21f, 2.91f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV3"), 0.27f, 0.06f, 0.23f, 0.1000f, 1.33f, 3.20f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV4"), 0.14f, 0.04f, 0.18f, 0.1000f, 2.11f, 5.05f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV5"), 0.15f, 0.03f, 0.11f, 0.1000f, 2.86f, 6.86f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV6"), 0.11f, 0.03f, 0.09f, 0.1000f, 2.86f, 6.86f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV7"), 0.11f, 0.03f, 0.09f, 0.1000f, 2.76f, 6.62f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		{ TEXT("SM_FH_CrystallineIceplantV8"), 0.05f, 0.02f, 0.06f, 0.1000f, 4.00f, 9.60f, 0.06f, 5500.0f, 1, true, TEXT("T_FH_CrystallineIceplant_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_DryQuiverLeaf"),        0.40f, 0.42f, 0.19f, 0.60f, 1.00f, 2.20f, 0.08f, 5000.f, 1, false }
		{ TEXT("SM_FH_DryQuiverLeafV1"), 0.14f, 0.42f, 0.19f, 0.3000f, 1.00f, 2.20f, 0.08f, 5000.0f, 1, false, TEXT("T_FH_DryQuiverLeaf_diff") },
		{ TEXT("SM_FH_DryQuiverLeafV2"), 0.13f, 0.40f, 0.15f, 0.3000f, 1.06f, 2.32f, 0.08f, 5000.0f, 1, false, TEXT("T_FH_DryQuiverLeaf_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_FlowerEmpodium"),       1.32f, 0.27f, 0.28f, 0.70f, 1.00f, 2.20f, 0.05f, 5000.f, 1, true }
		{ TEXT("SM_FH_FlowerEmpodiumV1"), 0.22f, 0.27f, 0.25f, 0.1400f, 1.01f, 2.22f, 0.05f, 5000.0f, 1, true, TEXT("T_FH_FlowerEmpodium_diff") },
		{ TEXT("SM_FH_FlowerEmpodiumV2"), 0.18f, 0.19f, 0.20f, 0.1400f, 1.41f, 3.11f, 0.05f, 5000.0f, 1, true, TEXT("T_FH_FlowerEmpodium_diff") },
		{ TEXT("SM_FH_FlowerEmpodiumV3"), 0.22f, 0.18f, 0.16f, 0.1400f, 1.51f, 3.32f, 0.05f, 5000.0f, 1, true, TEXT("T_FH_FlowerEmpodium_diff") },
		{ TEXT("SM_FH_FlowerEmpodiumV4"), 0.19f, 0.17f, 0.19f, 0.1400f, 1.61f, 3.54f, 0.05f, 5000.0f, 1, true, TEXT("T_FH_FlowerEmpodium_diff") },
		{ TEXT("SM_FH_FlowerEmpodiumV5"), 0.11f, 0.15f, 0.17f, 0.1400f, 1.84f, 4.04f, 0.05f, 5000.0f, 1, true, TEXT("T_FH_FlowerEmpodium_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_FlowerHeliophila"),     2.75f, 0.40f, 1.42f, 0.45f, 1.00f, 2.20f, 0.07f, 7500.f, 1, true }
		{ TEXT("SM_FH_FlowerHeliophilaV1"), 1.66f, 0.40f, 1.42f, 0.1500f, 1.00f, 2.21f, 0.07f, 7500.0f, 1, true, TEXT("T_FH_FlowerHeliophila_diff") },
		{ TEXT("SM_FH_FlowerHeliophilaV2"), 0.67f, 0.38f, 0.60f, 0.1500f, 1.07f, 2.35f, 0.07f, 7500.0f, 1, true, TEXT("T_FH_FlowerHeliophila_diff") },
		{ TEXT("SM_FH_FlowerHeliophilaV3"), 0.34f, 0.27f, 0.27f, 0.1500f, 1.48f, 3.26f, 0.07f, 7500.0f, 1, true, TEXT("T_FH_FlowerHeliophila_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_FlowerStinkkruid"),     1.71f, 0.18f, 0.30f, 0.70f, 1.00f, 2.20f, 0.06f, 5000.f, 1, true }
		{ TEXT("SM_FH_FlowerStinkkruidV1"), 0.35f, 0.18f, 0.30f, 0.1750f, 1.02f, 2.25f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerStinkkruid_diff") },
		{ TEXT("SM_FH_FlowerStinkkruidV2"), 0.25f, 0.15f, 0.21f, 0.1750f, 1.18f, 2.59f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerStinkkruid_diff") },
		{ TEXT("SM_FH_FlowerStinkkruidV3"), 0.21f, 0.15f, 0.19f, 0.1750f, 1.22f, 2.69f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerStinkkruid_diff") },
		{ TEXT("SM_FH_FlowerStinkkruidV4"), 0.22f, 0.12f, 0.22f, 0.1750f, 1.44f, 3.17f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerStinkkruid_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_FlowerUrsinia"),        2.19f, 0.17f, 0.34f, 0.70f, 1.00f, 2.20f, 0.06f, 5000.f, 1, true }
		{ TEXT("SM_FH_FlowerUrsiniaV1"), 0.42f, 0.16f, 0.34f, 0.1400f, 1.04f, 2.28f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerUrsinia_diff") },
		{ TEXT("SM_FH_FlowerUrsiniaV2"), 0.28f, 0.13f, 0.26f, 0.1400f, 1.30f, 2.85f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerUrsinia_diff") },
		{ TEXT("SM_FH_FlowerUrsiniaV3"), 0.26f, 0.15f, 0.20f, 0.1400f, 1.13f, 2.49f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerUrsinia_diff") },
		{ TEXT("SM_FH_FlowerUrsiniaV4"), 0.19f, 0.13f, 0.15f, 0.1400f, 1.28f, 2.81f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerUrsinia_diff") },
		{ TEXT("SM_FH_FlowerUrsiniaV5"), 0.14f, 0.07f, 0.16f, 0.1400f, 2.30f, 5.05f, 0.06f, 5000.0f, 1, true, TEXT("T_FH_FlowerUrsinia_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_Shrub03"),              1.37f, 0.40f, 0.15f, 0.55f, 0.90f, 2.00f, 0.08f, 6500.f, 1, true }
		{ TEXT("SM_FH_Shrub03V1"), 0.20f, 0.40f, 0.15f, 0.1375f, 0.90f, 2.00f, 0.08f, 6500.0f, 1, true, TEXT("T_FH_Shrub03_diff") },
		{ TEXT("SM_FH_Shrub03V2"), 0.18f, 0.35f, 0.12f, 0.1375f, 1.02f, 2.27f, 0.08f, 6500.0f, 1, true, TEXT("T_FH_Shrub03_diff") },
		{ TEXT("SM_FH_Shrub03V3"), 0.10f, 0.30f, 0.11f, 0.1375f, 1.18f, 2.63f, 0.08f, 6500.0f, 1, true, TEXT("T_FH_Shrub03_diff") },
		{ TEXT("SM_FH_Shrub03V4"), 0.11f, 0.26f, 0.09f, 0.1375f, 1.41f, 3.12f, 0.08f, 6500.0f, 1, true, TEXT("T_FH_Shrub03_diff") },
		// P27-SPLIT-PARENT { TEXT("SM_FH_Shrub01"),              2.59f, 0.40f, 0.22f, 0.45f, 0.90f, 1.90f, 0.08f, 9000.f, 1, true }
		{ TEXT("SM_FH_Shrub01V1"), 0.18f, 0.35f, 0.17f, 0.0500f, 1.04f, 2.20f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V2"), 0.23f, 0.40f, 0.20f, 0.0500f, 0.91f, 1.92f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V3"), 0.11f, 0.25f, 0.11f, 0.0500f, 1.45f, 3.05f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V4"), 0.09f, 0.12f, 0.10f, 0.0500f, 3.10f, 6.55f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V5"), 0.09f, 0.18f, 0.11f, 0.0500f, 1.97f, 4.15f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V6"), 0.14f, 0.20f, 0.15f, 0.0500f, 1.79f, 3.78f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V7"), 0.16f, 0.29f, 0.17f, 0.0500f, 1.22f, 2.59f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V8"), 0.18f, 0.33f, 0.17f, 0.0500f, 1.08f, 2.29f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_Shrub01V9"), 0.23f, 0.37f, 0.21f, 0.0500f, 0.97f, 2.04f, 0.08f, 9000.0f, 1, true, TEXT("T_FH_Shrub01_diff") },
		{ TEXT("SM_FH_DeadQuiverBranch01"),   0.25f, 0.44f, 0.23f, 0.65f, 0.90f, 2.00f, 0.08f, 7000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverBranch02"),   0.29f, 0.53f, 0.20f, 0.65f, 0.90f, 2.00f, 0.08f, 7000.f, 1, false },
	};

	// desert-rally outpost items (crates / barrels / pots) — kept for a future outpost pass, not streamed.
	// ── 沙漠拉力前哨站道具（木箱/油桶/陶罐）：暂不参与流式散布，留给未来的前哨站场景使用 ──
	inline const FFHScatterDef GFH_Items[] = {
		{ TEXT("SM_FH_WoodenCrate01"),        0.83f, 0.35f, 0.41f, 1.00f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenCrate02"),        0.53f, 0.46f, 1.17f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenBarrels01"),      4.44f, 0.96f, 3.34f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 3, false },
		{ TEXT("SM_FH_OldMilitaryCrate"),     1.82f, 0.30f, 0.98f, 0.65f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_Barrel03"),             0.63f, 0.93f, 0.64f, 0.70f, 0.80f, 1.20f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_CeramicPot"),           0.66f, 0.37f, 0.50f, 0.60f, 0.80f, 1.30f, 0.03f, 30000.f, 1, false },
		{ TEXT("SM_FH_BrassPot01"),           0.30f, 0.29f, 0.30f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
		{ TEXT("SM_FH_WoodenBucket01"),       0.37f, 0.55f, 0.34f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
	};

	// P47（用户：“零星加一些动物的尸骸白骨进游戏中，不要加太多”）：动物遗骸/白骨，独立稀疏通道（IdsBone）按 ~1/8 平方公里
	// 的概率撒在路肩 5..55m 的平坦沙地上；程序化网格（ArtSource/Blender/build_bone_meshes.py）原始尺寸仅 0.2~0.36m，
	// 经 FHScaleRange ×2.6..5.0 后在世界中约 0.55~1.8m；贴图 T_FH_Bone*_diff/_N/_arm 走 M_SinaiGround 常规 PBR 通道。
	// ── 动物遗骸/白骨表（角兽头骨 / 肋骨架 / 长骨+椎骨堆）──
	inline const FFHScatterDef GFH_Bones[] = {
		{ TEXT("SM_FH_BoneSkull"),   0.215f, 0.148f, 0.240f, 1.00f, 1.00f, 1.90f, 0.12f, 18000.f, 1, false },
		{ TEXT("SM_FH_BoneRibcage"), 0.360f, 0.174f, 0.205f, 0.85f, 1.00f, 1.90f, 0.12f, 18000.f, 1, false },
		{ TEXT("SM_FH_BonePile"),    0.283f, 0.054f, 0.300f, 1.25f, 1.00f, 1.90f, 0.12f, 16000.f, 1, false },
	};

	// =================================================================================================
	// P92 沙漠生态丰富（PolyForge / Poly Haven CC0 新资产，2k 贴图，2026-12-31）。这四张表都不进入旧的随机
	//   候选池（IdsPlant/IdsClut/IdsRock*），改由 GenerateCell 的生态专带按地形带定向放置，不挤占原有物种密度：
	//   · GFH_EcoRiparian：绿洲水岸/树丛湿生植物（蕨、白屈菜花毯、长春花、酢浆草地被）——只长在水边 1.08~1.72 倍
	//     池岸环带且高于水位 ≥1cm，盐碱/陡坡/水下拒绝（下方为逐株变体，每株按真实成株尺寸表定缩放）。
	//   · GFH_EcoDeadwood：枯根/倒木残骸（两套根团、单根、树桩）——树丛外圈 1~3 件 + 干河床/洼地零星撒布，
	//     KindClutter 非岩石类（P84 按高度给实体碰撞/可撞翻），成为绿洲“枯荣同框”的生态闭环。
	//   · GFH_EcoCoast：红海海岸礁石/潮间带岩架——只落在海陆过渡带（高程 8~320cm 且 180/420m 探测环内见海见陆），
	//     近层放 SM_FH_CoastRocks05 中小型礁块，远层放 02/03/04 大型岩架，作为实心岩石并保持离路净空。
	//   · bbox 尺寸为 UE 导入日志 size_m (W= X 宽, H= Z 高, D= Y 深)，缩放范围由 ScatterPerAsset.ini 精确控制。
	// =================================================================================================
	// P92-3（用户：“丰富沙漠生态”后实机发现水岸几乎看不到植物）：PolyHaven 这 4 个 glTF 其实是**多株幼苗散落在一个 1~2m 包围盒里**
	//   （每株仅 6~40cm），整包合并成一个网格后即便整体放大 2~7 倍，单株仍然只有十几厘米——看着像沙粒。已按 P27 的同类做法用
	//   ph_forge_gltf2fbx.py 逐株拆成单株变体 SM_FH_*V<k>（同一图集 TexBase=T_FH_<父>_diff），每株按真实成株尺寸单独缩放：
	//   · Fern02V1..V4：单丛蕨 0.55~0.99m 宽 → ×1.4~2.4 = 0.8~2.4m 宽、0.4~1.0m 高
	//   · Celandine01V1..V5：单丛白屈菜 0.19~0.28m → ×2.6~4.4 = 0.5~1.2m 宽、0.33~0.82m 高（黄花花毯）
	//   · PeriwinklePlantV1..V6：单株长春花 0.10~0.26m 宽/0.16~0.41m 高 → ×2.0~3.4 = 0.2~0.9m 宽、0.32~1.4m 高（紫花）
	//   · ShrubSorrel01V1..V11：单株酢浆草 2~7cm → ×3.0~5.0 = 6~36cm 地被小丛
	inline const FFHScatterDef GFH_EcoRiparian[] = {
		{ TEXT("SM_FH_Fern02V1"),          0.55f, 0.29f, 0.61f, 0.1500f, 1.40f, 2.40f, 0.08f, 22000.f, 1, true, TEXT("T_FH_Fern02_diff") },
		{ TEXT("SM_FH_Fern02V2"),          0.99f, 0.43f, 0.89f, 0.3500f, 1.40f, 2.40f, 0.08f, 22000.f, 1, true, TEXT("T_FH_Fern02_diff") },
		{ TEXT("SM_FH_Fern02V3"),          0.87f, 0.35f, 0.77f, 0.3000f, 1.40f, 2.40f, 0.08f, 22000.f, 1, true, TEXT("T_FH_Fern02_diff") },
		{ TEXT("SM_FH_Fern02V4"),          0.57f, 0.21f, 0.59f, 0.2000f, 1.40f, 2.40f, 0.08f, 22000.f, 1, true, TEXT("T_FH_Fern02_diff") },
		{ TEXT("SM_FH_Celandine01V1"),     0.28f, 0.19f, 0.23f, 0.2500f, 2.60f, 4.40f, 0.04f, 16000.f, 1, true, TEXT("T_FH_Celandine01_diff") },
		{ TEXT("SM_FH_Celandine01V2"),     0.25f, 0.15f, 0.31f, 0.1500f, 2.60f, 4.40f, 0.04f, 16000.f, 1, true, TEXT("T_FH_Celandine01_diff") },
		{ TEXT("SM_FH_Celandine01V3"),     0.26f, 0.18f, 0.19f, 0.3000f, 2.60f, 4.40f, 0.04f, 16000.f, 1, true, TEXT("T_FH_Celandine01_diff") },
		{ TEXT("SM_FH_Celandine01V4"),     0.19f, 0.15f, 0.22f, 0.2000f, 2.60f, 4.40f, 0.04f, 16000.f, 1, true, TEXT("T_FH_Celandine01_diff") },
		{ TEXT("SM_FH_Celandine01V5"),     0.19f, 0.12f, 0.22f, 0.1000f, 2.60f, 4.40f, 0.04f, 16000.f, 1, true, TEXT("T_FH_Celandine01_diff") },
		{ TEXT("SM_FH_PeriwinklePlantV1"), 0.26f, 0.40f, 0.32f, 0.2500f, 2.00f, 3.40f, 0.06f, 18000.f, 1, false, TEXT("T_FH_PeriwinklePlant_diff") },
		{ TEXT("SM_FH_PeriwinklePlantV2"), 0.23f, 0.41f, 0.23f, 0.2500f, 2.00f, 3.40f, 0.06f, 18000.f, 1, false, TEXT("T_FH_PeriwinklePlant_diff") },
		{ TEXT("SM_FH_PeriwinklePlantV3"), 0.17f, 0.30f, 0.15f, 0.2000f, 2.00f, 3.40f, 0.06f, 18000.f, 1, false, TEXT("T_FH_PeriwinklePlant_diff") },
		{ TEXT("SM_FH_PeriwinklePlantV4"), 0.16f, 0.27f, 0.18f, 0.1500f, 2.00f, 3.40f, 0.06f, 18000.f, 1, false, TEXT("T_FH_PeriwinklePlant_diff") },
		{ TEXT("SM_FH_PeriwinklePlantV5"), 0.11f, 0.21f, 0.14f, 0.1000f, 2.00f, 3.40f, 0.06f, 18000.f, 1, false, TEXT("T_FH_PeriwinklePlant_diff") },
		{ TEXT("SM_FH_PeriwinklePlantV6"), 0.10f, 0.16f, 0.09f, 0.0500f, 2.00f, 3.40f, 0.06f, 18000.f, 1, false, TEXT("T_FH_PeriwinklePlant_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V1"),   0.04f, 0.06f, 0.06f, 0.1200f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V2"),   0.07f, 0.05f, 0.06f, 0.1200f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V3"),   0.04f, 0.04f, 0.04f, 0.1000f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V4"),   0.06f, 0.05f, 0.05f, 0.1200f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V5"),   0.06f, 0.05f, 0.05f, 0.1000f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V6"),   0.03f, 0.02f, 0.05f, 0.0800f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V7"),   0.02f, 0.04f, 0.02f, 0.0600f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V8"),   0.02f, 0.04f, 0.03f, 0.0600f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V9"),   0.03f, 0.04f, 0.02f, 0.0600f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V10"),  0.02f, 0.05f, 0.02f, 0.0600f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
		{ TEXT("SM_FH_ShrubSorrel01V11"),  0.02f, 0.06f, 0.01f, 0.0600f, 3.00f, 5.00f, 0.05f, 12000.f, 1, true, TEXT("T_FH_ShrubSorrel01_diff") },
	};
	inline const FFHScatterDef GFH_EcoDeadwood[] = {
		{ TEXT("SM_FH_RootCluster01"),   4.12f, 1.51f, 2.68f, 0.80f, 0.70f, 1.30f, 0.22f, 26000.f, 1, false },
		{ TEXT("SM_FH_RootCluster02"),   2.38f, 0.20f, 2.71f, 1.00f, 1.00f, 2.00f, 0.18f, 18000.f, 1, false },
		{ TEXT("SM_FH_SingleRoot"),      0.56f, 0.18f, 1.84f, 1.20f, 1.00f, 2.00f, 0.25f, 16000.f, 1, false },
		{ TEXT("SM_FH_TreeStump02"),     1.52f, 0.52f, 1.39f, 0.80f, 1.00f, 1.80f, 0.20f, 24000.f, 1, false },
	};
	inline const FFHScatterDef GFH_EcoCoast[] = {
		{ TEXT("SM_FH_CoastRocks05"),     4.04f, 1.33f,  3.75f, 1.00f, 0.70f, 1.45f, 0.18f, 35000.f, 1, false },
		{ TEXT("SM_FH_CoastLandRocks02"), 4.89f, 1.40f, 10.45f, 0.90f, 0.70f, 1.20f, 0.20f, 42000.f, 1, false },
		{ TEXT("SM_FH_CoastLandRocks03"), 8.98f, 1.53f,  5.63f, 0.90f, 0.65f, 1.10f, 0.20f, 42000.f, 1, false },
		{ TEXT("SM_FH_CoastLandRocks04"), 9.96f, 0.85f, 11.50f, 0.80f, 0.60f, 1.00f, 0.25f, 38000.f, 1, false },
	};

	// 各资产表的条目数量（编译期常量，供散布流式系统循环使用）
	inline constexpr int32 NumRocks = UE_ARRAY_COUNT(GFH_Rocks);
	inline constexpr int32 NumMountainCliffs = UE_ARRAY_COUNT(GFH_MountainCliffs);
	inline constexpr int32 NumPlants = UE_ARRAY_COUNT(GFH_Plants);
	inline constexpr int32 NumTrees = UE_ARRAY_COUNT(GFH_Trees);
	inline constexpr int32 NumGrass = UE_ARRAY_COUNT(GFH_Grass);
	inline constexpr int32 NumClutter = UE_ARRAY_COUNT(GFH_Clutter);
	inline constexpr int32 NumItems = UE_ARRAY_COUNT(GFH_Items);
	inline constexpr int32 NumBones = UE_ARRAY_COUNT(GFH_Bones);
	inline constexpr int32 NumEcoRiparian = UE_ARRAY_COUNT(GFH_EcoRiparian);
	inline constexpr int32 NumEcoDeadwood = UE_ARRAY_COUNT(GFH_EcoDeadwood);
	inline constexpr int32 NumEcoCoast = UE_ARRAY_COUNT(GFH_EcoCoast);
}