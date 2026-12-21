#include "FuelSandstorm.h"
#include "FuelWorld.h"
#include "FuelTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "ProceduralMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Actor.h"
#include "Scalability.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const FVector ParkPos(0.f, 0.f, -50000.f);

	FORCEINLINE FTransform ParkXf()
	{
		return FTransform(ParkPos);
	}

	FORCEINLINE float Hash01(float N)
	{
		const float X = FMath::Sin(N * 12.9898f) * 43758.5453f;
		return X - FMath::FloorToFloat(X);
	}

	FORCEINLINE FVector2D Rotate2D(const FVector2D& V, float CosA, float SinA)
	{
		return FVector2D(V.X * CosA - V.Y * SinA, V.X * SinA + V.Y * CosA);
	}
}

UFuelSandstormComponent::UFuelSandstormComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

int32 UFuelSandstormComponent::GetActiveTornadoCount() const
{
	int32 N = 0;
	for (const FTornado& T : Tornadoes) if (T.bActive) ++N;
	return N;
}

float UFuelSandstormComponent::GroundCm(float X, float Y) const
{
	return FFuelTerrain::HeightCm(X, Y);
}

bool UFuelSandstormComponent::IsInsideDrivable(float X, float Y) const
{
	if (FFuelTerrain::IsSinaiX(X))
	{
		return X > 185000.f && X < 575000.f && FMath::Abs(Y) < 193000.f;
	}
	return FMath::Abs(X) < 128000.f && FMath::Abs(Y) < 128000.f;
}

FVector2D UFuelSandstormComponent::SnapToLand(const FVector2D& In, const FVector2D& CamXY) const
{
	FVector2D P = In;
	for (int32 Iter = 0; Iter < 8; ++Iter)
	{
		P.X = FMath::Clamp(P.X, CamXY.X - 40000.f, CamXY.X + 40000.f);
		P.Y = FMath::Clamp(P.Y, CamXY.Y - 40000.f, CamXY.Y + 40000.f);
		const bool bIn = IsInsideDrivable(P.X, P.Y);
		const float H = GroundCm(P.X, P.Y);
		if (bIn && H > 160.f) break;
		P = FMath::Lerp(P, CamXY, 0.28f);
	}
	// Final guard: keep it strictly inside the map bounds even if everything around is sea.
	if (FFuelTerrain::IsSinaiX(P.X))
	{
		P.X = FMath::Clamp(P.X, 186000.f, 574000.f);
		P.Y = FMath::Clamp(P.Y, -192000.f, 192000.f);
	}
	else
	{
		P.X = FMath::Clamp(P.X, -127000.f, 127000.f);
		P.Y = FMath::Clamp(P.Y, -127000.f, 127000.f);
	}
	return P;
}

// ================================================================================================
// Construction
// ================================================================================================

UInstancedStaticMeshComponent* UFuelSandstormComponent::MakeISM(const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count, bool bCastShadow)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Mesh) return nullptr;
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner, Name);
	Owner->AddInstanceComponent(ISM);
	ISM->SetupAttachment(Owner->GetRootComponent());
	ISM->RegisterComponent();
	ISM->SetStaticMesh(Mesh);
	if (Mat) ISM->SetMaterial(0, Mat);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(bCastShadow);
	ISM->SetReceivesDecals(false);
	ISM->bAffectDistanceFieldLighting = false;
	TArray<FTransform> Init;
	Init.Init(ParkXf(), Count);
	ISM->AddInstances(Init, false, true, false);
	ISM->SetVisibility(false);
	return ISM;
}

UMaterialInstanceDynamic* UFuelSandstormComponent::MakeSoftMID(UMaterialInterface* Master, const TCHAR* TexName, const FLinearColor& Color, float Opacity)
{
	if (!Master) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, this);
	if (TexName && *TexName)
	{
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), TexName, TexName), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			MID->SetTextureParameterValue(TEXT("Tex"), Tex);
		}
	}
	MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
	MID->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	return MID;
}

void UFuelSandstormComponent::BuildFunnelMesh(int32 Ti)
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	UProceduralMeshComponent* PM = NewObject<UProceduralMeshComponent>(Owner, *FString::Printf(TEXT("SandFunnel_%d"), Ti));
	Owner->AddInstanceComponent(PM);
	PM->SetupAttachment(Owner->GetRootComponent());
	PM->RegisterComponent();
	PM->SetMobility(EComponentMobility::Movable);
	PM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PM->SetGenerateOverlapEvents(false);
	PM->SetCastShadow(false);
	PM->SetReceivesDecals(false);
	PM->bAffectDistanceFieldLighting = false;
	PM->bUseAsyncCooking = false;
	if (FunnelMIDs.IsValidIndex(Ti * 2)) PM->SetMaterial(0, FunnelMIDs[Ti * 2]);
	if (FunnelMIDs.IsValidIndex(Ti * 2 + 1)) PM->SetMaterial(1, FunnelMIDs[Ti * 2 + 1]);

	auto BuildLayer = [&PM, Ti](int32 Section, float RScale, float HScale, float AlphaBase, float SeedOff, int32 Rings, int32 Segs)
	{
		TArray<FVector> V;
		TArray<FVector> Nr;
		TArray<FVector2D> Uv;
		TArray<FLinearColor> Col;
		TArray<int32> Tris;
		V.Reserve((Rings + 1) * (Segs + 1));
		Nr.Reserve((Rings + 1) * (Segs + 1));
		Uv.Reserve((Rings + 1) * (Segs + 1));
		Col.Reserve((Rings + 1) * (Segs + 1));
		Tris.Reserve(Rings * Segs * 6);
		const float H = 15000.f;
		for (int32 r = 0; r <= Rings; ++r)
		{
			const float T = (float)r / (float)Rings;
			// Classic wedge profile: wide anvil at the cloud base, waist mid-column, flared debris skirt on the ground.
			float Rad = 1000.f * (0.17f + 0.83f * FMath::Pow(1.f - T, 1.42f)) * (1.f + 0.055f * FMath::Sin(T * 19.f + SeedOff));
			if (T < 0.07f) Rad += 1000.f * 0.44f * FMath::Square(1.f - T / 0.07f);
			if (T > 0.80f) Rad += 1000.f * 2.15f * FMath::Pow((T - 0.80f) / 0.20f, 2.1f);
			Rad *= RScale;
			const float Cx = (1000.f * 0.15f * FMath::Sin(T * 4.0f + SeedOff * 1.7f) + 220.f * T * T * FMath::Sin(T * 2.4f + SeedOff)) * RScale;
			const float Cy = 1000.f * 0.12f * FMath::Sin(T * 3.2f + SeedOff * 2.3f) * RScale;
			const float Twist = T * 3.4f + SeedOff;
			const float Z = (T - 0.015f) * H * HScale;
			for (int32 s = 0; s <= Segs; ++s)
			{
				const float A = (2.f * PI * (float)s) / (float)Segs + Twist;
				const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
				// Ragged dust-sheet silhouette: radial noise lobes that slide up the column.
				const float Rag = 1.f + 0.10f * FMath::Sin(A * 3.f + T * 11.f + SeedOff * 2.7f)
					+ 0.06f * FMath::Sin(A * 5.f - T * 17.f + SeedOff * 1.3f);
				V.Add(FVector(Cx + Ca * Rad * Rag, Cy + Sa * Rad * Rag, Z));
				Nr.Add(FVector(Ca, Sa, 0.18f).GetSafeNormal());
				Uv.Add(FVector2D(((float)s / (float)Segs) * 3.0f, T * 2.6f));
				// Spiral strand gaps: dense core strands with translucent gaps so the funnel reads as rotating dust.
				const float Strand = 0.22f + 0.78f * FMath::Pow(0.5f + 0.5f * FMath::Sin(A * 2.0f + T * 15.0f + SeedOff * 3.1f), 1.55f);
				const float Fade = FMath::SmoothStep(0.0f, 0.05f, T) * (1.f - 0.30f * T);
				const float Alpha = FMath::Clamp(Fade * (0.30f + 0.70f * Strand) * AlphaBase, 0.f, 1.f);
				const float Shade = 0.80f + 0.20f * FMath::SmoothStep(0.f, 0.30f, T);
				Col.Add(FLinearColor(Shade, Shade, Shade, Alpha));
			}
		}
		for (int32 r = 0; r < Rings; ++r)
		{
			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 A = r * (Segs + 1) + s;
				const int32 B = A + 1;
				const int32 C = A + (Segs + 1);
				const int32 D = C + 1;
				Tris.Add(A); Tris.Add(C); Tris.Add(B);
				Tris.Add(B); Tris.Add(C); Tris.Add(D);
			}
		}
		PM->CreateMeshSection_LinearColor(Section, V, Tris, Nr, Uv, Col, TArray<FProcMeshTangent>(), false, false);
	};

	BuildLayer(0, 1.30f, 1.05f, 0.78f, Ti * 1.9f, 28, 40);
	BuildLayer(1, 0.82f, 0.93f, 1.00f, Ti * 1.9f + 2.1f, 28, 40);
	PM->SetVisibility(false);
	PM->SetWorldLocation(ParkPos);
	FunnelMeshes.Add(PM);
}

