// P19 wheel roostertail: the particles a rally car throws backwards off its rear wheels on loose ground.
//
// Three pooled layers share one emitter selection (AFuelWorld::UpdateWheelDustTrails):
//   1) soft dust plume   — existing M_SoftPuffBall spheres (FuelWorldParticles.cpp, DustPool)
//   2) gravel chunks     — real rock meshes (SM_Grit_01..04, ~200-tri decimations of the scanned Poly Haven stones
//                          already shipped with the project) with the scanned PBR sets (T_FH_*_diff / _N / _arm via
//                          M_SinaiGround). Ballistic flight: gravity + air drag, ground contact via the terrain
//                          height field, 2 tumbling bounces with restitution + friction, impact dust puff, fade-out.
//   3) sand grain streaks — hundreds of short-lived camera-facing streak quads aligned with their velocity
//                          (M_SandTwister / T_TwisterPuff, tinted by the sun colour + day factor), which read as
//                          motion-blurred sand grains fountaining out of the tyre.
//
// All pools are instanced static meshes (one draw call each) created once in BuildWheelSprayPools(); zero
// UObject churn per particle. Everything is world-space cm like the rest of AFuelWorld.

#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace FuelSprayLocal
{
	// Four gravel variants: SM_Grit_01..04 (pivot = bbox centre, real chunk size 3-10 cm at scale 1).
	const TCHAR* const GritMeshPaths[4] = {
		TEXT("/Game/FuelRace/Meshes/SM_Grit_01.SM_Grit_01"),
		TEXT("/Game/FuelRace/Meshes/SM_Grit_02.SM_Grit_02"),
		TEXT("/Game/FuelRace/Meshes/SM_Grit_03.SM_Grit_03"),
		TEXT("/Game/FuelRace/Meshes/SM_Grit_04.SM_Grit_04"),
	};
	// Scanned PBR set per variant (albedo + _N + _arm are read by the M_SinaiGround MID).
	const TCHAR* const GritTexNames[4] = {
		TEXT("T_FH_Stone01_diff"), TEXT("T_FH_Rock09_diff"), TEXT("T_FH_Rock07_diff"), TEXT("T_FH_Stone01_diff"),
	};
	// Pool slots per variant (total 512 chunk slots; ~200 tris each -> cheap).
	const int32 GritCounts[4] = { 152, 128, 128, 104 };
	// Mean half-extent of each mesh at scale 1 (cm): contact radius so a tumbling chunk never sinks in the sand.
	const float GritRadiusCm[4] = { 3.0f, 1.7f, 3.4f, 2.5f };
	// Sand-grain streak slots (2-tri planes).
	const int32 GrainCount = 1200;
	const float HiddenZ = -50000.f;
}

