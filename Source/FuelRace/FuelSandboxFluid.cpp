#include "FuelSandbox.h"
#include "FuelTypes.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "FuelSandboxInternal.h"

void AFuelSandboxActor::InitSand()
{
	const int32 N = SandN;
	SandH.Init(0.f, N * N);
	SandTmp.Init(0.f, N * N);
	SandQx.Init(0.f, N * N);
	SandQy.Init(0.f, N * N);
	SandShadow.Init(1.f, N * N);
	SandRoad.Init(0.f, N * N);
	SandLee.Init(1.f, N * N);
	SandDirX.Init(0.f, N * N);
	SandDirY.Init(0.f, N * N);

	// Road mask cache + initial low dune ripples (edge-faded so boundaries stay anchored at zero).
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const float WX = SandOrigin.X + I * SandCellCm;
			const float WY = SandOrigin.Y + J * SandCellCm;
			const float Road = FFuelTerrain::SinaiTrackMaskAt(WX, WY) > 0.15f ? 1.f : 0.f;
			SandRoad[J * N + I] = Road;
			const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f) * (1.f - Road);
			// Slow dune-swell noise (sum of a few oriented sine ridges + hash grain) as a loose initial sand sheet.
			const float X = I * SandCellCm, Y = J * SandCellCm;
			const float Ridge = 0.55f + 0.45f * FMath::Sin(X * 0.0019f + FMath::Sin(Y * 0.0011f) * 1.7f) * FMath::Sin(Y * 0.0027f + 0.6f);
			const float Grain = (Hash01(I, J) - 0.5f) * 2.f;
			SandH[J * N + I] = (Ridge * 3.2f + Grain * 0.5f) * Edge;
		}
	}

	// Display mesh buffers.
	const int32 VN = DispVertsPerSide;
	DispVerts.SetNum(VN * VN);
	DispNormals.SetNum(VN * VN);
	DispUVs.SetNum(VN * VN);
	DispColors.SetNum(VN * VN);
	DispTangents.SetNum(VN * VN);
	DispBaseZ.SetNum(VN * VN);
	DispRoad.SetNum(VN * VN);
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const float FX = static_cast<float>(I) / DispN, FY = static_cast<float>(J) / DispN;
			const float WX = SandOrigin.X + FX * SandSpanCm;
			const float WY = SandOrigin.Y + FY * SandSpanCm;
			const int32 Idx = J * VN + I;
			float Road = 0.f;
			DispBaseZ[Idx] = SurfaceBaseZ(WX, WY, &Road);
			DispRoad[Idx] = Road;
			DispVerts[Idx] = FVector(WX, WY, DispBaseZ[Idx] - 260.f);
			DispNormals[Idx] = FVector::UpVector;
			DispUVs[Idx] = FVector2D(WX / 4600.f, WY / 4600.f);
			DispColors[Idx] = FLinearColor::White;
			DispTangents[Idx] = FProcMeshTangent(1.f, 0.f, 0.f);
		}
	}
	TArray<int32> Tris;
	Tris.Reserve(DispN * DispN * 6);
	for (int32 J = 0; J < DispN; ++J)
	{
		for (int32 I = 0; I < DispN; ++I)
		{
			const int32 A = J * VN + I, B = A + 1, C = A + VN, D = C + 1;
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	SandMesh->CreateMeshSection_LinearColor(0, DispVerts, Tris, DispNormals, DispUVs, DispColors, DispTangents, false, false);
	if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround")))
	{
		SandMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand.T_PH_DuneSand")))
			SandMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand_N.T_PH_DuneSand_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			SandMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
		if (UTexture* Rgh = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand_R.T_PH_DuneSand_R"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			SandMID->SetTextureParameterValue(TEXT("RoughTex"), Rgh);
		// Slightly paler tint so fresh deposits read against the amber base sheet.
		SandMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.84f, 0.72f, 0.55f));
		SandMID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
		SandMesh->SetMaterial(0, SandMID);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] sand grid %dx%d cell=%.2fcm span=%.0fcm origin=(%.0f,%.0f) tornado=(%.0f,%.0f) baseZ=%.0f"),
		N, N, SandCellCm, SandSpanCm, SandOrigin.X, SandOrigin.Y, TornadoXY.X, TornadoXY.Y, TornadoBaseZ);
}

