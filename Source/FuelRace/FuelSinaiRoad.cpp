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

// ── P46 实时车辙横断面（第六版：贴地“乘性变暗”车辙印）：7 列（T 从 0..1 跨过单轮车辙），不抬沙唇、不倾斜法线 ──
//   第四版“抬唇+斜法线”在窄条上打出高光脊像管子；第五版改用半透明 Alpha 混合但仍与地面光照/尘云阴影不一致（亮带）；
//   第六版改为“乘性变暗”（M_TireTrack：BLEND_Modulate + Unlit，Emissive = lerp(1, 变暗比, 权重)）：
//   * 最终像素 = 地面渲染结果 × 变暗比 → 与地面贴图、光照、扬尘阴影完全同源，永远贴地、不浮、不发亮；
//   * 形状：7 列同高（+1.2cm 防 Z-fight），法线取地表法线；总宽 22..32cm（轮胎实际宽度）；
//   * 顶点色 RGB = 变暗比（TintK 按路面软硬：软沙 0.56、海岸沙 0.60、砾石 0.66..0.68、泥地 0.42、盐壳 0.86、沥青 0.26，
//     G/B 略低于 R 做偏暖压实色），A = 覆盖权重（AlphaK × 断续 × 深浅 × 打滑）；
//   * 横断面细节交给材质 UV.x 剖面（沟芯更深 + 胎纹细肋 + 唇缘微亮 + 沿程噪波断续），C++ 只做最外两列权重羽化（AlphaMul）。
constexpr int32 TireTrackCols = 7;
const float TireTrackT[TireTrackCols] = { 0.00f, 0.12f, 0.26f, 0.50f, 0.74f, 0.88f, 1.00f };
const float TireTrackShade[TireTrackCols] = { 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f };
const float TireTrackAlphaMul[TireTrackCols] = { 0.15f, 0.72f, 1.00f, 1.00f, 1.00f, 0.72f, 0.15f };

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
	// ── P68-6：切换赛事/重建路线时清空可变形地表车辙高度场（下一次 Tick 自动重建初始窗口）──
	ResetRutDeform();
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
// 作用：初始化实时车辙环形缓冲网格：512 个槽位 × 4 个车轮条带（每槽 4×7 顶点），全部顶点先放到 z=-20000cm 隐藏；
//   P46：横断面由 4 顶点改成 7 列（T=0/.16/.34/.50/.66/.84/1），可表现“沟底低、两侧沙唇高”的凹陷断面；
//   预生成固定三角形索引与切线（+X），创建网格段并套用 M_TireTrack 材质；复位写头、就绪/脏标志与四轮上一位置有效性。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::InitTireTrackMesh()
{
	if (!TireTrackMesh) return;
	TireTrackMesh->ClearAllMeshSections();
	const int32 Cap = 512;
	// ── P96c：环形缓冲拆成 16 个 PMC Section（每 Section 32 槽 = 1792 顶点）。旧实现把 512 槽 = 28672 顶点全塞进 Section 0，
	//    每帧 UpdateMeshSection 让渲染线程 UpdateSection_RT 逐顶点重建 28672 个 FProcMeshVertex（stat dumpave 实测 13.5ms/帧 的
	//    FProcMeshSectionUpdate 主因）。拆分后每帧只更新本周写入的 1 个 Section（1792 顶点，RT 开销降到 ~1/16）──
	const int32 GroupSlots = 32;
	const int32 QuadsPerSlot = 4;          // one strip per wheel per emit
	const int32 Cols = TireTrackCols;      // 7 columns across each wheel strip
	const int32 StripVerts = Cols * 2;      // 2 rows (prev / cur) per strip
	const int32 VertsPerSlot = QuadsPerSlot * StripVerts;
	const int32 NumVerts = Cap * VertsPerSlot;
	TireTrackVerts.Init(FVector(0.f, 0.f, -20000.f), NumVerts);
	TireTrackNormals.Init(FVector::UpVector, NumVerts);
	TireTrackUVs.SetNumZeroed(NumVerts);
	TireTrackColors.Init(FLinearColor::White, NumVerts);
	TireTrackSections = Cap / GroupSlots;
	for (int32 Sect = 0; Sect < TireTrackSections; ++Sect)
	{
		const int32 Slot0 = Sect * GroupSlots;
		const int32 BaseVert = Slot0 * VertsPerSlot;
		const int32 SecVerts = GroupSlots * VertsPerSlot;
		TArray<int32> Tris; Tris.Reserve(GroupSlots * QuadsPerSlot * (Cols - 1) * 6);
		for (int32 S = Slot0; S < Slot0 + GroupSlots; ++S)
		{
			for (int32 Q = 0; Q < QuadsPerSlot; ++Q)
			{
				const int32 B = S * VertsPerSlot - BaseVert + Q * StripVerts;
				for (int32 C = 0; C < Cols - 1; ++C)
				{
					const int32 A0 = B + C, A1 = B + C + 1, C0 = B + Cols + C, C1 = B + Cols + C + 1;
					Tris.Add(A0); Tris.Add(A1); Tris.Add(C0);
					Tris.Add(A1); Tris.Add(C1); Tris.Add(C0);
				}
			}
		}
		TArray<FVector> SV(TireTrackVerts.GetData() + BaseVert, SecVerts);
		TArray<FVector> SN(TireTrackNormals.GetData() + BaseVert, SecVerts);
		TArray<FVector2D> SUV(TireTrackUVs.GetData() + BaseVert, SecVerts);
		TArray<FLinearColor> SC(TireTrackColors.GetData() + BaseVert, SecVerts);
		TArray<FProcMeshTangent> ST;
		ST.Init(FProcMeshTangent(1.f, 0.f, 0.f), SecVerts);
		TireTrackMesh->CreateMeshSection_LinearColor(Sect, SV, Tris, SN, SUV, SC, ST, false, false);
	}
	if (UMaterialInterface* TrackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_TireTrack.M_TireTrack")))
	{
		for (int32 Sect = 0; Sect < TireTrackSections; ++Sect) TireTrackMesh->SetMaterial(Sect, TrackMat);
		UE_LOG(LogTemp, Display, TEXT("[FR-TT] P46 track material loaded: %s (sections=%d)"), *TrackMat->GetName(), TireTrackSections);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-TT] P46 M_TireTrack MISSING - mesh falls back to default material"));
	}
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
	// ── P96c：清空 = 逐 Section 上传（仅重置/切赛事时发生，低频）──
	const int32 GroupSlots = 32;
	const int32 SecVerts = GroupSlots * (TireTrackCols * 2) * 4;
	TireTrackSections = FMath::Max(1, TireTrackSections);
	for (int32 Sect = 0; Sect < TireTrackSections; ++Sect)
	{
		const int32 BaseVert = Sect * SecVerts;
		TArray<FVector> SV(TireTrackVerts.GetData() + BaseVert, SecVerts);
		TArray<FVector> SN(TireTrackNormals.GetData() + BaseVert, SecVerts);
		TArray<FVector2D> SUV(TireTrackUVs.GetData() + BaseVert, SecVerts);
		TArray<FLinearColor> SC(TireTrackColors.GetData() + BaseVert, SecVerts);
		TArray<FProcMeshTangent> ST;
		ST.Init(FProcMeshTangent(1.f, 0.f, 0.f), SecVerts);
		TireTrackMesh->UpdateMeshSection_LinearColor(Sect, SV, SN, SUV, SC, ST, false);
	}
	TireTrackHead = 0;
	bTireTrackDirty = false;
	for (int32 W = 0; W < 4; ++W) bTireTrackValid[W] = false;
}


