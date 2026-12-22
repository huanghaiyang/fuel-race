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

namespace
{
	FORCEINLINE float Smooth01(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}
	FORCEINLINE float Hash01(int32 X, int32 Y)
	{
		uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return (H & 0xFFFFFF) / 16777215.f;
	}
}

AFuelSandboxActor::AFuelSandboxActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	SandMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SandMesh"));
	SandMesh->SetupAttachment(Root);
	SandMesh->bUseAsyncCooking = false;
	SandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SandMesh->SetCastShadow(true);
	SandMesh->SetMobility(EComponentMobility::Movable);

	VolumeBox = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VolumeBox"));
	VolumeBox->SetupAttachment(Root);
	VolumeBox->SetMobility(EComponentMobility::Movable);
	VolumeBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VolumeBox->SetCastShadow(false);
	VolumeBox->bReceivesDecals = false;

	TornadoGammaBase = 1.9e8f; TornadoCoreBase = 850.f; TornadoR0Base = 2300.f; TornadoHeightBase = 22000.f;
	TornadoGamma = TornadoGammaBase; TornadoCoreCm = TornadoCoreBase; TornadoR0Cm = TornadoR0Base; TornadoHeightCm = TornadoHeightBase;
}

float AFuelSandboxActor::SurfaceBaseZ(float WX, float WY, float* OutRoad) const
{
	const float Ground = FFuelTerrain::SinaiMeshHeightCm(WX, WY);
	int32 Stage = 1;
	float Dist = 1e9f;
	FFuelTerrain::SinaiNearest(WX, WY, Stage, Dist);
	const float RoadHalf = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1));
	const float Inner = RoadHalf + 25.f;
	const float Span = 7400.f;
	float ZOff = -999.f;
	if (Dist < Inner + Span)
	{
		const float MidDist = FMath::Lerp(Inner, Inner + Span, 0.45f);
		if (Dist < MidDist) ZOff = FMath::Lerp(6.f, 2.5f, FMath::Clamp((Dist - Inner) / FMath::Max(1.f, MidDist - Inner), 0.f, 1.f));
		else ZOff = FMath::Lerp(2.5f, -55.f, FMath::Clamp((Dist - MidDist) / FMath::Max(1.f, Inner + Span - MidDist), 0.f, 1.f));
	}
	if (OutRoad) *OutRoad = FFuelTerrain::SinaiTrackMaskAt(WX, WY);
	return Ground + (ZOff > 0.f ? ZOff : 0.f);
}

float AFuelSandboxActor::SampleSandH(float WX, float WY) const
{
	const float FX = FMath::Clamp((WX - SandOrigin.X) / SandCellCm, 0.f, SandN - 1.001f);
	const float FY = FMath::Clamp((WY - SandOrigin.Y) / SandCellCm, 0.f, SandN - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY);
	const float TX = FX - I, TY = FY - J;
	const int32 I1 = FMath::Min(I + 1, SandN - 1), J1 = FMath::Min(J + 1, SandN - 1);
	const float A = SandH[J * SandN + I], B = SandH[J * SandN + I1];
	const float C = SandH[J1 * SandN + I], D = SandH[J1 * SandN + I1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

float AFuelSandboxActor::SampleSandRoad(float WX, float WY) const
{
	const float FX = FMath::Clamp((WX - SandOrigin.X) / SandCellCm, 0.f, SandN - 1.001f);
	const float FY = FMath::Clamp((WY - SandOrigin.Y) / SandCellCm, 0.f, SandN - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY);
	const float TX = FX - I, TY = FY - J;
	const int32 I1 = FMath::Min(I + 1, SandN - 1), J1 = FMath::Min(J + 1, SandN - 1);
	const float A = SandRoad[J * SandN + I], B = SandRoad[J * SandN + I1];
	const float C = SandRoad[J1 * SandN + I], D = SandRoad[J1 * SandN + I1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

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
		// Slightly paler tint so fresh deposits read against the amber base sheet.
		SandMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.84f, 0.72f, 0.55f));
		SandMID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
		SandMesh->SetMaterial(0, SandMID);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] sand grid %dx%d cell=%.2fcm span=%.0fcm origin=(%.0f,%.0f) tornado=(%.0f,%.0f) baseZ=%.0f"),
		N, N, SandCellCm, SandSpanCm, SandOrigin.X, SandOrigin.Y, TornadoXY.X, TornadoXY.Y, TornadoBaseZ);
}

void AFuelSandboxActor::InitTwisterParticles()
{
	TwisterParticles.SetNum(TwisterCount);
	TwisterXf.SetNum(CoreCount);
	VeilXf.SetNum(VeilCount);
	FilamentNodes.SetNum(Filaments);
	FilamentRZ.SetNum(Filaments);
	FRandomStream Rng(20261221);
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		P.Seed = Rng.FRand();
		P.Phase = Rng.FRand() * 2.f * PI;
		if (I < CoreCount)
		{
			// Dense helical wall: 5 ribbon arms; Phase drifts with Omega(Tp) so the arms shear into spirals.
			P.Kind = 0;
			P.Strand = I % 5;
			P.Tp = Rng.FRand();
			P.Size = FMath::Lerp(130.f, 430.f, P.Tp) * (0.60f + 0.80f * P.Seed);
		}
		else if (((I - CoreCount) % 5) < 3)
		{
			// Soft outer wisps (~60% of veil pool): wide translucent dust sheets around the funnel.
			P.Kind = 1;
			P.Strand = I % 3;
			P.Tp = Rng.FRand();
			P.Size = FMath::Lerp(280.f, 700.f, P.Tp) * (0.65f + 0.70f * P.Seed);
		}
		else
		{
			// Ground debris skirt (~40% of veil pool): fast low dust ring hugging the base of the vortex.
			P.Kind = 2;
			P.Strand = 0;
			P.Tp = Rng.FRand() * 0.085f;
			P.Size = FMath::Lerp(200.f, 460.f, P.Seed);
		}
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(P.Tp, 0.58f) + 0.8f * FMath::Pow(P.Tp, 6.f));
		const float Rad = (P.Kind == 2 ? Rw * (1.2f + 0.9f * P.Seed) : Rw * (P.Kind == 1 ? 1.15f + 0.55f * P.Seed : 1.0f));
		const float Ang = P.Phase + P.Strand * (2.f * PI / (P.Kind == 0 ? 5.f : 3.f)) + P.Tp * (P.Kind == 0 ? 7.5f : 4.0f);
		const FTransform InitXf(FVector(TornadoXY.X + FMath::Cos(Ang) * Rad, TornadoXY.Y + FMath::Sin(Ang) * Rad, TornadoBaseZ + P.Tp * TornadoHeightCm));
		if (I < CoreCount) TwisterXf[I] = InitXf; else VeilXf[I - CoreCount] = InitXf;
	}

	// Two runtime-created ISMs sharing the soft-sprite master material: dense core wall + outer dust envelope / ground skirt.
	if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"));
		UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		const bool bDebug = FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister"));
		UMaterialInterface* Basic = bDebug ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")) : nullptr;
		auto MakeISM = [this, Plane](const TCHAR* Name, const TArray<FTransform>& Init) -> UInstancedStaticMeshComponent*
		{
			UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
			AddInstanceComponent(ISM);
			ISM->SetupAttachment(RootComponent);
			ISM->RegisterComponent();
			ISM->SetStaticMesh(Plane);
			ISM->SetMobility(EComponentMobility::Movable);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetGenerateOverlapEvents(false);
			ISM->SetCastShadow(false);
			ISM->SetReceivesDecals(false);
			ISM->bAffectDistanceFieldLighting = false;
			ISM->AddInstances(Init, false, true, false);
			ISM->UpdateBounds();
			return ISM;
		};
		TwisterISM = MakeISM(TEXT("TwisterISM"), TwisterXf);
		VeilISM = MakeISM(TEXT("VeilISM"), VeilXf);
		if (TwisterISM) TwisterISM->SetBoundsScale(1500.f);
		if (VeilISM) VeilISM->SetBoundsScale(1500.f);
		if (Master)
		{
			// Core wisps: sparse soft accents hugging the shell (the shell mesh carries the main silhouette).
			TwisterMID = UMaterialInstanceDynamic::Create(Master, this);
			if (Tex) TwisterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			TwisterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.66f, 0.50f, 0.34f, 1.f));
			TwisterMID->SetScalarParameterValue(TEXT("Opacity"), 0.36f);
			TwisterMID->SetScalarParameterValue(TEXT("Gain"), 0.55f);
			TwisterISM->SetMaterial(0, TwisterMID);
			// Outer wisps + base skirt: paler, sun-bleached dust with softer coverage.
			VeilMID = UMaterialInstanceDynamic::Create(Master, this);
			if (Tex) VeilMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			VeilMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.80f, 0.64f, 0.46f, 1.f));
			VeilMID->SetScalarParameterValue(TEXT("Opacity"), 0.32f);
			VeilMID->SetScalarParameterValue(TEXT("Gain"), 0.55f);
			VeilISM->SetMaterial(0, VeilMID);
		}
		if (Basic)
		{
			TwisterISM->SetMaterial(0, Basic);
			VeilISM->SetMaterial(0, Basic);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] twister filaments=%d particles=%d core=%d veil=%d (ism=%d/%d mid=%d/%d) R0=%.0f height=%.0f gamma=%.0f"),
		Filaments, TwisterCount, CoreCount, VeilCount, TwisterISM ? 1 : 0, VeilISM ? 1 : 0, TwisterMID ? 1 : 0, VeilMID ? 1 : 0,
		TornadoR0Cm, TornadoHeightCm, TornadoGamma);
	if (TwisterISM)
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] ism reg=%d vis=%d hidden=%d mat=%s bounds=(%.0f,%.0f,%.0f)+/-(%.0f,%.0f,%.0f) xf0=(%.0f,%.0f,%.0f) xfN=(%.0f,%.0f,%.0f)"),
			TwisterISM->IsRegistered() ? 1 : 0, TwisterISM->IsVisible() ? 1 : 0, TwisterISM->bHiddenInGame ? 1 : 0,
			TwisterISM->GetMaterial(0) ? *TwisterISM->GetMaterial(0)->GetName() : TEXT("null"),
			TwisterISM->Bounds.Origin.X, TwisterISM->Bounds.Origin.Y, TwisterISM->Bounds.Origin.Z,
			TwisterISM->Bounds.BoxExtent.X, TwisterISM->Bounds.BoxExtent.Y, TwisterISM->Bounds.BoxExtent.Z,
			TwisterXf[0].GetLocation().X, TwisterXf[0].GetLocation().Y, TwisterXf[0].GetLocation().Z,
			TwisterXf[CoreCount - 1].GetLocation().X, TwisterXf[CoreCount - 1].GetLocation().Y, TwisterXf[CoreCount - 1].GetLocation().Z);
		if (VeilISM)
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] veil reg=%d vis=%d mat=%s bounds=(%.0f,%.0f,%.0f)+/-(%.0f,%.0f,%.0f)"),
				VeilISM->IsRegistered() ? 1 : 0, VeilISM->IsVisible() ? 1 : 0,
				VeilISM->GetMaterial(0) ? *VeilISM->GetMaterial(0)->GetName() : TEXT("null"),
				VeilISM->Bounds.Origin.X, VeilISM->Bounds.Origin.Y, VeilISM->Bounds.Origin.Z,
				VeilISM->Bounds.BoxExtent.X, VeilISM->Bounds.BoxExtent.Y, VeilISM->Bounds.BoxExtent.Z);
		}
	}
}

