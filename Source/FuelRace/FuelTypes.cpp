// ============================================================================
// 文件：FuelTypes.cpp
// 所属模块：基础类型 / 地形查询实现（FFuelTerrain）
// 文件职责：
//   实现 FFuelTerrain 命名空间对外声明的全部地形查询：
//   - 主世界 Prime Ridge：解析高度 RawHeightCm（FBM + 沙丘海 + 红峡谷台地 + 火山盆地 +
//     北部高山 + 环形山墙）、雕刻路面后的 HeightCm、法线 NormalAt、路面遮罩 TrackMaskAt、
//     积雪 SnowAmountAt、生物群系 BiomeAt/BiomeName、顶点颜色 ColorAt、抓地 GripAt；
//   - 西奈 40km 地图：SinaiMeshHeightCm / SinaiRawHeightCm / SinaiColorAt / SinaiGripAt /
//     SinaiTrackMaskAt 及本地米<->世界厘米坐标换算。
// 关键约定：
//   - 所有坐标单位为厘米；内部把 X、Y 除以 100 得到“米”再做噪声采样；
//   - 西奈地图（X > SinaiThresholdXCm）的地形完全由预制高度场（Content/Data/SinaiHeight.bin，
//     经 SinaiHeightField 加载）驱动，不再用程序噪声；
//   - 具体噪声/高度场实现放在 FuelTypesInternal.h（FFuelTerrainInternal 内部接口）。
// ============================================================================

