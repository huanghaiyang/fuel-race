#include "FuelWorld.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Sound/SoundBase.h"

namespace FuelWorldLocal
{
	const FLinearColor OrangeNeon(1.f, 0.22f, 0.02f, 1.f);
	const FLinearColor SandRock(0.46f, 0.255f, 0.13f, 1.f);
	const FLinearColor RedRock(0.43f, 0.115f, 0.042f, 1.f);
	const FLinearColor DarkRock(0.05f, 0.055f, 0.065f, 1.f);
	const FLinearColor AlpineRock(0.09f, 0.105f, 0.13f, 1.f);
	const FLinearColor AlpineRockSnow(0.25f, 0.29f, 0.35f, 1.f);

	FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		S.ReplaceInline(TEXT("."), TEXT(""));
		return S;
	}

	float DistToTracksCm(float X, float Y)
	{
		float Best = TNumericLimits<float>::Max();
		for (int32 E = 0; E < FFuelEvents::Count(); ++E)
		{
			const FTrackData& T = FFuelTracks::Get(E);
			for (const FVector& P : T.Samples)
			{
				const float DX = P.X - X, DY = P.Y - Y;
				Best = FMath::Min(Best, DX * DX + DY * DY);
			}
		}
		return FMath::Sqrt(Best);
	}

	bool BiomeInMask(EFuelBiome B, int32 Mask)
	{
		if (Mask == 15) return true;
		int32 Bit = 1;
		switch (B)
		{
		case EFuelBiome::Hub:
		case EFuelBiome::Dunes: Bit = 1; break;
		case EFuelBiome::Canyon: Bit = 2; break;
		case EFuelBiome::Basalt: Bit = 4; break;
		case EFuelBiome::Alpine: Bit = 8; break;
		}
		return (Mask & Bit) != 0;
	}

	const TCHAR* MeshPath(const TCHAR* Name)
	{
		static TMap<FString, FString> Cache;
		const FString N(Name);
		if (const FString* Found = Cache.Find(N)) return **Found;
		const FString P = FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name);
		FString& Stored = Cache.Add(N, P);
		return *Stored;
	}
}

AFuelWorld::AFuelWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	TerrainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TerrainMesh"));
	TerrainMesh->SetupAttachment(SceneRoot);
	TerrainMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TerrainMesh->SetMobility(EComponentMobility::Movable);
	TerrainMesh->bUseAsyncCooking = false;

	const TCHAR* RibbonNames[3] = { TEXT("RouteRibbon0"), TEXT("RouteRibbon1"), TEXT("RouteRibbon2") };
	for (int32 I = 0; I < 3; ++I)
	{
		UProceduralMeshComponent* R = CreateDefaultSubobject<UProceduralMeshComponent>(RibbonNames[I]);
		R->SetupAttachment(SceneRoot);
		R->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		R->SetMobility(EComponentMobility::Movable);
		RouteMeshes.Add(R);
	}

	SunLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunLight"));
	SunLight->SetupAttachment(SceneRoot);
	SunLight->SetMobility(EComponentMobility::Movable);
	SunLight->SetRelativeRotation(FRotator(-21.f, -58.f, 0.f));
	SunLight->SetIntensity(8.5f);
	SunLight->SetAtmosphereSunLight(true);
	SunLight->SetCastShadows(true);

	SkyAtmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphere"));
	SkyAtmosphere->SetupAttachment(SceneRoot);

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(SceneRoot);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	SkyLight->SetIntensity(1.25f);

	HeightFog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("HeightFog"));
	HeightFog->SetupAttachment(SceneRoot);
	HeightFog->SetMobility(EComponentMobility::Movable);
	HeightFog->SetFogDensity(0.011f);
	HeightFog->SetFogHeightFalloff(0.16f);
	HeightFog->SetFogMaxOpacity(0.98f);
	HeightFog->SetStartDistance(1200.f);
	HeightFog->SetFogCutoffDistance(0.f);
	HeightFog->SetVolumetricFog(true);
	HeightFog->SetVolumetricFogScatteringDistribution(0.35f);
	HeightFog->SetVolumetricFogExtinctionScale(1.2f);
	HeightFog->SetVolumetricFogDistance(12000.f);

	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->bUnbound = true;

	GatePylonL = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GatePylonL"));
	GatePylonL->SetupAttachment(SceneRoot);
	GatePylonL->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GatePylonL->SetMobility(EComponentMobility::Movable);
	GatePylonR = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GatePylonR"));
	GatePylonR->SetupAttachment(SceneRoot);
	GatePylonR->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GatePylonR->SetMobility(EComponentMobility::Movable);
}

void AFuelWorld::BeginPlay()
{
	Super::BeginPlay();
	BuildWorld();
}

FVector AFuelWorld::GetCachePosition(int32 Index) const
{
	return CachePositions.IsValidIndex(Index) ? CachePositions[Index] : FVector::ZeroVector;
}

void AFuelWorld::BuildWorld()
{
	if (bWeatherBuilt) return;
	FFuelTracks::EnsureInit();

	ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	ThunderSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Thunder.SFX_Thunder"));

	BuildTerrain();
	for (int32 I = 0; I < FFuelEvents::Count() && I < RouteMeshes.Num(); ++I) BuildRouteRibbon(I);
	BuildLighting();
	BuildProps();
	BuildCaches();
	BuildScatter();
	BuildWeatherFX();
	BuildPuffPools();
	SetWeather(EFuelWeather::Clear, true);
	ShowRoute(-1);
	SetCachesVisible(false);
	bWeatherBuilt = true;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] World built: %d terrain cells, %d props, %d scatter comps, %d caches."), FuelConst::TerrainCells, PropComponents.Num(), ScatterISMs.Num(), CacheComponents.Num());
}