void AFuelSandboxActor::InitFunnelMesh()
{
	const int32 VCount = FunnelRings * (FunnelSegs + 1);
	auto Alloc = [VCount](TArray<FVector>& V, TArray<FVector>& N, TArray<FVector2D>& UV, TArray<FLinearColor>& C, TArray<FProcMeshTangent>& T)
	{
		V.SetNumZeroed(VCount); N.SetNumZeroed(VCount); UV.SetNumZeroed(VCount);
		C.Init(FLinearColor::White, VCount); T.SetNum(VCount);
	};
	Alloc(FunnelCoreV, FunnelCoreN, FunnelCoreUV, FunnelCoreC, FunnelCoreT);
	Alloc(FunnelOuterV, FunnelOuterN, FunnelOuterUV, FunnelOuterC, FunnelOuterT);

	TArray<int32> Tris;
	Tris.Reserve((FunnelRings - 1) * FunnelSegs * 6);
	for (int32 R = 0; R < FunnelRings - 1; ++R)
	{
		for (int32 J = 0; J < FunnelSegs; ++J)
		{
			const int32 I0 = R * (FunnelSegs + 1) + J;
			const int32 I1 = I0 + 1;
			const int32 I2 = I0 + (FunnelSegs + 1);
			const int32 I3 = I2 + 1;
			Tris.Append({ I0, I1, I2, I1, I3, I2 });
		}
	}
	for (int32 R = 0; R < FunnelRings; ++R)
	{
		const float T = static_cast<float>(R) / (FunnelRings - 1);
		for (int32 J = 0; J <= FunnelSegs; ++J)
		{
			const int32 Idx = R * (FunnelSegs + 1) + J;
			const float A = static_cast<float>(J) / FunnelSegs;
			// Helical UV mapping: U shears with height so the fibre mask screws upward around the flank (twisted-rope look).
			FunnelCoreUV[Idx] = FVector2D(A * 2.0f + T * 3.05f, T * 2.5f);
			FunnelOuterUV[Idx] = FVector2D(A * 1.0f + T * 2.15f, T * 2.0f);
		}
	}

	// Helical dust ropes: 3 strands per set, each a tube rolled along the funnel flank (twist handled in UpdateFunnelRopes).
		RopeInV.SetNumZeroed(RopeVerts); RopeInN.SetNumZeroed(RopeVerts); RopeInUV.SetNumZeroed(RopeVerts);
		RopeInC.Init(FLinearColor::White, RopeVerts); RopeInT.SetNum(RopeVerts);
		RopeOutV.SetNumZeroed(RopeVerts); RopeOutN.SetNumZeroed(RopeVerts); RopeOutUV.SetNumZeroed(RopeVerts);
		RopeOutC.Init(FLinearColor::White, RopeVerts); RopeOutT.SetNum(RopeVerts);
		for (int32 H = 0; H < RopeHelices; ++H)
		{
			const int32 Base = H * RopeVertsPerHelix;
			for (int32 R = 0; R < RopeRings; ++R)
			{
				const float T = static_cast<float>(R) / (RopeRings - 1);
				for (int32 J = 0; J <= RopeSides; ++J)
				{
					const int32 Idx = Base + R * (RopeSides + 1) + J;
					const float U = static_cast<float>(J) / RopeSides;
					// U wraps around the tube once; V runs 7 tiles along the rope so the fibre mask reads as flowing strands.
					RopeInUV[Idx] = FVector2D(U, T * 7.0f);
					RopeOutUV[Idx] = FVector2D(U, T * 6.0f);
				}
			}
		}
		TArray<int32> RopeTris;
		RopeTris.Reserve(RopeHelices * (RopeRings - 1) * RopeSides * 6);
		for (int32 H = 0; H < RopeHelices; ++H)
		{
			const int32 Base = H * RopeVertsPerHelix;
			for (int32 R = 0; R < RopeRings - 1; ++R)
			{
				for (int32 J = 0; J < RopeSides; ++J)
				{
					const int32 I0 = Base + R * (RopeSides + 1) + J;
					const int32 I1 = I0 + 1;
					const int32 I2 = I0 + (RopeSides + 1);
					const int32 I3 = I2 + 1;
					RopeTris.Append({ I0, I1, I2, I1, I3, I2 });
				}
			}
		}

		FunnelMesh = NewObject<UProceduralMeshComponent>(this, TEXT("FunnelMesh"));
		AddInstanceComponent(FunnelMesh);
		FunnelMesh->SetupAttachment(RootComponent);
		FunnelMesh->RegisterComponent();
		FunnelMesh->SetMobility(EComponentMobility::Movable);
		FunnelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FunnelMesh->SetGenerateOverlapEvents(false);
		FunnelMesh->SetCastShadow(false);
		FunnelMesh->SetReceivesDecals(false);
		FunnelMesh->bUseAsyncCooking = false;
		FunnelMesh->bAffectDistanceFieldLighting = false;
		FunnelMesh->CreateMeshSection_LinearColor(0, FunnelCoreV, Tris, FunnelCoreN, FunnelCoreUV, FunnelCoreC, FunnelCoreT, false);
		FunnelMesh->CreateMeshSection_LinearColor(1, FunnelOuterV, Tris, FunnelOuterN, FunnelOuterUV, FunnelOuterC, FunnelOuterT, false);
		FunnelMesh->CreateMeshSection_LinearColor(2, RopeInV, RopeTris, RopeInN, RopeInUV, RopeInC, RopeInT, false);
		FunnelMesh->CreateMeshSection_LinearColor(3, RopeOutV, RopeTris, RopeOutN, RopeOutUV, RopeOutC, RopeOutT, false);
		FunnelMesh->SetRelativeLocation(FVector::ZeroVector);

	if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandFunnelShell.M_SandFunnelShell")))
	{
		// Inner core: shadowed umber dust, dense and heavier in tone.
		FunnelCoreMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelCoreMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelCoreMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.46f, 0.30f, 0.16f, 1.f));
		FunnelCoreMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
		FunnelCoreMID->SetScalarParameterValue(TEXT("Gain"), 2.90f);
		FunnelCoreMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(0, FunnelCoreMID);
		// Outer sleeve: sun-bleached sand dust, pale and translucent.
		FunnelOuterMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelOuterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelOuterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.60f, 0.43f, 0.25f, 1.f));
		FunnelOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.75f);
		FunnelOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.45f);
		FunnelOuterMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(1, FunnelOuterMID);
		// Inner helical dust ropes: dark, dense umber strands.
		FunnelRopeInnerMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelRopeInnerMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelRopeInnerMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.54f, 0.34f, 0.17f, 1.f));
		FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
		FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Gain"), 2.60f);
		FunnelRopeInnerMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(2, FunnelRopeInnerMID);
		// Outer helical bands: pale sunlit sand ribbons.
		FunnelRopeOuterMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelRopeOuterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelRopeOuterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.80f, 0.58f, 0.34f, 1.f));
		FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.85f);
		FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.25f);
		FunnelRopeOuterMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(3, FunnelRopeOuterMID);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister")))
	{
		if (UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			for (int32 S = 0; S < 4; ++S) FunnelMesh->SetMaterial(S, Basic);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] funnel mesh rings=%d segs=%d verts/shell=%d core=%d outer=%d"),
		FunnelRings, FunnelSegs, VCount, FunnelCoreMID ? 1 : 0, FunnelOuterMID ? 1 : 0);
}

void AFuelSandboxActor::UpdateFunnelMesh(float Dt)
{
	if (!FunnelMesh) return;
	const float H = TornadoHeightCm;
	const float TS = SimTime;
	const float K2PI = 2.f * PI;
	for (int32 Shell = 0; Shell < 2; ++Shell)
	{
		const bool bCore = Shell == 0;
		const float RScale = bCore ? 0.74f : 1.06f;
		TArray<FVector>& V = bCore ? FunnelCoreV : FunnelOuterV;
		TArray<FVector>& N = bCore ? FunnelCoreN : FunnelOuterN;
		TArray<FLinearColor>& C = bCore ? FunnelCoreC : FunnelOuterC;
		const float TopT = 1.0f;
		const float ZBase = TornadoBaseZ + (bCore ? -40.f : -70.f);
		for (int32 R = 0; R < FunnelRings; ++R)
		{
			const float T = static_cast<float>(R) / (FunnelRings - 1);
			const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
			// Radial slope -> normal tilt (surface widening upward faces slightly downward).
			const float Tp = FMath::Min(1.f, T + 0.04f), Tm = FMath::Max(0.f, T - 0.04f);
			const float Rp = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tp, 0.58f) + 0.8f * FMath::Pow(Tp, 6.f));
			const float Rm = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tm, 0.58f) + 0.8f * FMath::Pow(Tm, 6.f));
			const float Nz = FMath::Clamp(-(Rp - Rm) * RScale / (H * 0.08f) * 0.85f, -0.55f, 0.25f);
			float Ax, Ay; TornadoAxisAt(T, Ax, Ay);
			const float Z = ZBase + T * H * TopT;
			for (int32 J = 0; J <= FunnelSegs; ++J)
			{
				const int32 Idx = R * (FunnelSegs + 1) + J;
				const float A = (static_cast<float>(J) / FunnelSegs) * K2PI;
				float Ripple;
				// Rotation speed: arms sweep the wall at ~1.2-1.6 rev/s so rotation is unmistakable even in a still frame.
				// Height-coupled phase terms (T*N) turn the flutes into helical ribs that screw UP the flank.
				if (bCore)
					Ripple = 0.110f * FMath::Sin(3.f * A - 6.4f * TS + T * 18.f) + 0.055f * FMath::Sin(5.f * A + 8.2f * TS - T * 27.f) + 0.032f * FMath::Sin(7.f * A + 3.4f * TS + T * 11.f);
				else
					Ripple = 0.140f * FMath::Sin(2.f * A - 4.2f * TS + T * 14.f) + 0.070f * FMath::Sin(4.f * A + 6.2f * TS - T * 21.f) + 0.038f * FMath::Sin(7.f * A - 9.0f * TS + T * 9.f);
				const float Rad = FMath::Max(20.f, Rw * RScale * (1.f + Ripple));
				const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
				const FVector P(TornadoXY.X + Ax + Ca * Rad, TornadoXY.Y + Ay + Sa * Rad, Z);
				const FVector Nrm = FVector(Ca, Sa, Nz).GetSafeNormal();
				const FVector ToCam = (LastCamLoc - P).GetSafeNormal();
				const float DNL = FVector::DotProduct(Nrm, SunDir);
				const float Wrap = FMath::Clamp(DNL * 0.5f + 0.5f, 0.f, 1.f);
				const float WrapS = Wrap * Wrap * (3.f - 2.f * Wrap);
				float Shade = FMath::Lerp(0.36f, 1.06f, WrapS);
				const float Rim = FMath::Pow(1.f - FMath::Clamp(FVector::DotProduct(Nrm, ToCam), 0.f, 1.f), 2.2f);
				Shade += Rim * (bCore ? 0.05f : 0.16f) * (0.45f + 0.55f * Wrap);
				if (bCore) Shade *= 0.62f; // inner core sits in its own shadow
				Shade = FMath::Min(Shade, bCore ? 0.98f : 0.90f);
				float Alpha = Smooth01(T / 0.035f) * Smooth01((1.f - T) / (bCore ? 0.16f : 0.22f));
				Alpha *= FMath::Lerp(1.0f, 0.72f, T);
				Alpha *= 0.92f + 0.08f * FMath::Sin(3.f * A - TS * 2.6f + T * 7.f);
				V[Idx] = P;
				N[Idx] = Nrm;
				// Rotating spiral density/shading arms (2 heavy arms on the core, 3 wider on the sleeve) locked to the
				// ripple phase above: bright sunlit ridges and dark troughs sweep around and UP the funnel as helices.
				const float ArmPh = bCore ? (2.f * A - 6.2f * TS + T * 14.f) : (3.f * A - 4.2f * TS + T * 10.5f);
				const float Arm = 0.5f + 0.5f * FMath::Sin(ArmPh);
				const float Arm2 = 0.5f + 0.5f * FMath::Sin(ArmPh * 1.6f + 1.1f - TS * 2.3f);
				if (bCore)
				{
					// Keep the silhouette solid; rotation reads through sweeping light/dark spiral bands.
					Alpha *= 0.86f + 0.16f * Arm;
					Shade *= 0.64f + 0.48f * Arm + 0.12f * Arm2;
				}
				else
				{
					Alpha *= 0.58f + 0.28f * Arm;
					Shade *= 0.68f + 0.42f * Arm + 0.10f * Arm2;
				}
				C[Idx] = FLinearColor(Shade * (0.86f + 0.14f * Wrap), Shade * (0.82f + 0.16f * Wrap), Shade * (0.78f + 0.20f * Wrap), FMath::Clamp(Alpha, 0.f, 1.f));
			}
		}
	}
	FunnelMesh->UpdateMeshSection_LinearColor(0, FunnelCoreV, FunnelCoreN, FunnelCoreUV, FunnelCoreC, FunnelCoreT);
	FunnelMesh->UpdateMeshSection_LinearColor(1, FunnelOuterV, FunnelOuterN, FunnelOuterUV, FunnelOuterC, FunnelOuterT);
	// Fast helical scroll: the core pattern sweeps ~2.6 tiles/s sideways (du/dt > 0 means left-to-right on the wall)
	// while V pulls the fibre mask upward (-V) so the surface streams up the funnel like a twisted rope.
	if (FunnelCoreMID) { FunnelCoreMID->SetScalarParameterValue(TEXT("ScrollU"), -TS * 2.6f); FunnelCoreMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 2.15f); }
	if (FunnelOuterMID) { FunnelOuterMID->SetScalarParameterValue(TEXT("ScrollU"), -TS * 1.45f); FunnelOuterMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 1.55f); }
	UpdateFunnelRopes(Dt);
	if (FunnelRopeInnerMID) { FunnelRopeInnerMID->SetScalarParameterValue(TEXT("ScrollU"), 0.f); FunnelRopeInnerMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 3.2f); }
	if (FunnelRopeOuterMID) { FunnelRopeOuterMID->SetScalarParameterValue(TEXT("ScrollU"), 0.f); FunnelRopeOuterMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 2.4f); }
}

