#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelPrimeMap.h"
#include "FuelSandstorm.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Sound/SoundBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "FuelWorldInternal.h"


// =================================================================================================
// Scene collision: analytic colliders + knockable small props
// =================================================================================================

int32 AFuelWorld::AddBoxCollider(const FVector& CenterCm, const FVector& HalfExtCm, float YawRad, float ZMinCm, float ZMaxCm, int32 KnockIdx, bool bEnabled)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(HalfExtCm.X, 6.f), FMath::Max(HalfExtCm.Y, 6.f), FMath::Max(HalfExtCm.Z, 6.f));
	C.YawRad = YawRad;
	C.bRound = false;
	C.ZMin = ZMinCm;
	C.ZMax = ZMaxCm;
	C.BoundRadius = FMath::Sqrt(C.HalfExt.X * C.HalfExt.X + C.HalfExt.Y * C.HalfExt.Y);
	C.KnockIdx = KnockIdx;
	C.bEnabled = bEnabled;
	return Colliders.Add(C);
}

int32 AFuelWorld::AddRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 KnockIdx, bool bEnabled)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(RadiusCm, 6.f), FMath::Max(RadiusCm, 6.f), FMath::Max(HalfHeightCm, 6.f));
	C.YawRad = 0.f;
	C.bRound = true;
	C.ZMin = CenterCm.Z - C.HalfExt.Z;
	C.ZMax = CenterCm.Z + C.HalfExt.Z;
	C.BoundRadius = C.HalfExt.X;
	C.KnockIdx = KnockIdx;
	C.bEnabled = bEnabled;
	return Colliders.Add(C);
}

// P24: streamed scatter solid colliders — grab a recycled slot (or grow the array) / give it back to the free list.
int32 AFuelWorld::AcquireDynamicRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 TreeKnockIdx)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(RadiusCm, 6.f), FMath::Max(RadiusCm, 6.f), FMath::Max(HalfHeightCm, 6.f));
	C.YawRad = 0.f;
	C.bRound = true;
	C.ZMin = CenterCm.Z - C.HalfExt.Z;
	C.ZMax = CenterCm.Z + C.HalfExt.Z;
	C.BoundRadius = C.HalfExt.X;
	C.KnockIdx = -1;
	C.TreeIdx = TreeKnockIdx; // P26
	C.bEnabled = true;
	int32 Idx = -1;
	if (DynColliderFreeList.Num() > 0)
	{
		Idx = DynColliderFreeList.Pop(EAllowShrinking::No);
		Colliders[Idx] = C;
	}
	else
	{
		Idx = Colliders.Add(C);
	}
	if (TreeKnockIdx >= 0 && TreeKnocks.IsValidIndex(TreeKnockIdx)) TreeKnocks[TreeKnockIdx].ColliderIdx = Idx;
	return Idx;
}

void AFuelWorld::ReleaseDynamicColliders(const TArray<int32>& Slots)
{
	for (const int32 Idx : Slots)
	{
		if (!Colliders.IsValidIndex(Idx)) continue;
		// P26: an uprooted tree that still references this slot loses its instance with the cell -> retire the record.
		const int32 TreeIdx = Colliders[Idx].TreeIdx;
		if (TreeIdx >= 0 && TreeKnocks.IsValidIndex(TreeIdx))
		{
			TreeKnocks[TreeIdx].ISM = nullptr;
			TreeKnocks[TreeIdx].ColliderIdx = -1;
			TreeKnocks[TreeIdx].bActive = false;
			TreeKnocks[TreeIdx].bSettled = false;
		}
		Colliders[Idx].TreeIdx = -1;
		Colliders[Idx].bEnabled = false;
		DynColliderFreeList.AddUnique(Idx);
	}
}

void AFuelWorld::RegisterPropCollider(UStaticMeshComponent* Comp)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const FVector Center = Xf.TransformPosition(LB.Origin);
	const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
	const float Yaw = FMath::DegreesToRadians(Xf.Rotator().Yaw);
	AddBoxCollider(Center, Half, Yaw, Center.Z - Half.Z, Center.Z + Half.Z);
}

void AFuelWorld::RegisterPropRoundCollider(UStaticMeshComponent* Comp, float RadiusCm)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const FVector Center = Xf.TransformPosition(LB.Origin);
	AddRoundCollider(Center, RadiusCm, LB.BoxExtent.Z * S.Z);
}

void AFuelWorld::RawRegisterKnockable(UInstancedStaticMeshComponent* ISM, UStaticMeshComponent* Comp, int32 InstanceIdx, const FTransform& WorldXf, float MassKg)
{
	UStaticMesh* SM = ISM ? ISM->GetStaticMesh() : (Comp ? Comp->GetStaticMesh() : nullptr);
	if (!SM) return;
	const FBoxSphereBounds LB = SM->GetBounds();
	const FVector S = WorldXf.GetScale3D().GetAbs();
	const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
	FFuelKnockable K;
	K.ISM = ISM;
	K.Comp = Comp;
	K.InstanceIdx = InstanceIdx;
	K.RestXf = WorldXf;
	K.Scale = WorldXf.GetScale3D();
	K.LocalCenterCm = LB.Origin;
	K.HalfExtCm = Half;
	K.RestCenter = WorldXf.TransformPosition(LB.Origin);
	K.RestQ = WorldXf.GetRotation();
	K.CurCenter = K.RestCenter;
	K.CurQ = K.RestQ;
	K.MassKg = MassKg;
	const int32 KnockIdx = Knockables.Add(K);
	const float YawRad = FMath::DegreesToRadians(WorldXf.Rotator().Yaw);
	const int32 ColIdx = AddBoxCollider(K.RestCenter, Half, YawRad, K.RestCenter.Z - Half.Z, K.RestCenter.Z + Half.Z, KnockIdx);
	Knockables[KnockIdx].ColliderIdx = ColIdx;
}