void UFuelSandstormComponent::BuildDepositMesh()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	DepositMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("SandDepositMesh"));
	Owner->AddInstanceComponent(DepositMesh);
	DepositMesh->SetupAttachment(Owner->GetRootComponent());
	DepositMesh->RegisterComponent();
	DepositMesh->SetMobility(EComponentMobility::Movable);
	DepositMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DepositMesh->SetGenerateOverlapEvents(false);
	DepositMesh->SetCastShadow(false);
	DepositMesh->SetReceivesDecals(false);
	DepositMesh->bAffectDistanceFieldLighting = false;
	DepositMesh->bUseAsyncCooking = false;

	// Wind-blown drift sheet: same photo dune-sand texture + tint as the 46 m flanking dune strip around the SS2/SS8
	// road (AddStrips) so fresh deposits melt into the visible ground and read only through relief, grain and a subtle lift.
	UMaterialInterface* DepositMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	if (DepositMaster)
	{
		DepositMID = UMaterialInstanceDynamic::Create(DepositMaster, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand.T_PH_DuneSand"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			DepositMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand_N.T_PH_DuneSand_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			DepositMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
		DepositMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.86f, 0.73f, 0.56f));
		DepositMID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
		DepositMesh->SetMaterial(0, DepositMID);
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm deposit material: M_SinaiGround(T_PH_DuneSand) %s"), *DepositMID->GetName());
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Sandstorm deposit master M_SinaiGround MISSING"));
	}

	const int32 Total = DepositN * DepositN;
	DepositVerts.SetNumZeroed(Total);
	DepositNormals.Init(FVector::UpVector, Total);
	DepositUVs.SetNumZeroed(Total);
	DepositColors.Init(FLinearColor(1.f, 1.f, 1.f, 1.f), Total);
	DepositTris.Reserve(DepositCells * DepositCells * 6);
	for (int32 J = 0; J < DepositCells; ++J)
	{
		for (int32 I = 0; I < DepositCells; ++I)
		{
			const int32 A = J * DepositN + I;
			const int32 B = A + 1;
			const int32 C = A + DepositN;
			const int32 D = C + 1;
			DepositTris.Add(A); DepositTris.Add(C); DepositTris.Add(B);
			DepositTris.Add(B); DepositTris.Add(C); DepositTris.Add(D);
		}
	}
	// Suppress deposit overlay on the racing line (thin film only), protected in StepDeposit via RoadMask.
	for (int32 Idx = 0; Idx < Total; ++Idx) DepositVerts[Idx] = ParkPos;
	DepositMesh->CreateMeshSection_LinearColor(0, DepositVerts, DepositTris, DepositNormals, DepositUVs, DepositColors, TArray<FProcMeshTangent>(), false, false);
	DepositMesh->SetVisibility(false);

	Dep.Init(0.f, Total);
	DepTmp.Init(0.f, Total);
	BaseH.Init(0.f, Total);
	Shelter.Init(0.f, Total);
	RoadMask.Init(0.f, Total);
	bDepositReady = false;
	bDepositVisible = false;
}

void UFuelSandstormComponent::Build(AFuelWorld* InOwnerActor)
{
	if (bBuilt) return;
	OwnerWorld = InOwnerActor;
	AActor* Owner = GetOwner();
	if (!Owner) return;

	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftSprite.M_SoftSprite"));
	UMaterialInterface* FunnelMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandFunnel.M_SandFunnel"));
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));

	StreakMID = MakeSoftMID(SoftMaster, TEXT("T_SoftStreak"), FLinearColor(0.54f, 0.32f, 0.14f), 0.60f);
	VeilMID = MakeSoftMID(SoftMaster, TEXT("T_SoftVeil"), FLinearColor(0.50f, 0.29f, 0.13f), 0.36f);
	PuffMID = MakeSoftMID(SoftMaster, TEXT("T_SoftPuff"), FLinearColor(0.32f, 0.17f, 0.075f), 0.40f);

	if (GroundMaster)
	{
		StoneMID = UMaterialInstanceDynamic::Create(GroundMaster, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble.T_PH_Rubble"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			StoneMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble_N.T_PH_Rubble_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			StoneMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
		StoneMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.74f, 0.60f, 0.44f));
		StoneMID->SetScalarParameterValue(TEXT("UVScale"), 2.5f);
	}

	StreakISM = MakeISM(TEXT("StormStreakISM"), Plane, StreakMID, StreakMax, false);
	VeilISM = MakeISM(TEXT("StormVeilISM"), Plane, VeilMID, VeilMax, false);
	StoneISM = MakeISM(TEXT("StormStoneISM"), Sphere, StoneMID, StoneMax, true);
	PuffISM = MakeISM(TEXT("StormPuffISM"), Plane, PuffMID, PuffMax, false);

	// Tornado funnel layers (outer dust veil + dense inner core), one ProceduralMesh per tornado.
	for (int32 Ti = 0; Ti < TornadoMax; ++Ti)
	{
		for (int32 Layer = 0; Layer < 2; ++Layer)
		{
			UMaterialInstanceDynamic* MID = FunnelMaster ? UMaterialInstanceDynamic::Create(FunnelMaster, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(TEXT("BaseColor"), Layer == 0 ? FLinearColor(0.27f, 0.165f, 0.085f) : FLinearColor(0.15f, 0.088f, 0.046f));
				MID->SetScalarParameterValue(TEXT("Opacity"), 2.0f);
				MID->SetScalarParameterValue(TEXT("FlowU"), Layer == 0 ? 0.045f : -0.035f);
				MID->SetScalarParameterValue(TEXT("FlowV"), Layer == 0 ? 0.78f : 1.05f);
			}
			FunnelMIDs.Add(MID);
		}
	}
	for (int32 Ti = 0; Ti < TornadoMax; ++Ti) BuildFunnelMesh(Ti);
	BuildDepositMesh();

	Streaks.SetNum(StreakMax);
	Veils.SetNum(VeilMax);
	Stones.SetNum(StoneMax);
	Tornadoes.SetNum(TornadoMax);
	PuffSeed.SetNum(PuffMax);
	for (int32 I = 0; I < PuffMax; ++I) PuffSeed[I] = Hash01((float)I * 3.731f + 0.37f);
	StreakXf.Init(ParkXf(), StreakMax);
	VeilXf.Init(ParkXf(), VeilMax);
	StoneXf.Init(ParkXf(), StoneMax);
	PuffXf.Init(ParkXf(), PuffMax);
	CoarseWind.Init(FVector::ZeroVector, 17 * 17);

	DensityScale = 1.f;
	float CmdFx = -1.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("StormFx="), CmdFx)) DensityScale = FMath::Clamp(CmdFx, 0.05f, 1.f);

	Rng.Initialize(77123);
	bBuilt = true;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm engine built: streaks=%d veils=%d stones=%d tornadoes=%d puffs=%d driftGrid=%dx%d (%.0f cm cell)"),
		StreakMax, VeilMax, StoneMax, TornadoMax, PuffMax, DepositN, DepositN, DepositCellCm);
}

// ================================================================================================
// Wind field & vortex velocity
// ================================================================================================

FVector UFuelSandstormComponent::BaseWindAt(const FVector& P, float T) const
{
	const float Speed = BaseWindCm.Size();
	if (Speed < 1.f) return FVector::ZeroVector;
	const FVector Dir = BaseWindCm / Speed;
	const FVector Perp(-Dir.Y, Dir.X, 0.f);
	const float X = P.X * 0.000018f;   // ~55 m wavelengths
	const float Y = P.Y * 0.000018f;
	const float Gust = 0.84f + 0.20f * FMath::Sin(T * 0.47f + X * 1.3f + Y * 0.9f)
		+ 0.14f * FMath::Sin(T * 0.83f - X * 0.7f + Y * 1.6f + 1.7f)
		+ 0.09f * FMath::Sin(T * 1.71f + Y * 2.3f - X * 0.4f);
	const float Lateral = 0.20f * FMath::Sin(T * 0.61f + X * 2.1f - Y * 1.2f)
		+ 0.11f * FMath::Sin(T * 1.31f - X * 1.4f + Y * 2.8f + 0.6f);
	const float Up = 0.045f + 0.035f * FMath::Sin(T * 1.12f + X * 1.9f + Y * 1.4f);
	return Dir * (Speed * Gust) + Perp * (Speed * Lateral) + FVector(0.f, 0.f, Speed * Up);
}