// ---------------------------------------------------------------------------------------------------------
// Pool construction (called at the end of AFuelWorld::BuildPuffPools)
// ---------------------------------------------------------------------------------------------------------
void AFuelWorld::BuildWheelSprayPools()
{
	using namespace FuelSprayLocal;
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* StreakMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* StreakTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* FallbackStone = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_FH_Stone01.SM_FH_Stone01"), nullptr, LOAD_NoWarn | LOAD_Quiet);

	auto LoadTex = [](const FString& N) -> UTexture*
	{
		return LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
	};

	GritISMs.Reset(); GritMIDs.Reset(); GritPools.Reset(); GritXfs.Reset(); GritCursor.Reset();
	const FTransform Hidden(FVector(0.f, 0.f, HiddenZ));
	for (int32 Vari = 0; Vari < 4; ++Vari)
	{
		const int32 Count = GritCounts[Vari];
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, GritMeshPaths[Vari], nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) Mesh = FallbackStone;
		UInstancedStaticMeshComponent* ISM = nullptr;
		UMaterialInstanceDynamic* MID = nullptr;
		if (Mesh)
		{
			ISM = NewObject<UInstancedStaticMeshComponent>(this, *FString::Printf(TEXT("WheelGritISM%d"), Vari));
			AddInstanceComponent(ISM);
			ISM->SetupAttachment(SceneRoot);
			ISM->RegisterComponent();
			ISM->SetStaticMesh(Mesh);
			ISM->SetMobility(EComponentMobility::Movable);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetGenerateOverlapEvents(false);
			ISM->SetCastShadow(true); // sun-lit tumbling chunks throwing tiny shadows = the realism cue
			ISM->SetReceivesDecals(false);
			ISM->bAffectDistanceFieldLighting = false;
			ISM->SetBoundsScale(600.f);
			if (GroundMaster)
			{
				MID = UMaterialInstanceDynamic::Create(GroundMaster, this);
				const FString TexName = GritTexNames[Vari];
				UTexture* Tex = LoadTex(TexName);
				if (!Tex) Tex = LoadTex(TEXT("T_PH_Rubble"));
				UTexture* Nrm = LoadTex(TexName + TEXT("_N"));
				UTexture* Arm = LoadTex(TexName + TEXT("_arm"));
				if (Tex) MID->SetTextureParameterValue(TEXT("Tex"), Tex);
				if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
				if (Arm) MID->SetTextureParameterValue(TEXT("RoughTex"), Arm);
				MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.98f, 0.88f, 0.74f, 1.f));
				MID->SetScalarParameterValue(TEXT("UVScale"), 1.35f);
				ISM->SetMaterial(0, MID);
				GritMIDs.Add(MID);
			}
			TArray<FTransform> Init;
			Init.Init(Hidden, Count);
			ISM->AddInstances(Init, false, true, false);
			ISM->UpdateBounds();
		}
		GritISMs.Add(ISM);
		GritPools.AddDefaulted();
		GritPools.Last().SetNum(Count);
		GritXfs.AddDefaulted();
		GritXfs.Last().Init(Hidden, Count);
		GritCursor.Add(0);
	}

	// Sand-grain streak pool: engine plane + M_SandTwister (Tex * BaseColor emissive, Tex.A * Opacity * Gain opacity).
	GrainISM = nullptr; GrainMID = nullptr;
	GrainPool.Reset(); GrainXfs.Reset(); GrainCursor = 0;
	if (Plane && StreakMaster)
	{
		GrainISM = NewObject<UInstancedStaticMeshComponent>(this, TEXT("WheelGrainISM"));
		AddInstanceComponent(GrainISM);
		GrainISM->SetupAttachment(SceneRoot);
		GrainISM->RegisterComponent();
		GrainISM->SetStaticMesh(Plane);
		GrainISM->SetMobility(EComponentMobility::Movable);
		GrainISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GrainISM->SetGenerateOverlapEvents(false);
		GrainISM->SetCastShadow(false);
		GrainISM->SetReceivesDecals(false);
		GrainISM->bAffectDistanceFieldLighting = false;
		GrainISM->SetBoundsScale(600.f);
		GrainMID = UMaterialInstanceDynamic::Create(StreakMaster, this);
		if (StreakTex) GrainMID->SetTextureParameterValue(TEXT("Tex"), StreakTex);
		GrainMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.80f, 0.62f, 0.36f, 1.f));
		GrainMID->SetScalarParameterValue(TEXT("Opacity"), 0.62f);
		GrainMID->SetScalarParameterValue(TEXT("Gain"), 1.0f);
		GrainISM->SetMaterial(0, GrainMID);
		TArray<FTransform> Init;
		Init.Init(Hidden, GrainCount);
		GrainISM->AddInstances(Init, false, true, false);
		GrainISM->UpdateBounds();
	}
	GrainPool.SetNum(GrainCount);
	GrainXfs.Init(Hidden, GrainCount);
	WheelGritAccum = 0.f; WheelGrainAccum = 0.f; WheelGritWheel = 0; WheelGrainWheel = 0; GritDustCooldown = 0.f;

	UE_LOG(LogTemp, Display, TEXT("[FR-SPRAY] pools: gritISMs=%d gritSlots=%d grainISM=%d grainSlots=%d"),
		GritISMs.Num(), GritCounts[0] + GritCounts[1] + GritCounts[2] + GritCounts[3], GrainISM ? 1 : 0, GrainPool.Num());
}