void AFuelSandboxActor::InitFluid()
{
	const int32 Total = FTotal;
	Fu.Init(0.f, Total); Fv.Init(0.f, Total); Fw.Init(0.f, Total); Fd.Init(0.f, Total);
	FuT.Init(0.f, Total); FvT.Init(0.f, Total); FwT.Init(0.f, Total); FdT.Init(0.f, Total);
	Fp.Init(0.f, Total); FpT.Init(0.f, Total); Fdiv.Init(0.f, Total);
	FluidOrigin = FVector(TornadoXY.X - FNx * FCellCm * 0.5f, TornadoXY.Y - FNy * FCellCm * 0.5f, TornadoBaseZ - 220.f);
	const FVector Ext(FNx * FCellCm, FNy * FCellCm, FNz * FCellZCm);

	AtlasPixels.Init(0, AtlasW * AtlasH * 4);
	AtlasRegion = FUpdateTextureRegion2D(0, 0, 0, 0, AtlasW, AtlasH);
	VolAtlasTex = UTexture2D::CreateTransient(AtlasW, AtlasH, PF_B8G8R8A8);
	if (VolAtlasTex)
	{
		VolAtlasTex->SRGB = false;
		VolAtlasTex->Filter = TF_Bilinear;
		VolAtlasTex->AddressX = TA_Clamp;
		VolAtlasTex->AddressY = TA_Clamp;
		VolAtlasTex->UpdateResource();
	}
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		VolumeBox->SetStaticMesh(Cube);
		VolumeBox->SetWorldLocation(FluidOrigin + Ext * 0.5f);
		VolumeBox->SetWorldScale3D(Ext / 100.f);
		if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandVolume.M_SandVolume")))
		{
			VolumeMID = UMaterialInstanceDynamic::Create(Master, this);
			VolumeMID->SetVectorParameterValue(TEXT("BoxMin"), FLinearColor(FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, 0.f));
			VolumeMID->SetVectorParameterValue(TEXT("BoxMax"), FLinearColor(FluidOrigin.X + Ext.X, FluidOrigin.Y + Ext.Y, FluidOrigin.Z + Ext.Z, 1.f));
			VolumeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.70f, 0.55f, 0.40f, 1.f));
			VolumeMID->SetVectorParameterValue(TEXT("AtlasDims"), FLinearColor(AtlasCols, AtlasRows, FNz, 0.f));
			VolumeMID->SetScalarParameterValue(TEXT("DensityScale"), 0.045f);
			if (VolAtlasTex) VolumeMID->SetTextureParameterValue(TEXT("AtlasTex"), VolAtlasTex);
			VolumeBox->SetMaterial(0, VolumeMID);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("SbNoVol"))) VolumeBox->SetVisibility(false);
	if (FParse::Param(FCommandLine::Get(), TEXT("SbNoTwister")))
	{
		if (TwisterISM) TwisterISM->SetVisibility(false);
		if (VeilISM) VeilISM->SetVisibility(false);
		if (FunnelMesh) FunnelMesh->SetVisibility(false);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] fluid %dx%dx%d=%d cells cell=%.0fx%.0fx%.0fcm boxMin=(%.0f,%.0f,%.0f) atlas=%dx%d (rows=%d)"),
		FNx, FNy, FNz, Total, FCellCm, FCellCm, FCellZCm, FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, AtlasW, AtlasH, AtlasRows);
}