FVector UFuelSandstormComponent::VortexVel(const FVector& P, const FTornado& Tor, float T) const
{
	if (!Tor.bActive) return FVector::ZeroVector;
	const float Dz = P.Z - Tor.Pos.Z;
	if (Dz < -250.f || Dz > Tor.Height * 1.12f) return FVector::ZeroVector;
	const float Ht = FMath::Clamp(Dz / Tor.Height, 0.f, 1.05f);
	const float SeedOff = Tor.Seed;
	const float Ox = (0.15f * FMath::Sin(Ht * 4.0f + SeedOff * 1.7f) + 0.22f * Ht * Ht * FMath::Sin(Ht * 2.4f + SeedOff)) * Tor.Radius;
	const float Oy = 0.12f * FMath::Sin(Ht * 3.2f + SeedOff * 2.3f) * Tor.Radius;
	const float YawRad = FMath::DegreesToRadians(Tor.SpinYaw);
	const FVector2D Off = Rotate2D(FVector2D(Ox, Oy), FMath::Cos(YawRad), FMath::Sin(YawRad));
	const float Dx = P.X - (Tor.Pos.X + Off.X);
	const float Dy = P.Y - (Tor.Pos.Y + Off.Y);
	const float D2 = Dx * Dx + Dy * Dy;
	float RProf = Tor.Radius * (0.17f + 0.83f * FMath::Pow(1.f - FMath::Min(Ht, 1.f), 1.42f));
	if (Ht > 0.80f) RProf += Tor.Radius * 2.15f * FMath::Pow((Ht - 0.80f) / 0.20f, 2.1f);
	RProf = FMath::Max(RProf, Tor.Radius * 0.16f);
	const float Reach = RProf * 2.7f;
	if (D2 > Reach * Reach) return FVector::ZeroVector;
	const float D = FMath::Sqrt(D2);
	const float Q = D / Reach;
	const float Prof = FMath::Square(1.f - Q);
	const float Solid = FMath::Clamp(D / FMath::Max(RProf * 0.30f, 1.f), 0.f, 1.f);
	const float TangSpeed = 2950.f * (0.62f + 0.72f * Ht) * Prof * (0.25f + 0.75f * Solid);
	const float InSpeed = 480.f * Prof * (1.f - 0.45f * Ht);
	const float UpSpeed = (900.f + 900.f * Ht) * Prof;
	const float InvD = D > 1.f ? 1.f / D : 0.f;
	const float Rx = Dx * InvD, Ry = Dy * InvD;
	// tangent = (-Ry, Rx): counter-clockwise swirl; sign follows tornado spin direction
	const float SwirlSign = Tor.SpinSpeed >= 0.f ? 1.f : -1.f;
	return FVector(
		(-Rx * InSpeed) + (-Ry * TangSpeed * SwirlSign),
		(-Ry * InSpeed) + (Rx * TangSpeed * SwirlSign),
		UpSpeed);
}

FVector UFuelSandstormComponent::SampleWind(const FVector& P, float T, bool bWithVortex) const
{
	FVector W = BaseWindAt(P, T);
	if (bWithVortex)
	{
		for (const FTornado& Tor : Tornadoes)
		{
			if (Tor.bActive) W += VortexVel(P, Tor, T);
		}
	}
	return W;
}

FVector UFuelSandstormComponent::GetVehicleWindAccelM(const FVector& PosCm) const
{
	if (StormAlpha < 0.02f) return FVector::ZeroVector;
	FVector Out = FVector::ZeroVector;
	const float Speed = BaseWindCm.Size();
	if (Speed > 1.f)
	{
		const FVector Dir = BaseWindCm / Speed;
		const FVector Perp(-Dir.Y, Dir.X, 0.f);
		const float Pulse = 0.82f + 0.18f * FMath::Sin(EngineTime * 0.9f + PosCm.X * 0.00002f);
		Out += Dir * (2.0f * StormAlpha * Pulse);
		Out += Perp * (0.8f * StormAlpha * FMath::Sin(EngineTime * 0.63f + PosCm.Y * 0.00003f));
	}
	for (const FTornado& Tor : Tornadoes)
	{
		if (!Tor.bActive) continue;
		const float Dz = PosCm.Z - Tor.Pos.Z;
		if (Dz < -300.f || Dz > Tor.Height * 0.7f) continue;
		const float Dx = PosCm.X - Tor.Pos.X;
		const float Dy = PosCm.Y - Tor.Pos.Y;
		const float D = FMath::Sqrt(Dx * Dx + Dy * Dy);
		const float Reach = FMath::Max(Tor.Radius * 2.9f, 2000.f);
		if (D > Reach) continue;
		const float Q = D / Reach;
		const float Prof = FMath::Square(1.f - Q);
		const float Rx = D > 1.f ? Dx / D : 1.f;
		const float Ry = D > 1.f ? Dy / D : 0.f;
		const float SwirlSign = Tor.SpinSpeed >= 0.f ? 1.f : -1.f;
		const float Suck = 7.5f * Prof * StormAlpha;
		const float Swirl = 6.5f * Prof * StormAlpha;
		Out.X += -Rx * Suck + (-Ry * Swirl * SwirlSign);
		Out.Y += -Ry * Suck + (Rx * Swirl * SwirlSign);
		Out.Z += 1.1f * Prof * StormAlpha;
	}
	if (Out.SizeSquared() > 121.f) Out = Out.GetSafeNormal() * 11.f;
	return Out;
}

// ================================================================================================
// Storm lifecycle & particle systems
// ================================================================================================

void UFuelSandstormComponent::BeginStorm(const FVector& CamPos, const FVector& Fwd)
{
	Rng.Initialize(77123);
	StormTime = 0.f;
	CamFwdNow = Fwd.GetSafeNormal();
	if (CamFwdNow.IsNearlyZero()) CamFwdNow = FVector::ForwardVector;
	LastCamPos = CamPos;
	for (int32 I = 0; I < TornadoMax; ++I) ResetTornado(I, CamPos, Fwd, I);
	for (int32 I = 0; I < Streaks.Num(); ++I) RespawnStreak(Streaks[I], true);
	for (int32 I = 0; I < Veils.Num(); ++I) RespawnVeil(Veils[I], true);
	for (int32 I = 0; I < Stones.Num(); ++I) RespawnStone(Stones[I], true);
	RecenterDeposit(CamPos, false);
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm begin: cam=(%.0f,%.0f,%.0f) tornadoes=%d driftGrid=%dx%d cell=%.0fcm"),
		CamPos.X, CamPos.Y, CamPos.Z, GetActiveTornadoCount(), DepositN, DepositN, DepositCellCm);
}

void UFuelSandstormComponent::RespawnStreak(FGrain& G, bool bInitial)
{
	FVector WDir(BaseWindCm.X, BaseWindCm.Y, 0.f);
	if (WDir.SizeSquared() < 1.f) WDir = FVector(CamFwdNow.X, CamFwdNow.Y, 0.f);
	WDir = WDir.GetSafeNormal();
	const FVector Perp(-WDir.Y, WDir.X, 0.f);
	float Along, Side;
	if (bInitial)
	{
		Along = Rng.FRandRange(-4200.f, 4200.f);
		Side = Rng.FRandRange(-4200.f, 4200.f);
	}
	else
	{
		Along = Rng.FRandRange(-4200.f, -1600.f);
		Side = Rng.FRandRange(-4200.f, 4200.f);
	}
	const FVector P2 = LastCamPos + WDir * Along + Perp * Side;
	const float Ground = GroundCm(P2.X, P2.Y);
	G.Pos = FVector(P2.X, P2.Y, Ground + 25.f + FMath::Pow(Rng.FRand(), 1.9f) * 1700.f);
	// Per-particle shape: 26% long thin streaks, 46% medium wisps, 28% broad soft puffs.
	const float Kind = Rng.FRand();
	if (Kind < 0.26f)
	{
		G.Len = Rng.FRandRange(260.f, 620.f);
		G.Wid = Rng.FRandRange(8.f, 24.f);
	}
	else if (Kind < 0.72f)
	{
		G.Len = Rng.FRandRange(90.f, 240.f);
		G.Wid = Rng.FRandRange(20.f, 64.f);
	}
	else
	{
		G.Len = Rng.FRandRange(130.f, 330.f);
		G.Wid = Rng.FRandRange(60.f, 150.f);
	}
	G.Seed = Rng.FRand();
	const FVector W = SampleWind(G.Pos, StormTime, true);
	const float WH = FMath::Sqrt(W.X * W.X + W.Y * W.Y);
	G.Vel = WH > 1.f ? FVector(W.X, W.Y, W.Z * 0.5f) : FVector(BaseWindCm.X, BaseWindCm.Y, 0.f);
	if (!bInitial) G.Vel *= 1.12f;
}

