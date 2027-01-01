// ============================================================================
// 文件：FuelCopilot.cpp
// 所属模块：领航系统（Co-driver / Pace Notes，P44）
// 文件职责：
//   实现 FuelCopilot.h 中的路书构建与查询算法（纯数据计算，无渲染依赖）：
//   - BuildRoute（P44b 加密版；P93 起解析样条求曲率）：赛事控制点的 Catmull-Rom 样条按 ~0.5m 稠密采样取解析位置与
//     带符号曲率 → 2m 弧长重采样 → ±6m 平滑 → 同号连续段聚成弯道（半径 ≤1200m、转角 ≥7° 即记）→ 计算转角/最小半径/
//     强度/长短/收紧放开修饰 → 弯间 ≥110m 的直道间隔按 ≤400m 等分补成“直道”分段项 → 写入 Notes；环道从曲率最小点
//     旋转起点；全程约 170+ 条路书、间隔 ≤410m；西奈 SS1 实测 236 条弯（旧折线差分版 215 条、其中 31 条强度判错、
//     21 条漏检；46414m 发卡弯 R 14.5m 曾被报成 78m/4 级）；
//   - GetRoute：按赛事缓存 FFuelPaceRoute（首次调用时构建，打印 [P44QA] PaceRoute 统计日志）；
//   - Update：用玩家位置更新 FFuelCopilotState（局部窗口最近点 + 丢线全局兜底 + 线段投影）；
//   - Query（P93 改写开放路线时序）：主卡片始终预告下一个要做的弯（400m 内倒计时到入口；长直道由直道项按到下一弯的
//     剩余里程连续倒计时；入弯后 NOW 保持 15m 再切下一弯），不再等上一弯出弯/直道分段结束才切。
// 说明：完整算法口径见 FuelCopilot.h 文件头注释。
// ============================================================================

#include "FuelCopilot.h"

// ── 路书缓存：每个赛事一条 FFuelPaceRoute，GBuilt 标记是否已构建 ──
namespace
{
	TArray<FFuelPaceRoute> GRoutes;
	TArray<uint8> GBuilt;

	// ========================================================================
	// P45 路书全要素：路面类型表 / 地形特征位表 / 路面分类 / 纵断面特征检测
	// ========================================================================

	// 路面类型 → 本地化 key（下标 = EFuelPaceSurface；预留项 Ice/Water/Grass 的词条也已加入 FuelLocTable.h）
	const TCHAR* const GSurfaceLocKeys[(int32)EFuelPaceSurface::Count] =
	{
		TEXT("SURF UNKNOWN"), TEXT("SURF TARMAC"), TEXT("SURF GRAVEL"), TEXT("SURF SAND"), TEXT("SURF MUD"),
		TEXT("SURF SALT"), TEXT("SURF RUBBLE"), TEXT("SURF ROCK"), TEXT("SURF SNOW"), TEXT("SURF ICE"),
		TEXT("SURF WATER"), TEXT("SURF GRASS")
	};

	// 地形/环境特征位定义表（按 HUD 显示优先级排序）：已实现检测的在前，预留项在后（含松软 Loose）
	struct FFlagLocDef { uint32 Bit; const TCHAR* Key; };
	const FFlagLocDef GFlagLocDefs[] =
	{
		{ EFuelPaceFlag::Jump,      TEXT("FLAG JUMP") },
		{ EFuelPaceFlag::Crest,     TEXT("FLAG CREST") },
		{ EFuelPaceFlag::Dip,       TEXT("FLAG DIP") },
		{ EFuelPaceFlag::Bumps,     TEXT("FLAG BUMPS") },
		{ EFuelPaceFlag::SteepUp,   TEXT("FLAG STEEP UP") },
		{ EFuelPaceFlag::SteepDown, TEXT("FLAG STEEP DOWN") },
		{ EFuelPaceFlag::Loose,     TEXT("FLAG LOOSE") },
		{ EFuelPaceFlag::Narrows,   TEXT("FLAG NARROWS") },
		{ EFuelPaceFlag::DontCut,   TEXT("FLAG DONT CUT") },
		{ EFuelPaceFlag::Caution,   TEXT("FLAG CAUTION") },
		{ EFuelPaceFlag::Brake,     TEXT("FLAG BRAKE") },
		{ EFuelPaceFlag::Bridge,    TEXT("FLAG BRIDGE") },
		{ EFuelPaceFlag::Water,     TEXT("FLAG WATER") },
		{ EFuelPaceFlag::Tunnel,    TEXT("FLAG TUNNEL") },
	};

	// ----------------------------------------------------------------------------
	// 函数：ClassifySurfaceAt
	// 作用：P45 路面分类——给定赛事与世界坐标（厘米），返回 EFuelPaceSurface 路面类型（bOutLoose 输出是否松软）。
	//   1) 西奈类赛事（0/3/4/5）：FFuelTerrain::SinaiNearest 求最近赛段 K 与到中心线距离，与车辆 HUD 的
	//      SinaiSurfaceName 同口径——在路面半宽内用“路面上”的材质，否则用路外地形材质，映射到本系统的路面枚举：
	//        K=0 柏油高速→Tarmac / 海岸沙→Sand；1 沙丘沙道→Sand(松软) / 沙丘沙→Sand(松软)；
	//        2 峡谷砾石→Gravel / 红砂岩→Rock；3 海岸砾石→Gravel / 珊瑚砾石→Gravel；
	//        4 龟裂泥地→Mud(松软) / 干谷泥→Mud(松软)；5 盐盆→Salt / 盐壳→Salt；
	//        6 山地砾石→Gravel / 岩石坡→Rock；7 迷宫沙道→Sand(松软) / 沙丘沙→Sand(松软)；
	//        8 碎石砾→Gravel(松软) / 砾石场→Rubble(松软)；9 城市柏油→Tarmac / 铺装广场→Tarmac
	//   2) 主世界（极地白障 / 风暴追击等）：与车辆物理 SurfaceName 同口径——
	//      积雪量 >0.35 → Snow；赛道遮罩 >0.55 → Mud（压实土路 PACKED DIRT，非松软）；峡谷/玄武岩 → Rock；其余 → Sand(松软)
	//   3) 预留：Ice 冰面 / Water 涉水 / Grass 草地——当前地图没有纯冰段、过水路面、草甸赛段，也没有对应数据源
	//      （温度/冰厚、水面深度、草被遮罩）。未来接入点：在这里加分支即可，例如
	//        if (WaterDepthAt(PX, PY) > 0.15f) return EFuelPaceSurface::Water;   // 涉水
	//        if (IceFactorAt(PX, PY) > 0.5f)  return EFuelPaceSurface::Ice;     // 冰面
	//      枚举、本地化词条（SURF ICE / SURF WATER / SURF GRASS）、路面条渲染均已就绪，无需改 HUD。
	// ----------------------------------------------------------------------------
	uint8 ClassifySurfaceAt(int32 EventIdx, float PX, float PY, bool& bOutLoose)
	{
		bOutLoose = false;
		if (FFuelTracks::IsSinaiEvent(EventIdx))
		{
			int32 K = 0;
			float Dist = 0.f;
			FFuelTerrain::SinaiNearest(PX, PY, K, Dist);
			const bool bOn = Dist < FFuelTerrain::SinaiRoadHalfWidthCm(K);
			switch (K)
			{
			case 0: return (uint8)(bOn ? EFuelPaceSurface::Tarmac : EFuelPaceSurface::Sand);
			case 1: bOutLoose = true; return (uint8)EFuelPaceSurface::Sand;
			case 2: return (uint8)(bOn ? EFuelPaceSurface::Gravel : EFuelPaceSurface::Rock);
			case 3: return (uint8)EFuelPaceSurface::Gravel;
			case 4: bOutLoose = true; return (uint8)EFuelPaceSurface::Mud;
			case 5: return (uint8)EFuelPaceSurface::Salt;
			case 6: return (uint8)(bOn ? EFuelPaceSurface::Gravel : EFuelPaceSurface::Rock);
			case 7: bOutLoose = true; return (uint8)EFuelPaceSurface::Sand;
			case 8: bOutLoose = true; return (uint8)(bOn ? EFuelPaceSurface::Gravel : EFuelPaceSurface::Rubble);
			default: return (uint8)EFuelPaceSurface::Tarmac;
			}
		}
		// 主世界：与 FFuelVehiclePhysics 的 SurfaceName 判定保持一致（雪 → 雪地；赛道 → 压实土路；岩石 → 岩石；其余松散沙）
		const float Snow = FFuelTerrain::SnowAmountAt(PX, PY);
		if (Snow > 0.35f) return (uint8)EFuelPaceSurface::Snow;
		const EFuelBiome Biome = FFuelTerrain::BiomeAt(PX, PY);
		if (FFuelTerrain::TrackMaskAt(PX, PY) > 0.55f) return (uint8)EFuelPaceSurface::Mud;
		if (Biome == EFuelBiome::Canyon || Biome == EFuelBiome::Basalt) return (uint8)EFuelPaceSurface::Rock;
		bOutLoose = true;
		return (uint8)EFuelPaceSurface::Sand;
	}

