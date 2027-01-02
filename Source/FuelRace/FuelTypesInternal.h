// ============================================================================
// 文件：FuelTypesInternal.h
// 所属模块：基础类型 / 地形引擎内部实现（仅 FuelTypes*.cpp 包含）
// 文件职责（P17 从 FuelTypes.cpp 拆出的头内实现，全部 inline，放到具名命名空间
//   FuelTypesLocal 中而不是匿名命名空间，原因是这些 inline 函数持有进程级单例：
//   高度场、西奈几何缓存、赛道采样仓库，必须被所有编译单元共享同一份）：
//   1. 数学与噪声：SS（smoothstep）、HashInt/Hash01（整数哈希）、ValueNoise、Fbm、Ridged、CatmullRom；
//   2. 赛道常量与仓库：TrackHalfWidth / TrackShoulder、FTrackStore、Store()；
//   3. 静态数据构造：BuildEvents()（6 场赛事定义，含 4 场西奈 40km 开放赛）、BuildVehicles()（3 台车规格）；
//   4. 西奈赛段几何：FSinaiStageGeom / FSinaiGeom、SinaiGeomFor / SinaiGeom（按赛事缓存）、
//      DistToStageM（到控制折线距离）、SinaiNearestStageM、CurveDistToStageM（到样条曲线距离）；
//   5. 西奈地表着色与物理：SinaiColorCore / SinaiColorM / SinaiGripM / SinaiMaskM；
//   6. 烘焙高度场：FSinaiHeightField（读取 Content/Data/SinaiHeight.bin，v1=int16 / v2=int32 厘米）、
//      SinaiField()、SinaiGridCmImpl（细网格三角插值）、SinaiCoarseGridCmImpl（渲染用粗网格三角插值）。
// 坐标约定：西奈内部统一用“本地米”(lx, ly)，世界厘米 = (SinaiOriginXCm + lx×100, ly×100)；
//   海岸线为直线 lx + ly = 0，西南侧是红海、东北侧是陆地。
// ============================================================================

#pragma once

#include <atomic>

