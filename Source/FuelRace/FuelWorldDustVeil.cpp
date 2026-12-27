// ============================================================================
// 文件：FuelWorldDustVeil.cpp（P47）
// 作用：车辆沙尘的“竖直尘幕”层（DustVeil）——贴地、底宽顶窄、底浓顶淡的 shader 帘幕（M_DustVeil）。
//   与既有三层（柔边尘团 Puff / 弹道砾石 Grit / 运动模糊沙粒 Grain / 涡街 Eddy）并列，作为第 4 类扬尘形式：
//   - 每片尘幕是一张垂直朝向相机的 Plane（局部 +Y 向上、+Z 朝向相机），底边锚定地面（每帧按地形高度贴地）；
//   - 出生：自车轮接地点略靠后/外侧，初速 = 尾流携带 Carry（车速 30..48%）+ 沿车后方向后抛 + 本侧轮向外溅射 + 少量上升；
//   - 演化：速度按指数曳力衰减（τ≈0.65s），尾流携带分量衰减更快；宽度 1.9..2.6×、高度 1.7..2.3× 扩张；
//   - 渲染：M_DustVeil 内“底部密度 1→顶部 0 + 噪声阈值随高度侵蚀 + 底部暗赭→顶部受光”完成自下而上逐渐减弱；
//   - 配色：与尘团共享 DustPuffMID 的逐帧地面匹配配色（见 FuelWorldWheelSpray.cpp UpdateWheelSpray）。
// ============================================================================
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"