void AFuelWorld::BuildTerrain()
{
	using namespace FuelWorldLocal;
	UProceduralMeshComponent* P = TerrainMesh;
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Terrain.M_Terrain"));
	if (TerrainMat) P->SetMaterial(0, TerrainMat);

	const int32 Cells = FuelConst::TerrainCells;
	const int32 V = Cells + 1;
	const float Half = FuelConst::WorldHalfCm;
	const float Step = (Half * 2.f) / static_cast<float>(Cells);
	TArray<float> Zs;
	Zs.SetNumZeroed(V * V);
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<int32> Tris;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(V * V); Normals.Reserve(V * V); Colors.Reserve(V * V); UVs.Reserve(V * V);
	Tris.Reserve(Cells * Cells * 6);

	for (int32 IY = 0; IY < V; ++IY)
	{
		for (int32 IX = 0; IX < V; ++IX)
		{
			const float X = -Half + IX * Step;
			const float Y = -Half + IY * Step;
			const float Z = FFuelTerrain::HeightCm(X, Y);
			const int32 Idx = IY * V + IX;
			Zs[Idx] = Z;
			Verts.Add(FVector(X, Y, Z));
			UVs.Add(FVector2D(X / 800.f, Y / 800.f));
			Colors.Add(FFuelTerrain::ColorAt(X, Y));
		}
	}
	for (int32 IY = 0; IY < V; ++IY)
	{
		for (int32 IX = 0; IX < V; ++IX)
		{
			const int32 IXL = FMath::Max(IX - 1, 0), IXR = FMath::Min(IX + 1, V - 1);
			const int32 IYD = FMath::Max(IY - 1, 0), IYU = FMath::Min(IY + 1, V - 1);
			const float DZx = (Zs[IY * V + IXR] - Zs[IY * V + IXL]) / (Step * (IXR - IXL));
			const float DZy = (Zs[IYU * V + IX] - Zs[IYD * V + IX]) / (Step * (IYU - IYD));
			Normals.Add(FVector(-DZx, -DZy, 1.f).GetSafeNormal());
		}
	}
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const int32 A = IY * V + IX;
			const int32 B = A + 1;
			const int32 C = A + V;
			const int32 D = C + 1;
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	P->ClearAllMeshSections();
	P->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (TerrainMat) P->SetMaterial(0, TerrainMat);
}

void AFuelWorld::BuildRouteRibbon(int32 EventIdx)
{
	if (!RouteMeshes.IsValidIndex(EventIdx)) return;
	const FTrackData& T = FFuelTracks::Get(EventIdx);
	const int32 N = T.Samples.Num();
	if (N < 2) return;
	const float HalfWidth = 800.f;
	TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(N * 2);
	for (int32 I = 0; I < N; ++I)
	{
		const FVector& P = T.Samples[I];
		const FVector& D = T.SampleDirs[I];
		const FVector R(-D.Y, D.X, 0.f);
		const FVector Lft = P - R * HalfWidth;
		const FVector Rgt = P + R * HalfWidth;
		const float ZL = FFuelTerrain::HeightCm(Lft.X, Lft.Y) + 15.f + EventIdx * 5.f;
		const float ZR = FFuelTerrain::HeightCm(Rgt.X, Rgt.Y) + 15.f + EventIdx * 5.f;
		Verts.Add(FVector(Lft.X, Lft.Y, ZL));
		Verts.Add(FVector(Rgt.X, Rgt.Y, ZR));
		Normals.Add(FFuelTerrain::NormalAt(Lft.X, Lft.Y));
		Normals.Add(FFuelTerrain::NormalAt(Rgt.X, Rgt.Y));
		const float U = T.SampleDistances[I] / 650.f;
		UVs.Add(FVector2D(U, 0.f));
		UVs.Add(FVector2D(U, 1.f));
		Colors.Add(FLinearColor::White);
		Colors.Add(FLinearColor::White);
	}
	for (int32 I = 0; I < N; ++I)
	{
		const int32 J = (I + 1) % N;
		const int32 A = I * 2, B = I * 2 + 1, C = J * 2, D = J * 2 + 1;
		// Winding must match the terrain so the ribbon's front face points up (+Z, left-handed UE).
		Tris.Add(A); Tris.Add(B); Tris.Add(C);
		Tris.Add(B); Tris.Add(D); Tris.Add(C);
	}
	UProceduralMeshComponent* M = RouteMeshes[EventIdx];
	M->ClearAllMeshSections();
	M->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Track.M_Track"));
	if (Mat)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, this);
		const FLinearColor Tints[3] = { FLinearColor(0.82f, 0.64f, 0.42f), FLinearColor(0.31f, 0.31f, 0.30f), FLinearColor(0.78f, 0.85f, 0.95f) };
		MID->SetVectorParameterValue(TEXT("Tint"), Tints[FMath::Clamp(EventIdx, 0, 2)]);
		M->SetMaterial(0, MID);
		RouteMIDs.Add(MID);
	}
}

void AFuelWorld::BuildLighting()
{
	FPostProcessSettings& S = PostProcess->Settings;
	S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.2f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.4f;
	S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.3f;
	S.bOverride_FilmSlope = true; S.FilmSlope = 0.9f;
	S.bOverride_FilmToe = true; S.FilmToe = 0.55f;
	S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(0.97, 0.97, 0.97, 1.0);
	S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.03, 1.03, 1.03, 1.0);
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = 0.10f;
	S.bOverride_MotionBlurMax = true; S.MotionBlurMax = 1.6f;
	S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.3f;
	S.bOverride_WhiteTemp = true; S.WhiteTemp = 6250.f;
	S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.0f;
}

void AFuelWorld::ShowRoute(int32 EventIdx)
{
	ActiveRouteView = EventIdx;
	for (int32 I = 0; I < RouteMeshes.Num(); ++I)
	{
		if (!RouteMeshes[I]) continue;
		bool bShow = false;
		if (EventIdx == -1) bShow = (I == 0);   // free roam / menu backdrop: show the primary canyon road only
		else if (EventIdx >= 0) bShow = (I == EventIdx);
		RouteMeshes[I]->SetVisibility(bShow);
	}
}

