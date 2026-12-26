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
		FunnelCoreMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.30f, 0.19f, 0.095f, 1.f));
		FunnelCoreMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
		FunnelCoreMID->SetScalarParameterValue(TEXT("Gain"), 2.90f);
		FunnelCoreMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(0, FunnelCoreMID);
		// Outer sleeve: sun-bleached sand dust, pale and translucent.
		FunnelOuterMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelOuterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelOuterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.42f, 0.29f, 0.16f, 1.f));
		FunnelOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.62f);
		FunnelOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.45f);
		FunnelOuterMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(1, FunnelOuterMID);
		// Inner helical dust ropes: dark, dense umber strands.
		FunnelRopeInnerMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelRopeInnerMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelRopeInnerMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.32f, 0.20f, 0.10f, 1.f));
		FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
		FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Gain"), 2.60f);
		FunnelRopeInnerMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(2, FunnelRopeInnerMID);
		// Outer helical bands: pale sunlit sand ribbons.
		FunnelRopeOuterMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelRopeOuterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelRopeOuterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.50f, 0.35f, 0.20f, 1.f));
		FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.72f);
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
	// P28 ("龙卷风贴图是白色的"): M_SandFunnelShell is UNLIT — four stacked shells at the old pale base colours
	// tone-mapped to a near-white column. Re-tint every shell with the ground albedo under the vortex (luminance
	// normalised, then scaled to a low dust value) so the funnel reads as sun-lit earth: dark umber core, sandy sleeve.
	{
		static float TintAccum = 0.f;
		TintAccum += Dt;
		if (TintAccum >= 0.25f)
		{
			TintAccum = 0.f;
			const FLinearColor G = FFuelTerrain::ColorAt(TornadoXY.X, TornadoXY.Y);
			const float Lum = FMath::Max(0.08f, 0.30f * G.R + 0.59f * G.G + 0.11f * G.B);
			const FLinearColor Hue(G.R / Lum, G.G / Lum, G.B / Lum, 1.f);
			auto Tint = [&Hue](float L, float Desat) -> FLinearColor
			{
				const FLinearColor C = FMath::Lerp(Hue, FLinearColor(1.f, 1.f, 1.f, 1.f), Desat) * L;
				return FLinearColor(FMath::Min(C.R, 0.62f), FMath::Min(C.G, 0.62f), FMath::Min(C.B, 0.62f), 1.f);
			};
			if (FunnelCoreMID) FunnelCoreMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.25f, 0.30f));
			if (FunnelOuterMID) FunnelOuterMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.39f, 0.38f));
			if (FunnelRopeInnerMID) FunnelRopeInnerMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.29f, 0.30f));
			if (FunnelRopeOuterMID) FunnelRopeOuterMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.46f, 0.42f));
		}
	}
	const float H = TornadoHeightCm;
	const float TS = SimTime * TornadoSpinScale; // P14: spin rate halved (shell ripple + scroll)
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
	const float KS = SimTime * TornadoSpinScale; // P14: rope spin rate halved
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