	// 纵断面特征检测的统计结果（用于 [P45QA] 日志，便于离线标定阈值）
	struct FFlagStats
	{
		int32 Crest = 0, Jump = 0, Dip = 0, Bumps = 0, SteepUp = 0, SteepDown = 0;
		float BestJumpSlope = 0.f;   // 所有坡顶中 ±4m 弦长曲率的最大值（标定 JumpVRef 用）
		float BestKappa8 = 0.f;      // 所有坡顶中 ±8m 弦长曲率的最大值（粗尺度参考，标定用）
	};

	// ----------------------------------------------------------------------------
	// 函数：ComputeTerrainProfile
	// 作用：P45 地形特征检测——沿 2m 重采样路线取实际地表高度（西奈用 SinaiMeshHeightCm 渲染网格高度、
	//   主世界用 HeightCm），得到纵断面高程 Z[]（米），再按阈值置位每点特征标志 OutFlags[]：
	//   - 平滑高程 Zs：Z 在 ±4 点（±8m）窗口均值；
	//   - 纵坡 SL：Zs 用 ±5 点（±10m）中心差商（无量纲 rise/run），再 ±2 点平滑；
	//   - 坡顶 Crest：Zs 在 ±5 点（±10m）内为局部最大，且左右各 12..24m 内最低点比峰顶低 ≥1.2m；
	//     跳坡 Jump：坡顶中满足腾空判据 v²·κ ≥ g（参考车速 40m/s 时坡顶 ±4m 弦长曲率 κ ≥ 0.0061 1/m）→ 高速会腾空（同时记 Jump 与 Crest）；
	//   - 凹谷 Dip：Zs 在 ±5 点内为局部最小，且左右各 12..24m 内最高点比谷底高 ≥1.2m；
	//   - 陡上坡 SteepUp / 陡下坡 SteepDown：SL ≥ +0.10 / ≤ -0.10（约 5.7°）连续 ≥10 点（20m）；
	//   - 颠簸 Bumps：去趋势残差 Z-Zs 在 ±8 点（±16m）内的 RMS ≥ 0.08m 连续 ≥8 点（16m）；
	//   - 预留（没有数据源，仅留接入点）：Narrows 变窄（需 RoadWidthAt）、DontCut 勿切弯（需弯心障碍/落差）、
	//     Caution 注意（综合）、Brake 刹车（需制动距离模型）、Bridge 桥/Water 涉水/Tunnel 隧道（需场景几何/水面信息）。
	//     未来在下方“预留”注释处按里程段 OutFlags[k] |= EFuelPaceFlag::Xxx 即可，特征表与 HUD 渲染已就绪。
	// 说明：全程 O(N)；环道下标取模，开放路线端点夹取。
	// ----------------------------------------------------------------------------
	void ComputeTerrainProfile(int32 EventIdx, const FFuelPaceRoute& R, TArray<float>& OutZ, TArray<uint32>& OutFlags, FFlagStats& OutStats)
	{
		const int32 M = R.PtsM.Num();
		const float Step = R.StepM;
		const bool bLoop = R.bLoop;
		const bool bSinai = FFuelTracks::IsSinaiEvent(EventIdx);
		auto Ix = [&](int32 i) -> int32 { return bLoop ? (((i % M) + M) % M) : FMath::Clamp(i, 0, M - 1); };
		auto InRange = [&](int32 i) -> bool { return bLoop || (i >= 0 && i < M); };

		// 1) 纵断面高程（米）
		OutZ.SetNumUninitialized(M);
		for (int32 i = 0; i < M; ++i)
		{
			const float PX = R.PtsM[i].X * 100.f, PY = R.PtsM[i].Y * 100.f;
			OutZ[i] = 0.01f * (bSinai ? FFuelTerrain::SinaiMeshHeightCm(PX, PY) : FFuelTerrain::HeightCm(PX, PY));
		}

		// 2) 平滑高程 Zs（±4 点 = ±8m）
		TArray<float> Zs;
		Zs.SetNumUninitialized(M);
		for (int32 i = 0; i < M; ++i)
		{
			float Sum = 0.f;
			int32 Cnt = 0;
			for (int32 j = -4; j <= 4; ++j)
			{
				if (!InRange(i + j)) continue;
				Sum += OutZ[Ix(i + j)];
				++Cnt;
			}
			Zs[i] = Sum / (float)FMath::Max(1, Cnt);
		}

		// 3) 纵坡 SL（±5 点 = ±10m 中心差商，再 ±2 点平滑）
		TArray<float> SL;
		SL.SetNumUninitialized(M);
		{
			TArray<float> Raw;
			Raw.SetNumUninitialized(M);
			for (int32 i = 0; i < M; ++i) Raw[i] = (Zs[Ix(i + 5)] - Zs[Ix(i - 5)]) / (10.f * Step);
			for (int32 i = 0; i < M; ++i)
			{
				float Sum = 0.f;
				int32 Cnt = 0;
				for (int32 j = -2; j <= 2; ++j)
				{
					if (!InRange(i + j)) continue;
					Sum += Raw[Ix(i + j)];
					++Cnt;
				}
				SL[i] = Sum / (float)FMath::Max(1, Cnt);
			}
		}

		OutFlags.Init(0, M);
		OutStats = FFlagStats();

		// 4) 坡顶 / 跳坡 / 凹谷：平滑高程局部极值 + 两侧起伏量（prominence）
		const int32 Win = 5;        // ±5 点 = ±10m 内为极值点
		const int32 PromSpan = 12;  // 两侧 12..24m 范围
		const float PromM = 1.2f;   // 最小起伏量（米）
		// 跳坡的物理判据（抛物线腾空）：车以参考车速 V 过坡顶、坡顶曲率 κ 时，所需向心加速度 v²·κ 超过重力 g
		// 就会四轮离地。参考车速取 40 m/s（144 km/h，拉力赛常见过坡车速）→ 临界曲率 κc = g / V² ≈ 0.0061 (1/m)。
		const float JumpVRef = 40.f;
		const float JumpCurv = 9.81f / (JumpVRef * JumpVRef);   // ≈ 0.0061 (1/m)
		for (int32 i = 0; i < M; ++i)
		{
			const float V = Zs[i];
			bool bMax = true, bMin = true;
			for (int32 j = -Win; j <= Win && (bMax || bMin); ++j)
			{
				if (j == 0 || !InRange(i + j)) continue;
				const float Vv = Zs[Ix(i + j)];
				if (Vv > V) bMax = false;
				if (Vv < V) bMin = false;
			}
			if (bMax)
			{
				float LMin = V, RMin = V;
				for (int32 j = PromSpan; j <= PromSpan * 2; ++j)
				{
					if (InRange(i - j)) LMin = FMath::Min(LMin, Zs[Ix(i - j)]);
					if (InRange(i + j)) RMin = FMath::Min(RMin, Zs[Ix(i + j)]);
				}
				if (V - LMin >= PromM && V - RMin >= PromM)
				{
					// 坡顶曲率 κ：用原始纵断面 OutZ 做二阶中心差分 κ = (Z[i-h] - 2Z[i] + Z[i+h]) / (h·Step)²；
					// 判定用 ±2 点（±4m 弦长，对坡顶尖锐度敏感），另记 ±4 点（±8m）粗尺度值供标定。
					const float Kappa = (OutZ[Ix(i - 2)] - 2.f * OutZ[i] + OutZ[Ix(i + 2)]) / FMath::Square(2.f * Step);
					const float Kappa8 = (OutZ[Ix(i - 4)] - 2.f * OutZ[i] + OutZ[Ix(i + 4)]) / FMath::Square(4.f * Step);
					OutStats.BestJumpSlope = FMath::Max(OutStats.BestJumpSlope, Kappa);
					OutStats.BestKappa8 = FMath::Max(OutStats.BestKappa8, Kappa8);
					const bool bJump = (Kappa >= JumpCurv);
					OutFlags[i] |= EFuelPaceFlag::Crest;
					if (bJump) { OutFlags[i] |= EFuelPaceFlag::Jump; ++OutStats.Jump; }
					else ++OutStats.Crest;
				}
			}
			if (bMin)
			{
				float LMax = V, RMax = V;
				for (int32 j = PromSpan; j <= PromSpan * 2; ++j)
				{
					if (InRange(i - j)) LMax = FMath::Max(LMax, Zs[Ix(i - j)]);
					if (InRange(i + j)) RMax = FMath::Max(RMax, Zs[Ix(i + j)]);
				}
				if (LMax - V >= PromM && RMax - V >= PromM)
				{
					OutFlags[i] |= EFuelPaceFlag::Dip;
					++OutStats.Dip;
				}
			}
		}

		// 5) 陡上坡 / 陡下坡：SL 超阈值连续 ≥10 点（20m）为一段
		{
			const float SteepSlope = 0.10f;
			const int32 MinRun = 10;
			int32 i = 0;
			while (i < M)
			{
				const bool bUp = SL[i] >= SteepSlope;
				const bool bDn = SL[i] <= -SteepSlope;
				if (!bUp && !bDn) { ++i; continue; }
				int32 e = i;
				while (e + 1 < M && (bUp ? (SL[e + 1] >= SteepSlope) : (SL[e + 1] <= -SteepSlope))) ++e;
				if (e - i + 1 >= MinRun)
				{
					const uint32 Bit = bUp ? (uint32)EFuelPaceFlag::SteepUp : (uint32)EFuelPaceFlag::SteepDown;
					for (int32 k = i; k <= e; ++k) OutFlags[k] |= Bit;
					if (bUp) ++OutStats.SteepUp; else ++OutStats.SteepDown;
				}
				i = e + 1;
			}
		}

		// 6) 颠簸 Bumps：去趋势残差 Z-Zs 的 ±8 点 RMS ≥ 0.08m 连续 ≥8 点（16m）
		{
			const float BumpRmsM = 0.08f;
			const int32 MinRun = 8;
			TArray<float> Rms;
			Rms.SetNumUninitialized(M);
			for (int32 i = 0; i < M; ++i)
			{
				float Sum2 = 0.f;
				int32 Cnt = 0;
				for (int32 j = -8; j <= 8; ++j)
				{
					if (!InRange(i + j)) continue;
					const int32 k = Ix(i + j);
					const float D = OutZ[k] - Zs[k];
					Sum2 += D * D;
					++Cnt;
				}
				Rms[i] = FMath::Sqrt(Sum2 / (float)FMath::Max(1, Cnt));
			}
			int32 i = 0;
			while (i < M)
			{
				if (Rms[i] < BumpRmsM) { ++i; continue; }
				int32 e = i;
				while (e + 1 < M && Rms[e + 1] >= BumpRmsM) ++e;
				if (e - i + 1 >= MinRun)
				{
					for (int32 k = i; k <= e; ++k) OutFlags[k] |= (uint32)EFuelPaceFlag::Bumps;
					++OutStats.Bumps;
				}
				i = e + 1;
			}
		}

		// 7) 预留特征位接入点（当前地图没有对应数据源，所以此处不置位）：
		//    - Narrows 变窄：需要路面宽度数据（如 FFuelTerrain::SinaiRoadHalfWidthCm 与基准宽度比较，明显收窄的一段）；
		//    - DontCut 勿切弯：需要弯心内侧障碍/落差数据（岩石、沟壑、深沙）；
		//    - Caution 注意 / Brake 刹车：需要综合风险模型/制动距离模型；
		//    - Bridge 桥 / Water 涉水 / Tunnel 隧道：需要场景几何或水面深度数据。
		//    接入后只需按里程段 OutFlags[k] |= EFuelPaceFlag::Xxx；GFlagLocDefs 与 HUD 会直接显示对应词条。
	}