UMaterialInstanceDynamic* AFuelWorld::GetPaletteMID(const FString& InKey, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap)
{
	const FString Key = InKey.ToLower();
	const FString CacheKey = FString::Printf(TEXT("%s|%.2f%.2f%.2f%.2f|%.2f%.2f%.2f|%d"), *Key, RockColor.R, RockColor.G, RockColor.B, RockColor.A, NeonColor.R, NeonColor.G, NeonColor.B, bSnowCap ? 1 : 0);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	if (!ParamMaster) ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	if (!ParamMaster) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ParamMaster, this);
	FLinearColor C(0.3f, 0.28f, 0.24f, 1.f);
	float Metallic = 0.f, Rough = 0.82f, Emissive = 0.f;

	if (Key.Contains(TEXT("neon")) || Key.Contains(TEXT("glow")) || Key.Contains(TEXT("emissive")))
	{
		C = NeonColor; Metallic = 0.1f; Rough = 0.25f; Emissive = 18.f;
	}
	else if (Key.Contains(TEXT("light")))
	{
		C = FLinearColor(1.f, 0.9f, 0.72f); Metallic = 0.f; Rough = 0.22f; Emissive = 11.f;
	}
	else if (Key.Contains(TEXT("rockcap")) || Key.Contains(TEXT("snow")))
	{
		C = bSnowCap ? FLinearColor(0.80f, 0.86f, 0.95f) : RockColor; Metallic = 0.f; Rough = bSnowCap ? 0.72f : 0.88f;
	}
	else if (Key.Contains(TEXT("rock")))
	{
		C = RockColor; Metallic = 0.f; Rough = 0.88f;
	}
	else if (Key.Contains(TEXT("foliage")) || Key.Contains(TEXT("leaf")) || Key.Contains(TEXT("pine")))
	{
		C = bSnowCap ? FLinearColor(0.28f, 0.4f, 0.43f) : FLinearColor(0.028f, 0.125f, 0.04f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("cactus")) || Key.Contains(TEXT("scrub")) || Key.Contains(TEXT("plant")))
	{
		C = FLinearColor(0.075f, 0.22f, 0.065f); Metallic = 0.f; Rough = 0.78f;
	}
	else if (Key.Contains(TEXT("trunk")) || Key.Contains(TEXT("wood")))
	{
		C = FLinearColor(0.115f, 0.058f, 0.025f); Metallic = 0.f; Rough = 0.86f;
	}
	else if (Key.Contains(TEXT("rust")))
	{
		C = FLinearColor(0.275f, 0.068f, 0.018f); Metallic = 0.55f; Rough = 0.68f;
	}
	else if (Key.Contains(TEXT("metal")) || Key.Contains(TEXT("steel")) || Key.Contains(TEXT("iron")))
	{
		C = FLinearColor(0.065f, 0.075f, 0.085f); Metallic = 0.9f; Rough = 0.38f;
	}
	else if (Key.Contains(TEXT("concrete")) || Key.Contains(TEXT("cement")))
	{
		C = FLinearColor(0.33f, 0.31f, 0.27f); Metallic = 0.f; Rough = 0.9f;
	}
	else if (Key.Contains(TEXT("white")))
	{
		C = FLinearColor(0.82f, 0.82f, 0.78f); Metallic = 0.1f; Rough = 0.42f;
	}
	else if (Key.Contains(TEXT("glass")) || Key.Contains(TEXT("solar")))
	{
		C = FLinearColor(0.015f, 0.035f, 0.07f); Metallic = 0.85f; Rough = 0.12f;
	}
	else if (Key.Contains(TEXT("yellow")))
	{
		C = FLinearColor(0.86f, 0.56f, 0.02f); Metallic = 0.25f; Rough = 0.42f;
	}
	else if (Key.Contains(TEXT("fabric")) || Key.Contains(TEXT("tarp")))
	{
		C = FLinearColor(NeonColor.R * 0.55f + 0.12f, NeonColor.G * 0.45f + 0.02f, NeonColor.B * 0.4f + 0.01f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("tire")) || Key.Contains(TEXT("rubber")))
	{
		C = FLinearColor(0.015f, 0.015f, 0.017f); Metallic = 0.f; Rough = 0.9f;
	}
	else if (Key.Contains(TEXT("cable")))
	{
		C = FLinearColor(0.03f, 0.03f, 0.035f); Metallic = 0.4f; Rough = 0.6f;
	}

	MID->SetVectorParameterValue(TEXT("BaseColor"), C);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
	MID->SetVectorParameterValue(TEXT("EmissiveColor"), C);
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), Emissive);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	return MID;
}

void AFuelWorld::ApplyPalette(UStaticMeshComponent* Comp, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap)
{
	if (!Comp) return;
	TArray<FName> Slots = Comp->GetMaterialSlotNames();
	if (Slots.Num() == 0)
	{
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(TEXT("Rock"), RockColor, NeonColor, bSnowCap)) Comp->SetMaterial(0, MID);
		return;
	}
	for (int32 I = 0; I < Slots.Num(); ++I)
	{
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(FuelWorldLocal::SlotKey(Slots[I]), RockColor, NeonColor, bSnowCap))
		{
			Comp->SetMaterial(I, MID);
		}
	}
}

UStaticMeshComponent* AFuelWorld::SpawnPropAt(const FString& AssetPath, const FVector& PosCm, const FRotator& Rot, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap)
{
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *AssetPath);
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing prop mesh: %s"), *AssetPath);
		return nullptr;
	}
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None);
	C->SetStaticMesh(SM);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCastShadow(true);
	AddInstanceComponent(C);
	C->SetupAttachment(SceneRoot);
	C->RegisterComponent();
	C->SetWorldLocationAndRotation(PosCm, Rot);
	C->SetWorldScale3D(FVector(Scale));
	ApplyPalette(C, RockColor, NeonColor, bSnowCap);
	PropComponents.Add(C);
	return C;
}

UStaticMeshComponent* AFuelWorld::SpawnProp(const FString& AssetPath, const FVector& PosCm, float YawDeg, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bOnGround, float ExtraYaw, bool bSnowCap)
{
	const FVector P(PosCm.X, PosCm.Y, bOnGround ? FFuelTerrain::HeightCm(PosCm.X, PosCm.Y) + PosCm.Z : PosCm.Z);
	return SpawnPropAt(AssetPath, P, FRotator(0.f, YawDeg + ExtraYaw, 0.f), Scale, RockColor, NeonColor, bSnowCap);
}

