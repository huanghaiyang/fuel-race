// ============================================================================
// 文件：FuelSinaiOverlay.cpp
// 所属模块：西奈地图（地表叠加层 OverlayMesh：路肩羽化过渡带 / 发车区铺装；开发期 QA 网格与标牌）
// 文件职责：
//   1. BuildOverlays()：重建 OverlayMesh（单张 ProceduralMesh，多个 MeshSection，每个 Section 一套材质 MID，不投影）。
//      - 局部 AddStrips(Stage, HalfWidthM, TileM, TexName, Gain)：沿赛段两侧生成路肩过渡带（P1 重写）——
//        不再有列向下沉入地下（旧版外列下沉 -8/-55/-220cm 形成拉伸侧壁→路边黑带/斜向拉伸），每个顶点跟随渲染用的
//        粗地形三角形 +2.2cm（SinaiSheetZCm 9 点山脊防护，与道路带同基准）；约 2.5m×2.5m 四边形防止沙脊从列间穿出；
//        U 沿真实弧长累加，弯道不拉伸；顶点 Alpha 让外侧 45% 宽度渐隐到 0（M_SinaiGroundBlend 半透明=不透明度），
//        并用两八度噪声扭曲 smoothstep 边界（P2 算法边缘溶解，羽化宽度沿路在 34%-48% 间呼吸），呈现风吹的自然边界；
//        每 Section 的 MID 设 FarColor（P1 距离淡出到贴图线性均值×Gain）与 CityPaving 的 Tint。
//      - 局部 AddSidewalk(...)：P0 城市人行道条带（路缘立面 + 4.2m 铺装 + 外裙边，5 列剖面 ColOff/ColZ，P1 路缘下沉 14cm
//        不再悬浮，外缘仅埋 25cm，每顶点取本格最大地形高度防穿地）——P14 已退役，仅保留代码。
//      - P13：9 个赛段的路肩照片贴图带被关闭（bStageVergeSheets=false）：它们原本是塞在道路带下面的，P11 去掉道路带后
//        内列裸露，贴图（CanyonFloor/WadiMud/GravelField/CoastSand）比两侧地形暗 20-25% 且偏红、裂缝近黑 → 即用户反馈的
//        “SS2 之后地面发黑”；地面完全交给刻蚀地形走廊 + M_SinaiTerrain 分层材质，把开关翻回 true 可恢复。
//      - SS1 起点发车区铺装垫（P1：4m×4m 四边形贴渲染地形 +3.2cm，64m×24m 半长宽，32×12 格，TileM=5.5m；P3：沙漠序章
//        改为压实砂砾 T_Sinai_GravelField + Tint 1.30/1.28/1.24，不再用城市砖）。
//      - P14：SS10 终点大道的人行道/路缘石板（bSinaiSidewalks=false）已退役（在沙脊上像悬浮木板并在沙面投下全黑底面）。
//   2. BuildDevGrid()（仅非 Shipping 构建，可 -NoDevGrid 关闭）：开发/QA 用 100m 网格矩阵（FuelConst::SinaiGridCellCm 等：
//      Cols×Rows 格，原点 X0/Y1），网格线用 AddLine 分段四边形贴地（取四角最大地形高度 + LiftCm 防穿地；每 5 格主线
//      280cm 宽青色、其余 90cm 宽 50% 透明黄色）；每个格子一个 UTextRenderComponent 标牌显示格名（A1..，C<26→A..Z，
//      否则 AA..），标牌竖直朝向来车方向（X 轴 = -路线切向、Z 向上，Y = Z×X），320cm 字高，黄色，默认隐藏；
//      字体 RobotoDistanceField，文字材质（半透明/不透明回退）与字体都 AddToRoot 防 GC。
//   3. UpdateDevGridLabels()（仅非 Shipping）：每帧标牌 LOD——仅在相机 18m..210m 环带内的格子显示格名标牌，
//      相机所在格高亮青色，其余黄色；网格隐藏时全部关闭；缓存开关数组 DevGridLabelOn 避免重复 SetVisibility。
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
#include "FuelGraphics.h"