	// ----------------------------------------------------------------------------
	// P93 路线解析样条工具 —— 均匀 Catmull-Rom（与 FFuelTracks::EnsureInit / Tools/sinai_events.py 同一条曲线）：
	//   P(t) = 0.5·(2B + (−A+C)t + (2A−5B+4C−D)t² + (−A+3B−3C+D)t³)，t∈[0,1]
	//   P'(t) = 0.5·((−A+C) + 2(2A−5B+4C−D)t + 3(−A+3B−3C+D)t²)
	//   P''(t) = (2A−5B+4C−D) + 3(−A+3B−3C+D)t
	//   带符号曲率 κ(t) = (P' × P'') / |P'|³（rad/m，正 = 向右转，与 atan2 航向差分同号）
	// ----------------------------------------------------------------------------
	FORCEINLINE FVector2D EvalCR(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, float T)
	{
		const float T2 = T * T, T3 = T2 * T;
		return 0.5f * ((2.f * B) + (-A + C) * T + (2.f * A - 5.f * B + 4.f * C - D) * T2 + (-A + 3.f * B - 3.f * C + D) * T3);
	}
	FORCEINLINE float EvalCRKappa(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, float T)
	{
		const FVector2D V(-A + C);
		const FVector2D Ac(2.f * A - 5.f * B + 4.f * C - D);
		const FVector2D Bc(-A + 3.f * B - 3.f * C + D);
		const FVector2D DP = 0.5f * (V + Ac * (2.f * T) + Bc * (3.f * T * T));
		const FVector2D DDP = Ac + Bc * (3.f * T);
		const float Sp2 = DP.SizeSquared();
		return (Sp2 > 1e-8f) ? ((DP.X * DDP.Y - DP.Y * DDP.X) / (Sp2 * FMath::Sqrt(Sp2))) : 0.f;
	}