// P17: terrain engine tables + samplers shared by FuelTypes*.cpp. Named namespace (NOT anonymous) on purpose:
// the inline functions own process-wide singletons (height field, Sinai geometry cache, track store) that must be
// shared by every translation unit.
namespace FuelTypesLocal
{
// smoothstep 平滑插值：X 在 [A,B] 内返回 0..1（3t²-2t³），两端导数为 0；A≈B 时退化为阶跃
inline 	float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

// 整数哈希：把 (X,Y,Seed) 混洗成 32 位无符号哈希值（乘法+异或右移，用于确定性噪声）
inline 	uint32 HashInt(uint32 X, uint32 Y, uint32 Seed)
	{
		uint32 H = X * 374761393u + Y * 668265263u + Seed * 2147483647u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

// 整数坐标 + 种子 -> [0,1) 浮点伪随机数：先加偏移使负坐标变为正，再取哈希低 24 位归一化
inline 	float Hash01(int32 X, int32 Y, int32 Seed)
	{
		const uint32 H = HashInt(static_cast<uint32>(X + 32768), static_cast<uint32>(Y + 32768), static_cast<uint32>(Seed + 4096));
		return static_cast<float>(H & 0xFFFFFFu) / 16777215.f;
	}

// 二维值噪声：对 (X,Y) 所在格子的 4 个角点取 Hash01，用 smoothstep 权重做双线性插值（结果 0..1）
inline 	float ValueNoise(float X, float Y, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = X - IX;
		const float FY = Y - IY;
		const float UX = FX * FX * (3.f - 2.f * FX);
		const float UY = FY * FY * (3.f - 2.f * FY);
		const float A = Hash01(IX, IY, Seed);
		const float B = Hash01(IX + 1, IY, Seed);
		const float C = Hash01(IX, IY + 1, Seed);
		const float D = Hash01(IX + 1, IY + 1, Seed);
		return FMath::Lerp(FMath::Lerp(A, B, UX), FMath::Lerp(C, D, UX), UY);
	}

	// Returns [-1, 1]
// 分形布朗运动（fBm）：叠加 Octaves 层值噪声，频率每层 ×2.03、振幅每层减半，归一化到 [-1,1]
inline 	float Fbm(float X, float Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Amp = 0.5f;
		float Norm = 0.f;
		float Freq = 1.f;
		for (int32 I = 0; I < Octaves; ++I)
		{
			Sum += Amp * (ValueNoise(X * Freq, Y * Freq, Seed + I * 37) * 2.f - 1.f);
			Norm += Amp;
			Amp *= 0.5f;
			Freq *= 2.03f;
		}
		return Norm > 0.f ? Sum / Norm : 0.f;
	}

	// Returns [0, 1], sharp ridges near 1
// 脊状噪声：每层取 1-|2·noise-1| 再平方（在 1 附近形成尖锐山脊），叠加后归一化到 [0,1]
inline 	float Ridged(float X, float Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Amp = 0.5f;
		float Norm = 0.f;
		float Freq = 1.f;
		for (int32 I = 0; I < Octaves; ++I)
		{
			const float N = 1.f - FMath::Abs(ValueNoise(X * Freq, Y * Freq, Seed + I * 53) * 2.f - 1.f);
			Sum += Amp * N * N;
			Norm += Amp;
			Amp *= 0.5f;
			Freq *= 2.07f;
		}
		return Norm > 0.f ? Sum / Norm : 0.f;
	}

// Catmull-Rom 样条插值：给定相邻 4 个控制点 P0..P3，返回 P1→P2 段上参数 T∈[0,1] 处的点
// （曲线经过 P1、P2，切线由相邻点确定，用于赛道控制点加密成平滑路线）
inline 	FVector2D CatmullRom(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2, const FVector2D& P3, float T)
	{
		const float T2 = T * T;
		const float T3 = T2 * T;
		return 0.5f * ((2.f * P1) + (-P0 + P2) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T2 + (-P0 + 3.f * P1 - 3.f * P2 + P3) * T3);
	}

	// 赛道几何常量：路面半宽 900cm（TrackHalfWidth）、路肩/地形压平过渡外沿 1950cm（TrackShoulder）
	constexpr float TrackHalfWidth = 900.f;
	constexpr float TrackShoulder = 1950.f;

	// 赛道采样仓库：保存全部赛事生成的 FTrackData 以及是否已初始化标记 bReady（全局单例，见 Store()）
	struct FTrackStore
	{
		bool bReady = false;
		TArray<FTrackData> Tracks;
	};

// 返回进程级唯一的 FTrackStore 单例（局部静态变量，C++11 起线程安全）
inline 	FTrackStore& Store()
	{
		static FTrackStore S;
		return S;
	}

// ----------------------------------------------------------------------------
// 函数：BuildEvents
// 作用：构建全部 6 场赛事定义（静态数据表，首次调用 FFuelEvents::All() 时执行一次）。
// 内容：
//   [0] SINAI RALLY RAID   西奈拉力赛：开放点对点，10 赛段（海湾海岸→北沙海→峡谷门→东干谷→高原砾石→盐盆→山口→沙丘迷宫→砾石突击→沙姆沙伊赫）
//   [1] STORM CHASE        风暴追击：主世界黑盆地 2 圈环道（雷雨）
//   [2] WHITEOUT           极地白障：主世界雪岭单程（暴风雪）
//   [3] SINAI ENDURANCE    西奈耐力赛：反向穿越 10 赛段（沙姆→海湾）
//   [4] SINAI SPRINT CUP   西奈冲刺杯：4 赛段短程冲刺
//   [5] KHAMSIN RUSH       喀新风突袭：8 赛段沙尘暴路线
// 坐标：西奈系控制点 X 均加上 OX（=22000 米，即 SinaiOriginXCm/100）再以“米”存储。
// 说明：GateControls 为各赛段终点门的控制点下标（最后一个即终点线），GateRadiusCm=3600（门触发半径 36m）。
// ----------------------------------------------------------------------------
inline 	TArray<FFuelEventDef> BuildEvents()
	{
		TArray<FFuelEventDef> E;

		// Event 0: Sinai desert rally raid, 10 point-to-point stages from the Gulf of Suez to Sharm El-Sheikh.
		// Local layout metres (HALF=2000 around the origin) are offset onto the world X axis by 3800 m.
		// ── 赛事 0：西奈拉力赛（10 赛段开放赛，金/银/铜目标 1500/1650/1820 秒，天气晴）──
		FFuelEventDef Sinai;
		Sinai.Name = TEXT("SINAI RALLY RAID");
		Sinai.Subtitle = TEXT("GULF OF SUEZ  //  SHARM EL-SHEIKH  //  10 STAGES");
		Sinai.Description = TEXT("Point-to-point desert raid across the Sinai: Gulf of Suez highway start, high dunes, red rock canyon, Red Sea coast, dry riverbed, salt flats, mountain climb, dune maze, gravel attack and the Sharm El-Sheikh finish.");
		Sinai.Weather = EFuelWeather::Clear;
		Sinai.WeatherName = TEXT("GOLDEN HOUR");
		Sinai.Laps = 1;
		Sinai.bOpen = true;
		Sinai.GateRadiusCm = 3600.f;
		// 40 km x 40 km layout (local lx,ly in [-20000,20000] m) shared with Tools/sinai_events.py:
		// NW coast -> north erg -> east mountains -> salt basin -> south dune maze -> SE Sharm finish.
		Sinai.ParGold = 1500.f;
		Sinai.ParSilver = 1650.f;
		Sinai.ParBronze = 1820.f;
		Sinai.RewardGold = 5200.f;
		Sinai.Accent = FLinearColor(1.f, 0.42f, 0.07f);
		const float OX = FuelConst::SinaiOriginXCm * 0.01f; // 22000 m
		Sinai.ControlMeters = {
			{OX + -1484.f, 16959.f}, {OX + -1484.f, 16758.f}, {OX + -1445.f, 16641.f}, {OX + -1406.f, 16523.f},
			{OX + -1484.f, 16363.f}, {OX + -1562.f, 16203.f}, {OX + -1551.f, 16043.f}, {OX + -1539.f, 15883.f},
			{OX + -1695.f, 15820.f}, {OX + -1852.f, 15758.f}, {OX + -1914.f, 15586.f}, {OX + -1977.f, 15414.f},
			{OX + -2148.f, 15352.f}, {OX + -2320.f, 15289.f}, {OX + -2383.f, 15098.f}, {OX + -2445.f, 14906.f},
			{OX + -2637.f, 14844.f}, {OX + -2828.f, 14781.f}, {OX + -2898.f, 14609.f}, {OX + -3023.f, 14477.f},
			{OX + -2969.f, 14258.f}, {OX + -2826.f, 14130.f}, {OX + -2682.f, 14003.f}, {OX + -2539.f, 13875.f},
			{OX + -2370.f, 13857.f}, {OX + -2201.f, 13839.f}, {OX + -2031.f, 13820.f}, {OX + -1914.f, 13789.f},
			{OX + -1797.f, 13758.f}, {OX + -1676.f, 13695.f}, {OX + -1555.f, 13633.f}, {OX + -1434.f, 13633.f},
			{OX + -1312.f, 13633.f}, {OX + -1121.f, 13535.f}, {OX + -930.f, 13438.f}, {OX + -754.f, 13516.f},
			{OX + -578.f, 13594.f}, {OX + -469.f, 13570.f}, {OX + -297.f, 13445.f}, {OX + -195.f, 13438.f},
			{OX + -70.f, 13512.f}, {OX + 55.f, 13586.f}, {OX + 125.f, 13438.f}, {OX + 250.f, 13305.f},
			{OX + 414.f, 13254.f}, {OX + 578.f, 13203.f}, {OX + 727.f, 13074.f}, {OX + 875.f, 12945.f},
			{OX + 1051.f, 12988.f}, {OX + 1227.f, 13031.f}, {OX + 1418.f, 12941.f}, {OX + 1569.f, 12949.f},
			{OX + 1750.f, 12898.f}, {OX + 1891.f, 12945.f}, {OX + 2043.f, 12820.f}, {OX + 2125.f, 12719.f},
			{OX + 2320.f, 12652.f}, {OX + 2516.f, 12586.f}, {OX + 2555.f, 12383.f}, {OX + 2633.f, 12250.f},
			{OX + 2812.f, 12180.f}, {OX + 2945.f, 12055.f}, {OX + 3008.f, 11805.f}, {OX + 3047.f, 11602.f},
			{OX + 2969.f, 11426.f}, {OX + 2891.f, 11250.f}, {OX + 2957.f, 11125.f}, {OX + 3023.f, 11000.f},
			{OX + 2852.f, 10938.f}, {OX + 2680.f, 10805.f}, {OX + 2617.f, 10629.f}, {OX + 2555.f, 10453.f},
			{OX + 2383.f, 10391.f}, {OX + 2211.f, 10328.f}, {OX + 2148.f, 10156.f}, {OX + 2086.f, 9984.f},
			{OX + 1914.f, 9922.f}, {OX + 1742.f, 9859.f}, {OX + 1727.f, 9734.f}, {OX + 1711.f, 9609.f},
			{OX + 1637.f, 9492.f}, {OX + 1562.f, 9375.f}, {OX + 1523.f, 9254.f}, {OX + 1484.f, 9133.f},
			{OX + 1523.f, 8973.f}, {OX + 1562.f, 8812.f}, {OX + 1418.f, 8695.f}, {OX + 1273.f, 8578.f},
			{OX + 1246.f, 8422.f}, {OX + 1219.f, 8266.f}, {OX + 1070.f, 8141.f}, {OX + 922.f, 8016.f},
			{OX + 934.f, 7895.f}, {OX + 945.f, 7773.f}, {OX + 1016.f, 7609.f}, {OX + 938.f, 7434.f},
			{OX + 859.f, 7258.f}, {OX + 898.f, 7117.f}, {OX + 938.f, 6977.f}, {OX + 898.f, 6727.f},
			{OX + 859.f, 6523.f}, {OX + 938.f, 6348.f}, {OX + 1016.f, 6172.f}, {OX + 938.f, 6016.f},
			{OX + 859.f, 5859.f}, {OX + 938.f, 5684.f}, {OX + 1016.f, 5508.f}, {OX + 938.f, 5332.f},
			{OX + 859.f, 5156.f}, {OX + 938.f, 5000.f}, {OX + 1016.f, 4844.f}, {OX + 938.f, 4668.f},
			{OX + 859.f, 4492.f}, {OX + 938.f, 4352.f}, {OX + 1016.f, 4211.f}, {OX + 1090.f, 4097.f},
			{OX + 961.f, 3754.f}, {OX + 1027.f, 3703.f}, {OX + 1094.f, 3547.f}, {OX + 1070.f, 3398.f},
			{OX + 1004.f, 3297.f}, {OX + 938.f, 3195.f}, {OX + 1016.f, 3023.f}, {OX + 1094.f, 2852.f},
			{OX + 996.f, 2691.f}, {OX + 898.f, 2531.f}, {OX + 922.f, 2422.f}, {OX + 988.f, 2320.f},
			{OX + 1055.f, 2219.f}, {OX + 977.f, 2043.f}, {OX + 898.f, 1867.f}, {OX + 977.f, 1691.f},
			{OX + 1055.f, 1516.f}, {OX + 1031.f, 1406.f}, {OX + 965.f, 1305.f}, {OX + 898.f, 1203.f},
			{OX + 977.f, 1027.f}, {OX + 1055.f, 852.f}, {OX + 1016.f, 711.f}, {OX + 977.f, 570.f},
			{OX + 1152.f, 520.f}, {OX + 1305.f, 508.f}, {OX + 1402.f, 344.f}, {OX + 1500.f, 180.f},
			{OX + 1651.f, 117.f}, {OX + 1802.f, 55.f}, {OX + 1953.f, -8.f}, {OX + 2016.f, -117.f},
			{OX + 2031.f, -328.f}, {OX + 2223.f, -422.f}, {OX + 2414.f, -516.f}, {OX + 2449.f, -656.f},
			{OX + 2484.f, -797.f}, {OX + 2547.f, -859.f}, {OX + 2707.f, -906.f}, {OX + 2867.f, -953.f},
			{OX + 2914.f, -1133.f}, {OX + 3031.f, -1305.f}, {OX + 3242.f, -1266.f}, {OX + 3453.f, -1227.f},
			{OX + 3602.f, -1398.f}, {OX + 3688.f, -1539.f}, {OX + 3883.f, -1531.f}, {OX + 4078.f, -1523.f},
			{OX + 4234.f, -1685.f}, {OX + 4391.f, -1846.f}, {OX + 4547.f, -2008.f}, {OX + 4648.f, -2031.f},
			{OX + 4793.f, -2012.f}, {OX + 4938.f, -1992.f}, {OX + 4828.f, -2148.f}, {OX + 4852.f, -2422.f},
			{OX + 4977.f, -2594.f}, {OX + 5016.f, -2773.f}, {OX + 5063.f, -2906.f}, {OX + 5262.f, -2953.f},
			{OX + 5440.f, -3049.f}, {OX + 5604.f, -2943.f}, {OX + 5617.f, -3047.f}, {OX + 5617.f, -3203.f},
			{OX + 5547.f, -3367.f}, {OX + 5559.f, -3508.f}, {OX + 5570.f, -3648.f}, {OX + 5484.f, -3828.f},
			{OX + 5467.f, -3938.f}, {OX + 5445.f, -4128.f}, {OX + 5352.f, -4352.f}, {OX + 5496.f, -4441.f},
			{OX + 5641.f, -4531.f}, {OX + 5750.f, -4676.f}, {OX + 5859.f, -4820.f}, {OX + 5952.f, -4809.f},
			{OX + 6133.f, -5086.f}, {OX + 6082.f, -5238.f}, {OX + 6031.f, -5391.f}, {OX + 6125.f, -5586.f},
			{OX + 6145.f, -5723.f}, {OX + 6261.f, -5819.f}, {OX + 6094.f, -6031.f}, {OX + 5922.f, -6133.f},
			{OX + 5820.f, -6289.f}, {OX + 5748.f, -6455.f}, {OX + 5857.f, -6568.f}, {OX + 5917.f, -6729.f},
			{OX + 5977.f, -6891.f}, {OX + 6141.f, -6980.f}, {OX + 6305.f, -7070.f}, {OX + 6309.f, -7277.f},
			{OX + 6289.f, -7438.f}, {OX + 6357.f, -7628.f}, {OX + 6424.f, -7818.f}, {OX + 6492.f, -8008.f},
			{OX + 6646.f, -8177.f}, {OX + 6799.f, -8346.f}, {OX + 6953.f, -8516.f}, {OX + 7188.f, -8699.f},
			{OX + 7305.f, -8547.f}, {OX + 7461.f, -8492.f}, {OX + 7656.f, -8625.f}, {OX + 7836.f, -8637.f},
			{OX + 8016.f, -8648.f}, {OX + 8156.f, -8516.f}, {OX + 8227.f, -8383.f}, {OX + 8438.f, -8336.f},
			{OX + 8633.f, -8211.f}, {OX + 8758.f, -8207.f}, {OX + 8809.f, -8129.f}, {OX + 9031.f, -8242.f},
			{OX + 9102.f, -8348.f}, {OX + 9172.f, -8453.f}, {OX + 9082.f, -8590.f}, {OX + 8992.f, -8727.f},
			{OX + 8891.f, -8862.f}, {OX + 8919.f, -9051.f}, {OX + 8926.f, -9250.f}, {OX + 8867.f, -9422.f},
			{OX + 8934.f, -9598.f}, {OX + 9000.f, -9773.f}, {OX + 8934.f, -9914.f}, {OX + 8867.f, -10055.f},
			{OX + 8918.f, -10265.f}, {OX + 9117.f, -10328.f}, {OX + 9113.f, -10516.f}, {OX + 9109.f, -10703.f},
			{OX + 9199.f, -10918.f}, {OX + 9289.f, -11133.f}, {OX + 9414.f, -11328.f}, {OX + 9375.f, -11523.f},
			{OX + 9398.f, -11602.f}, {OX + 9520.f, -11738.f}, {OX + 9641.f, -11875.f}, {OX + 9762.f, -12012.f},
			{OX + 9883.f, -12148.f}, {OX + 10000.f, -12199.f}, {OX + 10117.f, -12250.f}, {OX + 10254.f, -12352.f},
			{OX + 10391.f, -12453.f}, {OX + 10523.f, -12403.f}, {OX + 10656.f, -12457.f}, {OX + 10909.f, -12474.f},
			{OX + 10969.f, -12445.f}, {OX + 11117.f, -12328.f}, {OX + 11291.f, -12186.f}, {OX + 11367.f, -12363.f},
			{OX + 11430.f, -12516.f}, {OX + 11555.f, -12527.f}, {OX + 11680.f, -12539.f}, {OX + 11852.f, -12469.f},
			{OX + 12000.f, -12648.f}, {OX + 12215.f, -12801.f}, {OX + 12277.f, -12617.f}, {OX + 12344.f, -12516.f},
			{OX + 12468.f, -12471.f}, {OX + 12704.f, -12753.f}, {OX + 12824.f, -12656.f}, {OX + 12984.f, -12656.f},
			{OX + 13186.f, -12890.f}, {OX + 13195.f, -13128.f}, {OX + 13306.f, -13041.f}, {OX + 13431.f, -12959.f},
			{OX + 13531.f, -12852.f}, {OX + 13730.f, -12805.f}, {OX + 13883.f, -12773.f}, {OX + 14051.f, -12809.f},
			{OX + 14219.f, -12844.f}, {OX + 14391.f, -12969.f}, {OX + 14414.f, -13102.f}, {OX + 14547.f, -13281.f},
			{OX + 14570.f, -13414.f}, {OX + 14484.f, -13523.f}, {OX + 14398.f, -13633.f}, {OX + 14375.f, -13766.f},
			{OX + 14539.f, -13848.f}, {OX + 14703.f, -13930.f}, {OX + 14781.f, -14164.f}, {OX + 14763.f, -14385.f},
			{OX + 14914.f, -14473.f}, {OX + 15016.f, -14609.f}, {OX + 15013.f, -14757.f}, {OX + 15009.f, -14994.f},
			{OX + 15004.f, -15109.f}, {OX + 15023.f, -15250.f}, {OX + 15086.f, -15430.f}, {OX + 15195.f, -15566.f},
			{OX + 15305.f, -15703.f}, {OX + 15315.f, -15865.f}, {OX + 15326.f, -16026.f}, {OX + 15336.f, -16188.f},
			{OX + 15445.f, -16398.f}, {OX + 15595.f, -16495.f}, {OX + 15734.f, -16371.f}, {OX + 15914.f, -16344.f},
			{OX + 16102.f, -16508.f}, {OX + 16219.f, -16641.f}, {OX + 16445.f, -16656.f}, {OX + 16628.f, -16703.f},
			{OX + 16810.f, -16750.f}, {OX + 16992.f, -16797.f}, {OX + 17164.f, -16727.f}, {OX + 17336.f, -16859.f},
			{OX + 17508.f, -16992.f}, {OX + 17680.f, -16988.f}, {OX + 17852.f, -16984.f}, {OX + 18092.f, -16882.f},
			{OX + 18252.f, -16678.f}, {OX + 18305.f, -16844.f},
		};
		// ── 10 个门（下标对应上面的控制点）把 325 段路线分成 10 个赛段：SS1..SS10 ──
		Sinai.GateControls = { 19, 61, 98, 139, 169, 226, 262, 280, 301, 325 };
		Sinai.StageNames = {
			TEXT("SS1 · GULF COAST START"),
			TEXT("SS2 · NORTHERN ERG"),
			TEXT("SS3 · CANYON GATE"),
			TEXT("SS4 · EASTERN WADI"),
			TEXT("SS5 · PLATEAU GRAVEL"),
			TEXT("SS6 · SALT BASIN"),
			TEXT("SS7 · MOUNTAIN PASS"),
			TEXT("SS8 · SOUTH DUNE MAZE"),
			TEXT("SS9 · GRAVEL ATTACK"),
			TEXT("SS10 · SHARM EL-SHEIKH FINISH")
		};
		// ── 赛事索引顺序：0 西奈拉力、1 风暴追击、2 极地白障、3 西奈耐力、4 西奈冲刺杯、5 喀新风突袭 ──
		E.Add(Sinai);

		// 赛事 1：风暴追击（主世界黑盆地 2 圈环道，雷雨，目标 128/148/174 秒）
		FFuelEventDef Storm;
		Storm.Name = TEXT("STORM CHASE");
		Storm.Subtitle = TEXT("BLACK BASIN  //  2 LAP CIRCUIT");
		Storm.Description = TEXT("Thunderheads swallow the volcanic basin. Two laps of wet, fast, punishing switchbacks lit by lightning.");
		Storm.Weather = EFuelWeather::Thunder;
		Storm.WeatherName = TEXT("SUPERCELL");
		Storm.Laps = 2;
		Storm.ParGold = 128.f;
		Storm.ParSilver = 148.f;
		Storm.ParBronze = 174.f;
		Storm.RewardGold = 4200.f;
		Storm.Accent = FLinearColor(0.12f, 0.55f, 1.f);
		Storm.ControlMeters = {
			{0, -20}, {150, 60}, {310, 120}, {500, 230}, {560, 430},
			{350, 560}, {90, 520}, {-100, 380}, {-180, 200}, {-100, 70}
		};
		E.Add(Storm);

		// 赛事 2：极地白障（主世界雪岭单程，暴风雪，目标 152/176/205 秒）
		FFuelEventDef Whiteout;
		Whiteout.Name = TEXT("WHITEOUT");
		Whiteout.Subtitle = TEXT("ALPINE PASS  //  BLIZZARD");
		Whiteout.Description = TEXT("Climb into the frozen Crown Range. Zero visibility, ice-cold grip and a long ridge road above the clouds.");
		Whiteout.Weather = EFuelWeather::Blizzard;
		Whiteout.WeatherName = TEXT("WHITEOUT");
		Whiteout.Laps = 1;
		Whiteout.ParGold = 152.f;
		Whiteout.ParSilver = 176.f;
		Whiteout.ParBronze = 205.f;
		Whiteout.RewardGold = 5600.f;
		Whiteout.Accent = FLinearColor(0.55f, 0.82f, 1.f);
		Whiteout.ControlMeters = {
			{0, -20}, {-70, 130}, {-230, 260}, {-280, 470}, {-90, 590},
			{160, 640}, {280, 820}, {60, 950}, {-190, 900}, {-380, 700},
			{-400, 500}, {-260, 350}, {-110, 190}
		};
		E.Add(Whiteout);

		// ---------------------------------------------------------------------------------------------
		// Sinai multi-event family: same 40 km x 40 km map, independent point-to-point routes.
		// Coordinates mirror Tools/sinai_events.py (local metres + OX); each event has its own gates,
		// stage names, par times, start/finish and corridor grading baked into SinaiHeight.bin.
		// ---------------------------------------------------------------------------------------------
		// 赛事 3：西奈耐力赛（同一 40km 地图反向点对点，10 赛段，目标 1360/1500/1660 秒）
		FFuelEventDef Endurance;
		Endurance.Name = TEXT("SINAI ENDURANCE");
		Endurance.Subtitle = TEXT("SHARM EL-SHEIKH  //  GULF COAST  //  10 STAGES");
		Endurance.Description = TEXT("Reverse crossing of the Sinai: launch from Sharm in the south-east, climb the eastern mountain spine, cross the salt basin and northern erg, finish on the Gulf coast.");
		Endurance.Weather = EFuelWeather::Clear;
		Endurance.WeatherName = TEXT("DAWN CONVOY");
		Endurance.Laps = 1;
		Endurance.bOpen = true;
		Endurance.GateRadiusCm = 3600.f;
		Endurance.ParGold = 1360.f;
		Endurance.ParSilver = 1500.f;
		Endurance.ParBronze = 1660.f;
		Endurance.RewardGold = 4800.f;
		Endurance.Accent = FLinearColor(0.15f, 0.62f, 0.85f);
		Endurance.ControlMeters = {
			{OX + 7250.f, -9350.f}, {OX + 7461.f, -9336.f}, {OX + 7594.f, -9281.f}, {OX + 7770.f, -9340.f},
			{OX + 7945.f, -9398.f}, {OX + 8102.f, -9387.f}, {OX + 8193.f, -9402.f}, {OX + 8434.f, -9422.f},
			{OX + 8609.f, -9469.f}, {OX + 8785.f, -9422.f}, {OX + 8961.f, -9375.f}, {OX + 9105.f, -9512.f},
			{OX + 9250.f, -9648.f}, {OX + 9293.f, -9812.f}, {OX + 9336.f, -9977.f}, {OX + 9500.f, -10059.f},
			{OX + 9664.f, -10141.f}, {OX + 9766.f, -10273.f}, {OX + 9907.f, -10309.f}, {OX + 9858.f, -10426.f},
			{OX + 10090.f, -10633.f}, {OX + 10008.f, -10812.f}, {OX + 9961.f, -10992.f}, {OX + 10105.f, -11109.f},
			{OX + 10250.f, -11227.f}, {OX + 10250.f, -11406.f}, {OX + 10344.f, -11578.f}, {OX + 10481.f, -11554.f},
			{OX + 10680.f, -11403.f}, {OX + 10742.f, -11641.f}, {OX + 10808.f, -11892.f}, {OX + 10781.f, -11992.f},
			{OX + 10785.f, -12168.f}, {OX + 10789.f, -12344.f}, {OX + 10906.f, -12438.f}, {OX + 11023.f, -12637.f},
			{OX + 11161.f, -12766.f}, {OX + 11167.f, -12885.f}, {OX + 11250.f, -13132.f}, {OX + 11406.f, -13156.f},
			{OX + 11617.f, -13164.f}, {OX + 11711.f, -13363.f}, {OX + 11805.f, -13562.f}, {OX + 11953.f, -13664.f},
			{OX + 12086.f, -13672.f}, {OX + 12148.f, -13789.f}, {OX + 12211.f, -13906.f}, {OX + 12316.f, -14012.f},
			{OX + 12422.f, -14117.f}, {OX + 12598.f, -14129.f}, {OX + 12773.f, -14141.f}, {OX + 12977.f, -14219.f},
			{OX + 13129.f, -14219.f}, {OX + 13281.f, -14219.f}, {OX + 13434.f, -14141.f}, {OX + 13586.f, -14062.f},
			{OX + 13672.f, -13879.f}, {OX + 13758.f, -13695.f}, {OX + 13918.f, -13664.f}, {OX + 13981.f, -13593.f},
			{OX + 14156.f, -13480.f}, {OX + 14234.f, -13328.f}, {OX + 14375.f, -13297.f}, {OX + 14480.f, -13230.f},
			{OX + 14586.f, -13164.f}, {OX + 14629.f, -12980.f}, {OX + 14672.f, -12797.f}, {OX + 14863.f, -12746.f},
			{OX + 15055.f, -12695.f}, {OX + 15148.f, -12539.f}, {OX + 15156.f, -12367.f}, {OX + 15234.f, -12188.f},
			{OX + 15234.f, -12016.f}, {OX + 15141.f, -11906.f}, {OX + 15047.f, -11797.f}, {OX + 15039.f, -11703.f},
			{OX + 15117.f, -11562.f}, {OX + 15078.f, -11352.f}, {OX + 14914.f, -11285.f}, {OX + 14750.f, -11219.f},
			{OX + 14672.f, -11117.f}, {OX + 14594.f, -11016.f}, {OX + 14594.f, -10906.f}, {OX + 14492.f, -10852.f},
			{OX + 14378.f, -10724.f}, {OX + 14263.f, -10596.f}, {OX + 14148.f, -10469.f}, {OX + 14078.f, -10352.f},
			{OX + 14078.f, -10234.f}, {OX + 14008.f, -10137.f}, {OX + 13938.f, -10039.f}, {OX + 13901.f, -9877.f},
			{OX + 13935.f, -9776.f}, {OX + 14094.f, -9547.f}, {OX + 14098.f, -9422.f}, {OX + 14102.f, -9297.f},
			{OX + 14039.f, -9121.f}, {OX + 13977.f, -8945.f}, {OX + 13895.f, -8828.f}, {OX + 13812.f, -8711.f},
			{OX + 13789.f, -8617.f}, {OX + 13875.f, -8500.f}, {OX + 13961.f, -8383.f}, {OX + 13996.f, -8215.f},
			{OX + 14031.f, -8047.f}, {OX + 14211.f, -7949.f}, {OX + 14391.f, -7852.f}, {OX + 14480.f, -7688.f},
			{OX + 14570.f, -7523.f}, {OX + 14754.f, -7492.f}, {OX + 14938.f, -7461.f}, {OX + 15016.f, -7297.f},
			{OX + 15094.f, -7133.f}, {OX + 15270.f, -7121.f}, {OX + 15445.f, -7109.f}, {OX + 15602.f, -7051.f},
			{OX + 15758.f, -6992.f}, {OX + 15781.f, -6816.f}, {OX + 15781.f, -6664.f}, {OX + 15668.f, -6508.f},
			{OX + 15555.f, -6352.f}, {OX + 15604.f, -6198.f}, {OX + 15654.f, -6044.f}, {OX + 15703.f, -5891.f},
			{OX + 15680.f, -5781.f}, {OX + 15570.f, -5648.f}, {OX + 15633.f, -5473.f}, {OX + 15695.f, -5297.f},
			{OX + 15625.f, -5086.f}, {OX + 15555.f, -4875.f}, {OX + 15609.f, -4734.f}, {OX + 15664.f, -4594.f},
			{OX + 15539.f, -4457.f}, {OX + 15414.f, -4320.f}, {OX + 15422.f, -4125.f}, {OX + 15430.f, -3930.f},
			{OX + 15246.f, -3879.f}, {OX + 15127.f, -3801.f}, {OX + 14919.f, -3712.f}, {OX + 14827.f, -3470.f},
			{OX + 14833.f, -3349.f}, {OX + 14755.f, -3220.f}, {OX + 14781.f, -3023.f}, {OX + 14820.f, -2859.f},
			{OX + 14859.f, -2695.f}, {OX + 14987.f, -2583.f}, {OX + 14942.f, -2298.f}, {OX + 15094.f, -2211.f},
			{OX + 15332.f, -2074.f}, {OX + 15343.f, -1933.f}, {OX + 15426.f, -1621.f}, {OX + 15320.f, -1555.f},
			{OX + 15380.f, -1344.f}, {OX + 15440.f, -1133.f}, {OX + 15500.f, -922.f}, {OX + 15375.f, -730.f},
			{OX + 15250.f, -539.f}, {OX + 15285.f, -285.f}, {OX + 15005.f, -337.f}, {OX + 14992.f, -234.f},
			{OX + 15066.f, 6.f}, {OX + 15086.f, 117.f}, {OX + 15055.f, 320.f}, {OX + 15023.f, 523.f},
			{OX + 14961.f, 699.f}, {OX + 14898.f, 875.f}, {OX + 14708.f, 976.f}, {OX + 14898.f, 1211.f},
			{OX + 14838.f, 1279.f}, {OX + 14628.f, 1448.f}, {OX + 14441.f, 1543.f}, {OX + 14305.f, 1688.f},
			{OX + 14281.f, 1828.f}, {OX + 14258.f, 1969.f}, {OX + 14094.f, 2066.f}, {OX + 13930.f, 2164.f},
			{OX + 13844.f, 2398.f}, {OX + 13781.f, 2586.f}, {OX + 13688.f, 2723.f}, {OX + 13594.f, 2859.f},
			{OX + 13582.f, 2935.f}, {OX + 13625.f, 3141.f}, {OX + 13504.f, 3238.f}, {OX + 13383.f, 3336.f},
			{OX + 13266.f, 3531.f}, {OX + 13148.f, 3727.f}, {OX + 13031.f, 3922.f}, {OX + 13070.f, 4117.f},
			{OX + 13109.f, 4312.f}, {OX + 12992.f, 4430.f}, {OX + 12875.f, 4547.f}, {OX + 12988.f, 4684.f},
			{OX + 13199.f, 4860.f}, {OX + 13000.f, 4957.f}, {OX + 12995.f, 5054.f}, {OX + 12914.f, 5195.f},
			{OX + 12828.f, 5391.f}, {OX + 12836.f, 5484.f}, {OX + 12738.f, 5602.f}, {OX + 12746.f, 5719.f},
			{OX + 12617.f, 5848.f}, {OX + 12594.f, 5977.f}, {OX + 12706.f, 6117.f}, {OX + 12818.f, 6258.f},
			{OX + 12917.f, 6430.f}, {OX + 13102.f, 6469.f}, {OX + 13205.f, 6580.f}, {OX + 13201.f, 6687.f},
			{OX + 13109.f, 6797.f}, {OX + 12973.f, 7004.f}, {OX + 12852.f, 7188.f}, {OX + 12828.f, 7383.f},
			{OX + 12756.f, 7627.f}, {OX + 12841.f, 7753.f}, {OX + 12878.f, 7927.f}, {OX + 12914.f, 8102.f},
			{OX + 13031.f, 8203.f}, {OX + 13012.f, 8359.f}, {OX + 12992.f, 8516.f}, {OX + 13078.f, 8617.f},
			{OX + 13164.f, 8719.f}, {OX + 13141.f, 8906.f}, {OX + 13070.f, 9039.f}, {OX + 13203.f, 9238.f},
			{OX + 13320.f, 9367.f}, {OX + 13465.f, 9441.f}, {OX + 13609.f, 9516.f}, {OX + 13660.f, 9707.f},
			{OX + 13711.f, 9898.f}, {OX + 13875.f, 10004.f}, {OX + 14039.f, 10109.f}, {OX + 13984.f, 10273.f},
			{OX + 13984.f, 10445.f}, {OX + 14148.f, 10590.f}, {OX + 14312.f, 10734.f}, {OX + 14281.f, 10898.f},
			{OX + 14352.f, 11016.f}, {OX + 14422.f, 11133.f}, {OX + 14562.f, 11203.f}, {OX + 14703.f, 11273.f},
			{OX + 14648.f, 11531.f}, {OX + 14570.f, 11727.f}, {OX + 14594.f, 11875.f}, {OX + 14699.f, 11977.f},
			{OX + 14773.f, 12065.f}, {OX + 14988.f, 11978.f}, {OX + 14992.f, 12070.f}, {OX + 14977.f, 12242.f},
			{OX + 14777.f, 12371.f}, {OX + 14481.f, 12460.f}, {OX + 14551.f, 12656.f}, {OX + 14550.f, 12877.f},
			{OX + 14387.f, 12980.f}, {OX + 14488.f, 13108.f}, {OX + 14207.f, 13219.f}, {OX + 14010.f, 13257.f},
			{OX + 13927.f, 13461.f}, {OX + 13831.f, 13633.f}, {OX + 13734.f, 13805.f}, {OX + 13625.f, 13871.f},
			{OX + 13516.f, 13938.f}, {OX + 13344.f, 13945.f}, {OX + 13242.f, 14109.f}, {OX + 13141.f, 14273.f},
			{OX + 12969.f, 14285.f}, {OX + 12797.f, 14297.f}, {OX + 12660.f, 14422.f}, {OX + 12523.f, 14547.f},
			{OX + 12348.f, 14578.f}, {OX + 12172.f, 14609.f}, {OX + 12094.f, 14793.f}, {OX + 12113.f, 15017.f},
			{OX + 11816.f, 14992.f}, {OX + 11599.f, 14957.f}, {OX + 11578.f, 15070.f}, {OX + 11492.f, 15156.f},
			{OX + 11371.f, 15215.f}, {OX + 11315.f, 15385.f}, {OX + 11185.f, 15482.f}, {OX + 11055.f, 15578.f},
			{OX + 10901.f, 15664.f}, {OX + 10747.f, 15750.f}, {OX + 10554.f, 15739.f}, {OX + 10523.f, 15953.f},
			{OX + 10453.f, 16070.f}, {OX + 10277.f, 16137.f}, {OX + 10062.f, 16300.f}, {OX + 9953.f, 16207.f},
			{OX + 9832.f, 16146.f}, {OX + 9631.f, 16311.f}, {OX + 9555.f, 16312.f}, {OX + 9375.f, 16258.f},
			{OX + 9242.f, 16156.f}, {OX + 9097.f, 16098.f}, {OX + 8875.f, 16237.f}, {OX + 8727.f, 16302.f},
			{OX + 8578.f, 16367.f}, {OX + 8406.f, 16238.f}, {OX + 8234.f, 16109.f}, {OX + 8031.f, 16031.f},
			{OX + 7773.f, 16016.f}, {OX + 7570.f, 16070.f}, {OX + 7469.f, 15977.f}, {OX + 7367.f, 15883.f},
			{OX + 7227.f, 15836.f}, {OX + 7090.f, 15742.f}, {OX + 6953.f, 15648.f}, {OX + 6812.f, 15598.f},
			{OX + 6672.f, 15547.f}, {OX + 6523.f, 15570.f}, {OX + 6422.f, 15637.f}, {OX + 6320.f, 15703.f},
			{OX + 6172.f, 15680.f}, {OX + 6070.f, 15613.f}, {OX + 5969.f, 15547.f}, {OX + 5820.f, 15570.f},
			{OX + 5719.f, 15637.f}, {OX + 5617.f, 15703.f}, {OX + 5469.f, 15680.f}, {OX + 5367.f, 15613.f},
			{OX + 5266.f, 15547.f}, {OX + 5117.f, 15570.f}, {OX + 5016.f, 15637.f}, {OX + 4914.f, 15703.f},
			{OX + 4766.f, 15680.f}, {OX + 4664.f, 15613.f}, {OX + 4562.f, 15547.f}, {OX + 4414.f, 15570.f},
			{OX + 4312.f, 15637.f}, {OX + 4211.f, 15703.f}, {OX + 4062.f, 15680.f}, {OX + 3961.f, 15613.f},
			{OX + 3859.f, 15547.f}, {OX + 3672.f, 15570.f}, {OX + 3539.f, 15680.f}, {OX + 3402.f, 15547.f},
			{OX + 3266.f, 15414.f},
		};
		// ── 10 个门（下标对应上面的控制点）把 336 段路线分成 10 个赛段：SS1..SS10 ──
		Endurance.GateControls = { 28, 82, 116, 147, 175, 208, 245, 271, 299, 336 };
		Endurance.StageNames = {
			TEXT("SS1 · SHARM REVERSE LAUNCH"),
			TEXT("SS2 · COASTAL WADI"),
			TEXT("SS3 · DUNE CLIMB"),
			TEXT("SS4 · MOUNTAIN SPINE"),
			TEXT("SS5 · SALT CROSSING"),
			TEXT("SS6 · PLATEAU RUN"),
			TEXT("SS7 · CANYON DESCENT"),
			TEXT("SS8 · NORTHERN ERG"),
			TEXT("SS9 · COASTAL PLAIN"),
			TEXT("SS10 · GULF COAST FINISH")
		};
		E.Add(Endurance);

		// 赛事 4：西奈冲刺杯（40km 地图短程 4 赛段，正午，目标 620/690/770 秒）
		FFuelEventDef Sprint;
		Sprint.Name = TEXT("SINAI SPRINT CUP");
		Sprint.Subtitle = TEXT("SHARM  //  SALT BASIN  //  4 STAGES");
		Sprint.Description = TEXT("Short, sharp desert sprint: four flat-out stages from the Sharm hinterland through the southern dunes and mountain cut to the salt flats.");
		Sprint.Weather = EFuelWeather::Clear;
		Sprint.WeatherName = TEXT("MIDDAY HEAT");
		Sprint.Laps = 1;
		Sprint.bOpen = true;
		Sprint.GateRadiusCm = 3600.f;
		Sprint.ParGold = 620.f;
		Sprint.ParSilver = 690.f;
		Sprint.ParBronze = 770.f;
		Sprint.RewardGold = 3200.f;
		Sprint.Accent = FLinearColor(0.95f, 0.78f, 0.12f);
		Sprint.ControlMeters = {
			{OX + 13800.f, 18750.f}, {OX + 13797.f, 18516.f}, {OX + 13859.f, 18383.f}, {OX + 13766.f, 18238.f},
			{OX + 13672.f, 18094.f}, {OX + 13676.f, 17973.f}, {OX + 13680.f, 17852.f}, {OX + 13766.f, 17719.f},
			{OX + 13707.f, 17543.f}, {OX + 13648.f, 17367.f}, {OX + 13707.f, 17172.f}, {OX + 13766.f, 16977.f},
			{OX + 13703.f, 16801.f}, {OX + 13641.f, 16625.f}, {OX + 13625.f, 16406.f}, {OX + 13543.f, 16289.f},
			{OX + 13356.f, 16172.f}, {OX + 13406.f, 15969.f}, {OX + 13332.f, 15848.f}, {OX + 13258.f, 15727.f},
			{OX + 13250.f, 15551.f}, {OX + 13242.f, 15375.f}, {OX + 13086.f, 15203.f}, {OX + 12867.f, 15109.f},
			{OX + 12793.f, 14969.f}, {OX + 12719.f, 14828.f}, {OX + 12520.f, 14703.f}, {OX + 12367.f, 14617.f},
			{OX + 12297.f, 14430.f}, {OX + 12227.f, 14242.f}, {OX + 12043.f, 14211.f}, {OX + 11859.f, 14180.f},
			{OX + 11723.f, 14055.f}, {OX + 11586.f, 13930.f}, {OX + 11391.f, 13883.f}, {OX + 11195.f, 13836.f},
			{OX + 11113.f, 13668.f}, {OX + 10957.f, 13574.f}, {OX + 10785.f, 13512.f}, {OX + 10657.f, 13261.f},
			{OX + 10722.f, 13238.f}, {OX + 10586.f, 12953.f}, {OX + 10441.f, 12855.f}, {OX + 10297.f, 12758.f},
			{OX + 10227.f, 12562.f}, {OX + 10156.f, 12367.f}, {OX + 9973.f, 12301.f}, {OX + 9789.f, 12234.f},
			{OX + 9730.f, 12047.f}, {OX + 9672.f, 11859.f}, {OX + 9562.f, 11793.f}, {OX + 9453.f, 11727.f},
			{OX + 9281.f, 11719.f}, {OX + 9238.f, 11516.f}, {OX + 9195.f, 11312.f}, {OX + 8988.f, 11199.f},
			{OX + 8781.f, 11086.f}, {OX + 8695.f, 10977.f}, {OX + 8672.f, 10805.f}, {OX + 8516.f, 10703.f},
			{OX + 8391.f, 10703.f}, {OX + 8266.f, 10703.f}, {OX + 8141.f, 10559.f}, {OX + 8016.f, 10414.f},
			{OX + 7832.f, 10254.f}, {OX + 7680.f, 10141.f}, {OX + 7469.f, 10227.f}, {OX + 7298.f, 10409.f},
			{OX + 7172.f, 10197.f}, {OX + 7031.f, 10211.f}, {OX + 6906.f, 10078.f}, {OX + 6746.f, 10078.f},
			{OX + 6586.f, 10078.f}, {OX + 6469.f, 9961.f}, {OX + 6445.f, 9836.f}, {OX + 6422.f, 9711.f},
			{OX + 6250.f, 9652.f}, {OX + 6078.f, 9594.f}, {OX + 6008.f, 9375.f}, {OX + 5910.f, 9285.f},
			{OX + 5812.f, 9195.f}, {OX + 5652.f, 9152.f}, {OX + 5492.f, 9109.f}, {OX + 5461.f, 8906.f},
			{OX + 5359.f, 8734.f}, {OX + 5184.f, 8715.f}, {OX + 5008.f, 8695.f}, {OX + 4859.f, 8635.f},
			{OX + 4711.f, 8576.f}, {OX + 4562.f, 8516.f}, {OX + 4402.f, 8547.f}, {OX + 4242.f, 8578.f},
			{OX + 4086.f, 8477.f}, {OX + 4035.f, 8355.f}, {OX + 3984.f, 8234.f}, {OX + 4059.f, 8039.f},
			{OX + 4133.f, 7844.f}, {OX + 4031.f, 7703.f}, {OX + 3930.f, 7562.f}, {OX + 3969.f, 7367.f},
			{OX + 4008.f, 7172.f}, {OX + 3836.f, 7023.f}, {OX + 3695.f, 6938.f}, {OX + 3645.f, 6762.f},
			{OX + 3594.f, 6586.f}, {OX + 3410.f, 6508.f}, {OX + 3227.f, 6430.f}, {OX + 3164.f, 6254.f},
			{OX + 3102.f, 6078.f}, {OX + 2910.f, 6000.f}, {OX + 2719.f, 5922.f}, {OX + 2668.f, 5758.f},
			{OX + 2617.f, 5594.f}, {OX + 2609.f, 5430.f}, {OX + 2535.f, 5289.f}, {OX + 2461.f, 5148.f},
			{OX + 2527.f, 4988.f}, {OX + 2594.f, 4828.f}, {OX + 2500.f, 4711.f}, {OX + 2289.f, 4625.f},
			{OX + 2277.f, 4414.f}, {OX + 2266.f, 4203.f}, {OX + 2141.f, 4066.f}, {OX + 2016.f, 3930.f},
			{OX + 2078.f, 3699.f}, {OX + 2141.f, 3469.f}, {OX + 2070.f, 3328.f}, {OX + 2000.f, 3188.f},
			{OX + 2008.f, 2992.f}, {OX + 2016.f, 2797.f}, {OX + 1863.f, 2625.f}, {OX + 1742.f, 2523.f},
		};
		// ── 4 个门（下标对应上面的控制点）把 131 段路线分成 4 个赛段：SS1..SS4 ──
		Sprint.GateControls = { 25, 63, 91, 131 };
		Sprint.StageNames = {
			TEXT("SS1 · SHARM SPRINT"),
			TEXT("SS2 · DUNE SLALOM"),
			TEXT("SS3 · MOUNTAIN CUT"),
			TEXT("SS4 · SALT FLAT SPRINT")
		};
		E.Add(Sprint);

		// 赛事 5：喀新风突袭（40km 地图 8 赛段沙尘暴路线，目标 1180/1300/1450 秒）
		FFuelEventDef Khamsin;
		Khamsin.Name = TEXT("KHAMSIN RUSH");
		Khamsin.Subtitle = TEXT("NORTH RIM  //  SOUTH DUNES  //  8 STAGES");
		Khamsin.Description = TEXT("Sandstorm raid along the northern rim and eastern mountains into the southern dune maze. Low visibility, drifting sand and a different route every stage.");
		Khamsin.Weather = EFuelWeather::Sandstorm;
		Khamsin.WeatherName = TEXT("KHAMSIN");
		Khamsin.Laps = 1;
		Khamsin.bOpen = true;
		Khamsin.GateRadiusCm = 3600.f;
		Khamsin.ParGold = 1180.f;
		Khamsin.ParSilver = 1300.f;
		Khamsin.ParBronze = 1450.f;
		Khamsin.RewardGold = 4500.f;
		Khamsin.Accent = FLinearColor(0.85f, 0.48f, 0.20f);
		Khamsin.ControlMeters = {
			{OX + -2350.f, 16050.f}, {OX + -2148.f, 16055.f}, {OX + -2031.f, 16094.f}, {OX + -1914.f, 16133.f},
			{OX + -1789.f, 16059.f}, {OX + -1664.f, 15984.f}, {OX + -1562.f, 15977.f}, {OX + -1406.f, 16055.f},
			{OX + -1250.f, 16133.f}, {OX + -1125.f, 16059.f}, {OX + -1000.f, 15984.f}, {OX + -891.f, 16066.f},
			{OX + -781.f, 16148.f}, {OX + -586.f, 16172.f}, {OX + -461.f, 16098.f}, {OX + -336.f, 16023.f},
			{OX + -234.f, 16016.f}, {OX + -78.f, 16094.f}, {OX + 78.f, 16172.f}, {OX + 203.f, 16098.f},
			{OX + 328.f, 16023.f}, {OX + 477.f, 16098.f}, {OX + 625.f, 16172.f}, {OX + 859.f, 16152.f},
			{OX + 1094.f, 16133.f}, {OX + 1263.f, 16159.f}, {OX + 1432.f, 16185.f}, {OX + 1602.f, 16211.f},
			{OX + 1836.f, 16172.f}, {OX + 1957.f, 16180.f}, {OX + 2078.f, 16188.f}, {OX + 2180.f, 16266.f},
			{OX + 2281.f, 16344.f}, {OX + 2457.f, 16371.f}, {OX + 2633.f, 16398.f}, {OX + 2766.f, 16539.f},
			{OX + 2898.f, 16680.f}, {OX + 3113.f, 16773.f}, {OX + 3180.f, 16719.f}, {OX + 3230.f, 16836.f},
			{OX + 3281.f, 16953.f}, {OX + 3375.f, 17047.f}, {OX + 3594.f, 17078.f}, {OX + 3703.f, 17141.f},
			{OX + 3797.f, 17344.f}, {OX + 3922.f, 17477.f}, {OX + 4180.f, 17492.f}, {OX + 4344.f, 17422.f},
			{OX + 4484.f, 17500.f}, {OX + 4625.f, 17578.f}, {OX + 4816.f, 17500.f}, {OX + 5008.f, 17422.f},
			{OX + 5137.f, 17496.f}, {OX + 5266.f, 17570.f}, {OX + 5359.f, 17578.f}, {OX + 5480.f, 17504.f},
			{OX + 5602.f, 17430.f}, {OX + 5781.f, 17555.f}, {OX + 5953.f, 17578.f}, {OX + 6129.f, 17504.f},
			{OX + 6305.f, 17430.f}, {OX + 6461.f, 17496.f}, {OX + 6617.f, 17562.f}, {OX + 6734.f, 17465.f},
			{OX + 6852.f, 17367.f}, {OX + 7000.f, 17344.f}, {OX + 7148.f, 17320.f}, {OX + 7332.f, 17207.f},
			{OX + 7516.f, 17094.f}, {OX + 7672.f, 17152.f}, {OX + 7893.f, 17238.f}, {OX + 7957.f, 17141.f},
			{OX + 8086.f, 17070.f}, {OX + 8180.f, 17070.f}, {OX + 8336.f, 17145.f}, {OX + 8492.f, 17219.f},
			{OX + 8668.f, 17156.f}, {OX + 8844.f, 17094.f}, {OX + 9023.f, 17148.f}, {OX + 9195.f, 17148.f},
			{OX + 9375.f, 17051.f}, {OX + 9508.f, 16961.f}, {OX + 9555.f, 16758.f}, {OX + 9664.f, 16625.f},
			{OX + 9844.f, 16562.f}, {OX + 9976.f, 16489.f}, {OX + 10203.f, 16430.f}, {OX + 10320.f, 16305.f},
			{OX + 10441.f, 16277.f}, {OX + 10562.f, 16250.f}, {OX + 10742.f, 16141.f}, {OX + 10875.f, 16133.f},
			{OX + 11012.f, 16227.f}, {OX + 11099.f, 16271.f}, {OX + 11250.f, 16258.f}, {OX + 11461.f, 16216.f},
			{OX + 11672.f, 16174.f}, {OX + 11883.f, 16133.f}, {OX + 12031.f, 16148.f}, {OX + 12164.f, 16227.f},
			{OX + 12266.f, 16219.f}, {OX + 12477.f, 16109.f}, {OX + 12688.f, 16180.f}, {OX + 12898.f, 16250.f},
			{OX + 13125.f, 16227.f}, {OX + 13289.f, 16125.f}, {OX + 13453.f, 16023.f}, {OX + 13687.f, 15929.f},
			{OX + 13727.f, 15914.f}, {OX + 13859.f, 15738.f}, {OX + 13992.f, 15562.f}, {OX + 14133.f, 15527.f},
			{OX + 14273.f, 15492.f}, {OX + 14344.f, 15312.f}, {OX + 14469.f, 15180.f}, {OX + 14648.f, 15047.f},
			{OX + 14785.f, 15027.f}, {OX + 14922.f, 15008.f}, {OX + 15031.f, 14922.f}, {OX + 15078.f, 14805.f},
			{OX + 15066.f, 14570.f}, {OX + 15055.f, 14336.f}, {OX + 15152.f, 14160.f}, {OX + 15250.f, 13984.f},
			{OX + 15328.f, 13914.f}, {OX + 15398.f, 13711.f}, {OX + 15512.f, 13555.f}, {OX + 15625.f, 13398.f},
			{OX + 15750.f, 13320.f}, {OX + 15910.f, 13387.f}, {OX + 16070.f, 13453.f}, {OX + 16230.f, 13322.f},
			{OX + 16391.f, 13191.f}, {OX + 16551.f, 13061.f}, {OX + 16711.f, 12930.f}, {OX + 16758.f, 12812.f},
			{OX + 16742.f, 12574.f}, {OX + 16727.f, 12336.f}, {OX + 16828.f, 12215.f}, {OX + 16917.f, 12126.f},
			{OX + 16898.f, 11895.f}, {OX + 16844.f, 11742.f}, {OX + 16621.f, 11699.f}, {OX + 16398.f, 11656.f},
			{OX + 16324.f, 11492.f}, {OX + 16250.f, 11328.f}, {OX + 16289.f, 11184.f}, {OX + 16328.f, 11039.f},
			{OX + 16305.f, 10820.f}, {OX + 16234.f, 10688.f}, {OX + 16289.f, 10508.f}, {OX + 16270.f, 10332.f},
			{OX + 16250.f, 10156.f}, {OX + 16223.f, 9887.f}, {OX + 16344.f, 9766.f}, {OX + 16453.f, 9582.f},
			{OX + 16562.f, 9398.f}, {OX + 16500.f, 9219.f}, {OX + 16496.f, 9109.f}, {OX + 16414.f, 8801.f},
			{OX + 16326.f, 8724.f}, {OX + 16237.f, 8542.f}, {OX + 16148.f, 8359.f}, {OX + 16039.f, 8223.f},
			{OX + 15930.f, 8086.f}, {OX + 15898.f, 7875.f}, {OX + 15785.f, 7805.f}, {OX + 15672.f, 7734.f},
			{OX + 15566.f, 7539.f}, {OX + 15461.f, 7344.f}, {OX + 15347.f, 7233.f}, {OX + 15394.f, 7108.f},
			{OX + 15305.f, 6984.f}, {OX + 15188.f, 6980.f}, {OX + 15219.f, 6742.f}, {OX + 15430.f, 6738.f},
			{OX + 15641.f, 6734.f}, {OX + 15703.f, 6523.f}, {OX + 15700.f, 6431.f}, {OX + 15883.f, 6418.f},
			{OX + 16117.f, 6297.f}, {OX + 16203.f, 6438.f}, {OX + 16289.f, 6578.f}, {OX + 16473.f, 6629.f},
			{OX + 16656.f, 6680.f}, {OX + 16758.f, 6828.f}, {OX + 16930.f, 6938.f}, {OX + 17021.f, 6711.f},
			{OX + 17081.f, 6492.f}, {OX + 17141.f, 6273.f}, {OX + 17148.f, 6055.f}, {OX + 17094.f, 5922.f},
			{OX + 17246.f, 5770.f}, {OX + 17398.f, 5617.f}, {OX + 17422.f, 5430.f}, {OX + 17375.f, 5320.f},
			{OX + 17250.f, 5211.f}, {OX + 17125.f, 5032.f}, {OX + 17164.f, 5031.f}, {OX + 17168.f, 4891.f},
			{OX + 17172.f, 4750.f}, {OX + 17082.f, 4559.f}, {OX + 16992.f, 4367.f}, {OX + 16992.f, 4207.f},
			{OX + 16992.f, 4047.f}, {OX + 16836.f, 3891.f}, {OX + 16664.f, 3867.f}, {OX + 16547.f, 3672.f},
			{OX + 16523.f, 3539.f}, {OX + 16367.f, 3492.f}, {OX + 16195.f, 3367.f}, {OX + 16222.f, 3316.f},
			{OX + 16007.f, 3096.f}, {OX + 15930.f, 2977.f}, {OX + 15727.f, 2930.f}, {OX + 15617.f, 3000.f},
			{OX + 15508.f, 3070.f}, {OX + 15312.f, 3070.f}, {OX + 15227.f, 3164.f}, {OX + 15181.f, 3161.f},
			{OX + 14922.f, 3188.f}, {OX + 14805.f, 3172.f}, {OX + 14785.f, 3337.f}, {OX + 14543.f, 3328.f},
			{OX + 14398.f, 3359.f}, {OX + 14289.f, 3477.f}, {OX + 14203.f, 3628.f}, {OX + 14157.f, 3876.f},
			{OX + 14066.f, 3930.f}, {OX + 14062.f, 3828.f}, {OX + 14035.f, 3711.f}, {OX + 14040.f, 3607.f},
			{OX + 14035.f, 3477.f}, {OX + 14062.f, 3359.f}, {OX + 14039.f, 3234.f}, {OX + 13932.f, 3057.f},
			{OX + 13826.f, 2880.f}, {OX + 13719.f, 2703.f}, {OX + 13523.f, 2633.f}, {OX + 13444.f, 2405.f},
			{OX + 13203.f, 2414.f}, {OX + 13078.f, 2305.f}, {OX + 13008.f, 2094.f}, {OX + 13076.f, 2027.f},
			{OX + 13092.f, 1701.f}, {OX + 13199.f, 1602.f}, {OX + 13035.f, 1484.f}, {OX + 12977.f, 1367.f},
			{OX + 12953.f, 1242.f}, {OX + 12930.f, 1117.f}, {OX + 12812.f, 973.f}, {OX + 12695.f, 723.f},
			{OX + 12539.f, 723.f}, {OX + 12383.f, 617.f}, {OX + 12383.f, 426.f}, {OX + 12383.f, 234.f},
			{OX + 12441.f, 102.f}, {OX + 12500.f, -31.f}, {OX + 12422.f, -227.f}, {OX + 12547.f, -391.f},
			{OX + 12570.f, -508.f}, {OX + 12448.f, -651.f}, {OX + 12326.f, -794.f}, {OX + 12203.f, -938.f},
			{OX + 12271.f, -1243.f}, {OX + 12286.f, -1380.f}, {OX + 12315.f, -1549.f}, {OX + 12344.f, -1719.f},
			{OX + 12312.f, -1852.f}, {OX + 12211.f, -1992.f}, {OX + 12035.f, -2136.f}, {OX + 12039.f, -2047.f},
			{OX + 11914.f, -2160.f}, {OX + 11820.f, -2266.f}, {OX + 11797.f, -2422.f}, {OX + 11828.f, -2539.f},
			{OX + 11930.f, -2672.f}, {OX + 11922.f, -2848.f}, {OX + 11914.f, -3023.f}, {OX + 12070.f, -3188.f},
			{OX + 12203.f, -3242.f}, {OX + 12297.f, -3313.f}, {OX + 12242.f, -3531.f}, {OX + 12320.f, -3641.f},
			{OX + 12398.f, -3750.f}, {OX + 12355.f, -3953.f}, {OX + 12312.f, -4156.f}, {OX + 12367.f, -4367.f},
			{OX + 12422.f, -4578.f}, {OX + 12336.f, -4699.f}, {OX + 12250.f, -4820.f}, {OX + 12281.f, -5039.f},
			{OX + 12359.f, -5172.f}, {OX + 12277.f, -5309.f}, {OX + 12195.f, -5445.f}, {OX + 12250.f, -5621.f},
			{OX + 12305.f, -5797.f}, {OX + 12238.f, -5953.f}, {OX + 12172.f, -6109.f}, {OX + 12199.f, -6285.f},
			{OX + 12227.f, -6461.f}, {OX + 12152.f, -6617.f}, {OX + 12078.f, -6773.f}, {OX + 12152.f, -6949.f},
			{OX + 12227.f, -7125.f}, {OX + 12113.f, -7281.f}, {OX + 12000.f, -7438.f},
		};
		// ── 8 个门（下标对应上面的控制点）把 306 段路线分成 8 个赛段：SS1..SS8 ──
		Khamsin.GateControls = { 45, 79, 114, 139, 186, 228, 271, 306 };
		Khamsin.StageNames = {
			TEXT("SS1 · KHAMSIN COAST"),
			TEXT("SS2 · NORTH RIM"),
			TEXT("SS3 · CANYON GATE"),
			TEXT("SS4 · EASTERN WADI"),
			TEXT("SS5 · SALT RUN"),
			TEXT("SS6 · PASS CROSSING"),
			TEXT("SS7 · RED SLOPE"),
			TEXT("SS8 · DUNE MAZE FINISH")
		};
		E.Add(Khamsin);

		return E;
	}

// ----------------------------------------------------------------------------
// 函数：BuildVehicles
// 作用：构建 3 台可选车辆的静态规格表（首次调用 FFuelVehicles::All() 时执行一次）。
//   [0] DUNE REAPER     Baja 奖杯卡车（1450kg，极速 300km/h，加速最强，抓地 1.04）
//   [1] RIDGE BREAKER   拉力突袭 4x4（1750kg，极速 303km/h，抓地最好 1.12，操控偏稳）
//   [2] SAND VIPER      中置引擎沙丘越野车（1050kg，极速 297km/h，操控最灵活 1.14，氮气最强）
// 说明：包含质量、引擎/氮气加速度、极速(m/s)、操控、抓地、悬挂、几何尺寸、转动惯量，
//       以及 UI 星级文本、4 种涂装颜色（Colors）与颜色名（ColorNames）。
// ----------------------------------------------------------------------------
inline 	TArray<FVehicleSpec> BuildVehicles()
	{
		TArray<FVehicleSpec> V;

		// ── 车辆 0：DUNE REAPER（Baja 奖杯卡车：重、动力强、极速 300km/h、4 色涂装）──
		FVehicleSpec Dune;
		Dune.Name = TEXT("DUNE REAPER");
		Dune.ClassLabel = TEXT("BAJA TROPHY TRUCK");
		Dune.Tagline = TEXT("Long-travel suspension. V8 muscle. Born for the dunes.");
		Dune.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_DuneReaper.SM_DuneReaper");
		Dune.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Dune.SM_Wheel_Dune");
		Dune.Mass = 1450.f; Dune.EngineAccel = 11.3f; Dune.BoostAccel = 7.4f; Dune.TopSpeed = 83.4f; // P23: 300 km/h
		// ── P33 降弹跳：弹簧刚度全线调软（Dune 47000→29000 / Ridge 56000→34000 / Viper 37000→23000 N/m）——
		//    静态下沉从 ~7.5cm（18% 行程）增到 ~12cm（~28% 行程），垂向自振频率从 1.8Hz 降到 ~1.42Hz，
		//    阻尼比随刚度下降自然升高（压缩 ~0.77、回弹 ~1.1），碎石/沙丘坎不再把车顶飞 ──
		Dune.Handling = 1.0f; Dune.Grip = 1.04f; Dune.SpringK = 29000.f; Dune.SpringC = 5000.f;
		Dune.RestLength = 0.43f; Dune.WheelRadius = 0.46f; Dune.FrontAxle = 1.55f; Dune.RearAxle = -1.50f; Dune.TrackHalf = 0.92f;
		Dune.BoostCapacity = 100.f; Dune.RollInertia = 1900.f; Dune.PitchInertia = 3200.f; Dune.YawInertia = 2400.f;
		Dune.StatAccel = TEXT("8.8"); Dune.StatSpeed = TEXT("300"); Dune.StatGrip = TEXT("8.6"); Dune.StatHandling = TEXT("8.4");
		// ── P72 色板扩充：前 4 色对应烘焙图集 BC_0..3；后 4 色为自定义车漆（参数化材质兜底，不依赖烘焙图集）──
		Dune.Colors = { FLinearColor(1.0f, 0.19f, 0.018f), FLinearColor(0.015f, 0.48f, 0.72f), FLinearColor(0.42f, 0.86f, 0.045f), FLinearColor(0.76f, 0.79f, 0.84f),
			FLinearColor(0.10f, 0.24f, 0.62f), FLinearColor(0.55f, 0.16f, 0.55f), FLinearColor(0.82f, 0.55f, 0.10f), FLinearColor(0.16f, 0.30f, 0.20f) };
		Dune.ColorNames = { TEXT("SOLAR ORANGE"), TEXT("ION CYAN"), TEXT("ACID LIME"), TEXT("GHOST WHITE"),
			TEXT("RALLY NAVY"), TEXT("PLUM VIOLET"), TEXT("DESERT GOLD"), TEXT("OLIVE BRONZE") };
		V.Add(Dune);

		// ── 车辆 1：RIDGE BREAKER（拉力 4x4：最重最稳、抓地最高、极速 303km/h）──
		FVehicleSpec Ridge;
		Ridge.Name = TEXT("RIDGE BREAKER");
		Ridge.ClassLabel = TEXT("RALLY RAID 4X4");
		Ridge.Tagline = TEXT("Twin-turbo power, iron-clad stability, unstoppable pace.");
		Ridge.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_RidgeBreaker.SM_RidgeBreaker");
		Ridge.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Ridge.SM_Wheel_Ridge");
		Ridge.Mass = 1750.f; Ridge.EngineAccel = 10.2f; Ridge.BoostAccel = 6.8f; Ridge.TopSpeed = 84.2f; // P23: 303 km/h
		Ridge.Handling = 0.88f; Ridge.Grip = 1.12f; Ridge.SpringK = 34000.f; Ridge.SpringC = 5600.f;
		Ridge.RestLength = 0.47f; Ridge.WheelRadius = 0.50f; Ridge.FrontAxle = 1.62f; Ridge.RearAxle = -1.58f; Ridge.TrackHalf = 0.98f;
		Ridge.BoostCapacity = 110.f; Ridge.RollInertia = 2500.f; Ridge.PitchInertia = 3900.f; Ridge.YawInertia = 2900.f;
		Ridge.StatAccel = TEXT("7.9"); Ridge.StatSpeed = TEXT("303"); Ridge.StatGrip = TEXT("9.3"); Ridge.StatHandling = TEXT("7.7");
		// ── P72 色板扩充：前 4 色对应烘焙图集 BC_0..3；后 4 色为自定义车漆（参数化材质兜底）──
		Ridge.Colors = { FLinearColor(0.55f, 0.025f, 0.018f), FLinearColor(0.02f, 0.13f, 0.62f), FLinearColor(0.045f, 0.05f, 0.06f), FLinearColor(0.62f, 0.37f, 0.14f),
			FLinearColor(0.12f, 0.38f, 0.34f), FLinearColor(0.72f, 0.72f, 0.70f), FLinearColor(0.36f, 0.18f, 0.08f), FLinearColor(0.30f, 0.30f, 0.36f) };
		Ridge.ColorNames = { TEXT("HEMATITE RED"), TEXT("COBALT STRIKE"), TEXT("OBSIDIAN"), TEXT("SANDSTORM YELLOW"),
			TEXT("FOREST TEAL"), TEXT("STONE SILVER"), TEXT("RUST BROWN"), TEXT("SLATE GRAPHITE") };
		V.Add(Ridge);

		// ── 车辆 2：SAND VIPER（轻量沙丘越野车：最轻、操控最灵活、氮气容量最小但加速最强）──
		FVehicleSpec Viper;
		Viper.Name = TEXT("SAND VIPER");
		Viper.ClassLabel = TEXT("MID-ENGINE DUNE BUGGY");
		Viper.Tagline = TEXT("Featherweight frame, razor turn-in, brutal boost surge.");
		Viper.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_SandViper.SM_SandViper");
		Viper.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Viper.SM_Wheel_Viper");
		Viper.Mass = 1050.f; Viper.EngineAccel = 12.8f; Viper.BoostAccel = 8.5f; Viper.TopSpeed = 82.6f; // P23: 297 km/h
		Viper.Handling = 1.14f; Viper.Grip = 0.98f; Viper.SpringK = 23000.f; Viper.SpringC = 3900.f;
		Viper.RestLength = 0.40f; Viper.WheelRadius = 0.44f; Viper.FrontAxle = 1.35f; Viper.RearAxle = -1.30f; Viper.TrackHalf = 0.86f;
		Viper.BoostCapacity = 88.f; Viper.RollInertia = 1300.f; Viper.PitchInertia = 2100.f; Viper.YawInertia = 1600.f;
		Viper.StatAccel = TEXT("9.6"); Viper.StatSpeed = TEXT("297"); Viper.StatGrip = TEXT("8.2"); Viper.StatHandling = TEXT("9.5");
		// ── P72 色板扩充：前 4 色对应烘焙图集 BC_0..3；后 4 色为自定义车漆（参数化材质兜底）──
		Viper.Colors = { FLinearColor(0.95f, 0.62f, 0.015f), FLinearColor(0.66f, 0.035f, 0.36f), FLinearColor(0.025f, 0.46f, 0.34f), FLinearColor(0.72f, 0.75f, 0.80f),
			FLinearColor(0.16f, 0.16f, 0.20f), FLinearColor(0.48f, 0.10f, 0.10f), FLinearColor(0.20f, 0.42f, 0.62f), FLinearColor(0.50f, 0.42f, 0.18f) };
		Viper.ColorNames = { TEXT("SIGNAL YELLOW"), TEXT("PLASMA MAGENTA"), TEXT("TOXIC TEAL"), TEXT("WHITEOUT WHITE"),
			TEXT("MIDNIGHT BLUE"), TEXT("RACING CRIMSON"), TEXT("GLACIER CYAN"), TEXT("BRONZE SAND") };
		V.Add(Viper);

		// ═══════════════════════════════════════════════════════════════════════════════════════════════
		// P86：接入 RawAssets/VehiclePack 的 5 台 Grab3D CC0 车辆（由 Tools/blender_normalize_vehiclepack.py
		//   旋转车头 +X、轴距中点/轮心平面为网格原点后重新导入 /Game/FuelRace/Vehicles/Pack/<Short>/）。
		//   物理尺寸（轴距半长/轮半径/半轮距）取归一化后的实测值；贴图为每车一套 T_Pack<Short>_{BC,N,ORM}。
		//   每车固定原厂涂装（单一颜色项），避免切换颜色却无对应贴图图集。
		// ═══════════════════════════════════════════════════════════════════════════════════════════════
		auto AddPack = [&V](const TCHAR* Name, const TCHAR* ClassLabel, const TCHAR* Tagline, const TCHAR* ShortName,
			float Mass, float EngineAccel, float BoostAccel, float TopSpeed, float Handling, float Grip,
			float SpringK, float SpringC, float RestLength, float WheelRadius, float FrontAxle, float RearAxle, float TrackHalf,
			float BoostCapacity, float RollInertia, float PitchInertia, float YawInertia,
			const TCHAR* StatAccel, const TCHAR* StatSpeed, const TCHAR* StatGrip, const TCHAR* StatHandling,
			const FLinearColor& Col, const TCHAR* ColName)
		{
			FVehicleSpec S;
			S.Name = Name; S.ClassLabel = ClassLabel; S.Tagline = Tagline;
			const FString Short(ShortName);
			S.BodyAsset = FString::Printf(TEXT("/Game/FuelRace/Vehicles/Pack/%s/SM_Pack_%s.SM_Pack_%s"), *Short, *Short, *Short);
			S.WheelAsset = FString::Printf(TEXT("/Game/FuelRace/Vehicles/Pack/%s/SM_PackWheel_%s.SM_PackWheel_%s"), *Short, *Short, *Short);
			S.Mass = Mass; S.EngineAccel = EngineAccel; S.BoostAccel = BoostAccel; S.TopSpeed = TopSpeed;
			S.Handling = Handling; S.Grip = Grip; S.SpringK = SpringK; S.SpringC = SpringC;
			S.RestLength = RestLength; S.WheelRadius = WheelRadius; S.FrontAxle = FrontAxle; S.RearAxle = RearAxle; S.TrackHalf = TrackHalf;
			S.BoostCapacity = BoostCapacity; S.RollInertia = RollInertia; S.PitchInertia = PitchInertia; S.YawInertia = YawInertia;
			S.StatAccel = StatAccel; S.StatSpeed = StatSpeed; S.StatGrip = StatGrip; S.StatHandling = StatHandling;
			S.Colors = { Col }; S.ColorNames = { ColName };
			V.Add(S);
		};
		// 车辆 3：RALLY HATCH（B 组拉力掀背，轻快灵活；实测轴距 2.52m / 轮半径 0.34m / 半轮距 0.76m）
		AddPack(TEXT("RALLY HATCH"), TEXT("GROUP B RALLY HATCH"), TEXT("Featherweight hot hatch. Gravel rocket."), TEXT("RallyHatch"),
			1280.f, 12.0f, 7.8f, 82.8f, 1.08f, 1.06f, 27000.f, 4600.f, 0.42f, 0.34f, 1.2367f, -1.2833f, 0.76f,
			95.f, 1600.f, 2700.f, 2000.f, TEXT("9.2"), TEXT("298"), TEXT("8.8"), TEXT("9.0"),
			FLinearColor(0.82f, 0.07f, 0.04f), TEXT("RALLY CRIMSON"));
		// 车辆 4：DUNE BUGGY（后置发动机沙丘越野车：最轻、加速最快；实测轴距 2.04m / 轮半径 0.33m / 半轮距 0.78m）
		AddPack(TEXT("DUNE BUGGY"), TEXT("CLASS 1 DUNE BUGGY"), TEXT("Tube-frame flyweight. Explosive power."), TEXT("DuneBuggy"),
			980.f, 12.6f, 8.4f, 81.5f, 1.16f, 0.97f, 22000.f, 3600.f, 0.44f, 0.33f, 0.9356f, -1.1044f, 0.78f,
			88.f, 1200.f, 1900.f, 1500.f, TEXT("9.7"), TEXT("293"), TEXT("8.1"), TEXT("9.6"),
			FLinearColor(0.95f, 0.48f, 0.03f), TEXT("DUNE AMBER"));
		// 车辆 5：TRAIL BLAZER（90 年代硬派越野：高抓地稳；实测轴距 2.48m / 轮半径 0.38m / 半轮距 0.76m）
		AddPack(TEXT("TRAIL BLAZER"), TEXT("90S OFF-ROAD 4X4"), TEXT("Ladder-frame 4x4. Unshakeable in rough."), TEXT("TrailBlazer"),
			1850.f, 9.8f, 6.5f, 80.0f, 0.90f, 1.10f, 36000.f, 5800.f, 0.50f, 0.38f, 1.2277f, -1.2523f, 0.76f,
			115.f, 2600.f, 4100.f, 3000.f, TEXT("7.8"), TEXT("288"), TEXT("9.4"), TEXT("7.6"),
			FLinearColor(0.16f, 0.38f, 0.30f), TEXT("EXPEDITION GREEN"));
		// 车辆 6：MONSTER TRUCK（巨轮怪兽卡车：最重、重心高、碾过障碍；实测轴距 2.90m / 轮半径 0.80m / 半轮距 1.16m）
		AddPack(TEXT("MONSTER TRUCK"), TEXT("CRUSH MONSTER 4X4"), TEXT("1.6m tires. Nothing stops it."), TEXT("MonsterTruck"),
			2900.f, 9.5f, 6.8f, 78.0f, 0.82f, 1.02f, 48000.f, 7600.f, 0.64f, 0.80f, 1.49f, -1.41f, 1.16f,
			120.f, 4200.f, 6200.f, 5000.f, TEXT("7.6"), TEXT("281"), TEXT("8.6"), TEXT("7.1"),
			FLinearColor(0.20f, 0.12f, 0.55f), TEXT("MONSTER VIOLET"));
		// 车辆 7：PICKUP TRUCK（长轴距工作皮卡：高速稳定；实测轴距 3.32m / 轮半径 0.40m / 半轮距 0.795m）
		AddPack(TEXT("PICKUP TRUCK"), TEXT("LONG-BED WORK PICKUP"), TEXT("Long-bed hauler. High-speed sweeps."), TEXT("PickupTruck"),
			2100.f, 9.7f, 6.6f, 81.0f, 0.86f, 1.05f, 38000.f, 6200.f, 0.55f, 0.40f, 1.455f, -1.865f, 0.795f,
			110.f, 2900.f, 4500.f, 3400.f, TEXT("7.7"), TEXT("292"), TEXT("8.7"), TEXT("7.4"),
			FLinearColor(0.42f, 0.50f, 0.38f), TEXT("SAGE WORK TRUCK"));

		return V;
	}

	// ============================================================================================
	// Sinai desert rally geometry helpers. Everything is expressed in local metres (lx, ly) where
	// world cm = (SinaiOriginXCm + lx*100, ly*100). The coastline is the line lx + ly = 0 with the
	// Red Sea to the south-west and land to the north-east.
	// ============================================================================================

	// 单个赛段的几何信息：FirstSeg/EndSeg 为该赛段在控制点折线中所占的线段下标范围（EndSeg 不含），
	// HalfWidthCm 为该赛段路面半宽（厘米，各赛段不同：P68-3 全线拓宽约 30%（原 600,500,420,450,550,500,450,500,550,850）：
	// 0=780,1=660,2=560,3=600,4=720,5=660,6=600,7=660,8=720,9=1100）
	struct FSinaiStageGeom
	{
		int32 FirstSeg = 0;
		int32 EndSeg = 0;       // exclusive, indexes into the route segments
		float HalfWidthCm = 500.f;
	};

	// ============================================================================
	// 西奈赛事几何缓存（按赛事索引各存一份，见 SinaiGeomFor）
	//   EventIdx 赛事下标；NumStages 赛段数（= 门数量）；Ctrl 控制点（本地米）；
	//   Gates 各赛段终点控制点下标（最后一个是终点线）；NumSeg 线段数量（N-1）；
	//   SegStage 每条线段所属赛段下标；Stages[10] 各赛段几何；
	//   Stage2CurveGapM 第 3 赛段（SS3）样条曲线与控制折线之间 Hausdorff 距离的上界（米）——
	//     用于着色时剪枝：若到折线距离已 ≥150m+Gap，则可确定到曲线距离也 ≥150m，无需再算 16 倍细分的曲线距离。
	// ============================================================================
	struct FSinaiGeom
	{
		bool bReady = false;
		int32 EventIdx = 0;
		int32 NumStages = 0;
		TArray<FVector2D> Ctrl;   // local metres
		TArray<int32> Gates;      // control indices of the gates (last = finish)
		int32 NumSeg = 0;
		TArray<int32> SegStage;   // stage index per segment
		FSinaiStageGeom Stages[FuelConst::SinaiStageCount];
		// P8: upper bound of the Hausdorff gap between stage 2's Catmull-Rom racing curve and its control polyline.
		// The terrain colour mask only needs CurveDistToStageM where the canyon tint can be non-zero; with this gap a
		// point whose control-polyline distance D[2] >= 150 + gap is guaranteed to be >= 150 m from the curve too
		// (SS(95, 150, DC) == 1 -> weight 0), so the 16x-subdivided distance loop is skipped for those vertices.
		float Stage2CurveGapM = 0.f;
	};

	// Builds (once) the local-metre geometry of one Sinai event. Events 0/3/4/5 share the 40 km map:
	// 0 = Rally Raid (10 stages), 3 = Endurance (10), 4 = Sprint Cup (4), 5 = Khamsin Rush (8).
// ----------------------------------------------------------------------------
// 函数：SinaiGeomFor
// 作用：惰性构建并缓存指定赛事（仅 0/3/4/5 为西奈赛事，其它一律回退 0）的本地米几何数据。
// 步骤：1) 控制点 X 减去 OX（= SinaiOriginXCm/100）转为本地米，拷贝 Gates；
//      2) 设置各赛段半宽 HalfW[10]（SS10 城市段最宽 850cm，SS3 峡谷最窄 420cm）；
//      3) 按门下标把线段 [Prev, End) 划给赛段 K，并写入 SegStage[]；
//      4) 以 16 段/控制点细分 SS3 的 Catmull-Rom 曲线，量测其偏离控制折线的最大距离，
//         得到 Stage2CurveGapM（含采样间隔余量 + 1m 安全量）。
// ----------------------------------------------------------------------------
inline 	const FSinaiGeom& SinaiGeomFor(int32 EventIdx)
	{
		static FSinaiGeom GCache[6];
		const int32 E = (EventIdx == 0 || EventIdx == 3 || EventIdx == 4 || EventIdx == 5) ? EventIdx : 0;
		FSinaiGeom& G = GCache[E];
		if (!G.bReady)
		{
			const FFuelEventDef& D = FFuelEvents::Get(E);
			const int32 N = D.ControlMeters.Num();
			const float OX = FuelConst::SinaiOriginXCm * 0.01f;
			G.EventIdx = E;
			G.Ctrl.Reset();
			G.Ctrl.Reserve(N);
			for (int32 I = 0; I < N; ++I) G.Ctrl.Add(FVector2D(D.ControlMeters[I].X - OX, D.ControlMeters[I].Y));
			G.Gates = D.GateControls;
			G.NumStages = FMath::Clamp(G.Gates.Num(), 1, FuelConst::SinaiStageCount);
			G.NumSeg = FMath::Max(0, N - 1);
			G.SegStage.SetNumZeroed(G.NumSeg);
			// ── P68-3 拓宽赛道：10 个赛段路面半宽全线 ×1.3（厘米）：SS1 780、SS2 660、SS3 560、SS4 600、SS5 720、SS6 660、SS7 600、SS8 660、SS9 720、SS10 1100 ──
			// （原 {600,500,420,450,550,500,450,500,550,850}；同步放大抓地区/路面遮罩/散布排除区与印痕可摆动余量）
			static const float HalfW[FuelConst::SinaiStageCount] = { 780.f, 660.f, 560.f, 600.f, 720.f, 660.f, 600.f, 660.f, 720.f, 1100.f };
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) G.Stages[K].HalfWidthCm = HalfW[K];
			int32 Prev = 0;
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
			{
				if (K < G.NumStages)
				{
					const int32 End = G.Gates.IsValidIndex(K) ? FMath::Min(G.Gates[K], G.NumSeg) : G.NumSeg;
					G.Stages[K].FirstSeg = Prev;
					G.Stages[K].EndSeg = FMath::Max(Prev, End);
					for (int32 S = Prev; S < G.Stages[K].EndSeg; ++S) G.SegStage[S] = K;
					Prev = G.Stages[K].EndSeg;
				}
				else
				{
					G.Stages[K].FirstSeg = G.NumSeg;
					G.Stages[K].EndSeg = G.NumSeg;
				}
			}
			// ── 预计算 SS3 曲线相对控制折线的最大偏移上界（用于 SinaiColorCore 中跳过不必要的曲线距离计算）──
			G.Stage2CurveGapM = 0.f;
			{
				const FSinaiStageGeom& St = G.Stages[2];
				float Gap = 0.f, MaxChord = 0.f;
				for (int32 S = St.FirstSeg; S < St.EndSeg; ++S)
				{
					const FVector2D P0 = G.Ctrl[FMath::Max(S - 1, 0)];
					const FVector2D P1 = G.Ctrl[S];
					const FVector2D P2 = G.Ctrl[S + 1];
					const FVector2D P3 = G.Ctrl[FMath::Min(S + 2, G.Ctrl.Num() - 1)];
					FVector2D PrevSample = P1;
					for (int32 J = 1; J <= 16; ++J)
					{
						const FVector2D Cur = CatmullRom(P0, P1, P2, P3, static_cast<float>(J) / 16.f);
						const float ABX = P2.X - P1.X, ABY = P2.Y - P1.Y;
						const float L2 = ABX * ABX + ABY * ABY;
						float T = L2 > 1e-6f ? ((Cur.X - P1.X) * ABX + (Cur.Y - P1.Y) * ABY) / L2 : 0.f;
						T = FMath::Clamp(T, 0.f, 1.f);
						const float DX = Cur.X - (P1.X + ABX * T), DY = Cur.Y - (P1.Y + ABY * T);
						Gap = FMath::Max(Gap, DX * DX + DY * DY);
						MaxChord = FMath::Max(MaxChord, static_cast<float>(FVector2D::Distance(PrevSample, Cur)));
						PrevSample = Cur;
					}
				}
				// Sampled gap + generous allowance for the curve bulging between the 16 samples + 1 m slack.
				G.Stage2CurveGapM = FMath::Sqrt(Gap) + MaxChord * 0.05f + 1.f;
			}
			G.bReady = true;
		}
		return G;
	}