// P72: racing-line guide ribbon section index on OverlayMesh (-1 until BuildOverlays builds it).
// ── P72：地面引导线在 OverlayMesh 上的分段下标（BuildOverlays 建好前为 -1）──
namespace
{
	int32 GLineSection = -1;
	bool GLineLastVisible = false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildOverlays
// 作用：重建西奈地图的地表叠加层 OverlayMesh（路肩羽化过渡带、发车区铺装垫；人行道与 9 段路肩照片带已退役关闭）。
// 流程：取 GroundMaster（M_SinaiGround）与 GroundBlendMaster（M_SinaiGroundBlend，P1 羽化半透明母材质，缺失回退前者）
//   → 清空 OverlayMesh 并关投影 → 定义局部 AddStrips / AddSidewalk → 当 bStageVergeSheets 打开时对 SS2..SS10 调 AddStrips
//   → 生成 SS1 起点发车区铺装垫（64×24m，32×12 格，T_Sinai_GravelField，Tint 1.30/1.28/1.24）→ 当 bSinaiSidewalks 打开时
//   生成 SS10 人行道 → 打印重建 Section 数与是否使用羽化母材质的日志。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildOverlays()
{
	using namespace FuelSinaiLocal;
	if (!OverlayMesh) return;
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	// P1 feathered verge material (translucent, vertex alpha = opacity). Falls back to the opaque master if the asset is missing.
	// ── P1 羽化过渡母材质 M_SinaiGroundBlend（半透明，顶点 Alpha=不透明度），缺失时回退到不透明母材质 ──
	if (!GroundBlendMaster) GroundBlendMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGroundBlend.M_SinaiGroundBlend"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!GroundBlendMaster) GroundBlendMaster = GroundMaster;
	if (!GroundMaster) GroundMaster = GroundBlendMaster;
	const FTrackData& T = FFuelTracks::Get(0);
	FFuelSinaiRouteSampler RS; RS.Init(0);
	OverlayMesh->ClearAllMeshSections();
	OverlayMesh->SetCastShadow(false);

	int32 Section = 0;
	// P1 rewrite of the verge sheets flanking every stage road. What changed vs the old AddStrips:
	//  - No column sinks into the ground any more. Outer columns used to drop -8 / -55 / -220 cm to hide the seam,
	//    which produced huge stretched side walls that rendered as black bands beside the road (SS02) and diagonal
	//    texture smear (SS04). Now every vertex rides the rendered coarse terrain triangles + 2.2 cm with a 9-point
	//    ridge-guard stencil (same datum as the road ribbon), so the sheet hugs the terrain everywhere.
	//  - The strip is ~2.5 m x 2.5 m quads (was 2.5 m x 10-20 m), so dune ridges can not poke between columns.
	//  - U is accumulated per column along the real arc length: no stretch / squeeze in bends.
	//  - Vertex alpha fades the outer 45 % of the width to 0 (M_SinaiGroundBlend: translucency = opacity), so the
	//    photo texture dissolves into the terrain material instead of ending in a hard diagonal line.
	// ── 局部 AddStrips：为赛段 Stage 两侧生成路肩过渡带（HalfWidthM 半宽 m、TileM 贴图平铺 m、TexName 照片贴图、Gain 亮度补偿）；
	//    内缘 InnerM=路面半宽+1.75m（插入 1.9m 路肩内 15cm 以压在路带下），半宽夹在 [InnerM+6, 48]m，纵向每 2.5m 一排（最多 6000 排），
	//    横向 5..16 列（每列约 2.5m），两侧各一个 MeshSection。──
	auto AddStrips = [&](int32 Stage, float HalfWidthM, float TileM, const TCHAR* TexName, float Gain)
	{
		const float StageLen = FMath::Max(1.f, RS.StageLen(Stage));
		const float RoadHalfM = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		// ── 过渡带内缘：路面半宽+1.75m（压进 1.9m 路肩内 15cm，塞到道路带边缘之下）──
		const float InnerM = RoadHalfM + 1.75f; // 15 cm inside the 1.9 m road shoulder (tucks under the ribbon edge)
		const float HW = FMath::Clamp(HalfWidthM, InnerM + 6.f, 48.f);
		const int32 Count = FMath::Clamp(FMath::CeilToInt(StageLen / 2.5f) + 1, 2, 6000);
		const int32 NC = FMath::Clamp(FMath::CeilToInt((HW - InnerM) / 2.5f) + 1, 5, 16);
		const float ColStepM = (HW - InnerM) / static_cast<float>(NC - 1);
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
			Verts.Reserve(Count * NC); Normals.Reserve(Count * NC); UVs.Reserve(Count * NC); Colors.Reserve(Count * NC); Tangents.Reserve(Count * NC);
			TArray<float> ColU; ColU.Init(0.f, NC);
			TArray<FVector> PrevQ; PrevQ.SetNum(NC);
			for (int32 I = 0; I < Count; ++I)
			{
				const float AtM = StageLen * static_cast<float>(I) / static_cast<float>(Count - 1);
				FVector D;
				const FVector P = RS.PosAt(Stage, AtM, &D, 0.f);
				D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
				const FVector R(-D.Y, D.X, 0.f);
				for (int32 J = 0; J < NC; ++J)
				{
					const float Fr = static_cast<float>(J) / static_cast<float>(NC - 1);
					const float OffM = InnerM + (HW - InnerM) * Fr;
					const FVector Q = P + R * (Side * OffM * 100.f);
					// ── U 坐标按每列与上一排的真实二维弧长累加（cm→格），弯道不拉伸不挤压；V = 横向距离/平铺尺寸 ──
					if (I > 0) ColU[J] += static_cast<float>(FVector::Dist2D(Q, PrevQ[J])) / (TileM * 100.f); // Dist2D is in cm: TileM metres = TileM*100 cm per tile
					PrevQ[J] = Q;
					// ── 贴地高度：SinaiSheetZCm 9 点山脊防护取局部最高地形（同道路带基准），再加 2.2cm 防穿插 ──
					const float BaseZ = SinaiSheetZCm(Q.X, Q.Y, D, R, 125.f, ColStepM * 100.f * 0.5f);
					Verts.Add(FVector(Q.X, Q.Y, BaseZ + 2.2f));
					Normals.Add(FFuelTerrain::NormalAt(Q.X, Q.Y));
					UVs.Add(FVector2D(ColU[J], Side * OffM / TileM));
					Tangents.Add(FProcMeshTangent(D.X, D.Y, D.Z));
					// P2 algorithmic edge dissolve: opaque core, then a noise-warped smoothstep feather (width breathes 34-48 %
					// along the road, two octaves) so the sheet edge reads as a wind-blown organic boundary, never a straight rule.
					const float N0 = 0.5f + 0.30f * FMath::Sin(AtM * 0.19f + Side * 1.7f) + 0.20f * FMath::Sin(AtM * 0.53f - Side * 2.9f + 0.8f);
					const float Edge0 = 0.50f + 0.12f * N0;
					// ── P2 算法边缘溶解：核心不透明，外侧按噪声扭曲的 smoothstep 渐隐（Edge0=0.50+0.12×N0，羽化带在 34%..48% 宽度间呼吸），顶点 Alpha=Fade ──
					const float Fade = 1.f - FMath::SmoothStep(Edge0, 1.0f, Fr);
					Colors.Add(FLinearColor(1.f, 1.f, 1.f, Fade));
				}
			}
			for (int32 I = 0; I < Count - 1; ++I)
			{
				for (int32 J = 0; J < NC - 1; ++J)
				{
					const int32 A = I * NC + J, B = A + 1, C = (I + 1) * NC + J, Dd = C + 1;
					if (Side > 0) { Tris.Add(A); Tris.Add(B); Tris.Add(C); Tris.Add(B); Tris.Add(Dd); Tris.Add(C); }
					else { Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd); }
				}
			}
			OverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
			// ── 为该 Section 生成半透明混合 MID（键 bld|<贴图>|<增益>，Tint=Gain 灰度）；FarColor=贴图线性均值色（按贴图硬编码，乘 Gain），用于距离淡出避免远处掠射角出现条纹拉伸 ──
			const FString Key = FString::Printf(TEXT("bld|%s|%.2f"), TexName, Gain);
			const FLinearColor Tint(Gain, Gain, Gain, 1.f);
			if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundBlendMaster, TexName, *Key, 1.f, &Tint))
			{
				// P1 distance fade: beyond ~11-35 m the sheet dissolves into the texture's own linear mean albedo (x Gain)
				// so grazing far ground reads as smooth sand that melts into the terrain instead of striped aniso smear.
				// ── FarColor 默认沙色，按贴图名覆盖（DuneSand/CoastSand/CanyonFloor/WadiMud/SaltPan/GravelField/CityPaving）──
				FLinearColor Far(0.55f, 0.44f, 0.30f);
				if (FCString::Stricmp(TexName, TEXT("T_PH_DuneSand")) == 0) Far = FLinearColor(0.610f, 0.468f, 0.300f);
				else if (FCString::Stricmp(TexName, TEXT("T_PH_CoastSand")) == 0) Far = FLinearColor(0.637f, 0.550f, 0.396f);
				else if (FCString::Stricmp(TexName, TEXT("T_PH_CanyonFloor")) == 0) Far = FLinearColor(0.580f, 0.440f, 0.310f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_WadiMud")) == 0) Far = FLinearColor(0.610f, 0.500f, 0.355f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_SaltPan")) == 0) Far = FLinearColor(0.726f, 0.701f, 0.641f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_GravelField")) == 0) Far = FLinearColor(0.575f, 0.520f, 0.425f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_CityPaving")) == 0) Far = FLinearColor(0.560f, 0.450f, 0.330f);
				// ── FarColor 乘 Gain 后写入；城市铺装另设 Tint（P3：不再做 4.5-17.5m 的提前淡出，改为按 AlphaStartCm/AlphaSpanCm 距离透明溶解）──
				MID->SetVectorParameterValue(TEXT("FarColor"), FLinearColor(Far.R * Gain, Far.G * Gain, Far.B * Gain, 1.f));
				// P3: the old 4.5-17.5 m early fade is gone - the coastal sheet now keeps its photo detail like the other
				// stages and dissolves by distance-driven opacity dissolve (AlphaStartCm / AlphaSpanCm) instead of a flat fill.
				if (FCString::Stricmp(TexName, TEXT("T_Sinai_CityPaving")) == 0)
					MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.96f * Gain, 0.94f * Gain, 0.90f * Gain, 1.f));
				OverlayMesh->SetMaterial(Section, MID);
			}
			++Section;
		}
	};

	// P0: raised city sidewalk strips (curb face + 4.2 m paving walk + buried outer skirt) along SS10 and the SS1 start apron.
	// ── 局部 AddSidewalk（P14 已退役）：城市人行道条带——沿赛段 AtA..AtB 每 4m 一排，两侧 5 列剖面（路缘立面/铺装 3 列/外裙边），U 按弧长累加并加起点偏移 D0，材质 T_Sinai_CityPaving Tint(0.86,0.84,0.80) ──
	auto AddSidewalk = [&](int32 Stage, float AtA, float AtB, float InnerM, float WidthM, float TileM)
	{
		const float D0 = RS.StageStartDist(Stage);
		const float StepM = 4.f;
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			TArray<FVector> Verts; TArray<FVector2D> UVs; TArray<int32> Tris; TArray<FVector> Normals; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
			const int32 N = FMath::Max(2, FMath::CeilToInt((AtB - AtA) / StepM) + 1);
			const float ColOff[5] = { InnerM, InnerM, InnerM + 0.35f, InnerM + WidthM * 0.55f, InnerM + WidthM };
			// P1: kerb face starts 14 cm below the local terrain (never a floating skirt), paving top +10 cm, outer kerb edge
			// buried only 25 cm; every vertex takes the max terrain height of its own cell so the walk never dips under it.
			// ── 5 列相对地形高度(cm)：路缘底 -14（埋入地面 14cm 不再悬浮）、铺装面 +10/+10/+8.5、外裙边 -25（只埋 25cm），每顶点取本格最大地形高度 ──
			const float ColZ[5] = { -14.f, 10.f, 10.f, 8.5f, -25.f };
			float RowU = 0.f; FVector PrevC = FVector::ZeroVector;
			for (int32 I = 0; I < N; ++I)
			{
				const float At = FMath::Lerp(AtA, AtB, static_cast<float>(I) / static_cast<float>(N - 1));
				FVector D;
				const FVector P = RS.PosAt(Stage, At, &D, 0.f);
				D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
				const FVector R(-D.Y, D.X, 0.f);
				if (I > 0) RowU += static_cast<float>(FVector::Dist2D(P, PrevC)) / (TileM * 100.f); // cm -> TileM metres per tile
				PrevC = P;
				const float U = (D0 / TileM) + RowU;
				for (int32 J = 0; J < 5; ++J)
				{
					const float OffCm = Side * ColOff[J] * 100.f;
					const FVector Q = P + R * OffCm;
					const float GZ = SinaiSheetZCm(Q.X, Q.Y, D, R, (StepM * 50.f), 30.f);
					Verts.Add(FVector(Q.X, Q.Y, GZ + ColZ[J]));
					Normals.Add(J == 0 ? R * Side : FVector::UpVector);
					UVs.Add(FVector2D(U, (ColOff[J] - InnerM) / TileM));
					Colors.Add(FLinearColor::White);
				}
			}
			for (int32 I = 0; I < N - 1; ++I)
			{
				for (int32 J = 0; J < 4; ++J)
				{
					const int32 A = I * 5 + J, B = A + 1, C = (I + 1) * 5 + J, Dd = C + 1;
					if (Side > 0) { Tris.Add(A); Tris.Add(B); Tris.Add(C); Tris.Add(B); Tris.Add(Dd); Tris.Add(C); }
					else { Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd); }
				}
			}
			OverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
			if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TEXT("T_Sinai_CityPaving"), TEXT("ovr|sidewalk")))
			{
				MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.86f, 0.84f, 0.80f));
				OverlayMesh->SetMaterial(Section, MID);
			}
			++Section;
		}
	};

	// Poly Haven CC0 photo textures (cracked mud, salt crust, crushed rock, brick pavers, wind-rippled dune sand,
	// gravelly beach, red canyon floor) tile in real-world metres (see Tools/build_ph_textures.py for the coverage).
	// SS3 canyon floor, SS2 dune highway, SS4 shoreline, SS5 wadi mud, SS6 salt pan, SS8 maze dunes, SS9 gravel, SS10 paving.
	// v6 (4K textures): every photo layer is 4096^2 now, so the tiling distances were pulled in to ~170-1100 px/m.
	// v8 (2026-12-22): those 4K tiles read as busy micro-noise / obvious repeat grids at ground level, so the strip
	// tiling distances were stretched ~2x (density halved): gravel / mud / salt / canyon floor / paving now span 6-12 m
	// per tile instead of 4-6 m.
	// P1: verge texture per stage now follows the terrain palette and brightness (Gain balances each texture to the
	// rendered terrain luminance so the opaque core never reads darker than the ground it melts into). Wadi mud keeps
	// its cracked bed look; the mountain pass gets a sunlit gravel apron (it had none, its dark hills met the road hard).
	// P13: the 9 stage verge sheets are retired. They were built to tuck under the road ribbon, which is gone since P11,
	// so from SS3 on nothing hid their inner column and their photo textures (CanyonFloor / WadiMud / GravelField /
	// CoastSand) read 20-25 % darker and far more red-saturated than the P1-rebalanced terrain beside them, with
	// near-black crack (void) pixels the blend material never filled -> "the ground turns black after SS2". The carved
	// terrain corridor + M_SinaiTerrain layers now carry the whole ground. Flip the flag to bring the sheets back.
	// ── P13 开关（当前 false=退役）：9 个赛段的路肩照片贴图带。它们原为压在道路带下设计，P11 去掉道路带后内列裸露，贴图比地形暗 20-25% 且裂缝近黑 → 用户反馈的“SS2 之后地面发黑”；现在地面全部由刻蚀地形走廊 + M_SinaiTerrain 分层材质表现，翻回 true 可恢复 ──
	static constexpr bool bStageVergeSheets = false;
	if (bStageVergeSheets)
	{
		AddStrips(1, 46.f, 14.f, TEXT("T_PH_DuneSand"), 1.00f);          // SS2 dunes (P3: 14 m tile so ripples stay crisp near the car)
		AddStrips(2, 42.f, 14.f, TEXT("T_PH_CanyonFloor"), 1.30f);       // SS3 canyon floor
		AddStrips(3, 44.f, 30.f, TEXT("T_PH_CoastSand"), 1.00f);         // SS4 coast
		AddStrips(4, 42.f, 16.f, TEXT("T_Sinai_WadiMud"), 1.22f);        // SS5 wadi cracked bed
		AddStrips(5, 46.f, 12.f, TEXT("T_Sinai_SaltPan"), 1.00f);        // SS6 salt pan
		AddStrips(6, 38.f, 14.f, TEXT("T_Sinai_GravelField"), 1.30f);    // SS7 mountain pass (was bare dark terrain)
		AddStrips(7, 46.f, 14.f, TEXT("T_PH_DuneSand"), 1.00f);          // SS8 maze dunes (P3: 14 m tile)
		AddStrips(8, 42.f, 14.f, TEXT("T_Sinai_GravelField"), 1.30f);    // SS9 gravel shelf
		AddStrips(9, 40.f, 6.f, TEXT("T_Sinai_CityPaving"), 1.00f);      // SS10 city paving
	}

	// SS1 start apron: a paved grid pad under the start grid so the highway prologue launches from asphalt.
	// P1: 4 m x 4 m quads (was 16 m x 12 m) riding the rendered terrain + 3.2 cm with the ridge guard. No edge drops any
	// more (the old outer ring sank 55 cm and left the terrain poking through the pad in several places).
	{
		// ── SS1 起点发车区（赛段 0 里程 46m 处）：64m×24m 砂砾垫，每格 2m×2m（32×12），随地形 +3.2cm；P79 改为
		//    半透明羽化母材质 M_SinaiGroundBlend + 外圈 5 格(10m)噪声扭曲 alpha 淡出 + 降低 Tint，彻底消除硬边亮色矩形贴图斑块。
		const FVector C = RS.PosAt(0, 46.f);
		FVector D = FVector::ForwardVector;
		RS.PosAt(0, 46.f, &D);
		D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
		const FVector R(-D.Y, D.X, 0.f);
		const float HL = 64.f, HW = 24.f, TileM = 5.5f;
		const int32 NX = 32, NY = 12;
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(D.X, D.Y, 0.f), (NX + 1) * (NY + 1));
		for (int32 IY = 0; IY <= NY; ++IY)
		{
			for (int32 IX = 0; IX <= NX; ++IX)
			{
				const float FX = (static_cast<float>(IX) / NX) * 2.f - 1.f;
				const float FY = (static_cast<float>(IY) / NY) * 2.f - 1.f;
				const FVector Q = C + D * (FX * HL * 100.f) + R * (FY * HW * 100.f);
				const float Z = SinaiSheetZCm(Q.X, Q.Y, D, R, HL * 100.f / NX * 0.5f, HW * 100.f / NY * 0.5f) + 3.2f; // under the +4.0..6.6 cm road ribbon
				Verts.Add(FVector(Q.X, Q.Y, Z));
				Normals.Add(FFuelTerrain::NormalAt(Q.X, Q.Y));
				UVs.Add(FVector2D((FX * HL + HL) / TileM, (FY * HW + HW) / TileM));
				// P79：外圈 5 格（10m）alpha 渐隐 + 双频噪声扭曲边界，避免 64×24m 矩形硬边在车灯/沙暴光照下成为亮色贴图斑块
				const int32 EdgeIdx = FMath::Min(FMath::Min(IX, NX - IX), FMath::Min(IY, NY - IY));
				const float N0 = 0.5f + 0.30f * FMath::Sin(Q.X * 0.0027f + Q.Y * 0.0019f) + 0.20f * FMath::Sin(Q.X * 0.0061f - Q.Y * 0.0047f + 1.1f);
				float Fade = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(EdgeIdx / 5.f + 0.35f * (N0 - 0.5f), 0.f, 1.f));
				if (IX == 0 || IX == NX || IY == 0 || IY == NY) Fade = 0.f;
				Colors.Add(FLinearColor(1.f, 1.f, 1.f, Fade));
			}
		}
		const int32 VX = NX + 1;
		for (int32 IY = 0; IY < NY; ++IY)
		{
			for (int32 IX = 0; IX < NX; ++IX)
			{
				const int32 A = IY * VX + IX, B = A + 1, Cc = A + VX, Dd = Cc + 1;
				// Grid rows run along +R, columns along +D; keep the winding upward-facing like the ribbon.
				Tris.Add(A); Tris.Add(Cc); Tris.Add(B);
				Tris.Add(B); Tris.Add(Cc); Tris.Add(Dd);
			}
		}
		OverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		// P79：使用羽化半透明母材质 + 与周边地形接近的低 Tint，边缘自然溶解进地形
		{
			const FLinearColor PadTint(0.72f, 0.68f, 0.62f, 1.f);
			if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundBlendMaster, TEXT("T_Sinai_GravelField"), TEXT("bld|startpad"), 1.f, &PadTint))
			{
				MID->SetVectorParameterValue(TEXT("Tint"), PadTint);
				MID->SetVectorParameterValue(TEXT("FarColor"), FLinearColor(0.575f * 0.72f, 0.520f * 0.68f, 0.425f * 0.62f, 1.f));
				OverlayMesh->SetMaterial(Section, MID);
			}
		}
		++Section;
	}
	// P14: the kerb / paved sidewalk slabs along the SS10 finish boulevard read as floating planks over the dune crests
	// and cast pitch-black undersides on the sand ("ground turns black after SS3"). Retired with the rest of the track furniture.
	// ── P14 开关（当前 false=退役）：SS10 终点大道的人行道/路缘石板在沙脊上像悬浮木板且投下全黑底面（“SS3 之后地面发黑”来源之一），随其余赛道家具一并退役 ──
	static constexpr bool bSinaiSidewalks = false;
	if (bSinaiSidewalks)
	{
		const float L10 = RS.StageLen(9);
		const float HW10 = FFuelTerrain::SinaiRoadHalfWidthCm(9) * 0.01f;
		AddSidewalk(9, 4.f, L10 - 4.f, HW10 + 2.6f, 4.2f, 5.0f);
		// P3: SS1 is a desert stage now - its paved kerb walk is removed (paving stays on the SS10 city boulevard only).
	}
	// ── P72：地面引导线（racing line）—— 沿当前赛事路线中心线铺一条贴地窄带；顶点色按弯道强度：直道浅灰、缓弯金、急弯红 ──
	//    复用 OverlayMesh 最后一个 MeshSection，材质复用 M_DevGrid（顶点色半透明）；不投影、不碰撞；显隐由 UpdateDevGridLabels 每帧同步。
	{
		const int32 LineEv = FFuelTracks::IsSinaiEvent(FFuelTracks::GetActiveEvent()) ? FFuelTracks::GetActiveEvent() : 0;
		FFuelSinaiRouteSampler LineRS; LineRS.Init(LineEv);
		TArray<FVector> LV; TArray<FVector> LN; TArray<int32> LT; TArray<FVector2D> LUV;
		TArray<FLinearColor> LCol; TArray<FProcMeshTangent> LTang;
		const float HalfWidthCm = 70.f;            // 带宽 1.4 m
		const float RowStepM = 8.f;
		const FLinearColor Neutral(0.86f, 0.89f, 0.90f, 0.50f);
		const FLinearColor Gentle(1.00f, 0.78f, 0.28f, 0.90f);
		const FLinearColor Orange(1.00f, 0.50f, 0.10f, 0.90f);
		const FLinearColor Sharp(1.00f, 0.17f, 0.09f, 0.90f);
		for (int32 Stage = 0; Stage < LineRS.NumStages; ++Stage)
		{
			const float StageLen = FMath::Max(1.f, LineRS.StageLen(Stage));
			const int32 Count = FMath::Clamp(FMath::CeilToInt(StageLen / RowStepM) + 1, 2, 4000);
			const int32 RowBase = LV.Num() / 2;
			for (int32 I = 0; I < Count; ++I)
			{
				const float AtM = StageLen * static_cast<float>(I) / static_cast<float>(Count - 1);
				FVector D;
				const FVector P = LineRS.PosAt(Stage, AtM, &D, 0.f);
				D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
				const FVector R(-D.Y, D.X, 0.f);
				// ── 弯道强度：前后各 75m 切向夹角；t=0 直道 … t=1 急弯 ──
				FVector D0, D1;
				LineRS.PosAt(Stage, FMath::Max(0.f, AtM - 75.f), &D0, 0.f);
				LineRS.PosAt(Stage, FMath::Min(StageLen, AtM + 75.f), &D1, 0.f);
				D0 = FVector(D0.X, D0.Y, 0.f).GetSafeNormal();
				D1 = FVector(D1.X, D1.Y, 0.f).GetSafeNormal();
				const float Angle = FMath::Acos(FMath::Clamp(D0.Dot(D1), -1.f, 1.f));
				const float t = FMath::Clamp(Angle / 1.05f, 0.f, 1.f);
				FLinearColor Col = Neutral;
				if (t > 0.08f)
				{
					if (t < 0.5f) Col = FLinearColor::LerpUsingHSV(Gentle, Orange, t * 2.f);
					else Col = FLinearColor::LerpUsingHSV(Orange, Sharp, (t - 0.5f) * 2.f);
				}
				// ── 起终点各 30m 羽化，避免线端硬切 ──
				const float EdgeFade = FMath::SmoothStep(0.f, 30.f, FMath::Min(AtM, StageLen - AtM));
				Col.A *= EdgeFade;
				for (int32 Side = -1; Side <= 1; Side += 2)
				{
					const FVector Q = P + R * (Side * HalfWidthCm);
					const float Z = SinaiSheetZCm(Q.X, Q.Y, D, R, 60.f, HalfWidthCm) + 4.0f;
					LV.Add(FVector(Q.X, Q.Y, Z));
					LN.Add(FVector::UpVector);
					LUV.Add(FVector2D(0.f, Side < 0 ? 0.f : 1.f));
					LCol.Add(Col);
					LTang.Add(FProcMeshTangent(D.X, D.Y, D.Z));
				}
			}
			for (int32 I = 0; I < Count - 1; ++I)
			{
				const int32 A = RowBase + I * 2, B = A + 1, C = A + 2, Dd = C + 1;
				LT.Add(A); LT.Add(B); LT.Add(C);
				LT.Add(B); LT.Add(Dd); LT.Add(C);
			}
		}
		if (LV.Num() >= 4)
		{
			OverlayMesh->CreateMeshSection_LinearColor(Section, LV, LT, LN, LUV, LCol, LTang, false, false);
			if (UMaterialInterface* LineMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_DevGrid.M_DevGrid"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				// P79：M_DevGrid 默认 EmissiveMul=3.5 / OpacityMul=0.85（给 QA 网格线用），P72 引导线的亮色顶点值直接乘 3.5 后
				// 过曝成纯白不透明带，发车区直道/沙暴暗光下像地面白斑。运行时 MID 归一化为设计亮度，不改母材质资产。
				if (UMaterialInstanceDynamic* LineMID = UMaterialInstanceDynamic::Create(LineMat, this))
				{
					LineMID->SetScalarParameterValue(TEXT("EmissiveMul"), 1.f);
					LineMID->SetScalarParameterValue(TEXT("OpacityMul"), 1.f);
					MapMIDs.Add(LineMID);
					OverlayMesh->SetMaterial(Section, LineMID);
				}
				else
				{
					OverlayMesh->SetMaterial(Section, LineMat);
				}
			}
			GLineSection = Section;
			GLineLastVisible = (FFuelGraphics::GetRacingLineEnabled() != 0);
			OverlayMesh->SetMeshSectionVisible(GLineSection, GLineLastVisible);
			++Section;
			UE_LOG(LogTemp, Display, TEXT("[FR-P72] racing line built: event=%d verts=%d tris=%d"), LineEv, LV.Num(), LT.Num());
		}
	}
	// ── 打印重建结果：Section 数与是否使用了独立的羽化混合母材质 ──
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Overlays rebuilt P1: %d sections, feathered blend master=%d"), Section, (GroundBlendMaster && GroundBlendMaster != GroundMaster) ? 1 : 0);
}


