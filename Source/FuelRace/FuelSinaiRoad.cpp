// ============================================================================
// 文件：FuelSinaiRoad.cpp
// 所属模块：西奈地图（道路带、地表材质实例工厂、实时车辙）
// 文件职责：
//   1. BuildRoad / BuildRoadForEvent：为指定西奈赛事重建道路相关视图——清空 RoadMesh、初始化车辙环、
//      P22 程序化印痕（BuildRouteRuts）、P28 枯枝红丝带（BuildRouteMarkers）；P11 起 bRoadRibbonEnabled=false，
//      道路贴图带暂弃用直接返回（M_SinaiRoad 与 T_Sinai_RoadSS* 资源保留以便一键恢复）。
//      下方 #if 之后仍保留完整的带状网格实现：每赛段 7 列（P3，防路肩/路拱间山坡穿出）、沿路线每 2.5m 重采样（P1）、
//      每列按自身真实弧长累计 U（P1 防弯道拉伸）、按 SinaiSheetZCm 将路面“粘”在渲染地形之上（路肩 +4.0cm / 车道 +4.6cm /
//      路拱 +2.0cm）、显式沿路切线、朝上绕序（P3 修复路面发黑）；每段按赛段加载 T_Sinai_RoadSS* 贴图 + 可选 _N + _R；
//   2. MakeSurfaceMID：按母材质 + 贴图名 + 缓存键创建/复用表面材质 MID（Tex + 自动匹配 _N 法线 + P12 打包 PBR 贴图
//      <Tex>_R 或 Poly Haven 的 _arm：R=粗糙度 G=AO B=金属度；写 Tint 与 UVScale；结果存入 MIDCache/MapMIDs）；
//   3. InitTireTrackMesh / ClearTireTracks / UpdateTireTracks：实时车辙环形缓冲（512 槽 × 4 轮四边形，约每轮 690m
//      历史）：四轮各行驶 1.35m 盖一枚四边形，按赛段地表类型区分车辙宽度/颜色/透明度（沥青细黑、沙地宽软暖色、
//      泥地深暗湿沟、盐碱地浅色压实、碎石中灰褐），贴合渲染地形（路面 +6.9cm 高出路拱，路外 +2.8cm），
//      传送（位移 >9m）时断开不拖影，仅 Event 0 路线视图且仅玩家车辆生效。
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