void AFuelWorld::RegisterPropKnockable(UStaticMeshComponent* Comp, float MassKg)
{
	if (!Comp) return;
	RawRegisterKnockable(nullptr, Comp, -1, Comp->GetComponentTransform(), MassKg);
}

void AFuelWorld::RegisterISMColliders(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, bool bRound, float RoundRadiusCm, float RoundFactor)
{
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return;
	const FBoxSphereBounds LB = ISM->GetStaticMesh()->GetBounds();
	for (const FTransform& T : Xf)
	{
		const FVector S = T.GetScale3D().GetAbs();
		const FVector C = T.TransformPosition(LB.Origin);
		if (bRound)
		{
			const float R = RoundRadiusCm > 0.f ? RoundRadiusCm * FMath::Max(S.X, S.Y) : RoundFactor * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
			AddRoundCollider(C, R, LB.BoxExtent.Z * S.Z);
		}
		else
		{
			const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
			const float Yaw = FMath::DegreesToRadians(T.Rotator().Yaw);
			AddBoxCollider(C, Half, Yaw, C.Z - Half.Z, C.Z + Half.Z);
		}
	}
}

void AFuelWorld::RegisterISMKnockables(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float MassKg)
{
	if (!ISM) return;
	for (int32 I = 0; I < Xf.Num(); ++I) RawRegisterKnockable(ISM, nullptr, I, Xf[I], MassKg);
}

void AFuelWorld::RegisterRockISM(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, int32 MaxCirclesPerInstance)
{
	using namespace FuelWorldLocal;
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return;
	UStaticMesh* SM = ISM->GetStaticMesh();
	const FBoxSphereBounds LB = SM->GetBounds();
	const FStaticMeshRenderData* RD = SM->GetRenderData();
	const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
	// Cooked (Shipping) builds strip CPU vertex data unless the static mesh asset has AllowCPUAccess=true: the buffer
	// then still reports NumVertices > 0 while GetVertexData() is null -> VertexPosition() would fault. Require both.
	++DiagRockMeshes;
	DiagRockInstances += Xf.Num();
	DiagRockVerts += PB ? (int32)PB->GetNumVertices() : 0;
	if (PB && !PB->GetVertexData())
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] RockISM %s: CPU vertex data stripped in this build (enable AllowCPUAccess on the mesh asset) - footprint colliders skipped"), *SM->GetName());
		DiagRockNoCpuData += Xf.Num();
		PB = nullptr;
	}
	const float HalfZ = FMath::Max(LB.BoxExtent.Z, 50.f);
	TArray<FFootCircle> Foot;
	int32 Emitted = 0, TotalCircles = 0;
	for (const FTransform& T : Xf)
	{
		RockFootprintCircles(T, LB, PB, MaxCirclesPerInstance, Foot);
		if (Foot.Num() == 0) continue; // fully buried under the carved terrain -> nothing to collide with
		const FVector S = T.GetScale3D().GetAbs();
		const float ScaleXY = FMath::Max(S.X, S.Y);
		++Emitted;
		TotalCircles += Foot.Num();
		for (const FFootCircle& F : Foot)
		{
			AddRoundCollider(T.TransformPosition(FVector(F.X, F.Y, LB.Origin.Z)), F.R * ScaleXY, HalfZ * S.Z);
		}
	}
	DiagRockCircles += TotalCircles;
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RockISM %s: instances=%d emitted=%d totalCircles=%d (mesh half %.0f x %.0f, verts=%u)"),
		*SM->GetName(), Xf.Num(), Emitted, TotalCircles, LB.BoxExtent.X, LB.BoxExtent.Y, PB ? PB->GetNumVertices() : 0u);
}