namespace FuelVeilLocal
{
	constexpr int32 VeilCount = 300;
	const FVector HiddenPos(0.f, 0.f, -50000.f);
	const FTransform HiddenXf(HiddenPos);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildDustVeils
// 作用：创建尘幕 ISM 与材质 MID（由 BuildWheelSprayPools 末尾调用一次）。
// ----------------------------------------------------------------------------
void AFuelWorld::BuildDustVeils()
{
	using namespace FuelVeilLocal;
	DustVeilISM = nullptr;
	DustVeilMID = nullptr;
	DustVeilPool.Reset();
	DustVeilXfs.Reset();
	DustVeilCursor = 0;
	DustVeilAccum = 0.f;
	DustVeilWheel = 0;

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* VeilMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_DustVeil.M_DustVeil"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Plane || !VeilMat)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-VEIL] BuildDustVeils skipped: plane=%d mat=%d"), Plane ? 1 : 0, VeilMat ? 1 : 0);
		return;
	}
	DustVeilMID = UMaterialInstanceDynamic::Create(VeilMat, this);
	DustVeilMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.90f, 0.84f, 0.78f, 1.f));
	DustVeilMID->SetVectorParameterValue(TEXT("SunColor"), FLinearColor(0.47f, 0.28f, 0.13f, 1.f));
	DustVeilMID->SetVectorParameterValue(TEXT("ShadeColor"), FLinearColor(0.046f, 0.018f, 0.006f, 1.f));
	DustVeilMID->SetScalarParameterValue(TEXT("Opacity"), 1.f);

	DustVeilISM = NewObject<UInstancedStaticMeshComponent>(this, TEXT("DustVeilISM"));
	AddInstanceComponent(DustVeilISM);
	DustVeilISM->SetupAttachment(SceneRoot);
	DustVeilISM->RegisterComponent();
	DustVeilISM->SetStaticMesh(Plane);
	DustVeilISM->SetMaterial(0, DustVeilMID);
	DustVeilISM->SetMobility(EComponentMobility::Movable);
	DustVeilISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DustVeilISM->SetGenerateOverlapEvents(false);
	DustVeilISM->SetCastShadow(false);
	DustVeilISM->bAffectDistanceFieldLighting = false;
	DustVeilISM->SetBoundsScale(600.f);
	DustVeilISM->NumCustomDataFloats = 4;
	TArray<FTransform> Init;
	Init.Init(HiddenXf, VeilCount);
	DustVeilISM->AddInstances(Init, false, true, false);
	DustVeilPool.SetNum(VeilCount);
	DustVeilXfs.Init(HiddenXf, VeilCount);
	UE_LOG(LogTemp, Display, TEXT("[FR-VEIL] BuildDustVeils ok: slots=%d mat=%s"), VeilCount, *VeilMat->GetName());
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::EmitDustVeil
// 作用：从指定车轮发射一片贴地竖直尘幕（动量：尾流携带 + 车后甩出 + 本侧向外溅射 + 少量上升）。
// ----------------------------------------------------------------------------
void AFuelWorld::EmitDustVeil(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF, float PowF)
{
	using namespace FuelVeilLocal;
	if (!V || DustVeilPool.Num() == 0) return;
	FDustVeil& D = DustVeilPool[DustVeilCursor];
	DustVeilCursor = (DustVeilCursor + 1) % DustVeilPool.Num();

	const FVector C = V->GetWheelContactWorld(Wheel);
	const FVector Vcm = V->GetVelocityM() * 100.f;
	const FVector FwdCm = V->GetForward2D() * 100.f;
	const FVector Right2D = V->GetRight2D();
	const float LatV = FVector::DotProduct(Vcm, Right2D);
	const float Side = (Wheel == 1 || Wheel == 3) ? 1.f : -1.f;
	const float OutK = (Wheel >= 2) ? 1.0f : 0.60f;
	const FVector OutDir = Right2D * Side;
	const float CarSpeed = Vcm.Size();
	const float FanYaw = FMath::DegreesToRadians(FMath::FRandRange(-1.f, 1.f) * (9.f + 12.f * SlipF));
	const FVector BackDir = (-FwdCm * FMath::Cos(FanYaw) + Right2D * FMath::Sin(FanYaw)).GetSafeNormal();
	const FVector WindV(CurWindX, CurWindY, 0.f);

	// 尾流携带（30..48% 车速，前轮 0.72×）：让尘幕先跟着车走一段再被甩到身后
	D.Carry = Vcm * FMath::FRandRange(0.30f, 0.48f) * ((Wheel >= 2) ? 1.f : 0.72f) + WindV * 0.24f;
	const float BackSpd = CarSpeed * FMath::FRandRange(0.20f, 0.42f) + FMath::FRandRange(70.f, 210.f);
	const float OutSpd = FMath::FRandRange(80.f, 210.f) * (0.55f + 0.75f * SpeedF) * OutK;
	const float UpSpd = FMath::FRandRange(28.f, 115.f) * (0.70f + 0.50f * PowF);
	D.Vel = D.Carry + BackDir * BackSpd + OutDir * OutSpd + Right2D * (LatV * 0.25f) + FVector(0.f, 0.f, UpSpd);

	FVector P = C + OutDir * (14.f + 26.f * OutK) + BackDir * FMath::FRandRange(8.f, 30.f);
	P.Z = FFuelTerrain::HeightCm(P.X, P.Y) + 1.5f;
	D.Pos = P;
	D.Age = 0.f;
	D.Life = FMath::FRandRange(0.70f, 1.25f) * (0.85f + 0.30f * SpeedF);
	D.Seed = FMath::FRandRange(0.f, 1.f);
	// P47c：尘幕尺寸再收敛：W0 50..90 / H0 32..55（低矮薄帘，最高 ~0.9m，宽 ~1.6m，只在车后下方贴地补一层薄尘）
	D.W0 = FMath::FRandRange(50.f, 90.f) * SizeK * ((Wheel >= 2) ? 1.f : 0.72f);
	D.H0 = FMath::FRandRange(32.f, 55.f) * SizeK * (0.90f + 0.22f * PowF);
	D.W1 = D.W0 * FMath::FRandRange(1.45f, 1.85f);
	D.H1 = D.H0 * FMath::FRandRange(1.30f, 1.65f);
	D.OpK = FMath::FRandRange(0.85f, 1.15f) * (0.85f + 0.15f * Inten);
	D.bActive = true;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateDustVeils
// 作用：推进全部尘幕（曳力、贴地、扩张、透明包络、广告牌朝向），写回 ISM 变换与每实例自定义数据。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateDustVeils(float Dt)
{
	using namespace FuelVeilLocal;
	if (Dt <= 0.f || DustVeilPool.Num() == 0 || !DustVeilISM || !GetWorld()) return;
	// QA 诊断开关：FR_NO_VEIL=1 时隐藏整层尘幕（用于 A/B 对比排查“糊屏平板”来源）
	{
		static const bool bNoVeil = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_NO_VEIL")).IsEmpty();
		if (bNoVeil) { if (DustVeilISM->IsVisible()) DustVeilISM->SetVisibility(false); return; }
	}

	FVector CamPos = LastCamPos;
	if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0)) CamPos = PCM->GetCameraLocation();
	const FVector WindV(CurWindX, CurWindY, 0.f);
	const float Drag = FMath::Exp(-1.55f * Dt);        // 曳力：初速动量 τ≈0.65s 衰减
	const float CarryDrag = FMath::Exp(-1.30f * Dt);   // 尾流携带稍快耗尽
	bool bAny = false;

	for (int32 I = 0; I < DustVeilPool.Num(); ++I)
	{
		FDustVeil& D = DustVeilPool[I];
		if (!D.bActive) continue;
		bAny = true;
		D.Age += Dt;
		if (D.Age >= D.Life)
		{
			D.bActive = false;
			DustVeilXfs[I] = HiddenXf;
			DustVeilISM->SetCustomDataValue(I, 2, 0.f, false);
			continue;
		}
		D.Vel *= Drag;
		D.Carry *= CarryDrag;
		D.Vel += WindV * 0.55f * Dt;
		D.Pos += (D.Vel + D.Carry) * Dt;
		// 底边贴地：每帧按地形高度重锚（不浮空）
		D.Pos.Z = FFuelTerrain::HeightCm(D.Pos.X, D.Pos.Y) + 1.5f;

		const float T = D.Age / D.Life;
		const float W = FMath::Lerp(D.W0, D.W1, FMath::Pow(T, 0.60f));
		const float H = FMath::Lerp(D.H0, D.H1, FMath::Pow(T, 0.72f));
		const float Env = FMath::Clamp(T * 9.f, 0.f, 1.f) * FMath::Clamp((1.f - T) * 2.6f, 0.f, 1.f);
		// P47b 近相机淡出：尘幕是贴地大卡（宽 1.5~4m），离镜头太近会变成一张糊屏的平板 → 按“距离 / 幕宽”淡出并丢弃
		const float CenterDist = FVector::Dist(CamPos, D.Pos + FVector(0.f, 0.f, H * 0.5f));
		const float NearFade = FMath::Clamp((CenterDist - 0.90f * W) / FMath::Max(1.f, 1.20f * W), 0.f, 1.f);
		const float Op = D.OpK * Env * NearFade;
		if (Op < 0.01f)
		{
			DustVeilXfs[I] = HiddenXf;
			DustVeilISM->SetCustomDataValue(I, 2, 0.f, false);
			continue;
		}

		FVector ToCam = CamPos - D.Pos;
		ToCam.Z = 0.f;
		if (!ToCam.Normalize()) ToCam = FVector::ForwardVector;
		const FQuat Q = FRotationMatrix::MakeFromZY(ToCam, FVector::UpVector).ToQuat();
		const FVector Loc = D.Pos + FVector(0.f, 0.f, H * 0.5f);
		DustVeilXfs[I] = FTransform(Q, Loc, FVector(W / 100.f, H / 100.f, 1.f));
		DustVeilISM->SetCustomDataValue(I, 0, D.Seed, false);
		DustVeilISM->SetCustomDataValue(I, 1, T, false);
		DustVeilISM->SetCustomDataValue(I, 2, Op, false);
		DustVeilISM->SetCustomDataValue(I, 3, 0.f, false);
	}
	if (bAny) DustVeilISM->BatchUpdateInstancesTransforms(0, DustVeilXfs, true, true, true);
}