// 道路构建入口：为西奈 Event 0 调用 BuildRoadForEvent(0)
void AFuelSinaiMap::BuildRoad()
{
	BuildRoadForEvent(0);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildRoadForEvent
// 作用：重建指定西奈赛事的道路相关视图（切换赛事/显示路线时由 AFuelWorld::ShowRoute 调用）：
//   清空 RoadMesh 网格段并关闭投影（1-3cm 薄带投影会在航拍中形成抖动黑带）→ 初始化车辙环 →
//   BuildRouteRuts 重建该赛事的程序化印痕 → BuildRouteMarkers 重建枯枝红丝带。
//   P11：!bRoadRibbonEnabled 直接返回，不再生成道路贴图带（以下代码为保留的原始实现，便于随时恢复）。
// 原始带实现要点（#if 之后的代码）：7 列（-路肩、-半宽、-半宽/2、中点、+半宽/2、+半宽、+路肩，路肩宽 190cm）；
//   每 2.5m 重采样一次并在段内夹取 2..6000 行；每列 U 按相邻行 2D 距离/2400cm（24m 一砖）累计防弯道拉伸；
//   每顶点高度 = SinaiSheetZCm（含跨越半宽的脊线保护）+ 路肩 4.0 / 车道 4.6 / 路拱 +2.0cm；路拱法线向上、其余取地形法线；
//   显式切线沿路面方向 D；三角形 (A,B,C)/(B,D,C) 朝上；每段写网格段并创建 M_SinaiRoad 的 MID 绑定
//   T_Sinai_RoadSS<赛段%10+1> 及其 _N/_R 贴图（法线缺失回退 T_Sinai_Flat_N）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildRoadForEvent(int32 EvIdx)
{
	using namespace FuelSinaiLocal;
	UProceduralMeshComponent* M = RoadMesh;
	if (!M) return;
	if (!RoadMaster) RoadMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiRoad.M_SinaiRoad"));
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	M->ClearAllMeshSections();
	// ── 路面带高出地形仅 1-3cm：关闭投影，避免航拍出现抖动黑带 ──
	M->SetCastShadow(false); // road ribbon is 1-3 cm above terrain: casting shadows made dithered black bands in aerial shots
	// ── 初始化实时车辙环形缓冲网格 ──
	InitTireTrackMesh();
	// P22: procedural route ruts (印痕) belong to the same route view — rebuilt for every event switch, before the
	// ribbon early-out below because they paint on the terrain itself.
	// ── P22：程序化路线印痕（印在地表上的交错车辙疤痕），切换赛事时同步重建（早退之前）──
	BuildRouteRuts(EvIdx);
	// P28: dead-trunk + red silk ribbon roadside markers belong to the same route view as the ruts
	// ── P28：路边枯枝 + 红丝带路线标记，与印痕同属路线视图 ──
	BuildRouteMarkers(EvIdx);
	// P11: track texture ribbon retired for now (`移除赛道贴图（暂时弃用，资源不用删除）`). Stages drive on the terrain material
	// itself; the RM meshes / M_SinaiRoad / T_Sinai_RoadSS* assets stay untouched for an easy re-enable.
	// ── P11：道路贴图带暂弃用，直接返回（RM 网格 / M_SinaiRoad / T_Sinai_RoadSS* 资源未删除，可一键恢复以下实现）──
	if (!bRoadRibbonEnabled) return;
	const FTrackData& T = FFuelTracks::Get(EvIdx);
	FFuelSinaiRouteSampler RS; RS.Init(EvIdx);
	for (int32 Stage = 0; Stage < RS.NumStages; ++Stage)
	{
		const int32 Section = Stage;
		const int32 S0 = RS.GateSample[Stage], S1 = RS.GateSample[Stage + 1];
		if (S1 <= S0) continue;
		const float HalfW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage);
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		const float ShoulderCm = 190.f;
		// P3: 7 columns (was 5). The carriageway used to span a single 2-triangle quad per side, so a hillside bulge
		// between the crown and the road edge rose straight through the ribbon; mid-lane columns follow the crest.
		// ── P3：横断面 7 列（原 5 列），让中线随路拱起伏，修复路拱与路缘之间山坡穿出薄带的问题；最外两列为 190cm 路肩 ──
		const int32 Cols = 7;
		const float Offs[7] = { -HalfW - ShoulderCm, -HalfW, -HalfW * 0.5f, 0.f, HalfW * 0.5f, HalfW, HalfW + ShoulderCm };
		const float VCoord[7] = { -0.17f, 0.f, 0.25f, 0.5f, 0.75f, 1.f, 1.17f };
		// P1: resample the stage every 2.5 m (T.Samples are ~84 m apart; chords between them dove metres under the
		// 19.5 m terrain mesh, leaving only dashed fragments of ribbon visible on dunes).
		const float StageLen = FMath::Max(1.f, RS.StageLen(Stage));
		// ── P1：沿赛段每 2.5m 重采样（原始采样点间距约 84m，弦线会钻到 19.5m 地形网格下面只剩断续碎片）──
		const int32 Count = FMath::Clamp(FMath::CeilToInt(StageLen / 2.5f) + 1, 2, 6000);
		Verts.Reserve(Count * Cols); Normals.Reserve(Count * Cols); UVs.Reserve(Count * Cols); Colors.Reserve(Count * Cols);
		// P1: U is accumulated per column along the real arc length of that column. Previously every column shared the
		// centreline distance, so in bends the outer edge got progressively stretched (and the inner edge squeezed).
		// ── P1：每列 U 沿该列真实弧长独立累计（cm / 2400cm = 24m 一循环），弯道外侧不再被拉伸、内侧不被压缩 ──
		float ColU[7] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
		FVector PrevQ[7];
		for (int32 I = 0; I < Count; ++I)
		{
			const float AtM = StageLen * static_cast<float>(I) / static_cast<float>(Count - 1);
			FVector D;
			const FVector P = RS.PosAt(Stage, AtM, &D, 0.f);
			D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
			const FVector R(-D.Y, D.X, 0.f);
			for (int32 J = 0; J < Cols; ++J)
			{
				const FVector Q = P + R * Offs[J];
				if (I > 0) ColU[J] += static_cast<float>(FVector::Dist2D(Q, PrevQ[J])) / 2400.f; // 24 m = 2400 cm per tile along each column (Dist2D is in cm!)
				PrevQ[J] = Q;
				const bool bShoulder = (J == 0 || J == Cols - 1);
				// P3: footprint half-extent across = half of the WIDER neighbouring quad (the old Min picked the 0.95 m shoulder
				// gap for the road-edge columns and left the whole 5 m lane quad unsampled -> hillside poke-through).
				const float PvF = J > 0 ? FMath::Abs(Offs[J] - Offs[J - 1]) : 0.f;
				const float NxF = J < Cols - 1 ? FMath::Abs(Offs[J + 1] - Offs[J]) : 0.f;
				const float JW = FMath::Max(PvF, NxF) * 0.5f;
				// Glue the ribbon to the *rendered* terrain triangles with the ridge guard: +4.0 cm shoulder, +4.6 cm lane,
				// +6.6 cm crown (the dense stencil already carries the max terrain rise over the footprint).
				// ── 把薄带“粘”到渲染地形三角形上（脊线保护：取跨越半宽的更大相邻四边形）；再加路肩 4.0 / 车道 4.6 / 路拱 +2.0cm ──
				const float BaseZ = SinaiSheetZCm(Q.X, Q.Y, D, R, 125.f, JW);
				const float Z = BaseZ + (bShoulder ? 4.0f : 4.6f + (J == 3 ? 2.0f : 0.f));
				Verts.Add(FVector(Q.X, Q.Y, Z));
				Normals.Add(J == 3 ? FVector::UpVector : FFuelTerrain::NormalAt(Q.X, Q.Y));
				UVs.Add(FVector2D(ColU[J], VCoord[J]));
				// Explicit tangent along the ribbon (+U). With an empty tangent array the tangent basis was degenerate
				// and the road normal map shaded the near ribbon black (far mips flattened it back to orange).
				// ── 显式切线沿 +U（路面方向）：切线数组为空时切线基退化，法线贴图会让近处路面发黑 ──
				Tangents.Add(FProcMeshTangent(D.X, D.Y, D.Z));
				Colors.Add(bShoulder ? FFuelTerrain::ColorAt(Q.X, Q.Y) : FLinearColor::White);
			}
		}
		for (int32 I = 0; I < Count - 1; ++I)
		{
			for (int32 J = 0; J < Cols - 1; ++J)
			{
				const int32 A = I * Cols + J, B = A + 1, C = (I + 1) * Cols + J, Dd = C + 1;
				// UE front face is the reverse of the right-hand cross. Here R x D = -Z, so (A,B,C) is the real UP-facing
				// front face (same convention as BuildTerrain's A,C,B with +Y/+X axes). The A,C,B swap here faced DOWN
				// and two-sided lighting flipped the normal to -Z from above -> near ribbon rendered black.
				// ── UE 正面与右手叉积相反：R×D=-Z，故 (A,B,C)/(B,D,C) 才是朝上的正面（原 A,C,B 朝下导致双面光照法线翻成 -Z、近处发黑）──
				Tris.Add(A); Tris.Add(B); Tris.Add(C);
				Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
			}
		}
		// ── 每赛段写入一个网格分段并创建 M_SinaiRoad 材质实例：Tex=T_Sinai_RoadSS<1..10>，可选 _N 法线与 _R 粗糙度贴图，Tint 白 ──
		M->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		if (RoadMaster)
		{
			// ── 按赛段创建路面 MID 并设置贴图参数（缺失贴图会打印告警），记录到 MapMIDs 防 GC ──
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RoadMaster, this);
			const int32 TexStage = Stage % 10 + 1;
			const FString TexName = FString::Printf(TEXT("T_Sinai_RoadSS%d"), TexStage);
			UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName));
			if (!Tex) UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Road texture MISSING: %s (event %d stage %d)"), *TexName, EvIdx, Stage);
			if (Tex)
			{
				MID->SetTextureParameterValue(TEXT("Tex"), Tex);
			}
			// Optional per-stage relief map (T_Sinai_RoadSS2_N .. SS9_N); asphalt stages keep the flat normal.
			const FString NrmName = TexName + TEXT("_N");
			UTexture* Nrm = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *NrmName, *NrmName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Nrm) Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_Sinai_Flat_N.T_Sinai_Flat_N"));
			if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
			// P10 per-stage roughness map (T_Sinai_RoadSS*_R.png .r: real Rough map lifted to dry-desert values)
			const FString RoughName = TexName + TEXT("_R");
			UTexture* RoughTex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *RoughName, *RoughName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (RoughTex) MID->SetTextureParameterValue(TEXT("RoughTex"), RoughTex);
			MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
			M->SetMaterial(Section, MID);
			MapMIDs.Add(MID);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Road ribbon rebuilt: event=%d stages=%d sections=%d roadMat=%d"), EvIdx, RS.NumStages, M->GetNumSections(), RoadMaster != nullptr);
}