	// Geometry of the event currently selected in gameplay (defaults to Event 0 / Rally Raid).
// 返回当前激活赛事的西奈几何（经 FFuelTracks::GetActiveEvent()，默认 Event 0 西奈拉力赛）
inline 	const FSinaiGeom& SinaiGeom()
	{
		return SinaiGeomFor(FFuelTracks::GetActiveEvent());
	}

	// Closest point on the control polyline of stage K. Returns the distance in metres; OutT is the
	// normalised position along that stage (0 = stage start, 1 = stage end).
// ----------------------------------------------------------------------------
// 函数：DistToStageM
// 作用：求本地米坐标 (LX,LY) 到第 K 赛段“控制点折线”的最短距离（米）；
// OutT（可选）输出最近点在该赛段上的归一化位置（0=赛段起点，1=赛段终点）。
// 说明：对赛段内每条线段 A→B 做点到线段投影取最小；空赛段返回 1e6f。
// ----------------------------------------------------------------------------
inline 	float DistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY, float* OutT = nullptr)
	{
		const FSinaiStageGeom& St = G.Stages[K];
		if (St.EndSeg <= St.FirstSeg) { if (OutT) *OutT = 0.f; return 1e6f; }
		float BestD2 = TNumericLimits<float>::Max();
		float BestT = 0.f;
		const float Total = static_cast<float>(St.EndSeg - St.FirstSeg);
		for (int32 S = St.FirstSeg; S < St.EndSeg; ++S)
		{
			const FVector2D& A = G.Ctrl[S];
			const FVector2D& B = G.Ctrl[S + 1];
			const float ABX = B.X - A.X, ABY = B.Y - A.Y;
			const float L2 = ABX * ABX + ABY * ABY;
			float T = L2 > 1e-6f ? ((LX - A.X) * ABX + (LY - A.Y) * ABY) / L2 : 0.f;
			T = FMath::Clamp(T, 0.f, 1.f);
			const float DX = LX - (A.X + ABX * T), DY = LY - (A.Y + ABY * T);
			const float D2 = DX * DX + DY * DY;
			if (D2 < BestD2) { BestD2 = D2; BestT = (static_cast<float>(S - St.FirstSeg) + T) / Total; }
		}
		if (OutT) *OutT = BestT;
		return FMath::Sqrt(BestD2);
	}

	// Closest stage to a local point; returns the centreline distance in metres.
