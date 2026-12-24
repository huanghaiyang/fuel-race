#pragma once

namespace FuelSinaiLocal
{
	const FLinearColor OrangeNeon(1.f, 0.22f, 0.02f, 1.f);

	inline float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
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
}


// -------------------------------------------------------------------------------------------------
// Near-route detail mesh: 2.5 m along the ribbon, 2.5 m lateral within +-40 m and 5 m lateral out to 100 m.
// It samples the exact 4097^2 height field (FFuelTerrain::SinaiMeshHeightCm), so the road ribbon and
// ground strips still sit on the same surface, while the 19.5 m base mesh no longer shows triangles or
// stair-step ridges at ground level. Outer column sinks 40 cm to bury the seam under the base terrain.
// Height of the *rendered* 2049-vertex base terrain triangle at (X,Y): bilinear interpolation of the coarse grid
// samples. Ribbons / detail meshes must clear this, not the finer analytic height, or the coarse mesh pokes through.
inline float SinaiCoarseMeshZCm(float X, float Y)
{
	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float Step = (Half * 2.f) / static_cast<float>(FuelConst::SinaiTerrainCells);
	const float FX = FMath::Clamp((X - (OX - Half)) / Step, 0.f, static_cast<float>(FuelConst::SinaiTerrainCells) - 0.001f);
	const float FY = FMath::Clamp((Y + Half) / Step, 0.f, static_cast<float>(FuelConst::SinaiTerrainCells) - 0.001f);
	const int32 IX = FMath::FloorToInt(FX), IY = FMath::FloorToInt(FY);
	const float TX = FX - IX, TY = FY - IY;
	const float X0 = OX - Half + IX * Step, X1 = X0 + Step;
	const float Y0 = -Half + IY * Step, Y1 = Y0 + Step;
	const float Z00 = FFuelTerrain::HeightCm(X0, Y0), Z10 = FFuelTerrain::HeightCm(X1, Y0);
	const float Z01 = FFuelTerrain::HeightCm(X0, Y1), Z11 = FFuelTerrain::HeightCm(X1, Y1);
	// Match BuildTerrain() exactly: diagonal B(IX+1,IY) -> C(IX,IY+1).
	if (TX + TY <= 1.f) return Z00 + (Z10 - Z00) * TX + (Z01 - Z00) * TY;
	return Z11 + (Z01 - Z11) * (1.f - TX) + (Z10 - Z11) * (1.f - TY);
}


// P1 ridge guard: highest rendered-terrain height over the quad cell around Q (half sizes AH along-track, AW across-track).
// Ground sheets (road ribbon, verge strips, apron) are triangles spanning up to 2.5 m between vertices; the rendered
// terrain is a 19.5 m triangulated surface with sharp ridges on the diagonals, so a sheet vertex sitting exactly on the
// surface height still lets the ridge poke through the middle of a sheet triangle. Lifting each vertex to the max of the
// 9 samples (centre, 4 edge midpoints, 4 corners = its own bilinear cell) keeps the whole sheet triangle above terrain:
// no poke-through, and no sinking columns (which used to render as black bands).
inline float SinaiSheetZCm(float X, float Y, const FVector& D, const FVector& R, float AH, float AW)
{
	float Z = FFuelTerrain::SinaiMeshHeightCm(X, Y);
	// P3: adaptive stencil (<= 1.25 m spacing) covering the whole +-AH / +-AW footprint. The old fixed 3x3 only sampled
	// +-125 cm along and +-AW across, so on hillsides the 19.5 m terrain triangles kinked between samples and poked
	// through the sheets; now every footprint up to +-5 m is max-queried on a dense grid.
	const int32 ND = FMath::Clamp(FMath::CeilToInt(AH / 125.f), 1, 4);
	const int32 NR = FMath::Clamp(FMath::CeilToInt(AW / 125.f), 1, 4);
	for (int32 ID = -ND; ID <= ND; ++ID)
	{
		for (int32 IR = -NR; IR <= NR; ++IR)
		{
			if (ID == 0 && IR == 0) continue;
			const float PX = X + D.X * (AH * ID / ND) + R.X * (AW * IR / NR);
			const float PY = Y + D.Y * (AH * ID / ND) + R.Y * (AW * IR / NR);
			Z = FMath::Max(Z, FFuelTerrain::SinaiMeshHeightCm(PX, PY));
		}
	}
	return Z;
}