FVector AFuelSandboxActor::SampleFluidVel(float FX, float FY, float FZ) const
{
	FX = FMath::Clamp(FX, 0.f, FNx - 1.001f);
	FY = FMath::Clamp(FY, 0.f, FNy - 1.001f);
	FZ = FMath::Clamp(FZ, 0.f, FNz - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY), K = static_cast<int32>(FZ);
	const float TX = FX - I, TY = FY - J, TZ = FZ - K;
	const int32 I1 = FMath::Min(I + 1, FNx - 1), J1 = FMath::Min(J + 1, FNy - 1), K1 = FMath::Min(K + 1, FNz - 1);
	auto Tri = [&](const TArray<float>& F) -> float
	{
		const float C00 = FMath::Lerp(F[FIdx(I, J, K)], F[FIdx(I1, J, K)], TX);
		const float C01 = FMath::Lerp(F[FIdx(I, J1, K)], F[FIdx(I1, J1, K)], TX);
		const float C10 = FMath::Lerp(F[FIdx(I, J, K1)], F[FIdx(I1, J, K1)], TX);
		const float C11 = FMath::Lerp(F[FIdx(I, J1, K1)], F[FIdx(I1, J1, K1)], TX);
		return FMath::Lerp(FMath::Lerp(C00, C01, TY), FMath::Lerp(C10, C11, TY), TZ);
	};
	return FVector(Tri(Fu), Tri(Fv), Tri(Fw));
}

float AFuelSandboxActor::SampleFluidDensity(float FX, float FY, float FZ) const
{
	FX = FMath::Clamp(FX, 0.f, FNx - 1.001f);
	FY = FMath::Clamp(FY, 0.f, FNy - 1.001f);
	FZ = FMath::Clamp(FZ, 0.f, FNz - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY), K = static_cast<int32>(FZ);
	const float TX = FX - I, TY = FY - J, TZ = FZ - K;
	const int32 I1 = FMath::Min(I + 1, FNx - 1), J1 = FMath::Min(J + 1, FNy - 1), K1 = FMath::Min(K + 1, FNz - 1);
	const float C00 = FMath::Lerp(Fd[FIdx(I, J, K)], Fd[FIdx(I1, J, K)], TX);
	const float C01 = FMath::Lerp(Fd[FIdx(I, J1, K)], Fd[FIdx(I1, J1, K)], TX);
	const float C10 = FMath::Lerp(Fd[FIdx(I, J, K1)], Fd[FIdx(I1, J, K1)], TX);
	const float C11 = FMath::Lerp(Fd[FIdx(I, J1, K1)], Fd[FIdx(I1, J1, K1)], TX);
	return FMath::Lerp(FMath::Lerp(C00, C01, TY), FMath::Lerp(C10, C11, TY), TZ);
}

