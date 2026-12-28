// ============================================================================
// 文件：FuelTypesTerrain.cpp
// 所属模块：基础类型 / 西奈地表分层与坐标查询实现
// 文件职责：
//   实现西奈 40km 地图的地表分层权重计算与相关查询：
//   - SinaiWeightsCore：核心算法——根据到 10 条赛段路线的距离、海陆位置、高度与噪声，
//     输出 7 层地表权重（0 沙丘 / 1 海岸 / 2 峡谷 / 3 干谷 / 4 盐碱 / 5 砾石 / 6 碎石堆）；
//   - SinaiLayerWeightsAt / SinaiSaltWeight / SinaiVertexAt：对外查询（顶点烘焙用融合采样）；
//   - SinaiGridNameCm / SinaiGridCenterCm：QA 1km 网格（列 A..AN，行 1..40）与坐标互查；
//   - SinaiRoadHalfWidthCm / SinaiNearest / SinaiSurfaceName：赛段路面半宽、最近赛段以及
//     本地化的地表名称（在路面上/路外使用不同文案）。
// 说明：
//   - 所有计算先把世界厘米转为西奈本地米 (LX, LY)，距离单位为米；
//   - 7 层权重之和由末尾统一缩放保证 ≤ 0.97，剩余预算留给材质基底颗粒。
// ============================================================================

#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"