// =================================================================================================
// Surface MIDs + ground overlays (photo-textured tiling strips flanking the stages + SS1 start apron)
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::MakeSurfaceMID
// 作用：按“母材质 + 贴图名 + 缓存键”获取或创建表面材质 MID（地表叠加层、走廊、海面等共用）：
//   命中 MIDCache 直接复用；绑定 Tex 反照率；自动匹配同名 _N 法线（startpad 城市广场用 T_Sinai_Flat_N；缺失也回退
//   T_Sinai_Flat_N）；P12 打包 PBR：优先 <Tex>_R（R=粗糙度 G=AO B=金属度），否则 Poly Haven 风格的 <Tex>_arm；
//   写入 Tint（默认白）与 UVScale（让盒式 UV 的扫描岩石贴图更密）；存入 MIDCache 与 MapMIDs。
// ----------------------------------------------------------------------------
UMaterialInstanceDynamic* AFuelSinaiMap::MakeSurfaceMID(UMaterialInterface* Master, const TCHAR* TexName, const TCHAR* CacheKey, float UVScale, const FLinearColor* Tint)
{
	// ── 缓存命中直接返回；母材质为空返回 nullptr ──
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	if (!Master) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, this);
	if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), TexName, TexName)))
	{
		MID->SetTextureParameterValue(TEXT("Tex"), Tex);
	}
	// Matching relief map (e.g. ovr|T_Sinai_SaltPan -> T_Sinai_SaltPan_N); the city plaza pad has none -> flat.
	// ── 自动匹配同名法线贴图 <Tex>_N（城市广场垫片无贴图用平面法线 T_Sinai_Flat_N；缺失时也回退平面法线）──
	FString NrmName = FString(TexName) + TEXT("_N");
	if (FString(CacheKey) == TEXT("ovr|startpad")) NrmName = TEXT("T_Sinai_Flat_N");
	UTexture* Nrm = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *NrmName, *NrmName), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Nrm) Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_Sinai_Flat_N.T_Sinai_Flat_N"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
	// P12 packed PBR map for M_SinaiGround / M_SinaiGroundBlend (R=roughness, G=AO, B=metallic):
	// ground textures ship <Tex>_R; the Poly Haven FH scatter models ship <Tex>_diff[K]_arm.
	{
		// ── P12 打包 PBR 贴图：R=粗糙度 G=AO B=金属度；地表贴图为 <Tex>_R，Poly Haven 散布模型为 <Tex>_diff_arm ──
		const FString RoughName = FString(TexName) + TEXT("_R");
		UTexture* Rough = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *RoughName, *RoughName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Rough) Rough = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s_arm.%s_arm"), TexName, TexName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Rough) MID->SetTextureParameterValue(TEXT("RoughTex"), Rough);
	}
	MID->SetVectorParameterValue(TEXT("Tint"), Tint ? *Tint : FLinearColor::White);
	// ── 写入 Tint 与 UVScale（让盒式 UV 的 Poly Haven 扫描贴图更密），并登记到缓存与 MapMIDs ──
	MID->SetScalarParameterValue(TEXT("UVScale"), UVScale); // tiles Poly Haven photo textures denser on box-mapped rocks
	MIDCache.Add(CacheKey, MID);
	MapMIDs.Add(MID);
	return MID;
}