void AFuelSandboxActor::StepFluid(float Dt)
{
	Dt = FMath::Min(Dt, 0.09f);
	const int32 Total = FTotal;
	const float InvX = 1.f / FCellCm, InvZ = 1.f / FCellZCm;

	// 1) Semi-Lagrangian self-advection of velocity.
	for (int32 K = 0; K < FNz; ++K)
		for (int32 J = 0; J < FNy; ++J)
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const float Gx = I - Fu[Idx] * Dt * InvX;
				const float Gy = J - Fv[Idx] * Dt * InvX;
				const float Gz = K - Fw[Idx] * Dt * InvZ;
				const FVector V = SampleFluidVel(Gx, Gy, Gz);
				FuT[Idx] = V.X; FvT[Idx] = V.Y; FwT[Idx] = V.Z;
			}
	Fu = FuT; Fv = FvT; Fw = FwT;

	// 2) Forcing: tornado flow relaxes the box field toward the analytical twister near the bottom + buoyancy + ambient gust.
	for (int32 K = 0; K < FNz; ++K)
		for (int32 J = 0; J < FNy; ++J)
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const FVector P(FluidOrigin.X + I * FCellCm, FluidOrigin.Y + J * FCellCm, FluidOrigin.Z + K * FCellZCm);
				const FVector Flow = TwisterFlowAt(P);
				const float ZFrac = static_cast<float>(K) / (FNz - 1);
				const float Coupling = FMath::Min(1.f, Dt * 2.4f) * (0.35f + 0.65f * (1.f - ZFrac));
				Fu[Idx] += (Flow.X - Fu[Idx]) * Coupling;
				Fv[Idx] += (Flow.Y - Fv[Idx]) * Coupling;
				Fw[Idx] += (Flow.Z - Fw[Idx]) * Coupling;
				// Buoyancy from suspended dust + turbulent puff pumping so plumes roll over instead of following laminar streamlines.
				const float Dens = Fd[Idx];
				Fw[Idx] += Dt * (260.f * Dens + 90.f * FMath::Sin(P.X * 0.0041f + SimTime * 2.6f) * FMath::Cos(P.Y * 0.0037f - SimTime * 2.1f));
			}

	// 3) Vorticity confinement (Fedkiw 2001) to keep the swirl filamentary at 40^3 resolution.
	const float Eps = 2.4f;
	for (int32 K = 1; K < FNz - 1; ++K)
		for (int32 J = 1; J < FNy - 1; ++J)
			for (int32 I = 1; I < FNx - 1; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const float Cx = ((Fw[FIdx(I, J + 1, K)] - Fw[FIdx(I, J - 1, K)]) * 0.5f * InvX - (Fv[FIdx(I, J, K + 1)] - Fv[FIdx(I, J, K - 1)]) * 0.5f * InvZ);
				const float Cy = ((Fu[FIdx(I, J, K + 1)] - Fu[FIdx(I, J, K - 1)]) * 0.5f * InvZ - (Fw[FIdx(I + 1, J, K)] - Fw[FIdx(I - 1, J, K)]) * 0.5f * InvX);
				const float Cz = ((Fv[FIdx(I + 1, J, K)] - Fv[FIdx(I - 1, J, K)]) * 0.5f * InvX - (Fu[FIdx(I, J + 1, K)] - Fu[FIdx(I, J - 1, K)]) * 0.5f * InvX);
				// |curl| gradient via cheap forward difference of adjacent cells would need a second array; use analytic proxy:
				// strength falls off with radius from the twister axis, so confinement force = eps * (axial x curl) direction.
				const float Mag = FMath::Sqrt(Cx * Cx + Cy * Cy + Cz * Cz);
				if (Mag > 1.e-5f)
				{
					// Normal ~ pointing outward from axis toward cell; confinement pushes along N x curl.
					const float PLx = FluidOrigin.X + I * FCellCm - TornadoXY.X, PLy = FluidOrigin.Y + J * FCellCm - TornadoXY.Y;
					const float PR = FMath::Sqrt(PLx * PLx + PLy * PLy) + 1.f;
					const float Nx = PLx / PR, Ny = PLy / PR, Nz = 0.15f;
					const float Fx = Eps * (Ny * Cz - Nz * Cy) * 60.f;
					const float Fy = Eps * (Nz * Cx - Nx * Cz) * 60.f;
					const float Fz = Eps * (Nx * Cy - Ny * Cx) * 60.f;
					Fu[Idx] += FMath::Clamp(Fx, -900.f, 900.f) * Dt;
					Fv[Idx] += FMath::Clamp(Fy, -900.f, 900.f) * Dt;
					Fw[Idx] += FMath::Clamp(Fz, -900.f, 900.f) * Dt;
				}
			}

	// 4) Pressure projection: Jacobi Poisson, 8 iterations, solid box sides, open top.
	for (int32 K = 0; K < FNz; ++K)
		for (int32 J = 0; J < FNy; ++J)
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				float Dx = 0.f, Dy = 0.f, Dz = 0.f;
				if (I > 0 && I < FNx - 1) Dx = (Fu[Idx + 1] - Fu[Idx - 1]) * 0.5f;
				else if (I == FNx - 1) Dx = -Fu[Idx];
				else Dx = Fu[Idx];
				if (J > 0 && J < FNy - 1) Dy = (Fv[Idx + FNx] - Fv[Idx - FNx]) * 0.5f;
				else if (J == FNy - 1) Dy = -Fv[Idx];
				else Dy = Fv[Idx];
				if (K > 0 && K < FNz - 1) Dz = (Fw[Idx + FNx * FNy] - Fw[Idx - FNx * FNy]) * 0.5f;
				else if (K == FNz - 1) Dz = -Fw[Idx];
				else Dz = Fw[Idx];
				Fdiv[Idx] = -(Dx + Dy + Dz);
				Fp[Idx] = 0.f;
			}
	for (int32 It = 0; It < 5; ++It)
	{
		for (int32 K = 0; K < FNz; ++K)
			for (int32 J = 0; J < FNy; ++J)
				for (int32 I = 0; I < FNx; ++I)
				{
					const int32 Idx = FIdx(I, J, K);
					float Sum = 0.f; int32 Cnt = 0;
					if (I > 0) { Sum += Fp[Idx - 1]; ++Cnt; }
					if (I < FNx - 1) { Sum += Fp[Idx + 1]; ++Cnt; }
					if (J > 0) { Sum += Fp[Idx - FNx]; ++Cnt; }
					if (J < FNy - 1) { Sum += Fp[Idx + FNx]; ++Cnt; }
					if (K > 0) { Sum += Fp[Idx - FNx * FNy]; ++Cnt; }
					if (K < FNz - 1) { Sum += Fp[Idx + FNx * FNy]; ++Cnt; }
					FpT[Idx] = (Sum - Fdiv[Idx]) / FMath::Max(Cnt, 1);
				}
		Fp = FpT;
	}
	for (int32 K = 0; K < FNz; ++K)
		for (int32 J = 0; J < FNy; ++J)
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				if (I > 0 && I < FNx - 1) Fu[Idx] -= 0.5f * (Fp[Idx + 1] - Fp[Idx - 1]);
				if (J > 0 && J < FNy - 1) Fv[Idx] -= 0.5f * (Fp[Idx + FNx] - Fp[Idx - FNx]);
				if (K > 0 && K < FNz - 1) Fw[Idx] -= 0.5f * (Fp[Idx + FNx * FNy] - Fp[Idx - FNx * FNy]);
				// Hard wall conditions.
				if (I == 0 || I == FNx - 1) Fu[Idx] = 0.f;
				if (J == 0 || J == FNy - 1) Fv[Idx] = 0.f;
				if (K == 0) Fw[Idx] = 0.f;
			}

	// 5) Dust density: semi-Lagrangian advection with settling, dissipation, emission from tornado collar + ground sheet.
	const float Settle = 130.f;
	for (int32 K = 0; K < FNz; ++K)
		for (int32 J = 0; J < FNy; ++J)
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const float Gx = I - Fu[Idx] * Dt * InvX;
				const float Gy = J - Fv[Idx] * Dt * InvX;
				const float Gz = K - (Fw[Idx] - Settle) * Dt * InvZ;
				const float D = SampleFluidDensity(Gx, Gy, Gz) * (1.f - Dt * 0.85f);
				const FVector P(FluidOrigin.X + I * FCellCm, FluidOrigin.Y + J * FCellCm, FluidOrigin.Z + K * FCellZCm);
				const float ZRel = P.Z - TornadoBaseZ;
				const float R = FMath::Sqrt(FMath::Square(P.X - TornadoXY.X) + FMath::Square(P.Y - TornadoXY.Y));
				float Emit = 0.f;
				if (K <= 2)
				{
					// Dense dust skirt lifted where the inflow hits the bed, strongest at the funnel base collar.
					const float Collar = FMath::Exp(-FMath::Square((R - 700.f) / 1100.f));
					const float Skirt = FMath::Exp(-FMath::Square(R / 3400.f)) * 0.22f;
					Emit = (0.55f * Collar + Skirt * 0.35f) * (K == 0 ? 1.f : 0.55f);
				}
				else if (K >= 3 && K <= 12 && ZRel > 200.f)
				{
					// Wall stream: dust riding the updraft belt around the funnel radius.
					const float T = FMath::Clamp(ZRel / TornadoHeightCm, 0.f, 1.2f);
					const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
					const float Belt = FMath::Exp(-FMath::Square((R - Rw * 0.78f) / FMath::Max(Rw * 0.42f, 260.f)));
					Emit = 0.42f * Belt * (1.f - T * 0.4f);
				}
				float Dn = FMath::Clamp(D + Emit * Dt, 0.f, 1.5f);
				if (J == 0 || J == FNy - 1 || I == 0 || I == FNx - 1) Dn *= 0.5f;
				FdT[Idx] = Dn;
			}
	Fd = FdT;
}

