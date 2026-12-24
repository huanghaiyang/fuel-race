#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"

namespace FFuelTracks
{
	void EnsureInit()
	{
		FTrackStore& S = Store();
		if (S.bReady) return;

		const TArray<FFuelEventDef>& Events = FFuelEvents::All();
		S.Tracks.SetNum(Events.Num());

		for (int32 EIdx = 0; EIdx < Events.Num(); ++EIdx)
		{
			const FFuelEventDef& Def = Events[EIdx];
			const TArray<FVector2D>& C = Def.ControlMeters;
			const int32 N = C.Num();
			const int32 Steps = 16;
			const bool bOpen = Def.bOpen && N >= 2;
			FTrackData& T = S.Tracks[EIdx];
			T.ControlToSample.SetNum(N);
			const int32 Total = bOpen ? ((N - 1) * Steps + 1) : (N * Steps);
			TArray<FVector2D> Pts;
			Pts.Reserve(Total);
			TArray<float> RawZ;
			RawZ.Reserve(Total);

			if (bOpen)
			{
				// Point-to-point route: plain Catmull-Rom chain from the start grid (control 0) to the finish line (last control).
				for (int32 I = 0; I < N - 1; ++I)
				{
					T.ControlToSample[I] = I * Steps;
					const FVector2D P0 = C[FMath::Max(I - 1, 0)];
					const FVector2D P1 = C[I];
					const FVector2D P2 = C[I + 1];
					const FVector2D P3 = C[FMath::Min(I + 2, N - 1)];
					for (int32 K = 0; K < Steps; ++K)
					{
						const float Tt = static_cast<float>(K) / static_cast<float>(Steps);
						const FVector2D P = CatmullRom(P0, P1, P2, P3, Tt) * 100.f;
						Pts.Add(P);
						RawZ.Add(FFuelTerrain::RawHeightCm(P.X, P.Y));
					}
				}
				T.ControlToSample[N - 1] = Total - 1;
				const FVector2D PE = C[N - 1] * 100.f;
				Pts.Add(PE);
				RawZ.Add(FFuelTerrain::RawHeightCm(PE.X, PE.Y));
			}
			else
			{
				for (int32 I = 0; I < N; ++I)
				{
					T.ControlToSample[I] = I * Steps;
					const FVector2D& P0 = C[(I - 1 + N) % N];
					const FVector2D& P1 = C[I];
					const FVector2D& P2 = C[(I + 1) % N];
					const FVector2D& P3 = C[(I + 2) % N];
					for (int32 K = 0; K < Steps; ++K)
					{
						const float Tt = static_cast<float>(K) / static_cast<float>(Steps);
						const FVector2D P = CatmullRom(P0, P1, P2, P3, Tt) * 100.f;
						Pts.Add(P);
						RawZ.Add(FFuelTerrain::RawHeightCm(P.X, P.Y));
					}
				}
			}

			// Double moving-average smoothing gives each route a constant, drivable grade.
			TArray<float> Z = RawZ;
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				TArray<float> Next = Z;
				const int32 Win = 5;
				for (int32 I = 0; I < Total; ++I)
				{
					float Sum = 0.f;
					for (int32 J = -Win; J <= Win; ++J)
					{
						const int32 JI = bOpen ? FMath::Clamp(I + J, 0, Total - 1) : (I + J + Total) % Total;
						Sum += Z[JI];
					}
					Next[I] = Sum / static_cast<float>(Win * 2 + 1);
				}
				Z = Next;
			}

			T.Samples.Reserve(Total);
			float DistM = 0.f;
			T.SampleDistances.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				T.Samples.Add(FVector(Pts[I].X, Pts[I].Y, Z[I]));
				T.SampleDistances.Add(DistM);
				const int32 Next = bOpen ? FMath::Min(I + 1, Total - 1) : (I + 1) % Total;
				DistM += FVector2D::Distance(Pts[I], Pts[Next]) * 0.01f;
			}
			T.LengthMeters = DistM;
			T.SampleDirs.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				const FVector& A = T.Samples[bOpen ? FMath::Max(I - 1, 0) : (I - 1 + Total) % Total];
				const FVector& B = T.Samples[bOpen ? FMath::Min(I + 1, Total - 1) : (I + 1) % Total];
				T.SampleDirs.Add(FVector(B.X - A.X, B.Y - A.Y, 0.f).GetSafeNormal());
			}
		}

		S.bReady = true;
	}

	static int32 GActiveSinaiEvent = 0;

	bool IsSinaiEvent(int32 EventIdx)
	{
		return EventIdx == 0 || EventIdx == 3 || EventIdx == 4 || EventIdx == 5;
	}

	void SetActiveEvent(int32 EventIdx)
	{
		GActiveSinaiEvent = IsSinaiEvent(EventIdx) ? EventIdx : 0;
	}

	int32 GetActiveEvent()
	{
		return GActiveSinaiEvent;
	}

	const FTrackData& Get(int32 EventIdx)
	{
		EnsureInit();
		return Store().Tracks[FMath::Clamp(EventIdx, 0, Store().Tracks.Num() - 1)];
	}

	int32 NearestSampleIndex(int32 EventIdx, const FVector& Pos)
	{
		const FTrackData& T = Get(EventIdx);
		// Coarse-to-fine scan around the start hub: a linear scan over ~200 samples is still trivial.
		float Best = TNumericLimits<float>::Max();
		int32 BestIdx = 0;
		for (int32 I = 0; I < T.Samples.Num(); ++I)
		{
			const float DX = T.Samples[I].X - Pos.X;
			const float DY = T.Samples[I].Y - Pos.Y;
			const float D2 = DX * DX + DY * DY;
			if (D2 < Best)
			{
				Best = D2;
				BestIdx = I;
			}
		}
		return BestIdx;
	}

	FVector ControlPosCm(int32 EventIdx, int32 ControlIdx)
	{
		EnsureInit();
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const TArray<FVector2D>& C = Def.ControlMeters;
		const int32 N = C.Num();
		const int32 I = Def.bOpen ? FMath::Clamp(ControlIdx, 0, N - 1) : ((ControlIdx % N) + N) % N;
		const FVector2D P = C[I] * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}

	FVector ControlDir(int32 EventIdx, int32 ControlIdx)
	{
		const FVector P = ControlPosCm(EventIdx, ControlIdx);
		const FVector Q = RoutePointCm(EventIdx, ControlIdx, 0.08f);
		FVector D(Q.X - P.X, Q.Y - P.Y, 0.f);
		if (!D.Normalize()) return FVector::ForwardVector;
		return D;
	}

	FVector RoutePointCm(int32 EventIdx, int32 ControlIdx, float Fraction)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const TArray<FVector2D>& C = Def.ControlMeters;
		const int32 N = C.Num();
		FVector2D P0, P1, P2, P3;
		if (Def.bOpen)
		{
			const int32 I = FMath::Clamp(ControlIdx, 0, N - 1);
			P0 = C[FMath::Max(I - 1, 0)];
			P1 = C[I];
			P2 = C[FMath::Min(I + 1, N - 1)];
			P3 = C[FMath::Min(I + 2, N - 1)];
		}
		else
		{
			const int32 I = ((ControlIdx % N) + N) % N;
			P0 = C[(I - 1 + N) % N];
			P1 = C[I];
			P2 = C[(I + 1) % N];
			P3 = C[(I + 2) % N];
		}
		const FVector2D P = CatmullRom(P0, P1, P2, P3, FMath::Clamp(Fraction, 0.f, 1.f)) * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}

	bool IsOpen(int32 EventIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		return Def.bOpen && Def.GateControls.Num() > 0;
	}

	int32 GateCount(int32 EventIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		if (Def.bOpen) return Def.GateControls.Num();
		return FMath::Max(0, Def.ControlMeters.Num() - 1);
	}

	// Control index that ends the segment with the given 0-based gate ordinal (last = finish line).
	int32 GateControl(int32 EventIdx, int32 GateIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		if (Def.bOpen) return Def.GateControls[FMath::Clamp(GateIdx, 0, Def.GateControls.Num() - 1)];
		const int32 N = FMath::Max(1, Def.ControlMeters.Num());
		return (GateIdx + 1) % N;
	}
}