// ---------------------------------------------------------------------------------------------------------
// Emission (called from UpdateWheelDustTrails for each pooled emitter tick)
// ---------------------------------------------------------------------------------------------------------
void AFuelWorld::EmitWheelGrit(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF)
{
	using namespace FuelSprayLocal;
	if (!V || GritPools.Num() == 0) return;
	const FVector C = V->GetWheelContactWorld(Wheel); // world cm, on the ground under the tyre
	const FVector Vcm = V->GetVelocityM() * 100.f;    // cm/s
	const FVector Fwd = V->GetForward2D();
	const FVector Right = V->GetRight2D();
	const float Thr = FMath::Clamp(V->ThrottleSmoothed, 0.f, 1.f);
	const float PowF = FMath::Clamp(Thr + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);

	// Variant pick: medium river stones dominate, the long shard + small pebbles fill the rest.
	const float R = FMath::FRand();
	const int32 Vari = (R < 0.30f) ? 0 : (R < 0.58f) ? 1 : (R < 0.82f) ? 2 : 3;
	if (!GritPools.IsValidIndex(Vari) || GritPools[Vari].Num() == 0) return;
	const int32 Slot = GritCursor[Vari];
	GritCursor[Vari] = (Slot + 1) % GritPools[Vari].Num();
	FSprayGrit& G = GritPools[Vari][Slot];

	// Chunk size: mesh at 1.0 is the real scanned stone (3..10.5 cm); a long tail of bigger fist-sized chunks sells the
	// roostertail from the chase camera.
	const float Base = FMath::Lerp(0.80f, 1.55f, FMath::Pow(FMath::FRand(), 1.50f)) * (0.84f + 0.30f * SizeK) * (0.85f + 0.35f * PowF);
	const FVector Sc(Base * FMath::FRandRange(0.86f, 1.14f), Base * FMath::FRandRange(0.86f, 1.14f), Base * FMath::FRandRange(0.82f, 1.18f));
	const float Radius = GritRadiusCm[Vari] * Base * 0.92f;

	// Launch: a tyre rolling over a stone squeezes it backwards and lifts it. It keeps a share of the car's velocity
	// (inertia), gets kicked up + rearwards inside a ±(24°+14°) fan, with a sideways scatter that grows in a slide.
	const float Yaw = FMath::FRandRange(-1.f, 1.f) * FMath::DegreesToRadians(24.f + 14.f * SlipF);
	const FVector Back = (-Fwd * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw)).GetSafeNormal();
	const float BackSpd = FMath::FRandRange(300.f, 800.f) * (0.72f + 0.45f * SpeedF + 0.34f * PowF);
	const float UpSpd = FMath::FRandRange(300.f, 760.f) * (0.70f + 0.45f * SpeedF + 0.25f * SlipF);

	G.Pos = C - Fwd * FMath::FRandRange(8.f, 38.f) + Right * FMath::FRandRange(-15.f, 15.f) + FVector(0.f, 0.f, Radius + 2.f);
	G.Vel = Vcm * FMath::FRandRange(0.12f, 0.42f) + Back * BackSpd + Right * FMath::FRandRange(-150.f, 150.f);
	G.Vel.Z = UpSpd;
	G.Scale = Sc;
	G.Radius = Radius;
	G.Variant = (uint8)Vari;
	G.Age = 0.f;
	G.Life = FMath::FRandRange(1.15f, 2.05f);
	G.Bounces = 0;
	G.GroundZ = C.Z;
	G.AngAxis = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.6f, 0.6f)).GetSafeNormal();
	if (G.AngAxis.IsNearlyZero()) G.AngAxis = FVector::UpVector;
	G.AngSpeed = FMath::FRandRange(8.f, 24.f) * (0.6f + 0.55f * FMath::Min(1.f, BackSpd / 600.f));
	G.Rot = FQuat(FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)).GetSafeNormal(), FMath::FRandRange(0.f, 2.f * PI));
	G.bActive = true;
}