void AFuelWorld::NudgeRocksClearOfRoute(TArray<FTransform>& Xf, const TCHAR* MeshName, int32 MaxCirclesPerInstance, float LaneClearCm)
{
	using namespace FuelWorldLocal;
	if (Xf.Num() == 0) return;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, MeshPath(MeshName));
	if (!SM) return;
	const FBoxSphereBounds LB = SM->GetBounds();
	const FStaticMeshRenderData* RD = SM->GetRenderData();
	const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
	if (PB && !PB->GetVertexData()) PB = nullptr; // stripped CPU vertex data in cooked builds -> skip nudging (and never dereference)
	const auto& T0 = FFuelTracks::Get(0);
	const int32 NS = T0.Samples.Num();
	if (NS < 2) return;
	TArray<FFootCircle> Foot;
	int32 Moved = 0;
	float MaxPush = 0.f;
	for (FTransform& T : Xf)
	{
		float PushTotal = 0.f;
		for (int32 Iter = 0; Iter < 14; ++Iter)
		{
			RockFootprintCircles(T, LB, PB, MaxCirclesPerInstance, Foot);
			if (Foot.Num() == 0) break;
			const FVector S = T.GetScale3D().GetAbs();
			const float ScaleXY = FMath::Max(S.X, S.Y);
			const FVector O = T.GetLocation();
			float MinGap = 1e9f;
			FVector NearP = T0.Samples[0];
			for (int32 Sg = 0; Sg < NS - 1; ++Sg)
			{
				const FVector& A = T0.Samples[Sg];
				const FVector& B = T0.Samples[Sg + 1];
				const FVector Mid = (A + B) * 0.5f;
				if (FVector::Dist2D(Mid, O) > 9000.f) continue; // route segment too far away to touch this slab
				for (int32 K = 0; K <= 4; ++K)
				{
					const FVector P = FMath::Lerp(A, B, K * 0.25f);
					for (const FFootCircle& F : Foot)
					{
						const FVector C = T.TransformPosition(FVector(F.X, F.Y, LB.Origin.Z));
						const float Gap = FVector::Dist2D(P, C) - F.R * ScaleXY;
						if (Gap < MinGap) { MinGap = Gap; NearP = P; }
					}
				}
			}
			if (MinGap >= LaneClearCm) break;
			FVector Dir(O.X - NearP.X, O.Y - NearP.Y, 0.f);
			if (!Dir.Normalize())
			{
				const int32 NearIdx = FFuelTracks::NearestSampleIndex(0, FVector(NearP.X, NearP.Y, 0.f));
				const int32 J0 = FMath::Max(NearIdx - 1, 0), J1 = FMath::Min(NearIdx + 1, NS - 1);
				const FVector Tan = (T0.Samples[J1] - T0.Samples[J0]).GetSafeNormal2D();
				Dir = FVector(-Tan.Y, Tan.X, 0.f);
			}
			const float Step = FMath::Clamp(LaneClearCm - MinGap + 45.f, 45.f, 700.f);
			T.AddToTranslation(Dir * Step);
			PushTotal += Step;
		}
		if (PushTotal > 0.f)
		{
			++Moved;
			MaxPush = FMath::Max(MaxPush, PushTotal);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RockNudge %s: moved=%d/%d maxPush=%.1fm laneClear=%.0fcm"), MeshName, Moved, Xf.Num(), MaxPush * 0.01f, LaneClearCm);
}

void AFuelWorld::RegisterGantryLegs(UStaticMeshComponent* Comp, float HalfSpanM, float LegHalfXM, float LegHalfYM, float LegHeightM)
{
	if (!Comp) return;
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const float K = (S.X + S.Y + S.Z) / 3.f;
	const float Yaw = FMath::DegreesToRadians(Xf.Rotator().Yaw);
	const float HalfZ = LegHeightM * 50.f * K;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const FVector Local(0.f, Side * HalfSpanM * 100.f * K, HalfZ);
		const FVector W = Xf.TransformPosition(Local);
		AddBoxCollider(W, FVector(LegHalfXM * 100.f * K, LegHalfYM * 100.f * K, HalfZ), Yaw, W.Z - HalfZ, W.Z + HalfZ);
	}
}

void AFuelWorld::RegisterBillboardPosts(UStaticMeshComponent* Comp)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const float K = (S.X + S.Y + S.Z) / 3.f;
	const float HalfZ = LB.BoxExtent.Z * S.Z;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		for (int32 Row = 0; Row < 2; ++Row)
		{
			const float F = Row == 0 ? 0.55f : 0.72f;
			const FVector Local(LB.Origin.X, LB.Origin.Y + Side * LB.BoxExtent.Y * F, 0.f);
			const FVector W = Xf.TransformPosition(Local);
			const float BaseZ = Comp->GetComponentLocation().Z;
			AddRoundCollider(FVector(W.X, W.Y, BaseZ + HalfZ), 44.f * K, HalfZ);
		}
	}
}

void AFuelWorld::ApplyKnockableTransform(FFuelKnockable& K, const FVector& CenterCm, const FQuat& Q)
{
	// The body rotates around its geometric centre; the mesh pivot sits at -LocalCenter from it.
	const FVector Pivot = CenterCm - Q.RotateVector(K.LocalCenterCm * K.Scale);
	const FTransform Xf(Q, Pivot, K.Scale);
	if (K.ISM && K.ISM->IsValidInstance(K.InstanceIdx))
	{
		K.ISM->UpdateInstanceTransform(K.InstanceIdx, Xf, true, true, true);
	}
	else if (K.Comp)
	{
		K.Comp->SetWorldTransform(Xf, false, nullptr, ETeleportType::None);
	}
}

void AFuelWorld::ResetKnockables()
{
	for (FFuelKnockable& K : Knockables)
	{
		K.bActive = false;
		K.bSettled = false;
		K.CurCenter = K.RestCenter;
		K.CurQ = K.RestQ;
		K.LinVel = FVector::ZeroVector;
		K.AngVel = FVector::ZeroVector;
		if (Colliders.IsValidIndex(K.ColliderIdx)) Colliders[K.ColliderIdx].bEnabled = true;
		if (K.ISM && K.ISM->IsValidInstance(K.InstanceIdx)) K.ISM->UpdateInstanceTransform(K.InstanceIdx, K.RestXf, true, true, true);
		else if (K.Comp) K.Comp->SetWorldTransform(K.RestXf, false, nullptr, ETeleportType::None);
	}
}

// =================================================================================================
// P24: crushable scatter batches — grass / gravel / low scrub / small rocks get flattened by the car.
// The scatter is streamed in cells, so each cell's HISM batch registers here and unregisters cleanly when
// the cell is released; a hashed 12 m grid (one TMap bucket per grid cell) keeps the per-step query O(1).
// =================================================================================================

namespace
{
	constexpr float GCrushCellCm = 1200.f;        // uniform grid cell (12 m)
	constexpr int64 GCrushKeyOff = 100000;        // keeps cell coords positive in the packed key
	constexpr int64 GCrushKeyStride = 1 << 20;

	inline int64 CrushCellKey(float Xcm, float Ycm)
	{
		const int64 CX = (int64)FMath::FloorToDouble((double)Xcm / GCrushCellCm) + GCrushKeyOff;
		const int64 CY = (int64)FMath::FloorToDouble((double)Ycm / GCrushCellCm) + GCrushKeyOff;
		return CX * GCrushKeyStride + CY;
	}
}