// Helical dust ropes: tubes rolled around the funnel flank. Angle = base + twist*T + spin*t, so each rope visibly
// corkscrews UP the funnel while the whole pattern turns (inner faster than outer, same rotation sense as the shell).
void AFuelSandboxActor::UpdateFunnelRopes(float Dt)
{
	if (!FunnelMesh || RopeInV.Num() != RopeVerts) return;
	const float H = TornadoHeightCm;
	const float KS = SimTime;
	const float K2PI = 2.f * PI;
	for (int32 SetIdx = 0; SetIdx < 2; ++SetIdx)
	{
		const bool bInner = SetIdx == 0;
		TArray<FVector>& V = bInner ? RopeInV : RopeOutV;
		TArray<FVector>& N = bInner ? RopeInN : RopeOutN;
		TArray<FLinearColor>& C = bInner ? RopeInC : RopeOutC;
		const float RadFactor = bInner ? 0.90f : 1.16f;
		const float TubeFactor = bInner ? 0.145f : 0.105f;
		const float TwistTurns = bInner ? 1.85f : 1.20f;   // full turns each rope wraps from base to top
		const float SpinRate = bInner ? 6.6f : 4.2f;       // rad/s around the axis
		const float ZBase = TornadoBaseZ + (bInner ? 60.f : -20.f);
		for (int32 HIdx = 0; HIdx < RopeHelices; ++HIdx)
		{
			const int32 Base = HIdx * RopeVertsPerHelix;
			const float A0 = HIdx * (K2PI / RopeHelices);
			for (int32 R = 0; R < RopeRings; ++R)
			{
				const float T = static_cast<float>(R) / (RopeRings - 1);
				// Taper to points at both ends so ropes merge into the funnel instead of ending as cut pipes.
				const float Taper = FMath::Sin(FMath::Clamp(T, 0.f, 1.f) * PI);
				const float Rshape = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
				const float Rc = FMath::Max(30.f, Rshape * RadFactor);
				const float TubeR = FMath::Max(14.f, Rshape * TubeFactor) * FMath::Pow(FMath::Max(Taper, 0.02f), 0.55f);
				const float A = A0 + T * K2PI * TwistTurns + KS * SpinRate;
				// Slight breathing wobble of the rope centreline so it reads as turbulent dust, not a metal spring.
				const float RWob = 1.f + 0.06f * FMath::Sin(T * 15.f - KS * 5.2f + HIdx * 2.1f);
				float Ax, Ay; TornadoAxisAt(T, Ax, Ay);
				const FVector Center(TornadoXY.X + Ax + FMath::Cos(A) * Rc * RWob, TornadoXY.Y + Ay + FMath::Sin(A) * Rc * RWob, ZBase + T * H);
				const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
				const FVector Radial(Ca, Sa, 0.f);
				const FVector Up(0.f, 0.f, 1.f);
				const float Fade = Smooth01(T / 0.05f) * Smooth01((1.f - T) / 0.22f);
				// Pulses travel up each rope (~2.2 tiles/s in T) so the updraft reads even in motion.
				const float Pulse = 0.78f + 0.22f * FMath::Sin(T * 22.f - KS * 8.0f + HIdx * 2.3f);
				for (int32 J = 0; J <= RopeSides; ++J)
				{
					const int32 Idx = Base + R * (RopeSides + 1) + J;
					const float Phi = (static_cast<float>(J) / RopeSides) * K2PI;
					const float Cp = FMath::Cos(Phi), Sp = FMath::Sin(Phi);
					const FVector Nrm = (Radial * Cp + Up * Sp).GetSafeNormal();
					V[Idx] = Center + Nrm * TubeR;
					N[Idx] = Nrm;
					const float DNL = FVector::DotProduct(Nrm, SunDir);
					const float Wrap = FMath::Clamp(DNL * 0.5f + 0.5f, 0.f, 1.f);
					const float WrapS = Wrap * Wrap * (3.f - 2.f * Wrap);
					float Shade = FMath::Lerp(0.58f, 1.16f, WrapS);
					if (bInner) Shade *= 0.86f;
					Shade = FMath::Min(Shade, 1.08f);
					const float Alpha = FMath::Clamp(Fade * Pulse * (bInner ? 0.96f : 0.85f), 0.f, 1.f);
					C[Idx] = FLinearColor(Shade, Shade * 0.97f, Shade * 0.93f, Alpha);
				}
			}
		}
		if (bInner) FunnelMesh->UpdateMeshSection_LinearColor(2, RopeInV, RopeInN, RopeInUV, RopeInC, RopeInT);
		else FunnelMesh->UpdateMeshSection_LinearColor(3, RopeOutV, RopeOutN, RopeOutUV, RopeOutC, RopeOutT);
	}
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

void AFuelSandboxActor::InitSandbox(const FVector& CamLoc, const FVector& CamFwd)
{
	LastCamLoc = CamLoc;
	FVector FwdFlat(CamFwd.X, CamFwd.Y, 0.f);
	if (!FwdFlat.Normalize()) FwdFlat = FVector::ForwardVector;
	LastCamRight = FVector::CrossProduct(FVector::UpVector, FwdFlat).GetSafeNormal();

	// Pick the tornado anchor automatically: scan a fan of directions around the view axis at 72-94 m and keep the
	// candidate whose base is actually visible from the camera (no dune ridge in the line of sight), outside the
	// road corridor, preferring centred & nearer spots.
	FVector2D BestCand(CamLoc.X + FwdFlat.X * 10500.f + LastCamRight.X * 1000.f, CamLoc.Y + FwdFlat.Y * 10500.f + LastCamRight.Y * 1000.f);
	float BestScore = -1e12f;
	const float CamZ = CamLoc.Z;
	for (int32 Ai = 0; Ai < 9; ++Ai)
	{
		const float Ang = FMath::DegreesToRadians((Ai - 4) * 7.5f); // -30..+30 deg around view axis
		const float CS = FMath::Cos(Ang), SN = FMath::Sin(Ang);
		const FVector2D Dir(FwdFlat.X * CS - FwdFlat.Y * SN, FwdFlat.X * SN + FwdFlat.Y * CS);
		for (int32 Di = 0; Di < 3; ++Di)
		{
			const float Dist = 7200.f + Di * 1100.f;
			const FVector2D C(CamLoc.X + Dir.X * Dist, CamLoc.Y + Dir.Y * Dist);
			int32 St = 1; float RoadDist = 1e9f;
			FFuelTerrain::SinaiNearest(C.X, C.Y, St, RoadDist);
			const float RH = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(St, 0, FuelConst::SinaiStageCount - 1));
			if (RoadDist < RH + 1800.f || FFuelTerrain::SinaiTrackMaskAt(C.X, C.Y) >= 0.05f) continue;
			const float BaseZ = FFuelTerrain::SinaiMeshHeightCm(C.X, C.Y);
			float ClearBase = 1e9f, ClearMid = 1e9f;
			for (int32 Ti = 0; Ti < 2; ++Ti)
			{
				const float TgtZ = BaseZ + (Ti == 0 ? 90.f : 480.f);
				for (int32 Si = 1; Si <= 26; ++Si)
				{
					const float F = Si / 27.f;
					const float SX = CamLoc.X + (C.X - CamLoc.X) * F;
					const float SY = CamLoc.Y + (C.Y - CamLoc.Y) * F;
					const float Sight = (CamZ + (TgtZ - CamZ) * F) - FFuelTerrain::SinaiMeshHeightCm(SX, SY);
					if (Ti == 0) ClearBase = FMath::Min(ClearBase, Sight); else ClearMid = FMath::Min(ClearMid, Sight);
				}
			}
			// Base visibility dominates: the funnel foot must stand clear of dune ridges.
			const float Clear = FMath::Min(ClearBase * 2.4f, ClearMid);
			const float Score = Clear - 55.f * FMath::Abs(Ai - 4) - 0.006f * Dist;
			if (Score > BestScore) { BestScore = Score; BestCand = C; }
		}
	}
	TornadoXY = BestCand;
	TornadoBaseZ = FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y);
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] anchor pick score=%.0f dist=%.0f baseZ=%.0f camZ=%.0f"),
		BestScore, FVector2D::Distance(TornadoXY, FVector2D(CamLoc.X, CamLoc.Y)), TornadoBaseZ, CamZ);
	SandOrigin = TornadoXY - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);

	// Sun azimuth inferred from the parked view: key light comes from screen-right, slightly behind camera, high in the sky.
	SunDir = (LastCamRight * 0.78f - FwdFlat * 0.35f + FVector::UpVector * 0.55f).GetSafeNormal();

	// P2: random storm cell — the tornado no longer spawns in a fixed slot ahead of the car. Pick a random off-road
	// anchor around the camera (PickTornadoAnchor) and let it grow in from a small birth funnel.
	bTornadoAnchorValid = false;
	PickTornadoAnchor(CamLoc, FwdFlat, true);
	SetTornadoSize(0.10f);
	InitSand();
	InitTwisterParticles();
	InitFunnelMesh();
	InitFluid();
	InitWindField();
	InitAmbientStorm();
	bProduction = false;
	// Let the sand bed settle a couple of seconds before the first frame is shown so patterns are already readable.
	for (int32 I = 0; I < 40; ++I) { StepWindAndFlux(0.05f); StepSand(0.05f); }
	UploadSandMesh();
	bInited = true;
	ApplyStormFade();
	LogDiag(TEXT("init"));
}

