// P26: uprootable streamed scatter trees + pebbles flicked sideways when cornering.
// Kept in its own translation unit so the collision resolver (FuelWorldCollision.cpp) stays readable.
#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelPrimeMap.h"
#include "FuelVehicle.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "FuelWorldInternal.h"

// =================================================================================================
// Trees
// =================================================================================================
int32 AFuelWorld::RegisterScatterTree(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& Xf, float HeightCm)
{
	int32 Idx = -1;
	for (int32 I = 0; I < TreeKnocks.Num(); ++I)
	{
		if (!TreeKnocks[I].bActive && !TreeKnocks[I].bSettled && TreeKnocks[I].ISM == nullptr) { Idx = I; break; }
	}
	if (Idx < 0)
	{
		if (TreeKnocks.Num() >= 512) return -1;
		Idx = TreeKnocks.AddDefaulted();
	}
	FFuelTreeKnock& K = TreeKnocks[Idx];
	K.ISM = ISM;
	K.InstanceIdx = InstanceIdx;
	K.ColliderIdx = -1;
	K.RestXf = Xf;
	K.Pivot = Xf.GetLocation();
	K.LinVel = FVector::ZeroVector;
	K.HeightCm = FMath::Max(HeightCm, 200.f);
	K.Tilt = 0.f;
	K.TiltRate = 0.f;
	K.TiltAxis = FVector::RightVector;
	K.FallDir = FVector::ForwardVector;
	const FVector P = Xf.GetLocation();
	K.GroundZ = FFuelTerrain::IsSinaiX(P.X) ? FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) : FFuelTerrain::HeightCm(P.X, P.Y);
	K.bActive = false;
	K.bSettled = false;
	return Idx;
}

bool AFuelWorld::TryKnockTree(int32 TreeIdx, const FVector& Normal, float ImpactMps, const FVector& VehicleVelCmS, const FVector& HitPosCm)
{
	if (!TreeKnocks.IsValidIndex(TreeIdx)) return false;
	FFuelTreeKnock& K = TreeKnocks[TreeIdx];
	if (K.bActive || K.bSettled || !K.ISM) return false;
	const float Hm = FMath::Max(K.HeightCm, 300.f) * 0.01f;
	// break threshold scales with the tree's bulk: a 6 m shrub goes down at ~8 m/s, a 40 m giant needs ~26 m/s
	const float NeedMps = FMath::Clamp(5.f + Hm * 0.50f, 6.f, 28.f);
	if (ImpactMps < NeedMps) return false;

	K.bActive = true;
	if (Colliders.IsValidIndex(K.ColliderIdx))
	{
		Colliders[K.ColliderIdx].bEnabled = false;
		Colliders[K.ColliderIdx].TreeIdx = -1;
	}
	// fall direction = horizontal car velocity (the tree is pushed the way the car was going); push-out normal as fallback
	FVector Dir(VehicleVelCmS.X, VehicleVelCmS.Y, 0.f);
	if (Dir.SizeSquared() < 80.f * 80.f) Dir = FVector(Normal.X, Normal.Y, 0.f);
	Dir = Dir.GetSafeNormal();
	if (Dir.IsNearlyZero()) Dir = FVector(1.f, 0.f, 0.f);
	K.FallDir = Dir;
	K.TiltAxis = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
	K.Tilt = 0.f;
	// angular rate = tip speed / height: the top of the tree leaves at ~1.2x the impact speed, capped for very tall trunks
	K.TiltRate = FMath::Clamp((ImpactMps * 100.f) / FMath::Max(K.HeightCm, 500.f) * 1.2f, 0.40f, 4.5f);
	// the trunk is dragged with the hit and kicked up; heavy tall trees barely leave the ground, shrubs fly
	const float Hop = FMath::Clamp(FMath::Sqrt(ImpactMps) * 70.f, 120.f, 520.f) * FMath::Clamp(14.f / Hm, 0.22f, 1.f);
	K.LinVel = VehicleVelCmS * 0.35f + FVector(0.f, 0.f, Hop);
	K.GroundZ = FFuelTerrain::IsSinaiX(K.Pivot.X) ? FFuelTerrain::SinaiMeshHeightCm(K.Pivot.X, K.Pivot.Y) : FFuelTerrain::HeightCm(K.Pivot.X, K.Pivot.Y);

	// a burst of dust + bark at the impact point sells the break
	for (int32 I = 0; I < 4; ++I)
	{
		SpawnDustPuff(HitPosCm + FVector(FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(10.f, 90.f)),
			Dir * FMath::FRandRange(120.f, 380.f) + FVector(0.f, 0.f, FMath::FRandRange(120.f, 320.f)), FMath::FRandRange(0.7f, 1.3f), 40.f, FMath::FRandRange(210.f, 340.f));
	}
	UE_LOG(LogTemp, Display, TEXT("[P26QA] TreeUprooted idx=%d H=%.1fm need=%.1f impact=%.1f tiltRate=%.2f pos=(%.0f,%.0f)"), TreeIdx, Hm, NeedMps, ImpactMps, K.TiltRate, K.Pivot.X, K.Pivot.Y);
	return true;
}

