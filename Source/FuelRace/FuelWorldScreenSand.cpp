// ============================================================================
// 文件：FuelWorldScreenSand.cpp
// 所属模块：世界（World P26 沙暴“沙粒吹打镜头”）
// 文件职责：
//   在喀新风/沙尘暴天气激活时，于“相机空间”在镜头前 30..330cm 的薄板内生成 110 个高速掠过的沙粒条带
//   （引擎 Plane + M_SandTwister 条带材质，与车轮沙粒同一外观），让沙粒明显抽打视线而不仅仅是在世界里乱飞。
// 说明：
//   - 池子独立放在本编译单元，非沙尘暴天气时几乎零开销（透明度淡出到 <0.02 后直接返回，组件延迟创建）；
//   - 沙粒在相机空间用相对坐标 RelR（右）/RelF（前）/RelU（上）和速度模拟，每帧换算到世界坐标；
//   - 条带朝向：面向相机（法向 ToCam），长边沿“世界速度投影到相机平面”的方向，并按长度的伸缩做运动模糊感；
//   - 亮度随昼夜因子 CurDayFactor 变化（夜间压暗到 0.22，沙色调，绝不在雾霾中发白）；
//   - 沙粒数量随 ScreenSandAlpha（沙尘暴→1、其他天气→0，FInterpTo 缓慢过渡）按比例启用前 N×Alpha 个。
// ============================================================================

