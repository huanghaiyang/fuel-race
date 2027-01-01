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
//     随路线视图显隐、切换赛事时重建；顶点高度 = max(SinaiGridCmImpl 细网格, SinaiCoarseMeshZCm + 0.4) + 断面抬升（P71 改细高度贴地）。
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
	const float RutLiftU[RutCols] = { 0.00f, 0.62f, 0.02f, 0.22f, 0.02f, 0.62f, 0.00f }; // P86：抬高沙唇（0.40→0.62）与沟间脊（0.18→0.22），配合乘性阴影读出真实凹陷深度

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

	// P72-B 冷暖收敛（与车轮沙尘 / RutDeform 同一规则）：路线印痕顶点色蓝通道不超过红通道、绿通道不超过红通道×1.06，
	// 盐碱近白壳等 B≥G≥R 的地表不会把车辙染成微蓝白；暖沙/砾石/红岩的地面反照率色相保留。
	constexpr float kRutGreenCap = 1.06f;
	inline FLinearColor RutNeutralWarm(const FLinearColor& In)
	{
		FLinearColor Out = In;
		Out.B = FMath::Min(Out.B, Out.R);
		Out.G = FMath::Min(Out.G, Out.R * kRutGreenCap);
		Out.A = 1.f;
		return Out;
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
	// ── P96b：同一赛事重复调用（世界初始化/赛事选择/开赛可能连续构建 3 次，几何是 EvIdx 的纯函数）直接跳过 ──
	const int32 EvCanon = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	if (RutsBuiltEvent == EvCanon && RutsChunkUsed > 0) return;
	// ── P96/P96b：清空旧印痕网格段并复位池计数，组件复用不销毁（RutsMesh 仅作路线视图显隐开关，保持空）──
	ReleaseRutsChunkComps();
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
	// ── P68-3："添加更多的纵横交错的引导车辙"：纵向引导印痕 12 → 14 条（4 出发锚定 + 5 长疤痕 + 5 局部窗口），
	//    另在下方新增每赛段 3~4 条“横穿/斜穿赛道”的横向印痕（与纵向印痕形成 X 形交汇，见 CrossCount）──
	FRandomStream Rng(9100 + EvIdx * 37);
	const int32 NumRuts = 10; // P84: 14→10（4出发锚定+3长+3局部），配合2m加密行距总顶点数反而下降且更像自然车辙
	TArray<FRutDef> Ruts;
	Ruts.SetNum(NumRuts);
	for (int32 R = 0; R < NumRuts; ++R)
	{
		FRutDef& D = Ruts[R];
		D.CenterN = Rng.FRandRange(-0.50f, 0.50f);
		D.AmpN = Rng.FRandRange(0.25f, 0.72f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
		// ── P46 更弯：三层波长整体缩短（P26：900..1700 / 330..640 / 140..260m）──
		D.Lam[0] = Rng.FRandRange(620.f, 1050.f); // P84 更自然的缓弯
		D.Lam[1] = Rng.FRandRange(190.f, 380.f);
		D.Lam[2] = Rng.FRandRange(55.f, 120.f);
		D.Ph[0] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[1] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[2] = Rng.FRandRange(0.f, 6.2832f);
		// ── P46 更宽：半宽 1.10..2.00m（P26 为 0.70..1.50m）；强度 0.44..0.80；深度系数 0.70..1.05；Dark 0.40..0.60 ──
		D.HalfWCm = Rng.FRandRange(85.f, 155.f); // P84 收窄，避免夸张宽疤
		D.Strength = Rng.FRandRange(0.38f, 0.68f);
		D.DepthScale = Rng.FRandRange(0.70f, 1.05f);
		D.Dark = Rng.FRandRange(0.52f, 0.72f);
		// ── P66 分区：0..3 出发锚定（从 0m 起、铺到 30..62% 全程）；4..7 长疤痕（近乎起点 → 80..100%）；8..11 局部窗口 ──
		if (R < 4)
		{
			// 出发锚定：路线起点 0m 处即有（不做起点羽化），4 条分散在路面不同横向位置，车一起步就能看到引导车辙
			D.bStart = true;
			D.T0 = 0.f;
			D.T1 = Rng.FRandRange(0.30f, 0.62f);
			D.CenterN = (R - 1.5f) * 0.24f + Rng.FRandRange(-0.06f, 0.06f); // 约 -0.42 / -0.18 / +0.18 / +0.42
			D.AmpN = Rng.FRandRange(0.35f, 0.75f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
			D.Strength = FMath::Min(0.78f, D.Strength + 0.10f);
			D.DepthScale = FMath::Max(D.DepthScale, 0.82f);
		}
		else if (R < 7)
		{
			// long scar (5 条): runs most of the route, starting near the grid (0..6 %) and ending anywhere in 80..100 %
			D.T0 = Rng.FRandRange(0.0f, 0.06f);
			D.T1 = Rng.FRandRange(0.80f, 1.0f);
			D.Strength = FMath::Min(0.78f, D.Strength + 0.08f);
		}
		else
		{
			// partial scar (5 条): roughly 16-36 % of the route inside a random window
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
		// ── P96c：同一条印痕的所有分块写入同一个 PMC 的多个 Section（组件数 659 → ~11，Draw Call/三角形不变）──
		//   659 个独立 UProceduralMeshComponent 让渲染线程每帧逐图元做可见性/场景更新，是 Draw 线程 ~30ms 的主因之一。
		UProceduralMeshComponent* RutComp = nullptr;
		int32 RutSec = 0;
		TArray<FVector> Verts; TArray<FVector> Normals;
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
			const int32 Rows = FMath::Max(2, FMath::CeilToInt((A1 - A0) / 2.0f) + 1); // P84 行距 4.0→2.0m，贴合地形折线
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
					// ── 贴地：P71 改取细网格 SinaiGridCmImpl（可见细面同高度，±2.5km 内不被细面埋住/不浮起），
					//    另与粗网格高度+0.4cm 取大值兜底；沟底仅再抬高 0.9cm；沙唇/沙脊按断面抬升 + 断面坡度倾斜法线 ──
					const float ZMesh = SinaiGridCmImpl(QX, QY);
					const float ZCoarse = SinaiCoarseMeshZCm(QX, QY) + 0.4f;
					const float ZBase = FMath::Max(ZMesh, ZCoarse) + 0.22f; // P84 紧贴地表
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
					case 0: Shade = 0.80f; EdgeFade = 0.72f; break;   // 最外缘：过渡到原地面
					case 1: Shade = D.Dark * 1.08f; EdgeFade = 1.00f; break; // 外沙唇（轻微提亮）
					case 2: Shade = D.Dark * 0.66f; EdgeFade = 1.00f; break; // 外轮沟底（压实略暗）
					case 3: Shade = D.Dark * 0.93f; EdgeFade = 0.96f; break; // 沟间沙脊
					case 4: Shade = D.Dark * 0.66f; EdgeFade = 1.00f; break; // 内轮沟底（压实略暗）
					case 5: Shade = D.Dark * 1.08f; EdgeFade = 1.00f; break; // 内沙唇（轻微提亮）
					default: Shade = 0.80f; EdgeFade = 0.72f; break;  // 最外缘
					}
					Shade = FMath::Clamp(Shade, 0.12f, 1.30f);
					const FLinearColor C = RutNeutralWarm(FFuelTerrain::ColorAt(QX, QY));
					Colors.Add(FLinearColor(C.R * Shade, C.G * Shade, C.B * Shade, Wa * EdgeFade));
					Tangents.Add(FProcMeshTangent(Dir.X, Dir.Y, Dir.Z));
				}
			}
			// ── P96：把本赛段这一段的印痕行按 ≤255 四边形（≈510m @2m 行距）切成独立网格分段写入 ──
			// 旧实现每条印痕把全部赛段合并成一个数公里~数十公里长的 MeshSection：包围盒横跨整条赛道，视锥裁剪永远命中，
			// 33 个分段合计 1.9M 三角形每帧都在 TranslucencyAfterDOFModulate 里光栅化（实测约 17ms GPU，清天晴日亦然）。
			// 切块后每块包围盒只覆盖 ~510m，相机数百米外的印痕被视锥/遮挡裁剪掉；相邻块共享边界行（顶点值完全相同）无接缝。
			constexpr int32 P96_ChunkQuads = 255;
			const int32 StageVertBase = Verts.Num() - Rows * RutCols;
			for (int32 R0 = 0; R0 < Rows - 1; R0 += P96_ChunkQuads)
			{
				const int32 R1 = FMath::Min(R0 + P96_ChunkQuads, Rows - 1); // 块覆盖行 [R0..R1]（含共享边界行）
				const int32 V0 = StageVertBase + R0 * RutCols;
				const int32 VN = (R1 - R0 + 1) * RutCols;
				TArray<FVector> CV; CV.Append(&Verts[V0], VN);
				TArray<FVector> CN; CN.Append(&Normals[V0], VN);
				TArray<FVector2D> CUV; CUV.Append(&UVs[V0], VN);
				TArray<FLinearColor> CC; CC.Append(&Colors[V0], VN);
				TArray<FProcMeshTangent> CT; CT.Append(&Tangents[V0], VN);
				TArray<int32> CTris;
				CTris.Reserve((R1 - R0) * (RutCols - 1) * 6);
				for (int32 I = R0; I < R1; ++I)
				{
					for (int32 J = 0; J < RutCols - 1; ++J)
					{
						const int32 A = (I - R0) * RutCols + J, B = A + 1, C = A + RutCols, Dd = C + 1;
						// ── 与道路带相同的朝上绕序（R×D=-Z，故 A,B,C 为正面）──
						CTris.Add(A); CTris.Add(B); CTris.Add(C);
						CTris.Add(B); CTris.Add(Dd); CTris.Add(C);
					}
				}
				// ── P96c：每个 ~510m 块写入该印痕所属组件的下一个 Section（独立包围盒→逐组件裁剪；组件数大幅减少）──
				if (!RutComp) RutComp = AcquireRutsChunkComp();
				if (RutComp)
				{
					RutComp->CreateMeshSection_LinearColor(RutSec, CV, CTris, CN, CUV, CC, CT, false, false);
					if (RouteRutsMaster) RutComp->SetMaterial(RutSec, RouteRutsMaster);
					++RutSec;
				}
				TotalVerts += CV.Num();
				TotalTris += CTris.Num() / 3;
				++Section;
			}
		}
	}
	// ============================================================================================
	// P68-3 横向 / 斜向穿越印痕（cross ruts）——“纵横交错”的“横”：
	//   每个赛段 3 条（SS1 起跑段 4 条，其中第一条紧贴出发点 5.5% 处，发车就能看到 X 形交汇的引导车辙）。
	//   走向与路线切向成 ±24°..62° 交替，从路面一侧边缘贯穿到另一侧（半长 = 路面半宽 / |sin θ|，夹 6.5..30m），
	//   带轻微弓形弯曲 + 小摆动（不是直尺线）；行距 2.5m，横断面沿用纵向印痕同一个 7 列凹槽剖面与顶点色规则，
	//   两端 3.5m 羽化淡出，深度 = 该赛段基准深度 × 0.55..0.85（比主纵向疤痕略浅，避免盖过主引导线）。
	// ============================================================================================
	int32 CrossCount = 0;
	{
		// P96c：全部横穿印痕共用一个 PMC 的多个 Section
		UProceduralMeshComponent* CrossComp = nullptr;
		int32 CrossSec = 0;
		FRandomStream XRng(4700 + EvIdx * 53);
		for (int32 Stage = 0; Stage < NumStages; ++Stage)
		{
			const float GS = StageStart[Stage], GL = StageLen[Stage];
			if (GL < 40.f) continue;
			const int32 NCross = (Stage == 0) ? 3 : 2; // P84: 减少横穿印痕，避免涂鸦感
			const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)) * 0.01f;
			for (int32 K = 0; K < NCross; ++K)
			{
				float Frac = (Stage == 0 && K == 0) ? 0.055f : ((static_cast<float>(K) + 0.5f) / static_cast<float>(NCross) + XRng.FRandRange(-0.07f, 0.07f));
				Frac = FMath::Clamp(Frac, 0.04f, 0.96f);
				const float AtM = Frac * GL;
				FVector RDir;
				const FVector P0 = RS.PosAt(Stage, AtM, &RDir, 0.f);
				RDir = FVector(RDir.X, RDir.Y, 0.f).GetSafeNormal();
				const FVector RRt(-RDir.Y, RDir.X, 0.f);
				const float Sign = ((Stage + K) & 1) ? -1.f : 1.f;
				const float Ang = Sign * XRng.FRandRange(0.42f, 1.08f);
				const float Cs = FMath::Cos(Ang), Sn = FMath::Sin(Ang);
				const FVector XD = (RDir * Cs + RRt * Sn).GetSafeNormal();
				const FVector XP(-XD.Y, XD.X, 0.f);
				const float HalfLen = FMath::Clamp(Hwm * 1.02f / FMath::Max(0.30f, FMath::Abs(Sn)), 6.5f, 30.f);
				const float HalfW = XRng.FRandRange(80.f, 135.f);
				const float Bow = XRng.FRandRange(-1.0f, 1.0f);
				const float DepthScale = XRng.FRandRange(0.50f, 0.78f);
				const float Dark = XRng.FRandRange(0.52f, 0.68f);
				const float Str = XRng.FRandRange(0.42f, 0.68f);
				const float HBase = RutDepthCmForStage(Stage) * DepthScale;
				const int32 Rows = FMath::Max(2, FMath::CeilToInt(2.f * HalfLen / 1.5f) + 1); // P84 横穿行距 1.5m
				TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris;
				TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
				Verts.Reserve(Rows * RutCols); Normals.Reserve(Rows * RutCols); UVs.Reserve(Rows * RutCols);
				for (int32 I = 0; I < Rows; ++I)
				{
					const float S = FMath::Lerp(-HalfLen, HalfLen, static_cast<float>(I) / static_cast<float>(Rows - 1)); // metres along the crossing
					const float Edge = FMath::Max(0.f, HalfLen - FMath::Abs(S));
					const float Fade = FMath::SmoothStep(0.f, 3.5f, Edge);
					const float BowOff = Bow * FMath::Sin(3.1415926f * (S + HalfLen) / (2.f * HalfLen)) + 0.30f * FMath::Sin(S * 1.35f + Stage * 1.3f + K);
					const FVector QC = P0 + XD * (S * 100.f) + XP * (BowOff * 100.f);
					const float Wa = Fade * Str;
					const float H = HBase * Fade * (0.80f + 0.20f * FMath::Sin(S * 2.1f + K * 1.7f + Stage));
					for (int32 J = 0; J < RutCols; ++J)
					{
						const float T = RutT[J];
						const float Off = (T * 2.f - 1.f) * HalfW;
						const float QX = QC.X + XP.X * Off, QY = QC.Y + XP.Y * Off;
						const float ZMesh = SinaiGridCmImpl(QX, QY);
						const float ZCoarse = SinaiCoarseMeshZCm(QX, QY) + 0.4f;
						const float ZBase = FMath::Max(ZMesh, ZCoarse) + 0.22f; // P84 紧贴地表
						Verts.Add(FVector(QX, QY, ZBase + RutLiftU[J] * H));
						const int32 Jm = FMath::Max(J - 1, 0), Jp = FMath::Min(J + 1, RutCols - 1);
						const float DX = (RutT[Jp] - RutT[Jm]) * 2.f * HalfW;
						const float Slope = (RutLiftU[Jp] - RutLiftU[Jm]) * H / FMath::Max(DX, 1.f);
						Normals.Add((FFuelTerrain::NormalAt(QX, QY) - XP * Slope).GetSafeNormal());
						UVs.Add(FVector2D(T, (S + HalfLen) * 100.f / 600.f));
						float Shade = 1.f, EdgeFade = 1.f;
						switch (J)
						{
						case 0: Shade = 0.80f; EdgeFade = 0.55f; break;
						case 1: Shade = Dark * 1.08f; EdgeFade = 1.00f; break;
						case 2: Shade = Dark * 0.66f; EdgeFade = 1.00f; break;
						case 3: Shade = Dark * 0.93f; EdgeFade = 0.96f; break;
						case 4: Shade = Dark * 0.66f; EdgeFade = 1.00f; break;
						case 5: Shade = Dark * 1.08f; EdgeFade = 1.00f; break;
						default: Shade = 0.80f; EdgeFade = 0.72f; break;
						}
						Shade = FMath::Clamp(Shade, 0.12f, 1.30f);
						const FLinearColor C = RutNeutralWarm(FFuelTerrain::ColorAt(QX, QY));
						Colors.Add(FLinearColor(C.R * Shade, C.G * Shade, C.B * Shade, Wa * EdgeFade));
						Tangents.Add(FProcMeshTangent(XD.X, XD.Y, 0.f));
					}
				}
				for (int32 I = 0; I < Rows - 1; ++I)
				{
					for (int32 J = 0; J < RutCols - 1; ++J)
					{
						const int32 A = I * RutCols + J, B = A + 1, C = (I + 1) * RutCols + J, Dd = C + 1;
						Tris.Add(A); Tris.Add(B); Tris.Add(C);
						Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
					}
				}
				// ── P96c：横穿印痕同样写入共用组件的顺序 Section ──
				if (!CrossComp) CrossComp = AcquireRutsChunkComp();
				if (CrossComp)
				{
					CrossComp->CreateMeshSection_LinearColor(CrossSec, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
					if (RouteRutsMaster) CrossComp->SetMaterial(CrossSec, RouteRutsMaster);
					++CrossSec;
				}
				TotalVerts += Verts.Num();
				TotalTris += Tris.Num() / 3;
				++Section;
				++CrossCount;
			}
		}
	}
	// P96b：本次没用到的池内余量组件清空并移出场景（不销毁，留待下次复用）
	for (int32 I = RutsChunkUsed; I < RutsChunkComps.Num(); ++I)
	{
		if (UProceduralMeshComponent* C = RutsChunkComps[I])
		{
			C->ClearAllMeshSections();
			if (C->IsRegistered()) C->UnregisterComponent();
		}
	}
	RutsBuiltEvent = EvIdx;
	UE_LOG(LogTemp, Display, TEXT("[FR-RUTS] event=%d ruts=%d (start-anchored=4) cross=%d sections=%d verts=%d tris=%d routeLen=%.0fm mat=%d (P68-3 14 long + cross ruts / widened road)"),
		EvIdx, NumRuts, CrossCount, Section, TotalVerts, TotalTris, Total, RouteRutsMaster != nullptr);
}