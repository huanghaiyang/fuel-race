// ============================================================================
// 文件：FuelSinaiTumbleweed.cpp
// 所属模块：地图（P86 风滚草——平原地带低密度动态滚动植物）
// 文件职责：
//   在非山体 / 非山坡的平地（坡度 < 0.055，缓坡不生成）上维护少量（目标 18 株）风滚草：
//   * 单一 UInstancedStaticMeshComponent 池（1 次绘制调用），网格 /Game/FuelRace/Scatter/SM_FH_Tumbleweed；
//   * 只围绕相机 55..120m 环带补充，远离 150m / 坡度变陡 / 落入海边自动回收重生（"不要太多"）；
//   * 每帧沿当前风向（Host->GetWindVectorCm）滚动，滚转角速度 = 速度 / 半径，贴地并随滚动轻跃；
//   * 山体/山坡处坡度超限，生成被拒绝 → 平原地带自然更多，山区几乎为 0。
// ============================================================================

#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace FuelTumbleweedLocal
{
	constexpr int32 MaxTumbleweeds = 22;
	constexpr int32 TargetOnPlain = 18;     // 相机周边平原目标数量
	constexpr float SpawnMinCm = 5500.f;
	constexpr float SpawnMaxCm = 12000.f;
	constexpr float RecycleCm = 15000.f;
	constexpr float SlopeSpawnMax = 0.055f; // 只落地在平原/极缓坡；山坡/山体拒绝
	constexpr float SlopeKeepMax = 0.10f;
	constexpr float HiddenZ = -50000.f;
}