// P8: layer-weight core sharing the caller's stage distances (identical maths to the old inline version).
	// ----------------------------------------------------------------------------
	// 函数：SinaiWeightsCore
	// 作用：西奈地表 7 层混合权重核心算法（P8：复用调用方已算好的 10 个赛段距离 D[]，避免重复计算）。
	// 参数：G 西奈几何数据；LX/LY 本地米坐标；H 该点高度（米）；D[10] 到 10 条赛段中心线的距离（米）；
	//       OutW[7] 输出各层权重（0..1）。
	// 步骤：1) DRoute = 到最近赛段的距离；CoastD = 沿 (1,1) 方向的“离海岸线”有符号距离；
	//      2) 计算两层低频噪声 N1/N2，Land 为陆地遮罩（海岸外为 0），FarMask 为远离路线且不在盐盘/城区的远景遮罩；
	//      3) 逐层：各层由“到对应赛段的近距衰减”与“远景噪声分布”取较大值；
	//      4) 总权重超过 0.97 时等比缩放。
	// ----------------------------------------------------------------------------
	void SinaiWeightsCore(const FSinaiGeom& G, float LX, float LY, float H, const float D[FuelConst::SinaiStageCount], float OutW[7])
	{
		for (int32 I = 0; I < 7; ++I) OutW[I] = 0.f;
		float DRoute = D[0];
	for (int32 K = 1; K < FuelConst::SinaiStageCount; ++K) DRoute = FMath::Min(DRoute, D[K]);
		const float CoastD = (LX + LY) * 0.70710678f;
		const float N1 = 0.5f + 0.5f * Fbm(LX * 0.0014f + 1.3f, LY * 0.0014f + 4.7f, 3, 401);
	const float N2 = 0.5f + 0.5f * Fbm(LX * 0.0038f + 6.1f, LY * 0.0038f + 2.9f, 2, 409);
	const float Land = SS(-20.f, 120.f, CoastD);
	const float FarMask = SS(550.f, 1700.f, DRoute) * Land * (1.f - SS(100.f, 215.f, D[9]));

	// 0 Dune: SS2 high dunes + SS8 maze + far erg seas.
	// ── 层 0 沙丘：SS2 高沙丘（距 SS3 线 440m 内衰减）+ SS8 沙丘迷宫 + 远景沙海（N1 高频区域）──
	float WDune = FMath::Max(1.f - SS(150.f, 440.f, D[1]), 1.f - SS(70.f, 205.f, D[7]));
	WDune = FMath::Max(WDune, SS(0.54f, 0.70f, N1) * FarMask * 0.88f);
	OutW[0] = WDune;

	// 1 Coast: pale beach + SS4 coral shelf.
	// ── 层 1 海岸：海岸线（CoastD≈0 附近 ±100m 带）的浅色沙滩 + SS4 珊瑚陆架 ──
	float WCoast = SS(-60.f, 20.f, CoastD) * (1.f - SS(35.f, 145.f, CoastD)) * 0.95f;
	WCoast = FMath::Max(WCoast, (1.f - SS(80.f, 230.f, D[3])) * 0.85f);
	OutW[1] = WCoast;

	// 2 Canyon red floor, 3 wadi mud, 4 salt crust, 5 gravel shelf.
	// ── 层 2 峡谷红岩地面（SS3 线 158m 内）、层 3 干谷泥地（SS5 线 125m 内）、层 4 盐碱壳（SS6 线 195m 内）──
	OutW[2] = (1.f - SS(80.f, 158.f, D[2])) * 0.95f;
	OutW[3] = (1.f - SS(45.f, 125.f, D[4])) * 0.95f;
	OutW[4] = (1.f - SS(125.f, 195.f, D[5])) * 0.97f;
	// ── 层 5 砾石：SS9 砾石攻击段附近，以及远景低洼噪声区（N1<0.3..0.46 平滑过渡）──
	float WGravel = (1.f - SS(70.f, 185.f, D[8])) * 0.92f;
	WGravel = FMath::Max(WGravel, SS(0.46f, 0.30f, N1) * FarMask * 0.62f);
	OutW[5] = WGravel;

	// 6 Rubble / reg talus: near-route rocky aprons and far mountain skirts.
	// ── 层 6 碎石/岩屑坡：近路线高处（高度>15..38m 且在盐盘/城区之外）与远景山地裙（高度>58m）──
	const float NearRubble = SS(15.f, 38.f, H) * SS(60.f, 165.f, DRoute) * (1.f - SS(125.f, 195.f, D[5])) * (1.f - SS(100.f, 215.f, D[9])) * 0.72f;
	const float FarRubble = SS(58.f, 130.f, H) * FarMask * 0.80f;
	OutW[6] = FMath::Max(NearRubble, FarRubble);

	// Keep the layer stack additive-safe; base grain takes whatever budget is left.
	float Sum = 0.f;
	for (int32 I = 0; I < 7; ++I) Sum += OutW[I];
	// ── 权重总和限制：超过 0.97 时等比缩放，保证材质层叠加安全，剩余份额由基础颗粒层接住 ──
	if (Sum > 0.97f)
	{
		const float Sc = 0.97f / Sum;
		for (int32 I = 0; I < 7; ++I) OutW[I] *= Sc;
	}
}


	// P8: public wrappers. SinaiLayerWeightsAt keeps its old behaviour; SinaiVertexAt computes layer weights + colour
	// from ONE 10-stage distance pass (used by AFuelSinaiMap::BuildTerrain on worker threads; caller pre-heats
	// SinaiGeom() on the game thread first). Same maths as SinaiLayerWeightsAt + SinaiColorAt, so the terrain looks
	// identical, just with half the DistToStageM calls.
	// ----------------------------------------------------------------------------
	// 函数：FFuelTerrain::SinaiLayerWeightsAt
	// 作用：对外接口——计算世界坐标 (X,Y) 处的 7 层地表权重（内部计算 10 条赛段距离后调用 SinaiWeightsCore）。
	// 注意：高度 H 使用预烘焙高度网格 SinaiGridCmImpl（与渲染高度场一致）。
	// ----------------------------------------------------------------------------
	void FFuelTerrain::SinaiLayerWeightsAt(float X, float Y, float OutW[7])
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		SinaiWeightsCore(G, LX, LY, SinaiGridCmImpl(X, Y) * 0.01f, D, OutW);
	}

	// ----------------------------------------------------------------------------
	// 函数：FFuelTerrain::SinaiSaltWeight
	// 作用：西奈盐碱（sabkha）权重 0..1：与分层算法第 4 层（Salt）完全一致——距 SS6 盐盘路线 125m 内为 1，
	//       125..195m 平滑衰减到 0。散布系统据此在盐碱地禁植物、只稀疏摆岩石，并让盐碱边缘逐渐过渡。
	// ----------------------------------------------------------------------------
	float FFuelTerrain::SinaiSaltWeight(float X, float Y)
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		// mirrors layer 4 (Salt) of SinaiWeightsCore: full crust within 125 m of the stage-5 (salt pan) line,
		// fading to zero at 195 m -> the scatter rules fade with it, so the salt flat edge transitions gradually.
		// ── 只算到第 5 号赛段（盐盘 SS6）的距离，即可得到盐碱权重 ──
		const float D5 = DistToStageM(G, 5, LX, LY);
		return FMath::Clamp(1.f - SS(125.f, 195.f, D5), 0.f, 1.f);
	}

	// ----------------------------------------------------------------------------
	// 函数：FFuelTerrain::SinaiVertexAt
	// 作用：地形烘焙用融合采样——一次 10 赛段距离计算，同时输出 7 层权重与地表颜色，
	//       比分别调用 SinaiLayerWeightsAt + SinaiColorAt 少一半 DistToStageM 调用。
	// 线程安全：需主线程先预热 SinaiGeom()，之后可在工作线程并发调用（AFuelSinaiMap::BuildTerrain 使用）。
	// ----------------------------------------------------------------------------
	void FFuelTerrain::SinaiVertexAt(float X, float Y, float OutW[7], FLinearColor& OutColor)
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		SinaiWeightsCore(G, LX, LY, SinaiGridCmImpl(X, Y) * 0.01f, D, OutW);
		OutColor = SinaiColorCore(G, LX, LY, SinaiCoarseGridCmImpl(X, Y) * 0.01f, D);
	}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiGridNameCm
// 作用：世界坐标 -> QA 巡检网格名（1km 格，列 A..Z, AA..AN，行 1..40 从北到南编号）。
// 说明：越界返回 "--"；列号转字母：0..25 -> A..Z，26..39 -> AA..AN（Excel 式命名）。
// ----------------------------------------------------------------------------
FString FFuelTerrain::SinaiGridNameCm(float X, float Y)
{
	const float LXM = (X - FuelConst::SinaiOriginXCm) * 0.01f;
	const float LYM = Y * 0.01f;
	const float CellM = FuelConst::SinaiGridCellCm * 0.01f;
	const int32 Col = FMath::FloorToInt((LXM - FuelConst::SinaiGridMinLxM) / CellM);
	const int32 Row = FMath::FloorToInt((FuelConst::SinaiGridMaxLyM - LYM) / CellM);
	if (Col < 0 || Col >= FuelConst::SinaiGridCols || Row < 0 || Row >= FuelConst::SinaiGridRows) return TEXT("--");
	FString ColName;
	if (Col < 26) ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + Col));
	else { ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (Col / 26) - 1)); ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (Col % 26))); }
	return FString::Printf(TEXT("%s%d"), *ColName, Row + 1);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiGridCenterCm
// 作用：QA 网格名（如 "Q10"）-> 该 1km 格子的中心世界坐标（厘米）；名字非法或越界返回 false。
// 说明：字母部分按 26 进制解析列号，数字部分解析行号（1 起，从最北行开始）。
// ----------------------------------------------------------------------------
bool FFuelTerrain::SinaiGridCenterCm(const FString& CellName, float& OutX, float& OutY)
{
	const FString Trim = CellName.TrimStartAndEnd().ToUpper();
	int32 Split = 0;
	while (Split < Trim.Len() && Trim[Split] >= TEXT('A') && Trim[Split] <= TEXT('Z')) ++Split;
	if (Split <= 0 || Split >= Trim.Len()) return false;
	int32 Col = 0;
	for (int32 I = 0; I < Split; ++I) Col = Col * 26 + static_cast<int32>(Trim[I] - TEXT('A') + 1);
	Col -= 1;
	const int32 RowIdx = FCString::Atoi(*Trim.Mid(Split)) - 1;
	if (Col < 0 || Col >= FuelConst::SinaiGridCols || RowIdx < 0 || RowIdx >= FuelConst::SinaiGridRows) return false;
	const float CellM = FuelConst::SinaiGridCellCm * 0.01f;
	const float LXM = FuelConst::SinaiGridMinLxM + (Col + 0.5f) * CellM;
	const float LYM = FuelConst::SinaiGridMaxLyM - (RowIdx + 0.5f) * CellM;
	OutX = FuelConst::SinaiOriginXCm + LXM * 100.f;
	OutY = LYM * 100.f;
	return true;
}