// ----------------------------------------------------------------------------
// 函数：SinaiNearestStageM
// 作用：给定已算好的 10 个赛段距离 Dists[]，选出最近的赛段下标 OutStage 并返回其距离（米）；
// OutT 非空时再算一次该赛段上的归一化位置（复用调用方传入的 Dists，避免重复计算）。
// ----------------------------------------------------------------------------
inline 	float SinaiNearestStageM(const FSinaiGeom& G, float LX, float LY, int32& OutStage, const float* Dists, float* OutT = nullptr)
	{
		float Best = 1e9f;
		int32 BestK = 0;
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
		{
			if (Dists[K] < Best) { Best = Dists[K]; BestK = K; }
		}
		OutStage = BestK;
		if (OutT) *OutT = DistToStageM(G, BestK, LX, LY, OutT);
		return Best;
	}

	// Distance (m) to the actual Catmull-Rom racing curve of a stage (defined below; used by the SS3 canyon masks).
	// 前向声明：到第 K 赛段“实际 Catmull-Rom 竞速曲线”的距离（米，定义在本文件下方），供 SS3 峡谷贴地着色使用
	float CurveDistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY);

	// (Legacy analytic Sinai relief removed: the desert now comes from the Gaea-eroded height field baked
	// into Content/Data/SinaiHeight.bin and read through SinaiGridCmImpl below.)

	// P8: colour core that takes the stage distances computed by the caller, so a terrain vertex samples the
	// 10-stage distance field once for both the layer weights and the colour (was 2x DistToStageM per vertex).