// Live tyre tracks: every ~1.35 m of travel each wheel stamps a press mark onto the road surface. Old strips are
// recycled ring-buffer style (~690 m of history per wheel), so the ribbon costs one small mesh update per emit and
// zero extra draw calls. P46 v5: each strip is a flat 7-column decal-like ribbon lying on the terrain (+1.2 cm, terrain
// normal), tinted from the real ground colour; the pressed-groove look (dark core, tread ribs, soft feathered edge)
// comes from M_TireTrack v3 so it matches the lighting of the sand instead of reading as a raised tube.
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateTireTracks
// 作用：每帧为玩家车辆的四轮铺设实时车辙条带（环形缓冲，512 槽 ≈ 每轮 690m 历史，仅一次小网格更新、无额外绘制调用）：
//   P46 第五版（贴地压痕贴花，替换会像“管子”的抬唇+斜法线断面）：
//   * 7 列同高（+1.2cm）、法线取地表法线 → 受光与地面一致；断面明暗由材质 M_TireTrack v3 的 UV.x 剖面完成；
//   * 宽度 = 轮胎实际宽度（HalfTrack 11..16cm → 总宽 22..32cm）；
//   * 深浅按赛段路面软硬：TintK（软沙 0.56、海岸沙 0.60、砾石 0.66..0.68、泥地 0.42、盐壳 0.86、沥青 0.26）
//     × 透明度 AlphaK，再乘沿程起伏（0.72..1.06 的 DeepK）、断续 Break（0.70..1.0）与打滑系数 SlipK（≤1.30）→ 深浅不一；
//   其余流程同旧版：仅 Event 0 路线视图且仅玩家车辆；每轮每行驶 ≥135cm 铺一段；位移 >9m（重置/传送）断开；路外 >12m 跳过。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateTireTracks(float Dt)
{
	// ── 仅当车辙环已就绪且当前路线视图为 Event 0 时工作 ──
	if (!bTireTrackReady || !TireTrackMesh || !Host || Host->GetActiveRouteView() != 0) return;
	const int32 Cap = 512;
	const int32 Cols = TireTrackCols;
	const int32 StripVerts = Cols * 2;   // 2 rows (prev / cur) per wheel strip
	const int32 VertsPerSlot = 4 * StripVerts;
	bool bWrote = false;
	uint32 DirtyMask = 0;   // P96c：本帧写过的 Section 位掩码（1 Section = 32 槽 = 1792 顶点），只上传这些 Section
	// P2: surface-dependent ruts. Rubber on asphalt -> thin near-black marks; sand -> wide soft warm ruts; mud -> dark wet
	// trenches; salt -> pale compressed crust; gravel/rock -> medium grey-brown scuffs. Off-road ruts are stamped too
	// (within 12 m of the road edge) so rooster tails leave a trail across the verge.
	// ── 只处理玩家车辆（AI 车不铺车辙）──
	for (const TWeakObjectPtr<AFuelVehicle>& VP : Host->GetCachedVehicles(0.f))
	{
		AFuelVehicle* Veh = VP.Get();
		if (!Veh || Veh->IsAIDriven()) continue;
		// ── P46：打滑 → 车辙更深（甩尾/打滑把沙刨开）──
		const float SlipK = 1.f + 0.45f * FMath::Clamp(FMath::Abs(Veh->SlipAmount) / 4.f, 0.f, 1.f);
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
			float HalfTrack = 15.f;
			float TintK = 0.44f;        // P46 第六版：乘到地面渲染结果上的变暗比（越小越深）
			float AlphaK = 0.68f;       // 覆盖权重
			// ── P46 第六版按赛段地表类型设置：车辙半宽 HalfTrack（轮胎实际半宽）、变暗比 TintK、覆盖权重 AlphaK ──
			//    0 海岸沙 15/0.44/0.68 | 1 沙丘软沙 16/0.40/0.72 | 2 峡谷砾石 13/0.54/0.66 | 3 珊瑚砾石 14/0.52/0.66
			//    4 龟裂泥地 15/0.26/0.78（湿泥最暗）| 5 盐碱硬壳 13/0.74/0.52（浅压痕）| 6 山前碎石 12/0.54/0.66
			//    7 迷宫软沙 16/0.40/0.72 | 8 碎砾石 13/0.52/0.66 | 9 城市沥青 11/0.14/0.62（细黑胶痕）
			switch (Sg)
			{
			case 0: HalfTrack = 15.f; TintK = 0.44f; AlphaK = 0.68f; break; // coastal sand
			case 1: HalfTrack = 16.f; TintK = 0.40f; AlphaK = 0.72f; break; // dune sand
			case 2: HalfTrack = 13.f; TintK = 0.54f; AlphaK = 0.66f; break; // canyon gravel
			case 3: HalfTrack = 14.f; TintK = 0.52f; AlphaK = 0.66f; break; // coral gravel
			case 4: HalfTrack = 15.f; TintK = 0.26f; AlphaK = 0.78f; break; // cracked mud: dark wet press
			case 5: HalfTrack = 13.f; TintK = 0.74f; AlphaK = 0.52f; break; // salt pan: pale shallow press
			case 6: HalfTrack = 12.f; TintK = 0.54f; AlphaK = 0.66f; break; // mountain gravel
			case 7: HalfTrack = 16.f; TintK = 0.40f; AlphaK = 0.72f; break; // maze sand
			case 8: HalfTrack = 13.f; TintK = 0.52f; AlphaK = 0.66f; break; // crushed gravel
			default: HalfTrack = 11.f; TintK = 0.14f; AlphaK = 0.62f; break; // city asphalt: thin dark rubber mark
			}
			const FVector Dir = Delta / Len;
			const FVector Perp(-Dir.Y, Dir.X, 0.f);
			// ── P46：UV.y = 沿路径累计长度（1 单位 = 6m，与路线印痕一致），供材质做沿程噪波断续 ──
			static float SAlong[4] = { 0.f, 0.f, 0.f, 0.f };
			const float TAlong0 = SAlong[W];
			SAlong[W] += Len / 600.f;
			const float TAlong1 = SAlong[W];
			// ── 沿程深浅起伏（0.62..1.05）→ 深浅不一；再乘打滑系数 SlipK（甩尾/打滑压得更深、更实）──
			const float Along = 0.62f + 0.43f * (0.5f + 0.5f * FMath::Sin(Cur.X * 0.0137f + 1.7f * FMath::Sin(Cur.Y * 0.0091f + 0.7f)));
			const float PressN = FMath::Clamp((Along - 0.62f) / 0.43f, 0.f, 1.f);   // 0..1
			const float DeepK = FMath::Clamp(0.72f + 0.34f * PressN, 0.f, 1.f);     // 0.72..1.06
			// ── 沿程断续：每段透明度轻微起伏（0.70..1.0）→ 车辙不会像一根等宽等亮的塑料条 ──
			const float Break = 0.70f + 0.30f * (0.5f + 0.5f * FMath::Sin(Cur.X * 0.0713f + 3.1f * FMath::Sin(Cur.Y * 0.0537f + 1.3f)));
			// ── P46 第六版：车辙改为“乘性变暗”（M_TireTrack 用 BLEND_Modulate + Unlit）──
			//   顶点色 RGB 不再存绝对地表色，而是“乘到地面渲染结果上的变暗比”（R=TintK、G=TintK×0.96、B=TintK×0.90，略偏暖），
			//   由材质做 lerp(1, 变暗比, 覆盖权重) → 最终 = 地面像素 × 变暗比：与地面贴图/光照/尘云阴影完全同源，不会再出现“浮在地面上的亮带/管子”。
			FLinearColor BaseTint(TintK, TintK * 0.96f, TintK * 0.90f, AlphaK);
			BaseTint.A = FMath::Clamp(AlphaK * Break * DeepK * FMath::Min(SlipK, 1.30f), 0.f, 1.f);
			// ── 单点贴地高度：解析高度与渲染粗网格高度取大者 + 2.5cm（平贴地面不抬唇；抬高量覆盖地形网格插值误差，避免条带被地面裁成断续）──
			auto ZBaseAt = [](const FVector& V) -> float
			{
				return FMath::Max(FFuelTerrain::SinaiMeshHeightCm(V.X, V.Y), SinaiCoarseMeshZCm(V.X, V.Y) + 0.4f) + 2.5f;
			};
			const int32 Base = TireTrackHead * VertsPerSlot + W * StripVerts;
			// ── 诊断：每局第一次铺车辙时把变暗比/权重/UV 打到日志，确认顶点色与材质输入生效 ──
			static bool bTTLogged = false;
			if (!bTTLogged && W == 0)
			{
				bTTLogged = true;
				UE_LOG(LogTemp, Display, TEXT("[FR-TT] first strip: stage=%d TintK=%.2f AlphaK=%.2f dark=(%.3f,%.3f,%.3f) a=%.3f V=%.2f DeepK=%.2f"),
					Sg, TintK, AlphaK, BaseTint.R, BaseTint.G, BaseTint.B, BaseTint.A, TAlong1, DeepK);
			}
			// ── 第五版：平贴地面 —— 7 列同高、法线取地表法线（与地面同一受光），不再按坡度倾斜 ──
			for (int32 C = 0; C < Cols; ++C)
			{
				const float Off = (TireTrackT[C] * 2.f - 1.f) * HalfTrack;
				FVector V0 = A + Perp * Off, V1 = Cur + Perp * Off;
				V0.Z = ZBaseAt(V0);
				V1.Z = ZBaseAt(V1);
				const FVector N0 = FFuelTerrain::NormalAt(V0.X, V0.Y);
				const FVector N1 = FFuelTerrain::NormalAt(V1.X, V1.Y);
				const float Shade = TireTrackShade[C];
				const FLinearColor Col(BaseTint.R * Shade, BaseTint.G * Shade, BaseTint.B * Shade, BaseTint.A * TireTrackAlphaMul[C]);
				const float U = TireTrackT[C];
				TireTrackVerts[Base + C] = V0;
				TireTrackVerts[Base + Cols + C] = V1;
				TireTrackNormals[Base + C] = N0;
				TireTrackNormals[Base + Cols + C] = N1;
				TireTrackUVs[Base + C] = FVector2D(U, TAlong0);
				TireTrackUVs[Base + Cols + C] = FVector2D(U, TAlong1);
				TireTrackColors[Base + C] = Col;
				TireTrackColors[Base + Cols + C] = Col;
			}
			bWrote = true;
			DirtyMask |= (1u << (TireTrackHead / 32));
		}
		if (bWrote) TireTrackHead = (TireTrackHead + 1) % Cap;
	}
	if (DirtyMask)
	{
		// ── P96c：只为本帧写入的 Section 构造切片并上传（几何与旧版完全一致，只是不再整环重传 28672 顶点）──
		const int32 GroupSlots = 32;
		const int32 SecVerts = GroupSlots * VertsPerSlot;
		for (int32 Sect = 0; Sect < TireTrackSections; ++Sect)
		{
			if ((DirtyMask & (1u << Sect)) == 0) continue;
			const int32 BaseVert = Sect * SecVerts;
			TArray<FVector> SV(TireTrackVerts.GetData() + BaseVert, SecVerts);
			TArray<FVector> SN(TireTrackNormals.GetData() + BaseVert, SecVerts);
			TArray<FVector2D> SUV(TireTrackUVs.GetData() + BaseVert, SecVerts);
			TArray<FLinearColor> SC(TireTrackColors.GetData() + BaseVert, SecVerts);
			TArray<FProcMeshTangent> ST;
			ST.Init(FProcMeshTangent(1.f, 0.f, 0.f), SecVerts);
			TireTrackMesh->UpdateMeshSection_LinearColor(Sect, SV, SN, SUV, SC, ST, false);
		}
	}
}