// 返回指定赛段（0..9，自动夹取）的路面半宽（厘米），来源 SinaiGeom().Stages[].HalfWidthCm
float FFuelTerrain::SinaiRoadHalfWidthCm(int32 StageIdx)
{
	const FSinaiGeom& G = SinaiGeom();
	return G.Stages[FMath::Clamp(StageIdx, 0, FuelConst::SinaiStageCount - 1)].HalfWidthCm;
}

// ----------------------------------------------------------------------------
// P66-4 赛段 AABB 剪枝最近赛段查询
// 背景：DistToStageM 对每条赛段逐线段投影，10 条赛段合计上千段；Sandbox 显示网格 121×121 顶点每次滚动都要
//       各算一遍最近赛段 + 路面遮罩（≈ 2×14641×上千段 → 单帧 130~146ms 卡顿，tickMs max 实测值）。
// 做法：按几何指针缓存 10 条赛段的控制折线 AABB；查询时先算点到各 AABB 的下界距离并按升序排赛段，
//       按序算精确距离，一旦下界 > 当前最优即停（其余更远）。结果与全量遍历一致（并列取小下标）。
//       线程安全：首次调用（主线程 InitSand）时建缓存，之后只读。
// ----------------------------------------------------------------------------
namespace
{
	struct FSinaiStageBoxCache
	{
		const FSinaiGeom* Geom = nullptr;
		int32 NumStages = 0;
		float Box[FuelConst::SinaiStageCount][4]; // MinX, MinY, MaxX, MaxY（本地米）
	};

	const FSinaiStageBoxCache& SinaiStageBoxes(const FSinaiGeom& G)
	{
		static FSinaiStageBoxCache Cache;
		if (Cache.Geom != &G || Cache.NumStages != G.NumStages)
		{
			Cache.Geom = &G;
			Cache.NumStages = G.NumStages;
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
			{
				const FSinaiStageGeom& St = G.Stages[K];
				float X0 = 1e30f, Y0 = 1e30f, X1 = -1e30f, Y1 = -1e30f;
				if (St.EndSeg > St.FirstSeg)
				{
					const int32 Last = FMath::Min(St.EndSeg, G.Ctrl.Num() - 1);
					for (int32 S = St.FirstSeg; S <= Last; ++S)
					{
						const FVector2D& P = G.Ctrl[S];
						X0 = FMath::Min(X0, static_cast<float>(P.X)); X1 = FMath::Max(X1, static_cast<float>(P.X));
						Y0 = FMath::Min(Y0, static_cast<float>(P.Y)); Y1 = FMath::Max(Y1, static_cast<float>(P.Y));
					}
				}
				Cache.Box[K][0] = X0; Cache.Box[K][1] = Y0; Cache.Box[K][2] = X1; Cache.Box[K][3] = Y1;
			}
		}
		return Cache;
	}

	FORCEINLINE float SinaiBoxDist2(const float B[4], float LX, float LY)
	{
		const float DX = LX < B[0] ? B[0] - LX : (LX > B[2] ? LX - B[2] : 0.f);
		const float DY = LY < B[1] ? B[1] - LY : (LY > B[3] ? LY - B[3] : 0.f);
		return DX * DX + DY * DY;
	}