void AFuelWorld::BuildProps()
{
	using namespace FuelWorldLocal;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	const FLinearColor Cyan(0.1f, 0.65f, 1.0f, 1.f);
	const FLinearColor Red(1.0f, 0.05f, 0.02f, 1.f);

	const FVector H0 = FFuelTracks::ControlPosCm(0, 0);
	const FVector D0 = FFuelTracks::ControlDir(0, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	const float Yaw0 = FMath::RadiansToDegrees(FMath::Atan2(D0.Y, D0.X));

	// Festival hub / start-finish gantry
	SpawnPropAt(Path(TEXT("SM_StartGate")), H0, FRotator(0.f, Yaw0, 0.f), 1.0f, DarkRock, OrangeNeon, false);

	// Hero showcase backdrop: a huge FUEL billboard and a refuel outpost behind the display pad.
	const FVector HeroPos = H0 + R0 * 2700.f + D0 * 150.f;
	const FVector BillboardPos = H0 + R0 * 6100.f + D0 * 750.f;
	{
		FVector F = (H0 - BillboardPos).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F.Y, F.X));
		SpawnProp(Path(TEXT("SM_Billboard_01")), BillboardPos, Yaw, 1.08f, SandRock, OrangeNeon, true);
	}
	{
		const FVector StationPos = H0 + R0 * 4500.f - D0 * 3700.f;
		FVector F = (H0 - StationPos).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F.Y, F.X));
		SpawnProp(Path(TEXT("SM_Refuel")), StationPos, Yaw, 1.05f, SandRock, OrangeNeon, true);
	}
	// Cargo containers and concrete barriers around camp
	SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 3900.f - D0 * 1100.f, Yaw0 + 200.f, 1.0f, SandRock, OrangeNeon);
	SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 4220.f - D0 * 1250.f, Yaw0 + 245.f, 1.0f, SandRock, Cyan);
	SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 1250.f - D0 * 2700.f, Yaw0 + 120.f, 1.0f, SandRock, Red);
	for (int32 I = 0; I < 6; ++I)
	{
		const float Side = (I < 3) ? -1.f : 1.f;
		const int32 K = I % 3;
		const FVector P = H0 + D0 * (900.f + K * 850.f) + R0 * (Side * 1250.f);
		SpawnProp(Path(TEXT("SM_Container")), P, Yaw0 + 90.f + K * 12.f, 0.28f, SandRock, (I & 1) ? Cyan : OrangeNeon);
	}

	// World landmarks
	SpawnProp(Path(TEXT("SM_Arch_01")), FVector(-59000.f, -23000.f, 0.f), 38.f, 2.5f, RedRock, OrangeNeon, true);
	SpawnProp(Path(TEXT("SM_Arch_01")), FVector(43000.f, -61000.f, 0.f), -25.f, 2.15f, SandRock, OrangeNeon, true);
	SpawnProp(Path(TEXT("SM_RadioTower")), FVector(-33000.f, 98000.f, 0.f), 15.f, 1.65f, AlpineRock, Red, true, 0.f, true);
	SpawnProp(Path(TEXT("SM_Observatory")), FVector(52000.f, 85000.f, 0.f), 205.f, 1.35f, AlpineRockSnow, Cyan, true, 0.f, true);
	SpawnProp(Path(TEXT("SM_RadioTower")), FVector(69500.f, 25500.f, 0.f), -40.f, 1.05f, DarkRock, Red, true, 0.f, false);

	// Wind turbines along ridges
	const FVector2D Turbines[] = { {-690, 300}, {-730, -40}, {620, 900}, {680, 150}, {-100, -680}, {-610, 470} };
	for (int32 I = 0; I < 6; ++I)
	{
		const bool bAlpine = Turbines[I].Y > 360.f;
		SpawnProp(Path(TEXT("SM_WindTurbine")), FVector(Turbines[I].X * 100.f, Turbines[I].Y * 100.f, 0.f), 20.f + I * 57.f, bAlpine ? 1.35f : 1.15f, bAlpine ? AlpineRock : SandRock, Cyan, true, 0.f, bAlpine);
	}

	// Trackside billboards, facing approaching racers
	auto TrackBillboard = [&](int32 EventIdx, int32 Ctrl, float SideMeters, const TCHAR* Mesh, float Scale, const FLinearColor& Rock)
	{
		const FVector CP = FFuelTracks::ControlPosCm(EventIdx, Ctrl);
		const FVector D = FFuelTracks::ControlDir(EventIdx, Ctrl);
		const FVector Rt(-D.Y, D.X, 0.f);
		const FVector P = CP + Rt * (SideMeters * 100.f) - D * 3500.f;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(-D.Y, -D.X));
		SpawnProp(Path(Mesh), P, Yaw, Scale, Rock, OrangeNeon, true);
	};
	TrackBillboard(0, 3, 32.f, TEXT("SM_Billboard_02"), 0.95f, RedRock);
	TrackBillboard(0, 7, -31.f, TEXT("SM_Billboard_03"), 0.95f, RedRock);
	TrackBillboard(1, 4, 33.f, TEXT("SM_Billboard_02"), 0.95f, DarkRock);
	TrackBillboard(1, 7, -30.f, TEXT("SM_Billboard_01"), 0.95f, DarkRock);
	TrackBillboard(2, 3, 31.f, TEXT("SM_Billboard_03"), 0.95f, AlpineRock);
	TrackBillboard(2, 8, -30.f, TEXT("SM_Billboard_02"), 0.95f, AlpineRock);

	// Checkpoint pylons
	if (UStaticMesh* PylonMesh = LoadObject<UStaticMesh>(nullptr, *Path(TEXT("SM_FlarePylon"))))
	{
		GatePylonL->SetStaticMesh(PylonMesh);
		GatePylonR->SetStaticMesh(PylonMesh);
		ApplyPalette(GatePylonL, SandRock, OrangeNeon, false);
		ApplyPalette(GatePylonR, SandRock, OrangeNeon, false);
		GatePylonL->SetWorldScale3D(FVector(1.25f));
		GatePylonR->SetWorldScale3D(FVector(1.25f));
	}
	GatePylonL->SetVisibility(false);
	GatePylonR->SetVisibility(false);
}

void AFuelWorld::BuildCaches()
{
	const FVector2D CacheMeters[] = {
		{35, -52}, {112, -148}, {-590, -230}, {-640, 50}, {-438, -528}, {430, -612},
		{-60, -760}, {512, 360}, {700, 240}, {345, 700}, {520, 850}, {-330, 980}
	};
	CachePositions.Reset();
	CacheCollected.Reset();
	CacheComponents.Reset();
	const FString CachePath = TEXT("/Game/FuelRace/Meshes/SM_FuelCache.SM_FuelCache");
	for (int32 I = 0; I < UE_ARRAY_COUNT(CacheMeters); ++I)
	{
		const FVector P(CacheMeters[I].X * 100.f, CacheMeters[I].Y * 100.f, FFuelTerrain::HeightCm(CacheMeters[I].X * 100.f, CacheMeters[I].Y * 100.f));
		CachePositions.Add(P);
		CacheCollected.Add(false);
		UStaticMeshComponent* C = SpawnPropAt(CachePath, P, FRotator(0.f, 25.f + I * 31.f, 0.f), 1.55f, FuelWorldLocal::SandRock, FuelWorldLocal::OrangeNeon, false);
		if (C) { C->SetVisibility(false); CacheComponents.Add(C); }
	}
}

UInstancedStaticMeshComponent* AFuelWorld::MakeScatterISM(const FString& MeshPath, const FString& MatKey, const FLinearColor& RockColor, bool bSnowCap, const FLinearColor& FoliageColor)
{
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *MeshPath);
	if (!SM) return nullptr;
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// Single-slot rocks can skip the slot-name dance and take the exact rock material.
	if (MatKey == TEXT("Rock"))
	{
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(TEXT("Rock"), RockColor, FuelWorldLocal::OrangeNeon, bSnowCap))
		{
			const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
			for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
		}
	}
	else
	{
		ApplyPalette(ISM, RockColor, FuelWorldLocal::OrangeNeon, bSnowCap);
	}
	ScatterISMs.Add(ISM);
	return ISM;
}