int32 AFuelWorld::RegisterISMCrushableBatch(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float RadiusFactor, float FlattenZScale, bool bFlingable, int32 InstanceBase, bool bAffectsSuspension)
{
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return 0;
	const FBoxSphereBounds LB = ISM->GetStaticMesh()->GetBounds();
	const int32 BatchId = NextCrushBatchId++;
	FFuelCrushableBatch& B = CrushBatches.Add(BatchId);
	B.ISM = ISM;
	B.RestXf = Xf; // item index inside the batch -> HISM instance B.InstanceBase + item
	B.FlattenZ = FlattenZScale;
	B.bFlingable = bFlingable;
	B.InstanceBase = FMath::Max(0, InstanceBase);
	B.bAffectsSuspension = bAffectsSuspension;
	const int32 N = Xf.Num();
	B.RadiusCm.SetNumUninitialized(N);
	B.HalfHeightCm.SetNumUninitialized(N);
	B.bCrushed.Init(0, N);
	B.GridKeys.Reserve(N);
	for (int32 I = 0; I < N; ++I)
	{
		const FTransform& T = Xf[I];
		const FVector S = T.GetScale3D().GetAbs();
		const float R = FMath::Clamp(RadiusFactor * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y), 14.f, 380.f);
		B.RadiusCm[I] = R;
		B.HalfHeightCm[I] = LB.BoxExtent.Z * S.Z;
		CrushMaxRadiusCm = FMath::Max(CrushMaxRadiusCm, R);
		const int64 Key = CrushCellKey(T.GetLocation().X, T.GetLocation().Y);
		CrushGrid.FindOrAdd(Key).Add(((uint64)(uint32)BatchId << 32) | (uint32)I);
		B.GridKeys.Add(Key);
	}
	B.GridKeys.Sort();
	// in-place unique (a small cell touches a few dozen 12 m grid cells)
	{
		int32 NumUniq = 0;
		for (int32 I = 0; I < B.GridKeys.Num(); ++I)
		{
			if (NumUniq == 0 || B.GridKeys[I] != B.GridKeys[NumUniq - 1]) B.GridKeys[NumUniq++] = B.GridKeys[I];
		}
		B.GridKeys.SetNum(NumUniq);
	}
	CrushableItemCount += N;
	return BatchId;
}

void AFuelWorld::UnregisterCrushableBatch(int32 BatchId)
{
	FFuelCrushableBatch* B = CrushBatches.Find(BatchId);
	if (!B) return;
	CrushableItemCount -= B->RestXf.Num();
	for (const int64 Key : B->GridKeys)
	{
		if (TArray<uint64>* Bucket = CrushGrid.Find(Key))
		{
			Bucket->RemoveAll([BatchId](const uint64 P) { return (int32)(P >> 32) == BatchId; });
			if (Bucket->Num() == 0) CrushGrid.Remove(Key);
		}
	}
	CrushBatches.Remove(BatchId);
	if (CrushBatches.Num() == 0)
	{
		CrushMaxRadiusCm = 0.f;
		CrushGrid.Empty();
	}
}

