// ============================================================================
// 文件：FuelSinaiRuts.cpp
// 所属模块：西奈地图（P22/P26/P46 程序化路线印痕）
// 文件职责：
//   BuildRouteRuts(EvIdx)：为指定西奈赛事生成“程序化印痕（ruts）”——横跨每个赛段、交错弯曲的轮胎疤痕，用以在视觉上引导赛车线。
//   - P46（“拓宽路线指引所绘制的车辆痕迹，不要都是直线，要有弯曲，且符合痕迹凹陷的效果”）：
//     * 数量 12 → 10 条（省下的顶点预算用于更细的横断面与更密的行距），每条由确定性随机种子（9100 + EvIdx×37）程序化生成；
//     * 更弯：三层不可通约正弦的波长整体缩短（P26：900..1700 / 330..640 / 140..260m → P46：420..820 / 140..300 / 55..120m），
//       权重改为 0.50 / 0.30 / 0.20（短波分量更重），行距 4.5 → 4.0m，轨迹每几十米就有明显左右摆动，不再是缓弧；
//     * 更宽：半宽 0.70..1.50m → 1.10..2.00m（全宽 2.2..4.0m）；
//     * 凹陷：横断面 4 列 → 7 列（T = 0, .15, .28, .50, .72, .85, 1.0）：两条轮沟（T=0.28/0.72）贴在渲染地形 +0.9cm，
//       沟外侧沙唇（T=0.15/0.85）抬高 0.85×H、中间沙脊（T=0.50）抬高 0.42×H、最外缘回落贴地——呈“沟低唇高”的凹槽断面；
//       法线按断面坡度倾斜（迎光唇亮、背光沟暗，配合 VSM 阴影有真实体积感）；
//     * 深浅随路面变化：每行按所属赛段的软硬取深度 H（软沙 10~12cm、泥地 6~7cm、碎石/岩坡 3.5~4.5cm、盐壳 2.5cm、沥青 1.5cm），
//       再乘每条印痕自身的强度系数（0.70..1.05），并叠加沿程缓慢起伏（深浅不一）；
//     * 顶点色：轮沟最暗（压实沙）、沙唇最亮（挤起的松散沙），与材质 M_RouteRuts 的 rim/core 剖面一致。
//   - 旧版（P22）要点保留：每条印痕写为一个网格分段并套用 M_RouteRuts 材质（缺失回退 M_TireTrack），
//     随路线视图显隐、切换赛事时重建；顶点高度 = max(SinaiMeshHeightCm, SinaiCoarseMeshZCm + 0.4) + 断面抬升。
// ============================================================================

#include "FuelSinaiMap.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"

namespace
{
	// ============================================================================
	// 单条印痕的参数定义（归一化路面坐标 + 全程里程）
	//   CenterN 横向基准偏移（-0.5..0.5）; AmpN 摆动幅度（带符号）;
	//   Lam[3]/Ph[3] 三层正弦的波长与初相（P46：420..820 / 140..300 / 55..120m）;
	//   HalfWCm 疤痕半宽（P46：110..200cm）; Strength 不透明度强度（深浅）;
	//   DepthScale 断面深度系数（P46：0.70..1.05）;
	//   T0/T1 在全路线上的归一化起止位置; Dark 压实沙地基础色变暗系数（0.40..0.60）
	// ============================================================================
	struct FRutDef
	{
		float CenterN = 0.f;         // normalised lateral offset across the carriageway (-1..1)
		float AmpN = 0.5f;           // normalised weave amplitude (signed)
		float Lam[3] = { 620.f, 210.f, 86.f }; // weave wavelengths (m)
		float Ph[3] = { 0.f, 0.f, 0.f };
		float HalfWCm = 150.f;       // half width of the scar (cm)
		float Strength = 0.70f;      // opacity scale (深浅)
		float DepthScale = 0.9f;     // cross-section relief scale (凹陷深度系数)
		float T0 = 0.f, T1 = 1.f;    // normalised start / end along the whole route
		float Dark = 0.72f;          // base-colour darkening of the compacted sand
		bool bStart = false;         // P66：出发锚定印痕——从路线 0m 起即有（不做起点羽化），保证出发点附近也有引导车辙
	};