void AFuelSandboxActor::InitProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS)
{
	bProduction = true;
	bProdHasCam = false;
	bFluidBoxInit = false;
	ProdFade = 0.f;
	ProdWindCm = FVector(FMath::Max(WindCmS.X, 500.f), WindCmS.Y, 0.f);
	FVector FwdFlat(CamFwd.X, CamFwd.Y, 0.f);
	if (!FwdFlat.Normalize()) FwdFlat = FVector::ForwardVector;
	LastCamLoc = CamLoc;
	LastCamRight = FVector::CrossProduct(FVector::UpVector, FwdFlat).GetSafeNormal();

	// Storm-cell anchor ahead of the camera: fan -35..+35 deg at 54..80 m, off-road corridor, line of sight clear.
	FVector2D BestCand(CamLoc.X + FwdFlat.X * 6800.f, CamLoc.Y + FwdFlat.Y * 6800.f);
	float BestScore = -1e12f;
	const float CamZ = CamLoc.Z;
	for (int32 Ai = 0; Ai < 9; ++Ai)
	{
		const float Ang = FMath::DegreesToRadians((Ai - 4) * 8.5f);
		const float CS = FMath::Cos(Ang), SN = FMath::Sin(Ang);
		const FVector2D Dir(FwdFlat.X * CS - FwdFlat.Y * SN, FwdFlat.X * SN + FwdFlat.Y * CS);
		for (int32 Di = 0; Di < 2; ++Di)
		{
			const float Dist = 5600.f + Di * 1500.f;
			const FVector2D C(CamLoc.X + Dir.X * Dist, CamLoc.Y + Dir.Y * Dist);
			int32 St = 1; float RoadDist = 1e9f;
			FFuelTerrain::SinaiNearest(C.X, C.Y, St, RoadDist);
			const float RH = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(St, 0, FuelConst::SinaiStageCount - 1));
			if (RoadDist < RH + 1300.f || FFuelTerrain::SinaiTrackMaskAt(C.X, C.Y) >= 0.10f) continue;
			const float BaseZ = FFuelTerrain::SinaiMeshHeightCm(C.X, C.Y);
			float Clear = 1e9f;
			for (int32 Ti = 0; Ti < 2; ++Ti)
			{
				const float TgtZ = BaseZ + (Ti == 0 ? 80.f : 420.f);
				for (int32 Si = 1; Si <= 12; ++Si)
				{
					const float F = Si / 13.f;
					const float SX = CamLoc.X + (C.X - CamLoc.X) * F;
					const float SY = CamLoc.Y + (C.Y - CamLoc.Y) * F;
					const float SightZ = CamZ + (TgtZ - CamZ) * F;
					Clear = FMath::Min(Clear, SightZ - FFuelTerrain::SinaiMeshHeightCm(SX, SY));
				}
			}
			// Prefer strongly lateral anchors so the funnel stands beside the racing line, never on it.
			const float Lat = FMath::Abs(static_cast<float>(Ai - 4)) / 4.f;
			const float Score = Clear + 140.f * Lat - 0.008f * Dist;
			if (Score > BestScore) { BestScore = Score; BestCand = C; }
		}
	}
	TornadoXY = BestCand;
	const float SideDot = (TornadoXY.X - CamLoc.X) * LastCamRight.X + (TornadoXY.Y - CamLoc.Y) * LastCamRight.Y;
	ProdSide = SideDot >= 0.f ? 1.f : -1.f;
	TornadoBaseZ = FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y);
	SunDir = (LastCamRight * 0.70f - FwdFlat * 0.30f + FVector::UpVector * 0.65f).GetSafeNormal();
	// Sand bed centred ~46 m ahead of the camera: roadside drifts stay visible while the funnel stands inside the patch.
	ProdPatchCenter = FVector2D(CamLoc.X + FwdFlat.X * 4600.f, CamLoc.Y + FwdFlat.Y * 4600.f);
	SandOrigin = ProdPatchCenter - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);

	InitSand();
	InitTwisterParticles();
	InitFunnelMesh();
	InitFluid();
	InitAmbientStorm();
	for (int32 I = 0; I < 8; ++I) { StepWindAndFlux(0.05f); StepSand(0.05f); }
	UploadSandMesh();
	bInited = true;
	bFluidBoxInit = true;
	ProdCamPrev = CamLoc;
	UpdateProdFluidBox();
	ApplyStormFade();
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] prod_init anchor=(%.0f,%.0f) side=%.0f score=%.0f baseZ=%.0f wind=(%.0f,%.0f)"),
		TornadoXY.X, TornadoXY.Y, ProdSide, BestScore, TornadoBaseZ, ProdWindCm.X, ProdWindCm.Y);
	LogDiag(TEXT("prod_init"));
}

void AFuelSandboxActor::UpdateProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS, float Fade)
{
	ProdCamLoc = CamLoc;
	FVector F = CamFwd;
	F.Z = 0.f;
	if (F.Normalize()) ProdCamFwd = F;
	ProdCamRight = FVector::CrossProduct(FVector::UpVector, ProdCamFwd).GetSafeNormal();
	if (WindCmS.SizeSquared2D() > 1.f) ProdWindCm = FVector(FMath::Max(WindCmS.X, 500.f), WindCmS.Y, 0.f);
	ProdFade = FMath::Clamp(Fade, 0.f, 1.f);
	LastCamLoc = CamLoc;
	LastCamRight = ProdCamRight;
}

void AFuelSandboxActor::PickTornadoAnchor(const FVector& CamLoc, const FVector& CamFwd, bool bInitial)
{
	FRandomStream Rng(static_cast<int32>(FPlatformTime::Cycles64() & 0x7fffffff) ^ ((++TornadoAnchorCounter) * 7919 + 13));
	const float BaseAng = FMath::Atan2(CamFwd.Y, CamFwd.X);
	// keep the funnel inside the typical driving view cone so random formation stays gameplay-visible (P2: +-32 deg initial, +-55 deg re-picks)
	const float SpreadDeg = bInitial ? 32.f : 55.f;
	FVector2D Best(CamLoc.X + CamFwd.X * 9000.f, CamLoc.Y + CamFwd.Y * 9000.f);
	float BestScore = -1e12f;
	for (int32 Ci = 0; Ci < 48; ++Ci)
	{
		const float Ang = BaseAng + FMath::DegreesToRadians(Rng.FRandRange(-SpreadDeg, SpreadDeg));
		const float Dist = Rng.FRandRange(bInitial ? 7500.f : 8500.f, bInitial ? 10500.f : 16000.f);
		const FVector2D C(CamLoc.X + FMath::Cos(Ang) * Dist, CamLoc.Y + FMath::Sin(Ang) * Dist);
		if (FMath::Abs(C.X - 2200000.f) > 1820000.f || FMath::Abs(C.Y) > 1820000.f) continue;
		int32 St = 1; float RoadDist = 1e9f;
		FFuelTerrain::SinaiNearest(C.X, C.Y, St, RoadDist);
		const float RH = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(St, 0, FuelConst::SinaiStageCount - 1));
		if (RoadDist < RH + 2800.f || FFuelTerrain::SinaiTrackMaskAt(C.X, C.Y) >= 0.06f) continue;
		const float H = FFuelTerrain::SinaiMeshHeightCm(C.X, C.Y);
		if (H < 60.f) continue; // sea / shoreline sheet
		const float Score = Rng.FRandRange(0.f, 900.f) + FMath::Min(RoadDist, 9000.f) * 0.03f - FMath::Abs(Dist - 10500.f) * 0.015f;
		if (Score > BestScore) { BestScore = Score; Best = C; }
	}
	TornadoXY = Best;
	TornadoBaseZ = FFuelTerrain::SinaiMeshHeightCm(Best.X, Best.Y);
	TornadoHeading = Rng.FRandRange(0.f, 2.f * PI);
	TornadoWanderSeed = Rng.FRandRange(0.f, 100.f);
	TornadoPhase = Rng.FRandRange(0.f, 6.28f);
	TornadoLife = 0.f;
	TornadoSpawnAge = 0.f;
	TornadoLifeSpan = Rng.FRandRange(70.f, 115.f);
	TornadoSpeed = Rng.FRandRange(170.f, 330.f);
	bTornadoAnchorValid = true;
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado anchor #%d at (%.0f,%.0f) dist=%.0f life=%.0fs speed=%.0f"), TornadoAnchorCounter, Best.X, Best.Y, FVector2D::Distance(Best, FVector2D(CamLoc.X, CamLoc.Y)), TornadoLifeSpan, TornadoSpeed);
}

void AFuelSandboxActor::SetTornadoSize(float S)
{
	const float C = FMath::Clamp(S, 0.05f, 1.15f);
	TornadoGrow = C;
	TornadoR0Cm = TornadoR0Base * C;
	TornadoHeightCm = TornadoHeightBase * (0.30f + 0.70f * C);
	TornadoCoreCm = TornadoCoreBase * (0.55f + 0.45f * C);
	TornadoGamma = TornadoGammaBase * (0.25f + 0.75f * C);
}

void AFuelSandboxActor::UpdateProdFollow(float Dt)
{
	const FVector Cam = ProdCamLoc;
	FVector F = ProdCamFwd; F.Z = 0.f;
	if (!F.Normalize()) F = FVector::ForwardVector;
	if (!bTornadoAnchorValid) PickTornadoAnchor(Cam, F, true);

	// ---- P2: free-roaming, randomly forming tornado (independent from the camera / car) ----
	TornadoLife += Dt;
	TornadoSpawnAge += Dt;
	const float GrowIn = FMath::SmoothStep(0.f, 7.f, TornadoSpawnAge);
	const float FadeOut = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((TornadoLifeSpan - TornadoLife) / 9.f, 0.f, 1.f));
	SetTornadoSize(FMath::Max(0.05f, GrowIn * FadeOut));
	// slow meander: the heading wanders on its own (not tied to the player's driving line)
	TornadoHeading += FMath::Sin(SimTime * 0.073f + TornadoWanderSeed) * 0.24f * Dt;
	const float Speed = TornadoSpeed * (0.72f + 0.34f * FMath::Sin(SimTime * 0.131f + TornadoWanderSeed * 2.1f));
	TornadoXY += FVector2D(FMath::Cos(TornadoHeading), FMath::Sin(TornadoHeading)) * Speed * Dt;
	const float CamDist = FVector2D::Distance(TornadoXY, FVector2D(Cam.X, Cam.Y));
	if (TornadoLife >= TornadoLifeSpan || CamDist > 27000.f)
	{
		// dissipate & spawn somewhere new
		PickTornadoAnchor(Cam, F, false);
		SetTornadoSize(0.10f);
	}
	const FVector R = FVector::CrossProduct(FVector::UpVector, F).GetSafeNormal();
	const float SideDot = (TornadoXY.X - Cam.X) * R.X + (TornadoXY.Y - Cam.Y) * R.Y;
	ProdSide = SideDot >= 0.f ? 1.f : -1.f;
	bProdHasCam = true;
	ProdCamPrev = Cam;
	// Terrain-following base.
	const float TargetZ = FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y);
	TornadoBaseZ = FMath::Lerp(TornadoBaseZ, TargetZ, 1.f - FMath::Exp(-Dt * 3.f));

	// Roll the sand bed so the drifting cell and the visible roadside stay inside the 72 m patch: the target blends
	// 5 m in front of the car toward the tornado (clamped to 26 m so the bed never jumps).
	FVector2D PatchTarget(Cam.X + F.X * 5000.f, Cam.Y + F.Y * 5000.f);
	FVector2D ToT(TornadoXY.X - PatchTarget.X, TornadoXY.Y - PatchTarget.Y);
	const float TD = ToT.Size();
	if (TD > 2600.f) PatchTarget += ToT * (FMath::Min(TD, 26000.f) - 2600.f) / TD;
	if (FVector2D::Distance(PatchTarget, ProdPatchCenter) > 2000.f)
	{
		RollSandTo(PatchTarget);
	}
}

void AFuelSandboxActor::InitWindField()
{
	WindField.Init(32);
	WindFieldAccum = 0.f;
}