int32 AFuelWorld::ResolveCrushables(const FVector& PosM, const FVector& Fwd2D, float HalfWidthM, float FrontM, float RearM, float LateralSlipMps, float YawRateRad, TArray<FVector>* OutSlabHits)
{
	if (CrushableItemCount == 0 || CrushMaxRadiusCm <= 0.f) return 0;
	const FVector PosCm = PosM * 100.f;
	const float CarR = FMath::Clamp(HalfWidthM, 0.55f, 1.35f) * 100.f * 0.95f;
	const float Reach = CarR + CrushMaxRadiusCm;
	const float Offsets[3] = { FrontM * 100.f * 0.62f, 0.f, RearM * 100.f * 0.62f };
	int32 Crushed = 0;
	int32 LastBatchId = -1;
	FFuelCrushableBatch* LastB = nullptr;
	for (int32 W = 0; W < 3; ++W)
	{
		const float CX = PosCm.X + Fwd2D.X * Offsets[W];
		const float CY = PosCm.Y + Fwd2D.Y * Offsets[W];
		const int64 X0 = (int64)FMath::FloorToDouble((double)(CX - Reach) / GCrushCellCm) + GCrushKeyOff;
		const int64 X1 = (int64)FMath::FloorToDouble((double)(CX + Reach) / GCrushCellCm) + GCrushKeyOff;
		const int64 Y0 = (int64)FMath::FloorToDouble((double)(CY - Reach) / GCrushCellCm) + GCrushKeyOff;
		const int64 Y1 = (int64)FMath::FloorToDouble((double)(CY + Reach) / GCrushCellCm) + GCrushKeyOff;
		for (int64 GX = X0; GX <= X1; ++GX)
		{
			for (int64 GY = Y0; GY <= Y1; ++GY)
			{
				const TArray<uint64>* Bucket = CrushGrid.Find(GX * GCrushKeyStride + GY);
				if (!Bucket) continue;
				for (int32 E = 0; E < Bucket->Num(); ++E)
				{
					const uint64 P = (*Bucket)[E];
					const int32 BatchId = (int32)(P >> 32);
					const int32 Item = (int32)(P & 0xffffffffu);
					if (BatchId != LastBatchId) { LastBatchId = BatchId; LastB = CrushBatches.Find(BatchId); }
					if (!LastB || !LastB->bCrushed.IsValidIndex(Item)) continue;
					if (LastB->bCrushed[Item]) continue;
					FFuelCrushableBatch& B = *LastB;
					const FTransform& Rest = B.RestXf[Item];
					const float DX = CX - Rest.GetLocation().X, DY = CY - Rest.GetLocation().Y;
					const float RSum = CarR + B.RadiusCm[Item];
					if (DX * DX + DY * DY > RSum * RSum) continue;
					// P28: flat slab rocks (bAffectsSuspension) are never flattened nor flung: the slab stays where it is
					// and the chassis / suspension takes the jolt (reported through OutSlabHits -> AFuelVehicle::SlabBump).
					if (B.bAffectsSuspension)
					{
						B.bCrushed[Item] = 1;
						if (OutSlabHits) OutSlabHits->Add(Rest.GetLocation());
						continue;
					}
					// P26: pebble / gravel batches are not flattened while cornering: the sliding tyre flicks them sideways.
					const float CornerKick = FMath::Max(FMath::Abs(LateralSlipMps) * 85.f, FMath::Abs(YawRateRad) * 420.f);
					if (B.bFlingable && CornerKick > 130.f)
					{
						B.bCrushed[Item] = 1;
						const float Side = FMath::Abs(LateralSlipMps) > 0.25f ? FMath::Sign(LateralSlipMps) : FMath::Sign(YawRateRad);
						const FVector R2(-Fwd2D.Y, Fwd2D.X, 0.f);
						const float Kick = FMath::Clamp(CornerKick, 160.f, 680.f) * FMath::FRandRange(0.7f, 1.25f);
						const float Up = FMath::Clamp(CornerKick * FMath::FRandRange(0.75f, 1.35f), 140.f, 620.f);
						const FVector V = Fwd2D * FMath::FRandRange(120.f, 380.f) + R2 * (Side * Kick)
							+ FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), Up);
						const FVector Axis = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.5f, 0.5f)).GetSafeNormal();
						FlingCrushableRock(B.ISM, B.InstanceBase + Item, Rest, B.RadiusCm[Item], B.HalfHeightCm[Item], V, Axis, FMath::FRandRange(6.f, 15.f));
						++Crushed;
						continue;
					}
					// flatten: squeeze the instance height, sink the remains into the sand, keep its XY / yaw
					B.bCrushed[Item] = 1;
					FTransform Flat = Rest;
					FVector S = Flat.GetScale3D();
					S.Z *= B.FlattenZ;
					Flat.SetScale3D(S);
					FVector L = Flat.GetLocation();
					L.Z = Rest.GetLocation().Z - B.HalfHeightCm[Item] * (1.f - B.FlattenZ) * 0.80f - 2.f;
					Flat.SetLocation(L);
					if (B.ISM) B.ISM->UpdateInstanceTransform(B.InstanceBase + Item, Flat, true, true, true);
					++Crushed;
					if (Crushed <= 6)
					{
						const FVector RP = Rest.GetLocation();
						const float GZ = FFuelTerrain::IsSinaiX(RP.X) ? FFuelTerrain::SinaiMeshHeightCm(RP.X, RP.Y) : FFuelTerrain::HeightCm(RP.X, RP.Y);
						SpawnDustPuff(FVector(RP.X, RP.Y, GZ + 16.f),
							FVector(FMath::FRandRange(-90.f, 90.f) - Fwd2D.X * 120.f, FMath::FRandRange(-90.f, 90.f) - Fwd2D.Y * 120.f, FMath::FRandRange(70.f, 150.f)),
							0.55f, 18.f, FMath::FRandRange(70.f, 120.f));
					}
				}
			}
		}
	}
	return Crushed;
}

void AFuelWorld::LogCollidersNear(const FVector& FromCm, float RadiusCm) const
{
	int32 N = 0;
	for (int32 I = 0; I < Colliders.Num(); ++I)
	{
		const FFuelCollider& C = Colliders[I];
		const float D = FVector::Dist2D(FromCm, C.Center);
		if (D > RadiusCm) continue;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace]   col#%d center=(%.0f,%.0f,%.0f) half=(%.0f,%.0f,%.0f) yaw=%.0f round=%d knock=%d en=%d dist=%.0f"),
			I, C.Center.X, C.Center.Y, C.Center.Z, C.HalfExt.X, C.HalfExt.Y, C.HalfExt.Z, FMath::RadiansToDegrees(C.YawRad), C.bRound ? 1 : 0, C.KnockIdx, C.bEnabled ? 1 : 0, D);
		++N;
		if (N >= 36) break;
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace]   ... %d colliders within %.0f cm of (%.0f,%.0f)"), N, RadiusCm, FromCm.X, FromCm.Y);
}

