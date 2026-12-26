// ============================================================================
// 文件：FuelWorldInternal.h
// 所属模块：世界（World 内部公共工具，仅 World 相关 .cpp 包含）
// 文件职责：
//   - SlotKey：把材质槽名规范化为小写去分隔符的键（用于材质/MID 缓存查找）；
//   - MeshPath：按模型名拼出 /Game/FuelRace/Meshes/<Name>.<Name> 并缓存；
//   - SunDirectionFromHour：按 24 小时制时刻与纬度/赤纬计算太阳方向与高度角（简化 NOAA/Meeus 天文公式）；
//   - PickAutoWeather：按“天序号 + 4 小时时段”确定性挑选自动天气（西奈：晴/沙尘暴/雷雨，无暴风雪）；
//   - FFootCircle / RockFootprintCircles：从岩石网格俯视顶点足迹推导紧凑的圆形碰撞体
//     （只统计地形上方 30cm..420cm 高度带内的顶点，避免埋在地下的岩板下半部分也生成碰撞）。
// 说明：函数放在 FuelWorldLocal 命名空间，inline 供多个编译单元包含；匿名命名空间部分为文件内私有。
// ============================================================================

#pragma once

namespace FuelWorldLocal
{
	// 规范化材质槽名：转小写并去掉空格、下划线、连字符、点号（如 "Sign Front" -> "signfront"），作为 MID 缓存的键
	inline FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		S.ReplaceInline(TEXT("."), TEXT(""));
		return S;
	}

	// 按模型名拼出资源对象路径 /Game/FuelRace/Meshes/<Name>.<Name>，用静态 TMap 缓存并返回稳定指针
	inline const TCHAR* MeshPath(const TCHAR* Name)
	{
		static TMap<FString, FString> Cache;
		const FString N(Name);
		if (const FString* Found = Cache.Find(N)) return **Found;
		const FString P = FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name);
		FString& Stored = Cache.Add(N, P);
		return *Stored;
	}

	namespace
	{
		// Astronomical sun position for a 24h clock (low-precision NOAA/meeus-style formula used by Simple Day/Night Cycle):
		// hour angle H = (Hour - 12) * 15 deg; sin(elev) = sin(lat) sin(dec) + cos(lat) cos(dec) cos(H);
		// azimuth from north, clockwise (+X east, +Y north, +Z up).  OutDirToSun points from the ground toward the sun.
		// ----------------------------------------------------------------------------
		// 函数：SunDirectionFromHour
		// 作用：由 24 小时制时刻、纬度、太阳赤纬计算太阳方向（地→日单位向量，+X 东、+Y 北、+Z 上）与太阳高度角（度）。
		// 公式：时角 H = (Hour-12)×15°；sin(高度角) = sin(纬)sin(赤纬) + cos(纬)cos(赤纬)cos(H)；
		//       方位角自北顺时针：由 cos(方位) 反余弦后再按 H 的符号修正（下午 H>0 位于西半天）。
		// ----------------------------------------------------------------------------
		inline void SunDirectionFromHour(float Hour, float LatitudeDeg, float DeclDeg, FVector& OutDirToSun, float& OutElevDeg)
		{
			const float H = FMath::DegreesToRadians((Hour - 12.f) * 15.f);
			const float Lat = FMath::DegreesToRadians(LatitudeDeg);
			const float Dec = FMath::DegreesToRadians(DeclDeg);
			const float SinElev = FMath::Clamp(FMath::Sin(Lat) * FMath::Sin(Dec) + FMath::Cos(Lat) * FMath::Cos(Dec) * FMath::Cos(H), -1.f, 1.f);
			const float Elev = FMath::Asin(SinElev);
			const float CosAz = FMath::Clamp((FMath::Sin(Dec) - SinElev * FMath::Sin(Lat)) / FMath::Max(1e-4f, FMath::Cos(Elev) * FMath::Cos(Lat)), -1.f, 1.f);
			float Az = FMath::Acos(CosAz);
			// 下午时角为正：方位角镜像到西半天（2π - Az）
			if (H > 0.f) Az = 2.f * PI - Az; // afternoon -> western sky
			OutDirToSun = FVector(FMath::Cos(Elev) * FMath::Sin(Az), FMath::Cos(Elev) * FMath::Cos(Az), FMath::Sin(Elev));
			OutElevDeg = FMath::RadiansToDegrees(Elev);
		}

		// Deterministic per-day, per-4h-slot weather pick (Sinai: Clear / Sandstorm / Thunder; no blizzard in the desert).
		// ----------------------------------------------------------------------------
		// 函数：PickAutoWeather
		// 作用：按“已过天数 + 4 小时时段起点”做确定性哈希，生成 0..1 随机数并按概率表挑选该时段的自动天气：
		//   0-4 时 必晴；4-8 时 10% 沙尘暴；8-12 时 78% 晴/15% 沙尘/7% 雷雨；
		//   12-16 时 52% 晴/30% 沙尘（午后喀新风）/18% 雷雨；16-20 时 50% 晴/22% 沙尘/28% 雷雨；20-24 时 72% 晴/28% 雷雨。
		// 说明：西奈沙漠不出现暴风雪。
		// ----------------------------------------------------------------------------
		inline EFuelWeather PickAutoWeather(int32 SlotStartHour, int32 InDayIndex)
		{
			uint32 Hash = ::GetTypeHash(InDayIndex * 2654435761u + SlotStartHour * 40503u + 0x5bd1e995u);
			Hash ^= Hash >> 13; Hash *= 0x85ebca6bu; Hash ^= Hash >> 16;
			const float R = static_cast<float>(Hash & 0xffffu) / 65535.f;
			switch (SlotStartHour)
			{
			case 0: return EFuelWeather::Clear;                                              // 00-04 clear desert night
			case 4: return R < 0.10f ? EFuelWeather::Sandstorm : EFuelWeather::Clear;        // 04-08 dawn haze
			case 8: return R < 0.78f ? EFuelWeather::Clear : (R < 0.93f ? EFuelWeather::Sandstorm : EFuelWeather::Thunder);   // 08-12
			case 12: return R < 0.52f ? EFuelWeather::Clear : (R < 0.82f ? EFuelWeather::Sandstorm : EFuelWeather::Thunder);  // 12-16 afternoon khamsin
			case 16: return R < 0.50f ? EFuelWeather::Clear : (R < 0.72f ? EFuelWeather::Sandstorm : EFuelWeather::Thunder);  // 16-20
			default: return R < 0.72f ? EFuelWeather::Clear : EFuelWeather::Thunder;         // 20-24 evening storms
			}
		}
	}

	// A single plan-view collision circle derived from a rock mesh's terrain-clipped vertex footprint (mesh-local cm).
	// 岩石俯视足迹推导出的单个圆形碰撞体（网格本地坐标系，厘米）：圆心 X/Y 与半径 R
	struct FFootCircle { float X = 0.f; float Y = 0.f; float R = 0.f; };

	// Plan-view footprint of ONE rock instance: the mesh vertices are binned into a grid and clipped to the band
	// [terrain + 30 cm, terrain + 420 cm] (terrain = carved Sinai mesh height), so the buried lower half of canyon-rim
	// slabs (seated ~13 m deep) never produces colliders. Occupied cells are grouped into <= MaxC compact circles.
	// ----------------------------------------------------------------------------
	// 函数：RockFootprintCircles
	// 作用：由岩石实例（变换 T、本地包围盒 LB、顶点缓冲 PB）的俯视足迹推导最多 MaxC 个紧凑圆形碰撞体（Out）。
	// 算法：1) 把包围盒 XY 分成 4..48 × 4..48 的网格（格子尺寸 ≥25cm），预采样每格处的西奈渲染地形高度；
	//      2) 遍历网格顶点，把落在“地形 +30cm .. +420cm”高度带内的格子标记为占用（埋在地下的下半岩体不产生碰撞）；
	//      3) 对占用格做 4 邻域连通分量；
	//      4) 若分量数 < MaxC，反复把跨度最大的分量沿长轴一分为二，直到达到上限或无大分量（跨度<1.5 格）；
	//      5) 每个簇取格点质心为圆心、质心到最远格点距离 + 余量（0.55 格）为半径，换算回网格本地坐标。
	// 备注：相比 AABB，能紧贴岩壁真实形状，避免大岩板旋转后矩形角把弯道封死。
	// ----------------------------------------------------------------------------
	inline void RockFootprintCircles(const FTransform& T, const FBoxSphereBounds& LB, const FPositionVertexBuffer* PB, int32 MaxC, TArray<FFootCircle>& Out)
	{
		Out.Reset();
		if (!PB || !PB->GetVertexData()) return;
		const uint32 NV = PB->GetNumVertices();
		if (NV == 0) return;
		const float HalfX = FMath::Max(LB.BoxExtent.X, 50.f), HalfY = FMath::Max(LB.BoxExtent.Y, 50.f);
		const FVector Origin = LB.Origin;
		// ── 网格划分：格子边长取 25cm 与（半宽/16）的较大值，格数夹到 4..48 ──
		const float Cell = FMath::Max(25.f, FMath::Max(HalfX, HalfY) / 16.f);
		const int32 NX = FMath::Clamp(FMath::CeilToInt(2.f * HalfX / Cell), 4, 48);
		const int32 NY = FMath::Clamp(FMath::CeilToInt(2.f * HalfY / Cell), 4, 48);
		const float CellX = 2.f * HalfX / NX, CellY = 2.f * HalfY / NY;
		TArray<float> CellH; CellH.SetNumUninitialized(NX * NY);
		for (int32 IY = 0; IY < NY; ++IY)
		{
			for (int32 IX = 0; IX < NX; ++IX)
			{
				const FVector W = T.TransformPosition(FVector(Origin.X - HalfX + (IX + 0.5f) * CellX, Origin.Y - HalfY + (IY + 0.5f) * CellY, Origin.Z));
				CellH[IY * NX + IX] = FFuelTerrain::SinaiMeshHeightCm(W.X, W.Y);
			}
		}
		TArray<uint8> Occ; Occ.SetNumZeroed(NX * NY);
		for (uint32 V = 0; V < NV; ++V)
		{
			const FVector3f P = PB->VertexPosition(V);
			const int32 IX = FMath::Clamp(FMath::FloorToInt((P.X - Origin.X + HalfX) / (2.f * HalfX) * NX), 0, NX - 1);
			const int32 IY = FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y + HalfY) / (2.f * HalfY) * NY), 0, NY - 1);
			if (Occ[IY * NX + IX]) continue;
			const FVector W = T.TransformPosition(FVector(P.X, P.Y, P.Z));
			const float H = CellH[IY * NX + IX];
			// ── 只统计地形上方 30cm..420cm 高度带内的格子：埋在地下的岩体下半部分不产生碰撞 ──
			if (W.Z > H + 30.f && W.Z < H + 420.f) Occ[IY * NX + IX] = 1;
		}
		// Connected components (4-neighbour) of occupied cells.
		// ── 4 邻域连通分量标记：每个连通分量先作为一个簇 ──
		TArray<int32> Comp; Comp.Init(-1, NX * NY);
		TArray<TArray<int32>> Cells;
		for (int32 I = 0; I < NX * NY; ++I)
		{
			if (!Occ[I] || Comp[I] >= 0) continue;
			const int32 CI = Cells.AddDefaulted();
			Comp[I] = CI;
			TArray<int32> Stack; Stack.Add(I);
			while (Stack.Num())
			{
				const int32 C = Stack.Pop(EAllowShrinking::No);
				Cells[CI].Add(C);
				const int32 CX = C % NX, CY = C / NX;
				for (int32 K = 0; K < 4; ++K)
				{
					const int32 X2 = CX + (K == 0 ? 1 : (K == 1 ? -1 : 0));
					const int32 Y2 = CY + (K == 2 ? 1 : (K == 3 ? -1 : 0));
					if (X2 < 0 || Y2 < 0 || X2 >= NX || Y2 >= NY) continue;
					const int32 I2 = Y2 * NX + X2;
					if (Occ[I2] && Comp[I2] < 0) { Comp[I2] = CI; Stack.Add(I2); }
				}
			}
		}
		auto BoundsOf = [NX](const TArray<int32>& CL, float& MinX, float& MaxX, float& MinY, float& MaxY)
		{
			MinX = MinY = 1e9f; MaxX = MaxY = -1e9f;
			for (int32 C : CL)
			{
				const float X = (C % NX) + 0.5f, Y = (C / NX) + 0.5f;
				MinX = FMath::Min(MinX, X); MaxX = FMath::Max(MaxX, X); MinY = FMath::Min(MinY, Y); MaxY = FMath::Max(MaxY, Y);
			}
		};
		const int32 MaxCClamp = FMath::Max(1, MaxC);
		for (const TArray<int32>& CC : Cells)
		{
			TArray<TArray<int32>> Clusters; Clusters.Add(CC);
			// ── 簇数不足上限时，把跨度（X 或 Y 方向）最大的簇沿长轴二分，直到达到 MaxC 或无法再分 ──
			while (Clusters.Num() < MaxCClamp)
			{
				int32 Pick = -1; float BestR = -1.f;
				for (int32 Q = 0; Q < Clusters.Num(); ++Q)
				{
					if (Clusters[Q].Num() < 4) continue;
					float MinX, MaxX, MinY, MaxY; BoundsOf(Clusters[Q], MinX, MaxX, MinY, MaxY);
					const float R = FMath::Max(MaxX - MinX, MaxY - MinY);
					if (R > BestR) { BestR = R; Pick = Q; }
				}
				if (Pick < 0 || BestR < 1.5f) break;
				TArray<int32> CL = Clusters[Pick];
				Clusters.RemoveAtSwap(Pick);
				float MinX, MaxX, MinY, MaxY; BoundsOf(CL, MinX, MaxX, MinY, MaxY);
				const bool bSplitX = (MaxX - MinX) >= (MaxY - MinY);
				const float Mid = bSplitX ? (MinX + MaxX) * 0.5f : (MinY + MaxY) * 0.5f;
				TArray<int32> A, B;
				for (int32 C : CL)
				{
					const float V = bSplitX ? (C % NX) + 0.5f : (C / NX) + 0.5f;
					(V < Mid ? A : B).Add(C);
				}
				if (A.Num() == 0 || B.Num() == 0) { Clusters.Add(CL); break; }
				Clusters.Add(MoveTemp(A)); Clusters.Add(MoveTemp(B));
			}
			for (const TArray<int32>& CL : Clusters)
			{
				float SX = 0.f, SY = 0.f;
				for (int32 C : CL) { SX += (C % NX) + 0.5f; SY += (C / NX) + 0.5f; }
				SX /= CL.Num(); SY /= CL.Num();
				float R = 0.f;
				for (int32 C : CL)
				{
					const float DX = (C % NX) + 0.5f - SX, DY = (C / NX) + 0.5f - SY;
					R = FMath::Max(R, FMath::Sqrt(DX * DX + DY * DY));
				}
				// ── 输出圆：质心为圆心，最远格点距 + 0.55 格余量为半径，换算为网格本地厘米坐标 ──
				FFootCircle F;
				F.X = Origin.X - HalfX + SX * CellX;
				F.Y = Origin.Y - HalfY + SY * CellY;
				F.R = (R + 0.55f) * FMath::Max(CellX, CellY);
				Out.Add(F);
			}
		}
	}
}