// ----------------------------------------------------------------------------
// 函数：SinaiColorCore
// 作用：西奈地表顶点着色核心算法（P8：复用调用方已算好的 10 段距离 DRaw[]，一次计算同时服务权重与颜色）。
// 参数：G 几何；LX/LY 本地米；H 高度（米）；DRaw[10] 到各赛段折线的距离（米）。
// 流程：1) 复制 D[] 并叠加低频噪声抖动 J（±20m），让各赛段色带边界呈自然有机形状而非硬圆环；
//      2) 基础暖沙色 -> 海床/海滩 -> SS2 深橙沙丘 -> SS3 红岩峡谷（曲线距离精确贴线，含地层条带与浅红砾石谷底）->
//         SS4 珊瑚砾石陆架 -> SS5 干谷（龟裂泥床+沙岸）-> SS6 近白盐壳 -> SS7 灰褐条带山岩 ->
//         SS8 金色迷宫沙丘 -> SS9 灰色碎石台地 -> SS10 浅色铺装城基；
//      3) 40km 外缘山墙深色 -> 内陆砂岩山体/高地（距路线≥80m 且高度≥24m 的赭红岩层）-> 贴近路线 30m 内的灰尘路肩；
//      4) 结果钳制到 0..1 返回。
// ----------------------------------------------------------------------------
inline 	FLinearColor SinaiColorCore(const FSinaiGeom& G, float LX, float LY, float H, const float DRaw[FuelConst::SinaiStageCount])
	{
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DRaw[K];
		const float CoastD = (LX + LY) * 0.70710678f;
		const float N1 = 0.5f + 0.5f * Fbm(LX * 0.006f + 1.3f, LY * 0.006f + 4.7f, 3, 301);
		const float N2 = 0.5f + 0.5f * Fbm(LX * 0.017f + 6.1f, LY * 0.017f + 2.9f, 2, 307);
		const float N3 = 0.5f + 0.5f * Fbm(LX * 0.045f + 3.7f, LY * 0.045f + 8.3f, 2, 311);
		// P0: organic stage-colour boundaries. A shared low-frequency jitter (+-20 m) breaks the perfect circles /
		// hard rings around the salt pan, wadi, gravel shelf and paving zones so vertex colours melt into each other.
		{
			const float J = 34.f * (N1 - 0.5f) + 15.f * (N2 - 0.5f) + 5.f * (N3 - 0.5f);
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = FMath::Max(0.f, D[K] + J);
		}

		// Warm Sinai desert sand base.
		// ── 基础色：西奈暖沙漠沙 → 水下海床 → 浅色海滩带 ──
		FLinearColor Col(0.69f + 0.11f * N1, 0.46f + 0.08f * N1 + 0.015f * N3, 0.235f + 0.035f * N2, 1.f);
		// Underwater sea floor.
		Col = FMath::Lerp(Col, FLinearColor(0.03f + 0.02f * N1, 0.10f + 0.03f * N1, 0.11f + 0.03f * N2, 1.f), SS(10.f, -110.f, CoastD));
		// Pale beach sand strip.
		Col = FMath::Lerp(Col, FLinearColor(0.82f + 0.06f * N2, 0.70f + 0.05f * N2, 0.50f + 0.04f * N1, 1.f), SS(-70.f, 15.f, CoastD) * (1.f - SS(20.f, 95.f, CoastD)) * 0.9f);
		// SS2 dunes: deep orange.
		{
			// ── SS2 高沙丘：深橙色 ──
			const float W = 1.f - SS(170.f, 420.f, D[1]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.80f + 0.10f * N1, 0.52f + 0.07f * N1, 0.215f + 0.03f * N2, 1.f), W * 0.85f);
		}
		// SS3 canyon: red sandstone walls with strata bands, pale red gravel floor.
		{
			// P8: exact skip. If the control-polyline distance already exceeds 150 m + the curve/polyline gap bound,
			// the racing curve is >= 150 m away too -> SS(95, 150, DC) == 1 -> canyon weight 0 (same colour).
			// ── SS3 红岩峡谷：用精确的样条曲线距离 DC（折线距离远超阈值时可安全跳过）；岩壁带地层条带，谷底为浅红砾石 ──
			const float DC = (DRaw[2] >= 150.f + G.Stage2CurveGapM) ? 1e6f : CurveDistToStageM(G, 2, LX, LY);
			const float W = 1.f - SS(95.f, 150.f, DC);
			if (W > 0.f)
			{
				const float Band = 0.78f + 0.22f * FMath::Sin(H * 0.40f + N1 * 4.f);
				const FLinearColor Wall((0.60f + 0.09f * N1) * Band, (0.235f + 0.05f * N2) * Band, (0.10f + 0.02f * N1) * Band, 1.f);
				const FLinearColor FloorCol(0.62f + 0.07f * N2, 0.35f + 0.05f * N2, 0.21f + 0.04f * N1, 1.f);
				Col = FMath::Lerp(Col, FMath::Lerp(Wall, FloorCol, 1.f - SS(24.f, 52.f, DC)), W);
			}
		}
		// SS4 coastal shelf: pale coral gravel.
		{
			// ── SS4 海岸陆架：浅色珊瑚砾石 ──
			const float W = 1.f - SS(70.f, 230.f, D[3]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.74f + 0.07f * N1, 0.63f + 0.06f * N1, 0.46f + 0.04f * N2, 1.f), W * 0.8f);
		}
		// SS5 wadi: cracked mud bed inside sandy banks.
		{
			// ── SS5 干谷：沙岸包围的龟裂泥床（两段权重：120m 内渐入，40m 内为泥床）──
			const float W = 1.f - SS(45.f, 120.f, D[4]);
			if (W > 0.f)
			{
				const FLinearColor Bed(0.62f + 0.06f * N3, 0.50f + 0.05f * N3, 0.36f + 0.04f * N2, 1.f);
				const FLinearColor Bank(0.75f + 0.06f * N1, 0.62f + 0.05f * N1, 0.44f + 0.04f * N2, 1.f);
				Col = FMath::Lerp(Col, FMath::Lerp(Bank, Bed, 1.f - SS(15.f, 40.f, D[4])), W);
			}
		}
		// SS6 salt pan: near-white crust.
		{
			// ── SS6 盐盆：近白色盐壳（与 SinaiSaltWeight 相同的 125..195m 衰减带）──
			const float W = 1.f - SS(125.f, 195.f, D[5]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.87f + 0.07f * N1, 0.89f + 0.06f * N1, 0.90f + 0.05f * N2, 1.f), W);
		}
		// SS7 mountain: banded grey-brown rock above the sand apron.
		{
			// ── SS7 山区：高于沙地裙（12..55m 渐显）的灰褐条带山岩 ──
			const float W = (1.f - SS(130.f, 380.f, D[6])) * SS(12.f, 55.f, H);
			if (W > 0.f)
			{
				const float Band = 0.84f + 0.16f * FMath::Sin(H * 0.30f + N1 * 5.f);
				const FLinearColor Rock((0.44f + 0.09f * N1) * Band, (0.33f + 0.07f * N1) * Band, (0.24f + 0.05f * N2) * Band, 1.f);
				Col = FMath::Lerp(Col, Rock, W * 0.95f);
			}
		}
		// SS8 maze dunes: golden.
		{
			// ── SS8 沙丘迷宫：金色沙 ──
			const float W = 1.f - SS(70.f, 190.f, D[7]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.82f + 0.08f * N1, 0.60f + 0.06f * N1, 0.28f + 0.03f * N2, 1.f), W * 0.85f);
		}
		// SS9 gravel shelf: grey crushed stone.
		{
			// ── SS9 砾石台地：灰色碎石 ──
			const float W = 1.f - SS(70.f, 180.f, D[8]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.42f + 0.08f * N3, 0.395f + 0.07f * N3, 0.36f + 0.06f * N3, 1.f), W * 0.9f);
		}
		// SS10 city shelf: packed pale paving base.
		{
			// ── SS10 城市段：浅色压实铺装基底 ──
			const float W = 1.f - SS(100.f, 215.f, D[9]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.66f + 0.05f * N2, 0.56f + 0.04f * N2, 0.42f + 0.03f * N1, 1.f), W * 0.85f);
		}
		// Rim mountains: dark rock around the full 40 km map edge.
		{
			// ── 40km 地图外缘山墙：max(|lx|,|ly|) 在 17..19.7km 处渐变为深色岩石（海岸线外侧除外）──
			const float Edge = FMath::Max(FMath::Abs(LX), FMath::Abs(LY));
			const float BW = SS(17000.f, 19700.f, Edge) * SS(-280.f, 140.f, CoastD);
			if (BW > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.31f + 0.07f * N1, 0.24f + 0.05f * N1, 0.185f + 0.04f * N2, 1.f), BW * 0.9f);
		}
		// Interior sandstone massifs & high crags anywhere (>= 80 m off every route, excluding salt pan / city):
		// layered ochre-red rock above ~24 m elevation. Far-field mountains (40 km map) darken above ~90 m.
		{
			float DRoute = D[0];
			for (int32 K = 1; K < FuelConst::SinaiStageCount; ++K) DRoute = FMath::Min(DRoute, D[K]);
			// ── 内陆砂岩山体/高崖：近处（距所有路线 ≥75..170m、非盐盆/城区、高度≥16..40m）与远处（高度≥72..145m）的赭红岩层 ──
			const float NearRouteW = 1.f - SS(2200.f, 4800.f, DRoute);
			const float NearRock = SS(16.f, 40.f, H) * (1.f - SS(125.f, 195.f, D[5])) * (1.f - SS(100.f, 215.f, D[9])) * SS(75.f, 170.f, DRoute) * NearRouteW;
			const float FarRock = SS(72.f, 145.f, H) * 0.95f;
			const float RW = FMath::Max(NearRock, FarRock);
			if (RW > 0.f)
			{
				const float Band = 0.80f + 0.20f * FMath::Sin(H * 0.34f + N1 * 5.f);
				const FLinearColor Rock((0.50f + 0.10f * N1) * Band, (0.31f + 0.06f * N1) * Band, (0.20f + 0.05f * N2) * Band, 1.f);
				Col = FMath::Lerp(Col, Rock, RW * 0.93f);
			}
		}
		// Dusty shoulder hugging the route.
		{
			float DAll = D[0];
			for (int32 K = 1; K < FuelConst::SinaiStageCount; ++K) DAll = FMath::Min(DAll, D[K]);
			// ── 贴路灰尘路肩：距任一路线 9..30m 内叠加 55% 的浅灰尘土色 ──
			const float TM = 1.f - SS(9.f, 30.f, DAll);
			Col = FMath::Lerp(Col, FLinearColor(0.68f + 0.06f * N2, 0.53f + 0.05f * N2, 0.35f + 0.04f * N1, 1.f), TM * 0.55f);
		}
		return FLinearColor(FMath::Clamp(Col.R, 0.f, 1.f), FMath::Clamp(Col.G, 0.f, 1.f), FMath::Clamp(Col.B, 0.f, 1.f), 1.f);
	}