void AFuelWorld::LogRouteClearance(float RoadHalfWidthM, float VehicleHalfWidthM) const
{
	using namespace FuelWorldLocal;
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const auto& T = FFuelTracks::Get(RS.EventIdx);
	const int32 NS = T.Samples.Num();
	if (NS < 2) return;
	const float RoadCm = RoadHalfWidthM * 100.f;
	const float LaneCm = (RoadHalfWidthM + VehicleHalfWidthM) * 100.f;
	// 2D gap between a world point and the collider footprint (0 = point inside the footprint).
	auto GapToCollider = [](const FFuelCollider& C, const FVector& P) -> float
	{
		if (C.bRound) return FMath::Max(0.f, FVector::Dist2D(P, C.Center) - C.HalfExt.X);
		const float Sn = FMath::Sin(C.YawRad), Cs = FMath::Cos(C.YawRad);
		const FVector D = P - C.Center;
		const float LX = D.X * Cs + D.Y * Sn;
		const float LY = -D.X * Sn + D.Y * Cs;
		const float DX = FMath::Max(FMath::Abs(LX) - C.HalfExt.X, 0.f);
		const float DY = FMath::Max(FMath::Abs(LY) - C.HalfExt.Y, 0.f);
		return FMath::Sqrt(DX * DX + DY * DY);
	};
	int32 Blocked = 0, Tight = 0, Checked = 0;
	for (int32 I = 0; I < Colliders.Num(); ++I)
	{
		const FFuelCollider& C = Colliders[I];
		if (!C.bEnabled) continue;
		++Checked;
		float BestD = 1e9f;
		int32 BestS = -1;
		for (int32 S = 0; S < NS - 1; ++S)
		{
			const FVector& A = T.Samples[S];
			const FVector& B = T.Samples[S + 1];
			const FVector Mid = (A + B) * 0.5f;
			const float SegHalf = FVector::Dist2D(A, B) * 0.5f;
			if (FVector::Dist2D(Mid, C.Center) > SegHalf + C.BoundRadius + LaneCm + 200.f) continue;
			for (int32 K = 0; K <= 4; ++K)
			{
				const FVector P = FMath::Lerp(A, B, K * 0.25f);
				const float D = GapToCollider(C, P);
				if (D < BestD) { BestD = D; BestS = S; }
			}
		}
		if (BestS < 0 || BestD >= LaneCm) continue;
		int32 Stage = 0;
		for (int32 K = 0; K < RS.NumStages; ++K)
		{
			if (BestS >= RS.GateSample[K]) Stage = K;
		}
		const float AtM = T.SampleDistances[BestS] - RS.StageStartDist(Stage);
		// BLOCK = footprint overlaps the road surface itself (gap < road half width); EDGE = just off the road edge but
		// still within reach of a car hugging the edge (gap < road half + vehicle half).
		const bool bBlock = BestD < RoadCm;
		if (bBlock) ++Blocked; else ++Tight;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] RouteClear: %s col#%d cell=%s c=(%.0f,%.0f,%.0f) half=(%.0f,%.0f,%.0f) yaw=%.0f round=%d knock=%d sample=%d stage=%d atM=%.1f gap=%.0fcm"),
			bBlock ? TEXT("BLOCK") : TEXT("EDGE"), I, *FFuelTerrain::SinaiGridNameCm(C.Center.X, C.Center.Y), C.Center.X, C.Center.Y, C.Center.Z, C.HalfExt.X, C.HalfExt.Y, C.HalfExt.Z,
			FMath::RadiansToDegrees(C.YawRad), C.bRound ? 1 : 0, C.KnockIdx, BestS, Stage + 1, AtM, BestD);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RouteClear summary: checked=%d blocked=%d edge=%d road=%.0fcm lane=%.0fcm"), Checked, Blocked, Tight, RoadCm, LaneCm);
}

int32 AFuelWorld::CountKnockedProps() const
{
	int32 N = 0;
	for (const FFuelKnockable& K : Knockables)
	{
		if (K.bActive || K.bSettled) ++N;
	}
	return N;
}

bool AFuelWorld::GetNearestKnockableInfo(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, FQuat& OutRot) const
{
	float Best = MaxDistCm * MaxDistCm;
	int32 BestI = -1;
	for (int32 I = 0; I < Knockables.Num(); ++I)
	{
		const float D2 = FVector::DistSquared2D(FromCm, Knockables[I].CurCenter);
		if (D2 < Best) { Best = D2; BestI = I; }
	}
	if (BestI < 0) return false;
	OutCenterCm = Knockables[BestI].CurCenter;
	OutRot = Knockables[BestI].CurQ;
	return true;
}

void AFuelWorld::KnockProp(int32 KnockIdx, const FVector& Normal, float ImpactCmS, const FVector& ContactCm, const FVector& VehicleVelCmS)
{
	if (!Knockables.IsValidIndex(KnockIdx)) return;
	FFuelKnockable& K = Knockables[KnockIdx];
	if (K.bActive || K.bSettled) return;
	K.bActive = true;
	if (Colliders.IsValidIndex(K.ColliderIdx)) Colliders[K.ColliderIdx].bEnabled = false;
	// Lighter props fly further; the car keeps most of its momentum.
	const float Lightness = FMath::Clamp(45.f / FMath::Max(K.MassKg, 8.f), 0.45f, 1.35f);
	FVector V = VehicleVelCmS * 0.78f + Normal * FMath::Clamp(ImpactCmS * 0.5f, 160.f, 900.f) * Lightness;
	V.Z = FMath::Clamp(120.f + ImpactCmS * 0.30f, 160.f, 720.f) * Lightness;
	K.LinVel = V;
	const FVector Travel = VehicleVelCmS.GetSafeNormal2D();
	FVector SpinAxis = FVector::CrossProduct(FVector::UpVector, Travel.IsNearlyZero() ? -Normal : Travel).GetSafeNormal();
	SpinAxis = (SpinAxis + FVector(FMath::FRandRange(-0.25f, 0.25f), FMath::FRandRange(-0.25f, 0.25f), FMath::FRandRange(-0.30f, 0.30f))).GetSafeNormal();
	if (SpinAxis.IsNearlyZero()) SpinAxis = FVector::RightVector;
	const float Spin = FMath::Clamp(1.4f + ImpactCmS * 0.05f, 2.0f, 10.f) * Lightness;
	K.AngVel = SpinAxis * Spin;
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector Off(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(10.f, 60.f));
		const FVector PV = K.LinVel * 0.18f + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(40.f, 130.f));
		SpawnDustPuff(ContactCm + Off, PV, FMath::FRandRange(0.6f, 1.1f), 26.f, FMath::FRandRange(130.f, 210.f));
	}
}