// P26 sandstorm: "沙粒吹打屏幕" — while the Khamsin / sandstorm weather is active, fast sand streaks cross the lens
// in CAMERA space (a slab 30-330 cm in front of the camera) so grains visibly sting past the view instead of only
// blowing around the world. One ISM of engine planes with the existing M_SandTwister streak material (same look as
// the wheel-roostertail grains); the pool lives in a separate translation unit and costs nothing when weather != Sandstorm.
#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelVehicle.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "FuelWorldInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateScreenSand
// 作用：每帧更新屏幕沙粒（Tick 末尾调用）。流程：取相机位置/旋转基向量 → 目标透明度（沙尘暴 1，其余 0）用
//   FInterpTo(1.1) 平滑过渡到 ScreenSandAlpha；完全淡出且尚未创建组件时直接返回；
//   首次需要时延迟创建 ScreenSandISM（110 个 Plane 实例，M_SandTwister 实例材质：贴图 T_TwisterPuff、基础色沙褐
//   (0.60,0.45,0.28)、Opacity 0.42、Gain 1.0、BoundsScale 400 防止相机快速转动被误剔除）；
//   根据昼夜调节条带 BaseColor（0.22..1.0 倍）；逐粒模拟：未激活且按序号比例应激活时在镜头前薄板内随机出生
//   （RelF 70..240cm、RelR ±170cm、RelU ±90cm、向相机冲来的速度 -1100..-2600cm/s × 风暴强度、横向叠加视线方向风速
//   WR×0.70 ±280cm/s、纵向 ±150cm/s、条带长 8..22cm、半宽 1.1..2.2），积分位置；飞出边界（RelF<30、|RelR|>215、
//   |RelU|>115）或不再应激活时回收；把相对坐标换算世界位置，构造“长边=速度在相机平面投影、短边=法向×长边、
//   朝向相机”的矩阵作为实例变换，最后 42cm 内按 Env 线性缩小避免穿过近裁剪面；批量写回并更新包围盒。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateScreenSand(float Dt)
{
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!PCM || Dt <= 0.f) return;
	const FVector CamPos = PCM->GetCameraLocation();
	const FRotator CamRot = PCM->GetCameraRotation();
	const FRotationMatrix RM(CamRot);
	const FVector Fwd = RM.GetUnitAxis(EAxis::X), Right = RM.GetUnitAxis(EAxis::Y), Up = RM.GetUnitAxis(EAxis::Z);

	// ── 目标强度：仅沙尘暴天气为 1；ScreenSandAlpha 以 1.1/s 的速率平滑靠近目标（天气渐变的一部分）──
	const float Target = (TargetWeather == EFuelWeather::Sandstorm) ? 1.f : 0.f;
	ScreenSandAlpha = FMath::FInterpTo(ScreenSandAlpha, Target, Dt, 1.1f);
	if (ScreenSandAlpha < 0.02f && !ScreenSandISM) return;

	const int32 N = 110;
	// ── 首次需要时（或仍有残余透明度）延迟创建 ISM 与材质实例：110 个引擎 Plane，M_SandTwister 条带材质，沙褐色、不投影不贴花 ──
	if (!ScreenSandISM)
	{
		UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		UMaterialInterface* StreakMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Plane || !StreakMaster) return;
		ScreenSandISM = NewObject<UInstancedStaticMeshComponent>(this, TEXT("ScreenSandISM"));
		AddInstanceComponent(ScreenSandISM);
		ScreenSandISM->SetupAttachment(SceneRoot);
		ScreenSandISM->RegisterComponent();
		ScreenSandISM->SetStaticMesh(Plane);
		ScreenSandMID = UMaterialInstanceDynamic::Create(StreakMaster, this);
		UTexture* StreakTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (StreakTex) ScreenSandMID->SetTextureParameterValue(TEXT("Tex"), StreakTex);
		ScreenSandMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.60f, 0.45f, 0.28f, 1.f));
		ScreenSandMID->SetScalarParameterValue(TEXT("Opacity"), 0.42f);
		ScreenSandMID->SetScalarParameterValue(TEXT("Gain"), 1.0f);
		ScreenSandISM->SetMaterial(0, ScreenSandMID);
		ScreenSandISM->SetMobility(EComponentMobility::Movable);
		ScreenSandISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ScreenSandISM->SetGenerateOverlapEvents(false);
		ScreenSandISM->SetCastShadow(false);
		ScreenSandISM->SetReceivesDecals(false);
		ScreenSandISM->bAffectDistanceFieldLighting = false;
		ScreenSandISM->SetBoundsScale(400.f);
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), N);
		ScreenSandISM->AddInstances(Init, false, true, false);
		ScreenSandPool.SetNum(N);
		ScreenSandXfs.SetNum(N);
		for (int32 I = 0; I < N; ++I) ScreenSandXfs[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	}
	if (!ScreenSandISM || ScreenSandPool.Num() != N || ScreenSandXfs.Num() != N) return;

	// sun / clock driven brightness so the streaks never glow at night (P26: sand-toned, never white against the haze)
	if (ScreenSandMID)
	{
		// ── 条带亮度随昼夜因子缩放（夜间保留 22%），颜色始终为沙褐而非白色 ──
		const float L = FMath::Lerp(0.22f, 1.0f, CurDayFactor);
		ScreenSandMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.62f * L, 0.45f * L, 0.27f * L, 1.f));
	}

	// ── 风暴风向量在相机右方向上的投影（cm/s）：决定沙粒横向漂移 ──
	const float WR = CurWindX * Right.X + CurWindY * Right.Y; // storm wind across the view (cm/s)
	const float StormK = FMath::Clamp(ScreenSandAlpha, 0.f, 1.f);
	bool bAny = false;
	for (int32 I = 0; I < N; ++I)
	{
		FScreenGrain& G = ScreenSandPool[I];
		const bool bShould = (static_cast<float>(I) / static_cast<float>(N)) < StormK;
		// ── 未激活的沙粒：序号比例 < StormK 才出生（风暴越强激活的沙粒越多），在镜头前薄板内随机位置/速度/尺寸 ──
		if (!G.bActive)
		{
			if (!bShould)
			{
				if (G.RelF != 0.f) { G.RelF = 0.f; ScreenSandXfs[I] = FTransform(FVector(0.f, 0.f, -50000.f)); }
				continue;
			}
			// spawn somewhere in the slab in front of the lens; the streak then rushes at the camera
			G.RelF = FMath::FRandRange(70.f, 240.f);
			G.RelR = FMath::FRandRange(-170.f, 170.f);
			G.RelU = FMath::FRandRange(-90.f, 90.f);
			G.VelF = -FMath::FRandRange(1100.f, 2600.f) * (0.70f + 0.55f * StormK);
			G.VelR = WR * 0.70f + FMath::FRandRange(-280.f, 280.f);
			G.VelU = FMath::FRandRange(-150.f, 150.f);
			G.Len = FMath::FRandRange(8.f, 22.f);
			G.Wid = FMath::FRandRange(1.1f, 2.2f);
			G.bActive = true;
		}
		// ── 积分相对位置；飞出薄板边界（前 30cm / 左右 215cm / 上下 115cm）或风暴减弱时回收 ──
		G.RelF += G.VelF * Dt; G.RelR += G.VelR * Dt; G.RelU += G.VelU * Dt;
		if (G.RelF < 30.f || FMath::Abs(G.RelR) > 215.f || FMath::Abs(G.RelU) > 115.f || !bShould)
		{
			G.bActive = false;
			ScreenSandXfs[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		const FVector Pos = CamPos + Right * G.RelR + Fwd * G.RelF + Up * G.RelU;
		const FVector VelW = Right * G.VelR + Fwd * G.VelF + Up * G.VelU;
		const FVector ToCam = -Fwd;
		FVector Long = VelW - ToCam * FVector::DotProduct(VelW, ToCam);
		if (!Long.Normalize()) Long = Right;
		const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
		// ── 构造条带朝向矩阵：X 轴=长边（速度在相机平面的投影）、Y 轴=短边、Z 轴=指向相机（四边形正对镜头）──
		const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(Pos, 1.f));
		FTransform Xf(M);
		// shrink out over the last 40 cm so no quad ever clips through the near plane
		// ── 最后 42cm 内线性缩小，避免条带穿过近裁剪面突然闪一下 ──
		const float Env = FMath::Clamp((G.RelF - 30.f) / 42.f, 0.f, 1.f);
		Xf.SetScale3D(FVector(G.Len / 100.f * Env, G.Wid / 100.f * Env, 1.f));
		ScreenSandXfs[I] = Xf;
		bAny = true;
	}
	ScreenSandISM->BatchUpdateInstancesTransforms(0, ScreenSandXfs, true, true, true);
	if (bAny || StormK > 0.01f || ScreenSandAlpha > 0.01f) ScreenSandISM->UpdateBounds();
}