void AFuelSandboxActor::StepWindField(float Dt)
{
	if (WindField.U.size() != static_cast<size_t>(WindField.N) * WindField.N) WindField.Init(32);
	const int32 N = WindField.N;
	const float T = SimTime;
	// Travelling gust packets: moving force dipoles injected along the storm wind, then advected + projected by the
	// Stam stable-fluids solver (incompressible eddies instead of standing sine waves).
	const float WX = bProduction ? FMath::Max(ProdWindCm.X, 500.f) : 2050.f;
	const float WY = bProduction ? ProdWindCm.Y : 520.f;
	for (int32 K = 0; K < 3; ++K)
	{
		const float Ph = T * (0.21f + 0.07f * K) + K * 2.1f;
		const int32 I = static_cast<int32>(N * 0.5f + N * 0.36f * FMath::Sin(Ph + 0.7f * K));
		const int32 J = static_cast<int32>(N * 0.5f + N * 0.36f * FMath::Cos(Ph * 0.83f + 1.3f * K));
		const float Sign = (K % 2 == 0) ? 1.f : -1.f;
		WindField.AddForce(I, J, Sign * (WX / 2000.f) * 2.6f * FMath::Cos(Ph * 1.7f), -Sign * (WY / 2000.f + 0.6f) * 2.6f * FMath::Sin(Ph * 1.3f), Dt);
	}
	WindField.Step(Dt, 0.00002f, 2.4f, 0.975f);
}

FVector2D AFuelSandboxActor::SampleWindField(const FVector& P) const
{
	if (WindField.U.empty()) return FVector2D::ZeroVector;
	// field frame follows the camera (wrapped), 30 m cells
	const float U = (P.X - LastCamLoc.X) / WindFieldSpan + 0.5f;
	const float V = (P.Y - LastCamLoc.Y) / WindFieldSpan + 0.5f;
	if (U < 0.f || U > 1.f || V < 0.f || V > 1.f) return FVector2D::ZeroVector;
	float OutFu, OutFv;
	WindField.Sample(U, V, OutFu, OutFv);
	return FVector2D(FMath::Clamp(OutFu, -1.6f, 1.6f), FMath::Clamp(OutFv, -1.6f, 1.6f));
}

void AFuelSandboxActor::UpdateProdFluidBox()
{
	const FVector NewOrigin(TornadoXY.X - FNx * FCellCm * 0.5f, TornadoXY.Y - FNy * FCellCm * 0.5f, TornadoBaseZ - 220.f);
	if (!bFluidBoxInit || !NewOrigin.Equals(FluidOrigin, 0.25f))
	{
		FluidOrigin = NewOrigin;
		bFluidBoxInit = true;
	}
	if (VolumeBox && VolumeBox->GetStaticMesh())
	{
		const FVector Ext(FNx * FCellCm, FNy * FCellCm, FNz * FCellZCm);
		if (!VolumeBox->GetComponentLocation().Equals(FluidOrigin + Ext * 0.5f, 0.25f))
			VolumeBox->SetWorldLocation(FluidOrigin + Ext * 0.5f);
		if (VolumeMID)
		{
			VolumeMID->SetVectorParameterValue(TEXT("BoxMin"), FLinearColor(FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, 0.f));
			VolumeMID->SetVectorParameterValue(TEXT("BoxMax"), FLinearColor(FluidOrigin.X + Ext.X, FluidOrigin.Y + Ext.Y, FluidOrigin.Z + Ext.Z, 1.f));
		}
	}
}

void AFuelSandboxActor::RollSandTo(const FVector2D& NewCenter)
{
	const FVector2D CurCenter = SandOrigin + FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);
	const int32 SX = FMath::RoundToInt((NewCenter.X - CurCenter.X) / SandCellCm);
	const int32 SY = FMath::RoundToInt((NewCenter.Y - CurCenter.Y) / SandCellCm);
	const int32 N = SandN;
	if (SX != 0 || SY != 0)
	{
		if (FMath::Abs(SX) >= N || FMath::Abs(SY) >= N)
		{
			SandH.Init(0.f, N * N); SandRoad.Init(0.f, N * N); SandLee.Init(1.f, N * N);
			SandQx.Init(0.f, N * N); SandQy.Init(0.f, N * N); SandDirX.Init(0.f, N * N); SandDirY.Init(0.f, N * N);
		}
		else
		{
			auto Roll = [N, SX, SY](TArray<float>& Arr, float Fill)
			{
				TArray<float> NewA; NewA.SetNumUninitialized(N * N);
				for (int32 J = 0; J < N; ++J)
				{
					for (int32 I = 0; I < N; ++I)
					{
						const int32 OI = I + SX, OJ = J + SY;
						NewA[J * N + I] = (OI >= 0 && OI < N && OJ >= 0 && OJ < N) ? Arr[OJ * N + OI] : Fill;
					}
				}
				Arr = MoveTemp(NewA);
			};
			Roll(SandH, 0.f); Roll(SandRoad, 0.f); Roll(SandLee, 1.f);
			Roll(SandQx, 0.f); Roll(SandQy, 0.f); Roll(SandDirX, 0.f); Roll(SandDirY, 0.f);
		}
	}
	SandOrigin = NewCenter - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);
	ProdPatchCenter = NewCenter;

	// Recompute display mesh world coordinates + cached ground height / road mask for the new footprint.
	const int32 VN = DispVertsPerSide;
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			const float FX = static_cast<float>(I) / DispN, FY = static_cast<float>(J) / DispN;
			const float WX = SandOrigin.X + FX * SandSpanCm;
			const float WY = SandOrigin.Y + FY * SandSpanCm;
			float Road = 0.f;
			DispBaseZ[Idx] = SurfaceBaseZ(WX, WY, &Road);
			DispRoad[Idx] = Road;
			DispVerts[Idx].X = WX;
			DispVerts[Idx].Y = WY;
			DispUVs[Idx] = FVector2D(WX / 4600.f, WY / 4600.f);
		}
	}
}

void AFuelSandboxActor::InitAmbientStorm()
{
	AmbRng.Initialize(4471);
	Streaks.SetNum(StreakCount);
	Stones.SetNum(StoneCount);
	StreakXfs.Init(FTransform::Identity, StreakCount);
	StoneXfs.Init(FTransform::Identity, StoneCount);
	const FVector Cam = LastCamLoc;
	const FVector R = LastCamRight;
	FVector F = FVector::CrossProduct(R, FVector::UpVector).GetSafeNormal();
	if (F.IsNearlyZero()) F = FVector::ForwardVector;

	auto RandomPoint = [this, Cam, F, R](float HalfBox, float MinH, float MaxH, float HeightPow) -> FVector
	{
		const float U = AmbRng.FRandRange(-HalfBox, HalfBox);
		const float V = AmbRng.FRandRange(-HalfBox, HalfBox);
		const float PX = Cam.X + F.X * U + R.X * V;
		const float PY = Cam.Y + F.Y * U + R.Y * V;
		const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
		const float H = FMath::Lerp(MinH, MaxH, FMath::Pow(AmbRng.FRand(), HeightPow));
		return FVector(PX, PY, G + H);
	};

	// Blowing sand streaks: wrapped inside a camera-anchored 72 m box and advected by the storm wind field.
	for (int32 I = 0; I < StreakCount; ++I)
	{
		FStreak& S = Streaks[I];
		S.Seed = AmbRng.FRand();
		S.Len = AmbRng.FRandRange(150.f, 520.f) * (0.75f + 0.5f * S.Seed);
		S.Wid = AmbRng.FRandRange(9.f, 32.f) * (0.7f + 0.6f * S.Seed);
		S.ZBias = FMath::Lerp(25.f, 480.f, FMath::Pow(S.Seed, 1.8f));
		S.Pos = RandomPoint(3400.f, 25.f, 480.f, 1.8f);
	}
	// Flying stones: gravel chunks scattered in the same camera box, low to the ground.
	for (int32 I = 0; I < StoneCount; ++I)
	{
		FStone& S = Stones[I];
		S.Seed = AmbRng.FRand();
		S.Radius = FMath::Lerp(2.6f, 14.f, FMath::Pow(S.Seed, 2.2f));
		const float MaxH = S.Seed > 0.88f ? 340.f : 200.f;
		S.Pos = RandomPoint(2400.f, S.Radius + 2.f, MaxH, 2.2f);
		S.Vel = BaseWindAt(S.Pos) * (0.4f + 0.5f * AmbRng.FRand());
		S.AngAxis = FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-0.6f, 0.6f)).GetSafeNormal();
		if (S.AngAxis.IsNearlyZero()) S.AngAxis = FVector::UpVector;
		S.AngSpeed = AmbRng.FRandRange(3.f, 12.f);
		S.Rot = FQuat(FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f)).GetSafeNormal(), AmbRng.FRandRange(0.f, 6.28f));
	}

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// P2: real rock-chunk mesh for flying stones (falls back to a squashed engine sphere if unavailable)
	UStaticMesh* RockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Rock_01.SM_Rock_01"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RockMesh) RockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Rock_02.SM_Rock_02"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UStaticMesh* StoneMesh = RockMesh ? RockMesh : Sphere;
	StoneMeshRadius = 50.f;
	if (RockMesh)
	{
		const float BR = static_cast<float>(RockMesh->GetBounds().SphereRadius);
		StoneMeshRadius = FMath::Clamp(BR > 1.f ? BR : 50.f, 5.f, 400.f);
	}
	UMaterialInterface* PuffMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"));
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	const bool bDebug = FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister"));
	UMaterialInterface* Basic = bDebug ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")) : nullptr;

	auto MakeISM = [this](const TCHAR* Name, UStaticMesh* Mesh, const TArray<FTransform>& Init, bool bShadow) -> UInstancedStaticMeshComponent*
	{
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(RootComponent);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Mesh);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(bShadow);
		ISM->SetReceivesDecals(false);
		ISM->bAffectDistanceFieldLighting = false;
		ISM->AddInstances(Init, false, true, false);
		ISM->UpdateBounds();
		ISM->SetBoundsScale(1500.f); // camera-wrapped instances: keep the batch out of distance culling
		return ISM;
	};
	if (Plane)
	{
		StreakISM = MakeISM(TEXT("AmbientStreakISM"), Plane, StreakXfs, false);
		if (PuffMaster)
		{
			StreakMID = UMaterialInstanceDynamic::Create(PuffMaster, this);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StreakMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			StreakMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.95f, 0.82f, 0.62f, 1.f));
			StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.42f);
			StreakMID->SetScalarParameterValue(TEXT("Gain"), 1.1f);
			StreakISM->SetMaterial(0, StreakMID);
		}
		if (Basic) StreakISM->SetMaterial(0, Basic);
	}
	if (StoneMesh)
	{
		StoneISM = MakeISM(TEXT("AmbientStoneISM"), StoneMesh, StoneXfs, true);
		if (GroundMaster)
		{
			StoneMID = UMaterialInstanceDynamic::Create(GroundMaster, this);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble.T_PH_Rubble"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble_N.T_PH_Rubble_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
			StoneMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.95f, 0.80f, 0.62f, 1.f));
			StoneMID->SetScalarParameterValue(TEXT("UVScale"), 2.2f);
			StoneISM->SetMaterial(0, StoneMID);
		}
		if (Basic) StoneISM->SetMaterial(0, Basic);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] ambient storm streaks=%d stones=%d streakISM=%d stoneISM=%d"),
		Streaks.Num(), Stones.Num(), StreakISM ? 1 : 0, StoneISM ? 1 : 0);
}

