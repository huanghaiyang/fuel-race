// ============================================================================
// 文件：FuelSinaiProps.cpp
// 所属模块：西奈地图（实例化网格批处理 SpawnISM/SpawnTexturedISM/SpawnPropISM；历史版赛道道具布置 BuildProps）
// 文件职责：
//   1. SpawnISM(MeshName, Xf, RockColor, SignVariant)：为一批 SM_Sinai_* 网格创建 UInstancedStaticMeshComponent
//      （Movable、无碰撞、不投影重叠事件、投影），用 Host->ApplyPalette 按岩石色+橙霓虹做调色板染色（SignVariant 选择标识样式），
//      AddInstances 后登记到 SinaiISMs。碰撞由 Host->RegisterISMKnockables / RegisterISMColliders / RegisterRockISM 另行注册。
//   2. SpawnTexturedISM(MeshName, Xf, TexName, UVScale)：为带贴图 PBR 的网格（砂岩悬崖/巨石/扫描岩石）创建 ISM，
//      用 MakeSurfaceMID(M_SinaiGround, TexName, "cliff|<贴图>|<UVScale>", UVScale) 生成 MID 并套到所有材质槽
//      （UVScale 把网格烘焙的盒式 UV 换算成 T_Sinai_Cliff / T_PH_*_diff 的世界平铺尺度）。
//   3. SpawnPropISM(MeshName, Xf)：Sculta 高精度摆件（SM_Prop_*，自带 PBR MI_Prop_*）合批为 ISM——不经过 ApplyPalette，
//      保留原画 albedo/normal/roughness；SetCullDistances(0, 42000) 即 420m 裁剪距离；登记 SinaiISMs。
//   4. BuildProps()【P14 用户要求“去掉赛道上的所有地面以上物体”后整段退役：bSinaiTrackPropsEnabled=false，仅打印日志返回】。
//      保留的旧逻辑供参考，内容为 Event 0 十赛段的全套赛道家具：
//      - 龙门：1 个发车龙门 + 9 个赛段门（SS10 放大 1.34 倍）+ 终点拱门，全部注册两条塔腿碰撞；
//      - 路牌与赞助商围挡（可撞飞 RegisterPropKnockable 85）、看台（有向盒碰撞）；
//      - 实例批：水马路障、旗杆（同时 BuildClothFlags 布料旗）、沙丘标记、帐篷、轮胎堆、棕榈、巨石、灌木、悬崖/台地/尖峰、
//        建筑 A-D 与清真寺、扫描悬崖 PH_Cliff01/02 与扫描巨石 PH_Boulder1..5；
//      - 旗杆沿各门两侧、SS1 起步直道与 SS10 终点大道成排；SS2/SS8 沙丘标记；水马线（带间隔缺口）；
//      - 中段维修营地（每赛段 2 处，仅选直道：±55m 方向点积≥0.985 且 110m 窗口偏离弦线 ≤1.3m；帐篷×2+轮胎堆+旗杆×2+集装箱+棕榈）；
//      - SS10 沙姆沙伊赫城市街区（前排 21.5m 建筑线、后排 48.5m 天际线；右侧 17 栋 C A B D 循环、左侧 16 栋含清真寺）、
//        棕榈长廊（16.4..17.4m，避开 6 个看台跨）；
//      - 巨石（Boulder_A/B 8k 三面、T_Sinai_Cliff）、高精度层状砂岩悬崖/台地/尖峰（按赛道分布，SS3 峡谷两侧崖壁 + 槽底
//        密排崖块，SS7 山脊尖峰/岩崖/台地，SS5/SS9/SS2 远景背景）、每个赛段一个地标（拱门/天文台/风机/电台塔/集装箱/补给站）；
//      - Poly Haven CC0 扫描悬崖与 2.5m 扫描巨石（2K PBR、Nanite）；全部经过 RouteClear 校验不落在任何赛段路面走廊内；
//      - 所有实例按类型提交并注册碰撞（可撞飞小件 vs 实心静态；岩石用 RegisterRockISM/NudgeRocksClearOfRoute 推离路线
//        保持 8.8m 净空）；另外三个西奈赛事（Event 3 耐力赛、4 冲刺杯、5 卡姆辛狂飙）各有自己的发车门、终点门与旗道。
//   注：“西奈巨石改用高精度砂岩 Boulder_A/B”“不再散布 SM_Scrub / SM_Rock_04/05 / 内置 SM_Sinai_Palm / SM_Sinai_LampPost”
//   等注释说明了 P11/P22 的替换与移除。
// ============================================================================

// Sinai desert rally map (Event 0) — every builder and runtime state that belongs to THIS map only.
// Extracted from FuelWorld.cpp so each map lives in its own file / actor. AFuelWorld keeps shared services
// (prop factory SpawnPropAt/ApplyPalette, scene collider registry, lighting, weather, sandstorm, particles).
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Async/ParallelFor.h"
#include "FuelSinaiInternal.h"


// =================================================================================================
// Instanced-mesh batches
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::SpawnISM
// 作用：把一批同网格实例（Xf 为空或 Host 无效直接返回 nullptr）合批为一个 ISM：加载网格（缺失告警）→ 新建并注册组件、挂
//   SceneRoot、Movable、关碰撞、不产生重叠事件、投影 → Host->ApplyPalette 调色板染色（RockColor + 橙霓虹，SignVariant）→
//   AddInstances → 登记 SinaiISMs → 返回。物理碰撞由调用方用 Host->RegisterISMKnockables/RegisterISMColliders 单独注册。
// ----------------------------------------------------------------------------
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant)
{
	if (Xf.Num() == 0 || !Host) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing Sinai ISM mesh: %s"), MeshName);
		return nullptr;
	}
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// ── 调色板染色（主色 RockColor + 发光/标识色橙霓虹，SignVariant 选标识变体），然后写入实例 ──
	Host->ApplyPalette(ISM, RockColor, FuelSinaiLocal::OrangeNeon, false, SignVariant);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::SpawnTexturedISM
// 作用：把一批带贴图 PBR 的网格（砂岩悬崖/台地/尖峰/巨石、Poly Haven 扫描岩石）合批为 ISM，统一套用 MakeSurfaceMID 基于
//   M_SinaiGround 生成的 PBR 材质（Tiled：Tex + Tex_N，UVScale 换算网格盒式/自带 UV 到世界平铺尺寸），登记 SinaiISMs。
// ----------------------------------------------------------------------------
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale)
{
	// ── 空批次直接返回；网格缺失告警 ──
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing Sinai textured ISM mesh: %s"), MeshName);
		return nullptr;
	}
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// Tiled PBR material: M_SinaiGround with Tex + Tex_N (e.g. T_Sinai_Cliff / T_Sinai_Cliff_N, or Poly Haven
	// T_PH_Cliff02_diff / _N with their own baked UVs at UVScale 1).
	// ── 材质缓存键 cliff|<贴图>|<UVScale>；MID 套到 ISM 的所有材质槽 ──
	const FString Key = FString::Printf(TEXT("cliff|%s|%.2f"), TexName, UVScale);
	if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TexName, *Key, UVScale))
	{
		const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
		for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
	}
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}


// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildCheckpointGates（P56）
// 作用：给西奈 4 场赛事的每个检查点重新立起拱门（P14 退役 BuildProps 时一并消失的门架）：
//   - Event 0 西奈拉力赛：起点 SM_Sinai_Gantry + GateControls 前 9 个门 SM_Sinai_Gantry（第 9 个门放大 1.34 倍贴合 SS10 终点大道）
//     + 最后一个门 SM_Sinai_FinishGate；
//   - Event 3 耐力赛 / 4 冲刺杯 / 5 卡姆辛狂飙：起点龙门 + 每个检查点一个拱门（最后一个门用 SM_Sinai_FinishGate）。
//   位置取 FFuelTracks::GateAnchor（沿路线挑平地/坡顶，不在斜坡腰上），朝向取锚点切线；门架按实际两立柱位置分别量地形高度：
//   Z = 两腿地面中点 − 12cm（两腿都落地、不悬空），Roll = −atan2(h右 − h左, 2×立柱跨距)（绕切线滚转，让横梁贴合横坡，不再一腿悬空）。
//   每条腿注册 OBB 碰撞（RegisterGantryLegs），车可从门洞中间穿过。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildCheckpointGates()
{
	using namespace FuelSinaiLocal;
	if (!Host) return;
	const FLinearColor GateSteel(0.30f, 0.29f, 0.28f, 1.f);
	// ── PlaceGate：按锚点摆放一扇门架并注册两腿碰撞；HalfSpanM 为未缩放时立柱半跨距（与 RegisterGantryLegs 同一口径）──
	auto PlaceGate = [this, GateSteel](const TCHAR* MeshName, int32 Ev, int32 Ctrl, float Scale, int32 Variant, float LegHalfXM, float LegHalfYM, float LegHeightM, float HalfSpanM)
	{
		const FGateAnchor& A = FFuelTracks::GateAnchor(Ev, Ctrl);
		const FVector R(-A.Dir.Y, A.Dir.X, 0.f);
		const float SpanCm = HalfSpanM * 100.f * Scale;
		const float HL = FFuelTerrain::SinaiMeshHeightCm(A.PosCm.X - R.X * SpanCm, A.PosCm.Y - R.Y * SpanCm);
		const float HR = FFuelTerrain::SinaiMeshHeightCm(A.PosCm.X + R.X * SpanCm, A.PosCm.Y + R.Y * SpanCm);
		// ── 落地：Z 取两立柱地面中点再下沉 12cm；滚转按右/左立柱高差（FRotationMatrix 下 +Roll 压右腿，故取负角）──
		const float Z = 0.5f * (HL + HR) - 12.f;
		const float RollDeg = -FMath::RadiansToDegrees(FMath::Atan2(HR - HL, 2.f * SpanCm));
		const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(A.Dir.Y, A.Dir.X));
		const FString AssetPath = FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), MeshName, MeshName);
		if (UStaticMeshComponent* G = Host->SpawnPropAt(AssetPath, FVector(A.PosCm.X, A.PosCm.Y, Z), FRotator(0.f, YawDeg, RollDeg), Scale, GateSteel, OrangeNeon, false, Variant))
		{
			Host->RegisterGantryLegs(G, HalfSpanM, LegHalfXM, LegHalfYM, LegHeightM);
			UE_LOG(LogTemp, Log, TEXT("[FR-GATE] placed %s E%d ctrl=%d scale=%.2f z=%.0f roll=%.1f legH=%.2f/%.2f"), MeshName, Ev, Ctrl, Scale, Z, RollDeg, HL * 0.01f, HR * 0.01f);
		}
	};

	// ── Event 0 西奈拉力赛：发车龙门 + 9 个赛段门（第 9 个门 = SS10 终点大道，放大 1.34 倍）+ 终点拱门 ──
	PlaceGate(TEXT("SM_Sinai_Gantry"), 0, 0, 1.0f, 0, 0.98f, 1.35f, 4.2f, 8.5f);
	const int32 GateN0 = FFuelTracks::GateCount(0);
	for (int32 G = 0; G < GateN0; ++G)
	{
		const int32 Ctrl = FFuelTracks::GateControl(0, G);
		if (G == GateN0 - 1) PlaceGate(TEXT("SM_Sinai_FinishGate"), 0, Ctrl, 1.0f, 9, 1.32f, 1.45f, 4.6f, 11.0f);
		else PlaceGate(TEXT("SM_Sinai_Gantry"), 0, Ctrl, (G == 8) ? 1.34f : 1.0f, G + 1, 0.98f, 1.35f, 4.2f, 8.5f);
	}

	// ── Event 3 耐力赛 / 4 冲刺杯 / 5 卡姆辛狂飙：起点龙门 + 每个检查点一个拱门（最后一个门为终点拱门）──
	static const int32 ExtraEvents[3] = { 3, 4, 5 };
	for (int32 Ei = 0; Ei < 3; ++Ei)
	{
		const int32 Ev = ExtraEvents[Ei];
		PlaceGate(TEXT("SM_Sinai_Gantry"), Ev, 0, 1.0f, 0, 0.98f, 1.35f, 4.2f, 8.5f);
		const int32 GateN = FFuelTracks::GateCount(Ev);
		for (int32 G = 0; G < GateN; ++G)
		{
			const int32 Ctrl = FFuelTracks::GateControl(Ev, G);
			if (G == GateN - 1) PlaceGate(TEXT("SM_Sinai_FinishGate"), Ev, Ctrl, 1.0f, 0, 1.32f, 1.45f, 4.6f, 11.0f);
			else PlaceGate(TEXT("SM_Sinai_Gantry"), Ev, Ctrl, 1.0f, G + 1, 0.98f, 1.35f, 4.2f, 8.5f);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[FR-GATE] checkpoint arches built: Event0=%d gates, Event3/4/5=%d/%d/%d gates (+4 start gantries)"),
		GateN0, FFuelTracks::GateCount(3), FFuelTracks::GateCount(4), FFuelTracks::GateCount(5));
}