void AFuelWorld::EmitWheelGrain(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF)
{
	using namespace FuelSprayLocal;
	if (!V || GrainPool.Num() == 0 || GrainXfs.Num() != GrainPool.Num()) return;
	const int32 Slot = GrainCursor;
	GrainCursor = (Slot + 1) % GrainPool.Num();
	FSprayGrain& G = GrainPool[Slot];

	const FVector C = V->GetWheelContactWorld(Wheel);
	const FVector Vcm = V->GetVelocityM() * 100.f;
	const FVector Fwd = V->GetForward2D();
	const FVector Right = V->GetRight2D();
	const float Thr = FMath::Clamp(V->ThrottleSmoothed, 0.f, 1.f);
	const float PowF = FMath::Clamp(Thr + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);

	// Slower + lighter than gravel -> wider fan, higher share of the car's velocity, short life (0.16..0.42 s).
	// Pass 2: narrower fan + longer life so the grains trail backwards like a spray sheet instead of a dandelion burst.
	const float Yaw = FMath::FRandRange(-1.f, 1.f) * FMath::DegreesToRadians(15.f + 11.f * SlipF);
	const FVector Back = (-Fwd * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw)).GetSafeNormal();
	const float BackSpd = FMath::FRandRange(360.f, 1150.f) * (0.68f + 0.50f * SpeedF + 0.35f * PowF) * (0.85f + 0.30f * SizeK);
	const float UpSpd = FMath::FRandRange(230.f, 820.f) * (0.70f + 0.45f * SpeedF);

	G.Pos = C - Fwd * FMath::FRandRange(8.f, 32.f) + FVector(FMath::FRandRange(-16.f, 16.f), FMath::FRandRange(-16.f, 16.f), FMath::FRandRange(4.f, 24.f));
	G.Vel = Vcm * FMath::FRandRange(0.15f, 0.50f) + Back * BackSpd + Right * FMath::FRandRange(-120.f, 120.f);
	G.Vel.Z = UpSpd;
	G.Age = 0.f;
	G.Life = FMath::FRandRange(0.16f, 0.42f) * (0.85f + 0.40f * SizeK);
	const float Spd = G.Vel.Size();
	G.Len = FMath::Clamp(Spd * FMath::FRandRange(0.012f, 0.023f), 12.f, 88.f);
	G.Wid = FMath::FRandRange(1.8f, 4.2f) * (0.8f + 0.4f * SizeK);
	G.Seed = FMath::FRand();
	G.bActive = true;
}