void AFuelWorld::ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance)
{
	if (!ISM) return;
	FRandomStream R(Seed);
	TArray<FTransform> Xf;
	Xf.Reserve(Count);
	int32 Tries = 0;
	const FVector2D Center(0.f, -2000.f);
	while (Xf.Num() < Count && Tries < Count * 40)
	{
		++Tries;
		const float Ang = R.FRandRange(0.f, 2.f * PI);
		const float DistM = FMath::Sqrt(R.FRandRange(MinDistM * MinDistM, MaxDistM * MaxDistM));
		const float X = Center.X + FMath::Cos(Ang) * DistM * 100.f;
		const float Y = Center.Y + FMath::Sin(Ang) * DistM * 100.f;
		if (FMath::Abs(X) > 107000.f || FMath::Abs(Y) > 107000.f) continue;
		const EFuelBiome B = FFuelTerrain::BiomeAt(X, Y);
		if (!FuelWorldLocal::BiomeInMask(B, BiomeMask)) continue;
		// Keep clearings free of oversized scatter around the hub.
		if (FVector2D::Distance(FVector2D(X, Y), Center) < 19000.f) continue;
		if (FuelWorldLocal::DistToTracksCm(X, Y) < MinTrackDistance) continue;
		const float Ground = FFuelTerrain::HeightCm(X, Y);
		const float Scale = R.FRandRange(MinScale, MaxScale) * FMath::Lerp(1.f, 0.55f, FMath::Sqrt(R.FRand()));
		const float Yaw = R.FRandRange(0.f, 360.f);
		const float Sink = (B == EFuelBiome::Alpine ? 18.f : 12.f) * Scale;
		Xf.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, Y, Ground - Sink), FVector(Scale, Scale, Scale * R.FRandRange(0.88f, 1.12f))));
	}
	if (Xf.Num() > 0) ISM->AddInstances(Xf, false, true, false);
}

void AFuelWorld::BuildScatter()
{
	using namespace FuelWorldLocal;
	auto MP = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };

	// Sandstone ki
	for (int32 K = 1; K <= 3; ++K)
	{
		const FString P = MP(*FString::Printf(TEXT("SM_Rock_0%d"), K));
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), SandRock, false), 42, 90.f, 1000.f, 1.3f, 5.4f, 1, 100 + K, 2800.f);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), RedRock, false), 30, 160.f, 980.f, 1.8f, 6.2f, 2, 200 + K, 3200.f);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), DarkRock, false), 27, 120.f, 950.f, 1.4f, 5.2f, 4, 300 + K, 3000.f);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), AlpineRockSnow, true), 25, 140.f, 1040.f, 1.6f, 5.8f, 8, 400 + K, 3200.f);
	}
	// Hero boulders 04 / 05
	const FString GiantA = MP(TEXT("SM_Rock_04"));
	const FString GiantB = MP(TEXT("SM_Rock_05"));
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), SandRock, false), 7, 340.f, 1000.f, 7.f, 15.f, 1, 501, 9500.f);
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), RedRock, false), 6, 280.f, 980.f, 7.f, 16.f, 2, 502, 10000.f);
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), DarkRock, false), 5, 300.f, 920.f, 7.f, 14.f, 4, 503, 10000.f);
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), AlpineRockSnow, true), 6, 260.f, 1000.f, 8.f, 17.f, 8, 504, 10500.f);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), SandRock, false), 6, 360.f, 1000.f, 7.f, 15.f, 1, 511, 9500.f);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), RedRock, false), 6, 260.f, 980.f, 8.f, 17.f, 2, 512, 10000.f);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), DarkRock, false), 5, 280.f, 920.f, 7.f, 15.f, 4, 513, 10000.f);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), AlpineRock, true), 7, 260.f, 1000.f, 8.f, 18.f, 8, 514, 10500.f);

	// Vegetation and desert details
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Cactus")), TEXT("Plant"), SandRock, false), 95, 80.f, 1000.f, 0.8f, 1.9f, 1, 601, 2300.f);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Pine")), TEXT("Plant"), AlpineRock, true), 160, 130.f, 1030.f, 0.85f, 1.9f, 8, 602, 2600.f);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_DeadTree")), TEXT("Plant"), RedRock, false), 42, 100.f, 1000.f, 0.8f, 1.7f, 6, 603, 2500.f);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_DeadTree")), TEXT("Plant"), SandRock, false), 28, 90.f, 1000.f, 0.7f, 1.4f, 1, 604, 2500.f);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Scrub")), TEXT("Plant"), SandRock, false), 170, 60.f, 1000.f, 0.7f, 1.5f, 3, 605, 1700.f);
}

void AFuelWorld::BuildWeatherFX()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	auto MakePartMID = [this](const FLinearColor& Color, float Opacity)
	{
		if (!ParticleMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(ParticleMaster, this);
		M->SetVectorParameterValue(TEXT("BaseColor"), Color);
		M->SetScalarParameterValue(TEXT("Opacity"), Opacity);
		ParticleMIDs.Add(M);
		return M;
	};
	auto MakeISM = [this](const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count)
	{
		if (!Mesh) return static_cast<UInstancedStaticMeshComponent*>(nullptr);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Mesh);
		if (Mat) ISM->SetMaterial(0, Mat);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), Count);
		ISM->AddInstances(Init, false, true, false);
		ISM->SetVisibility(false);
		return ISM;
	};

	UMaterialInstanceDynamic* RainMID = MakePartMID(FLinearColor(0.55f, 0.70f, 0.92f), 0.52f);
	UMaterialInstanceDynamic* SnowMID = MakePartMID(FLinearColor(0.90f, 0.95f, 1.0f), 0.92f);
	UMaterialInstanceDynamic* SandMID = MakePartMID(FLinearColor(0.64f, 0.41f, 0.22f), 0.22f);
	RainISM = MakeISM(TEXT("RainISM"), Cube, RainMID, 650);
	SnowISM = MakeISM(TEXT("SnowISM"), Sphere, SnowMID, 520);
	DustISM = MakeISM(TEXT("DustISM"), Sphere, SandMID, 420);
	// Avoid stretched shadows/normals from cube default material: we only need unlit particle master.

	FRandomStream R(9127);
	RainParts.SetNum(650);
	for (FParticle& P : RainParts)
	{
		P.Pos = FVector(R.FRandRange(-3800.f, 3800.f), R.FRandRange(-3800.f, 3800.f), R.FRandRange(-1800.f, 1800.f));
		P.Seed = R.FRandRange(0.f, 1.f); P.Phase = R.FRandRange(0.f, 6.28f); P.Size = R.FRandRange(0.8f, 1.5f); P.Vel = FVector::ZeroVector;
	}
	SnowParts.SetNum(520);
	for (FParticle& P : SnowParts)
	{
		P.Pos = FVector(R.FRandRange(-3000.f, 3000.f), R.FRandRange(-3000.f, 3000.f), R.FRandRange(-1600.f, 1600.f));
		P.Seed = R.FRandRange(0.f, 1.f); P.Phase = R.FRandRange(0.f, 6.28f); P.Size = R.FRandRange(0.065f, 0.14f); P.Vel = FVector::ZeroVector;
	}
	SandParts.SetNum(420);
	for (FParticle& P : SandParts)
	{
		P.Pos = FVector(R.FRandRange(-3800.f, 3800.f), R.FRandRange(-3800.f, 3800.f), R.FRandRange(-900.f, 900.f));
		P.Seed = R.FRandRange(0.f, 1.f); P.Phase = R.FRandRange(0.f, 6.28f); P.Size = R.FRandRange(0.5f, 1.4f); P.Vel = FVector::ZeroVector;
	}
	RainTransforms.SetNum(650); SnowTransforms.SetNum(520); SandTransforms.SetNum(420);
	for (int32 I = 0; I < 650; ++I) RainTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < 520; ++I) SnowTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < 420; ++I) SandTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
}