void AFuelSandboxActor::StepAmbientStorm(float Dt, bool bUpload)
{
	if (Streaks.Num() != StreakCount || Stones.Num() != StoneCount) return;
	const FVector Cam = LastCamLoc;
	const FVector R = LastCamRight;
	const FVector F = FVector::CrossProduct(R, FVector::UpVector).GetSafeNormal();
	if (F.IsNearlyZero()) return;
	const float Half = 3600.f;
	const float WrapSpan = Half * 2.f;
	const float T = SimTime;

	// ---- blowing sand streaks ----
	for (int32 I = 0; I < StreakCount; ++I)
	{
		FStreak& S = Streaks[I];
		const FVector V = ParticleWindAt(S.Pos);
		S.Pos += V * Dt * (0.75f + 0.45f * S.Seed);
		if (StreakISM)
		{
			FVector Local = S.Pos - Cam;
			float U = FVector::DotProduct(Local, F);
			float W = FVector::DotProduct(Local, R);
			bool bWrapped = false;
			if (U > Half) { U -= WrapSpan; bWrapped = true; } else if (U < -Half) { U += WrapSpan; bWrapped = true; }
			if (W > Half) { W -= WrapSpan; bWrapped = true; } else if (W < -Half) { W += WrapSpan; bWrapped = true; }
			if (bWrapped)
			{
				const float PX = Cam.X + F.X * U + R.X * W;
				const float PY = Cam.Y + F.Y * U + R.Y * W;
				const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
				S.Pos = FVector(PX, PY, G + S.ZBias);
			}
			else
			{
				// Saltation hop + keep streaks inside the dust layer above the terrain.
				const float G = FFuelTerrain::SinaiMeshHeightCm(S.Pos.X, S.Pos.Y);
				const float Hover = FMath::Sin(T * (2.2f + 2.4f * S.Seed) + S.Seed * 37.f) * 55.f;
				const float TargetZ = G + S.ZBias + Hover;
				S.Pos.Z += (TargetZ - S.Pos.Z) * FMath::Min(1.f, Dt * 3.5f);
			}
		}
		// Build the camera-facing velocity-aligned quad.
		const FVector Vn = V.SizeSquared() > 100.f ? V : F * 1200.f;
		const FVector ToCam = (Cam - S.Pos).GetSafeNormal();
		FVector Long = Vn - ToCam * FVector::DotProduct(Vn, ToCam);
		if (!Long.Normalize()) Long = F;
		const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
		const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(S.Pos, 1.f));
		FTransform Xf(M);
		Xf.SetScale3D(FVector(S.Len / 100.f, S.Wid / 100.f, 1.f));
		StreakXfs[I] = Xf;
	}

	// ---- flying stones: ballistic + aerodynamic drag + vortex pickup + bounce ----
	for (int32 I = 0; I < StoneCount; ++I)
	{
		FStone& S = Stones[I];
		FVector Local = S.Pos - Cam;
		float U = FVector::DotProduct(Local, F);
		float W = FVector::DotProduct(Local, R);
		bool bRespawn = (U > 3000.f || U < -3000.f || W > 3000.f || W < -3000.f || Local.Z > 3200.f);
		if (bRespawn)
		{
			const float NU = AmbRng.FRandRange(-2200.f, 2600.f);
			const float NW = AmbRng.FRandRange(-2700.f, 2700.f);
			const float PX = Cam.X + F.X * NU + R.X * NW;
			const float PY = Cam.Y + F.Y * NU + R.Y * NW;
			const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
			const float MaxH = AmbRng.FRand() > 0.88f ? 420.f : 190.f;
			S.Pos = FVector(PX, PY, G + S.Radius + FMath::Lerp(3.f, MaxH, FMath::Pow(AmbRng.FRand(), 2.2f)));
			S.Vel = ParticleWindAt(S.Pos) * (0.35f + 0.45f * AmbRng.FRand());
			S.Vel.Z += AmbRng.FRandRange(-80.f, 220.f);
			S.Rot = FQuat(FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f)).GetSafeNormal(), AmbRng.FRandRange(0.f, 6.28f));
			S.AngSpeed = AmbRng.FRandRange(3.f, 12.f);
		}
		else
		{
			const FVector WindP = ParticleWindAt(S.Pos);
			const float Drag = (0.42f + 0.55f * S.Seed);
			S.Vel += (WindP * 0.92f - S.Vel) * FMath::Min(1.f, Drag * Dt);
			S.Vel.Z -= 980.f * Dt * (0.72f + 0.30f * S.Seed);
			S.Vel.X += 320.f * FMath::Sin(S.Pos.Y * 0.011f + T * 2.9f + S.Seed * 23.f) * Dt;
			S.Vel.Y += 320.f * FMath::Cos(S.Pos.X * 0.009f + T * 2.3f + S.Seed * 19.f) * Dt;
			S.Pos += S.Vel * Dt;
			const float G = FFuelTerrain::SinaiMeshHeightCm(S.Pos.X, S.Pos.Y);
			if (S.Pos.Z < G + S.Radius)
			{
				S.Pos.Z = G + S.Radius;
				if (S.Vel.Z < 0.f) S.Vel.Z = -S.Vel.Z * 0.34f;
				if (FMath::Abs(S.Vel.Z) < 70.f) S.Vel.Z = 0.f;
				S.Vel.X *= (1.f - FMath::Min(1.f, Dt * 3.5f));
				S.Vel.Y *= (1.f - FMath::Min(1.f, Dt * 3.5f));
				S.AngSpeed *= (1.f - FMath::Min(1.f, Dt * 2.5f));
			}
			else
			{
				S.AngSpeed = FMath::Min(18.f, S.AngSpeed + 6.f * Dt);
			}
			S.Rot = FQuat(S.AngAxis, S.AngSpeed * Dt) * S.Rot;
			S.Rot.Normalize();
		}
		const float Sc = S.Radius / FMath::Max(StoneMeshRadius, 4.f);
		// irregular chunk proportions (never a perfect ball)
		const FVector Sq(0.72f + 0.5f * S.Seed, 0.62f + 0.42f * FMath::Frac(S.Seed * 7.31f), 0.66f + 0.46f * FMath::Frac(S.Seed * 3.17f));
		StoneXfs[I] = FTransform(S.Rot, S.Pos, Sq * Sc);
	}

	// P2 perf: particle instance matrix uploads alternate frames (streak/stone at half rate, veil at half rate) — same visuals, less CPU.
}

void AFuelSandboxActor::ApplyStormFade()
{
	const float F = bProduction ? ProdFade : 1.f;
	if (FunnelCoreMID) { FunnelCoreMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f * F); FunnelCoreMID->SetScalarParameterValue(TEXT("Gain"), 2.90f); }
	if (FunnelOuterMID) { FunnelOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.75f * F); FunnelOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.45f); }
	if (FunnelRopeInnerMID) { FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f * F); FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Gain"), 2.60f); }
	if (FunnelRopeOuterMID) { FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.85f * F); FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.25f); }
	if (TwisterMID) TwisterMID->SetScalarParameterValue(TEXT("Opacity"), 0.36f * F);
	if (VeilMID) VeilMID->SetScalarParameterValue(TEXT("Opacity"), 0.32f * F);
	if (VolumeMID) VolumeMID->SetScalarParameterValue(TEXT("DensityScale"), 0.045f * F);
	if (StreakMID) StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.42f * F);
}

FVector AFuelSandboxActor::GetWindAccelAt(const FVector& PosCm) const
{
	const float Fade = bProduction ? ProdFade : 1.f;
	if (Fade <= 0.02f) return FVector::ZeroVector;
	FVector Out = FVector::ZeroVector;
	// 1) Ambient storm wind pressure (crosswind push + buffeting).
	const FVector Base = BaseWindAt(PosCm);
	Out += FVector(Base.X, Base.Y, 0.f) * (0.0010f * Fade); // ~2 m/s^2 in a 20 m/s storm wind
	Out.Y += 0.8f * Fade * FMath::Sin(SimTime * 0.9f + PosCm.X * 0.00002f);
	// 2) Tornado vortex: inward suction + tangential swirl + updraft lift.
	const float Dz = PosCm.Z - TornadoBaseZ;
	if (Dz > -400.f && Dz < TornadoHeightCm * 0.8f)
	{
		const float DX = PosCm.X - TornadoXY.X, DY = PosCm.Y - TornadoXY.Y;
		const float D = FMath::Sqrt(DX * DX + DY * DY) + 1.f;
		const float Reach = FMath::Max(5200.f, TornadoR0Cm * 2.6f);
		if (D < Reach)
		{
			const float Q = D / Reach;
			const float Prof = FMath::Square(1.f - Q);
			const float Rx = DX / D, Ry = DY / D;
			const float Suck = 11.0f * Prof * Fade;
			const float Swirl = 10.0f * Prof * Fade;
			Out.X += -Rx * Suck - Ry * Swirl;
			Out.Y += -Ry * Suck + Rx * Swirl;
			Out.Z += 1.3f * Prof * Fade * (1.f - 0.6f * FMath::Clamp(Dz / (TornadoHeightCm * 0.8f), 0.f, 1.f));
		}
	}
	if (Out.SizeSquared() > 144.f) Out = Out.GetSafeNormal() * 12.f;
	return Out;
}

FVector AFuelSandboxActor::BaseWindAt(const FVector& P) const
{
	const float T = SimTime;
	const float Gust = 0.72f + 0.28f * FMath::Sin(T * 1.9f) * FMath::Sin(T * 0.63f + 1.1f) + 0.10f * FMath::Sin(T * 5.1f);
	const float WX = bProduction ? FMath::Max(ProdWindCm.X, 500.f) : 2050.f;
	const float WY = bProduction ? ProdWindCm.Y : 520.f;
	// + Stam stable-fluids eddy field (travelling incompressible gusts)
	const FVector2D Wf = SampleWindField(P);
	return FVector(
		WX * Gust + 260.f * FMath::Sin(P.Y * 0.0016f + T * 1.3f) + Wf.X * WX * 0.80f,
		WY * Gust + 220.f * FMath::Sin(P.X * 0.0019f + T * 0.9f) + Wf.Y * WX * 0.80f,
		0.f);
}

FVector AFuelSandboxActor::ParticleWindAt(const FVector& P) const
{
	// Analytic twister flow (vortex + updraft + its own ambient 950/260) blended with the weather's storm wind.
	const FVector Tf = TwisterFlowAt(P);
	const FVector Base = BaseWindAt(P);
	return Tf + FVector(Base.X - 950.f, Base.Y - 260.f, 0.f);
}