// =================================================================================================
// Live tyre tracks (road ribbon ring buffer)
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::InitTireTrackMesh
// 作用：初始化实时车辙环形缓冲网格：512 个槽位 × 4 个车轮四边形（每槽 16 顶点），全部顶点先放到 z=-20000cm 隐藏；
//   预生成固定三角形索引与切线（+X），创建网格段并套用 M_TireTrack 材质；复位写头、就绪/脏标志与四轮上一位置有效性。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::InitTireTrackMesh()
{
	if (!TireTrackMesh) return;
	TireTrackMesh->ClearAllMeshSections();
	const int32 Cap = 512;
	// ── 每槽 4 个四边形（每轮一个）；顶点位置先全部放到 z=-20000cm 隐藏 ──
	const int32 QuadsPerSlot = 4;          // one quad per wheel per emit
	const int32 VertsPerSlot = QuadsPerSlot * 4;
	const int32 NumVerts = Cap * VertsPerSlot;
	TireTrackVerts.Init(FVector(0.f, 0.f, -20000.f), NumVerts);
	TireTrackNormals.Init(FVector::UpVector, NumVerts);
	TireTrackUVs.SetNumZeroed(NumVerts);
	TireTrackColors.Init(FLinearColor::White, NumVerts);
	TArray<int32> Tris; Tris.Reserve(Cap * QuadsPerSlot * 6);
	for (int32 S = 0; S < Cap; ++S)
	{
		for (int32 Q = 0; Q < QuadsPerSlot; ++Q)
		{
			const int32 B = S * VertsPerSlot + Q * 4;
			Tris.Add(B); Tris.Add(B + 1); Tris.Add(B + 2);
			Tris.Add(B + 1); Tris.Add(B + 3); Tris.Add(B + 2);
		}
	}
	TArray<FProcMeshTangent> Tangents;
	Tangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), NumVerts);
	// ── 创建网格段并加载车辙材质 M_TireTrack；复位写头与状态 ──
	TireTrackMesh->CreateMeshSection_LinearColor(0, TireTrackVerts, Tris, TireTrackNormals, TireTrackUVs, TireTrackColors, Tangents, false, false);
	// ── 车辙材质 M_TireTrack 赋给 0 号材质槽 ──
	if (UMaterialInterface* TrackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_TireTrack.M_TireTrack")))
		TireTrackMesh->SetMaterial(0, TrackMat);
	TireTrackHead = 0;
	bTireTrackReady = true;
	bTireTrackDirty = false;
	for (int32 W = 0; W < 4; ++W) bTireTrackValid[W] = false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::ClearTireTracks
// 作用：清空全部实时车辙（所有顶点移回 z=-20000cm 隐藏并更新网格段），写头归零、清脏标志、四轮位置有效性复位。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::ClearTireTracks()
{
	if (!TireTrackMesh || !bTireTrackReady) return;
	for (FVector& Vv : TireTrackVerts) Vv = FVector(0.f, 0.f, -20000.f);
	TArray<FProcMeshTangent> Tangents;
	Tangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), TireTrackVerts.Num());
	TireTrackMesh->UpdateMeshSection_LinearColor(0, TireTrackVerts, TireTrackNormals, TireTrackUVs, TireTrackColors, Tangents, false);
	TireTrackHead = 0;
	bTireTrackDirty = false;
	for (int32 W = 0; W < 4; ++W) bTireTrackValid[W] = false;
}