namespace FFuelEvents
{
	const TArray<FFuelEventDef>& All()
	{
		static const TArray<FFuelEventDef> E = BuildEvents();
		return E;
	}

	const FFuelEventDef& Get(int32 Index)
	{
		return All()[FMath::Clamp(Index, 0, All().Num() - 1)];
	}

	int32 Count()
	{
		return All().Num();
	}
}

namespace FFuelVehicles
{
	const TArray<FVehicleSpec>& All()
	{
		static const TArray<FVehicleSpec> V = BuildVehicles();
		return V;
	}

	const FVehicleSpec& Get(int32 Index)
	{
		return All()[FMath::Clamp(Index, 0, All().Num() - 1)];
	}

	int32 Count()
	{
		return All().Num();
	}
}

namespace FFuelText
{
	FString WeatherName(EFuelWeather Weather)
	{
		switch (Weather)
		{
		case EFuelWeather::Clear: return FFuelLoc::T(TEXT("CLEAR SKIES"));
		case EFuelWeather::Sandstorm: return FFuelLoc::T(TEXT("SANDSTORM"));
		case EFuelWeather::Thunder: return FFuelLoc::T(TEXT("THUNDERSTORM"));
		case EFuelWeather::Blizzard: return FFuelLoc::T(TEXT("BLIZZARD"));
		default: return FFuelLoc::T(TEXT("UNKNOWN"));
		}
	}

	FString FormatTime(float Seconds)
	{
		if (Seconds < 0.f || Seconds > 5999.f) return TEXT("--:--.---");
		const int32 Mins = FMath::FloorToInt(Seconds / 60.f);
		const float Rem = Seconds - Mins * 60.f;
		const int32 Secs = FMath::FloorToInt(Rem);
		const int32 Millis = FMath::FloorToInt((Rem - Secs) * 1000.f);
		return FString::Printf(TEXT("%02d:%02d.%03d"), Mins, Secs, Millis);
	}

	FString StageName(int32 StageIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(0);
		const int32 K = FMath::Clamp(StageIdx, 0, Def.StageNames.Num() - 1);
		if (Def.StageNames.IsValidIndex(K)) return FFuelLoc::T(Def.StageNames[K]);
		return FString::Printf(TEXT("SS%d"), K + 1);
	}
}