void AFuelSandboxActor::UploadVolumeAtlas()
{
	if (!VolAtlasTex) return;
	const int32 RowBytes = AtlasW * 4;
	for (int32 K = 0; K < FNz; ++K)
	{
		const int32 TileRow = K / AtlasCols, TileCol = K % AtlasCols;
		const float FadeZ = Smooth01((FNz - 1 - K) / 4.0f) * Smooth01((K + 0.5f) / 1.5f);
		for (int32 J = 0; J < FNy; ++J)
		{
			uint8* RowPtr = AtlasPixels.GetData() + ((TileRow * FNy + J) * AtlasW + TileCol * FNx) * 4;
			const float FadeY = Smooth01(FMath::Min(J, FNy - 1 - J) / 6.f);
			for (int32 I = 0; I < FNx; ++I)
			{
				const float FadeX = Smooth01(FMath::Min(I, FNx - 1 - I) / 6.f);
				// Soft box walls so the raymarch volume never shows a rectangular silhouette against the sky.
				const float D = FMath::Clamp(Fd[FIdx(I, J, K)], 0.f, 1.f) * FadeX * FadeY * FadeZ;
				const uint8 B = static_cast<uint8>(D * 255.f + 0.5f);
				RowPtr[I * 4 + 0] = B; RowPtr[I * 4 + 1] = B; RowPtr[I * 4 + 2] = B; RowPtr[I * 4 + 3] = 255;
			}
		}
	}
	VolAtlasTex->UpdateTextureRegions(0, 1, &AtlasRegion, RowBytes, 4, AtlasPixels.GetData(), [](uint8*, const FUpdateTextureRegion2D*) {});
	FluidMean = 0.f; FluidMax = 0.f;
	for (float D : Fd) { FluidMean += D; FluidMax = FMath::Max(FluidMax, D); }
	FluidMean /= FMath::Max(1, Fd.Num());
}