void UFuelSandstormComponent::RespawnVeil(FGrain& G, bool bInitial)
{
	FVector WDir(BaseWindCm.X, BaseWindCm.Y, 0.f);
	if (WDir.SizeSquared() < 1.f) WDir = FVector(CamFwdNow.X, CamFwdNow.Y, 0.f);
	WDir = WDir.GetSafeNormal();
	const FVector Perp(-WDir.Y, WDir.X, 0.f);
	const float Along = bInitial ? Rng.FRandRange(-7500.f, 7500.f) : Rng.FRandRange(-7500.f, -2600.f);
	const float Side = Rng.FRandRange(-7000.f, 7000.f);
	const FVector P2 = LastCamPos + WDir * Along + Perp * Side;
	const float Ground = GroundCm(P2.X, P2.Y);
	G.Pos = FVector(P2.X, P2.Y, Ground + 200.f + FMath::Pow(Rng.FRand(), 1.3f) * 1500.f);
	G.Len = Rng.FRandRange(3400.f, 8600.f);
	G.Wid = Rng.FRandRange(1500.f, 3800.f);
	G.Seed = Rng.FRand();
	G.Vel = FVector(BaseWindCm.X, BaseWindCm.Y, 0.f) * 1.05f;
}

void UFuelSandstormComponent::RespawnStone(FStone& S, bool bInitial)
{
	FVector WDir(BaseWindCm.X, BaseWindCm.Y, 0.f);
	if (WDir.SizeSquared() < 1.f) WDir = FVector(CamFwdNow.X, CamFwdNow.Y, 0.f);
	WDir = WDir.GetSafeNormal();
	const FVector Perp(-WDir.Y, WDir.X, 0.f);
	float Along, Side;
	if (bInitial)
	{
		const float R = 500.f + 4000.f * FMath::Sqrt(Rng.FRand());
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		Along = FMath::Cos(A) * R;
		Side = FMath::Sin(A) * R;
	}
	else
	{
		Along = Rng.FRandRange(-4600.f, -1400.f);
		Side = Rng.FRandRange(-4600.f, 4600.f);
	}
	const FVector P2 = LastCamPos + WDir * Along + Perp * Side;
	const float Ground = GroundCm(P2.X, P2.Y);
	const float U = Rng.FRand();
	float Rad = U < 0.60f ? FMath::Lerp(3.2f, 5.2f, U / 0.60f) : (U < 0.90f ? FMath::Lerp(5.2f, 8.4f, (U - 0.60f) / 0.30f) : FMath::Lerp(8.4f, 13.5f, (U - 0.90f) / 0.10f));
	S.Radius = Rad;
	S.Scale = FVector(Rad / 50.f, Rad / 50.f * Rng.FRandRange(0.72f, 1.10f), Rad / 50.f * Rng.FRandRange(0.55f, 0.90f));
	S.Pos = FVector(P2.X, P2.Y, Ground + Rad + (bInitial ? Rng.FRandRange(0.f, 260.f) : Rng.FRandRange(0.f, 30.f)));
	S.Vel = FVector(BaseWindCm.X, BaseWindCm.Y, 0.f) * Rng.FRandRange(0.25f, 0.55f) + FVector(Rng.FRandRange(-160.f, 160.f), Rng.FRandRange(-160.f, 160.f), Rng.FRandRange(40.f, 240.f));
	S.AngVel = FVector(Rng.FRandRange(-7.f, 7.f), Rng.FRandRange(-7.f, 7.f), Rng.FRandRange(-5.f, 5.f));
	S.Q = FRotator(Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.f, 360.f)).Quaternion();
	S.Rest = Rng.FRandRange(0.26f, 0.46f);
	S.Seed = Rng.FRand();
	S.bActive = true;
}

void UFuelSandstormComponent::ResetTornado(int32 Idx, const FVector& CamPos, const FVector& Fwd, int32 Placement)
{
	if (!Tornadoes.IsValidIndex(Idx)) return;
	FTornado& Tor = Tornadoes[Idx];
	FVector2D F2(Fwd.X, Fwd.Y);
	if (F2.SizeSquared() < 1e-4f) F2 = FVector2D(BaseWindCm.X, BaseWindCm.Y);
	if (F2.SizeSquared() < 1e-4f) F2 = FVector2D(1.f, 0.f);
	F2.Normalize();
	const FVector2D R2(-F2.Y, F2.X);
	FVector2D Off;
	if (Placement == 0) Off = F2 * 7600.f + R2 * 1500.f;
	else if (Placement == 1) Off = F2 * 19000.f - R2 * 10500.f;
	else Off = -F2 * 11000.f + R2 * 10500.f;
	FVector2D P = SnapToLand(FVector2D(CamPos.X, CamPos.Y) + Off, FVector2D(CamPos.X, CamPos.Y));
	Tor.Pos = FVector(P.X, P.Y, GroundCm(P.X, P.Y));
	Tor.Radius = Rng.FRandRange(920.f, 1180.f) * (Idx == 0 ? 1.05f : 0.86f);
	Tor.Height = Rng.FRandRange(12000.f, 15000.f) * (Idx == 0 ? 1.0f : 0.88f);
	Tor.Seed = Idx * 1.9f;
	Tor.Age = 0.f;
	Tor.SpinYaw = Rng.FRandRange(0.f, 360.f);
	Tor.SpinSpeed = (Idx == 1 ? -1.f : 1.f) * Rng.FRandRange(105.f, 160.f);
	Tor.Vel = FVector2D(BaseWindCm.X, BaseWindCm.Y) * 0.14f;
	Tor.bActive = true;
}

void UFuelSandstormComponent::UpdateTornadoes(float Dt, const FVector& CamPos, const FVector& Fwd)
{
	const FVector2D CamXY(CamPos.X, CamPos.Y);
	FVector2D WDir(BaseWindCm.X, BaseWindCm.Y);
	if (WDir.SizeSquared() < 1.f) WDir = FVector2D(Fwd.X, Fwd.Y);
	if (WDir.SizeSquared() < 1.f) WDir = FVector2D(1.f, 0.f);
	WDir.Normalize();
	const FVector2D Perp(-WDir.Y, WDir.X);
	const bool bVisible = StormAlpha > 0.015f;
	for (int32 I = 0; I < Tornadoes.Num(); ++I)
	{
		FTornado& Tor = Tornadoes[I];
		UProceduralMeshComponent* PM = FunnelMeshes.IsValidIndex(I) ? FunnelMeshes[I].Get() : nullptr;
		if (!Tor.bActive)
		{
			if (PM) PM->SetVisibility(false);
			continue;
		}
		Tor.Age += Dt;
		Tor.SpinYaw = FMath::Fmod(Tor.SpinYaw + Tor.SpinSpeed * Dt, 360.f);
		// Meander downwind: slow net drift + periodic tacking across the wind.
		const float Ph = Tor.Seed * 5.13f;
		const float Tack = FMath::Sin(StormTime * 0.29f + Ph) * 0.85f + FMath::Sin(StormTime * 0.71f + Ph * 1.9f) * 0.35f;
		FVector2D Desired = (WDir * 0.42f + Perp * Tack).GetSafeNormal() * (Tor.Radius * 0.52f);
		Tor.Vel = FMath::Lerp(Tor.Vel, Desired, 1.f - FMath::Exp(-0.55f * Dt));
		Tor.Pos.X += Tor.Vel.X * Dt;
		Tor.Pos.Y += Tor.Vel.Y * Dt;
		// Keep the hero funnel from swallowing the camera: gently push it back if it gets within 24 m.
		const float DCam = FVector2D(Tor.Pos.X - CamPos.X, Tor.Pos.Y - CamPos.Y).Size();
		if (DCam < 2400.f && DCam > 10.f)
		{
			Tor.Pos.X += (Tor.Pos.X - CamPos.X) / DCam * (2400.f - DCam) * FMath::Min(1.f, Dt * 1.5f);
			Tor.Pos.Y += (Tor.Pos.Y - CamPos.Y) / DCam * (2400.f - DCam) * FMath::Min(1.f, Dt * 1.5f);
		}
		const float H = GroundCm(Tor.Pos.X, Tor.Pos.Y);
		Tor.Pos.Z = H;
		const bool bBad = !IsInsideDrivable(Tor.Pos.X, Tor.Pos.Y) || H < 150.f || DCam > 26000.f;
		if (bBad)
		{
			ResetTornado(I, CamPos, Fwd, I);
		}
		if (PM)
		{
			const float TiltP = 2.4f * FMath::Sin(StormTime * 1.13f + Tor.Seed * 2.0f);
			const float TiltR = 2.4f * FMath::Cos(StormTime * 0.87f + Tor.Seed * 1.4f);
			const float Pulse = 1.f + 0.035f * FMath::Sin(StormTime * 2.1f + Tor.Seed * 3.0f);
			PM->SetWorldTransform(FTransform(FRotator(TiltP, Tor.SpinYaw, TiltR), Tor.Pos,
				FVector(Tor.Radius / 1000.f * Pulse, Tor.Radius / 1000.f * Pulse, Tor.Height / 15000.f)));
			PM->SetVisibility(bVisible);
		}
		if (FunnelMIDs.IsValidIndex(I * 2) && FunnelMIDs[I * 2])
		{
			FunnelMIDs[I * 2]->SetScalarParameterValue(TEXT("Opacity"), 2.05f * StormAlpha);
			if (FunnelMIDs[I * 2 + 1]) FunnelMIDs[I * 2 + 1]->SetScalarParameterValue(TEXT("Opacity"), 2.65f * StormAlpha);
		}
	}
}