void AFuelWorld::UpdateTreeKnocks(float Dt)
{
	if (TreeKnocks.Num() == 0 || Dt <= 0.f) return;
	const float G = 981.f;
	for (FFuelTreeKnock& K : TreeKnocks)
	{
		if (!K.bActive && !K.bSettled) continue;
		if (K.bSettled) continue;
		if (!K.ISM || !K.ISM->IsValidInstance(K.InstanceIdx))
		{
			K.bActive = false; K.ISM = nullptr;
			continue;
		}
		// topple: a falling trunk starts slow and accelerates once it passes the balance point (sin of the tilt)
		K.TiltRate += (G / FMath::Max(K.HeightCm, 300.f)) * 1.35f * FMath::Sin(K.Tilt) * Dt;
		K.Tilt += K.TiltRate * Dt;
		if (K.Tilt >= PI * 0.5f) { K.Tilt = PI * 0.5f; }
		else if (K.Tilt < 0.f) { K.Tilt = 0.f; if (K.TiltRate < 0.f) K.TiltRate = 0.f; }

		// trunk base: dragged, airborne (gravity), lands on the terrain
		K.Pivot += K.LinVel * Dt;
		K.LinVel.Z -= G * Dt;
		const float Drag = FMath::Exp(-1.15f * Dt);
		K.LinVel.X *= Drag; K.LinVel.Y *= Drag;
		const float X = K.Pivot.X, Y = K.Pivot.Y;
		K.GroundZ = FFuelTerrain::IsSinaiX(X) ? FFuelTerrain::SinaiMeshHeightCm(X, Y) : FFuelTerrain::HeightCm(X, Y);
		if (K.Pivot.Z <= K.GroundZ)
		{
			K.Pivot.Z = K.GroundZ;
			if (K.LinVel.Z < -160.f)
			{
				K.LinVel.Z *= -0.28f;
				K.LinVel.X *= 0.55f; K.LinVel.Y *= 0.55f;
				// base thump dust
				for (int32 I = 0; I < 3; ++I)
				{
					SpawnDustPuff(FVector(X + FMath::FRandRange(-70.f, 70.f), Y + FMath::FRandRange(-70.f, 70.f), K.GroundZ + 15.f),
						FVector(FMath::FRandRange(-160.f, 160.f), FMath::FRandRange(-160.f, 160.f), FMath::FRandRange(80.f, 240.f)), FMath::FRandRange(0.6f, 1.1f), 40.f, FMath::FRandRange(180.f, 300.f));
				}
			}
			else if (K.LinVel.Z < 0.f)
			{
				K.LinVel.Z = 0.f;
			}
		}

		// crown hits the ground: one damped bounce, then everything goes still
		if (K.Tilt >= PI * 0.5f - 1e-4f)
		{
			const float BaseSpeed2D = FVector2D(K.LinVel.X, K.LinVel.Y).Size();
			if (K.TiltRate > 0.5f)
			{
				K.TiltRate = -K.TiltRate * 0.20f; // rebound (still nearly flat -> tiny lift, reads as impact)
				K.Tilt = PI * 0.5f - 0.015f;
				for (int32 I = 0; I < 4; ++I)
				{
					SpawnDustPuff(FVector(X + K.FallDir.X * K.HeightCm * 0.55f, Y + K.FallDir.Y * K.HeightCm * 0.55f, K.GroundZ + 40.f) + FVector(FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(0.f, 60.f)),
						FVector(K.FallDir.X * FMath::FRandRange(120.f, 340.f), K.FallDir.Y * FMath::FRandRange(120.f, 340.f), FMath::FRandRange(90.f, 300.f)), FMath::FRandRange(0.8f, 1.4f), 50.f, FMath::FRandRange(240.f, 380.f));
				}
			}
			else
			{
				K.TiltRate = 0.f;
			}
			const bool bBaseDown = K.Pivot.Z <= K.GroundZ + 1.f;
			if (bBaseDown && BaseSpeed2D < 45.f && FMath::Abs(K.TiltRate) < 0.22f)
			{
				K.Tilt = PI * 0.5f;
				K.TiltRate = 0.f;
				K.LinVel = FVector::ZeroVector;
				K.bActive = false;
				K.bSettled = true; // debris stays where it fell until the cell streams out
			}
		}

		const FQuat Q = FQuat(K.TiltAxis, K.Tilt) * K.RestXf.GetRotation();
		K.ISM->UpdateInstanceTransform(K.InstanceIdx, FTransform(Q, K.Pivot, K.RestXf.GetScale3D()), true, true, true);
	}
}