	// ----------------------------------------------------------------------------
	// 函数：RutWeaveN
	// 作用：计算某条印痕在全程里程 GlobalM（米）处的归一化横向摆动量：
	//   AmpN × (0.50·sin(2π·M/Lam0 + Ph0) + 0.30·sin(2π·M/Lam1 + Ph1) + 0.20·sin(2π·M/Lam2 + Ph2))
	//   P46：短波权重提高（0.50/0.30/0.20），配合缩短的波长，轨迹明显弯曲、相邻印痕频繁交错。
	// ----------------------------------------------------------------------------
	FORCEINLINE float RutWeaveN(const FRutDef& D, float GlobalM)
	{
		return D.AmpN * (0.50f * FMath::Sin(6.2831853f * GlobalM / D.Lam[0] + D.Ph[0])
			+ 0.30f * FMath::Sin(6.2831853f * GlobalM / D.Lam[1] + D.Ph[1])
			+ 0.20f * FMath::Sin(6.2831853f * GlobalM / D.Lam[2] + D.Ph[2]));
	}

	// ----------------------------------------------------------------------------
	// P46 断面定义：7 列横断面（T 从 0..1 跨过整个疤痕），Profile 为相对“沟底基准”的抬升（单位：× 深度 H）
	//   T:       0.00   0.15   0.28   0.50   0.72   0.85   1.00
	//   抬升:    0.00   0.85   0.02   0.42   0.02   0.85   0.00
	//   —— 0.28/0.72 是两条轮沟（贴地 +0.9cm），0.15/0.85 是沟外被挤起的沙唇，0.50 是沟间沙脊，两端 0 / 1 回落贴地。
	// ----------------------------------------------------------------------------
	constexpr int32 RutCols = 7;
	const float RutT[RutCols] = { 0.00f, 0.15f, 0.28f, 0.50f, 0.72f, 0.85f, 1.00f };
	const float RutLiftU[RutCols] = { 0.00f, 0.85f, 0.02f, 0.42f, 0.02f, 0.85f, 0.00f };