// ---------------------------------------------------------------------------------------------------------
// Simulation + ISM upload (called every frame from AFuelWorld::Tick right after UpdateWheelDustTrails)
// ---------------------------------------------------------------------------------------------------------
void AFuelWorld::UpdateWheelSpray(float Dt)
{
	using namespace FuelSprayLocal;
	if (Dt <= 0.f) return;
	const FVector Cam = LastCamPos;

	// ---- sun / clock driven tint so the spray obeys the 24h cycle (no self-glowing grains or dust at night) ----
	if (GrainMID)
	{
		const float DayL = FMath::Lerp(0.10f, 1.0f, CurDayFactor);
		const float StormL = FMath::Clamp(1.10f - 0.32f * CurCloudStorm, 0.60f, 1.10f);
		// M_SandTwister is unlit, so the emissive must sit ABOVE the sun-lit sand luminance to read as bright grains.
		// Pass 2: 1.45/1.12/0.72 clipped to white after tone-mapping (looked like white feathers) -> warm sand-gold
		// 1.02/0.80/0.50, still brighter than the ground but unmistakably sand-coloured.
		const FLinearColor Warm(1.04f, 0.82f, 0.52f);
		const FLinearColor SunTint = FMath::Lerp(FLinearColor::White, CurSunColor, 0.45f);
		// P26: in sandstorm / heavy cloud the streak brightness drops with the storm so grains stay sand-coloured
		// instead of reading as white dashes against the orange haze.
		const float L = DayL * StormL * FMath::Clamp(1.f - 0.52f * CurCloudStorm, 0.35f, 1.f);
		GrainMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(Warm.R * SunTint.R * L, Warm.G * SunTint.G * L, Warm.B * SunTint.B * L, 1.f));
		GrainMID->SetScalarParameterValue(TEXT("Opacity"), FMath::Lerp(0.34f, 0.70f, CurDayFactor));
	}
	if (DustPuffMID)
	{
		// P26 ("烟尘是白色的且贴图不正确，应根据当前地面的贴图颜色动态调整"): the plume now takes the colour of the ground
		// under the chase camera (FFuelTerrain::ColorAt) — sand reads sandy, gravel grey, canyon soil reddish — lifted
		// toward sun-lit powder by mixing 35 % warm white and normalising luminance so dust stays brighter than the
		// surface it was kicked from. Night / storm dimming still applies through CurDayFactor / CurCloudStorm.
		const FLinearColor G = FFuelTerrain::ColorAt(LastCamPos.X, LastCamPos.Y);
		const float Lum = FMath::Max(0.06f, 0.30f * G.R + 0.59f * G.G + 0.11f * G.B);
		const float Lift = FMath::Clamp(0.84f / FMath::Max(Lum, 0.22f), 0.55f, 1.9f); // bounded: never blows out to white
		const FLinearColor Mix = FMath::Lerp(G, FLinearColor(1.0f, 0.92f, 0.80f), 0.26f) * Lift;
		const float L = FMath::Lerp(0.30f, 1.05f, CurDayFactor) * FMath::Clamp(1.06f - 0.30f * CurCloudStorm, 0.55f, 1.06f);
		DustPuffMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(Mix.R * L, Mix.G * L, Mix.B * L, 1.f));
	}
	GritDustCooldown = FMath::Max(0.f, GritDustCooldown - Dt);

	// ---- gravel chunks: gravity + drag, terrain contact, 2 tumbling bounces, settle, fade ----
	for (int32 Vari = 0; Vari < GritPools.Num(); ++Vari)
	{
		TArray<FSprayGrit>& Pool = GritPools[Vari];
		if (Pool.Num() == 0 || !GritXfs.IsValidIndex(Vari)) continue;
		TArray<FTransform>& Xf = GritXfs[Vari];
		bool bAny = false;
		for (int32 I = 0; I < Pool.Num(); ++I)
		{
			FSprayGrit& G = Pool[I];
			if (!G.bActive) continue; // slot stays parked at -50000 (hidden)
			bAny = true;
			G.Age += Dt;
			if (G.Age >= G.Life)
			{
				G.bActive = false;
				Xf[I] = FTransform(FVector(0.f, 0.f, HiddenZ));
				continue;
			}
			G.Vel.Z -= 980.f * Dt;
			G.Vel *= FMath::Exp(-0.30f * Dt); // air drag
			G.Pos += G.Vel * Dt;

			const float Gz = FFuelTerrain::HeightCm(G.Pos.X, G.Pos.Y);
			const float Floor = Gz + G.Radius;
			if (G.Pos.Z <= Floor)
			{
				G.Pos.Z = Floor;
				const float Vz = -G.Vel.Z; // downward impact speed
				const float Horiz2 = G.Vel.X * G.Vel.X + G.Vel.Y * G.Vel.Y;
				if (Vz > 85.f && G.Bounces < 2 && Horiz2 > 900.f)
				{
					// bounce: restitution 0.30..0.44, planar friction x0.52, fresh random tumble
					G.Vel.Z = Vz * FMath::FRandRange(0.30f, 0.44f);
					G.Vel.X *= 0.52f; G.Vel.Y *= 0.52f;
					++G.Bounces;
					G.AngSpeed = FMath::FRandRange(7.f, 18.f);
					G.AngAxis = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.5f, 0.5f)).GetSafeNormal();
					if (G.AngAxis.IsNearlyZero()) G.AngAxis = FVector::UpVector;
					// impact puff (rate-limited + distance-gated so bounces never starve the wheel plume budget)
					if (GritDustCooldown <= 0.f && FVector::DistSquared(G.Pos, Cam) < FMath::Square(3800.f))
					{
						GritDustCooldown = 0.045f;
						const float PS = FMath::Clamp(G.Radius * 7.f, 14.f, 44.f);
						SpawnDustPuff(G.Pos + FVector(0.f, 0.f, PS * 0.39f),
							FVector(G.Vel.X * 0.18f, G.Vel.Y * 0.18f, FMath::FRandRange(35.f, 90.f)),
							FMath::FRandRange(0.55f, 0.95f), PS, PS * FMath::FRandRange(3.2f, 4.6f));
					}
				}
				else
				{
					// settled: slide to rest, spin down
					G.Vel.Z = 0.f;
					const float Fr = FMath::Exp(-5.5f * Dt);
					G.Vel.X *= Fr; G.Vel.Y *= Fr;
					G.AngSpeed *= FMath::Exp(-4.0f * Dt);
				}
			}
			if (G.AngSpeed > 0.001f)
			{
				G.Rot = FQuat(G.AngAxis, G.AngSpeed * Dt) * G.Rot;
				G.Rot.Normalize();
			}
			// shrink away over the last 0.25 s so a dying chunk never pops out
			const float Fade = FMath::Clamp((G.Life - G.Age) / 0.25f, 0.f, 1.f);
			Xf[I] = FTransform(G.Rot, G.Pos, G.Scale * Fade);
		}
		if (UInstancedStaticMeshComponent* ISM = GritISMs.IsValidIndex(Vari) ? GritISMs[Vari].Get() : nullptr)
		{
			ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
			if (bAny) ISM->UpdateBounds();
		}
	}

	// ---- sand grain streaks: light gravity + strong drag, camera-facing quads aligned with velocity ----
	if (GrainISM && GrainPool.Num() > 0 && GrainXfs.Num() == GrainPool.Num())
	{
		bool bAny = false;
		for (int32 I = 0; I < GrainPool.Num(); ++I)
		{
			FSprayGrain& S = GrainPool[I];
			if (!S.bActive) continue;
			bAny = true;
			S.Age += Dt;
			if (S.Age >= S.Life)
			{
				S.bActive = false;
				GrainXfs[I] = FTransform(FVector(0.f, 0.f, HiddenZ));
				continue;
			}
			S.Vel.Z -= 980.f * 0.55f * Dt;
			S.Vel *= FMath::Exp(-1.45f * Dt);
			S.Pos += S.Vel * Dt;
			const float T = FMath::Clamp(S.Age / S.Life, 0.f, 1.f);
			const float Env = FMath::Sqrt(FMath::Sin(PI * T)); // pop-in / pop-out envelope
			const float CamDist = FVector::Dist(S.Pos, Cam);
			const float NearFade = FMath::Clamp((CamDist - 55.f) / 140.f, 0.f, 1.f);
			const FVector ToCam = (Cam - S.Pos).GetSafeNormal();
			FVector Long = S.Vel - ToCam * FVector::DotProduct(S.Vel, ToCam);
			if (!Long.Normalize())
			{
				Long = FVector::CrossProduct(ToCam, FVector::UpVector).GetSafeNormal();
				if (Long.IsNearlyZero()) Long = FVector::ForwardVector;
			}
			const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
			const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(S.Pos, 1.f));
			FTransform Xf(M);
			const float Sc = Env * NearFade;
			Xf.SetScale3D(FVector(S.Len / 100.f * Sc, S.Wid / 100.f * Sc, 1.f));
			GrainXfs[I] = Xf;
		}
		GrainISM->BatchUpdateInstancesTransforms(0, GrainXfs, true, true, true);
		if (bAny) GrainISM->UpdateBounds();
	}
}