void AFuelWorld::UpdateKnockables(float Dt)
{
	if (Dt <= 0.f || Knockables.Num() == 0) return;
	for (FFuelKnockable& K : Knockables)
	{
		if (!K.bActive) continue;
		K.LinVel.Z -= 980.f * Dt;
		K.LinVel *= FMath::Exp(-0.10f * Dt);
		K.AngVel *= FMath::Exp(-0.45f * Dt);
		FVector C = K.CurCenter + K.LinVel * Dt;
		const float W = K.AngVel.Size();
		if (W > 1e-4f)
		{
			const FQuat DQ(K.AngVel / W, W * Dt);
			K.CurQ = (DQ * K.CurQ).GetNormalized();
		}
		// Half height of the oriented box along world Z: gives the lowest corner so tumbling props rest on the ground.
		const FVector QX = K.CurQ.RotateVector(FVector::ForwardVector);
		const FVector QY = K.CurQ.RotateVector(FVector::RightVector);
		const FVector QZ = K.CurQ.RotateVector(FVector::UpVector);
		const float EZ = FMath::Abs(QX.Z) * K.HalfExtCm.X + FMath::Abs(QY.Z) * K.HalfExtCm.Y + FMath::Abs(QZ.Z) * K.HalfExtCm.Z;
		const bool bSinai = FFuelTerrain::IsSinaiX(C.X);
		const float GZ = bSinai ? FFuelTerrain::SinaiMeshHeightCm(C.X, C.Y) : FFuelTerrain::HeightCm(C.X, C.Y);
		const float RestZ = GZ + EZ;
		if (C.Z <= RestZ)
		{
			C.Z = RestZ;
			if (K.LinVel.Z < 0.f)
			{
				const float Impact = -K.LinVel.Z;
				K.LinVel.Z = Impact * 0.26f;
				K.LinVel.X *= 0.70f;
				K.LinVel.Y *= 0.70f;
				K.AngVel *= 0.62f;
				if (Impact > 180.f && bSinai)
				{
					SpawnDustPuff(FVector(C.X, C.Y, GZ + 14.f), FVector(K.LinVel.X * 0.2f, K.LinVel.Y * 0.2f, 70.f), 0.8f, 38.f, 170.f);
				}
			}
			const float Fr = FMath::Exp(-2.4f * Dt);
			K.LinVel.X *= Fr;
			K.LinVel.Y *= Fr;
			K.AngVel *= FMath::Exp(-1.9f * Dt);
			if (K.LinVel.SizeSquared2D() < 900.f && FMath::Abs(K.LinVel.Z) < 55.f && K.AngVel.SizeSquared() < 0.16f)
			{
				K.bActive = false;
				K.bSettled = true;
				K.LinVel = FVector::ZeroVector;
				K.AngVel = FVector::ZeroVector;
			}
		}
		K.CurCenter = C;
		ApplyKnockableTransform(K, K.CurCenter, K.CurQ);
	}
}