// Live tyre tracks: every ~1.35 m of travel each wheel stamps a dark quad onto the road surface (4.6 cm above the
// rendered terrain triangles, i.e. just above the ribbon's 1.2-3.0 cm crown). Old quads are recycled ring-buffer style
// (~690 m of history per wheel), so the ribbon costs one small mesh update per emit and zero extra draw calls.
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateTireTracks
// 作用：每帧为玩家车辆的四轮铺设实时车辙四边形（环形缓冲，512 槽 ≈ 每轮 690m 历史，仅一次小网格更新、无额外绘制调用）：
//   仅在 Event 0 路线视图生效；对每个玩家车辆每个车轮：首帧只记录上一位置；车轮水平位移 ≥135cm 时铺一段，
//   位移 >900cm（重置/传送）则断开不拖影；用最近赛段 Sg 与路缘距离 Dcm 判断在路面（bOnRoad，P11 后恒 false）或路外 12m 内，
//   超过 12m 跳过；按赛段地表类型设置车辙半宽（9.5..26cm）、颜色与透明度（沥青细黑、沙地宽软暖色、泥地深暗湿沟、
//   盐碱浅色压实、碎石中灰褐、城市沥青细黑）；四顶点位置沿接地点前后展开并贴地：路面上取 SinaiMeshHeightCm+6.9cm
//   （高出路拱），路外取 SinaiSheetZCm+2.8cm；写入顶点/UV/颜色（同色）；有写入则写头前进一格并整体更新网格段。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateTireTracks(float Dt)
{
	// ── 仅当车辙环已就绪且当前路线视图为 Event 0 时工作 ──
	if (!bTireTrackReady || !TireTrackMesh || !Host || Host->GetActiveRouteView() != 0) return;
	const int32 Cap = 512;
	const int32 VertsPerSlot = 16;
	bool bWrote = false;
	// P2: surface-dependent ruts. Rubber on asphalt -> thin near-black marks; sand -> wide soft warm ruts; mud -> dark wet
	// trenches; salt -> pale compressed crust; gravel/rock -> medium grey-brown scuffs. Off-road ruts are stamped too
	// (within 12 m of the road edge) so rooster tails leave a trail across the verge.
	// ── 只处理玩家车辆（AI 车不铺车辙）──
	for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
	{
		AFuelVehicle* Veh = *It;
		if (!Veh || Veh->IsAIDriven()) continue;
		for (int32 W = 0; W < 4; ++W)
		{
			const FVector Cur = Veh->GetWheelContactWorld(W);
			if (!bTireTrackValid[W]) { TireTrackPrev[W] = Cur; bTireTrackValid[W] = true; continue; }
			FVector Delta = Cur - TireTrackPrev[W];
			Delta.Z = 0.f;
			const float Len = Delta.Size();
			// ── 每行驶 1.35m 铺一段；位移 >9m（重置/传送）则断开不拖影 ──
			if (Len < 135.f) continue;
			const FVector A = TireTrackPrev[W];
			TireTrackPrev[W] = Cur;
			if (Len > 900.f) continue; // reset / teleport: break the ribbon instead of smearing across the map
			int32 Sg; float Dcm;
			// ── 查询最近西奈赛段 Sg 与到该赛段路缘/中心距离 Dcm，用于判断是否在路面或路外 12m 内 ──
			FFuelTerrain::SinaiNearest(Cur.X, Cur.Y, Sg, Dcm);
			Sg = FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1);
			const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(Sg);
			const bool bOnRoad = bRoadRibbonEnabled && Dcm <= Hw + 60.f;
			if (!bOnRoad && Dcm > Hw + 1200.f) continue; // > 12 m off the road edge: skip
			float HalfTrack = 11.0f;
			FLinearColor TC(0.05f, 0.042f, 0.034f, 0.62f);
			auto SetRut = [&](float Half, float R, float G, float B, float Al) { HalfTrack = Half; TC = FLinearColor(R, G, B, Al); };
			// ── P2 按地表类型（赛段）设置车辙半宽 HalfTrack 与颜色/透明度 TC：沥青细黑、沙丘宽软暖色、峡谷灰褐、泥地深暗、盐碱浅色等 ──
			switch (Sg)
			{
			case 0: SetRut(bOnRoad ? 9.5f : 24.f, bOnRoad ? 0.035f : 0.60f, bOnRoad ? 0.035f : 0.50f, bOnRoad ? 0.038f : 0.37f, bOnRoad ? 0.66f : 0.58f); break; // asphalt / coastal sand
			case 1: SetRut(bOnRoad ? 16.f : 26.f, 0.50f, 0.40f, 0.28f, bOnRoad ? 0.62f : 0.56f); break; // dune sand
			case 2: SetRut(bOnRoad ? 12.f : 18.f, 0.40f, 0.30f, 0.21f, 0.56f); break; // canyon gravel / sandstone
			case 3: SetRut(bOnRoad ? 13.f : 20.f, 0.55f, 0.47f, 0.36f, 0.50f); break; // coastal / coral gravel
			case 4: SetRut(bOnRoad ? 15.f : 22.f, 0.19f, 0.145f, 0.10f, 0.74f); break; // cracked mud: dark wet trench
			case 5: SetRut(bOnRoad ? 12.f : 20.f, 0.66f, 0.64f, 0.58f, 0.46f); break; // salt pan: pale compressed crust
			case 6: SetRut(bOnRoad ? 13.f : 16.f, 0.36f, 0.32f, 0.27f, 0.58f); break; // mountain gravel / rocky slope
			case 7: SetRut(bOnRoad ? 17.f : 26.f, 0.52f, 0.41f, 0.28f, 0.60f); break; // maze sand
			case 8: SetRut(bOnRoad ? 13.f : 18.f, 0.42f, 0.39f, 0.34f, 0.56f); break; // crushed gravel
			default: SetRut(bOnRoad ? 9.5f : 14.f, 0.04f, 0.04f, 0.045f, bOnRoad ? 0.64f : 0.45f); break; // city asphalt / plaza
			}
			const FVector Dir = Delta / Len;
			const FVector Perp(-Dir.Y, Dir.X, 0.f);
			FVector V0 = A - Perp * HalfTrack, V1 = A + Perp * HalfTrack, V2 = Cur - Perp * HalfTrack, V3 = Cur + Perp * HalfTrack;
			// Hug the rendered mesh: on the ribbon clear the crown (+6.9 cm); off-road take the ridge-guard sheet height + 2.8 cm
			// ── 贴地抬升：路面 +6.9cm（高出路拱），路外 +2.8cm（SinaiSheetZCm 脊线保护高度之上）──
			const float ZLift = bOnRoad ? 6.9f : 2.8f;
			auto ZAt = [&](const FVector& V) -> float
			{
				if (bOnRoad) return FFuelTerrain::SinaiMeshHeightCm(V.X, V.Y) + ZLift;
				return SinaiSheetZCm(V.X, V.Y, Dir, Perp, 70.f, HalfTrack * 0.5f) + ZLift;
			};
			V0.Z = ZAt(V0); V1.Z = ZAt(V1); V2.Z = ZAt(V2); V3.Z = ZAt(V3);
			const int32 Base = TireTrackHead * VertsPerSlot + W * 4;
			TireTrackVerts[Base] = V0; TireTrackVerts[Base + 1] = V1; TireTrackVerts[Base + 2] = V2; TireTrackVerts[Base + 3] = V3;
			TireTrackUVs[Base] = FVector2D(0.f, 0.f); TireTrackUVs[Base + 1] = FVector2D(1.f, 0.f);
			TireTrackUVs[Base + 2] = FVector2D(0.f, 1.f); TireTrackUVs[Base + 3] = FVector2D(1.f, 1.f);
			TireTrackColors[Base] = TC; TireTrackColors[Base + 1] = TC; TireTrackColors[Base + 2] = TC; TireTrackColors[Base + 3] = TC;
			bWrote = true;
		}
		if (bWrote) TireTrackHead = (TireTrackHead + 1) % Cap;
	}
	if (bWrote)
	{
		TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), TireTrackVerts.Num());
		TireTrackMesh->UpdateMeshSection_LinearColor(0, TireTrackVerts, TireTrackNormals, TireTrackUVs, TireTrackColors, Tangents, false);
	}
}