void UFuelSandstormComponent::UpdateStreaks(float Dt, const FVector& CamPos)
{
	const int32 Active = FMath::Clamp(FMath::RoundToInt(StreakMax * DensityScale * FMath::Clamp(StormAlpha * 1.12f, 0.f, 1.f)), 0, StreakMax);
	const float T = EngineTime + StormTime * 0.35f;
	for (int32 I = 0; I < Active; ++I)
	{
		FGrain& G = Streaks[I];
		const FVector W = SampleWind(G.Pos, T, true);
		const float K = 1.f - FMath::Exp(-3.2f * Dt);
		G.Vel.X += (W.X - G.Vel.X) * K;
		G.Vel.Y += (W.Y - G.Vel.Y) * K;
		G.Vel.Z += (W.Z - G.Vel.Z) * K;
		G.Pos += G.Vel * Dt;
		const FVector O = G.Pos - CamPos;
		const bool bOut = FMath::Abs(O.X) > 4300.f || FMath::Abs(O.Y) > 4300.f || O.Z < -3200.f || O.Z > 3800.f;
		if (bOut)
		{
			RespawnStreak(G, false);
		}
		else
		{
			const float Gz = GroundCm(G.Pos.X, G.Pos.Y);
			if (G.Pos.Z < Gz + 18.f) G.Pos.Z = Gz + 18.f;
		}
		FVector Dir = G.Vel;
		Dir.Z *= 0.30f;
		if (Dir.SizeSquared() < 400.f) Dir = FVector(BaseWindCm.X, BaseWindCm.Y, 0.f);
		if (Dir.SizeSquared() < 1.f) Dir = CamFwdNow;
		Dir.Normalize();
		FVector ToCam = CamPos - G.Pos;
		if (ToCam.SizeSquared() < 1.f) ToCam = -Dir;
		const FQuat Q = FRotationMatrix::MakeFromXZ(Dir, ToCam).ToQuat();
		const float SpeedK = FMath::Clamp(G.Vel.Size() / 2300.f, 0.55f, 2.0f);
		StreakXf[I] = FTransform(Q, G.Pos, FVector(G.Len * SpeedK * 0.01f, G.Wid * 0.01f, 1.f));
	}
	if (Active < LastStreakActive)
	{
		for (int32 I = Active; I < LastStreakActive; ++I) StreakXf[I] = ParkXf();
	}
	LastStreakActive = Active;
	if (StreakISM) StreakISM->BatchUpdateInstancesTransforms(0, StreakXf, true, true, true);
}

void UFuelSandstormComponent::UpdateVeils(float Dt, const FVector& CamPos)
{
	const int32 Active = FMath::Clamp(FMath::RoundToInt(VeilMax * DensityScale * FMath::Clamp(StormAlpha * 1.1f, 0.f, 1.f)), 0, VeilMax);
	const float T = EngineTime + StormTime * 0.3f;
	for (int32 I = 0; I < Active; ++I)
	{
		FGrain& G = Veils[I];
		const FVector W = SampleWind(G.Pos, T, true);
		const float K = 1.f - FMath::Exp(-1.8f * Dt);
		G.Vel.X += (W.X * 1.05f - G.Vel.X) * K;
		G.Vel.Y += (W.Y * 1.05f - G.Vel.Y) * K;
		G.Vel.Z += (W.Z * 0.35f - G.Vel.Z) * K;
		G.Pos += G.Vel * Dt;
		const FVector O = G.Pos - CamPos;
		const bool bOut = FMath::Abs(O.X) > 9000.f || FMath::Abs(O.Y) > 9000.f || O.Z < -4200.f || O.Z > 4600.f;
		if (bOut)
		{
			RespawnVeil(G, false);
		}
		else
		{
			const float Gz = GroundCm(G.Pos.X, G.Pos.Y);
			if (G.Pos.Z < Gz + 120.f) G.Pos.Z = Gz + 120.f;
		}
		FVector ToCam(CamPos.X - G.Pos.X, CamPos.Y - G.Pos.Y, 0.f);
		if (ToCam.SizeSquared() < 1.f) ToCam = -CamFwdNow;
		const FVector ZAxis = ToCam.GetSafeNormal();
		FVector XAxis(BaseWindCm.X, BaseWindCm.Y, 0.f);
		if (XAxis.SizeSquared() < 1.f) XAxis = CamFwdNow;
		XAxis = (XAxis - ZAxis * FVector::DotProduct(XAxis, ZAxis)).GetSafeNormal();
		if (XAxis.IsNearlyZero()) XAxis = FVector::CrossProduct(FVector::UpVector, ZAxis).GetSafeNormal();
		const FQuat Q = FRotationMatrix::MakeFromXZ(XAxis, ZAxis).ToQuat();
		VeilXf[I] = FTransform(Q, G.Pos, FVector(G.Len * 0.01f, G.Wid * 0.01f, 1.f));
	}
	if (Active < LastVeilActive)
	{
		for (int32 I = Active; I < LastVeilActive; ++I) VeilXf[I] = ParkXf();
	}
	LastVeilActive = Active;
	if (VeilISM) VeilISM->BatchUpdateInstancesTransforms(0, VeilXf, true, true, true);
}

void UFuelSandstormComponent::UpdateStones(float Dt, const FVector& CamPos)
{
	const int32 Active = FMath::Clamp(FMath::RoundToInt(StoneMax * DensityScale * FMath::Clamp(StormAlpha * 1.1f, 0.f, 1.f)), 0, StoneMax);
	const float T = EngineTime + StormTime * 0.35f;
	for (int32 I = 0; I < Active; ++I)
	{
		FStone& S = Stones[I];
		if (!S.bActive) RespawnStone(S, false);
		const FVector W = SampleWind(S.Pos, T, true);
		const float K = 1.f - FMath::Exp(-1.15f * Dt);
		S.Vel += FVector(0.f, 0.f, -981.f) * Dt;
		S.Vel.X += (W.X - S.Vel.X) * K;
		S.Vel.Y += (W.Y - S.Vel.Y) * K;
		S.Vel.Z += (W.Z - S.Vel.Z) * K;
		S.Pos += S.Vel * Dt;

		const float Ground = GroundCm(S.Pos.X, S.Pos.Y);
		const float FloorZ = Ground + S.Radius;
		bool bContact = false;
		if (S.Pos.Z <= FloorZ)
		{
			S.Pos.Z = FloorZ;
			bContact = true;
			if (S.Vel.Z < 0.f)
			{
				const float Vn = -S.Vel.Z;
				if (Vn > 150.f)
				{
					S.Vel.Z = Vn * S.Rest;
					S.Vel.X *= 0.74f;
					S.Vel.Y *= 0.74f;
					S.AngVel += FVector(S.Vel.Y, -S.Vel.X, 0.f) * (Rng.FRandRange(-0.12f, 0.12f));
				}
				else
				{
					S.Vel.Z = 0.f;
				}
			}
		}
		if (bContact && S.Vel.Z <= 30.f)
		{
			// Rolling / skittering over the sand: heavy friction, then the wind re-launches the pebble.
			const float Damp = FMath::Exp(-3.2f * Dt);
			S.Vel.X *= Damp;
			S.Vel.Y *= Damp;
			const FVector Roll = FVector(S.Vel.Y, -S.Vel.X, 0.f) / FMath::Max(S.Radius, 2.f);
			S.AngVel = FMath::Lerp(S.AngVel, Roll, 1.f - FMath::Exp(-7.f * Dt));
		}
		else
		{
			S.AngVel *= FMath::Exp(-0.30f * Dt);
		}
		const float WLen = S.AngVel.Size();
		if (WLen > 1e-3f)
		{
			S.Q = (FQuat(S.AngVel / WLen, WLen * Dt) * S.Q).GetNormalized();
		}
		const FVector O = S.Pos - CamPos;
		if (FMath::Abs(O.X) > 5400.f || FMath::Abs(O.Y) > 5400.f || O.Z > 3600.f || O.Z < -3600.f)
		{
			RespawnStone(S, false);
		}
		StoneXf[I] = FTransform(S.Q, S.Pos, S.Scale);
	}
	if (Active < LastStoneActive)
	{
		for (int32 I = Active; I < LastStoneActive; ++I) StoneXf[I] = ParkXf();
	}
	LastStoneActive = Active;
	if (StoneISM) StoneISM->BatchUpdateInstancesTransforms(0, StoneXf, true, true, true);
}