void AFuelSandboxActor::StepWindAndFlux(float Dt)
{
	const int32 N = SandN;
	const float T = SimTime;
	// Gust envelope shared by all cells.
	const float Gust = 0.72f + 0.28f * FMath::Sin(T * 1.9f) * FMath::Sin(T * 0.63f + 1.1f) + 0.10f * FMath::Sin(T * 5.1f);
	const FVector2D Wind0 = bProduction ? FVector2D(FMath::Max(ProdWindCm.X, 500.f), ProdWindCm.Y) : FVector2D(2050.f, 520.f);
	const FVector2D BaseWind(Wind0.X * Gust + 180.f * FMath::Sin(T * 2.3f), Wind0.Y * Gust + 260.f * FMath::Sin(T * 1.3f + 0.7f));
	const float Cd = 0.0035f;
	const float UstarT = 30.f;
	const float Kq = 1.55e-3f;
	const float Gamma = TornadoGamma, Rc = TornadoCoreCm;

	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const float WX = SandOrigin.X + I * SandCellCm;
			const float WY = SandOrigin.Y + J * SandCellCm;
			float UX = BaseWind.X + 320.f * FMath::Sin(WX * 0.0021f + WY * 0.0013f + T * 1.4f);
			float UY = BaseWind.Y + 260.f * FMath::Sin(WX * 0.0016f - WY * 0.0019f + T * 1.1f);
			const float DX = WX - TornadoXY.X, DY = WY - TornadoXY.Y;
			const float R = FMath::Sqrt(DX * DX + DY * DY) + 1.e-3f;
			// Burgers-Lamb tangential profile, strongest inside the core; gentle radial inflow ring around the funnel wall.
			const float Vt = Gamma * R / (R * R + Rc * Rc);
			UX += -DY / R * Vt;
			UY += DX / R * Vt;
			const float Inflow = 420.f * FMath::Exp(-FMath::Square((R - 2400.f) / 1700.f));
			UX += -DX / R * Inflow;
			UY += -DY / R * Inflow;

			const float Speed = FMath::Sqrt(UX * UX + UY * UY);
			const float Ustar = FMath::Sqrt(Cd) * Speed;
			const float Ex = FMath::Max(Ustar * Ustar - UstarT * UstarT, 0.f);
			const float Q = Kq * (Ustar / 100.f) * Ex; // saturated saltation flux magnitude (cm^2/s)
			const float InvS = Speed > 1.f ? 1.f / Speed : 0.f;
			SandQx[J * N + I] = Q * UX * InvS;
			SandQy[J * N + I] = Q * UY * InvS;
			SandDirX[J * N + I] = UX * InvS;
			SandDirY[J * N + I] = UY * InvS;
		}
	}

	// Lee-side shelter: if the bed rises steeply upwind within ~4 cells, the local flux is starved (Werner-type shadow zone).
	const float Travel = 4.f * SandCellCm;
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float WX = SandOrigin.X + I * SandCellCm, WY = SandOrigin.Y + J * SandCellCm;
			const float UX = SandDirX[Idx], UY = SandDirY[Idx];
			const float H0 = SandH[Idx];
			const float HUp = SampleSandH(WX - UX * Travel, WY - UY * Travel);
			const float Rise = H0 - HUp;
			const float Shelter = Rise > 5.f ? FMath::Clamp(1.f - (Rise - 5.f) / 14.f, 0.12f, 1.f) : 1.f;
			SandLee[Idx] = 1.f + (Shelter - 1.f) * FMath::Min(1.f, Dt * 6.f);
			SandQx[Idx] *= SandLee[Idx];
			SandQy[Idx] *= SandLee[Idx];
		}
	}
}

void AFuelSandboxActor::StepSand(float Dt)
{
	const int32 N = SandN;
	const float Inv2C = 1.f / (2.f * SandCellCm);
	const float Burn = 0.0035f; // turbulent diffusion smoothing

	// 1) Flux divergence + tornado source/sink + gentle lateral diffusion.
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float Road = SandRoad[Idx];
			const int32 IL = FMath::Max(I - 1, 0), IR = FMath::Min(I + 1, N - 1);
			const int32 JD = FMath::Max(J - 1, 0), JU = FMath::Min(J + 1, N - 1);
			const float Div = (SandQx[J * N + IR] - SandQx[J * N + IL] + SandQy[JU * N + I] - SandQy[JD * N + I]) * Inv2C;
			float D = -Div * Dt * (1.f - 0.94f * Road);
			// Mobile sand decays onto the road surface but is not allowed to pile up on driving lanes.
			if (Road > 0.5f) D = FMath::Min(D, 0.f);

			const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f);
			const float Eco = SandH[Idx];
			D += Burn * Dt * (SandH[J * N + IL] + SandH[J * N + IR] + SandH[JD * N + I] + SandH[JU * N + I] - 4.f * Eco) / (SandCellCm * SandCellCm) * 60.f;

			const float WX = SandOrigin.X + I * SandCellCm, WY = SandOrigin.Y + J * SandCellCm;
			const float R = FMath::Sqrt(FMath::Square(WX - TornadoXY.X) + FMath::Square(WY - TornadoXY.Y));
			if (R < 5200.f && Edge > 0.01f)
			{
				// Scour inside the core, deposition ring at the eyewall where the radial inflow stalls.
				const float Scour = FMath::Exp(-FMath::Square(R / 850.f));
				const float Ring = FMath::Exp(-FMath::Square((R - 2850.f) / 620.f));
				D += Edge * (1.f - 0.95f * Road) * (-4.0f * Scour + 0.9f * Ring) * Dt;
			}
			if (Road > 0.5f && Eco > 0.5f) D -= (Eco - 0.5f) * FMath::Min(1.f, Dt * 6.f);
			SandTmp[Idx] = SandH[Idx] + D;
		}
	}
	SandH = SandTmp;

	// 2) Angle-of-repose avalanching (Werner 1995 style): two Jacobi relaxation passes, tan(33 deg) * cell ~ 18.3 cm.
	const float Thr = 18.3f;
	const float Rate = 0.22f;
	for (int32 Pass = 0; Pass < 1; ++Pass)
	{
		SandTmp = SandH;
		for (int32 J = 1; J < N - 1; ++J)
		{
			for (int32 I = 1; I < N - 1; ++I)
			{
				const int32 Idx = J * N + I;
				const float Hc = SandH[Idx];
				float Delta = 0.f;
				const int32 Nb[4] = { Idx - 1, Idx + 1, Idx - N, Idx + N };
				for (int32 K = 0; K < 4; ++K)
				{
					const float Diff = Hc - SandH[Nb[K]];
					if (Diff > Thr) Delta -= Rate * (Diff - Thr);
				}
				SandTmp[Idx] = Hc + Delta;
			}
		}
		SandH = SandTmp;
	}

	// 3) Clamp + boundary fade.
	SandDepMean = 0.f; SandDepMax = -1e9f; SandScourMin = 1e9f;
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f);
			float H = FMath::Clamp(SandH[Idx], -34.f, 32.f) * Edge;
			SandH[Idx] = H;
			SandDepMean += H; SandDepMax = FMath::Max(SandDepMax, H); SandScourMin = FMath::Min(SandScourMin, H);
		}
	}
	SandDepMean /= (N * N);
}

void AFuelSandboxActor::TornadoAxisAt(float T, float& OutX, float& OutY) const
{
	const float Tc = FMath::Clamp(T, 0.f, 1.6f);
	const float Pw = FMath::Pow(Tc, 1.75f);
	OutX = (760.f * FMath::Sin(TornadoPhase * 0.47f) + 260.f * FMath::Sin(TornadoPhase * 1.13f + 1.7f)) * Pw + 310.f * Tc * FMath::Sin(TornadoPhase * 1.27f + Tc * 5.6f);
	OutY = (520.f * FMath::Cos(TornadoPhase * 0.39f + 0.6f) + 220.f * FMath::Sin(TornadoPhase * 1.51f + 0.4f)) * Pw + 270.f * Tc * FMath::Cos(TornadoPhase * 0.93f + Tc * 6.4f);
}

void AFuelSandboxActor::UpdateTwisterAxis(float Dt)
{
	TornadoPhase += Dt;
	// Filament helix nodes: gentle lean + breathing wander; the analytical flow below reads Rz from the same profile.
	for (int32 F = 0; F < Filaments; ++F)
	{
		const float T = static_cast<float>(F) / (Filaments - 1);
		const float Z = T * TornadoHeightCm;
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
		float Lean, Sway; TornadoAxisAt(T, Lean, Sway);
		const float Ang = T * 5.5f + TornadoPhase * 1.6f;
		FilamentNodes[F] = FVector(TornadoXY.X + Lean + FMath::Cos(Ang) * Rw * 0.18f, TornadoXY.Y + Sway + FMath::Sin(Ang) * Rw * 0.18f, TornadoBaseZ + Z);
		FilamentRZ[F] = Rw;
	}
}

FVector AFuelSandboxActor::TwisterFlowAt(const FVector& P, float* OutR, float* OutRw) const
{
	const float ZRel = P.Z - TornadoBaseZ;
	const float T = FMath::Clamp(ZRel / TornadoHeightCm, 0.f, 1.6f);
	const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
	// Lean/sway at this altitude matches the visible particle axis so the flow tilts with the funnel.
	float Lean, Sway; TornadoAxisAt(T, Lean, Sway);
	const float DX = P.X - (TornadoXY.X + Lean), DY = P.Y - (TornadoXY.Y + Sway);
	const float R = FMath::Sqrt(DX * DX + DY * DY) + 1.e-3f;
	if (OutR) *OutR = R;
	if (OutRw) *OutRw = Rw;

	const float Gamma = TornadoGamma, Rc = TornadoCoreCm;
	const float Vt = FuelThirdParty::FFuelAero::LambOseenVt(R, Rc, Gamma * 2.f * PI); // Lamb-Oseen vortex (ThirdParty/StableFluids.h)
	const float Rx = -DY / R, Ry = DX / R;
	// Radial: suction toward the funnel wall from outside, weak downdraft inside the core, weak outward splash at the very bottom.
	float Vr;
	if (R > Rw) Vr = -FMath::Min(2400.f, 1.35f * (R - Rw));
	else if (ZRel < 550.f) Vr = 260.f * (1.f - R / FMath::Max(Rw, 1.f));
	else Vr = -0.55f * (Rw - R) * (R / FMath::Max(Rc, 1.f));
	Vr = FMath::Clamp(Vr, -2600.f, 700.f);

	// Updraft belt just inside the wall, downdraft in the very core, capped beyond the top.
	const float Belt = Rw * 0.72f;
	const float BeltW = FMath::Max(Rw * 0.55f, 380.f);
	const float Up = 2500.f * FMath::Exp(-FMath::Square((R - Belt) / BeltW)) * (1.f - T * 0.45f) * FMath::SmoothStep(-200.f, 450.f, ZRel);
	const float BR = FMath::Max(-1500.f, FuelThirdParty::FFuelAero::BurgersRottW(ZRel)); // Burgers-Rott core downdraft
	const float Down = (-520.f * FMath::Exp(-FMath::Square(R / (Rc * 0.55f))) + BR) * FMath::SmoothStep(300.f, 2600.f, ZRel);
	const float W = (Up + Down) * (T > 1.f ? FMath::Max(0.f, 1.f - (T - 1.f) * 3.f) : 1.f);

	// Ambient wind outside the funnel + inward spiral component so debris converges onto the wall.
	const float Outer = Smooth01((R - Rw * 0.85f) / (Rw * 1.6f));
	const float WindX = 950.f * Outer, WindY = 260.f * Outer;
	const float VX = Rx * Vt + (DX / R) * Vr + WindX + 130.f * FMath::Sin(P.Z * 0.004f + P.Y * 0.003f + TornadoPhase * 2.2f) * FMath::Min(1.f, R / 2500.f);
	const float VY = Ry * Vt + (DY / R) * Vr + WindY + 130.f * FMath::Cos(P.Z * 0.0035f + P.X * 0.003f + TornadoPhase * 1.9f) * FMath::Min(1.f, R / 2500.f);
	return FVector(VX, VY, W);
}