void AFuelSandboxActor::UploadSandMesh()
{
	const int32 VN = DispVertsPerSide;
	TArray<float> Zs; Zs.SetNumUninitialized(VN * VN);
	TArray<float> Hs; Hs.SetNumUninitialized(VN * VN);
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			const FVector& Cached = DispVerts[Idx];
			const float H = SampleSandH(Cached.X, Cached.Y);
			const float Edge = Smooth01(FMath::Min(FMath::Min(I, VN - 1 - I), FMath::Min(J, VN - 1 - J)) / 7.f);
			// Ramp the rim down below the ground so deposits feather out instead of ending in a 1.6 cm ledge.
			float T = Smooth01((H - 0.25f) / 3.0f) * Edge;
			if (DispRoad[Idx] > 0.22f || Edge < 0.04f) T = 0.f;
			const bool bHide = T <= 0.001f;
			Hs[Idx] = bHide ? -260.f : H;
			const float ZOff = FMath::Lerp(-7.f, 1.3f, T);
			Zs[Idx] = DispBaseZ[Idx] + (bHide ? -260.f : H * T + ZOff);
			DispVerts[Idx].Z = Zs[Idx];
		}
	}
	// Normals from the height field (hidden verts use terrain normal).
	const float StepCm = SandSpanCm / DispN;
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			if (Hs[Idx] < -100.f)
			{
				DispNormals[Idx] = FFuelTerrain::NormalAt(DispVerts[Idx].X, DispVerts[Idx].Y);
				continue;
			}
			const int32 IL = FMath::Max(I - 1, 0), IR = FMath::Min(I + 1, VN - 1);
			const int32 JD = FMath::Max(J - 1, 0), JU = FMath::Min(J + 1, VN - 1);
			const float HL = FMath::Max(Hs[J * VN + IL], -50.f), HR = FMath::Max(Hs[J * VN + IR], -50.f);
			const float HD = FMath::Max(Hs[JD * VN + I], -50.f), HU = FMath::Max(Hs[JU * VN + I], -50.f);
			const float DX = (HR - HL) / FMath::Max(1, IR - IL) / StepCm;
			const float DY = (HU - HD) / FMath::Max(1, JU - JD) / StepCm;
			DispNormals[Idx] = FVector(-DX, -DY, 1.f).GetSafeNormal();
		}
	}
	SandMesh->UpdateMeshSection_LinearColor(0, DispVerts, DispNormals, DispUVs, DispColors, DispTangents);
}