void UFuelSandstormComponent::UpdatePuffs(float Dt, const FVector& CamPos)
{
	int32 Idx = 0;
	// Ambient drifting dust banks around the camera.
	for (int32 I = 0; I < AmbientPuffMax; ++I, ++Idx)
	{
		const float Seed = PuffSeed[Idx];
		const float Ang = Seed * 6.2831853f + StormTime * (0.045f + 0.055f * Seed);
		const float Rad = 1900.f + 6800.f * Hash01(Seed * 7.3f + 1.1f);
		FVector P(CamPos.X + FMath::Cos(Ang) * Rad, CamPos.Y + FMath::Sin(Ang) * Rad, 0.f);
		P.Z = GroundCm(P.X, P.Y) + 240.f + 760.f * (0.5f + 0.5f * FMath::Sin(StormTime * 0.42f + Seed * 9.1f));
		const float Size = 1100.f + 1900.f * Hash01(Seed * 3.7f + 2.3f);
		FVector Face = (CamPos - P).GetSafeNormal();
		if (Face.IsNearlyZero()) Face = FVector::UpVector;
		const FQuat Q = FQuat(Face, FMath::DegreesToRadians(Seed * 360.f + StormTime * 7.f)) * FRotationMatrix::MakeFromZ(Face).ToQuat();
		PuffXf[Idx] = FTransform(Q, P, FVector(Size * 0.01f, Size * 0.01f, 1.f));
	}
	// Tornado skirt (ground debris cloud) and anvil (cloud-base crown) puffs.
	for (int32 Ti = 0; Ti < TornadoMax; ++Ti)
	{
		const FTornado& Tor = Tornadoes[Ti];
		for (int32 K = 0; K < SkirtPuffPer; ++K, ++Idx)
		{
			const float Seed = PuffSeed[Idx];
			if (!Tor.bActive)
			{
				PuffXf[Idx] = ParkXf();
				continue;
			}
			const float Ang = K * (2.f * PI / SkirtPuffPer) + StormTime * (1.55f + 0.9f * Seed) + Seed * 6.28f;
			const float Rad = Tor.Radius * (1.02f + 0.85f * Seed + 0.22f * FMath::Sin(StormTime * 1.4f + K * 1.7f));
			const float Z = 110.f + Tor.Radius * (0.14f + 0.55f * Seed) * (0.62f + 0.38f * FMath::Sin(StormTime * 1.75f + K * 1.31f));
			FVector P(Tor.Pos.X + FMath::Cos(Ang) * Rad, Tor.Pos.Y + FMath::Sin(Ang) * Rad, Tor.Pos.Z + Z);
			const float Size = Tor.Radius * (0.85f + 0.95f * Seed) * (0.9f + 0.1f * FMath::Sin(StormTime * 2.2f + K));
			FVector Face = (CamPos - P).GetSafeNormal();
			if (Face.IsNearlyZero()) Face = FVector::UpVector;
			const FQuat Q = FQuat(Face, FMath::DegreesToRadians(Seed * 360.f + StormTime * 55.f)) * FRotationMatrix::MakeFromZ(Face).ToQuat();
			PuffXf[Idx] = FTransform(Q, P, FVector(Size * 0.01f, Size * 0.01f, 1.f));
		}
		for (int32 K = 0; K < AnvilPuffPer; ++K, ++Idx)
		{
			const float Seed = PuffSeed[Idx];
			if (!Tor.bActive)
			{
				PuffXf[Idx] = ParkXf();
				continue;
			}
			const float Ang = K * (2.f * PI / AnvilPuffPer) - StormTime * (0.85f + 0.45f * Seed) + Seed * 6.28f + Tor.Seed;
			const float Rad = Tor.Radius * (1.55f + 1.45f * Seed + 0.18f * FMath::Sin(StormTime * 0.9f + K * 2.1f));
			const float Z = Tor.Height * (0.80f + 0.22f * Seed) + 260.f * FMath::Sin(StormTime * 0.8f + K * 1.3f);
			FVector P(Tor.Pos.X + FMath::Cos(Ang) * Rad, Tor.Pos.Y + FMath::Sin(Ang) * Rad, Tor.Pos.Z + Z);
			const float Size = Tor.Radius * (1.65f + 1.65f * Seed);
			FVector Face = (CamPos - P).GetSafeNormal();
			if (Face.IsNearlyZero()) Face = FVector::UpVector;
			const FQuat Q = FQuat(Face, FMath::DegreesToRadians(Seed * 360.f + StormTime * 24.f)) * FRotationMatrix::MakeFromZ(Face).ToQuat();
			PuffXf[Idx] = FTransform(Q, P, FVector(Size * 0.01f, Size * 0.01f, 1.f));
		}
	}
	if (PuffISM) PuffISM->BatchUpdateInstancesTransforms(0, PuffXf, true, true, true);
}

// ================================================================================================
// Surface sand accumulation: dynamic drift heightfield + PBR mesh overlay
// ================================================================================================

void UFuelSandstormComponent::RecenterDeposit(const FVector& CamPos, bool bForce)
{
	const float HalfSpan = 0.5f * DepositCells * DepositCellCm;
	const float DesiredX = FMath::RoundToFloat((CamPos.X - HalfSpan) / DepositCellCm) * DepositCellCm;
	const float DesiredY = FMath::RoundToFloat((CamPos.Y - HalfSpan) / DepositCellCm) * DepositCellCm;
	if (bDepositReady && !bForce)
	{
		// Hysteresis: keep the patch until the camera is within 16 cells of its border (avoids frequent rebuilds & spikes).
		const float MarginCells = 16.f;
		const bool bInside = CamPos.X > DepositOrigin.X + MarginCells * DepositCellCm
			&& CamPos.X < DepositOrigin.X + (DepositCells - MarginCells) * DepositCellCm
			&& CamPos.Y > DepositOrigin.Y + MarginCells * DepositCellCm
			&& CamPos.Y < DepositOrigin.Y + (DepositCells - MarginCells) * DepositCellCm;
		if (bInside) return;
	}
	const double T0 = FPlatformTime::Seconds();
	const float OldX = DepositOrigin.X, OldY = DepositOrigin.Y;
	const bool bHadOld = bDepositReady;
	DepositOrigin = FVector(DesiredX, DesiredY, 0.f);

	// Shift existing drifts by whole cells into the new window.
	if (bHadOld)
	{
		const int32 ShiftX = FMath::RoundToInt((DesiredX - OldX) / DepositCellCm);
		const int32 ShiftY = FMath::RoundToInt((DesiredY - OldY) / DepositCellCm);
		DepTmp.Init(0.f, DepositN * DepositN);
		if (FMath::Abs(ShiftX) < DepositN && FMath::Abs(ShiftY) < DepositN)
		{
			for (int32 J = 0; J < DepositN; ++J)
			{
				const int32 SJ = J + ShiftY;
				if (SJ < 0 || SJ >= DepositN) continue;
				for (int32 I = 0; I < DepositN; ++I)
				{
					const int32 SI = I + ShiftX;
					if (SI < 0 || SI >= DepositN) continue;
					DepTmp[J * DepositN + I] = Dep[SJ * DepositN + SI];
				}
			}
		}
		Dep = DepTmp;
	}
	else
	{
		Dep.Init(0.f, DepositN * DepositN);
	}

	// Cache terrain height per grid node.
	for (int32 J = 0; J < DepositN; ++J)
	{
		const float WY = DesiredY + J * DepositCellCm;
		for (int32 I = 0; I < DepositN; ++I)
		{
			const float WX = DesiredX + I * DepositCellCm;
			BaseH[J * DepositN + I] = GroundCm(WX, WY);
		}
	}

	// Static shelter / curvature field driving where wind deposits sand (lee hollows) vs scours crests.
	for (int32 J = 0; J < DepositN; ++J)
	{
		const float WY = DesiredY + J * DepositCellCm;
		for (int32 I = 0; I < DepositN; ++I)
		{
			const int32 Idx = J * DepositN + I;
			const float WX = DesiredX + I * DepositCellCm;
			const float H = BaseH[Idx];
			float Curv = 0.f, Macro = 0.f;
			if (I > 1 && I < DepositN - 2 && J > 1 && J < DepositN - 2)
			{
				Curv = (BaseH[Idx - 1] + BaseH[Idx + 1] + BaseH[Idx - DepositN] + BaseH[Idx + DepositN]) * 0.5f - 2.f * H;
				Macro = (BaseH[Idx - 2] + BaseH[Idx + 2] + BaseH[Idx - 2 * DepositN] + BaseH[Idx + 2 * DepositN]) * 0.25f - H;
			}
			const float Noise = 0.55f * FMath::Sin(WX * 0.011f + FMath::Sin(WY * 0.0073f) * 2.1f)
				+ 0.45f * FMath::Sin(WY * 0.017f - WX * 0.0061f + 1.3f);
			Shelter[Idx] = FMath::Clamp(Curv * 0.16f + Macro * 0.045f, -1.f, 1.f) + Noise * 0.24f;
		}
	}

	// Coarse road-corridor mask (every 4th node) to keep drifts thin on the racing line; cheap bilinear upsample.
	{
		const int32 Stride = 4;
		const int32 M = DepositCells / Stride + 1; // 33
		float Coarse[33 * 33];
		for (int32 J = 0; J < M; ++J)
		{
			const float WY = DesiredY + FMath::Min(J * Stride, DepositCells) * DepositCellCm;
			for (int32 I = 0; I < M; ++I)
			{
				const float WX = DesiredX + FMath::Min(I * Stride, DepositCells) * DepositCellCm;
				Coarse[J * M + I] = FMath::Clamp(FFuelTerrain::SinaiTrackMaskAt(WX, WY), 0.f, 1.f);
			}
		}
		for (int32 J = 0; J < DepositN; ++J)
		{
			const float FJ = (float)J / (float)Stride;
			const int32 J0 = FMath::Min((int32)FJ, M - 2);
			const float TJ = FJ - J0;
			for (int32 I = 0; I < DepositN; ++I)
			{
				const float FI = (float)I / (float)Stride;
				const int32 I0 = FMath::Min((int32)FI, M - 2);
				const float TI = FI - I0;
				const float A = Coarse[J0 * M + I0];
				const float B = Coarse[J0 * M + I0 + 1];
				const float C = Coarse[(J0 + 1) * M + I0];
				const float D = Coarse[(J0 + 1) * M + I0 + 1];
				const float V = FMath::Lerp(FMath::Lerp(A, B, TI), FMath::Lerp(C, D, TI), TJ);
				// Dilate the protected corridor by one coarse cell so drifts feather out before the tarmac.
				RoadMask[J * DepositN + I] = FMath::SmoothStep(0.05f, 0.45f, V);
			}
		}
	}

	bDepositReady = true;
	DepositDirtySerial++;
	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm drift window recentred: origin=(%.0f,%.0f) rebuildMs=%.2f"), DesiredX, DesiredY, Ms);
}