void AFuelWorld::BuildPuffPools()
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	auto MakeMID = [this](const FLinearColor& C, float Op)
	{
		if (!ParticleMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(ParticleMaster, this);
		M->SetVectorParameterValue(TEXT("BaseColor"), C);
		M->SetScalarParameterValue(TEXT("Opacity"), Op);
		ParticleMIDs.Add(M);
		return M;
	};
	auto MakePoolISM = [this, Sphere](const TCHAR* Name, UMaterialInterface* Mat, int32 Count)
	{
		if (!Sphere) return static_cast<UInstancedStaticMeshComponent*>(nullptr);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Sphere);
		if (Mat) ISM->SetMaterial(0, Mat);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), Count);
		ISM->AddInstances(Init, false, true, false);
		return ISM;
	};

	const int32 DustCount = 128, FlareCount = 144;
	DustPuffISM = MakePoolISM(TEXT("DustPuffISM"), MakeMID(FLinearColor(0.58f, 0.43f, 0.29f), 0.27f), DustCount);
	FlarePuffISM = MakePoolISM(TEXT("FlarePuffISM"), MakeMID(FLinearColor(1.0f, 0.235f, 0.03f), 0.46f), FlareCount);
	DustPool.SetNum(DustCount); FlarePool.SetNum(FlareCount);
	DustPoolTransforms.SetNum(DustCount); FlarePoolTransforms.SetNum(FlareCount);
	for (int32 I = 0; I < DustCount; ++I) DustPoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < FlareCount; ++I) FlarePoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
}

AFuelWorld::FWeatherParams AFuelWorld::MakeWeatherParams(EFuelWeather W) const
{
	FWeatherParams P;
	switch (W)
	{
	case EFuelWeather::Clear:
		P.SunIntensity = 7.6f; P.SunColor = FLinearColor(1.f, 0.91f, 0.80f); P.SunPitch = -33.f; P.SunYaw = -52.f;
		P.SkyIntensity = 1.2f; P.SkyColor = FLinearColor(0.78f, 0.87f, 1.f);
		P.FogDensity = 0.0065f; P.FogColor = FLinearColor(0.60f, 0.62f, 0.66f); P.FogFalloff = 0.2f;
		P.MieScale = 0.5f; P.RayleighScale = 1.35f; P.ExposureBias = 0.2f; P.HeadlightFactor = 0.f; P.Grip = 1.f;
		P.WindX = 80.f; P.WindY = 40.f;
		break;
	case EFuelWeather::Sandstorm:
		P.SunIntensity = 4.6f; P.SunColor = FLinearColor(1.f, 0.55f, 0.28f); P.SunPitch = -34.f; P.SunYaw = -45.f;
		P.SkyIntensity = 1.0f; P.SkyColor = FLinearColor(1.f, 0.72f, 0.45f);
		P.FogDensity = 0.115f; P.FogColor = FLinearColor(0.74f, 0.40f, 0.18f); P.FogFalloff = 0.065f;
		P.MieScale = 5.5f; P.RayleighScale = 1.1f; P.ExposureBias = 0.55f; P.HeadlightFactor = 0.85f; P.Grip = 0.92f;
		P.WindX = 2200.f; P.WindY = 650.f;
		break;
	case EFuelWeather::Thunder:
		P.SunIntensity = 1.5f; P.SunColor = FLinearColor(0.55f, 0.68f, 0.95f); P.SunPitch = -52.f; P.SunYaw = -35.f;
		P.SkyIntensity = 0.85f; P.SkyColor = FLinearColor(0.45f, 0.55f, 0.75f);
		P.FogDensity = 0.042f; P.FogColor = FLinearColor(0.115f, 0.145f, 0.185f); P.FogFalloff = 0.12f;
		P.MieScale = 2.8f; P.RayleighScale = 0.7f; P.ExposureBias = 0.65f; P.HeadlightFactor = 1.0f; P.Grip = 0.82f;
		P.WindX = 500.f; P.WindY = 220.f;
		break;
	case EFuelWeather::Blizzard:
		P.SunIntensity = 2.4f; P.SunColor = FLinearColor(0.78f, 0.88f, 1.f); P.SunPitch = -33.f; P.SunYaw = 25.f;
		P.SkyIntensity = 1.75f; P.SkyColor = FLinearColor(0.78f, 0.86f, 1.f);
		P.FogDensity = 0.09f; P.FogColor = FLinearColor(0.66f, 0.77f, 0.9f); P.FogFalloff = 0.075f;
		P.MieScale = 3.6f; P.RayleighScale = 1.2f; P.ExposureBias = 0.7f; P.HeadlightFactor = 1.0f; P.Grip = 0.72f;
		P.WindX = -850.f; P.WindY = 450.f;
		break;
	}
	return P;
}

void AFuelWorld::SetWeather(EFuelWeather InWeather, bool bInstant)
{
	TargetWeather = InWeather;
	TgtParams = MakeWeatherParams(InWeather);
	if (bInstant)
	{
		CurParams = TgtParams;
		CurFogDensity = TgtParams.FogDensity;
		CurHeadlightFactor = TgtParams.HeadlightFactor;
		CurGrip = TgtParams.Grip;
		CurWindX = TgtParams.WindX;
		CurWindY = TgtParams.WindY;
		if (SkyLight) SkyLight->RecaptureSky();
	}
	LightningTimer = 2.2f;
	FlashTimer = 0.f;
	FlashIntensity = 0.f;
	if (RainISM) RainISM->SetVisibility(InWeather == EFuelWeather::Thunder);
	if (SnowISM) SnowISM->SetVisibility(InWeather == EFuelWeather::Blizzard);
	if (DustISM) DustISM->SetVisibility(InWeather == EFuelWeather::Sandstorm);
	UpdateWeatherVisuals(0.f);
}