// 西奈地表颜色入口（本地米坐标）：计算 10 段折线距离后委托 SinaiColorCore
inline 	FLinearColor SinaiColorM(float LX, float LY, float H)
	{
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		return SinaiColorCore(G, LX, LY, H, D);
	}

// ----------------------------------------------------------------------------
// 函数：SinaiGripM
// 作用：西奈各赛段的抓地系数（米坐标）：先查 10 段距离找最近赛段，路面内取该赛段基准抓地
//   StageGrip[10]（SS1 高速 1.08、SS6 盐盘 1.03、SS10 城市 1.08，其余沙地 0.90–0.96）；
//   超出路面（从 0.85×半宽过渡到半宽+5m）向 0.87 衰减；海岸线外（CoastD<5m）再向 0.80 过渡（湿沙更滑）。
// ----------------------------------------------------------------------------
inline 	float SinaiGripM(float LX, float LY)
	{
		const FSinaiGeom& G = SinaiGeom();
		static const float StageGrip[FuelConst::SinaiStageCount] = { 1.08f, 0.90f, 0.95f, 0.96f, 0.92f, 1.03f, 0.94f, 0.91f, 0.94f, 1.08f };
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		int32 BestK = 0;
		const float Best = SinaiNearestStageM(G, LX, LY, BestK, D);
		const float HW = G.Stages[BestK].HalfWidthCm * 0.01f;
		float Grip = FMath::Lerp(StageGrip[BestK], 0.87f, SS(HW * 0.85f, HW + 5.f, Best));
		const float CoastD = (LX + LY) * 0.70710678f;
		if (CoastD < 5.f) Grip = FMath::Lerp(Grip, 0.80f, SS(5.f, -25.f, CoastD));
		return Grip;
	}