void UFuelSandstormComponent::StepDeposit(float StepDt)
{
	if (!bDepositReady) return;
	const double T0 = FPlatformTime::Seconds();
	const float T = EngineTime + StormTime * 0.35f;
	const float Alpha = StormAlpha;

	// Coarse (17x17, every 8 cells) base wind lattice; tornado forcing is evaluated analytically per cell below.
	const int32 CS = 8;
	const int32 CN = DepositCells / CS + 1; // 17
	for (int32 CJ = 0; CJ < CN; ++CJ)
	{
		const float WY = DepositOrigin.Y + FMath::Min(CJ * CS, DepositCells) * DepositCellCm;
		for (int32 CI = 0; CI < CN; ++CI)
		{
			const float WX = DepositOrigin.X + FMath::Min(CI * CS, DepositCells) * DepositCellCm;
			CoarseWind[CJ * CN + CI] = BaseWindAt(FVector(WX, WY, GroundCm(WX, WY)), T);
		}
	}
	auto CoarseAt = [&](int32 I, int32 J) -> const FVector&
	{
		const float FI = (float)I / (float)CS;
		const float FJ = (float)J / (float)CS;
		const int32 I0 = FMath::Min((int32)FI, CN - 2);
		const int32 J0 = FMath::Min((int32)FJ, CN - 2);
		return CoarseWind[J0 * CN + I0]; // nearest coarse node (smooth enough for flux magnitude)
	};

	for (int32 J = 0; J < DepositN; ++J)
	{
		const float WY = DepositOrigin.Y + J * DepositCellCm;
		for (int32 I = 0; I < DepositN; ++I)
		{
			const int32 Idx = J * DepositN + I;
			const float WX = DepositOrigin.X + I * DepositCellCm;
			const FVector& W = CoarseAt(I, J);
			const float Wm = FMath::Sqrt(W.X * W.X + W.Y * W.Y) * 0.01f; // m/s
			const float U = FMath::Clamp(Wm / 23.f, 0.f, 2.2f);
			const float Sh = FMath::Clamp(Shelter[Idx], -1.f, 1.f);
			// Wind-driven saltation: sheltered hollows / lee patches accumulate, exposed crests scour; ripple noise varies rate.
			const float Pos = FMath::Max(Sh - 0.06f, 0.f);
			const float Neg = FMath::Min(Sh + 0.05f, 0.f);
			float Rate = Alpha * (0.0072f * Pos * U * U + 0.0011f * Neg * U);

			// Tornado: scoured trough under the core, sand levee ring around the vortex track.
			for (const FTornado& Tor : Tornadoes)
			{
				if (!Tor.bActive) continue;
				const float Dx = WX - Tor.Pos.X;
				const float Dy = WY - Tor.Pos.Y;
				const float D2 = Dx * Dx + Dy * Dy;
				const float R = Tor.Radius;
				if (D2 > FMath::Square(R * 2.7f)) continue;
				const float D = FMath::Sqrt(D2);
				if (D < R * 0.62f)
				{
					Rate -= Alpha * 0.055f * (1.f - D / (R * 0.62f));
				}
				else
				{
					const float U2 = (D - R * 1.28f) / (R * 0.56f);
					Rate += Alpha * 0.050f * FMath::Exp(-U2 * U2);
				}
			}

			float V = Dep[Idx] + Rate * StepDt;
			if (Alpha < 0.03f) V *= FMath::Exp(-0.030f * StepDt);
			if (RoadMask[Idx] > 0.25f) V = FMath::Min(V, 0.06f);
			// Zero the border ring so the patch feathers cleanly into the terrain.
			if (I == 0 || J == 0 || I == DepositN - 1 || J == DepositN - 1) V = 0.f;
			DepTmp[Idx] = FMath::Clamp(V, 0.f, 0.50f);
		}
	}

	// Light diffusion / repose smoothing: turns sharp rate spikes into rounded sand drifts; also slowly relaxes drifts when calm.
	const float Smooth = Alpha > 0.03f ? 0.095f : 0.16f;
	float MaxCm = 0.f;
	double Sum = 0.0;
	int32 Cover = 0;
	for (int32 J = 0; J < DepositN; ++J)
	{
		for (int32 I = 0; I < DepositN; ++I)
		{
			const int32 Idx = J * DepositN + I;
			float V = DepTmp[Idx];
			if (I > 0 && I < DepositN - 1 && J > 0 && J < DepositN - 1)
			{
				const float Avg = (DepTmp[Idx - 1] + DepTmp[Idx + 1] + DepTmp[Idx - DepositN] + DepTmp[Idx + DepositN]) * 0.25f;
				V = FMath::Lerp(V, Avg, Smooth);
			}
			Dep[Idx] = V;
			const float Cm = V * 100.f;
			MaxCm = FMath::Max(MaxCm, Cm);
			Sum += Cm;
			if (Cm > 1.0f) ++Cover;
		}
	}
	DepositMaxCm = MaxCm;
	DepositMeanCm = (float)(Sum / (double)(DepositN * DepositN));
	DepositCoverCells = Cover;
	++DepositDirtySerial;

	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	DepStepMsEMA = DepStepMsEMA <= 0.f ? (float)Ms : FMath::Lerp(DepStepMsEMA, (float)Ms, 0.15f);
}