void AFuelWorld::UpdateWeatherVisuals(float Dt)
{
	const float A = Dt > 0.f ? 1.f - FMath::Exp(-2.4f * Dt) : 1.f;
	CurParams.SunIntensity = FMath::Lerp(CurParams.SunIntensity, TgtParams.SunIntensity, A);
	CurParams.SunColor = FMath::Lerp(CurParams.SunColor, TgtParams.SunColor, A);
	CurParams.SunPitch = FMath::Lerp(CurParams.SunPitch, TgtParams.SunPitch, A);
	CurParams.SunYaw = FMath::Lerp(CurParams.SunYaw, TgtParams.SunYaw, A);
	CurParams.SkyIntensity = FMath::Lerp(CurParams.SkyIntensity, TgtParams.SkyIntensity, A);
	CurParams.SkyColor = FMath::Lerp(CurParams.SkyColor, TgtParams.SkyColor, A);
	CurParams.FogDensity = FMath::Lerp(CurParams.FogDensity, TgtParams.FogDensity, A);
	CurParams.FogColor = FMath::Lerp(CurParams.FogColor, TgtParams.FogColor, A);
	CurParams.FogFalloff = FMath::Lerp(CurParams.FogFalloff, TgtParams.FogFalloff, A);
	CurParams.MieScale = FMath::Lerp(CurParams.MieScale, TgtParams.MieScale, A);
	CurParams.RayleighScale = FMath::Lerp(CurParams.RayleighScale, TgtParams.RayleighScale, A);
	CurParams.ExposureBias = FMath::Lerp(CurParams.ExposureBias, TgtParams.ExposureBias, A);
	CurParams.HeadlightFactor = FMath::Lerp(CurParams.HeadlightFactor, TgtParams.HeadlightFactor, A);
	CurParams.Grip = FMath::Lerp(CurParams.Grip, TgtParams.Grip, A);
	CurParams.WindX = FMath::Lerp(CurParams.WindX, TgtParams.WindX, A);
	CurParams.WindY = FMath::Lerp(CurParams.WindY, TgtParams.WindY, A);

	CurFogDensity = CurParams.FogDensity;
	CurHeadlightFactor = CurParams.HeadlightFactor;
	CurGrip = CurParams.Grip;
	CurWindX = CurParams.WindX;
	CurWindY = CurParams.WindY;

	float Flash = 0.f;
	if (TargetWeather == EFuelWeather::Thunder && Dt > 0.f)
	{
		LightningTimer -= Dt;
		if (LightningTimer <= 0.f)
		{
			LightningTimer = FMath::FRandRange(3.0f, 7.5f);
			FlashTimer = 0.24f;
			FlashIntensity = FMath::FRandRange(9.f, 22.f);
			if (ThunderSound) UGameplayStatics::PlaySound2D(this, ThunderSound, 0.6f);
		}
	}
	if (FlashTimer > 0.f)
	{
		FlashTimer = FMath::Max(0.f, FlashTimer - Dt);
		Flash = FlashIntensity * FMath::Clamp(FlashTimer / 0.24f, 0.f, 1.f);
	}

	if (SunLight)
	{
		SunLight->SetIntensity(CurParams.SunIntensity + Flash);
		SunLight->SetLightColor(FMath::Lerp(CurParams.SunColor, FLinearColor(0.78f, 0.86f, 1.0f), FMath::Clamp(Flash / 24.f, 0.f, 0.8f)), false);
		SunLight->SetWorldRotation(FRotator(CurParams.SunPitch, CurParams.SunYaw, 0.f));
	}
	if (SkyLight)
	{
		SkyLight->SetIntensity(CurParams.SkyIntensity + Flash * 0.06f);
		SkyLight->SetLightColor(CurParams.SkyColor);
	}
	if (SkyAtmosphere)
	{
		SkyAtmosphere->SetMieScatteringScale(CurParams.MieScale);
		SkyAtmosphere->SetRayleighScatteringScale(CurParams.RayleighScale);
	}
	if (HeightFog)
	{
		HeightFog->SetFogDensity(CurParams.FogDensity);
		HeightFog->SetFogHeightFalloff(CurParams.FogFalloff);
		HeightFog->SetFogInscatteringColor(FMath::Lerp(CurParams.FogColor, FLinearColor(0.62f, 0.7f, 0.84f), FMath::Clamp(Flash / 30.f, 0.f, 0.7f)));
		HeightFog->SetVolumetricFogExtinctionScale(FMath::Clamp(0.8f + CurParams.FogDensity * 8.f, 0.8f, 2.4f));
	}
	if (PostProcess)
	{
		FPostProcessSettings& S = PostProcess->Settings;
		S.AutoExposureBias = CurParams.ExposureBias;
		S.VignetteIntensity = (TargetWeather == EFuelWeather::Clear) ? 0.34f : 0.45f;
	}
}

void AFuelWorld::UpdateParticles(float Dt)
{
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	FVector CamPos = LastCamPos;
	if (PCM) CamPos = PCM->GetCameraLocation();
	else if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) CamPos = Pawn->GetActorLocation() + FVector(0.f, 0.f, 400.f);
	LastCamPos = CamPos;
	if (Dt <= 0.f) return;
	ParticleTime += Dt;
	const float T = ParticleTime;
	const FVector Wind(CurWindX, CurWindY, 0.f);

	auto Wrap = [&CamPos](FVector& P, const FVector& Half, const FVector& CenterOffset)
	{
		const FVector C = CamPos + CenterOffset;
		FVector O = P - C;
		if (O.X > Half.X) O.X -= Half.X * 2.f; else if (O.X < -Half.X) O.X += Half.X * 2.f;
		if (O.Y > Half.Y) O.Y -= Half.Y * 2.f; else if (O.Y < -Half.Y) O.Y += Half.Y * 2.f;
		if (O.Z > Half.Z) O.Z -= Half.Z * 2.f; else if (O.Z < -Half.Z) O.Z += Half.Z * 2.f;
		P = C + O;
	};

	if (TargetWeather == EFuelWeather::Thunder && RainISM && RainParts.Num() == 650)
	{
		for (int32 I = 0; I < 650; ++I)
		{
			FParticle& P = RainParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-1600.f, 1800.f));
			P.Vel = FVector(Wind.X * 0.25f, Wind.Y * 0.25f, -FMath::Lerp(2700.f, 3900.f, P.Seed));
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3800.f, 3800.f, 1800.f), FVector(0.f, 0.f, 250.f));
			const FVector Dir = P.Vel.GetSafeNormal();
			const FQuat Rot = FRotationMatrix::MakeFromZ(Dir).ToQuat();
			RainTransforms[I] = FTransform(Rot, P.Pos, FVector(0.018f, 0.018f, 0.8f * P.Size));
		}
		RainISM->BatchUpdateInstancesTransforms(0, RainTransforms, true, true, true);
	}

	if (TargetWeather == EFuelWeather::Blizzard && SnowISM && SnowParts.Num() == 520)
	{
		for (int32 I = 0; I < 520; ++I)
		{
			FParticle& P = SnowParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-1400.f, 1600.f));
			const float S = FMath::Sin(T * 1.7f + P.Phase);
			const float C = FMath::Cos(T * 1.3f + P.Phase * 1.3f);
			P.Vel = FVector(CurWindX * 0.42f + S * 55.f, CurWindY * 0.42f + C * 55.f, -FMath::Lerp(230.f, 420.f, P.Seed));
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3000.f, 3000.f, 1550.f), FVector(0.f, 0.f, 200.f));
			const float Sc = P.Size * (0.8f + 0.3f * S);
			SnowTransforms[I] = FTransform(FRotator(0.f, T * 40.f + P.Phase * 57.f, 0.f), P.Pos, FVector(Sc, Sc, Sc));
		}
		SnowISM->BatchUpdateInstancesTransforms(0, SnowTransforms, true, true, true);
	}

	if (TargetWeather == EFuelWeather::Sandstorm && DustISM && SandParts.Num() == 420)
	{
		for (int32 I = 0; I < 420; ++I)
		{
			FParticle& P = SandParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-700.f, 900.f));
			const float S = FMath::Sin(T * 2.2f + P.Phase);
			const float C = FMath::Cos(T * 1.7f + P.Phase * 0.7f);
			P.Vel = FVector(CurWindX * (1.15f + P.Seed * 0.5f) + S * 90.f, CurWindY * (1.15f + P.Seed * 0.5f) + C * 110.f, S * 35.f + 25.f);
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3800.f, 3800.f, 900.f), FVector(0.f, 0.f, 120.f));
			SandTransforms[I] = FTransform(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(CurWindY, CurWindX)) + P.Phase * 30.f, 0.f), P.Pos, FVector(1.1f + P.Size, 0.45f + P.Size * 0.25f, 0.26f + P.Size * 0.16f));
		}
		DustISM->BatchUpdateInstancesTransforms(0, SandTransforms, true, true, true);
	}
}