	// 返回最近赛段中心线距离（米）；OutStage = 最近赛段下标（并列取小下标，与全量遍历口径一致）
	float SinaiNearestPrunedM(const FSinaiGeom& G, float LX, float LY, int32& OutStage)
	{
		const FSinaiStageBoxCache& B = SinaiStageBoxes(G);
		float LB2[FuelConst::SinaiStageCount];
		int32 Order[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
		{
			LB2[K] = SinaiBoxDist2(B.Box[K], LX, LY);
			Order[K] = K;
		}
		// 按下界升序插入排序（10 个元素）
		for (int32 A = 1; A < FuelConst::SinaiStageCount; ++A)
		{
			const int32 Key = Order[A];
			const float KeyV = LB2[Key];
			int32 J = A - 1;
			while (J >= 0 && LB2[Order[J]] > KeyV) { Order[J + 1] = Order[J]; --J; }
			Order[J + 1] = Key;
		}
		float BestD = 1e9f;
		int32 BestK = 0;
		for (int32 A = 0; A < FuelConst::SinaiStageCount; ++A)
		{
			const int32 K = Order[A];
			const float LB = FMath::Sqrt(LB2[K]);
			// 已按 AABB 下界升序：当前下界已超过最优精确距离 → 后面所有赛段都不可能更近
			if (LB > BestD + 1e-3f) break;
			if (G.Stages[K].EndSeg <= G.Stages[K].FirstSeg) continue;
			const float D = DistToStageM(G, K, LX, LY);
			if (D < BestD - 1e-4f || (D < BestD + 1e-4f && K < BestK)) { BestD = D; BestK = K; }
		}
		OutStage = BestK;
		return BestD;
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiNearest
// 作用：求距 (X,Y) 最近的赛段下标（OutStage）及到其中心线的距离（OutDistCm，厘米）。
// 说明：P66-4 改为 AABB 剪枝的最近优先遍历（SinaiNearestPrunedM），结果与原 10 条赛段全量遍历一致。
// ----------------------------------------------------------------------------
void FFuelTerrain::SinaiNearest(float X, float Y, int32& OutStage, float& OutDistCm)
{
	const FSinaiGeom& G = SinaiGeom();
	const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f, LY = Y * 0.01f;
	OutDistCm = SinaiNearestPrunedM(G, LX, LY, OutStage) * 100.f;
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiNearestAndMask
// 作用：P66-4 一次剪枝遍历同时得到最近赛段/距离（厘米）与赛道路面遮罩（= SinaiTrackMaskAt：距最近赛段中心线
//       < 半宽为 1，半宽..半宽+6m 平滑衰减到 0）。
// ----------------------------------------------------------------------------
void FFuelTerrain::SinaiNearestAndMask(float X, float Y, int32& OutStage, float& OutDistCm, float& OutMask)
{
	const FSinaiGeom& G = SinaiGeom();
	const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f, LY = Y * 0.01f;
	const float Best = SinaiNearestPrunedM(G, LX, LY, OutStage);
	OutDistCm = Best * 100.f;
	const int32 K = FMath::Clamp(OutStage, 0, FuelConst::SinaiStageCount - 1);
	const float HW = G.Stages[K].HalfWidthCm * 0.01f;
	OutMask = 1.f - SS(HW, HW + 6.f, Best);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiSurfaceName
// 作用：返回 (X,Y) 处的本地化地表名称；先求最近赛段与该赛段路面半宽，
//       若在路面内（Dist < HalfWidth）用“路面上”的文案（如 DUNE SAND TRACK），否则用路外地貌文案
//       （如 LOOSE DUNE SAND）；各赛段 0..9 一一对应，default 为 SS10 城市路面。
// ----------------------------------------------------------------------------
FString FFuelTerrain::SinaiSurfaceName(float X, float Y)
{
	int32 K = 0;
	float Dist = 0.f;
	SinaiNearest(X, Y, K, Dist);
	const bool bOn = Dist < SinaiRoadHalfWidthCm(K);
	switch (K)
	{
	case 0: return FFuelLoc::T(bOn ? TEXT("ASPHALT HIGHWAY") : TEXT("COASTAL SAND"));
	case 1: return FFuelLoc::T(bOn ? TEXT("DUNE SAND TRACK") : TEXT("LOOSE DUNE SAND"));
	case 2: return FFuelLoc::T(bOn ? TEXT("CANYON GRAVEL") : TEXT("RED SANDSTONE"));
	case 3: return FFuelLoc::T(bOn ? TEXT("COASTAL GRAVEL") : TEXT("CORAL GRAVEL"));
	case 4: return FFuelLoc::T(bOn ? TEXT("CRACKED MUD") : TEXT("WADI SILT"));
	case 5: return FFuelLoc::T(bOn ? TEXT("SALT PAN") : TEXT("SABKHA CRUST"));
	case 6: return FFuelLoc::T(bOn ? TEXT("MOUNTAIN GRAVEL") : TEXT("ROCKY SLOPE"));
	case 7: return FFuelLoc::T(bOn ? TEXT("MAZE SAND TRACK") : TEXT("DUNE SAND"));
	case 8: return FFuelLoc::T(bOn ? TEXT("CRUSHED GRAVEL") : TEXT("GRAVEL FIELD"));
	default: return FFuelLoc::T(bOn ? TEXT("CITY ASPHALT") : TEXT("PAVED PLAZA"));
	}
}