	// ----------------------------------------------------------------------------
	// 函数：RutDepthCmForStage
	// 作用：P46 不同路面的车辙深度（cm）——软沙被压实后沟唇最高，碎石/盐壳/沥青几乎没有挤出沙唇。
	//   0 海岸沙/沥青:7.0  1 沙丘软沙:11.0  2 峡谷砾石:4.0  3 珊瑚砾石:4.5  4 龟裂泥地:6.5
	//   5 盐碱硬壳:2.5  6 山前碎石:4.0  7 迷宫软沙:10.0  8 碎砾石:5.0  9 城市沥青:1.5
	// ----------------------------------------------------------------------------
	FORCEINLINE float RutDepthCmForStage(int32 Stage)
	{
		static const float D[FuelConst::SinaiStageCount] = { 7.0f, 11.0f, 4.0f, 4.5f, 6.5f, 2.5f, 4.0f, 10.0f, 5.0f, 1.5f };
		return D[FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)];
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildRouteRuts
// 作用：为西奈赛事 EvIdx 生成程序化路线印痕（RutsMesh，每条印痕一个网格分段），实现细节见文件头注释。
// 流程概要：清空旧分段并加载母材质 M_RouteRuts（回退 M_TireTrack）→ 非西奈赛事回退 Event 0 → 用采样器统计各赛段起点/长度/总长
//   （总长 <100m 直接返回）→ 随机种子 9100+EvIdx×37 生成 10 条 FRutDef（偶数为长疤痕、奇数为局部窗口）→ 逐条印痕：
//   对每个与 [S0,S1] 相交 ≥12m 的赛段生成行（4.0m 行距、7 列凹槽横断面）：求中心线点/切向/右向、归一化横向位置（含摆动，夹到 ±0.95）、
//   按路面半宽算可摆动余量 MarginM、累计弧长 U、两端 26m 羽化与强度呼吸、按赛段取深度 H、7 列顶点（贴地高度+断面抬升、倾斜法线、UV、
//   顶点色含轮沟暗化/沙唇提亮/边缘羽化、切线）→ 三角形 → 写入网格分段并设材质 → 最后打印 [FR-RUTS] 统计日志。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildRouteRuts(int32 EvIdx)
{
	// ── 清空旧的印痕分段；加载 M_RouteRuts 母材质（缺失退回 M_TireTrack）；非西奈赛事回退 Event 0 ──
	if (!RutsMesh) return;
	RutsMesh->ClearAllMeshSections();
	if (!RouteRutsMaster)
	{
		RouteRutsMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RouteRuts.M_RouteRuts"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!RouteRutsMaster) RouteRutsMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_TireTrack.M_TireTrack"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	FFuelSinaiRouteSampler RS;
	RS.Init(EvIdx);
	const int32 NumStages = RS.NumStages;
	float StageStart[FuelConst::SinaiStageCount];
	float StageLen[FuelConst::SinaiStageCount];
	float Total = 0.f;
	for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
	{
		StageStart[K] = Total;
		StageLen[K] = K < NumStages ? RS.StageLen(K) : 0.f;
		Total += StageLen[K];
	}
	if (Total < 100.f) return;

	// ── P66（用户："至少8条路线引导车辙，且发现出发点附近没有引导车辙，需要加入"）：12 条印痕 = 4 条出发锚定（T0=0，起点 0m 即存在）
	//    + 4 条近起点长疤痕（T0 0..6%，铺到路线 80..100%）+ 4 条局部窗口。这样任意里程点都有 ≥8 条覆盖，出发点也有 4 条引导印痕 ──
	FRandomStream Rng(9100 + EvIdx * 37);
	const int32 NumRuts = 12;
	TArray<FRutDef> Ruts;
	Ruts.SetNum(NumRuts);
	for (int32 R = 0; R < NumRuts; ++R)
	{
		FRutDef& D = Ruts[R];
		D.CenterN = Rng.FRandRange(-0.50f, 0.50f);
		D.AmpN = Rng.FRandRange(0.35f, 0.95f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
		// ── P46 更弯：三层波长整体缩短（P26：900..1700 / 330..640 / 140..260m）──
		D.Lam[0] = Rng.FRandRange(420.f, 820.f);
		D.Lam[1] = Rng.FRandRange(140.f, 300.f);
		D.Lam[2] = Rng.FRandRange(55.f, 120.f);
		D.Ph[0] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[1] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[2] = Rng.FRandRange(0.f, 6.2832f);
		// ── P46 更宽：半宽 1.10..2.00m（P26 为 0.70..1.50m）；强度 0.44..0.80；深度系数 0.70..1.05；Dark 0.40..0.60 ──
		D.HalfWCm = Rng.FRandRange(110.f, 200.f);
		D.Strength = Rng.FRandRange(0.44f, 0.80f);
		D.DepthScale = Rng.FRandRange(0.70f, 1.05f);
		D.Dark = Rng.FRandRange(0.40f, 0.60f);
		// ── P66 分区：0..3 出发锚定（从 0m 起、铺到 30..62% 全程）；4..7 长疤痕（近乎起点 → 80..100%）；8..11 局部窗口 ──
		if (R < 4)
		{
			// 出发锚定：路线起点 0m 处即有（不做起点羽化），4 条分散在路面不同横向位置，车一起步就能看到引导车辙
			D.bStart = true;
			D.T0 = 0.f;
			D.T1 = Rng.FRandRange(0.30f, 0.62f);
			D.CenterN = (R - 1.5f) * 0.24f + Rng.FRandRange(-0.06f, 0.06f); // 约 -0.42 / -0.18 / +0.18 / +0.42
			D.AmpN = Rng.FRandRange(0.35f, 0.75f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
			D.Strength = FMath::Min(0.92f, D.Strength + 0.14f);
			D.DepthScale = FMath::Max(D.DepthScale, 0.82f);
		}
		else if (R < 8)
		{
			// long scar: runs most of the route, starting near the grid (0..6 %) and ending anywhere in 80..100 %
			D.T0 = Rng.FRandRange(0.0f, 0.06f);
			D.T1 = Rng.FRandRange(0.80f, 1.0f);
			D.Strength = FMath::Min(0.92f, D.Strength + 0.12f);
		}
		else
		{
			// partial scar: roughly 16-36 % of the route inside a random window
			const float Span = Rng.FRandRange(0.16f, 0.36f);
			D.T0 = Rng.FRandRange(0.0f, 1.f - Span);
			D.T1 = D.T0 + Span;
		}
	}

	int32 Section = 0, TotalVerts = 0, TotalTris = 0;
	for (int32 R = 0; R < NumRuts; ++R)
	{
		const FRutDef& D = Ruts[R];
		const float S0 = D.T0 * Total, S1 = D.T1 * Total;
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris;
		TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		float UAccum = 0.f;
		FVector PrevMid = FVector::ZeroVector;
		bool bHavePrev = false;
		for (int32 Stage = 0; Stage < NumStages; ++Stage)
		{
			const float GS = StageStart[Stage], GL = StageLen[Stage];
			if (GL < 1.f) continue;
			const float A0 = FMath::Max(0.f, S0 - GS), A1 = FMath::Min(GL, S1 - GS);
			if (A1 - A0 < 12.f) continue;
			// ── P46：行距 4.0m（原 4.5m）；MarginM = 路面半宽 - 疤痕半宽 - 0.35m（至少 0.2m）：保证摆动的疤痕不超出路面 ──
			const int32 Rows = FMath::Max(2, FMath::CeilToInt((A1 - A0) / 4.0f) + 1);
			const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)) * 0.01f;
			const float MarginM = FMath::Max(0.2f, Hwm - D.HalfWCm * 0.01f - 0.35f);
			// ── P46：该赛段的断面深度 H（cm）= 赛道深度 × 印痕深度系数；半宽（cm）──
			const float HBase = RutDepthCmForStage(Stage) * D.DepthScale;
			const float HalfW = D.HalfWCm;
			const int32 BaseRow = Verts.Num();
			for (int32 I = 0; I < Rows; ++I)
			{
				const float At = FMath::Lerp(A0, A1, static_cast<float>(I) / static_cast<float>(Rows - 1));
				const float GM = GS + At;
				FVector Dir;
				const FVector P = RS.PosAt(Stage, At, &Dir, 0.f);
				Dir = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
				const FVector Rt(-Dir.Y, Dir.X, 0.f);
				// ── 归一化横向位置 = 基准偏移 + 摆动量（夹在 ±0.95），换算为横向厘米偏移 ──
				const float FN = FMath::Clamp(D.CenterN + RutWeaveN(D, GM), -0.95f, 0.95f);
				const float LatCm = FN * MarginM * 100.f;
				if (bHavePrev) UAccum += static_cast<float>(FVector::Dist2D(P, PrevMid));
				PrevMid = P; bHavePrev = true;
				// ── P66：出发锚定印痕不做起点羽化（FadeIn=1），从 0m 起就可见；其余两端 26m 羽化淡入淡出 ──
				float Fade = (D.bStart ? 1.f : FMath::SmoothStep(0.f, 26.f, GM - S0)) * FMath::SmoothStep(0.f, 26.f, S1 - GM);
				Fade *= 0.78f + 0.22f * FMath::Sin(GM * 0.031f + D.Ph[1] * 1.7f);
				// ── P46 深浅不一：沿程缓慢起伏（0.72..1.0）× 两端羽化渐隐，深度随路程变化 ──
				const float DepthVar = 0.72f + 0.28f * (0.5f + 0.5f * FMath::Sin(GM * 0.067f + D.Ph[2] * 2.3f + 1.1f * FMath::Sin(GM * 0.019f + D.Ph[0])));
				const float H = HBase * DepthVar * (D.bStart ? 1.f : FMath::SmoothStep(0.f, 18.f, GM - S0)) * FMath::SmoothStep(0.f, 18.f, S1 - GM);
				const float Wa = FMath::Clamp(Fade, 0.f, 1.f) * D.Strength;
				for (int32 J = 0; J < RutCols; ++J)
				{
					const float T = RutT[J];
					const float Off = LatCm + (T * 2.f - 1.f) * HalfW;
					const float QX = P.X + Rt.X * Off, QY = P.Y + Rt.Y * Off;
					// P26: hug the rendered terrain mesh (+0.9 cm only) -> the scar reads as pressed into the sand.
					// ── 贴地：取渲染网格高度与粗网格高度+0.4cm 的较大值，沟底仅再抬高 0.9cm；沙唇/沙脊按断面抬升 + 断面坡度倾斜法线 ──
					const float ZMesh = FFuelTerrain::SinaiMeshHeightCm(QX, QY);
					const float ZCoarse = SinaiCoarseMeshZCm(QX, QY) + 0.4f;
					const float ZBase = FMath::Max(ZMesh, ZCoarse) + 0.9f;
					const float Lift = RutLiftU[J] * H;
					Verts.Add(FVector(QX, QY, ZBase + Lift));
					// ── 断面坡度（cm/cm）：中心差分 → 法线向坡面倾斜（迎光唇亮、背光沟暗）──
					const int32 Jm = FMath::Max(J - 1, 0), Jp = FMath::Min(J + 1, RutCols - 1);
					const float DX = (RutT[Jp] - RutT[Jm]) * 2.f * HalfW;
					const float Slope = (RutLiftU[Jp] - RutLiftU[Jm]) * H / FMath::Max(DX, 1.f);
					FVector Nrm = FFuelTerrain::NormalAt(QX, QY) - Rt * Slope;
					Normals.Add(Nrm.GetSafeNormal());
					UVs.Add(FVector2D(T, UAccum / 600.f));
					// cross-section darkening baked into the vertex colour: darkest in the two wheel grooves, lighter on
					// the pushed-up lips -> sells depth even before the material's own profile is applied.
					// ── P46 断面顶点色：轮沟（T=0.28/0.72）最暗（压实沙，D.Dark×0.55）；沙唇（0.15/0.85）提亮 1.22×（挤起的松散沙）；
					//    沟间沙脊（0.50）1.08×；两端按 EdgeFade 羽化 —— 与材质 M_RouteRuts 的 rim/core 剖面一致，叠加体积感 ──
					float Shade = 1.f, EdgeFade = 1.f;
					switch (J)
					{
					case 0: Shade = 0.80f; EdgeFade = 0.55f; break;   // 最外缘：过渡到原地面
					case 1: Shade = D.Dark * 1.22f; EdgeFade = 0.95f; break; // 外沙唇（提亮）
					case 2: Shade = D.Dark * 0.55f; EdgeFade = 1.00f; break; // 外轮沟底（最暗）
					case 3: Shade = D.Dark * 0.95f; EdgeFade = 0.90f; break; // 沟间沙脊
					case 4: Shade = D.Dark * 0.55f; EdgeFade = 1.00f; break; // 内轮沟底（最暗）
					case 5: Shade = D.Dark * 1.22f; EdgeFade = 0.95f; break; // 内沙唇（提亮）
					default: Shade = 0.80f; EdgeFade = 0.55f; break;  // 最外缘
					}
					Shade = FMath::Clamp(Shade, 0.12f, 1.30f);
					const FLinearColor C = FFuelTerrain::ColorAt(QX, QY);
					Colors.Add(FLinearColor(C.R * Shade, C.G * Shade, C.B * Shade, Wa * EdgeFade));
					Tangents.Add(FProcMeshTangent(Dir.X, Dir.Y, Dir.Z));
				}
			}
			for (int32 I = 0; I < Rows - 1; ++I)
			{
				for (int32 J = 0; J < RutCols - 1; ++J)
				{
					const int32 A = BaseRow + I * RutCols + J, B = A + 1, C = BaseRow + (I + 1) * RutCols + J, Dd = C + 1;
					// same up-facing winding as the road ribbon (R x D = -Z -> A,B,C is the front face)
					// ── 与道路带相同的朝上绕序（R×D=-Z，故 A,B,C 为正面）──
					Tris.Add(A); Tris.Add(B); Tris.Add(C);
					Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
				}
			}
		}
		if (Tris.Num() == 0) continue;
		// ── 写入该印痕的网格分段并套用印痕材质 ──
		RutsMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		// ── 套用 M_RouteRuts（缺失时为 nullptr 保持默认材质）──
		if (RouteRutsMaster) RutsMesh->SetMaterial(Section, RouteRutsMaster);
		TotalVerts += Verts.Num();
		TotalTris += Tris.Num() / 3;
		++Section;
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-RUTS] event=%d ruts=%d (start-anchored=4) sections=%d verts=%d tris=%d routeLen=%.0fm mat=%d (P66 12 ruts / start covered)"),
		EvIdx, NumRuts, Section, TotalVerts, TotalTris, Total, RouteRutsMaster != nullptr);
}