	// ----------------------------------------------------------------------------
	// 函数：BuildSplineRoute（P93 重写）
	// 作用：用赛事控制点的 Catmull-Rom 样条「解析」生成路书路线（PtsM/DistM/LengthM）与 2m 网格曲率 Ks。
	//   旧做法把 FFuelTracks 的 16 段/控制点折线（样点间距 2~28m、中位 11m）按 2m 线性加密，再用 ±2 点
	//   (8m 弦) 航向差分求曲率：真实弯道被压成折线顶点上的尖角，曲率峰值被 ±6m 平滑抹平或错位 ——
	//   西奈 SS1 实测 215 条弯里 31 条强度判错（46414m 处真实 R≈14.5m 的发卡弯被报成 R≈78m 的 4 级弯）、
	//   21 条 7~9° 的小弯整条漏检（面板在这些弯里仍显示“直道”）。
	//   新做法：每个控制段按 ~0.5m 稠密采样取解析位置与解析曲率 → 按弧长累积 → 2m 弧长重采样得到
	//   PtsM/DistM 与 2m 网格原始曲率 GridK → ±3 点（±6m）均值平滑得 Ks（保留“一个控制点附近的小抖动”滤除）。
	//   环道：先取 |GridK| 最小点旋转起点，保证没有弯道跨过 0/总长 边界，再平滑。
	// ----------------------------------------------------------------------------
	void BuildSplineRoute(int32 EventIdx, bool bLoop, FFuelPaceRoute& R, TArray<float>& OutKs)
	{
		OutKs.Reset();
		const TArray<FVector2D>& C = FFuelEvents::Get(EventIdx).ControlMeters;
		const int32 N = C.Num();
		if (N < 3) return;
		// 控制点取法：环道环绕，开放路线两端夹取（与 FFuelTracks::EnsureInit 完全一致）
		auto At = [&](int32 i) -> const FVector2D&
		{
			return bLoop ? C[((i % N) + N) % N] : C[FMath::Clamp(i, 0, N - 1)];
		};

		// 1) 稠密采样：弧长 FS + 解析曲率 FK + 位置 FP
		TArray<float> FS, FK;
		TArray<FVector2D> FP;
		const int32 NumSpan = bLoop ? N : N - 1;
		const int32 ReserveN = NumSpan * 64 + 1;
		FS.Reserve(ReserveN); FK.Reserve(ReserveN); FP.Reserve(ReserveN);
		for (int32 I = 0; I < NumSpan; ++I)
		{
			const FVector2D& P0 = At(I - 1);
			const FVector2D& P1 = At(I);
			const FVector2D& P2 = At(I + 1);
			const FVector2D& P3 = At(I + 2);
			// 粗估段长（16 弦）决定细分数，保证细采样间距约 0.5m
			float Chord = 0.f;
			FVector2D Prev = P1;
			for (int32 k = 1; k <= 16; ++k)
			{
				const FVector2D Q = EvalCR(P0, P1, P2, P3, (float)k / 16.f);
				Chord += FVector2D::Distance(Prev, Q);
				Prev = Q;
			}
			const int32 Sub = FMath::Clamp(FMath::CeilToInt(Chord / 0.5f), 16, 1024);
			for (int32 k = (I == 0) ? 0 : 1; k <= Sub; ++k)
			{
				const float T = (float)k / (float)Sub;
				const FVector2D Q = EvalCR(P0, P1, P2, P3, T);
				const float K = EvalCRKappa(P0, P1, P2, P3, T);
				if (FP.Num() == 0) { FS.Add(0.f); FP.Add(Q); FK.Add(K); }
				else { FS.Add(FS.Last() + FVector2D::Distance(FP.Last(), Q)); FP.Add(Q); FK.Add(K); }
			}
		}
		const float Total = (FS.Num() > 0) ? FS.Last() : 0.f;
		if (FP.Num() < 8 || Total < 60.f) return;
		R.LengthM = Total;

		// 2) 弧长 2m 网格重采样（位置与曲率都从稠密样条插值；二分查找定位）
		const float Step = 2.f;
		R.StepM = Step;
		auto FineAt = [&](float D, FVector2D& OutP, float& OutK)
		{
			int32 Lo = 0, Hi = FS.Num() - 1;
			while (Hi - Lo > 1)
			{
				const int32 Mid = (Lo + Hi) >> 1;
				if (FS[Mid] <= D) Lo = Mid; else Hi = Mid;
			}
			const float SegL = FMath::Max(FS[Hi] - FS[Lo], 1e-4f);
			const float A = FMath::Clamp((D - FS[Lo]) / SegL, 0.f, 1.f);
			OutP = FMath::Lerp(FP[Lo], FP[Hi], A);
			OutK = FMath::Lerp(FK[Lo], FK[Hi], A);
		};
		TArray<float> GridK;
		R.PtsM.Reset(); R.DistM.Reset(); GridK.Reset();
		for (float D = 0.f; ; D += Step)
		{
			const float Dd = FMath::Min(D, Total);
			FVector2D Q = FVector2D::ZeroVector;
			float K = 0.f;
			FineAt(Dd, Q, K);
			R.PtsM.Add(Q); R.DistM.Add(Dd); GridK.Add(K);
			if (bLoop ? (D + Step >= Total - 0.5f) : (Dd >= Total - 1e-3f)) break;
		}
		const int32 M = R.PtsM.Num();
		if (M < 8) { R.PtsM.Reset(); R.DistM.Reset(); return; }

		// 3) 环道：从 |κ| 最小点旋转起点（重排点 / 里程 / 曲率）
		if (bLoop)
		{
			int32 Off = 0;
			float BestAbs = 1e9f;
			for (int32 i = 0; i < M; ++i)
			{
				const float A = FMath::Abs(GridK[i]);
				if (A < BestAbs) { BestAbs = A; Off = i; }
			}
			if (Off > 0)
			{
				const float D0 = R.DistM[Off];
				TArray<FVector2D> NP;
				TArray<float> ND, NK;
				NP.SetNumUninitialized(M);
				ND.SetNumUninitialized(M);
				NK.SetNumUninitialized(M);
				for (int32 k = 0; k < M; ++k)
				{
					const int32 s = (Off + k) % M;
					NP[k] = R.PtsM[s];
					float Dd = R.DistM[s] - D0;
					if (Dd < -1e-3f) Dd += R.LengthM;
					ND[k] = FMath::Max(0.f, Dd);
					NK[k] = GridK[s];
				}
				R.PtsM = MoveTemp(NP);
				R.DistM = MoveTemp(ND);
				GridK = MoveTemp(NK);
			}
		}

		// 4) ±3 点（±6m）均值平滑（环道下标取模，开放路线夹取端点）
		OutKs.SetNumUninitialized(M);
		for (int32 i = 0; i < M; ++i)
		{
			float Sum = 0.f;
			int32 Cnt = 0;
			for (int32 j = -3; j <= 3; ++j)
			{
				if (!bLoop && (i + j < 0 || i + j >= M)) continue;
				const int32 k = bLoop ? (((i + j) % M) + M) % M : (i + j);
				Sum += GridK[k];
				++Cnt;
			}
			OutKs[i] = (Cnt > 0) ? (Sum / (float)Cnt) : 0.f;
		}
	}