AFuelWorld::FFuelVehicleHit AFuelWorld::ResolveVehicleCollisions(FVector& PosM, FVector& VelM, FVector& OmegaW, const FQuat& RotQ,
	float HalfWidthM, float FrontM, float RearM, float MassKg)
{
	FFuelVehicleHit Hit;
	if (Colliders.Num() == 0) return Hit;
	const float CarRadiusCm = FMath::Clamp(HalfWidthM, 0.55f, 1.35f) * 100.f * 0.90f;
	const FVector PosCm = PosM * 100.f;
	const FVector VelCm = VelM * 100.f;
	FVector Fwd = RotQ.GetForwardVector();
	Fwd.Z = 0.f;
	if (!Fwd.Normalize()) Fwd = FVector::ForwardVector;
	const float Offsets[3] = { FrontM * 100.f * 0.62f, 0.f, RearM * 100.f * 0.62f };
	const float CarZLow = PosCm.Z - 85.f;
	const float CarZHigh = PosCm.Z + 105.f;
	const float ReachExtra = FMath::Max(FMath::Abs(FrontM), FMath::Abs(RearM)) * 100.f;

	float BestPen = 0.f;
	FVector BestNormal = FVector::ZeroVector;
	int32 BestCol = -1;
	FVector BestContact = FVector::ZeroVector;

	for (int32 CI = 0; CI < Colliders.Num(); ++CI)
	{
		const FFuelCollider& C = Colliders[CI];
		if (!C.bEnabled) continue;
		if (C.ZMax < CarZLow || C.ZMin > CarZHigh) continue;
		const float DX = PosCm.X - C.Center.X;
		const float DY = PosCm.Y - C.Center.Y;
		const float Reach = C.BoundRadius + CarRadiusCm + ReachExtra;
		if (DX * DX + DY * DY > Reach * Reach) continue;
		for (int32 W = 0; W < 3; ++W)
		{
			const FVector Circle = PosCm + Fwd * Offsets[W];
			float Pen = 0.f;
			FVector N = FVector::ZeroVector;
			FVector Contact = FVector::ZeroVector;
			if (C.bRound)
			{
				const float R = C.HalfExt.X;
				const float EX = Circle.X - C.Center.X;
				const float EY = Circle.Y - C.Center.Y;
				const float D2 = EX * EX + EY * EY;
				const float Sum = R + CarRadiusCm;
				if (D2 >= Sum * Sum) continue;
				const float D = FMath::Sqrt(D2);
				if (D > 1.f)
				{
					N = FVector(EX / D, EY / D, 0.f);
					Pen = Sum - D;
					Contact = FVector(C.Center.X + N.X * R, C.Center.Y + N.Y * R, 0.f);
				}
				else
				{
					N = Fwd;
					Pen = Sum;
					Contact = FVector(C.Center.X, C.Center.Y, 0.f);
				}
			}
			else
			{
				const float cs = FMath::Cos(C.YawRad);
				const float sn = FMath::Sin(C.YawRad);
				const float RX = Circle.X - C.Center.X;
				const float RY = Circle.Y - C.Center.Y;
				// world -> collider local (inverse yaw)
				const float LX = RX * cs + RY * sn;
				const float LY = -RX * sn + RY * cs;
				const float HX = C.HalfExt.X;
				const float HY = C.HalfExt.Y;
				const float QX = FMath::Clamp(LX, -HX, HX);
				const float QY = FMath::Clamp(LY, -HY, HY);
				const float DiffX = LX - QX;
				const float DiffY = LY - QY;
				const float D2 = DiffX * DiffX + DiffY * DiffY;
				float NLX = 0.f, NLY = 0.f;
				if (D2 > 1.f)
				{
					if (D2 >= CarRadiusCm * CarRadiusCm) continue;
					const float D = FMath::Sqrt(D2);
					NLX = DiffX / D;
					NLY = DiffY / D;
					Pen = CarRadiusCm - D;
				}
				else
				{
					// Circle centre is inside the box: leave through the nearest face.
					const float PX = HX - FMath::Abs(LX);
					const float PY = HY - FMath::Abs(LY);
					if (PX < PY) { NLX = LX >= 0.f ? 1.f : -1.f; Pen = PX + CarRadiusCm; }
					else { NLY = LY >= 0.f ? 1.f : -1.f; Pen = PY + CarRadiusCm; }
				}
				// local -> world (forward yaw)
				N = FVector(NLX * cs - NLY * sn, NLX * sn + NLY * cs, 0.f);
				Contact = FVector(C.Center.X + QX * cs - QY * sn, C.Center.Y + QX * sn + QY * cs, 0.f);
			}
			if (Pen > BestPen)
			{
				BestPen = Pen;
				BestNormal = N;
				BestCol = CI;
				BestContact = Contact;
			}
		}
	}
	if (BestCol < 0 || BestPen <= 0.f || BestNormal.IsNearlyZero()) return Hit;

	FFuelCollider& C = Colliders[BestCol];
	BestContact.Z = FMath::Clamp(PosCm.Z - 5.f, C.ZMin, C.ZMax);

	// Push the chassis out of the collider.
	PosM += BestNormal * (BestPen * 0.01f);
	const FVector ContactM = BestContact * 0.01f;
	const FVector R = ContactM - PosM;
	const FVector Vc = VelM + FVector::CrossProduct(OmegaW, R);
	const float Vn = FVector::DotProduct(Vc, BestNormal);
	const float ImpactMps = FMath::Max(0.f, -Vn);
	Hit.ImpactMps = ImpactMps;
	if (Vn >= 0.f) return Hit;

	if (C.KnockIdx >= 0 && Knockables.IsValidIndex(C.KnockIdx))
	{
		// Small knockable prop: launch it and let the car carry on with a small speed penalty.
		const float PropMass = Knockables[C.KnockIdx].MassKg;
		KnockProp(C.KnockIdx, BestNormal, ImpactMps * 100.f, BestContact, VelCm);
		const float Slow = FMath::Clamp(PropMass / (PropMass + MassKg) * 0.55f, 0.01f, 0.30f);
		VelM *= (1.f - Slow);
		OmegaW.Z += FMath::Clamp(FVector::CrossProduct(R, BestNormal).Z, -1.f, 1.f) * ImpactMps * 0.02f;
		Hit.bPropKnocked = true;
		if (ImpactMps > 2.f)
		{
			for (int32 I = 0; I < 2; ++I)
			{
				SpawnDustPuff(BestContact + FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-25.f, 25.f), 20.f),
					VelCm * 0.15f + FVector(FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(50.f, 140.f)), 0.8f, 26.f, 150.f);
			}
		}
	}
	else
	{
		// P26: a hard hit on a scatter tree uproots it (topples about the trunk base + flies with the car's momentum)
		// instead of bouncing the car off an immovable wall; only a light tap still bounces.
		if (C.TreeIdx >= 0 && TryKnockTree(C.TreeIdx, BestNormal, ImpactMps, VelCm, BestContact))
		{
			Hit.bStaticHit = true;
			VelM *= 0.90f;
			return Hit;
		}
		// Solid collider: bounce, scrub speed and (for off-centre hits) spin the car.
		Hit.HitCol = BestCol;
		Hit.HitCenterCm = C.Center;
		Hit.HitRadiusCm = C.bRound ? C.HalfExt.X : FMath::Max(C.HalfExt.X, C.HalfExt.Y);
		Hit.HitZMinCm = C.ZMin;
		Hit.HitZMaxCm = C.ZMax;
		const float Restitution = 0.22f;
		const FVector Vt = Vc - BestNormal * Vn;
		VelM -= BestNormal * ((1.f + Restitution) * Vn);
		VelM -= Vt * 0.12f;
		const FVector TorqueImp = FVector::CrossProduct(R, BestNormal) * (ImpactMps * MassKg * 0.20f);
		const FVector TorqueLocal = RotQ.UnrotateVector(TorqueImp);
		const float InertiaScalar = FMath::Max(MassKg * 1.5f, 100.f);
		FVector DL = RotQ.RotateVector(TorqueLocal / InertiaScalar);
		const float DLMax = 2.4f;
		if (DL.SizeSquared() > DLMax * DLMax) DL = DL.GetSafeNormal() * DLMax;
		OmegaW += DL;
		Hit.bStaticHit = true;
		if (ImpactMps > 3.f)
		{
			const int32 Puffs = 3 + FMath::Clamp((int32)(ImpactMps * 0.25f), 0, 4);
			for (int32 I = 0; I < Puffs; ++I)
			{
				const FVector PV = BestNormal * FMath::FRandRange(60.f, 220.f) + VelCm * 0.12f + FVector(0.f, 0.f, FMath::FRandRange(60.f, 200.f));
				SpawnDustPuff(BestContact + FVector(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(5.f, 40.f)),
					PV, FMath::FRandRange(0.6f, 1.1f), 34.f, FMath::FRandRange(170.f, 280.f));
			}
		}
	}
	// (P25 QA hit logging now lives in AFuelVehicle::UpdatePhysics so it only reports the PLAYER's own hits:
	//  AI cars call this function too and their boulder hits were being mistaken for the player's.)
	return Hit;
}