// =================================================================================================
// Dev-only QA grid matrix (never in Shipping): 100 m cells A1..S20 across the Sinai route region
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildDevGrid（仅非 Shipping 构建）
// 作用：构建开发/QA 网格矩阵——100m 格（FuelConst::SinaiGridCellCm/Cols/Rows），区域 X∈[X0,X1]、Y∈[Y0,Y1]：
//   1) 网格线：AddLine 沿每条竖线/横线生成贴地窄带（分段长 ≤9m，取四角最大地形高度 + 抬升 24/36cm 防穿地），
//      每 5 格或边界为主线（宽 280cm 青色 MajorCol），其余为次线（宽 90cm 半透明黄 MinorCol）；
//   2) 写入 DevGridMesh（材质 M_DevGrid）并按 bDevGridVisible 设置可见性；
//   3) 每个格子创建一个 UTextRenderComponent 标牌：文字为列字母+行号（A1..S20，支持 AA 以后），材质/字体加载后 AddToRoot；
//      标牌竖直摆放朝向来车方向（X 轴=-最近路线切向、Z 向上、Y=Z×X），字高 320cm，黄色，不投影不碰撞不参与导航，
//      位于地形网格高度 +360cm，默认隐藏（由 UpdateDevGridLabels 按距离显隐）；记录到 DevGridLabels/DevGridLabelOn。
// 入口保护：bDevGridBuilt 防重入；命令行 -NoDevGrid 可跳过；Shipping 下整体为空。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildDevGrid()
{
#if !UE_BUILD_SHIPPING
	if (bDevGridBuilt) return;
	bDevGridBuilt = true;
	// ── 命令行 -NoDevGrid 可跳过网格构建（实拍/性能测试用）──
	if (FParse::Param(FCommandLine::Get(), TEXT("NoDevGrid"))) return;
	if (!DevGridMesh) return;
	const float CellCm = FuelConst::SinaiGridCellCm;
	const int32 Cols = FuelConst::SinaiGridCols;
	const int32 Rows = FuelConst::SinaiGridRows;
	const float X0 = FuelConst::SinaiOriginXCm + FuelConst::SinaiGridMinLxM * 100.f;
	const float Y1 = FuelConst::SinaiGridMaxLyM * 100.f;
	const float X1 = X0 + Cols * CellCm;
	const float Y0 = Y1 - Rows * CellCm;

	TArray<FVector> Verts, Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<int32> Tris;
	TArray<FProcMeshTangent> Tangents;
	// ── 局部 AddLine：把 A→B 的线段生成为贴地四边形带（每段 ≤9m，宽 WidthCm，四角取最大地形高度 + LiftCm 抬升，朝上绕序）──
	auto AddLine = [&](const FVector2D& A, const FVector2D& B, float WidthCm, const FLinearColor& Col, float LiftCm)
	{
		const float LenCm = static_cast<float>(FVector2D::Distance(A, B));
		const int32 Segs = FMath::Max(1, FMath::CeilToInt(LenCm / 900.f));
		const FVector2D Dir = (B - A) / LenCm;
		const FVector2D Side(-Dir.Y, Dir.X);
		const float HW = WidthCm * 0.5f;
		for (int32 S = 0; S < Segs; ++S)
		{
			const FVector2D P0 = FMath::Lerp(A, B, static_cast<float>(S) / Segs);
			const FVector2D P1 = FMath::Lerp(A, B, static_cast<float>(S + 1) / Segs);
			const FVector2D Corners[4] = { P0 - Side * HW, P0 + Side * HW, P1 + Side * HW, P1 - Side * HW };
			float MaxZ = -1e9f;
			for (int32 K = 0; K < 4; ++K) MaxZ = FMath::Max(MaxZ, FFuelTerrain::SinaiMeshHeightCm(Corners[K].X, Corners[K].Y));
			const int32 Base = Verts.Num();
			for (int32 K = 0; K < 4; ++K)
			{
				Verts.Add(FVector(Corners[K].X, Corners[K].Y, MaxZ + LiftCm));
				Normals.Add(FVector::UpVector);
				UVs.Add(FVector2D((K == 1 || K == 2) ? 1.f : 0.f, (K >= 2) ? 1.f : 0.f));
				Colors.Add(Col);
				Tangents.Add(FProcMeshTangent(1.f, 0.f, 0.f));
			}
			// Up-facing winding (C0 -> C2 -> C1 / C0 -> C3 -> C2).
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		}
	};
	const FLinearColor MinorCol(1.f, 0.80f, 0.12f, 0.50f);
	const FLinearColor MajorCol(0.15f, 0.95f, 1.f, 0.95f);
	for (int32 C = 0; C <= Cols; ++C)
	{
		// ── 竖向网格线：每 5 列或首尾为主线（280cm 宽青色），否则次线（90cm 宽 50% 透明黄）──
		const bool bMajor = (C % 5 == 0) || C == 0 || C == Cols;
		const float X = X0 + C * CellCm;
		AddLine(FVector2D(X, Y0), FVector2D(X, Y1), bMajor ? 280.f : 90.f, bMajor ? MajorCol : MinorCol, bMajor ? 36.f : 24.f);
	}
	for (int32 R = 0; R <= Rows; ++R)
	{
		const bool bMajor = (R % 5 == 0) || R == 0 || R == Rows;
		const float Y = Y1 - R * CellCm;
		AddLine(FVector2D(X0, Y), FVector2D(X1, Y), bMajor ? 280.f : 90.f, bMajor ? MajorCol : MinorCol, bMajor ? 36.f : 24.f);
	}
	DevGridMesh->ClearAllMeshSections();
	DevGridMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (UMaterialInterface* GridMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_DevGrid.M_DevGrid")))
		DevGridMesh->SetMaterial(0, GridMat);
	DevGridMesh->SetVisibility(bDevGridVisible);

	// ── 标牌字体 RobotoDistanceField（引擎内置）与文字材质（半透明→不透明回退）；都 AddToRoot 防止运行时被 GC ──
	UFont* GridFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
	UMaterialInterface* GridTextMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/AntiAliasedTextMaterialTranslucent.AntiAliasedTextMaterialTranslucent"));
	if (!GridTextMat) GridTextMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialOpaque.DefaultTextMaterialOpaque"));
	if (GridTextMat) GridTextMat->AddToRoot(); // keep alive for runtime-built text components in -game
	if (GridFont) GridFont->AddToRoot();
	// UTextRender geometry lies in its local YZ plane (text right = +Y, text up = +Z, faces +X). Flat-on-the-ground
	// text is unreadable from the chase camera, so every cell id is an upright sign rotated to face the oncoming
	// driver: normal = -route tangent, up = world Z, right = cross(up, normal).
	TArray<FVector> AllSamples;
	{
		static const int32 GridEvents[4] = { 0, 3, 4, 5 };
		for (int32 E = 0; E < 4; ++E) AllSamples.Append(FFuelTracks::Get(GridEvents[E]).Samples);
	}
	const TArray<FVector>& RSamples = AllSamples;
	const int32 RSampleCount = RSamples.Num();
	for (int32 R = 0; R < Rows; ++R)
	{
		for (int32 C = 0; C < Cols; ++C)
		{
			const float CX = X0 + (C + 0.5f) * CellCm;
			const float CY = Y1 - (R + 0.5f) * CellCm;
			FVector Dir(1.f, 0.f, 0.f);
			if (RSampleCount > 4)
			{
				int32 BestI = 0;
				float BestD2 = TNumericLimits<float>::Max();
				for (int32 I = 0; I < RSampleCount; ++I)
				{
					const float DDX = RSamples[I].X - CX, DDY = RSamples[I].Y - CY;
					const float D2 = DDX * DDX + DDY * DDY;
					if (D2 < BestD2) { BestD2 = D2; BestI = I; }
				}
				const FVector Tan = (RSamples[FMath::Min(BestI + 2, RSampleCount - 1)] - RSamples[FMath::Max(BestI - 2, 0)]).GetSafeNormal2D();
				if (!Tan.IsNearlyZero()) Dir = Tan;
			}
			// ── 标牌朝向：UTextRender 文字面朝 +X，故取 X 轴 = -路线切向（面向来车），Z 向上，Y = Z×X ──
			const FVector XAxis = -Dir;
			const FVector ZAxis(0.f, 0.f, 1.f);
			const FVector YAxis = FVector::CrossProduct(ZAxis, XAxis);
			const FRotator SignRot = FMatrix(XAxis, YAxis, ZAxis, FVector::ZeroVector).Rotator();
			FString ColName;
				// ── 列名：C<26 → 'A'+C；否则两位字母 AA..；行号从 1 开始 ──
				if (C < 26) ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + C));
				else { ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (C / 26) - 1)); ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (C % 26))); }
				const FString Name = FString::Printf(TEXT("%s%d"), *ColName, R + 1);
			UTextRenderComponent* Tx = NewObject<UTextRenderComponent>(this);
			AddInstanceComponent(Tx);
			Tx->SetMobility(EComponentMobility::Movable);
			Tx->SetupAttachment(SceneRoot);
			Tx->SetText(FText::FromString(Name));
			Tx->SetTextRenderColor(FColor(255, 236, 70));
			Tx->SetHorizontalAlignment(EHTA_Center);
			Tx->SetVerticalAlignment(EVRTA_TextCenter);
			// ── 字高 3.2m：前方约 20-100m 可读又不遮挡追尾相机；不投影/不碰撞/不参与导航 ──
			Tx->SetWorldSize(320.f); // 3.2 m glyphs: readable ~20-100 m ahead, never blocking the chase camera
			Tx->SetCastShadow(false);
			Tx->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Tx->SetCanEverAffectNavigation(false);
			if (GridTextMat) Tx->SetTextMaterial(GridTextMat);
			if (GridFont) Tx->SetFont(GridFont);
			Tx->SetWorldLocationAndRotation(FVector(CX, CY, FFuelTerrain::SinaiMeshHeightCm(CX, CY) + 360.f), SignRot);
			Tx->RegisterComponent();
			Tx->SetVisibility(false);
			DevGridLabels.Add(Tx);
		}
	}
	DevGridLabelOn.Init(0, DevGridLabels.Num());
	DevGridCurCell = -1;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] DevGrid built: %dx%d cells (%d labels, %d line verts), origin=(%.0f,%.0f) cell=%.0fcm"), Cols, Rows, DevGridLabels.Num(), Verts.Num(), X0, Y0, CellCm);
