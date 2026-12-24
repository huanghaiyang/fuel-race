#pragma once

namespace FuelWorldLocal
{
	inline FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		S.ReplaceInline(TEXT("."), TEXT(""));
		return S;
	}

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
		inline void SunDirectionFromHour(float Hour, float LatitudeDeg, float DeclDeg, FVector& OutDirToSun, float& OutElevDeg)
		{
			const float H = FMath::DegreesToRadians((Hour - 12.f) * 15.f);
			const float Lat = FMath::DegreesToRadians(LatitudeDeg);
			const float Dec = FMath::DegreesToRadians(DeclDeg);
			const float SinElev = FMath::Clamp(FMath::Sin(Lat) * FMath::Sin(Dec) + FMath::Cos(Lat) * FMath::Cos(Dec) * FMath::Cos(H), -1.f, 1.f);
			const float Elev = FMath::Asin(SinElev);
			const float CosAz = FMath::Clamp((FMath::Sin(Dec) - SinElev * FMath::Sin(Lat)) / FMath::Max(1e-4f, FMath::Cos(Elev) * FMath::Cos(Lat)), -1.f, 1.f);
			float Az = FMath::Acos(CosAz);
			if (H > 0.f) Az = 2.f * PI - Az; // afternoon -> western sky
			OutDirToSun = FVector(FMath::Cos(Elev) * FMath::Sin(Az), FMath::Cos(Elev) * FMath::Cos(Az), FMath::Sin(Elev));
			OutElevDeg = FMath::RadiansToDegrees(Elev);
		}

		// Deterministic per-day, per-4h-slot weather pick (Sinai: Clear / Sandstorm / Thunder; no blizzard in the desert).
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
	struct FFootCircle { float X = 0.f; float Y = 0.f; float R = 0.f; };

	// Plan-view footprint of ONE rock instance: the mesh vertices are binned into a grid and clipped to the band
	// [terrain + 30 cm, terrain + 420 cm] (terrain = carved Sinai mesh height), so the buried lower half of canyon-rim
	// slabs (seated ~13 m deep) never produces colliders. Occupied cells are grouped into <= MaxC compact circles.
	inline void RockFootprintCircles(const FTransform& T, const FBoxSphereBounds& LB, const FPositionVertexBuffer* PB, int32 MaxC, TArray<FFootCircle>& Out)
	{
		Out.Reset();
		if (!PB || !PB->GetVertexData()) return;
		const uint32 NV = PB->GetNumVertices();
		if (NV == 0) return;
		const float HalfX = FMath::Max(LB.BoxExtent.X, 50.f), HalfY = FMath::Max(LB.BoxExtent.Y, 50.f);
		const FVector Origin = LB.Origin;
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
			if (W.Z > H + 30.f && W.Z < H + 420.f) Occ[IY * NX + IX] = 1;
		}
		// Connected components (4-neighbour) of occupied cells.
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
				FFootCircle F;
				F.X = Origin.X - HalfX + SX * CellX;
				F.Y = Origin.Y - HalfY + SY * CellY;
				F.R = (R + 0.55f) * FMath::Max(CellX, CellY);
				Out.Add(F);
			}
		}
	}
}