void AFuelSinaiMap::UpdateTumbleweeds(float Dt)
{
	using namespace FuelTumbleweedLocal;
	if (Dt <= 0.f || !Host) return;

	if (!bTumbleweedTried)
	{
		bTumbleweedTried = true;
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Scatter/SM_FH_Tumbleweed.SM_FH_Tumbleweed"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("[FR-TUMBLEWEED] SM_FH_Tumbleweed missing; dynamic tumbleweeds disabled"));
			return;
		}
		// P91-2：真实风滚草模型（Grab3D CC0，14,798 三角，2K BaseColor/Normal/Roughness，约 0.78×0.78×0.67m，
		// 枢轴位于底部中心）。缓存包围尺寸：XY 半径用于把实例缩放到目标大小，中心高度用于绕球心纯滚动。
		const FBoxSphereBounds MB = Mesh->GetBounds();
		TumbleweedMeshRadiusXY = FMath::Max(FMath::Max(MB.BoxExtent.X, MB.BoxExtent.Y), 1.f);
		TumbleweedMeshCenterZ = FMath::Max(MB.Origin.Z, 1.f);
		UE_LOG(LogTemp, Display, TEXT("[FR-TUMBLEWEED] mesh bounds rxy=%.2fcm centerZ=%.2fcm height=%.2fcm"), TumbleweedMeshRadiusXY, TumbleweedMeshCenterZ, MB.BoxExtent.Z * 2.f);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetStaticMesh(Mesh);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(true);
		ISM->SetCullDistances(0, 16500);
		ISM->RegisterComponent();
		const FTransform Hidden(FRotator::ZeroRotator, FVector(0.f, 0.f, HiddenZ), FVector(0.001f));
		for (int32 I = 0; I < MaxTumbleweeds; ++I) ISM->AddInstance(Hidden);
		TumbleweedISM = ISM;
		Tumbleweeds.SetNum(MaxTumbleweeds);
		for (FTumbleweedState& T : Tumbleweeds) T.bActive = false;
		TumbleweedSpawnAccum = 0.f;
		UE_LOG(LogTemp, Display, TEXT("[FR-TUMBLEWEED] dynamic tumbleweed pool ready (%d slots, target %d on plains)"), MaxTumbleweeds, TargetOnPlain);
	}
	if (!TumbleweedISM) return;

	const FVector Cam = Host->LastCamPos;
	FVector Wind = Host->GetWindVectorCm();
	if (Wind.SizeSquared2D() < 80.f * 80.f) Wind = FVector(110.f, 45.f, 0.f); // 无风时仍有轻风驱动滚动
	const float WindSpd = Wind.Size2D();
	const FVector WindDir = Wind.GetSafeNormal2D();

	auto SlopeAt = [](float X, float Y, float& OutZ) -> float
	{
		OutZ = FFuelTerrain::HeightCm(X, Y);
		const FVector N = FFuelTerrain::NormalAt(X, Y);
		return FMath::Sqrt(FMath::Max(0.f, 1.f - N.Z * N.Z)) / FMath::Max(N.Z, 0.10f);
	};

	int32 ActiveCnt = 0;
	bool bAnyChanged = false;
	for (int32 I = 0; I < Tumbleweeds.Num(); ++I)
	{
		FTumbleweedState& T = Tumbleweeds[I];
		if (!T.bActive) continue;
		// —— 回收：离相机过远 / 掉入海边 / 被吹上山坡 ——
		const float Dist2 = FVector::DistSquared2D(T.Pos, Cam);
		float GZ = T.Pos.Z - T.Radius;
		const float Slope = SlopeAt(T.Pos.X, T.Pos.Y, GZ);
		if (Dist2 > RecycleCm * RecycleCm || GZ < 35.f || Slope > SlopeKeepMax)
		{
			T.bActive = false;
			TumbleweedISM->UpdateInstanceTransform(I, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, HiddenZ), FVector(0.001f)), true, false, true);
			bAnyChanged = true;
			continue;
		}
		// —— 滚动：风向 + 轻微游走；角速度 = 线速度 / 半径 ——
		const float Seed = T.WanderSeed;
		const float Wander = FMath::Sin(T.Phase * 0.23f + Seed * 5.1f) * 0.35f + FMath::Sin(T.Phase * 0.07f + Seed * 2.3f) * 0.20f;
		const FVector Perp(-WindDir.Y, WindDir.X, 0.f);
		FVector Dir = (WindDir + Perp * Wander).GetSafeNormal2D();
		T.Speed = FMath::Clamp(150.f + 0.80f * WindSpd * (0.85f + 0.30f * FMath::Frac(Seed * 7.7f)), 150.f, 920.f);
		T.Pos.X += Dir.X * T.Speed * Dt;
		T.Pos.Y += Dir.Y * T.Speed * Dt;
		T.Phase += (T.Speed / FMath::Max(T.Radius, 12.f)) * Dt;
		// 滚动轴 = 速度方向 × 上方向；绕轴旋转 Phase（纯滚动无滑动）
		const FVector Axis = FVector::CrossProduct(FVector(Dir.X, Dir.Y, 0.f), FVector::UpVector).GetSafeNormal();
		if (!Axis.IsNearlyZero()) T.Axis = Axis;
		SlopeAt(T.Pos.X, T.Pos.Y, GZ);
		// 随滚动/颠簸的轻微弹跳（风速越大跳得越高），中心高度 = 地面 + 模型几何半高 + 弹跳
		const float Hop = FMath::Abs(FMath::Sin(T.Phase * 1.37f + Seed * 9.1f)) * 9.f * FMath::Clamp(WindSpd / 450.f, 0.35f, 1.2f);
		T.Pos.Z = GZ + T.CenterZ + Hop;
		const FQuat Rot(T.Axis, T.Phase);
		// 模型枢轴在底部中心：按旋转后的中心偏移反推实例原点，保证绕几何球心纯滚动而不扫入地面/浮空
		const FVector InstLoc = T.Pos - Rot.RotateVector(FVector(0.f, 0.f, T.CenterZ));
		const float InstScale = T.Radius / FMath::Max(TumbleweedMeshRadiusXY, 1.f);
		TumbleweedISM->UpdateInstanceTransform(I, FTransform(Rot, InstLoc, FVector(InstScale)), true, false, true);
		bAnyChanged = true;
		++ActiveCnt;
	}

	// —— 补充：每秒约 2.5 次尝试，只在平原（坡度 < 0.055）落点成功 ——
	TumbleweedSpawnAccum = FMath::Min(TumbleweedSpawnAccum + Dt * 2.5f, 4.f);
	while (TumbleweedSpawnAccum >= 1.f && ActiveCnt < TargetOnPlain)
	{
		TumbleweedSpawnAccum -= 1.f;
		int32 Slot = INDEX_NONE;
		for (int32 I = 0; I < Tumbleweeds.Num(); ++I) if (!Tumbleweeds[I].bActive) { Slot = I; break; }
		if (Slot == INDEX_NONE) break;
		bool bPlaced = false;
		for (int32 Try = 0; Try < 4 && !bPlaced; ++Try)
		{
			const float Ang = FMath::FRandRange(0.f, 6.2831853f);
			const float Rad = FMath::Sqrt(FMath::FRandRange(0.35f, 1.f)) * (SpawnMaxCm - SpawnMinCm) + SpawnMinCm;
			const float X = Cam.X + FMath::Cos(Ang) * Rad, Y = Cam.Y + FMath::Sin(Ang) * Rad;
			float GZ = 0.f;
			const float Slope = SlopeAt(X, Y, GZ);
			if (GZ < 45.f || Slope > SlopeSpawnMax) continue; // 山体/山坡不生成
			FTumbleweedState& T = Tumbleweeds[Slot];
			T.bActive = true;
			T.Radius = FMath::FRandRange(27.f, 50.f);
			T.AngleRad = 0.f;
			T.Phase = FMath::FRandRange(0.f, 6.2831853f);
			T.WanderSeed = FMath::FRandRange(0.f, 1.f);
			T.Axis = FVector(0.f, -1.f, 0.f);
			T.CenterZ = TumbleweedMeshCenterZ * (T.Radius / FMath::Max(TumbleweedMeshRadiusXY, 1.f));
			T.Pos = FVector(X, Y, GZ + T.CenterZ);
			T.Speed = 200.f;
			++ActiveCnt;
			bPlaced = true;
		}
	}
	if (TumbleweedSpawnAccum > 1.f) TumbleweedSpawnAccum = FMath::Fmod(TumbleweedSpawnAccum, 1.f);
	if (bAnyChanged && TumbleweedISM) TumbleweedISM->MarkRenderStateDirty();
}