void UFuelSandstormComponent::UploadDepositMesh()
{
	if (!DepositMesh || !bDepositReady) return;
	const double T0 = FPlatformTime::Seconds();
	const int32 N = DepositN;
	const float Step = DepositCellCm;
	const float InvTwoCell = 1.f / (2.f * Step);
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float DepCm = Dep[Idx] * 100.f;
			const int32 Edge = FMath::Min(FMath::Min(I, J), FMath::Min(N - 1 - I, N - 1 - J));
			const float Fade = FMath::SmoothStep(0.f, 11.f, (float)Edge);
			const float Vis = FMath::SmoothStep(0.35f, 6.0f, DepCm);
			const float Z = BaseH[Idx] + DepCm * Fade * Fade + Vis * 0.5f - (1.f - Vis) * 5.0f;
			DepTmp[Idx] = Z;
			DepositVerts[Idx] = FVector(DepositOrigin.X + I * Step, DepositOrigin.Y + J * Step, Z);
			DepositUVs[Idx] = FVector2D((DepositOrigin.X + I * Step) / 4600.f, (DepositOrigin.Y + J * Step) / 4600.f);
			// Deposit sheet uses M_SinaiGround + T_PH_DuneSand; vertex colours are left white (unused by M_SinaiGround).
			DepositColors[Idx] = FLinearColor::White;
		}
	}
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const int32 IL = FMath::Max(I - 1, 0), IR = FMath::Min(I + 1, N - 1);
			const int32 JD = FMath::Max(J - 1, 0), JU = FMath::Min(J + 1, N - 1);
			const float DZX = (DepTmp[J * N + IR] - DepTmp[J * N + IL]) * InvTwoCell;
			const float DZY = (DepTmp[JU * N + I] - DepTmp[JD * N + I]) * InvTwoCell;
			DepositNormals[Idx] = FVector(-DZX, -DZY, 1.f).GetSafeNormal();
		}
	}
	DepositMesh->UpdateMeshSection_LinearColor(0, DepositVerts, DepositNormals, DepositUVs, DepositColors, TArray<FProcMeshTangent>(), false);
	bHideDepositDebug = FParse::Param(FCommandLine::Get(), TEXT("StormNoDeposit"));
	const bool bVis = DepositMaxCm > 0.35f && !bHideDepositDebug;
	if (bVis != bDepositVisible || DepositMesh->IsVisible() != bVis)
	{
		DepositMesh->SetVisibility(bVis);
		bDepositVisible = bVis;
	}
	LastUploadedSerial = DepositDirtySerial;
	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	DepUploadMsEMA = DepUploadMsEMA <= 0.f ? (float)Ms : FMath::Lerp(DepUploadMsEMA, (float)Ms, 0.15f);
}

// ================================================================================================
// Main tick
// ================================================================================================

void UFuelSandstormComponent::UpdateEngine(float Dt, const FVector& CamPosCm, const FVector& CamFwdW, const FVector& WindCmS, bool bStormActive)
{
	if (!bBuilt) return;
	const double T0 = FPlatformTime::Seconds();
	Dt = FMath::Clamp(Dt, 0.f, 0.05f);
	EngineTime += Dt;
	BaseWindCm = WindCmS;
	LastCamPos = CamPosCm;
	FVector Fwd = CamFwdW;
	Fwd.Z = 0.f;
	if (Fwd.SizeSquared() > 1e-4f) CamFwdNow = Fwd.GetSafeNormal();

	// Storm density follows the engine's Effects quality tier (0..4) once per second; -StormFx overrides.
	QualityCheckAccum -= Dt;
	if (QualityCheckAccum <= 0.f)
	{
		QualityCheckAccum = 1.0f;
		float CmdFx = -1.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("StormFx="), CmdFx))
		{
			DensityScale = FMath::Clamp(CmdFx, 0.05f, 1.f);
		}
		else
		{
			const int32 Q = FMath::Clamp(Scalability::GetQualityLevels().EffectsQuality, 0, 4);
			static const float Map[5] = { 0.35f, 0.50f, 0.72f, 1.0f, 1.0f };
			DensityScale = Map[Q];
		}
	}

	if (bStormActive && !bStormLatched)
	{
		bStormLatched = true;
		BeginStorm(CamPosCm, CamFwdW);
	}
	else if (!bStormActive)
	{
		bStormLatched = false;
	}
	const float Target = bStormActive ? 1.f : 0.f;
	StormAlpha = FMath::FInterpTo(StormAlpha, Target, Dt, bStormActive ? 1.35f : 0.85f);
	if (StormAlpha < 0.002f && Target <= 0.f) StormAlpha = 0.f;
	const bool bVisible = StormAlpha > 0.015f;

	auto SetVis = [](UInstancedStaticMeshComponent* C, bool bShow)
	{
		if (C && C->IsVisible() != bShow) C->SetVisibility(bShow);
	};
	SetVis(StreakISM, bVisible);
	SetVis(VeilISM, bVisible);
	SetVis(StoneISM, bVisible);
	SetVis(PuffISM, bVisible);
	if (!bVisible)
	{
		for (UProceduralMeshComponent* PM : FunnelMeshes) if (PM && PM->IsVisible()) PM->SetVisibility(false);
		for (FTornado& Tor : Tornadoes) Tor.bActive = false;
	}

	if (bVisible)
	{
		StormTime += Dt;
		UpdateTornadoes(Dt, CamPosCm, CamFwdW);
		UpdateStreaks(Dt, CamPosCm);
		UpdateVeils(Dt, CamPosCm);
		UpdateStones(Dt, CamPosCm);
		UpdatePuffs(Dt, CamPosCm);

		// Global translucent strength follows the smooth storm fade.
		const float Fade = FMath::Clamp(StormAlpha * 1.08f, 0.f, 1.f);
		if (StreakMID) StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.60f * Fade);
		if (VeilMID) VeilMID->SetScalarParameterValue(TEXT("Opacity"), 0.36f * Fade);
		if (PuffMID) PuffMID->SetScalarParameterValue(TEXT("Opacity"), 0.40f * Fade);
	}

	// Surface drifts: evolve around the camera and refresh the overlay mesh a few times a second.
	if (bVisible || DepositMaxCm > 0.35f)
	{
		RecenterDeposit(CamPosCm, false);
		const float StepInterval = bVisible ? DepositStepDt : 0.30f;
		DepositStepAccum += Dt;
		if (DepositStepAccum >= StepInterval)
		{
			StepDeposit(DepositStepAccum);
			DepositStepAccum = 0.f;
		}
		DepositUploadAccum += Dt;
		if (DepositUploadAccum >= (bVisible ? DepositUploadDt : 0.35f) && DepositDirtySerial != LastUploadedSerial)
		{
			DepositUploadAccum = 0.f;
			UploadDepositMesh();
		}
	}

	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	EngineMsEMA = EngineMsEMA <= 0.f ? (float)Ms : FMath::Lerp(EngineMsEMA, (float)Ms, 0.05f);
	EngineMsPeak = FMath::Max(EngineMsPeak * 0.995f, (float)Ms);
}

// ================================================================================================
// Diagnostics
// ================================================================================================

FString UFuelSandstormComponent::GetMetricsLine() const
{
	const int32 ActiveSand = LastStreakActive;
	const int32 ActiveVeil = LastVeilActive;
	const int32 ActiveStone = LastStoneActive;
	const int32 ActivePuffs = (PuffISM && PuffISM->IsVisible()) ? PuffMax : 0;
	const float CoverM2 = (float)DepositCoverCells * FMath::Square(DepositCellCm * 0.01f);
	return FString::Printf(
		TEXT("alpha=%.2f sand=%d veils=%d stones=%d puffs=%d tornados=%d depMaxCm=%.1f depMeanCm=%.2f depCoverCells=%d depCoverM2=%.0f engMs=%.3f peakMs=%.2f depStepMs=%.2f depUploadMs=%.2f fx=%.2f"),
		StormAlpha, ActiveSand, ActiveVeil, ActiveStone, ActivePuffs, GetActiveTornadoCount(),
		DepositMaxCm, DepositMeanCm, DepositCoverCells, CoverM2,
		EngineMsEMA, EngineMsPeak, DepStepMsEMA, DepUploadMsEMA, DensityScale);
}

void UFuelSandstormComponent::LogMetrics(const TCHAR* Tag) const
{
	const FString Line = GetMetricsLine();
	FString TorInfo;
	for (int32 I = 0; I < Tornadoes.Num(); ++I)
	{
		const FTornado& T = Tornadoes[I];
		const UProceduralMeshComponent* PM = FunnelMeshes.IsValidIndex(I) ? FunnelMeshes[I].Get() : nullptr;
		const float D = FVector2D(T.Pos.X - LastCamPos.X, T.Pos.Y - LastCamPos.Y).Size() * 0.01f;
		TorInfo += FString::Printf(TEXT(" tor%d=(d=%.0fm h=%.0fm r=%.0fm act=%d sec=%d vis=%d)"),
			I, D, T.Height * 0.01f, T.Radius * 0.01f, T.bActive ? 1 : 0,
			PM ? PM->GetNumSections() : -1, (PM && PM->IsVisible()) ? 1 : 0);
	}
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm %s: %s%s cam=(%.0f,%.0f,%.0f)"), Tag, *Line, *TorInfo,
		LastCamPos.X, LastCamPos.Y, LastCamPos.Z);
}