void AFuelSandboxActor::StepTwister(float Dt)
{
	const FVector CamLoc = LastCamLoc;
	const float Rc = TornadoCoreCm;
	const float K2PI = 2.f * PI;
	const float H = TornadoHeightCm;

	// 1) Filament-surface advection (TwisterForge analogue). Omega = Gamma / (Rw^2 + Rc^2) is the Rankine angular
	//    velocity at wall radius Rw(z); height-stratified Omega shears the helical arms into spirals by themselves.
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		const float Tp = FMath::Clamp(P.Tp, 0.f, 1.f);
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tp, 0.58f) + 0.8f * FMath::Pow(Tp, 6.f));
		const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f);
		if (P.Kind == 2)
		{
			// Ground debris skirt: fast orbit near the surface; particles recycle inside the low 8.5% band.
			P.Phase += 8.6f * Dt * (0.75f + 0.5f * P.Seed);
			P.Tp += (430.f + 300.f * P.Seed) * Dt / H;
			if (P.Tp >= 0.085f)
			{
				P.Tp = 0.004f + 0.01f * FMath::Frac(P.Seed * 5.1f + TornadoPhase * 0.13f);
				P.Seed = FMath::Frac(P.Seed * 1.61f + 0.37f + I * 0.0037f);
			}
		}
		else if (P.Kind == 1)
		{
			// Outer envelope: slower updraft, swirls at 0.82x wall rate so the sleeve lags the dense core.
			P.Phase += Omega * 0.82f * Dt;
			// Strong updraft (~24 m/s) so particles visibly stream UP while orbiting.
			const float Rise = 2450.f + 520.f * FMath::Sin(P.Seed * 11.f + TornadoPhase * 1.1f + P.Strand * 2.0f);
			P.Tp += Rise * Dt / H;
			if (P.Tp >= 1.f)
			{
				P.Tp -= 1.f;
				P.Seed = FMath::Frac(P.Seed * 1.43f + 0.61803f + I * 0.0053f);
			}
		}
		else
		{
			P.Phase += Omega * Dt;
			// Core updraft ~38 m/s: strands climb fast along helices instead of loitering at one height.
			const float Rise = 3800.f + 800.f * FMath::Sin(P.Seed * 9.f + TornadoPhase * 1.2f + P.Strand * 1.1f);
			P.Tp += Rise * Dt / H;
			if (P.Tp >= 1.f)
			{
				P.Tp -= 1.f;
				P.Seed = FMath::Frac(P.Seed * 1.37f + 0.61803f + I * 0.0071f);
				P.Strand = (P.Strand + 1 + (I % 4)) % 5;
			}
		}
	}

	// 2) Billboard transforms (core wall -> TwisterXf, envelope/skirt -> VeilXf).
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		const bool bVeil = I >= CoreCount;
		const float Tp = P.Tp;
		const float Tc = FMath::Clamp(Tp, 0.f, 1.f);
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tc, 0.58f) + 0.8f * FMath::Pow(Tc, 6.f));
		const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f);
		// Funnel axis bend shared with the fluid forcing (TornadoAxisAt) so everything tilts together.
		float Lean, Sway; TornadoAxisAt(Tc, Lean, Sway);

		float Rad, Ang, ZOff, Size, Stretch, VertScale = 0.95f;
		if (P.Kind == 0)
		{
			// 5-arm helical wall: 1.35 turns base->top, narrow radial band, particles hug the radius profile.
			const float Wob = 1.0f + 0.075f * FMath::Sin(P.Phase * 1.4f + P.Strand * 2.1f) + 0.10f * (P.Seed - 0.5f);
			Rad = Rw * FMath::Max(0.3f, Wob);
			Ang = P.Phase + P.Strand * (K2PI / 5.f) + Tc * 14.5f + 0.12f * (P.Seed - 0.5f);
			ZOff = Tc * H + 120.f * FMath::Sin(P.Phase * 1.2f + P.Strand * 1.7f + P.Seed * 6.28f) * (0.4f + Tc);
			const float EndFade = Smooth01(Tp / 0.025f) * Smooth01((1.f - Tp) / 0.05f);
			const float Pulse = 0.86f + 0.24f * FMath::Sin(P.Phase * 2.1f + P.Seed * 9.f);
			Size = FMath::Max(2.f, FMath::Lerp(130.f, 430.f, Tc) * (0.60f + 0.80f * P.Seed) * EndFade * Pulse);
			Stretch = 1.15f + 0.55f * FMath::Min(1.f, Omega * Rad / 2400.f);
		}
		else if (P.Kind == 1)
		{
			// Outer dust sleeve: 1.12..1.75x wall radius, loose 3-arm phase, large soft puffs.
			const float Wob = (1.12f + 0.62f * P.Seed) * (1.f + 0.12f * FMath::Sin(P.Phase * 0.9f + Tc * 7.f));
			Rad = Rw * Wob;
			Ang = P.Phase + P.Strand * (K2PI / 3.f) + Tc * 9.2f + 0.55f * (P.Seed - 0.5f);
			ZOff = Tc * H * 1.04f + 260.f * FMath::Sin(P.Phase * 0.9f + P.Strand * 1.3f + P.Seed * 6.28f) * (0.35f + Tc);
			const float EndFade = Smooth01(Tp / 0.055f) * Smooth01((1.f - Tp) / 0.09f);
			const float Pulse = 0.84f + 0.30f * FMath::Sin(P.Phase * 1.3f + P.Seed * 7.f);
			Size = FMath::Max(2.f, FMath::Lerp(240.f, 640.f, Tc) * (0.65f + 0.70f * P.Seed) * EndFade * Pulse);
			Stretch = 1.05f + 0.35f * FMath::Min(1.f, Omega * Rad / 2600.f);
		}
		else
		{
			// Ground skirt: wide low swirling collar (1.15..2.1x local radius), flattened puffs hugging the terrain.
			const float Sk = FMath::Clamp(Tp / 0.085f, 0.f, 1.f);
			Rad = Rw * (1.15f + 0.95f * P.Seed + 0.18f * FMath::Sin(P.Phase * 1.6f + P.Seed * 9.f));
			Ang = P.Phase + 0.45f * (P.Seed - 0.5f);
			ZOff = 40.f + Sk * (140.f + 180.f * P.Seed) + 70.f * FMath::Sin(P.Phase * 1.8f + P.Seed * 11.f);
			const float EndFade = Smooth01(Sk / 0.12f) * Smooth01((1.f - Sk) / 0.30f);
			Size = FMath::Max(2.f, P.Size * (0.75f + 0.35f * Sk) * EndFade);
			Stretch = 1.35f + 0.35f * (1.f - Sk);
			VertScale = 0.55f;
		}
		const FVector Pos(TornadoXY.X + Lean + FMath::Cos(Ang) * Rad, TornadoXY.Y + Sway + FMath::Sin(Ang) * Rad, TornadoBaseZ + ZOff);
		const FVector Facing = (CamLoc - Pos).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Facing).GetSafeNormal();
		const FVector Up = FVector::CrossProduct(Facing, Right);
		const FMatrix M(FPlane(Right, 0.f), FPlane(Up, 0.f), FPlane(Facing, 0.f), FPlane(Pos, 1.f));
		FTransform Xf(M);
		Xf.SetScale3D(FVector(Size / 100.f * Stretch, Size / 100.f * VertScale, 1.f));
		P.Size = Size;
		if (bVeil) VeilXf[I - CoreCount] = Xf; else TwisterXf[I] = Xf;
	}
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

void AFuelSandboxActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bInited) return;
	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	SimTime += Dt;
	const double T0 = FPlatformTime::Seconds();

	// Camera (for billboards); production mode uses the camera passed by UFuelSandstormComponent.
	if (bProduction)
	{
		if (!bProdHasCam) { ProdCamPrev = ProdCamLoc; }
		UpdateProdFollow(Dt);
		UpdateProdFluidBox();
	}
	else if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		LastCamLoc = PCM->GetCameraLocation();
		const FRotationMatrix RM(PCM->GetCameraRotation());
		const FVector Fwd = RM.GetUnitAxis(EAxis::X);
		LastCamRight = FVector::CrossProduct(FVector::UpVector, FVector(Fwd.X, Fwd.Y, 0.f)).GetSafeNormal();
	}

	TwisterLastMs = static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0);
	UpdateTwisterAxis(Dt);

	// Sand bed at 5 Hz.
	SandAccum += Dt;
	if (SandAccum >= 0.24f)
	{
		const double TS = FPlatformTime::Seconds();
		StepWindAndFlux(SandAccum);
		const double TW = FPlatformTime::Seconds();
		StepSand(SandAccum);
		const double TE = FPlatformTime::Seconds();
		WindLastMs = static_cast<float>((TW - TS) * 1000.0);
		SandLastMs = static_cast<float>((TE - TW) * 1000.0);
		WindEmaMs = WindEmaMs * 0.85f + WindLastMs * 0.15f;
		SandEmaMs = SandEmaMs * 0.85f + SandLastMs * 0.15f;
		SandAccum = 0.f;
	}

	// Local 3D fluid at ~10 Hz.
	FluidAccum += Dt;
	if (FluidAccum >= 0.15f)
	{
		const double TF = FPlatformTime::Seconds();
		StepFluid(FluidAccum);
		FluidLastMs = static_cast<float>((FPlatformTime::Seconds() - TF) * 1000.0);
		FluidEmaMs = FluidEmaMs * 0.85f + FluidLastMs * 0.15f;
		FluidAccum = 0.f;
	}

	// Twister particles, funnel shell and ambient storm particles every frame.
	const double TT = FPlatformTime::Seconds();
	StepTwister(Dt);
	ApplyStormFade();
	UpdateFunnelMesh(Dt);
	const bool bOddTick = ((++TickParity) & 1) != 0;
	if (TwisterISM) TwisterISM->BatchUpdateInstancesTransforms(0, TwisterXf, true, true, true);
	if (VeilISM && bOddTick) VeilISM->BatchUpdateInstancesTransforms(0, VeilXf, true, true, true);
	if (StreakISM) StreakISM->BatchUpdateInstancesTransforms(0, StreakXfs, true, true, true);
	if (StoneISM) StoneISM->BatchUpdateInstancesTransforms(0, StoneXfs, true, true, true);
	WindFieldAccum += Dt;
	if (WindFieldAccum >= 0.10f)
	{
		StepWindField(WindFieldAccum);
		WindFieldAccum = 0.f;
	}
	StepAmbientStorm(Dt, false);
	TwisterLastMs = static_cast<float>((FPlatformTime::Seconds() - TT) * 1000.0);
	TwisterEmaMs = TwisterEmaMs * 0.85f + TwisterLastMs * 0.15f;

	// Mesh + volume upload at ~8 Hz.
	UploadAccum += Dt;
	if (UploadAccum >= 0.125f)
	{
		const double TU = FPlatformTime::Seconds();
		UploadSandMesh();
		UploadVolumeAtlas();
		UploadLastMs = static_cast<float>((FPlatformTime::Seconds() - TU) * 1000.0);
		UploadEmaMs = UploadEmaMs * 0.85f + UploadLastMs * 0.15f;
		UploadAccum = 0.f;
	}

	LogAccum += Dt;
	if (LogAccum >= 1.5f)
	{
		LogAccum = 0.f;
		LogDiag(TEXT("tick"));
	}
}

FString AFuelSandboxActor::GetMetricsLine() const
{
	return FString::Printf(TEXT("prod=%d alpha=%.2f streaks=%d stones=%d tornados=%d depMaxCm=%.1f depMeanCm=%.2f engMs=%.3f | %s"),
		bProduction ? 1 : 0, bProduction ? ProdFade : 1.f, StreakCount, StoneCount, bInited ? 1 : 0,
		SandDepMax, SandDepMean,
		WindEmaMs + SandEmaMs + FluidEmaMs + TwisterEmaMs + UploadEmaMs, *GetDiag());
}

FString AFuelSandboxActor::GetDiag() const
{
	float PTMin = 1.f, PTMax = 0.f, PSizeAvg = 0.f;
	for (const FParticle& P : TwisterParticles)
	{
		PTMin = FMath::Min(PTMin, P.Tp); PTMax = FMath::Max(PTMax, P.Tp);
		PSizeAvg += P.Size;
	}
	PSizeAvg /= FMath::Max(1, TwisterParticles.Num());
	return FString::Printf(TEXT("t=%.1f | ema ms: wind=%.2f sand=%.2f fluid=%.2f twister=%.2f upload=%.2f | total=%.2f | sand mean=%.1f max=%.1f scour=%.1f | dust mean=%.3f max=%.2f | tw Tp=[%.2f..%.2f] size=%.0f"),
		SimTime, WindEmaMs, SandEmaMs, FluidEmaMs, TwisterEmaMs, UploadEmaMs,
		WindEmaMs + SandEmaMs + FluidEmaMs + TwisterEmaMs + UploadEmaMs, SandDepMean, SandDepMax, SandScourMin, FluidMean, FluidMax,
		PTMin, PTMax, PSizeAvg);
}

void AFuelSandboxActor::LogDiag(const TCHAR* Tag) const
{
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] %s %s"), Tag, *GetDiag());
}


