	// ----------------------------------------------------------------------------
	// 函数：BuildRoute
	// 作用：构建指定赛事的路书（FFuelPaceRoute）：解析样条生成 2m 路线与曲率 → 弯道聚类 → 弯道参数。
	//   规模：西奈 SS1（~59km）约 2.9 万点，单次构建 O(N) 约几 ms；结果缓存在 GRoutes 中。
	// ----------------------------------------------------------------------------
	void BuildRoute(int32 EventIdx, FFuelPaceRoute& R)
	{
		R = FFuelPaceRoute();
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const bool bLoop = !Def.bOpen;
		R.bLoop = bLoop;

		// 1) P93：从赛事控制点按 Catmull-Rom 样条解析生成 2m 等距路线与带符号曲率（不再对 16 段折线做线性加密差分）
		const float Step = 2.f;
		TArray<float> Ks;
		BuildSplineRoute(EventIdx, bLoop, R, Ks);
		if (R.PtsM.Num() < 8 || Ks.Num() != R.PtsM.Num()) return;

		// 2) 弯道检测（P44b 加密版）：同号且 |κ| ≥ 1/1200（半径 ≤1200m 的缓弯也计入）的连续段，
		//    中间允许 ≤4 点（8m）弱弯/近直间隔；反向强弯立即截断；累计转角 ≥7° 即记为有效路书。
		const float KThresh = 1.f / 1200.f;
		const float MinDeg = 7.f;
		const int32 M = R.PtsM.Num();
		int32 SevCnt[7] = { 0, 0, 0, 0, 0, 0, 0 };
		TArray<FFuelPaceNote> Corners;
		int32 i = 0;
		while (i < M)
		{
			if (FMath::Abs(Ks[i]) < KThresh) { ++i; continue; }
			const float Sign = (Ks[i] > 0.f) ? 1.f : -1.f;
			const int32 s = i;
			int32 e = i, last = i, gap = 0;
			int32 PeakIdx = i;
			float PeakAbs = FMath::Abs(Ks[i]);
			while (e + 1 < M && gap <= 4)
			{
				const float K = Ks[e + 1];
				if (K * Sign >= KThresh)
				{
					// 同向强弯：并入并把间隔清零
					++e; last = e; gap = 0;
					if (FMath::Abs(K) > PeakAbs) { PeakAbs = FMath::Abs(K); PeakIdx = e; }
				}
				else if (K * Sign < -KThresh)
				{
					// 反向强弯：本弯到此为止（下一个弯从 e+1 开始另算）
					break;
				}
				else
				{
					// 同向弱弯或近乎直线：先纳入，若后续 4 点内回到同向强弯则合并，否则尾部会被裁掉
					++e; ++gap;
				}
			}
			e = last;
			float Theta = 0.f;
			for (int32 j = s; j <= e; ++j) Theta += Ks[j] * Step;
			const float Deg = FMath::RadiansToDegrees(Theta);
			if (FMath::Abs(Deg) >= MinDeg && e > s)
			{
				FFuelPaceNote Nt;
				Nt.StartM = R.DistM[s];
				Nt.EndM = R.DistM[e];
				Nt.ApexM = R.DistM[PeakIdx];
				Nt.MidM = 0.5f * (Nt.StartM + Nt.EndM);
				Nt.AngleDeg = Deg;
				Nt.RadiusM = 1.f / FMath::Max(PeakAbs, 1e-4f);
				Nt.LengthM = FMath::Max(0.f, Nt.EndM - Nt.StartM);
				// 强度按最小转弯半径分级（与过弯极限速度 v=sqrt(a·R) 对应）：缓弯也给出 1/2 级提示
				const float Rm = Nt.RadiusM;
				Nt.Severity = (Rm >= 420.f) ? 1 : (Rm >= 220.f) ? 2 : (Rm >= 110.f) ? 3 : (Rm >= 55.f) ? 4 : (Rm >= 26.f) ? 5 : 6;
				if (FMath::Abs(Deg) >= 150.f) Nt.Severity = FMath::Max(Nt.Severity, 5);
				if (FMath::Abs(Deg) >= 200.f) Nt.Severity = 6;
				Nt.bShort = Nt.LengthM < 26.f;
				Nt.bLong = Nt.LengthM > 95.f;
				// 收紧/放开：比较弯前后半段的转角大小
				const int32 Half = (s + e) / 2;
				float T1 = 0.f, T2 = 0.f;
				for (int32 j = s; j <= Half; ++j) T1 += Ks[j] * Step;
				for (int32 j = Half + 1; j <= e; ++j) T2 += Ks[j] * Step;
				const float A1 = FMath::Abs(FMath::RadiansToDegrees(T1));
				const float A2 = FMath::Abs(FMath::RadiansToDegrees(T2));
				if (A2 > A1 * 1.25f + 6.f) Nt.Modifier = 1;      // 收紧
				else if (A1 > A2 * 1.25f + 6.f) Nt.Modifier = 2; // 放开
				SevCnt[FMath::Clamp(Nt.Severity, 1, 6)]++;
				Corners.Add(Nt);
			}
			i = e + 1;
		}

		// 6) 直道补全（P44b）：弯道之间（及起点→首弯、末弯→终点）的纯直道间隔 ≥110m 时，
		//    按每段 ≤400m 等分为若干“直道”路书项（如 3.3km 长直道 → 9 段“直道 ~370m”连续播报）；
		//    环道跨 0/总长 的首尾相接间隔跳过不补（B <= A）。
		const float StraightMinM = 110.f;
		const float StraightChunkM = 400.f;
		auto AppendGap = [&](float A, float B)
		{
			if (bLoop && B <= A + 1.f) return;
			const float Gap = B - A;
			if (Gap < StraightMinM) return;
			const int32 NumChunks = FMath::Max(1, FMath::CeilToInt(Gap / StraightChunkM));
			const float Len = Gap / (float)NumChunks;
			for (int32 k = 0; k < NumChunks; ++k)
			{
				FFuelPaceNote Sn;
				Sn.bStraight = true;
				Sn.Severity = 0;
				Sn.StartM = A + Len * (float)k;
				Sn.EndM = (k == NumChunks - 1) ? B : (A + Len * (float)(k + 1));
				Sn.ApexM = Sn.EndM;
				Sn.MidM = 0.5f * (Sn.StartM + Sn.EndM);
				Sn.LengthM = Sn.EndM - Sn.StartM;
				R.Notes.Add(Sn);
			}
		};
		{
			float CurM = 0.f;
			for (const FFuelPaceNote& Cn : Corners)
			{
				AppendGap(CurM, Cn.StartM);
				R.Notes.Add(Cn);
				CurM = Cn.EndM;
			}
			if (!bLoop) AppendGap(CurM, R.LengthM);
		}

		// 7) P45 路面：逐点分类 → 压缩成连续路面段 SurfaceRuns（<24m 碎段并入邻段）
		TArray<uint8> PtSurf;
		PtSurf.SetNumUninitialized(M);
		TArray<uint8> PtLoose;
		PtLoose.SetNumZeroed(M);
		for (int32 k = 0; k < M; ++k)
		{
			const float PX = R.PtsM[k].X * 100.f, PY = R.PtsM[k].Y * 100.f;
			bool bL = false;
			PtSurf[k] = ClassifySurfaceAt(EventIdx, PX, PY, bL);
			PtLoose[k] = bL ? 1 : 0;
		}
		{
			struct FRun { int32 K0, K1; uint8 S; };
			TArray<FRun> Runs;
			for (int32 k = 0; k < M; ++k)
			{
				if (Runs.Num() > 0 && Runs.Last().S == PtSurf[k]) Runs.Last().K1 = k;
				else Runs.Add({ k, k, PtSurf[k] });
			}
			// 吃掉 <24m 的碎段（并入前一段；位于开头则并入后一段），反复直到没有碎段或只剩一段
			auto RunMeters = [&](const FRun& Q) { return (R.DistM[Q.K1] - R.DistM[Q.K0]) + Step; };
			bool bChanged = true;
			while (bChanged && Runs.Num() > 1)
			{
				bChanged = false;
				for (int32 r = 0; r < Runs.Num(); ++r)
				{
					if (RunMeters(Runs[r]) >= 24.f) continue;
					if (r > 0) { Runs[r - 1].K1 = Runs[r].K1; Runs.RemoveAt(r); }
					else { Runs[r + 1].K0 = Runs[r].K0; Runs.RemoveAt(r); }
					bChanged = true;
					break;
				}
			}
			// 并入后可能出现相邻同类型，再压一遍
			for (int32 r = 1; r < Runs.Num(); )
			{
				if (Runs[r].S == Runs[r - 1].S) { Runs[r - 1].K1 = Runs[r].K1; Runs.RemoveAt(r); }
				else ++r;
			}
			R.SurfaceRuns.Reserve(Runs.Num());
			for (int32 r = 0; r < Runs.Num(); ++r)
			{
				FFuelPaceSurfaceRun Sr;
				Sr.StartM = R.DistM[Runs[r].K0];
				Sr.EndM = (r + 1 < Runs.Num()) ? R.DistM[Runs[r + 1].K0] : R.LengthM;
				Sr.Surface = Runs[r].S;
				int32 LooseN = 0;
				for (int32 k = Runs[r].K0; k <= Runs[r].K1; ++k) LooseN += (int32)PtLoose[k];
				Sr.bLoose = (LooseN * 2 >= (Runs[r].K1 - Runs[r].K0 + 1));
				R.SurfaceRuns.Add(Sr);
			}
		}

		// 8) P45 地形特征：纵断面高程 → 特征位数组 → 挂到每个路书项（本项区间 + 弯入口前 24m）
		TArray<float> ProfZ;
		TArray<uint32> FlagAt;
		FFlagStats FStats;
		ComputeTerrainProfile(EventIdx, R, ProfZ, FlagAt, FStats);
		for (FFuelPaceNote& Nt : R.Notes)
		{
			const int32 I0 = FMath::Clamp(FMath::RoundToInt(Nt.StartM / Step), 0, M - 1);
			const int32 I1 = FMath::Clamp(FMath::RoundToInt(Nt.EndM / Step), I0, M - 1);
			const int32 IB = bLoop ? (I0 - 12) : FMath::Clamp(I0 - 12, 0, M - 1); // 弯入口前 24m（提前给“坡顶入弯”之类提示）
			int32 Cnt[(int32)EFuelPaceSurface::Count] = { 0 };
			uint32 Fl = 0;
			for (int32 k = IB; k < I0; ++k) Fl |= FlagAt[((k % M) + M) % M];
			for (int32 k = I0; k <= I1; ++k)
			{
				Cnt[FMath::Clamp((int32)PtSurf[k], 0, (int32)EFuelPaceSurface::Count - 1)]++;
				Fl |= FlagAt[k];
			}
			int32 BestS = 0;
			for (int32 s = 1; s < (int32)EFuelPaceSurface::Count; ++s) if (Cnt[s] > Cnt[BestS]) BestS = s;
			Nt.Surface = (uint8)BestS;
			Nt.Flags = Fl;
		}

		// 9) 构建统计日志（QA 校验用，每个赛事首次构建时打印一次）：弯道/直道数量、各强度计数、最大相邻路书间隔
		const int32 NumCorners = Corners.Num();
		const int32 NumStraights = R.Notes.Num() - NumCorners;
		float MaxGap = 0.f;
		for (int32 k = 1; k < R.Notes.Num(); ++k) MaxGap = FMath::Max(MaxGap, R.Notes[k].StartM - R.Notes[k - 1].StartM);
		UE_LOG(LogTemp, Log, TEXT("[P44QA] PaceRoute event=%d pts=%d len=%.0fm loop=%d notes=%d corners=%d straights=%d sev=[%d,%d,%d,%d,%d,%d] maxGap=%.0fm"),
			EventIdx, R.PtsM.Num(), R.LengthM, bLoop ? 1 : 0, R.Notes.Num(), NumCorners, NumStraights,
			SevCnt[1], SevCnt[2], SevCnt[3], SevCnt[4], SevCnt[5], SevCnt[6], MaxGap);
		// P45 统计：路面段数 / 各路面总长度（米）/ 纵断面特征个数 / 带特征的路书项数
		float SurfLen[(int32)EFuelPaceSurface::Count] = { 0 };
		for (const FFuelPaceSurfaceRun& Sr : R.SurfaceRuns) SurfLen[FMath::Clamp((int32)Sr.Surface, 0, (int32)EFuelPaceSurface::Count - 1)] += (Sr.EndM - Sr.StartM);
		int32 FlagsOnNotes = 0;
		for (const FFuelPaceNote& Nt : R.Notes) if (Nt.Flags != 0) ++FlagsOnNotes;
		UE_LOG(LogTemp, Log, TEXT("[P45QA] PaceTerrain event=%d runs=%d len: tarmac=%.0f gravel=%.0f sand=%.0f mud=%.0f salt=%.0f rubble=%.0f rock=%.0f snow=%.0f | crest=%d jump=%d dip=%d bumps=%d steepUp=%d steepDown=%d maxKappa4=%.4f maxKappa8=%.4f | notesWithFlags=%d"),
			EventIdx, R.SurfaceRuns.Num(), SurfLen[1], SurfLen[2], SurfLen[3], SurfLen[4], SurfLen[5], SurfLen[6], SurfLen[7], SurfLen[8],
			FStats.Crest, FStats.Jump, FStats.Dip, FStats.Bumps, FStats.SteepUp, FStats.SteepDown, FStats.BestJumpSlope, FStats.BestKappa8, FlagsOnNotes);
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::GetRoute
// 作用：取得指定赛事的路书（首次调用时构建并缓存；赛事下标非法返回 nullptr）。
// ----------------------------------------------------------------------------
const FFuelPaceRoute* FFuelCopilot::GetRoute(int32 EventIdx)
{
	const int32 Num = FFuelEvents::Count();
	if (EventIdx < 0 || EventIdx >= Num) return nullptr;
	if (GRoutes.Num() != Num)
	{
		GRoutes.SetNum(Num);
		GBuilt.SetNumZeroed(Num);
	}
	if (!GBuilt[EventIdx])
	{
		BuildRoute(EventIdx, GRoutes[EventIdx]);
		GBuilt[EventIdx] = 1;
	}
	return &GRoutes[EventIdx];
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::Update
// 作用：用玩家世界位置（厘米）更新领航状态 St：
//   1) 若上一帧状态属于同一赛事，在游标附近 [-20, +40] 点（-40m..+80m）窗口内找最近点；
//   2) 未初始化 / 换赛事 / 窗口内最近点 >60m（起步、传送、冲出路线）→ 全局扫描最近点；
//   3) 把位置投影到最近点两侧的线段上，得到精确里程 ProgressM（环道对总长取模）与
//      带符号横向偏移 LateralM（正 = 路线右侧）。
// ----------------------------------------------------------------------------
void FFuelCopilot::Update(int32 EventIdx, const FVector& PosCm, FFuelCopilotState& St)
{
	if (St.EventIdx != EventIdx) { St.bValid = false; St.EventIdx = EventIdx; St.Cursor = 0; St.ProgressM = 0.f; St.LateralM = 0.f; }
	const FFuelPaceRoute* R = GetRoute(EventIdx);
	if (!R || R->PtsM.Num() < 2) { St.bValid = false; return; }
	const int32 M = R->PtsM.Num();
	const bool bLoop = R->bLoop;
	const FVector2D Pos(PosCm.X * 0.01f, PosCm.Y * 0.01f);

	// 求下标区间内的最近点（环道环绕取模，开放路线越界跳过）
	auto NearestInRange = [&](int32 I0, int32 I1, int32& OutIdx, float& OutD2)
	{
		int32 Best = -1;
		float BestD2 = 1e18f;
		for (int32 k = I0; k <= I1; ++k)
		{
			if (!bLoop && (k < 0 || k >= M)) continue;
			const int32 idx = bLoop ? (((k % M) + M) % M) : k;
			const float D2 = FVector2D::DistSquared(R->PtsM[idx], Pos);
			if (D2 < BestD2) { BestD2 = D2; Best = idx; }
		}
		OutIdx = Best;
		OutD2 = BestD2;
	};

	int32 Best = -1;
	float BestD2 = 1e18f;
	if (St.bValid)
	{
		NearestInRange(St.Cursor - 20, St.Cursor + 40, Best, BestD2);
	}
	if (Best < 0 || BestD2 > (60.f * 60.f))
	{
		// 全局兜底：起步、传送或严重偏离路线
		NearestInRange(0, M - 1, Best, BestD2);
	}
	if (Best < 0) { St.bValid = false; return; }

	// 投影到最近点两侧的两个线段：取投影距离最近的一段
	float BestProg = R->DistM[Best];
	float BestLat = 0.f;
	float BestSeg = 1e18f;
	auto TrySeg = [&](int32 A)
	{
		if (!bLoop && (A < 0 || A + 1 >= M)) return;
		const int32 A0 = bLoop ? (((A % M) + M) % M) : A;
		const int32 B0 = (A0 + 1) % M;
		const FVector2D PA = R->PtsM[A0];
		const FVector2D PB = R->PtsM[B0];
		const FVector2D AB = PB - PA;
		const float L2 = AB.SizeSquared();
		if (L2 < 1e-6f) return;
		const float Tt = FMath::Clamp(FVector2D::DotProduct(Pos - PA, AB) / L2, 0.f, 1.f);
		const FVector2D Q = PA + AB * Tt;
		const float D2 = FVector2D::DistSquared(Q, Pos);
		if (D2 < BestSeg)
		{
			BestSeg = D2;
			const float D0 = R->DistM[A0];
			const float D1 = (A0 + 1 < M) ? R->DistM[A0 + 1] : (R->LengthM + R->DistM[0]);
			float Prog = FMath::Lerp(D0, D1, Tt);
			if (Prog >= R->LengthM) Prog -= R->LengthM;
			BestProg = Prog;
			// 横向符号：cross(AB, AP) > 0 → 玩家在路线左侧 → 记负；右侧记正
			const float Cross = AB.X * (Pos.Y - PA.Y) - AB.Y * (Pos.X - PA.X);
			BestLat = (Cross >= 0.f ? -1.f : 1.f) * FMath::Sqrt(D2);
		}
	};
	TrySeg(Best - 1);
	TrySeg(Best);

	St.Cursor = Best;
	St.ProgressM = BestProg;
	St.LateralM = BestLat;
	St.bValid = true;
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::Query
// 作用：按路线与当前进度生成路书提示（P44b 弯道/直道统一口径；P93 改开放路线时序）：
//   - 目标点 TargetM：弯道项 = 弯入口 StartM；直道项 = 直道终点 EndM（= 下一弯入口/终点）；
//   - 开放路线（P93）：主卡片始终预告下一个要做的弯 —— 下一弯距入口 ≤400m 时直接成为主卡片并倒计时到入口；
//     更远时若在直道分段内由直道项占主卡片（倒计时 = 到下一弯入口的剩余直道，跨分段连续递减）；入弯后 NOW 保持
//     15m 再切下一弯；正处弯中且下一弯在 400m 外则保持当前弯到出弯；之后 3 个“弯道”项为后续项（直道分段不占
//     后续胶囊名额）；若已无路书项则 bRouteDone=true；bInCorner 仅在当前项为弯道且进度落在 [StartM-1, EndM] 时为 true。
//   - 环道：对每个路书项计算“绕行到其目标点的距离”（已驶过的项加一圈总长），升序取最近者为当前项，
//     之后取 3 个弯道项为后续项。
//   - P45：无论路书项如何匹配，都会填好路面信息（当前路面/是否松软/下一次路面变化距离与类型）。
// ----------------------------------------------------------------------------
void FFuelCopilot::Query(const FFuelPaceRoute& R, float ProgressM, FFuelPaceQuery& Out)
{
	Out = FFuelPaceQuery();
	// ── P45：先填路面信息（与路书项匹配互不依赖，保证所有提前 return 分支也带上路面）──
	if (R.SurfaceRuns.Num() > 0)
	{
		const int32 NR = R.SurfaceRuns.Num();
		int32 Cur = NR - 1; // 越界（进度在末段之后）归到末段
		for (int32 i = 0; i < NR; ++i)
		{
			if (ProgressM >= R.SurfaceRuns[i].StartM && ProgressM < R.SurfaceRuns[i].EndM) { Cur = i; break; }
		}
		const FFuelPaceSurfaceRun& CR = R.SurfaceRuns[Cur];
		Out.Surface = CR.Surface;
		Out.bSurfaceLoose = CR.bLoose;
		if (NR > 1)
		{
			// 距当前段终点的距离 = 下一次路面变化的距离；若后续段与当前段同类型（环道首尾同类型）则累加跳过
			float Acc = FMath::Max(0.f, CR.EndM - ProgressM);
			for (int32 Step = 1; Step < NR; ++Step)
			{
				if (!R.bLoop && Cur + Step >= NR) break;
				const FFuelPaceSurfaceRun& NRr = R.SurfaceRuns[(Cur + Step) % NR];
				// 只按“路面类型”判断是否算一次路面变化（松软/硬实的切换不单独播报，否则会出现“砾石 >> 砾石”）
				if (NRr.Surface != CR.Surface)
				{
					Out.NextSurface = NRr.Surface;
					Out.NextSurfaceDistM = Acc;
					break;
				}
				Acc += FMath::Max(0.f, NRr.EndM - NRr.StartM);
			}
		}
	}
	const int32 K = R.Notes.Num();
	if (K == 0) { Out.bRouteDone = !R.bLoop; return; }
	// 目标点：直道项看终点 EndM，弯道项看入口 StartM
	auto TargetM = [](const FFuelPaceNote& N) { return N.bStraight ? N.EndM : N.StartM; };

	if (!R.bLoop)
	{
		// ── P93：主卡片始终预告「下一个要做的弯」，不再等直道分段/上一弯走到出口才切换 ──
		//   旧逻辑取“第一个 EndM > 进度+0.5”的项：直道分段一直占着主卡片直到弯口（EndM = 下一弯 StartM），弯道项
		//   只有车已压到弯口才首次成为主提示；紧跟的连续弯也要跑完上一弯才切到下一弯。SS1 实测 215 条弯里
		//   79 条（37%）首次成为主提示时提前量 0m（已到/已进弯口）、中位提前量仅 12m —— “总是出现得慢”。
		//   新规则（NowHoldM 入弯后 NOW 保持段；CornerPreviewM 下一弯预告距离）：
		//   a) 下一弯（StartM + NowHoldM > 进度的第一个弯）距入口 ≤ CornerPreviewM → 主卡片 = 该弯，倒计时到入口；
		//   b) 否则若在直道分段内 → 主卡片 = 直道（倒计时 = 整段直道到下一弯入口的剩余，跨分段连续递减，不再重置）；
		//   c) 否则若正处在某个弯内（入弯 15m 后、下一弯还在 400m 外）→ 主卡片 = 当前弯（NOW 保持到出弯）；
		//   d) 其余 → 主卡片 = 下一弯（远距离也直接报，随后直道分段按 b) 接管）。
		const float NowHoldM = 15.f;
		const float CornerPreviewM = 400.f;
		int32 NC = -1;
		for (int32 i = 0; i < K; ++i)
		{
			if (R.Notes[i].bStraight) continue;
			if (R.Notes[i].StartM + NowHoldM > ProgressM) { NC = i; break; }
		}
		int32 SI = -1, CC = -1;
		for (int32 i = 0; i < K; ++i)
		{
			const FFuelPaceNote& N = R.Notes[i];
			if (N.bStraight)
			{
				if (SI < 0 && ProgressM >= N.StartM - 0.01f && ProgressM < N.EndM - 0.5f) SI = i;
			}
			else if (ProgressM >= N.StartM - 1.f && ProgressM <= N.EndM)
			{
				CC = i;
			}
		}
		int32 Cur = -1;
		if (NC >= 0 && R.Notes[NC].StartM - ProgressM <= CornerPreviewM) Cur = NC;
		else if (SI >= 0) Cur = SI;
		else if (CC >= 0) Cur = CC;
		else Cur = NC;
		if (Cur < 0) { Out.bRouteDone = true; return; }
		const FFuelPaceNote& N0 = R.Notes[Cur];
		Out.CurIndex = Cur;
		if (N0.bStraight)
		{
			// 直道项：倒计时 = 到下一弯入口（或终点）的剩余直道里程（跨直道分段连续递减，不再到分段末尾跳回 400）
			const float EndOfStraightM = (NC >= 0) ? R.Notes[NC].StartM : R.LengthM;
			Out.CurDistM = FMath::Max(0.f, EndOfStraightM - ProgressM);
			Out.bInCorner = false;
		}
		else
		{
			Out.CurDistM = FMath::Max(0.f, N0.StartM - ProgressM);
			Out.bInCorner = (ProgressM >= N0.StartM - 1.f && ProgressM <= N0.EndM);
		}
		Out.Count = 0;
		// 后续项只列“弯道”（跳过直道分段）：右侧胶囊留给接下来 3 个真正的弯，避免低信息量的“直道 xxx 米”提示。
		for (int32 i = Cur + 1; i < K && Out.Count < 3; ++i)
		{
			if (R.Notes[i].bStraight) continue;
			Out.UpIndex[Out.Count] = i;
			Out.UpDistM[Out.Count] = FMath::Max(0.f, R.Notes[i].StartM - ProgressM);
			++Out.Count;
		}
		return;
	}

	// 环道：对所有路书项计算“绕行到目标点的距离”，按升序排序；最近者为当前项，
	// 之后只取弯道项作为“接着”的后续胶囊（跳过直道分段，避免低信息量重复）。
	struct FCand { int32 Idx; float D; };
	TArray<FCand> Cands;
	Cands.Reserve(K);
	for (int32 i = 0; i < K; ++i)
	{
		float d = TargetM(R.Notes[i]) - ProgressM;
		if (R.Notes[i].EndM <= ProgressM + 0.5f) d += R.LengthM; // 已驶过 → 算作下一圈
		if (d < 0.f) d = 0.f;
		Cands.Add({ i, d });
	}
	Cands.Sort([](const FCand& A, const FCand& B) { return A.D < B.D; });
	if (Cands.Num() == 0) { Out.bRouteDone = true; return; }
	Out.CurIndex = Cands[0].Idx;
	Out.CurDistM = Cands[0].D;
	const FFuelPaceNote& N0 = R.Notes[Out.CurIndex];
	Out.bInCorner = !N0.bStraight && (ProgressM >= N0.StartM - 1.f && ProgressM <= N0.EndM);
	Out.Count = 0;
	for (int32 c = 1; c < Cands.Num() && Out.Count < 3; ++c)
	{
		if (R.Notes[Cands[c].Idx].bStraight) continue;
		Out.UpIndex[Out.Count] = Cands[c].Idx;
		Out.UpDistM[Out.Count] = Cands[c].D;
		++Out.Count;
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::SurfaceLocKey
// 作用：P45 路面类型 → 本地化 key（如 "SURF GRAVEL"）；非法值返回 "SURF UNKNOWN"。
//       预留路面（SURF ICE / SURF WATER / SURF GRASS）的词条已在 FuelLocTable.h 中，未来检测器返回对应枚举即可直接显示。
// ----------------------------------------------------------------------------
const TCHAR* FFuelCopilot::SurfaceLocKey(uint8 Surface)
{
	const int32 Idx = (int32)Surface;
	return (Idx >= 0 && Idx < (int32)EFuelPaceSurface::Count) ? GSurfaceLocKeys[Idx] : GSurfaceLocKeys[0];
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::FlagLocKey
// 作用：P45 按优先级（GFlagLocDefs 顺序：跳坡 > 坡顶 > 凹谷 > 颠簸 > 陡上坡 > 陡下坡 > 预留项）取特征位集合里
//       第 Index 个已置位特征的本地化 key；Index 超出已置位个数返回 nullptr。
//       预留特征（变窄/勿切弯/注意/刹车/桥/涉水/隧道）同样在表中，未来检测器置位后 HUD 自动显示。
// ----------------------------------------------------------------------------
const TCHAR* FFuelCopilot::FlagLocKey(uint32 Flags, int32 Index)
{
	if (Index < 0) return nullptr;
	int32 Seen = 0;
	for (const FFlagLocDef& D : GFlagLocDefs)
	{
		if ((Flags & D.Bit) != 0)
		{
			if (Seen == Index) return D.Key;
			++Seen;
		}
	}
	return nullptr;
}