void AFuelWorld::SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (DustPool.Num() == 0) return;
	FPuff& P = DustPool[DustCursor % DustPool.Num()];
	DustCursor = (DustCursor + 1) % DustPool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

void AFuelWorld::SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (FlarePool.Num() == 0) return;
	FPuff& P = FlarePool[FlareCursor % FlarePool.Num()];
	FlareCursor = (FlareCursor + 1) % FlarePool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

void AFuelWorld::SpawnBurst(const FVector& Pos, int32 Count, float Scale)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const float Ang = FMath::FRandRange(0.f, 2.f * PI);
		const float Spd = FMath::FRandRange(180.f, 620.f) * Scale;
		const FVector V(FMath::Cos(Ang) * Spd, FMath::Sin(Ang) * Spd, FMath::FRandRange(260.f, 700.f) * Scale);
		SpawnFlarePuff(Pos + FVector(FMath::FRandRange(-120.f, 120.f), FMath::FRandRange(-120.f, 120.f), 60.f), V, FMath::FRandRange(1.2f, 2.3f), 90.f * Scale, 300.f * Scale);
	}
}

void AFuelWorld::UpdatePuffPool(TArray<FPuff>& Pool, UInstancedStaticMeshComponent* ISM, float Dt)
{
	if (!ISM || Pool.Num() == 0) return;
	TArray<FTransform>& Xf = (&Pool == &DustPool) ? DustPoolTransforms : FlarePoolTransforms;
	for (int32 I = 0; I < Pool.Num(); ++I)
	{
		FPuff& P = Pool[I];
		if (!P.bActive)
		{
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			P.bActive = false;
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		P.Pos += P.Vel * Dt;
		P.Vel *= FMath::Exp(-1.15f * Dt);
		P.Vel.Z += 40.f * Dt;
		const float T = P.Age / P.Life;
		const float Size = FMath::Lerp(P.StartSize, P.EndSize, FMath::Sqrt(T));
		const float Fade = (T > 0.72f) ? FMath::Max(0.02f, 1.f - (T - 0.72f) / 0.28f) : 1.f;
		const float S = (Size / 100.f) * Fade;
		Xf[I] = FTransform(FQuat::Identity, P.Pos, FVector(S, S, S * 0.82f));
	}
	ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}

void AFuelWorld::SetFlarePositions(const TArray<FVector>& Positions)
{
	FlarePositions = Positions;
	bFlareActive = Positions.Num() > 0;
}

void AFuelWorld::SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	const FVector CP = FFuelTracks::ControlPosCm(EventIdx, ControlIdx);
	const FVector D = FFuelTracks::ControlDir(EventIdx, ControlIdx);
	const FVector Rt(-D.Y, D.X, 0.f);
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
	const bool bGateShow = bVisible && ControlIdx != 0;
	if (GatePylonL && GatePylonR)
	{
		GatePylonL->SetWorldLocationAndRotation(CP - Rt * 1650.f, FRotator(0.f, Yaw, 0.f));
		GatePylonR->SetWorldLocationAndRotation(CP + Rt * 1650.f, FRotator(0.f, Yaw, 0.f));
		GatePylonL->SetVisibility(bGateShow);
		GatePylonR->SetVisibility(bGateShow);
	}
	if (bVisible)
	{
		SetFlarePositions({ CP + FVector(0.f, 0.f, 40.f) });
	}
	else
	{
		SetFlarePositions({});
	}
}

void AFuelWorld::SetCachesVisible(bool bVisible)
{
	for (int32 I = 0; I < CacheComponents.Num(); ++I)
	{
		if (CacheComponents[I]) CacheComponents[I]->SetVisibility(bVisible && !(CacheCollected.IsValidIndex(I) && CacheCollected[I]));
	}
}

void AFuelWorld::CollectCache(int32 Index)
{
	if (CacheCollected.IsValidIndex(Index))
	{
		CacheCollected[Index] = true;
		if (CacheComponents.IsValidIndex(Index) && CacheComponents[Index]) CacheComponents[Index]->SetVisibility(false);
	}
}

void AFuelWorld::SetCacheCollectedMask(int32 Mask)
{
	for (int32 I = 0; I < CacheCollected.Num(); ++I) CacheCollected[I] = (Mask & (1 << I)) != 0;
}

void AFuelWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bWeatherBuilt) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	UpdateWeatherVisuals(Dt);
	UpdateParticles(Dt);

	// Flare smoke columns at the active checkpoint(s)
	if (bFlareActive && FlarePositions.Num() > 0)
	{
		FlareAccum += Dt;
		int32 Guard = 0;
		while (FlareAccum >= 0.05f && Guard < 4)
		{
			FlareAccum -= 0.05f;
			++Guard;
			for (const FVector& P : FlarePositions)
			{
				const FVector Off(FMath::FRandRange(-95.f, 95.f), FMath::FRandRange(-95.f, 95.f), 0.f);
				const FVector V(FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(780.f, 1150.f));
				SpawnFlarePuff(P + Off, V, 2.6f, 135.f, 430.f);
			}
		}
	}
	UpdatePuffPool(DustPool, DustPuffISM, Dt);
	UpdatePuffPool(FlarePool, FlarePuffISM, Dt);
}