// =================================================================================================
// Sinai desert rally props: 10 stage gates, boards, grandstands, barriers, flag rows, dune markers,
// lamps, tents, tires, palms, Sharm El-Sheikh city blocks, boulders and sponsor hoardings.
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildProps（P14 起整段退役，bSinaiTrackPropsEnabled=false）
// 作用：历史版西奈赛道道具总布置——发车/赛段/终点龙门、路牌与赞助商围挡、看台、水马、旗杆与布料旗、沙丘标记、帐篷、
//   轮胎堆、棕榈、维修营地、沙姆沙伊赫城市街区与清真寺、巨石/砂岩悬崖/台地/尖峰、Poly Haven 扫描悬崖与巨石、
//   赛段地标、其余三场西奈赛事（Event 3/4/5）的起终点装饰，以及对应的场景碰撞注册。
//   用户 P14 要求“去掉赛道上的所有地面以上物体”后不再执行：仅当开关翻回 true 时运行；地面装饰只剩低洼内的贴地动态散布
//   （BuildDesertScatter → InitScatterStream）。以下各分支的行内注释仅用于在读代码时快速定位。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildProps()
{
	// P56 (user)：检查点拱门加回来——独立于下面 P14 退役的赛道摆件总布置，一进 BuildProps 就先立拱门（不受开关影响）
	BuildCheckpointGates();
	// P14 (user): "去掉赛道上的所有地面以上物体，按照以下规则重新布置" -> the whole legacy prop pass is retired:
	// stage gantries/gates, sponsor boards, grandstands, barriers, flag rows + cloth flags, dune markers, tents, tires,
	// boulevard palms, Sharm El-Sheikh city blocks / mosque / service camps / landmarks / mesas / spires / boulders and
	// the Poly Haven scanned cliffs.  Desert dressing is now ONLY the terrain-hugging scatter inside low-lying hollows
	// (AFuelSinaiMap::BuildDesertScatter, called from BuildDecor).
	// ── P14 开关（当前 false=退役）：赛道龙门/广告牌/看台/旗杆/水马/帐篷/棕榈/城市街区/巨石/扫描悬崖等全部赛道旁地面以上道具停用；沙漠装饰只保留低洼内贴地散布（BuildDesertScatter）──
	static constexpr bool bSinaiTrackPropsEnabled = false;
	if (!bSinaiTrackPropsEnabled)
	{
		// ── 打印退役日志后直接返回 ──
		UE_LOG(LogTemp, Display, TEXT("[FR-PROPS] BuildProps retired by P14 (no above-ground objects along the stages)"));
		return;
	}
	using namespace FuelSinaiLocal;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	FFuelSinaiRouteSampler RS;
	RS.Init(0);
	auto YawOf = [](const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); };
	const FLinearColor GateSteel(0.30f, 0.29f, 0.28f, 1.f);
	const FLinearColor StandRock(0.42f, 0.39f, 0.35f, 1.f);
	const FLinearColor RedRockS(0.42f, 0.15f, 0.07f, 1.f);
	const FLinearColor WadiRock(0.32f, 0.27f, 0.21f, 1.f);
	const FLinearColor CityRock(0.62f, 0.55f, 0.44f, 1.f);
	const FLinearColor PalmRock(0.30f, 0.24f, 0.17f, 1.f);

	// ── AddProp：经 Host->SpawnPropAt 生成单个静态道具（路径 /Game/FuelRace/Meshes/<Name>，调色板 Rock+橙霓虹，Variant）──
	auto AddProp = [&](const TCHAR* MeshName, const FVector& P, float YawDeg, float Scale, const FLinearColor& Rock, int32 Variant) -> UStaticMeshComponent*
	{
		return Host->SpawnPropAt(Path(MeshName), P, FRotator(0.f, YawDeg, 0.f), Scale, Rock, OrangeNeon, false, Variant);
	};
	auto Xf = [](const FVector& P, float YawDeg, float Scale) { return FTransform(FRotator(0.f, YawDeg, 0.f), P, FVector(Scale)); };
	// Route-clearance guard: a point must keep ExtraM metres beyond the half-width of EVERY stage's road corridor
	// (not just the leg it was laid out from). Switchbacks / hairpins put another leg of the same stage right next to
	// a point that looks 15 m "off-road" in local coordinates, which is how boulders used to end up on the raceline.
	// ── RouteClear：路线净空校验——点到最近赛段道路中心线距离必须 > 该赛段路面半宽 + ExtraM 米；折返/发卡弯处相邻路段也计入，防止巨石落到行车线上 ──
	auto RouteClear = [](const FVector& Q, float ExtraM)
	{
		int32 Sg; float Dcm; FFuelTerrain::SinaiNearest(Q.X, Q.Y, Sg, Dcm);
		const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
		return Dcm > Hw + ExtraM * 100.f;
	};

	// ---------------------------------------------------------------- Gates (1 start gantry + 9 stage gates + finish arch)
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0);
		// ── 发车龙门 SM_Sinai_Gantry：位于 Event 0 起点控制点，下沉 12cm，RegisterGantryLegs 只注册两条塔腿碰撞 ──
		if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P0.X, P0.Y, FFuelTerrain::SinaiMeshHeightCm(P0.X, P0.Y) - 12.f), YawOf(D0), 1.0f, GateSteel, 0))
			Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		for (int32 B = 1; B <= 9; ++B)
		{
			const int32 Ctrl = FFuelTracks::GateControl(0, B - 1);
			const FVector P = FFuelTracks::ControlPosCm(0, Ctrl);
			const FVector D = FFuelTracks::ControlDir(0, Ctrl);
			// ── 9 个赛段门（GateControl 取控制点）；SS10 终点大道 17m 宽，第 9 个门放大 1.34 倍 ──
			const float Sc = (B == 9) ? 1.34f : 1.0f; // SS10 boulevard is 17 m wide: wider gate frame
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), Sc, GateSteel, B))
				Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		}
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, 9));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, 9));
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_FinishGate"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), 1.0f, GateSteel, 9))
				Host->RegisterGantryLegs(G, 11.0f, 1.32f, 1.45f, 4.6f);
		}
	}

	// Road boards are roadside furniture with light bracing: a car hit knocks them flying.
	// ── AddBoard：路牌 SM_Sinai_RoadBoard，轻支架可被撞飞（RegisterPropKnockable 85）──
	auto AddBoard = [&](const FVector& P, float YawDeg, float Scale, int32 Variant)
	{
		if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_RoadBoard"), P, YawDeg, Scale, GateSteel, Variant))
			Host->RegisterPropKnockable(C, 85.f);
	};

	// ---------------------------------------------------------------- Stage road boards (SS2..SS9) + sponsor hoardings
	{
		for (int32 Stage = 1; Stage <= 8; ++Stage)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			FVector D1, D2;
			const FVector P1 = RS.PosAt(Stage, FMath::Min(14.f, Len * 0.2f), &D1, HW + 4.6f);
			const FVector P2 = RS.PosAt(Stage, FMath::Min(Len * 0.5f, Len - 25.f), &D2, -(HW + 4.6f));
			AddBoard(FVector(P1.X, P1.Y, P1.Z - 6.f), YawOf(D1), 1.0f, Stage);
			AddBoard(FVector(P2.X, P2.Y, P2.Z - 6.f), YawOf(D2), 1.0f, Stage);
		}
		// Sponsor hoarding rows: SS9 gravel attack, salt flat straight, dune highway.
		// ── SponsorRow：赞助商围挡列——从 StartM 每 StepM 一块，左右交替（(I+Seed)&1），路缘外 4.4m，缩放 1.05，Variant 100+((I+Seed)%6) ──
		auto SponsorRow = [&](int32 Stage, float StartM, float StepM, int32 Count, int32 Seed)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			for (int32 I = 0; I < Count; ++I)
			{
				const float At = StartM + I * StepM;
				if (At > Len - 6.f) break;
				const float Side = ((I + Seed) & 1) ? 1.f : -1.f;
				FVector D;
				const FVector P = RS.PosAt(Stage, At, &D, Side * (HW + 4.4f));
				AddBoard(FVector(P.X, P.Y, P.Z - 6.f), YawOf(D), 1.05f, 100 + ((I + Seed) % 6));
			}
		};
		// ── 围挡调用：SS9 碎石赛段 16 块密排、SS2 沙丘公路 6 块、SS6 盐滩 5 块、SS4 海岸公路 8 块 ──
		SponsorRow(8, 10.f, 34.f, 16, 0);     // SS9 gravel attack: dense hoarding line
		SponsorRow(1, 120.f, 150.f, 6, 2);    // SS2 dune highway
		SponsorRow(5, 60.f, 80.f, 5, 1);      // SS6 salt flat
		SponsorRow(3, 380.f, 110.f, 8, 3);    // SS4 coastal road
	}

	// ---------------------------------------------------------------- Grandstands
	{
		// ── AddStand：混凝土看台 SM_Sinai_Grandstand——先过 RouteClear(6m) 再摆，朝路侧偏转 ±90°，下沉 16cm，注册有向盒碰撞；SS1 起点 3 座、SS2..SS9 每个赛段门旁 1 座、SS10 终点大道两侧各 3 座 ──
		auto AddStand = [&](int32 Stage, float AtM, float LateralM, float Scale)
		{
			FVector D;
			const FVector P = RS.PosAt(Stage, AtM, &D, LateralM);
			if (!RouteClear(P, 6.f)) return;
			const float Yaw = YawOf(D) + (LateralM > 0.f ? -90.f : 90.f);
			// Concrete grandstand block: solid oriented box collider.
			if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_Grandstand"), FVector(P.X, P.Y, P.Z - 16.f), Yaw, Scale, StandRock, -1))
				Host->RegisterPropCollider(C);
		};
		// SS1 start arena
		AddStand(0, 16.f, 21.f, 1.0f);
		AddStand(0, 46.f, 21.f, 1.0f);
		AddStand(0, 30.f, -21.f, 1.0f);
		// One stand beside every stage gate SS2..SS9 (alternating sides)
		for (int32 Stage = 1; Stage <= 8; ++Stage)
		{
			const float Side = (Stage & 1) ? 1.f : -1.f;
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage - 1) * 0.01f;
			AddStand(Stage, 20.f, Side * (HW + 9.2f), 1.0f);
		}
		// SS10 finish boulevard arena
		{
			const float Len = RS.StageLen(9);
			AddStand(9, Len - 112.f, 15.4f, 1.0f);
			AddStand(9, Len - 76.f, 15.4f, 1.0f);
			AddStand(9, Len - 40.f, 15.4f, 1.0f);
			AddStand(9, Len - 94.f, -15.4f, 1.0f);
			AddStand(9, Len - 58.f, -15.4f, 1.0f);
			AddStand(9, Len - 24.f, -15.4f, 1.0f);
		}
	}

	// ---------------------------------------------------------------- Instanced batches
	// ── 实例变换批次数组（P11 已移除 XLamp 路灯：沙漠里违和）；XRock1/2 为 Boulder_A/B，XCliff/XMesa/XSpire 为砂岩悬崖/台地/尖峰，XBldA..D/XMosque 为城市建筑；随机种子 20261220 ──
	TArray<FTransform> XBarrier, XFlag, XMarker, XTent, XTire, XPalm; // P11: XLamp (street lamps) removed — out of place in the desert
	TArray<FTransform> XRock1, XRock2, XRock3, XRock4, XRock5, XScrub;
	TArray<FTransform> XCliffA, XCliffB, XMesa, XSpire;
	TArray<FTransform> XBldA, XBldB, XBldC, XBldD, XMosque;
	// ── 固定种子 20261220：整段道具布局可复现 ──
	FRandomStream Rng(20261220);

	// Flag poles flanking every gate.
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0);
		for (int32 Sd = -1; Sd <= 1; Sd += 2)
		{
			// ── 旗杆：起点龙门两侧 ±10.4m 各一根；随后每个门（B=0..9）两侧按跨度（SS8 15m、SS10 14.5m、其余 10.4m）各一根 ──
			XFlag.Add(Xf(P0 + FVector(-D0.Y, D0.X, 0.f) * (Sd * 1040.f), YawOf(D0) - 90.f, 1.0f));
		}
		for (int32 B = 0; B <= 9; ++B)
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, B));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, B));
			const FVector R(-D.Y, D.X, 0.f);
			const float Span = (B == 8) ? 1500.f : (B == 9 ? 1450.f : 1040.f);
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				const FVector Q = P + R * (Sd * Span);
				XFlag.Add(Xf(FVector(Q.X, Q.Y, FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y)), YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Flag rows along SS1 start straight and the SS10 finish boulevard.
	{
		// ── 旗杆列：SS1 起步直道 2..200m 每 24m、SS10 终点大道 8..Len-4m 每 32m，路缘两侧各一根 ──
		for (float At = 2.f; At <= 200.f; At += 24.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				const FVector P = RS.PosAt(0, At, &D, Sd * 9.4f);
				XFlag.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
			}
		}
		const float Len = RS.StageLen(9);
		for (float At = 8.f; At <= Len - 4.f; At += 32.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				const FVector P = RS.PosAt(9, At, &D, Sd * 12.4f);
				XFlag.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Dune markers on SS2 (alternating) and SS8 maze (both sides).
	{
		// ── 沙丘标记 SM_Sinai_DuneMarker：SS2 每 31m 左右交替（横向 ±6.7m，从 26m 起），SS8 迷宫段每 27m 两侧（±6.6m）──
		const float L2 = RS.StageLen(1);
		int32 N = 0;
		for (float At = 26.f; At <= L2 - 14.f; At += 31.f, ++N)
		{
			FVector D;
			const float Side = (N & 1) ? 1.f : -1.f;
			XMarker.Add(Xf(RS.PosAt(1, At, &D, Side * 6.7f), YawOf(D) - 90.f, 1.0f));
		}
		const float L8 = RS.StageLen(7);
		for (float At = 14.f; At <= L8 - 10.f; At += 27.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				XMarker.Add(Xf(RS.PosAt(7, At, &D, Sd * 6.6f), YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Water barriers: SS1 start straight, SS4 coast road, SS10 finish boulevard.
	{
		// ── BarrierLine：沿赛段在水马路肩处（路缘外 1.05m）每 Step 摆一块水马；GapEvery>0 时每第 N 块留缺口避免长直道变成红白隧道；SideFilter=±1 只摆单侧、0 两侧 ──
		auto BarrierLine = [&](int32 Stage, float A0, float A1, float Step, int32 SideFilter, int32 GapEvery = 0)
		{
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			int32 N = 0;
			for (float At = A0; At <= A1; At += Step, ++N)
			{
				// Optional breathable gaps (every Nth unit missing) so long straights don't read as an endless red-white tunnel.
				if (GapEvery > 0 && (N % GapEvery) == (GapEvery - 1)) continue;
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					if (SideFilter != 0 && Sd != SideFilter) continue;
					FVector D;
					const FVector P = RS.PosAt(Stage, At, &D, Sd * (HW + 1.05f));
					XBarrier.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
				}
			}
		};
		// ── 水马：SS1 起步直道 2..164m；SS4 海岸两段（每 6 块留缺口）；SS10 终点大道全程 ──
		BarrierLine(0, 2.f, 164.f, 3.15f, 0);
		// SS4 coastal gravel: two shorter barrier runs with regular gaps instead of a wall-to-wall tunnel.
		{
			const float L4 = RS.StageLen(3);
			BarrierLine(3, 30.f, 104.f, 3.3f, 0, 6);
			BarrierLine(3, L4 - 100.f, L4 - 26.f, 3.3f, 0, 6);
		}
		{
			const float L10 = RS.StageLen(9);
			BarrierLine(9, 0.f, L10 - 2.f, 3.3f, 0);
		}
	}
	// P11: street lamps on SS1 / SS10 removed (user: `移除赛道旁的路灯和摆件（违和）`) — no XF_LampPost row.
	// Tents, tire stacks, palms.
	{
		FVector D;
		FVector // P0: paddock tents moved in from ~30-36 m to sit just behind the grandstand / barrier line (~22-28 m).
		// ── 帐篷（P0：从 30-36m 内移到看台/水马线后约 22-28m）、轮胎堆（起点/终点/SS3）与棕榈的零散位置 ──
		P = RS.PosAt(0, 34.f, &D, 26.5f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		P = RS.PosAt(0, 58.f, &D, 27.8f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		const float L10 = RS.StageLen(9);
		P = RS.PosAt(9, L10 - 62.f, &D, -23.5f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(9, L10 - 98.f, &D, -24.8f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(0, 24.f, &D, 29.f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(0, 68.f, &D, 29.5f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(9, L10 - 3.f, &D, 13.6f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(9, L10 - 3.f, &D, -13.6f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(2, 40.f, &D, 8.2f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(2, 46.f, &D, -8.2f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		// Palms: finish boulevard rows + start beach side + city plaza accents.
		// ── 棕榈：SS10 终点大道两侧每 21m（横向 ±11.2m，0.85..1.15 倍随机偏航）、SS1 起点海滩侧每 23m（-10.2m）；SS4 海岸两侧（30% 随机缺株、±8..12.5m，跳过靠近其他路段的点）──
		for (float At = 30.f; At <= L10 - 24.f; At += 21.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector Dd;
				const FVector Q = RS.PosAt(9, At, &Dd, Sd * 11.2f);
				XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
			}
		}
		for (float At = 8.f; At <= 168.f; At += 23.f)
		{
			FVector Dd;
			const FVector Q = RS.PosAt(0, At, &Dd, -10.2f);
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.8f, 1.1f)));
		}
		// SS4 Red Sea coast: palm clusters on both verges (scattered gaps) turn the coast road into an oasis strip.
		{
			const float L4 = RS.StageLen(3);
			// ── SS4 红海海岸：两侧棕榈群（30% 随机缺口，横向路缘外 8..12.5m），使海岸公路像绿洲带 ──
			const float HW4 = FFuelTerrain::SinaiRoadHalfWidthCm(3) * 0.01f;
			for (float At = 40.f; At <= L4 - 36.f; At += 17.f)
			{
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					if (Rng.FRand() < 0.30f) continue; // natural gaps, not a hedge
					FVector Dd4;
					const float Lat = Sd * (HW4 + Rng.FRandRange(8.0f, 12.5f));
					const FVector Q4 = RS.PosAt(3, At + Rng.FRandRange(-4.f, 4.f), &Dd4, Lat);
					int32 Sg4; float Dcm4; FFuelTerrain::SinaiNearest(Q4.X, Q4.Y, Sg4, Dcm4);
					if (Dcm4 < (HW4 + 6.0f) * 100.f) continue; // skip palms that land near another road segment on a switchback
					XPalm.Add(Xf(FVector(Q4.X, Q4.Y, Q4.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.8f, 1.25f)));
				}
			}
		}
		// Mid-stage service camps SS2..SS9: two rally service halts per stage (tent pair + tyre stack + flag pairs + container)
		// so the long desert stages no longer read as empty sand between gates.
		{
			// Guard: keep camp furniture clear of EVERY route segment (switchbacks/hairpins put another leg of the stage nearby).
			// ── 维修营地（SS2..SS9 每段 2 处，SS3 峡谷跳过）：CampOk 校验距最近路段 > MinM；仅选直道（±55m 方向点积≥0.985 且 110m 窗口内 4 个采样点偏离弦线 ≤1.3m，最多前后搜 ±144m）；每处含帐篷×2（路缘外 15.5/18.7m）、轮胎堆、旗杆×2、集装箱（实心盒碰撞）、棕榈 1 棵，并打印 [FuelRace] Camp 日志 ──
			auto CampOk = [](const FVector& Q, float MinM)
			{
				int32 Sg; float Dcm; FFuelTerrain::SinaiNearest(Q.X, Q.Y, Sg, Dcm);
				return Dcm > MinM * 100.f;
			};
			for (int32 Stage = 1; Stage <= 8; ++Stage)
			{
				if (Stage == 2) continue; // SS3 canyon slot: rock walls already at 22 m, no room for service camps
				const float CLen = RS.StageLen(Stage);
				const float CHW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
				for (int32 Camp = 0; Camp < 2; ++Camp)
				{
					// Only plant the camp on a straight-ish stretch (cars running wide out of a bend at 150+ km/h must not be
					// speared by solid tents / container). Search +-100 m around the nominal spot, skip the camp if none.
					float At = CLen * (Camp == 0 ? 0.30f : 0.68f) + Rng.FRandRange(-12.f, 12.f);
					bool bCampStraight = false;
					const float CampShifts[13] = { 0.f, 24.f, -24.f, 48.f, -48.f, 72.f, -72.f, 96.f, -96.f, 120.f, -120.f, 144.f, -144.f };
					for (int32 CTry = 0; CTry < 13 && !bCampStraight; ++CTry)
					{
						const float Cand = FMath::Clamp(At + CampShifts[CTry], 75.f, CLen - 75.f);
						FVector Dca, Dcb;
						const FVector Pa = RS.PosAt(Stage, Cand - 55.f, &Dca, 0.f);
						const FVector Pb = RS.PosAt(Stage, Cand + 55.f, &Dcb, 0.f);
						if (FVector::DotProduct(Dca.GetSafeNormal2D(), Dcb.GetSafeNormal2D()) < 0.985f) continue;
						// the whole 110 m window must hug its chord within 1.3 m, i.e. the camp sits mid-leg, >55 m from any
						// control point, so cars that run wide out of a bend rejoin long before reaching the solid props.
						const FVector Chord = (Pb - Pa).GetSafeNormal2D();
						bool bCampFlat = true;
						for (int32 CK = 1; CK <= 4 && bCampFlat; ++CK)
						{
							FVector Dcm;
							const FVector Pm = RS.PosAt(Stage, Cand - 55.f + CK * 22.f, &Dcm, 0.f);
							const FVector Rel = Pm - Pa;
							const float Along = FVector::DotProduct(Rel.GetSafeNormal2D(), Chord) * Rel.Size2D();
							const float Dev = FMath::Sqrt(FMath::Max(0.f, Rel.SizeSquared2D() - Along * Along));
							if (Dev > 130.f) bCampFlat = false;
						}
						if (bCampFlat) { At = Cand; bCampStraight = true; }
					}
					if (!bCampStraight) continue;
					const float Side = ((Stage + Camp) & 1) ? 1.f : -1.f;
					FVector DCamp;
					{
						// Dev QA: record where each camp landed (cell id + real distance to the nearest racing line).
						FVector DC0;
						const FVector C0 = RS.PosAt(Stage, At, &DC0, Side * (CHW + 26.0f));
						int32 SgC = 0; float DcmC = 0.f;
						FFuelTerrain::SinaiNearest(C0.X, C0.Y, SgC, DcmC);
						UE_LOG(LogTemp, Display, TEXT("[FuelRace] Camp SS%d#%d At=%.0f side=%.0f cell=%s tentOffRoute=%.1fm (road %.1fm) nearestStage=%d"),
							Stage + 1, Camp, At, Side, *FFuelTerrain::SinaiGridNameCm(C0.X, C0.Y), DcmC * 0.01f, CHW, SgC + 1);
					}
					// two tents, slightly staggered along the road, set well back from the run-off zone
					for (int32 T = 0; T < 2; ++T)
					{
						const FVector PT = RS.PosAt(Stage, At + T * 9.f, &DCamp, Side * (CHW + 15.5f + T * 3.2f));
						if (!CampOk(PT, CHW + 11.5f)) continue;
						XTent.Add(Xf(FVector(PT.X, PT.Y, PT.Z - 8.f), YawOf(DCamp) + (Side > 0 ? -90.f : 90.f), Rng.FRandRange(0.95f, 1.1f)));
					}
					// tyre stack + a pair of flag poles framing the camp entrance
					{
						FVector Dt;
						const FVector PTire = RS.PosAt(Stage, At - 6.f, &Dt, Side * (CHW + 10.4f));
						if (CampOk(PTire, CHW + 6.8f)) XTire.Add(Xf(FVector(PTire.X, PTire.Y, PTire.Z), YawOf(Dt), 1.0f));
					}
					for (int32 F = 0; F < 2; ++F)
					{
						FVector Df;
						const float A2 = At + (F == 0 ? -14.f : 26.f);
						const FVector PFlag = RS.PosAt(Stage, A2, &Df, Side * (CHW + 11.0f));
						if (CampOk(PFlag, CHW + 8.0f)) XFlag.Add(Xf(PFlag, YawOf(Df) - 90.f, 1.0f));
					}
					// sea container shelter (solid oriented-box collider), furthest out of all camp furniture
					{
						FVector Dc;
						const FVector PCont = RS.PosAt(Stage, At + 20.f, &Dc, Side * (CHW + 21.5f));
						if (CampOk(PCont, CHW + 15.5f))
						{
							if (UStaticMeshComponent* C = AddProp(TEXT("SM_Container"), FVector(PCont.X, PCont.Y, PCont.Z - 10.f),
								YawOf(Dc) + (Side > 0 ? -90.f : 90.f) + Rng.FRandRange(-14.f, 14.f), 1.0f, GateSteel, 0))
							{
								Host->RegisterPropCollider(C);
							}
						}
					}
					// a single palm to finish the vignette
					{
						FVector Dp;
						const FVector PPalm = RS.PosAt(Stage, At + 4.f, &Dp, Side * (CHW + 12.5f));
						if (CampOk(PPalm, CHW + 9.0f)) XPalm.Add(Xf(FVector(PPalm.X, PPalm.Y, PPalm.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
					}
				}
			}
		}
		// SS10 palm promenade: palm crowns line the outer edge of the sidewalk (16.4-17.4 m) between the kerb
		// (sidewalk ends at 15.3 m) and the 21.5 m building line; skip the six grandstand bays (13.6-18.6 m).
		// ── SS10 棕榈长廊：从终点线往回每 6.6m 一棵，左右交替，横向 16.4..17.4m（路缘与人行道之间），跳过与 6 个看台跨重叠的 ±9.5m 区域 ──
		for (int32 I = 0; I < 68; ++I)
		{
			const float DistB = 12.f + I * 6.6f;
			if (DistB > L10 - 10.f) break;
			const float Side = (I & 1) ? 1.f : -1.f;
			const float StandB[3] = { Side > 0.f ? 40.f : 24.f, Side > 0.f ? 76.f : 58.f, Side > 0.f ? 112.f : 94.f };
			bool bClash = false;
			for (int32 S = 0; S < 3; ++S) if (FMath::Abs(DistB - StandB[S]) < 9.5f) bClash = true;
			if (bClash) continue;
			FVector Dd;
			const FVector Q = RS.PosAt(9, L10 - DistB, &Dd, Side * Rng.FRandRange(16.4f, 17.4f));
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.9f, 1.2f)));
		}
	}
	// Sharm El-Sheikh city blocks along the final boulevard (both sides), mosque landmark.
	// Street section (SS10 road half width 8.5 m): road 8.5 | verge 2.6 | sidewalk 4.2 (11.1..15.3) | palm promenade
	// 16.4..17.4 | building line 21.5 m. Front-row facades sit on that line, second row is staggered behind at 48.5 m.
	// Frontages are the rebuilt mesh sizes (A 24.7, B 16.9, C 24.6, D 15.7, Mosque 20.5 m) spaced with 3.5-5 m gaps.
	{
		const float L10 = RS.StageLen(9);
		// ── 沙姆沙伊赫城市街区：街道剖面（SS10 半宽 8.5m | 路肩 2.6m | 人行道 4.2m（11.1..15.3m）| 棕榈长廊 16.4..17.4m | 建筑线 21.5m）；前排立面在 21.5m、后排错落 48.5m；网格重建尺寸 A 24.7/B 16.9/C 24.6/D 15.7/清真寺 20.5m，间距 3.5-5m ──
		const float FrontLine = 21.5f, BackLine = 48.5f;
		// ── AddBld：把一栋建筑放到侧向 LineM + 正面外伸×缩放 处（按到终点线距离 BackM 定位），朝路 ±90° + YawOff，下沉 20cm ──
		auto AddBld = [&](TArray<FTransform>& Arr, float BackM, float Side, float FaceExtM, float YawOff, float Scale, float LineM)
		{
			FVector D;
			const float Lat = Side * (LineM + FaceExtM * Scale);
			const float AtM = FMath::Clamp(L10 - BackM, 8.f, L10 - 8.f);
			const FVector P = RS.PosAt(9, AtM, &D, Lat);
			const float Yaw = YawOf(D) + (Side > 0.f ? -90.f : 90.f) + YawOff;
			Arr.Add(Xf(FVector(P.X, P.Y, P.Z - 20.f), Yaw, Scale));
		};
		// Mesh front extent measured from the pivot towards the road: A balconies, B awning, C colonnade, D canopy, Mosque steps.
		const float ExtA = 9.4f, ExtB = 10.2f, ExtC = 8.3f, ExtD = 10.4f, ExtM = 12.6f;
		struct FBldSlot { TCHAR Type; float BackM; };
		// Right side (inland): C A B D repeating, 17 blocks from 18 m before the finish line to ~430 m.
		// ── 右侧（内陆）前排 17 栋 C A B D 循环；左侧（靠海）前排 16 栋 B A C [清真寺@112m] D A C B…；后排两侧各 8 栋（48.5m 线、偏航 ±6..11°、缩放 1.00..1.04）┐ ──
		static const FBldSlot RSeq[] = {
			{ 'C', 30.3f }, { 'A', 59.0f }, { 'B', 83.3f }, { 'D', 103.0f }, { 'A', 127.2f }, { 'C', 155.8f }, { 'B', 180.0f },
			{ 'D', 199.8f }, { 'A', 224.0f }, { 'C', 252.6f }, { 'B', 276.8f }, { 'D', 296.6f }, { 'A', 320.8f }, { 'C', 349.4f },
			{ 'B', 373.6f }, { 'D', 393.4f }, { 'A', 417.6f },
		};
		// Left side (seaward): B A C [Mosque @112 m] D A C B D A C B D A C B, 16 blocks.
		static const FBldSlot LSeq[] = {
			{ 'B', 30.4f }, { 'A', 55.2f }, { 'C', 83.8f }, { 'M', 112.4f }, { 'D', 135.5f }, { 'A', 159.7f }, { 'C', 188.3f },
			{ 'B', 212.5f }, { 'D', 232.3f }, { 'A', 256.5f }, { 'C', 285.1f }, { 'B', 309.3f }, { 'D', 329.1f }, { 'A', 353.3f },
			{ 'C', 381.9f }, { 'B', 406.1f },
		};
		auto Place = [&](TCHAR Type, float BackM, float Side, float YawOff, float Scale, float LineM)
		{
			switch (Type)
			{
			case 'A': AddBld(XBldA, BackM, Side, ExtA, YawOff, Scale, LineM); break;
			case 'B': AddBld(XBldB, BackM, Side, ExtB, YawOff, Scale, LineM); break;
			case 'C': AddBld(XBldC, BackM, Side, ExtC, YawOff, Scale, LineM); break;
			case 'D': AddBld(XBldD, BackM, Side, ExtD, YawOff, Scale, LineM); break;
			default: AddBld(XMosque, BackM, Side, ExtM, YawOff, Scale, LineM); break;
			}
		};
		for (const FBldSlot& S : RSeq) Place(S.Type, S.BackM, 1.f, 0.f, 1.0f, FrontLine);
		for (const FBldSlot& S : LSeq) Place(S.Type, S.BackM, -1.f, 0.f, 1.0f, FrontLine);
		// Second-row skyline (16 blocks): 48.5 m facade line, yaw nudged +-6..11 deg and 1.00-1.04 scale for depth.
		static const FBldSlot R2[] = {
			{ 'D', 52.0f }, { 'A', 98.0f }, { 'B', 144.0f }, { 'D', 188.0f }, { 'C', 234.0f }, { 'A', 290.0f }, { 'D', 344.0f }, { 'B', 398.0f },
		};
		static const FBldSlot L2[] = {
			{ 'A', 50.0f }, { 'D', 94.0f }, { 'B', 138.0f }, { 'C', 182.0f }, { 'A', 236.0f }, { 'D', 292.0f }, { 'B', 348.0f }, { 'C', 402.0f },
		};
		static const float R2Yaw[8] = { 8.f, -10.f, 6.f, -8.f, 10.f, -6.f, 9.f, -7.f };
		static const float R2Scale[8] = { 1.04f, 1.02f, 1.00f, 1.03f, 1.04f, 1.00f, 1.02f, 1.00f };
		static const float L2Yaw[8] = { -9.f, 7.f, -11.f, 8.f, -6.f, 10.f, -8.f, 7.f };
		static const float L2Scale[8] = { 1.02f, 1.04f, 1.00f, 1.02f, 1.00f, 1.03f, 1.00f, 1.04f };
		for (int32 I = 0; I < 8; ++I)
		{
			Place(R2[I].Type, R2[I].BackM, 1.f, R2Yaw[I], R2Scale[I], BackLine);
			Place(L2[I].Type, L2[I].BackM, -1.f, L2Yaw[I], L2Scale[I], BackLine);
		}
	}
	// Boulders & crags: SS3 canyon walls, SS7 mountain, SS5 wadi, SS9 gravel shelf, SS4 coast.
	{
		// ── Rocks：沿赛段两侧（横向 LatMin..LatMax m）随机撒 Count 块巨石（最多重试 6 次直到 RouteClear(5+1.6×缩放)），下沉 25cm×缩放，随机偏航；改用高精度砂岩 Boulder_A/B（T_Sinai_Cliff PBR）──
		auto Rocks = [&](int32 Stage, int32 Count, float LatMin, float LatMax, int32 SideMode, float SMin, float SMax, float StartM, float EndM)
		{
			const float Len = RS.StageLen(Stage);
			const float A0 = FMath::Clamp(StartM, 6.f, Len - 6.f), A1 = FMath::Clamp(EndM, A0 + 1.f, Len - 6.f);
			for (int32 I = 0; I < Count; ++I)
			{
				// Pick a candidate, reject it if it lands on ANY road leg, retry a few times with fresh samples.
				for (int32 Try = 0; Try < 6; ++Try)
				{
					const float At = FMath::Lerp(A0, A1, (I + Rng.FRand()) / Count);
					const float Side = SideMode == 0 ? ((I & 1) ? 1.f : -1.f) : SideMode;
					const float Lat = Side * Rng.FRandRange(LatMin, LatMax);
					FVector Dr;
					const FVector Pr = RS.PosAt(Stage, At, &Dr, Lat);
					const float Sc = Rng.FRandRange(SMin, SMax);
					const float Yaw = Rng.FRandRange(0.f, 360.f);
					if (!RouteClear(Pr, 5.0f + 1.6f * Sc)) continue;
					const FTransform Tr = Xf(FVector(Pr.X, Pr.Y, Pr.Z - 25.f * Sc), Yaw, Sc);
					// 西奈巨石改用高精度砂岩 Boulder_A/B (8k tris, box-UV, T_Sinai_Cliff PBR)；旧 PR SM_Rock_01..05 不再散布。
					const int32 Pick = Rng.RandRange(0, 1);
					(Pick == 0 ? XRock1 : XRock2).Add(Tr);
					break;
				}
			}
		};
		Rocks(2, 16, 11.f, 26.f, 0, 1.1f, 2.6f, 20.f, 980.f);
		Rocks(6, 14, 11.f, 24.f, 0, 1.2f, 3.2f, 20.f, 920.f);
		Rocks(4, 18, 9.f, 28.f, 0, 0.6f, 1.5f, 15.f, 800.f);
		Rocks(8, 16, 8.f, 22.f, 0, 0.7f, 1.7f, 12.f, 630.f);
		Rocks(3, 12, 8.f, 20.f, -1, 0.9f, 2.2f, 120.f, 1600.f);
		// The last few entries in XRock1..3 that are larger than 3 m are moved to the giant rock meshes.
		auto UpgradeGiants = [&](TArray<FTransform>& Src, TArray<FTransform>& Dst, int32 Want)
		{
			for (int32 I = Src.Num() - 1; I >= 0 && Want > 0; --I)
			{
				if (Src[I].GetScale3D().X >= 3.0f) { Dst.Add(Src[I]); Src.RemoveAtSwap(I); --Want; }
			}
		};
		// (SM_Rock_04/05 旧的平滑巨型团块在西奈不再使用：远景岩体改由高精度砂岩 mesa / cliff / spire 承担。)
		(void)UpgradeGiants;
	}
	// High-precision layered sandstone cliffs, mesas and spires (icosphere subdiv 5-6, box-projected UVs), textured
	// with the tiled PBR rock T_Sinai_Cliff / T_Sinai_Cliff_N through SpawnTexturedISM.
	{
		// SS3 red-rock canyon: interlocking cliff modules line both rims of the slot. Each module is seated ~40% of
		// its height into the carved sandstone shelf, so fluted strata faces rise out of the canyon flank to 42-56 m
		// above the road and read as continuous towering slot walls.
		const float Len3 = RS.StageLen(2);
		for (int32 SideI = 0; SideI < 2; ++SideI)
		{
			const float Side = SideI == 0 ? 1.f : -1.f;
			int32 K = 0;
			// ── SS3 红岩峡谷高精度砂岩模块：沿槽谷两缘每 21m 一块（第 4 块为 ~50m 宽台地，外移 46m；其余崖板距路 33m），缩放 0.85..1.28，下沉 1320/1450cm×缩放；RouteClear(16m 台地 / 11m 崖板) 防落到相邻路段 ──
			for (float At = 16.f; At < Len3 - 14.f; At += 21.f, ++K)
			{
				FVector D;
				const bool bMesa = (K % 4) == 3;
				// mesas are ~50 m wide, so they sit further out; cliff slabs hug the slot rim closer in.
				const float Lat = Side * (bMesa ? 46.f + Rng.FRandRange(-3.0f, 4.0f) : 33.f + Rng.FRandRange(-3.0f, 4.0f));
				const FVector P = RS.PosAt(2, At, &D, Lat);
				const float Sc = bMesa ? Rng.FRandRange(0.85f, 1.05f) : Rng.FRandRange(0.95f, 1.28f);
				const float Yaw = YawOf(D) + 90.f + Rng.FRandRange(-16.f, 16.f);
				const FVector Q(P.X, P.Y, P.Z - (bMesa ? 1450.f : 1320.f) * Sc);
				if (!RouteClear(P, bMesa ? 16.f : 11.f)) continue; // never let a rim block land on a neighbouring leg
				if (bMesa) XMesa.Add(Xf(Q, Yaw + 180.f, Sc)); // wider flat-topped block breaks the rhythm
				else ((K & 1) == 0 ? XCliffA : XCliffB).Add(Xf(Q, Yaw, Sc));
			}
		}
		// SS7 mountain climb: sandstone crags, spires and buttes stud the shoulders below the ridge (>= 30 m off the road).
		{
			// ── SS7 盘山爬坡：路肩外 30..62m 的 12 根砂岩尖峰（下沉 380cm×缩放）、34..58m 的 5 块崖板（下沉 850cm×缩放）、90..150m 的 4 座台地（下沉 700cm×缩放），全部过 RouteClear ──
			const float Len7 = RS.StageLen(6);
			for (int32 I = 0; I < 12; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(30.f, Len7 - 30.f, (I + Rng.FRand()) / 12.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(30.f, 62.f));
				const float Sc = Rng.FRandRange(0.62f, 1.05f);
				if (!RouteClear(P, 8.f + 5.f * Sc)) continue;
				XSpire.Add(Xf(FVector(P.X, P.Y, P.Z - 380.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
			for (int32 I = 0; I < 5; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(40.f, Len7 - 40.f, (I + Rng.FRand()) / 5.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(34.f, 58.f));
				const float Sc = Rng.FRandRange(0.55f, 0.9f);
				if (!RouteClear(P, 8.f + 6.f * Sc)) continue;
				XCliffB.Add(Xf(FVector(P.X, P.Y, P.Z - 850.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
			for (int32 I = 0; I < 4; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(60.f, Len7 - 60.f, (I + Rng.FRand()) / 4.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(90.f, 150.f));
				const float Sc = Rng.FRandRange(0.8f, 1.3f);
				if (!RouteClear(P, 14.f + 12.f * Sc)) continue;
				XMesa.Add(Xf(FVector(P.X, P.Y, P.Z - 700.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
		}
		// Distant buttes and spires framing the SS5 wadi, SS9 gravel shelf and SS2 dune highway horizons.
		{
			// ── Backdrop：远景台地/尖峰背景——SS5 干河床（3 台地+5 尖峰，横向 120..220m）、SS9 碎石（4+6，110..210m）、SS2 沙丘远地平线（2+2，230..330m）──
			auto Backdrop = [&](int32 Stage, int32 Mesas, int32 Spires, float LatMin, float LatMax)
			{
				const float Len = RS.StageLen(Stage);
				const int32 Count = Mesas + Spires;
				for (int32 I = 0; I < Count; ++I)
				{
					FVector D;
					const float At = FMath::Lerp(40.f, Len - 40.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					const FVector P = RS.PosAt(Stage, At, &D, Side * Rng.FRandRange(LatMin, LatMax));
					const float Yaw = Rng.FRandRange(0.f, 360.f);
					if (I < Mesas)
					{
						const float Sc = Rng.FRandRange(1.0f, 1.7f);
						XMesa.Add(Xf(FVector(P.X, P.Y, P.Z - 800.f * Sc), Yaw, Sc));
					}
					else
					{
						const float Sc = Rng.FRandRange(0.9f, 1.5f);
						XSpire.Add(Xf(FVector(P.X, P.Y, P.Z - 350.f * Sc), Yaw, Sc));
					}
				}
			};
			Backdrop(4, 3, 5, 120.f, 220.f);   // SS5 dry riverbed
			Backdrop(8, 4, 6, 110.f, 210.f);   // SS9 gravel attack
			Backdrop(1, 2, 2, 230.f, 330.f);   // SS2 dune highway far horizon, clear of the crests
		}
	}
	// ---------------------------------------------------------------- P0: stage landmarks (one signature structure per stage)
	{
		// ── AddLandmark：每赛段一个标志性地标（SS3 峡谷拱门 / SS4 红海天文台×2 / SS6 盐滩风机×2 / SS7 山顶电台塔 / SS8 沙丘迷宫集装箱×2 / SS9 补给站），过 RouteClear 后生成并注册有向盒碰撞 ──
		auto AddLandmark = [&](const TCHAR* Mesh, int32 Stage, float Frac, float Side, float RadiusM, float Scale, float YawOff, int32 Var)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			FVector D;
			const FVector P = RS.PosAt(Stage, Len * Frac, &D, Side * (HW + RadiusM * 0.55f + 6.f));
			if (!RouteClear(P, RadiusM * 0.55f + 5.f)) return;
			const float Yaw = YawOf(D) + (Side > 0 ? -90.f : 90.f) + YawOff;
			if (UStaticMeshComponent* C = AddProp(Mesh, FVector(P.X, P.Y, P.Z - 14.f), Yaw, Scale, CityRock, Var))
				Host->RegisterPropCollider(C);
		};
		AddLandmark(TEXT("SM_Arch_01"), 2, 0.52f, 1.f, 9.f, 1.15f, 0.f, 0);         // SS3 canyon gate arch
		AddLandmark(TEXT("SM_Observatory"), 3, 0.74f, -1.f, 12.f, 1.0f, 0.f, 0);    // SS4 Red Sea observatory on the seaward shelf
		AddLandmark(TEXT("SM_WindTurbine"), 5, 0.58f, 1.f, 8.f, 1.05f, 0.f, 0);     // SS6 salt-flat turbine
		AddLandmark(TEXT("SM_WindTurbine"), 5, 0.74f, -1.f, 8.f, 1.05f, 0.f, 0);
		AddLandmark(TEXT("SM_RadioTower"), 6, 0.50f, 1.f, 10.f, 1.0f, 0.f, 0);      // SS7 summit relay mast
		AddLandmark(TEXT("SM_Container"), 7, 0.42f, 1.f, 6.f, 1.0f, 12.f, 0);      // SS8 dune-maze service container
		AddLandmark(TEXT("SM_Container"), 7, 0.44f, -1.f, 6.f, 1.0f, -15.f, 0);
		AddLandmark(TEXT("SM_Refuel"), 8, 0.30f, 1.f, 10.f, 1.0f, 0.f, 0);         // SS9 gravel service point
		AddLandmark(TEXT("SM_Observatory"), 3, 0.80f, 1.f, 12.f, 0.9f, 25.f, 0);   // SS4 inland hill outpost
	}
	// ---------------------------------------------------------------- Poly Haven CC0 scanned cliffs & boulders
	// Photogrammetry meshes from polyhaven.com (namaqualand collection): real 2K PBR albedo/normal, 60k-194k tris,
	// built with Nanite. They replace hand-made shapes wherever the route passes close to rock.
	TArray<FTransform> XPHCliff01, XPHCliff02, XPHB1, XPHB2, XPHB3, XPHB4, XPHB5;
	{
		// PH cliffs: long axis on local X (Cliff01 8.3x4.4x5.0 m, Cliff02 20.2x6.6x7.2 m), origin at the base.
		// ── PHCliff：Poly Haven CC0 扫描悬崖（Cliff01 8.3×4.4×5.0m、Cliff02 20.2×6.6×7.2m，原点在底部；2K PBR、Nanite）——沿路方向（bAlongRoad）或随机偏航，按 RouteClear(8 + (Cliff02?6:3)×缩放) 保证远离所有路段 ──
		auto PHCliff = [&](int32 Stage, int32 Count, float LatMin, float LatMax, float ScMin, float ScMax, float SinkM, bool bAlongRoad, int32 MeshPick)
		{
			const float Len = RS.StageLen(Stage);
			for (int32 I = 0; I < Count; ++I)
			{
				for (int32 Try = 0; Try < 6; ++Try)
				{
					const float At = FMath::Lerp(30.f, Len - 30.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					FVector Dc;
					const FVector Pc = RS.PosAt(Stage, At, &Dc, Side * Rng.FRandRange(LatMin, LatMax));
					const float Sc = Rng.FRandRange(ScMin, ScMax);
					const float Yaw = bAlongRoad ? (YawOf(Dc) + Rng.FRandRange(-12.f, 12.f) + ((I & 1) ? 180.f : 0.f)) : Rng.FRandRange(0.f, 360.f);
					const int32 Pick = MeshPick >= 0 ? MeshPick : Rng.RandRange(0, 1);
					// Long scanned cliffs (~8-20 m half length at scale 1): keep them well clear of every road leg.
					if (!RouteClear(Pc, 8.0f + (Pick == 1 ? 6.0f : 3.0f) * Sc)) continue;
					(Pick == 0 ? XPHCliff01 : XPHCliff02).Add(Xf(FVector(Pc.X, Pc.Y, Pc.Z - SinkM * Sc), Yaw, Sc));
					break;
				}
			}
		};
		// SS3 canyon: tall Cliff02 walls flanking both rims along the slot + Cliff01 outcrops at the slot foot.
		// ── SS3 峡谷：14 块 Cliff02 高墙（横向 34..46m，2.2..3.1 倍）沿两侧崖缘 + 10 块 Cliff01 露头（22..32m）；随后再在槽底两侧 ~22m 处每 46m 密排 2.6..3.2 倍的 Cliff02（左右错开 23m，下沉 150cm×缩放）──
		PHCliff(2, 14, 34.f, 46.f, 2.2f, 3.1f, 280.f, true, 1);
		PHCliff(2, 10, 22.f, 32.f, 1.5f, 2.3f, 180.f, true, 0);
		// SS3 slot foot: a dense, staggered row of Cliff02 standing on the flat canyon bed (lat ~22 m, 18-23 m tall, 52-65 m
		// long) so the scanned red rock walls rise straight out of the gravel floor on both sides of the road.
		{
			const float Len3 = RS.StageLen(2);
			int32 K = 0;
			// ── SS3 槽底扫描崖：路两侧 ~22m 处每 46m 两块 2.6..3.2 倍 Cliff02（左右错开 23m，下沉 150cm×缩放），让红岩墙仿佛从砾石谷底直插而上 ──
			for (float At = 22.f; At < Len3 - 18.f; At += 46.f, ++K)
			{
				for (int32 SideI = 0; SideI < 2; ++SideI)
				{
					const float Side = SideI == 0 ? 1.f : -1.f;
					FVector D;
					const float Lat = Side * (22.f + Rng.FRandRange(-1.5f, 1.5f));
					const FVector P = RS.PosAt(2, At + (SideI == 0 ? 0.f : 23.f) + Rng.FRandRange(-4.f, 4.f), &D, Lat);
					const float Sc = Rng.FRandRange(2.6f, 3.2f);
					const float Yaw = YawOf(D) + (((K + SideI) & 1) ? 180.f : 0.f) + Rng.FRandRange(-7.f, 7.f);
					if (!RouteClear(P, 10.f)) continue;
					XPHCliff02.Add(Xf(FVector(P.X, P.Y, P.Z - 150.f * Sc), Yaw, Sc));
				}
			}
		}
		// SS5 wadi banks, SS4 coast inland, SS2 dune horizon, SS9 gravel shelf.
		PHCliff(4, 8, 22.f, 38.f, 1.2f, 1.9f, 280.f, false, 0);
		PHCliff(3, 5, 55.f, 95.f, 1.4f, 2.2f, 300.f, false, -1);
		PHCliff(1, 5, 140.f, 240.f, 2.2f, 3.4f, 520.f, false, -1);
		PHCliff(8, 4, 75.f, 125.f, 1.4f, 2.2f, 300.f, false, 0);

		// PH boulders (2.5 m scan rocks): B1 2.5x1.2x0.9, B2 2.4x3.1x1.5, B3 2.5x2.5x1.9, B4 1.4x0.8x0.5, B5 0.7x1.2x0.7 m.
		// ── PHBoulders：Poly Haven 2.5m 扫描巨石（B1..B5 五种）随机撒布，RouteClear(4.5+1.1×缩放) 远离路段，下沉 SinkM×缩放；分布：SS3 10 块、SS7 10 块、SS5 14 块、SS4 10 块、SS2 8 块、SS8 8 块、SS9 14 块、SS6 盐滩边 5 块 ──
		auto PHBoulders = [&](int32 Stage, int32 Count, float LatMin, float LatMax, float ScMin, float ScMax, float SinkM)
		{
			const float Len = RS.StageLen(Stage);
			for (int32 I = 0; I < Count; ++I)
			{
				for (int32 Try = 0; Try < 6; ++Try)
				{
					FVector Db;
					const float At = FMath::Lerp(8.f, Len - 8.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					const FVector Pb = RS.PosAt(Stage, At, &Db, Side * Rng.FRandRange(LatMin, LatMax));
					const float Sc = Rng.FRandRange(ScMin, ScMax);
					// Scanned boulders reach ~2.5 m half width at scale 1: keep them + 4.5 m clear of every road leg.
					if (!RouteClear(Pb, 4.5f + 1.1f * Sc)) continue;
					const FTransform Tb = Xf(FVector(Pb.X, Pb.Y, Pb.Z - SinkM * Sc), Rng.FRandRange(0.f, 360.f), Sc);
					switch (Rng.RandRange(0, 4))
					{
					case 0: XPHB1.Add(Tb); break;
					case 1: XPHB2.Add(Tb); break;
					case 2: XPHB3.Add(Tb); break;
					case 3: XPHB4.Add(Tb); break;
					default: XPHB5.Add(Tb); break;
					}
					break;
				}
			}
		};
		PHBoulders(2, 10, 14.5f, 26.f, 1.0f, 2.2f, 18.f);   // SS3 canyon floor (kept off the racing-line shoulders)
		PHBoulders(6, 10, 10.f, 28.f, 0.9f, 2.2f, 18.f);   // SS7 mountain
		PHBoulders(4, 14, 8.f, 30.f, 1.0f, 2.4f, 18.f);    // SS5 wadi
		PHBoulders(3, 10, 7.5f, 30.f, 0.7f, 1.8f, 12.f);   // SS4 coast
		PHBoulders(1, 8, 8.f, 42.f, 0.7f, 1.7f, 14.f);     // SS2 dunes
		PHBoulders(7, 8, 7.5f, 36.f, 0.7f, 1.8f, 14.f);    // SS8 maze
		PHBoulders(8, 14, 7.f, 26.f, 0.8f, 2.2f, 14.f);    // SS9 gravel
		PHBoulders(5, 5, 55.f, 105.f, 0.8f, 1.6f, 14.f);   // SS6 salt pan rim
		// (西奈不再散布 PR 的低模 SM_Scrub 灌木：轮廓与高精度道具不协调。)
		// ---- Scene collision: every instanced prop type gets colliders (solid statics vs knockable small props) --------
		// Knockable small props (launched flying on impact): water barriers, flag poles, dune markers, tire stacks.
		// ── 提交实例并注册碰撞：可撞飞小件（水马 55 / 旗杆 38 / 沙丘标记 10 / 轮胎堆 70 半径）——旗杆同时 BuildClothFlags(XFlag) 生成布料旗 ──
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Barrier"), XBarrier, GateSteel)) Host->RegisterISMKnockables(M, XBarrier, 55.f);
		BuildClothFlags(XFlag);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_FlagPole"), XFlag, GateSteel)) Host->RegisterISMKnockables(M, XFlag, 38.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_DuneMarker"), XMarker, GateSteel)) Host->RegisterISMKnockables(M, XMarker, 10.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_TireStack"), XTire, GateSteel)) Host->RegisterISMKnockables(M, XTire, 70.f);
		// Solid statics: thin round colliders for posts / trunks, oriented boxes for buildings, tents and rocks.
		// P11: SM_Sinai_LampPost spawn removed along with the street-lamp rows above.
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Tent"), XTent, CityRock)) Host->RegisterISMColliders(M, XTent, false, 0.f, 1.f);
		// P22: the built-in SM_Sinai_Palm was removed (external Poly Haven trees now come from BuildDesertScatter).
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_A"), XBldA, CityRock)) Host->RegisterISMColliders(M, XBldA, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_B"), XBldB, CityRock)) Host->RegisterISMColliders(M, XBldB, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_C"), XBldC, CityRock)) Host->RegisterISMColliders(M, XBldC, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_D"), XBldD, CityRock)) Host->RegisterISMColliders(M, XBldD, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Mosque"), XMosque, CityRock)) Host->RegisterISMColliders(M, XMosque, false, 0.f, 1.f);
		// UVScale converts the box UV baked into each mesh (Cliff 13 m / Mesa 18 m / Spire 12 m / Boulder 3 m) to the
		// world tile of T_Sinai_Cliff. The CLIFF_SIDE source photo covers only 1.83 m per repeat, so the old 4.5x on the
		// cliffs (2.9 m/tile) and 4.0x on the spires (3.0 m/tile) printed ~20 strata repeats down every 36 m wall and
		// read as dense noise. v8 (2026-12-22): 1.25x cliffs (10.4 m/tile), 1.2x mesa (15 m/tile), 1.2x spire (10 m/tile),
		// 0.9x boulders (3.3 m/tile) - strata now read as massive sandstone bands.
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Boulder_A"), XRock1, TEXT("T_Sinai_Cliff"), 0.9f)) Host->RegisterISMColliders(M, XRock1, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Boulder_B"), XRock2, TEXT("T_Sinai_Cliff"), 0.9f)) Host->RegisterISMColliders(M, XRock2, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Rock_04"), XRock4, RedRockS)) Host->RegisterISMColliders(M, XRock4, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Rock_05"), XRock5, RedRockS)) Host->RegisterISMColliders(M, XRock5, true, 0.f, 0.76f);
		// Slot-wall slabs must never cut across a hairpin apex: nudge any slab whose (terrain-clipped, car-height) footprint
		// comes within 8.8 m of the racing line straight outwards, so the road corridor stays drivable with a bit of run-off.
		// ── 崖板/台地/尖峰/扫描悬崖若（按地形裁剪后、车高处的）占地距行车线 < 8.8m 则沿外法线推出，保证路面走廊可行驶并有缓冲；之后 SpawnTexturedISM + RegisterRockISM 注册岩石碰撞（网格下标 4=悬崖、6=台地、3=尖峰）──
		Host->NudgeRocksClearOfRoute(XCliffA, TEXT("SM_Sinai_Cliff_A"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XCliffB, TEXT("SM_Sinai_Cliff_B"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XMesa, TEXT("SM_Sinai_Mesa"), 6, 880.f);
		Host->NudgeRocksClearOfRoute(XSpire, TEXT("SM_Sinai_Spire"), 3, 880.f);
		Host->NudgeRocksClearOfRoute(XPHCliff01, TEXT("SM_PH_Cliff01"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XPHCliff02, TEXT("SM_PH_Cliff02"), 4, 880.f);
		// ── 高精度砂岩：Cliff_A/B UVScale 1.25（10.4m/格）、Mesa 1.2（15m/格）、Spire 1.2（10m/格）；Poly Haven 扫描模型自带 UV 与 2K 贴图用 UVScale 1，巨石用 RegisterISMColliders 0.72 半径 ──
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Cliff_A"), XCliffA, TEXT("T_Sinai_Cliff"), 1.25f)) Host->RegisterRockISM(M, XCliffA, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Cliff_B"), XCliffB, TEXT("T_Sinai_Cliff"), 1.25f)) Host->RegisterRockISM(M, XCliffB, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Mesa"), XMesa, TEXT("T_Sinai_Cliff"), 1.2f)) Host->RegisterRockISM(M, XMesa, 6);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Spire"), XSpire, TEXT("T_Sinai_Cliff"), 1.2f)) Host->RegisterRockISM(M, XSpire, 3);
		// Poly Haven scanned models (own UVs + 2K photo textures, UVScale 1).
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Cliff01"), XPHCliff01, TEXT("T_PH_Cliff01_diff"))) Host->RegisterRockISM(M, XPHCliff01, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Cliff02"), XPHCliff02, TEXT("T_PH_Cliff02_diff"))) Host->RegisterRockISM(M, XPHCliff02, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder1"), XPHB1, TEXT("T_PH_Boulder1_diff"))) Host->RegisterISMColliders(M, XPHB1, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder2"), XPHB2, TEXT("T_PH_Boulder2_diff"))) Host->RegisterISMColliders(M, XPHB2, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder3"), XPHB3, TEXT("T_PH_Boulder3_diff"))) Host->RegisterISMColliders(M, XPHB3, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder4"), XPHB4, TEXT("T_PH_Boulder4_diff"))) Host->RegisterISMColliders(M, XPHB4, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder5"), XPHB5, TEXT("T_PH_Boulder5_diff"))) Host->RegisterISMColliders(M, XPHB5, true, 0.f, 0.72f);

		// ---- Multi-event start / finish dressing: Endurance (3), Sprint Cup (4), Khamsin Rush (5) --------------------
		// Event 0's full 10-stage dressing above is unchanged; the other three Sinai events get their own start
		// gantry, finish arch and flag chute at the first / last control of their independent routes.
		{
			// ── 其他三场西奈赛事（Event 3 耐力赛 / 4 冲刺杯 / 5 卡姆辛狂飙）：各自独立路线首尾控制点处放发车龙门 + 终点门 + 起点前 10 对旗杆（每 14m 一对、横向 ±9.5m），旗杆注册为可撞飞 ──
			static const int32 ExtraEvents[3] = { 3, 4, 5 };
			TArray<FTransform> XEvFlag;
			for (int32 Ei = 0; Ei < 3; ++Ei)
			{
				const int32 Ev = ExtraEvents[Ei];
				const int32 LastCtrl = FFuelEvents::Get(Ev).ControlMeters.Num() - 1;
				const FVector PS = FFuelTracks::ControlPosCm(Ev, 0);
				const FVector DS = FFuelTracks::ControlDir(Ev, 0);
				const FVector PSg(PS.X, PS.Y, FFuelTerrain::SinaiMeshHeightCm(PS.X, PS.Y) - 12.f);
				if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), PSg, YawOf(DS), 1.0f, GateSteel, 0))
					Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
				const FVector PF = FFuelTracks::ControlPosCm(Ev, LastCtrl);
				const FVector DF = FFuelTracks::ControlDir(Ev, LastCtrl);
				const FVector PFg(PF.X, PF.Y, FFuelTerrain::SinaiMeshHeightCm(PF.X, PF.Y) - 12.f);
				AddProp(TEXT("SM_Sinai_FinishGate"), PFg, YawOf(DF), 1.0f, GateSteel, 0);
				for (int32 Fi = 0; Fi < 10; ++Fi)
				{
					const float AtM = 12.f + Fi * 14.f;
					const FVector R(-DS.Y, DS.X, 0.f);
					for (int32 Side = -1; Side <= 1; Side += 2)
					{
						const FVector Q = PS + DS * (AtM * 100.f) + R * (Side * 950.f);
						const float Z = FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y);
						XEvFlag.Add(FTransform(FRotator(0.f, YawOf(DS), 0.f), FVector(Q.X, Q.Y, Z), FVector(1.f)));
					}
				}
			}
			if (XEvFlag.Num() > 0)
			{
				if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_FlagPole"), XEvFlag, GateSteel))
					Host->RegisterISMKnockables(M, XEvFlag, 38.f);
			}
		}
	}
}


// =================================================================================================
// Sculta ground props (SM_Prop_*): high-detail rally paddock / trackside clutter modelled in Sculta
// (ArtSource/Sculta/props/*.sculta) with dedicated PBR instances MI_Prop_* (Tools/import_sculta_props.py).
// Kept out of ApplyPalette so their authored albedo / normal / roughness textures survive intact.
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::SpawnPropISM
// 作用：Sculta 高精度地面摆件（SM_Prop_*，自带 PBR 材质实例 MI_Prop_*）合批为 ISM——不经 ApplyPalette，保留原画贴图；
//   SetCullDistances(0, 42000) 设置 420m 最大绘制距离；登记 SinaiISMs 并返回。网格缺失时打印 [FR-SCULTA] 告警并返回 nullptr。
// ----------------------------------------------------------------------------
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnPropISM(const TCHAR* MeshName, const TArray<FTransform>& Xf)
{
	if (Xf.Num() == 0 || !Host) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-SCULTA] Missing Sculta prop mesh: %s"), MeshName);
		return nullptr;
	}
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// ── 摆件仅 420m 内绘制（远处由地形与散布物承担，节省开销）──
	ISM->SetCullDistances(0, 42000);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}