#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiMeshHeightCm
// 作用：返回西奈地图“实际渲染地形网格”的高度（厘米）。
// 说明：直接委托 SinaiCoarseGridCmImpl —— 在与渲染一致的 4097×4097 高度场格点上做三角插值，
//       物理、路面、摆件、散布都以它为准，避免与屏幕上的三角面不一致而穿模/浮空。
// ----------------------------------------------------------------------------
float FFuelTerrain::SinaiMeshHeightCm(float X, float Y)
{
	// P71：细高度矩形内返回细网格插值（与可见的 9.77m 流式细面一致）；矩形外保持粗网格行为不变。
	if (FuelTypesLocal::SinaiPatchActive() && FuelTypesLocal::SinaiPatchContains(X, Y))
	{
		return SinaiGridCmImpl(X, Y);
	}
	return SinaiCoarseGridCmImpl(X, Y);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SinaiFineHeightCm
// 作用：P79：不受 P71 流式 patch 激活状态影响，始终返回 4097² 细网格三角插值高度。
// 说明：P71 近景可见地形是 9.77m 细网格；静态地表贴片（发车区垫、引导线、路肩）与沙暴沙床在
//       patch 尚未激活时构建，若走 SinaiMeshHeightCm 会取到 19.5m 粗网格高度，patch 激活后与可见
//       细面错位形成大面积贴图碎块。此接口供这些网格始终按细面高度对齐。
// ----------------------------------------------------------------------------
float FFuelTerrain::SinaiFineHeightCm(float X, float Y)
{
	return FuelTypesLocal::SinaiGridCmImpl(X, Y);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::RawHeightCm
// 作用：主世界 Prime Ridge 的“原始解析高度”（厘米，未雕刻赛道）。
// 组成（单位：米，U=X/100、V=Y/100）：
//   基础起伏  7 + 4.2×FBM(低频) + 5.5×FBM(中频)
//   南部沙丘海  WDune 权重 ×（6 + 10×山脊噪声 + 两向正弦波 + 贴图级 FBM）
//   西部红峡谷台地  WWest 权重 ×（16 + 20×CN + 地层正弦条带 + 8×山脊噪声）
//   东部火山盆地与火山渣锥  WEast 权重 ×（8 + 8×FBM + 高斯锥 42m）
//   北部高山区  WNorth 权重 ×（24 + 32×FBM + 42×RN²）
//   外围环形山墙  切比雪夫距离在 1030..1300m 处平滑抬升到 125m+，把 2.6km 盆地封闭起来
// 返回：max(高度×100, 250cm)，保证不出现低于 2.5m 的洼地。
// ----------------------------------------------------------------------------
float FFuelTerrain::RawHeightCm(float X, float Y)
{
	if (IsSinaiX(X)) return SinaiRawHeightCm(X, Y);
	const float U = X * 0.01f;
	const float V = Y * 0.01f;

	float H = 7.0f + 4.2f * Fbm(U * 0.0016f + 3.1f, V * 0.0016f - 1.7f, 4, 11);
	H += 5.5f * (0.5f + 0.5f * Fbm(U * 0.0031f + 9.2f, V * 0.0031f + 2.4f, 3, 23));

	// Southern dune sea
	// ── 南部沙丘海：V 越小权重越大（V<-340m 全权重，V>20m 为 0）──
	const float WDune = 1.f - SS(-340.f, 20.f, V);
	const float Ridge = Ridged(U * 0.0042f + 1.2f, V * 0.0042f + 4.1f, 3, 31);
	const float Waves = 1.8f * FMath::Sin(U * 0.020f + V * 0.011f) + 1.1f * FMath::Sin(V * 0.034f - U * 0.007f);
	H += WDune * (6.f + 10.f * Ridge + Waves + 2.5f * Fbm(U * 0.009f, V * 0.009f, 2, 41));

	// Western red canyon terraces
	const float WWest = (1.f - SS(-480.f, -240.f, U)) * SS(-460.f, -320.f, V) * (1.f - SS(460.f, 600.f, V));
	const float CN = 0.5f + 0.5f * Fbm(U * 0.0034f + 5.5f, V * 0.0034f + 8.2f, 4, 53);
	// ── 西部红峡谷台地：U∈[-480,-240]m 以西、V 在 [-460,600]m 之间的带状区域 ──
	const float Strata = 4.f * FMath::Sin(CN * 9.f + H * 0.06f);
	H += WWest * (16.f + 20.f * CN + 3.f * Strata + 8.f * Ridged(U * 0.006f, V * 0.006f, 2, 59));

	// Eastern volcanic basin and cinder cone
	const float WEast = SS(240.f, 400.f, U) * SS(-180.f, -60.f, V) * (1.f - SS(620.f, 820.f, V));
	// ── 东部火山盆地：U>240m、V 在 [-180,820]m 之间；火山渣锥位于 (520,360)m，高斯半径约 190m ──
	const float ConeD = FVector2D((U - 520.f) / 190.f, (V - 360.f) / 190.f).Size();
	const float Cone = FMath::Exp(-ConeD * ConeD * 2.2f) * 42.f;
	H += WEast * (8.f + 8.f * (0.5f + 0.5f * Fbm(U * 0.0045f + 2.2f, V * 0.0045f + 7.7f, 3, 61)) + Cone);

	// Northern alpine massif
	// ── 北部高山：V 从 230m 到 560m 平滑渐入 ──
	const float WNorth = SS(230.f, 560.f, V);
	const float RN = Ridged(U * 0.0023f + 4.f, V * 0.0023f + 8.f, 4, 71);
	const float NBase = 24.f + 32.f * (0.5f + 0.5f * Fbm(U * 0.0021f + 7.3f, V * 0.0021f + 2.1f, 4, 73)) + 42.f * RN * RN;
	H += WNorth * NBase;

	// Surrounding mountain wall (Chebyshev boundary) keeps the 2.6 km basin enclosed.
	const float Edge = FMath::Max(FMath::Abs(U), FMath::Abs(V));
	// ── 外围环形山墙：以 max(|U|,|V|) 的切比雪夫距离判断边界，1030m 起抬升、1300m 封顶 ──
	const float BW = SS(1030.f, 1300.f, Edge);
	const float BRidge = Ridged(U * 0.0024f + 10.f, V * 0.0024f + 3.f, 3, 83);
	H += BW * (125.f + 55.f * (0.5f + 0.5f * Fbm(U * 0.002f, V * 0.002f, 3, 89)) + 30.f * BRidge);

	return FMath::Max(H * 100.f, 250.f);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::HeightCm
// 作用：返回“最终地形高度”（厘米）——主世界会沿赛道把地形雕刻/压平到赛道采样高度，
//       西奈地图则直接等于渲染网格高度（其通道已在烘焙高度场时预先整形）。
// 参数：X、Y 世界厘米坐标。
// 算法：
//   1. 西奈区域（IsSinaiX）直接返回 SinaiCoarseGridCmImpl；
//   2. 主世界先取 RawHeightCm，再遍历 Event 1..N 的所有赛道采样点，找半径 TrackShoulder 内
//      最近采样点，按距离做 smoothstep 权重（0.95 强度）把地形高度向赛道高度插值，
//      实现“路面压平、路肩平滑过渡”。
// ----------------------------------------------------------------------------
float FFuelTerrain::HeightCm(float X, float Y)
{
	FFuelTracks::EnsureInit();
	FTrackStore& S = Store();
	// The Sinai rally map lives far east of Prime Ridge. Its drivable corridor is already graded into the
	// baked Gaea height field (Tools/gaea/compose_sinai_height.py), so HeightCm == SinaiMeshHeightCm here:
	// physics, road ribbon, props and the rendered terrain triangles all sample the same surface (the
	// 2049-vertex coarse triangle mesh that BuildTerrain actually draws, not the finer bilinear field).
	if (IsSinaiX(X))
	{
		// P71：细高度矩形内用细网格插值，与可见流式细面保持一致；矩形外仍是原粗网格三角面高度。
		if (FuelTypesLocal::SinaiPatchActive() && FuelTypesLocal::SinaiPatchContains(X, Y))
		{
			return SinaiGridCmImpl(X, Y);
		}
		return SinaiCoarseGridCmImpl(X, Y);
	}
	// ── 主世界：在赛道采样点中找最近点（只扫描 TrackShoulder 半径内的点）──
	float H = RawHeightCm(X, Y);
	float BestD2 = TrackShoulder * TrackShoulder;
	float BestZ = H;
	bool bFound = false;
	for (int32 TI = 1; TI < S.Tracks.Num(); ++TI)
	{
		for (const FVector& P : S.Tracks[TI].Samples)
		{
			const float DX = P.X - X;
			const float DY = P.Y - Y;
			const float D2 = DX * DX + DY * DY;
			if (D2 < BestD2)
			{
				BestD2 = D2;
				BestZ = P.Z;
				bFound = true;
			}
		}
	}
	if (bFound)
	{
		// ── 权重：距赛道中心线 < TrackHalfWidth 时为 1（完全贴合赛道高度），到 TrackShoulder 渐变为 0 ──
		const float W = 1.f - SS(TrackHalfWidth, TrackShoulder, FMath::Sqrt(BestD2));
		H = FMath::Lerp(H, BestZ, W * 0.95f);
	}
	return H;
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::NormalAt
// 作用：用中心差分（±140cm）求 (X,Y) 处地形单位法线（Z 向上）。
// ----------------------------------------------------------------------------
FVector FFuelTerrain::NormalAt(float X, float Y)
{
	const float D = 140.f;
	const float HL = HeightCm(X - D, Y);
	const float HR = HeightCm(X + D, Y);
	const float HD = HeightCm(X, Y - D);
	const float HU = HeightCm(X, Y + D);
	return FVector(-(HR - HL) / (2.f * D), -(HU - HD) / (2.f * D), 1.f).GetSafeNormal();
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::TrackMaskAt
// 作用：返回 (X,Y) 处的“赛道路面遮罩”0..1（1 = 在路面中心线上，0 = 超出路肩）。
// 说明：西奈区域用 Event 0 的赛道采样；主世界用 Event 1 及之后的赛道；
//       遮罩用于地表着色、抓地加成、散布避让等。算法与 HeightCm 的权重一致。
// ----------------------------------------------------------------------------
float FFuelTerrain::TrackMaskAt(float X, float Y)
{
	FFuelTracks::EnsureInit();
	FTrackStore& S = Store();
	if (IsSinaiX(X))
	{
		float BestD2 = TrackShoulder * TrackShoulder;
		for (const FVector& P : S.Tracks[0].Samples)
		{
			const float DX = P.X - X;
			const float DY = P.Y - Y;
			BestD2 = FMath::Min(BestD2, DX * DX + DY * DY);
		}
		return 1.f - SS(TrackHalfWidth, TrackShoulder, FMath::Sqrt(BestD2));
	}
	float BestD2 = TrackShoulder * TrackShoulder;
	for (int32 TI = 1; TI < S.Tracks.Num(); ++TI)
	{
		for (const FVector& P : S.Tracks[TI].Samples)
		{
			const float DX = P.X - X;
			const float DY = P.Y - Y;
			BestD2 = FMath::Min(BestD2, DX * DX + DY * DY);
		}
	}
	return 1.f - SS(TrackHalfWidth, TrackShoulder, FMath::Sqrt(BestD2));
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::SnowAmountAt
// 作用：主世界积雪覆盖量 0..1（西奈恒为 0）。
// 规则：北部（V>470m）且海拔越高雪越多；超过 6000m 的高峰几乎全雪；外围山墙高海拔也有雪；
//       再乘以一层低频噪声让雪线参差不齐。
// ----------------------------------------------------------------------------
float FFuelTerrain::SnowAmountAt(float X, float Y)
{
	if (IsSinaiX(X)) return 0.f;
	FFuelTracks::EnsureInit();
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	const float Raw = HeightCm(X, Y) * 0.01f;
	float Snow = SS(470.f, 660.f, V) * SS(1100.f, 3800.f, Raw);
	Snow += SS(6000.f, 9000.f, Raw) * 0.9f;
	Snow += SS(1030.f, 1220.f, FMath::Max(FMath::Abs(U), FMath::Abs(V))) * SS(7500.f, 11000.f, Raw) * 0.8f;
	const float N = 0.5f + 0.5f * Fbm(U * 0.008f + 2.f, V * 0.008f + 8.f, 2, 97);
	Snow *= 0.65f + 0.35f * N;
	return FMath::Clamp(Snow, 0.f, 1.f);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::BiomeAt
// 作用：判断 (X,Y) 所属生物群系/赛段区域。
// 说明：西奈地图返回距该点最近赛道所属赛段对应的 EFuelBiome::SinaiXxx（SinaiStart + 序数）；
//       主世界按纬度/区域权重依次判定 高山(Alpine) > 红峡谷(Canyon) > 火山盆地(Basalt) >
//       基地(Hub，距 (0,-20)m 190m 内) > 默认沙丘(Dunes)。
// ----------------------------------------------------------------------------
EFuelBiome FFuelTerrain::BiomeAt(float X, float Y)
{
	if (IsSinaiX(X))
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		int32 BestK = 0;
		SinaiNearestStageM(G, LX, LY, BestK, D);
		return static_cast<EFuelBiome>(static_cast<uint8>(EFuelBiome::SinaiStart) + FMath::Clamp(BestK, 0, FuelConst::SinaiStageCount - 1));
	}
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	const float HubD = FVector2D(U, V + 20.f).Size();
	const float WWest = (1.f - SS(-480.f, -240.f, U)) * SS(-460.f, -320.f, V) * (1.f - SS(460.f, 600.f, V));
	const float WEast = SS(240.f, 400.f, U) * SS(-180.f, -60.f, V) * (1.f - SS(620.f, 820.f, V));
	if (V > 420.f) return EFuelBiome::Alpine;
	if (WWest > 0.52f) return EFuelBiome::Canyon;
	if (WEast > 0.48f) return EFuelBiome::Basalt;
	if (HubD < 190.f) return EFuelBiome::Hub;
	return EFuelBiome::Dunes;
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::BiomeName
// 作用：把生物群系枚举翻译为本地化显示名（FFuelLoc::T 按当前语言查表）。
// 说明：HUD 每帧会把结果写入 CurrentZone / SurfaceName，因此在源头就完成本地化。
// ----------------------------------------------------------------------------
FString FFuelTerrain::BiomeName(EFuelBiome Biome)
{
	// Localised at the source: the HUD stores the returned name in CurrentZone / SurfaceName every tick.
	switch (Biome)
	{
	case EFuelBiome::Hub: return FFuelLoc::T(TEXT("BASE CAMP"));
	case EFuelBiome::Dunes: return FFuelLoc::T(TEXT("EMBER DUNES"));
	case EFuelBiome::Canyon: return FFuelLoc::T(TEXT("RED MESA"));
	case EFuelBiome::Basalt: return FFuelLoc::T(TEXT("BLACK BASIN"));
	case EFuelBiome::Alpine: return FFuelLoc::T(TEXT("CROWN RANGE"));
	case EFuelBiome::SinaiStart: return FFuelLoc::T(TEXT("GULF OF SUEZ HIGHWAY"));
	case EFuelBiome::SinaiDunes: return FFuelLoc::T(TEXT("HIGH DUNES"));
	case EFuelBiome::SinaiCanyon: return FFuelLoc::T(TEXT("ROCK CANYON"));
	case EFuelBiome::SinaiCoast: return FFuelLoc::T(TEXT("RED SEA COAST"));
	case EFuelBiome::SinaiWadi: return FFuelLoc::T(TEXT("DRY RIVERBED"));
	case EFuelBiome::SinaiSalt: return FFuelLoc::T(TEXT("SALT FLAT"));
	case EFuelBiome::SinaiMountain: return FFuelLoc::T(TEXT("MOUNTAIN CLIMB"));
	case EFuelBiome::SinaiMaze: return FFuelLoc::T(TEXT("DUNE MAZE"));
	case EFuelBiome::SinaiGravel: return FFuelLoc::T(TEXT("GRAVEL ATTACK"));
	case EFuelBiome::SinaiCity: return FFuelLoc::T(TEXT("SHARM EL-SHEIKH"));
	default: return FFuelLoc::T(TEXT("WASTELAND"));
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::ColorAt
// 作用：返回地形顶点颜色（主世界程序调色板；西奈委托 SinaiColorM 按分层权重/高度着色）。
// 调色逻辑（线性空间）：基础荒漠土黄 -> 基地周围灌木深绿 -> 红台地（带水平地层条带） ->
//   黑盆地玄武岩（带锈色灰脉）-> 高山岩灰 -> 积雪 -> 外围山墙深色 -> 赛道路面压实的深褐土。
// ----------------------------------------------------------------------------
FLinearColor FFuelTerrain::ColorAt(float X, float Y)
{
	if (IsSinaiX(X))
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		return SinaiColorM(LX, LY, HeightCm(X, Y) * 0.01f);
	}
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	const float H = HeightCm(X, Y) * 0.01f;
	const float N1 = 0.5f + 0.5f * Fbm(U * 0.007f + 1.3f, V * 0.007f + 4.7f, 3, 101);
	const float N2 = 0.5f + 0.5f * Fbm(U * 0.018f + 6.1f, V * 0.018f + 2.9f, 2, 107);

	const float Edge = FMath::Max(FMath::Abs(U), FMath::Abs(V));
	const float BW = SS(1080.f, 1300.f, Edge);
	const float WWest = (1.f - SS(-480.f, -240.f, U)) * SS(-460.f, -320.f, V) * (1.f - SS(460.f, 600.f, V));
	const float WEast = SS(240.f, 400.f, U) * SS(-180.f, -60.f, V) * (1.f - SS(620.f, 820.f, V));
	const float WNorth = SS(240.f, 560.f, V);
	const float HubD = FVector2D(U, V + 20.f).Size();
	const float WHub = (1.f - SS(140.f, 300.f, HubD)) * (1.f - WWest) * (1.f - WEast) * (1.f - WNorth);

	// Saturated linear-space palette; vertex color feeds the terrain material directly.
	FLinearColor Col(0.50f + 0.12f * N1, 0.235f + 0.065f * N1, 0.085f + 0.025f * N2, 1.f);

	const FLinearColor Scrub(0.17f + 0.07f * N2, 0.16f + 0.05f * N1, 0.075f + 0.03f * N2, 1.f);
	Col = FMath::Lerp(Col, Scrub, WHub * 0.88f);

	// Red mesa: horizontal strata caught in the vertex colors.
	const float Band = 0.80f + 0.20f * FMath::Sin(H * 0.21f + N1 * 5.f);
	const FLinearColor Mesa((0.44f + 0.10f * N1) * Band, (0.115f + 0.035f * N2) * Band, (0.04f + 0.015f * N1) * Band, 1.f);
	Col = FMath::Lerp(Col, Mesa, FMath::Clamp(WWest * 0.96f, 0.f, 1.f));

	// Black basin: basalt with rusty ash veins.
	const float Vein = FMath::Pow(FMath::Abs(FMath::Sin(U * 0.027f + V * 0.019f + N1 * 4.5f)), 6.f);
	const FLinearColor Basalt(0.045f + 0.05f * N2 + 0.20f * Vein, 0.05f + 0.05f * N1 + 0.035f * Vein, 0.062f + 0.06f * N1, 1.f);
	Col = FMath::Lerp(Col, Basalt, FMath::Clamp(WEast * 0.95f, 0.f, 1.f));

	// Alpine rock
	const FLinearColor AlpineRock(0.075f + 0.055f * N1, 0.085f + 0.06f * N1, 0.105f + 0.075f * N2, 1.f);
	Col = FMath::Lerp(Col, AlpineRock, FMath::Clamp(WNorth * 0.94f, 0.f, 1.f));

	// Snow cap
	const float Snow = SnowAmountAt(X, Y);
	const FLinearColor SnowCol(0.78f + 0.10f * N2, 0.84f + 0.09f * N2, 0.94f + 0.04f * N1, 1.f);
	Col = FMath::Lerp(Col, SnowCol, Snow);

	// Outer mountain wall
	const FLinearColor BorderCol(0.055f + 0.035f * N1, 0.06f + 0.035f * N1, 0.075f + 0.045f * N1, 1.f);
	Col = FMath::Lerp(Col, BorderCol, BW * 0.86f);

	// Packed dirt shoulder surrounding the carved racing line.
	const float TM = TrackMaskAt(X, Y);
	Col = FMath::Lerp(Col, FLinearColor(0.235f, 0.175f, 0.105f, 1.f), TM * 0.55f);

	return FLinearColor(FMath::Clamp(Col.R, 0.f, 1.f), FMath::Clamp(Col.G, 0.f, 1.f), FMath::Clamp(Col.B, 0.f, 1.f), 1.f);
}

// ----------------------------------------------------------------------------
// 函数：FFuelTerrain::GripAt
// 作用：返回 (X,Y) 处地面抓地系数（基准 1.0；西奈委托 SinaiGripM）。
// 规则：赛道路面 +0.08（更抓地）；积雪向 0.78 过渡；南部低海拔松散沙丘略降到 0.93。
// ----------------------------------------------------------------------------
float FFuelTerrain::GripAt(float X, float Y)
{
	if (IsSinaiX(X)) return SinaiGripM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f);
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	float G = 1.0f;
	const float TM = TrackMaskAt(X, Y);
	G += TM * 0.08f;
	const float Raw = HeightCm(X, Y) * 0.01f;
	const float Snow = SnowAmountAt(X, Y);
	G = FMath::Lerp(G, 0.78f, Snow * 0.9f);
	if (Raw < 2200.f && V < -160.f)
	{
		// Loose dune sand bleeds a little grip.
		const float Dune = 1.f - SS(-340.f, -180.f, V);
		G = FMath::Lerp(G, 0.93f, Dune * 0.55f * (1.f - TM));
	}
	return G;
}

// 水面高度（厘米）：主世界统一为 -2000cm，低于此高度判定为海/水面
float FFuelTerrain::WaterLevelCm()
{
	return -2000.f;
}

// 判断世界 X 是否属于西奈地图范围（X > SinaiThresholdXCm，即主世界以东约 1.6km 外）
bool FFuelTerrain::IsSinaiX(float X) { return X > FuelConst::SinaiThresholdXCm; }

// 西奈本地米坐标 (LX, LY) -> 世界厘米坐标：X = SinaiOriginXCm + LX×100，Y = LY×100，Z 原样传回
FVector FFuelTerrain::SinaiLocalToWorldCm(float LX, float LY, float ZCm)
{
	return FVector(FuelConst::SinaiOriginXCm + LX * 100.f, LY * 100.f, ZCm);
}

// 世界厘米坐标 -> 西奈本地米坐标 (lx, ly)（与 SinaiLocalToWorldCm 互逆）
FVector2D FFuelTerrain::SinaiWorldToLocalM(const FVector& WorldCm)
{
	return FVector2D((WorldCm.X - FuelConst::SinaiOriginXCm) * 0.01f, WorldCm.Y * 0.01f);
}

// 西奈原始高度（厘米）：直接查预烘焙高度场网格（SinaiGridCmImpl）
float FFuelTerrain::SinaiRawHeightCm(float X, float Y)
{
	return SinaiGridCmImpl(X, Y);
}

// 西奈地表颜色：转为本地米后按分层权重/高度计算（SinaiColorM）
FLinearColor FFuelTerrain::SinaiColorAt(float X, float Y)
{
	return SinaiColorM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f, HeightCm(X, Y) * 0.01f);
}

// 西奈抓地系数：按本地米坐标查表（SinaiGripM）
float FFuelTerrain::SinaiGripAt(float X, float Y)
{
	return SinaiGripM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f);
}

// 西奈路面遮罩：按本地米坐标查表（SinaiMaskM）——P66-4 改走 AABB 剪枝的单次遍历（与 SinaiMaskM 同口径）
float FFuelTerrain::SinaiTrackMaskAt(float X, float Y)
{
	int32 Sg = 0;
	float DistCm = 0.f, Mask = 0.f;
	SinaiNearestAndMask(X, Y, Sg, DistCm, Mask);
	return Mask;
}