// 西奈路面遮罩（米坐标）：距最近赛段中心线 < 半宽 为 1，半宽..半宽+6m 内平滑衰减到 0
inline 	float SinaiMaskM(float LX, float LY)
	{
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		int32 BestK = 0;
		const float Best = SinaiNearestStageM(G, LX, LY, BestK, D);
		const float HW = G.Stages[BestK].HalfWidthCm * 0.01f;
		return 1.f - SS(HW, HW + 6.f, Best);
	}

	// Distance (m) to the actual Catmull-Rom racing curve of stage K (16 sub-steps per control span, exactly the
	// samples FFuelTracks drives on). Used where a terrain feature must hug the racing line precisely (SS3 canyon).
// ----------------------------------------------------------------------------
// 函数：CurveDistToStageM
// 作用：求点到第 K 赛段“实际 Catmull-Rom 竞速曲线”的最短距离（米）。
// 说明：每两个控制点间按 16 等分细分（与 FFuelTracks 采样一致），逐小段做点到线段投影取最小，
//   精度足以让 SS3 峡谷红岩贴住赛车实际走线（折线距离误差可达数米）。
// ----------------------------------------------------------------------------
inline 	float CurveDistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY)
	{
		const FSinaiStageGeom& St = G.Stages[K];
		float BestD2 = 1e12f;
		for (int32 S = St.FirstSeg; S < St.EndSeg; ++S)
		{
			const FVector2D P0 = G.Ctrl[FMath::Max(S - 1, 0)];
			const FVector2D P1 = G.Ctrl[S];
			const FVector2D P2 = G.Ctrl[S + 1];
			const FVector2D P3 = G.Ctrl[FMath::Min(S + 2, G.Ctrl.Num() - 1)];
			FVector2D Prev = P1;
			for (int32 J = 1; J <= 16; ++J)
			{
				const FVector2D Cur = CatmullRom(P0, P1, P2, P3, static_cast<float>(J) / 16.f);
				const float ABX = Cur.X - Prev.X, ABY = Cur.Y - Prev.Y;
				const float L2 = ABX * ABX + ABY * ABY;
				float T = L2 > 1e-6f ? ((LX - Prev.X) * ABX + (LY - Prev.Y) * ABY) / L2 : 0.f;
				T = FMath::Clamp(T, 0.f, 1.f);
				const float DX = LX - (Prev.X + ABX * T), DY = LY - (Prev.Y + ABY * T);
				BestD2 = FMath::Min(BestD2, DX * DX + DY * DY);
				Prev = Cur;
			}
		}
		return FMath::Sqrt(BestD2);
	}

	// ------------------------------------------------------------------ baked Gaea height field (Content/Data/SinaiHeight.bin)
	// Binary layout v2 (2026-12-22): char[4]="FSHR", int32 version=2, int32 N (4097), float stepCm (976.5625),
	// int32 heights[N*N] in cm (real Copernicus DEM + Gaea tiles reach 1200 m, beyond int16 cm range).
	// Row 0 = south (ly = -20000 m), column 0 = west (lx = -20000 m).
	// ============================================================================
	// 西奈烘焙高度场（Content/Data/SinaiHeight.bin）
	// 二进制布局：char[4]="FSHR"、int32 version（1=int16 厘米 / 2=int32 厘米）、int32 N（网格边长，v2=4097）、
	//   float stepCm（格距，约 976.5625cm = 9.77m），随后 N×N 个高度（厘米）；
	//   行 0 = 最南（ly=-20000m），列 0 = 最西（lx=-20000m）。数据来源：真实 Copernicus DEM + Gaea 侵蚀分块。
	// 字段：bTried 是否已尝试加载（只尝试一次，失败则保持空并记录错误日志）；Num 节点边长；StepCm 格距；H 高度数组。
	// ============================================================================
	// ── P98d 沙漠绿洲池塘站点（高度场加载时按固定站点刻出闭合碗形洼地，避免水面与斜坡/平滩交错）──
	struct FSinaiPondSite
	{
		int32 CellX = 0, CellY = 0;
		float X = 0.f, Y = 0.f;
		float R = 0.f;
		float WaterZ = 0.f;
		float WaterR = 0.f;
		float Depth = 0.f;
	};
	inline TArray<FSinaiPondSite>& SinaiPondSites()
	{
		static TArray<FSinaiPondSite> Sites;
		return Sites;
	}
	inline void SinaiCarvePondsInto(TArray<int32>& H, int32 Num, float NodeStep);

	// ============================================================================
	// 西奈烘焙高度场（Content/Data/SinaiHeight.bin）
	// 二进制布局：char[4]="FSHR"、int32 version（1=int16 厘米 / 2=int32 厘米）、int32 N（网格边长，v2=4097）、
	//   float stepCm（格距，约 976.5625cm = 9.77m），随后 N×N 个高度（厘米）；
	//   行 0 = 最南（ly=-20000m），列 0 = 最西（lx=-20000m）。数据来源：真实 Copernicus DEM + Gaea 侵蚀分块。
	// 字段：bTried 是否已尝试加载（只尝试一次，失败则保持空并记录错误日志）；Num 节点边长；StepCm 格距；H 高度数组。
	// ============================================================================
	struct FSinaiHeightField
	{
		bool bTried = false;
		int32 Num = 0;
		float StepCm = 0.f;
		TArray<int32> H;

		// 惰性加载高度场文件：检查文件头 "FSHR"、版本 1/2、网格尺寸与字节数，v2 直接 memcpy int32，v1 从 int16 扩展成 int32；
		// 加载完成后 P98d 刻蚀绿洲池塘洼地（SinaiCarvePondsInto）；任一步失败都会 UE_LOG(Error) 并在后续查询中返回 0 高度。
		void Ensure()
		{
			if (bTried) return;
			bTried = true;
			TArray<uint8> Raw;
			const FString Path = FPaths::ProjectContentDir() / TEXT("Data/SinaiHeight.bin");
			if (!FFileHelper::LoadFileToArray(Raw, *Path))
			{
				UE_LOG(LogTemp, Error, TEXT("[Fuel] SinaiHeight.bin missing: %s"), *Path);
				return;
			}
			if (Raw.Num() < 16 || Raw[0] != 'F' || Raw[1] != 'S' || Raw[2] != 'H' || Raw[3] != 'R')
			{
				UE_LOG(LogTemp, Error, TEXT("[Fuel] SinaiHeight.bin bad header (%d bytes)"), Raw.Num());
				return;
			}
			int32 Ver = 0;
			int32 GridN = 0;
			float InStep = 0.f;
			FMemory::Memcpy(&Ver, &Raw[4], 4);
			FMemory::Memcpy(&GridN, &Raw[8], 4);
			FMemory::Memcpy(&InStep, &Raw[12], 4);
			const int64 Need = 16 + static_cast<int64>(GridN) * GridN * (Ver == 2 ? 4 : 2);
			if ((Ver != 1 && Ver != 2) || GridN < 2 || static_cast<int64>(Raw.Num()) < Need)
			{
				UE_LOG(LogTemp, Error, TEXT("[Fuel] SinaiHeight.bin invalid payload (ver %d, N %d, %d bytes)"), Ver, GridN, Raw.Num());
				return;
			}
			Num = GridN;
			StepCm = InStep;
			H.SetNumUninitialized(GridN * GridN);
			if (Ver == 2)
			{
				FMemory::Memcpy(H.GetData(), &Raw[16], static_cast<SIZE_T>(GridN) * GridN * 4);
			}
			else
			{
				const int16* S16 = reinterpret_cast<const int16*>(&Raw[16]);
				for (int32 I = 0; I < GridN * GridN; ++I) H[I] = S16[I];
			}
			const float NodeStep = (FuelConst::SinaiHalfCm * 2.f) / static_cast<float>(Num - 1);
			SinaiCarvePondsInto(H, Num, NodeStep);
			UE_LOG(LogTemp, Display, TEXT("[Fuel] Sinai height field loaded: %dx%d nodes, %.3f cm step, %d bytes (v%d)"), Num, Num, StepCm, Raw.Num(), Ver);
		}
	};

	inline const FSinaiPondSite* FindSinaiPondSiteForCell(int32 CX, int32 CY)
	{
		for (const FSinaiPondSite& S : SinaiPondSites())
		{
			if (S.CellX == CX && S.CellY == CY) return &S;
		}
		return nullptr;
	}
	inline void SinaiCarvePondsInto(TArray<int32>& H, int32 Num, float NodeStep)
	{
		TArray<FSinaiPondSite>& Sites = SinaiPondSites();
		Sites.Reset();
		if (Num < 4 || NodeStep <= 0.f || H.Num() != Num * Num) return;
		const float OriginX = FuelConst::SinaiOriginXCm;
		const float Half = FuelConst::SinaiHalfCm;
		const float XMin = OriginX - Half;
		const float YMin = -Half;
		auto SampleOriginal = [&H, Num, NodeStep, XMin, YMin](float X, float Y) -> float
		{
			float FX = FMath::Clamp((X - XMin) / NodeStep, 0.f, (float)Num - 1.001f);
			float FY = FMath::Clamp((Y - YMin) / NodeStep, 0.f, (float)Num - 1.001f);
			const int32 IX = FMath::FloorToInt(FX), IY = FMath::FloorToInt(FY);
			const float U = FX - IX, V = FY - IY;
			const float ZA = (float)H[IY * Num + IX], ZB = (float)H[IY * Num + IX + 1];
			const float ZC = (float)H[(IY + 1) * Num + IX], ZD = (float)H[(IY + 1) * Num + IX + 1];
			if (U + V <= 1.f) return ZA + U * (ZB - ZA) + V * (ZC - ZA);
			return ZD + (1.f - U) * (ZC - ZD) + (1.f - V) * (ZB - ZD);
		};
		// P98e：不再改写 9.77m 高度场节点（节点太粗，斜坡三角面必切进水面），改为登记解析池塘参数：
		//   WaterR=1050（水线半径）、R=2400（岸坡与原地形融合外径）、Depth=60（池心水深）；
		//   WZ = 外径 2.4m 处 32 方位原始地形最低点 − 8cm。真正的碗底/岸坡由 SinaiPondHeightAdjustCm
		//   在 SinaiGridCmImpl/SinaiCoarseGridCmImpl 采样时解析给出（分辨率与渲染细网格解耦），
		//   再配合 P71 在池塘所在 tile 内 4× 加密（2.44m）渲染出圆滑封闭的池岸，水面按水线半径圆盘贴合。
		struct FPondSeed { int32 CX, CY; float X, Y; };
		const FPondSeed Seeds[2] = {
			{ 206, 169, 2070700.f, 1694661.f },
			{ 206, 166, 2070638.f, 1661853.f }
		};
		for (int32 S = 0; S < 2; ++S)
		{
			FSinaiPondSite Site;
			Site.CellX = Seeds[S].CX; Site.CellY = Seeds[S].CY;
			Site.X = Seeds[S].X;
			Site.Y = Seeds[S].Y;
			Site.WaterR = 1050.f;
			Site.R = 2400.f;
			Site.Depth = 60.f;
			const float H0 = SampleOriginal(Site.X, Site.Y);
			float RimMin = 1.e9f;
			for (int32 A = 0; A < 32; ++A)
			{
				const float Ang = A * 0.19634954f;
				RimMin = FMath::Min(RimMin, SampleOriginal(Site.X + FMath::Cos(Ang) * Site.R, Site.Y + FMath::Sin(Ang) * Site.R));
			}
			Site.WaterZ = RimMin - 8.f;
			Sites.Add(Site);
			UE_LOG(LogTemp, Display, TEXT("[Fuel] SinaiOasisPond analytic site=(%.0f,%.0f) WaterR=%.0f RimR=%.0f H0=%.1f RimMin=%.1f WZ=%.1f Depth=%.1f"), Site.X, Site.Y, Site.WaterR, Site.R, H0, RimMin, Site.WaterZ, Site.Depth);
		}
	}

	// P98e 绿洲池塘解析高度（RawZ 为未叠加池塘的原地形三角插值高度）：
	//   r<=WaterR：抛物面碗底 WZ − Depth*(1−(r/WaterR)^2)，水线处恰好等于 WZ；
	//   WaterR<r<RimR：从 WZ 快速抬起的岸坡 BankZ=WZ+HB*(1−(1−T)^2)（水线处斜率约 2*HB/(RimR−WaterR)，岸唇立起防穿帮），
	//   外半段平滑过渡到原地形（下限抬到 WZ+6 保证岸外不低过水面）；r>=RimR：原地形。
	//   解析面与采样网格分辨率无关，由 2.44m 加密 tile 渲染，水面圆盘不再被地形斜边裁剪。
	inline float SinaiPondHeightAdjustCm(float X, float Y, float RawZ)
	{
		const TArray<FSinaiPondSite>& Sites = SinaiPondSites();
		for (const FSinaiPondSite& Site : Sites)
		{
			const float Dx = X - Site.X, Dy = Y - Site.Y;
			const float R2 = Dx * Dx + Dy * Dy;
			if (R2 >= Site.R * Site.R) continue;
			const float RR = FMath::Sqrt(R2);
			const float Rw = Site.WaterR;
			if (RR <= Rw)
			{
				const float Q = RR / Rw;
				return Site.WaterZ - Site.Depth * (1.f - Q * Q);
			}
			const float T = (RR - Rw) / FMath::Max(1.f, Site.R - Rw);
			const float HB = 25.f;
			const float BankZ = Site.WaterZ + HB * (1.f - FMath::Square(1.f - T));
			const float Wb = FMath::SmoothStep(0.55f, 1.f, T);
			const float OrigClamp = FMath::Max(RawZ, Site.WaterZ + 6.f);
			return FMath::Lerp(BankZ, OrigClamp, Wb);
		}
		return RawZ;
	}