#endif
}


// Per-frame dev grid label LOD: only cells within 210 m of the chase camera show their id sign (the cell the camera
// is over is highlighted cyan), so screenshots stay clean and the overlay costs a few dozen visibility checks.
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateDevGridLabels（仅非 Shipping 构建）
// 作用：开发网格标牌的每帧 LOD——只在追尾相机 18m..210m 环带内的格子显示格名标牌（相机所在格本身不显示，其编号在
//   开发 HUD 中读取，避免挡住镜头）；相机所在格高亮为青色，离开后恢复黄色；网格隐藏时关闭全部标牌。
// 流程：网格未显示 → 全部关闭并复位 DevGridCurCell；取相机位置（无相机时用上次缓存 LastDevCamPos）→ 计算当前所在格
//   → 变化时切换旧格/新格颜色 → 遍历全部格子按距离平方判断 18m<D<210m 决定开关（仅在状态变化时 SetVisibility）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateDevGridLabels()
{
	// ── P72：地面引导线显隐同步（全构建，不依赖开发网格标签）：选项开关关闭、或路线视图整体隐藏（菜单/自由驾驶）时整条线隐藏 ──
	if (GLineSection >= 0 && OverlayMesh)
	{
		const bool bRouteVisible = (!RutsMesh || RutsMesh->IsVisible());
		const bool bWant = FFuelGraphics::GetRacingLineEnabled() != 0 && bRouteVisible;
		if (bWant != GLineLastVisible)
		{
			GLineLastVisible = bWant;
			OverlayMesh->SetMeshSectionVisible(GLineSection, bWant);
		}
	}
#if !UE_BUILD_SHIPPING
	const int32 Num = DevGridLabels.Num();
	if (Num == 0 || DevGridLabelOn.Num() != Num) return;
	if (!bDevGridVisible)
	{
		for (int32 I = 0; I < Num; ++I)
		{
			if (DevGridLabelOn[I]) { DevGridLabelOn[I] = 0; if (DevGridLabels[I]) DevGridLabels[I]->SetVisibility(false); }
		}
		DevGridCurCell = -1;
		return;
	}
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector Cam = PCM ? PCM->GetCameraLocation() : LastDevCamPos;
	if (PCM) LastDevCamPos = Cam;
	const float CellCm = FuelConst::SinaiGridCellCm;
	const int32 Cols = FuelConst::SinaiGridCols;
	const int32 Rows = FuelConst::SinaiGridRows;
	const float X0 = FuelConst::SinaiOriginXCm + FuelConst::SinaiGridMinLxM * 100.f;
	const float Y1 = FuelConst::SinaiGridMaxLyM * 100.f;
	const int32 CurCol = FMath::FloorToInt((Cam.X - X0) / CellCm);
	const int32 CurRow = FMath::FloorToInt((Y1 - Cam.Y) / CellCm);
	const int32 CurCell = (CurCol >= 0 && CurCol < Cols && CurRow >= 0 && CurRow < Rows) ? CurRow * Cols + CurCol : -1;
	// ── 相机所在格变化：旧格恢复黄色 (255,236,70)，新格高亮青色 (40,235,255) ──
	if (CurCell != DevGridCurCell)
	{
		if (DevGridCurCell >= 0 && DevGridLabels.IsValidIndex(DevGridCurCell) && DevGridLabels[DevGridCurCell])
			DevGridLabels[DevGridCurCell]->SetTextRenderColor(FColor(255, 236, 70));
		if (CurCell >= 0 && DevGridLabels.IsValidIndex(CurCell) && DevGridLabels[CurCell])
			DevGridLabels[CurCell]->SetTextRenderColor(FColor(40, 235, 255));
		DevGridCurCell = CurCell;
	}
	// ── 标牌显示半径 210m ──
	const float ShowR2 = 21000.f * 21000.f; // 210 m
	for (int32 I = 0; I < Num; ++I)
	{
		const int32 R = I / Cols, C = I % Cols;
		const float DX = X0 + (C + 0.5f) * CellCm - Cam.X;
		const float DY = Y1 - (R + 0.5f) * CellCm - Cam.Y;
		const float D2 = DX * DX + DY * DY;
		// 18 m..210 m from the camera: the cell the camera is parked in never covers its own shot (that id is in the
		// dev HUD readout), neighbours stay readable as small signposts.
		// ── 仅 18m..210m 环带显示；状态改变时才 SetVisibility，开销仅几十次比较 ──
		const uint8 bOn = (D2 < ShowR2 && D2 > 1800.f * 1800.f) ? 1 : 0;
		if (bOn != DevGridLabelOn[I])
		{
			DevGridLabelOn[I] = bOn;
			if (DevGridLabels[I]) DevGridLabels[I]->SetVisibility(bOn != 0);
		}
	}
#endif
}