void AFuelSinaiMap::QaSpawnTumbleweedAt(const FVector& GroundPos, float RadiusCm)
{
	using namespace FuelTumbleweedLocal;
	if (!bTumbleweedTried) UpdateTumbleweeds(0.001f);
	if (!TumbleweedISM) return;
	int32 Slot = INDEX_NONE;
	for (int32 I = 0; I < Tumbleweeds.Num(); ++I) if (!Tumbleweeds[I].bActive) { Slot = I; break; }
	if (Slot == INDEX_NONE) return;
	FTumbleweedState& T = Tumbleweeds[Slot];
	T.bActive = true;
	T.Radius = RadiusCm;
	T.CenterZ = TumbleweedMeshCenterZ * (T.Radius / FMath::Max(TumbleweedMeshRadiusXY, 1.f));
	T.AngleRad = 0.f;
	T.Phase = 0.f;
	T.WanderSeed = 0.37f;
	T.Axis = FVector(0.f, -1.f, 0.f);
	T.Speed = 180.f;
	T.Pos = GroundPos + FVector(0.f, 0.f, T.CenterZ);
	const FQuat Rot(T.Axis, T.Phase);
	const FVector InstLoc = T.Pos - Rot.RotateVector(FVector(0.f, 0.f, T.CenterZ));
	const float InstScale = T.Radius / FMath::Max(TumbleweedMeshRadiusXY, 1.f);
	TumbleweedISM->UpdateInstanceTransform(Slot, FTransform(Rot, InstLoc, FVector(InstScale)), true, false, true);
	TumbleweedISM->MarkRenderStateDirty();
}