// =================================================================================================
// Pebbles flicked sideways while the car corners
// =================================================================================================
void AFuelWorld::FlingCrushableRock(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& RestXf, float RadiusCm, float HalfHeightCm, const FVector& Vel, const FVector& AngAxis, float AngSpeed)
{
	if (!ISM || FlyingRocks.Num() >= 128) return;
	FFuelFlyingRock* R = nullptr;
	for (FFuelFlyingRock& F : FlyingRocks) { if (!F.bActive) { R = &F; break; } }
	if (!R) R = &FlyingRocks.AddDefaulted_GetRef();
	R->ISM = ISM;
	R->InstanceIdx = InstanceIdx;
	R->RestXf = RestXf;
	R->CenterCm = RestXf.GetLocation() + FVector(0.f, 0.f, HalfHeightCm);
	R->Vel = Vel;
	R->AngAxis = AngAxis.IsNearlyZero() ? FVector::RightVector : AngAxis.GetSafeNormal();
	R->AngSpeed = AngSpeed;
	R->Spin = FQuat::Identity;
	R->RadiusCm = RadiusCm;
	R->HalfHeightCm = HalfHeightCm;
	R->GroundZ = FFuelTerrain::IsSinaiX(R->CenterCm.X) ? FFuelTerrain::SinaiMeshHeightCm(R->CenterCm.X, R->CenterCm.Y) : FFuelTerrain::HeightCm(R->CenterCm.X, R->CenterCm.Y);
	R->Age = 0.f;
	R->Bounces = 0;
	R->bActive = true;
	{
		static int32 FlingsSeen = 0;
		++FlingsSeen;
		if (FlingsSeen <= 2 || (FlingsSeen % 50) == 0) UE_LOG(LogTemp, Display, TEXT("[P26QA] RockFling n=%d R=%.0f vel=(%.0f,%.0f,%.0f)"), FlingsSeen, RadiusCm, Vel.X, Vel.Y, Vel.Z);
	}
}

void AFuelWorld::UpdateFlyingRocks(float Dt)
{
	if (FlyingRocks.Num() == 0 || Dt <= 0.f) return;
	const float G = 981.f;
	for (FFuelFlyingRock& R : FlyingRocks)
	{
		if (!R.bActive) continue;
		if (!R.ISM || !R.ISM->IsValidInstance(R.InstanceIdx)) { R.bActive = false; R.ISM = nullptr; continue; }
		R.Age += Dt;
		R.Vel.Z -= G * Dt;
		R.CenterCm += R.Vel * Dt;
		R.Spin = (FQuat(R.AngAxis, R.AngSpeed * Dt) * R.Spin).GetNormalized();
		const float GZ = (FFuelTerrain::IsSinaiX(R.CenterCm.X) ? FFuelTerrain::SinaiMeshHeightCm(R.CenterCm.X, R.CenterCm.Y) : FFuelTerrain::HeightCm(R.CenterCm.X, R.CenterCm.Y)) + R.HalfHeightCm * 0.85f;
		if (R.CenterCm.Z <= GZ && R.Vel.Z < 0.f)
		{
			R.CenterCm.Z = GZ;
			if (R.Bounces < 1 && R.Vel.Z < -240.f)
			{
				R.Vel.Z *= -0.34f; R.Vel.X *= 0.55f; R.Vel.Y *= 0.55f; R.AngSpeed *= 0.55f;
				++R.Bounces;
			}
			else
			{
				R.Vel = FVector::ZeroVector;
				R.AngSpeed = 0.f;
				R.GroundZ = GZ;
			}
		}
		const FQuat Q = R.Spin * R.RestXf.GetRotation();
		// mesh pivot sits at the instance's base: the pivot trails the geometric centre by half the height along rotated up
		const FVector PivotPos = R.CenterCm - Q.RotateVector(FVector(0.f, 0.f, R.HalfHeightCm));
		R.ISM->UpdateInstanceTransform(R.InstanceIdx, FTransform(Q, PivotPos, R.RestXf.GetScale3D()), true, true, true);
		if (R.Age > 5.f || (R.Vel.IsNearlyZero() && R.AngSpeed < 0.05f && R.Age > 0.5f)) R.bActive = false;
	}
}