// 返回进程级唯一的高度场单例
inline 	FSinaiHeightField& SinaiField()
	{
		static FSinaiHeightField F;
		return F;
	}

// ----------------------------------------------------------------------------
// 函数：SinaiGridCmImpl
// 作用：在 4097×4097 细高度场网格上，对世界坐标 (X,Y) 做“三角面”插值得到高度（厘米）。
// 说明：把 (X,Y) 换算为浮点格坐标 (FX,FY)，取所在格四角 ZA/ZB/ZC/ZD；
//   以对角线 B(IX+1,IY)—C(IX,IY+1) 把格子分成两个三角形（U+V≤1 取左下三角，否则右上三角），
//   在对应三角形平面内线性插值；越界坐标夹到网格内。
// ----------------------------------------------------------------------------
inline 	float SinaiGridCmImpl(float X, float Y)
	{
		FSinaiHeightField& F = SinaiField();
		F.Ensure();
		if (F.Num < 2) return 0.f;
		const int32 Cells = F.Num - 1;
		const float Half = FuelConst::SinaiHalfCm;
		const float Step = (Half * 2.f) / static_cast<float>(Cells);
		float FX = (X - (FuelConst::SinaiOriginXCm - Half)) / Step;
		float FY = (Y + Half) / Step;
		FX = FMath::Clamp(FX, 0.f, static_cast<float>(Cells) - 1e-3f);
		FY = FMath::Clamp(FY, 0.f, static_cast<float>(Cells) - 1e-3f);
		const int32 IX = FMath::FloorToInt(FX);
		const int32 IY = FMath::FloorToInt(FY);
		const float U = FX - IX;
		const float V = FY - IY;
		const int32* G = F.H.GetData();
		// ── 取格子四角高度（ZA 左下、ZB 右下、ZC 左上、ZD 右上）──
		const float ZA = static_cast<float>(G[IY * F.Num + IX]);
		const float ZB = static_cast<float>(G[IY * F.Num + IX + 1]);
		const float ZC = static_cast<float>(G[(IY + 1) * F.Num + IX]);
		const float ZD = static_cast<float>(G[(IY + 1) * F.Num + IX + 1]);
		float RawZ;
		if (U + V <= 1.f) RawZ = ZA + U * (ZB - ZA) + V * (ZC - ZA);
		else RawZ = ZD + (1.f - U) * (ZC - ZD) + (1.f - V) * (ZB - ZD);
		return SinaiPondHeightAdjustCm(X, Y, RawZ);
	}

	// Height of the *rendered* Sinai terrain triangles (BuildTerrain rasterises a 2049^2 vertex grid = every 2nd node of
	// the 4097^2 height field, 19.5 m cells, diagonal B(IX+1,IY) -> C(IX,IY+1)). Every ground-hugging element — vehicle
	// physics, road ribbon, verge strips, aprons, sidewalks, props and particles — samples THIS so nothing sinks into
	// or floats above the visible triangles (the fine bilinear field differs from the triangles by up to +-45 cm / 1.5 m).
// ----------------------------------------------------------------------------
// 函数：SinaiCoarseGridCmImpl
// 作用：返回“实际渲染的西奈地形三角面”高度（厘米）。
// 原理：BuildTerrain 只取细网格的偶数节点（2049² 顶点，格距约 19.5m，单元格对角线 B→C），
//   本函数把 (X,Y) 映射到粗格，采样四角原始细网格节点 ZA/ZB/ZC/ZD 后做与渲染一致的三角插值。
// 说明：若高度场不是 2×(粗格数)+1 的尺寸（数据不匹配）则回退到细网格插值 SinaiGridCmImpl。
//   车辆物理、路面带、路肩、摆件、粒子全部用此高度，避免与可见三角面相差 ±45cm~1.5m 而穿模/悬浮。
// ----------------------------------------------------------------------------
inline 	float SinaiCoarseGridCmImpl(float X, float Y)
	{
		FSinaiHeightField& F = SinaiField();
		F.Ensure();
		if (F.Num < 4) return 0.f;
		const int32 FineCells = F.Num - 1;
		const int32 CoarseCells = FuelConst::SinaiTerrainCells;
		if (FineCells != CoarseCells * 2) return SinaiGridCmImpl(X, Y);
		const float Half = FuelConst::SinaiHalfCm;
		const float Step = (Half * 2.f) / static_cast<float>(CoarseCells);
		float FX = (X - (FuelConst::SinaiOriginXCm - Half)) / Step;
		float FY = (Y + Half) / Step;
		FX = FMath::Clamp(FX, 0.f, static_cast<float>(CoarseCells) - 1e-3f);
		FY = FMath::Clamp(FY, 0.f, static_cast<float>(CoarseCells) - 1e-3f);
		const int32 IX = FMath::FloorToInt(FX);
		const int32 IY = FMath::FloorToInt(FY);
		const float U = FX - IX;
		const float V = FY - IY;
		const int32* G = F.H.GetData();
		const int32 S = F.Num;
		// ── 粗格四角对应细网格下标 (2·IX, 2·IY)，即渲染顶点实际使用的高度 ──
		const int32 X0 = IX * 2, Y0 = IY * 2;
		const float ZA = static_cast<float>(G[Y0 * S + X0]);
		const float ZB = static_cast<float>(G[Y0 * S + X0 + 2]);
		const float ZC = static_cast<float>(G[(Y0 + 2) * S + X0]);
		const float ZD = static_cast<float>(G[(Y0 + 2) * S + X0 + 2]);
		float RawZ;
		if (U + V <= 1.f) RawZ = ZA + U * (ZB - ZA) + V * (ZC - ZA);
		else RawZ = ZD + (1.f - U) * (ZC - ZD) + (1.f - V) * (ZB - ZD);
		return SinaiPondHeightAdjustCm(X, Y, RawZ);
	}

	// ----------------------------------------------------------------------------
	// P71 高精度地形流式细面：细高度矩形（中心 XY + 半宽 cm + 激活标志）
	//   由 AFuelSinaiMap 在游戏线程写入（InitNearTerrainPatch / UpdateNearTerrainPatch），
	//   物理、散布、沙盒等工作线程并发读取；高度场本身预热后即不可变，共享的只有矩形状态。
	//   relaxed 序即可：丢失一帧矩形归属不会造成穿模/UB，只是一帧内高度口径略偏。
	//   未激活时（加载期 / 地图未建）HalfCm<=0，SinaiPatchContains 恒 false → 全图保持原粗网格行为。
	// ----------------------------------------------------------------------------
	inline std::atomic<int32> g_SinaiPatchActive{0};
	inline std::atomic<float> g_SinaiPatchCX{0.f};
	inline std::atomic<float> g_SinaiPatchCY{0.f};
	inline std::atomic<float> g_SinaiPatchHalfCm{0.f};

	// 写入补丁矩形（bActive=false 时半宽清 0，等价于现状）
	inline void SinaiPatchSetRect(float CX, float CY, float HalfCm, bool bActive)
	{
		g_SinaiPatchCX.store(CX, std::memory_order_relaxed);
		g_SinaiPatchCY.store(CY, std::memory_order_relaxed);
		g_SinaiPatchHalfCm.store(HalfCm, std::memory_order_relaxed);
		g_SinaiPatchActive.store(bActive ? 1 : 0, std::memory_order_relaxed);
	}

	// 补丁是否已激活（加载期 / 未建补丁前为 false）
	inline bool SinaiPatchActive()
	{
		return g_SinaiPatchActive.load(std::memory_order_relaxed) != 0;
	}

	// (X,Y) 是否落在当前补丁矩形内（切比雪夫半宽）
	inline bool SinaiPatchContains(float X, float Y)
	{
		const float H = g_SinaiPatchHalfCm.load(std::memory_order_relaxed);
		if (H <= 0.f) return false;
		const float CX = g_SinaiPatchCX.load(std::memory_order_relaxed);
		const float CY = g_SinaiPatchCY.load(std::memory_order_relaxed);
		return FMath::Abs(X - CX) <= H && FMath::Abs(Y - CY) <= H;
	}
}

using namespace FuelTypesLocal;
