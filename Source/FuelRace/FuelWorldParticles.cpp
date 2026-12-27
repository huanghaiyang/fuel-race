// ============================================================================
// 文件：FuelWorldParticles.cpp
// 所属模块：世界（World 粒子池、天气粒子与车轮烟尘拖尾）
// 文件职责：
//   1. BuildPuffPools：创建尘烟池（DustPool/DustPuffISM，880 个）与信号弹烟雾池（FlarePool/FlarePuffISM，144 个）：
//      柔边球材质 M_SoftPuffBall（缺失回退 M_SoftSprite → M_FuelParticle），P27 用四张贴图 T_PuffNoiseA..D 混合出
//      非半圆/非纯白的噪声烟团（轮廓/团块/丝缕/颗粒）；最后调用 BuildWheelSprayPools 创建 P19 砾石与沙粒池；
//   2. UpdateParticles：每帧写入星空/日月后处理材质所需的相机基向量（CamFwd/CamRight/CamUp/TanH/TanV）与面向太阳的晕影权重
//      SunVignette；推进 Thunder 天气雨滴（650 个拉伸立方体，随风斜落并在相机周围盒形区域折返）与 Blizzard 雪花（520 个
//      带飘摆的球体）；沙尘暴视觉由 UFuelSandstormComponent 负责；
//   3. SpawnDustPuff / SpawnFlarePuff / SpawnBurst / UpdatePuffPool：循环池生成、模拟（阻力、随风热浮力、近相机淡出、
//      末段淡出、Z 略压扁 0.82）与 ISM 批量变换写回；
//   4. UpdateWheelDustTrails：P11/P19/P27/P28 车轮“roostertail”三层发射器（软尘烟 + 弹道砾石 + 运动模糊沙粒）：
//      按车辆速度/打滑/油门/地表类型（西奈 10 个赛段各自强度与尺寸系数）/AI 系数/车辆画质倍率计算发射预算，
//      距离相机 650m 内的车才参与（防止远处 AI 抢光粒子池），对每条后轮交替采样；
//   5. SetFlarePositions / SetCheckpointMarker / SetCachesVisible / CollectCache / SetCacheCollectedMask / LogSandstormMetrics /
//      GetSandstormDiag：信号弹烟雾位置、检查点标记（主世界门柱 + 信号弹）、主世界燃料缓存显隐/收集，以及沙暴诊断转发。
// ============================================================================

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
#include "FuelGraphics.h"

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildPuffPools
// 作用：创建尘烟/信号弹两套循环粒子池及其 ISM（引擎球体 + 柔边噪声烟材质）：
//   DustPuffISM 880 个（P11 让每辆车都有连续轮尘拖尾，P19 扩到 880 以支撑更密的 roostertail 与砾石落地尘），
//   FlarePuffISM 144 个；所有实例初始放在 z=-50000cm 隐藏。
// 说明：P27 起烟材质混合四个噪声体积贴图（A 轮廓/B 团块/C 丝缕/D 颗粒），缺贴图回退 T_SoftPuff；BaseColor 略提亮让
//   阳照沙尘保持暖色；尘烟 MID 颜色 (0.92,0.84,0.72) 不透明度 0.95，信号弹烟雾 (0.80,0.62,0.42) 不透明度 0.34。
//   末尾调用 BuildWheelSprayPools() 建立 P19 的四套砾石 HISM 与沙粒条带池。
// ----------------------------------------------------------------------------
void AFuelWorld::BuildPuffPools()
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	// P34q：尘团池改用引擎 1m×1m 平面网格做相机朝向广告牌（Material 为 TwoSided，正反两面均可见）
	UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	// P0/P11: pooled dust / flare puffs are engine spheres, so they use the rim-feathered M_SoftPuffBall
	// (Opacity = Tex.R * Opacity * saturate(N.V)^RimPower) — no hard sphere silhouette, reads as a soft dust ball.
	// Falls back to M_SoftSprite then to the old particle master.
	// ── 柔边烟球母材质（Opacity = Tex.R × Opacity × saturate(N·V)^RimPower，消除硬球轮廓）；依次回退 M_SoftSprite、M_FuelParticle ──
	UMaterialInterface* SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftPuffBall.M_SoftPuffBall"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!SoftMaster) SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftSprite.M_SoftSprite"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* SoftTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_SoftPuff.T_SoftPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// P27: M_SoftPuffBall now blends four noise volumes (A silhouette / B lumps / C wisps / D grain) instead of the
	// flat radial T_SoftPuff blob that read as a white half-disc.  Missing ones fall back to T_SoftPuff.
	// ── P27 四张噪声体积贴图（A 轮廓 / B 团块 / C 丝缕 / D 颗粒），取代读起来像白色半圆的平面径向贴图 T_SoftPuff ──
	UTexture* PuffA = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseA.T_PuffNoiseA"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* PuffB = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseB.T_PuffNoiseB"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* PuffC = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseC.T_PuffNoiseC"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* PuffD = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseD.T_PuffNoiseD"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!PuffA) PuffA = SoftTex;
	if (!PuffB) PuffB = SoftTex;
	if (!PuffC) PuffC = SoftTex;
	if (!PuffD) PuffD = SoftTex;
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	UMaterialInterface* PuffMaster = SoftMaster ? SoftMaster : ParticleMaster.Get();
	// ── 烟球材质 MID 工厂：绑定 Tex/TexB/TexC/TexD 四张噪声贴图，BaseColor 略提亮暖色，写入 Opacity ──
	auto MakeMID = [this, SoftTex, PuffA, PuffB, PuffC, PuffD, PuffMaster](const FLinearColor& C, float Op)
	{
		if (!PuffMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(PuffMaster, this);
		if (SoftTex || PuffA)
		{
			if (PuffA) M->SetTextureParameterValue(TEXT("Tex"), PuffA);
			if (PuffB) M->SetTextureParameterValue(TEXT("TexB"), PuffB);
			if (PuffC) M->SetTextureParameterValue(TEXT("TexC"), PuffC);
			if (PuffD) M->SetTextureParameterValue(TEXT("TexD"), PuffD);
			// Soft sprite colour is driven through Emissive; slightly lift the sand hue so sun-lit dust stays warm.
			M->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(C.R * 1.08f, C.G * 1.04f, C.B * 1.0f, 1.f));
			M->SetScalarParameterValue(TEXT("Opacity"), Op);
		}
		else
		{
			M->SetVectorParameterValue(TEXT("BaseColor"), C);
			M->SetScalarParameterValue(TEXT("Opacity"), Op);
		}
		ParticleMIDs.Add(M);
		return M;
	};
	// ── 粒子池 ISM 工厂：创建并注册实例化球体组件，预分配 Count 个实例（藏在 z=-50000cm），无碰撞/不投影/不影响距离场 ──
	auto MakePoolISM = [this, Sphere, PlaneMesh](const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count)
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
		return ISM;
	};

	// ── 池容量：尘烟 1400 个（P34 放大加密体积云：更大的烟团 + 更长寿命需要更多槽位）、信号弹烟雾 144 个 ──
	const int32 DustCount = 1400, FlareCount = 144; // P11: 128 -> 384 so every car can carry a continuous wheel dust trail
	// P19: 384 -> 512 -> 640 so the denser roostertail plume + gravel impact puffs never starve each other
	// soft radial sprite: lower opacity + smaller footprint than the old opaque-looking spheres
	// P11: brighter, denser warm dust so the wheel trail reads against sun-lit sand (was 0.30 opacity, too faint).
	// ── 尘烟材质与信号弹烟雾材质（信号弹烟雾更暗更淡），并初始化池数组与默认隐藏变换 ──
	DustPuffMID = MakeMID(FLinearColor(0.92f, 0.84f, 0.72f), 0.95f);
	// P34q：尘团池用 Plane 网格（相机朝向广告牌，见 UpdatePuffPool）；信号弹烟雾仍用球体
	DustPuffISM = MakePoolISM(TEXT("DustPuffISM"), PlaneMesh ? PlaneMesh : Sphere, DustPuffMID, DustCount);
	FlarePuffISM = MakePoolISM(TEXT("FlarePuffISM"), Sphere, MakeMID(FLinearColor(0.80f, 0.62f, 0.42f), 0.34f), FlareCount);
	DustPool.SetNum(DustCount); FlarePool.SetNum(FlareCount);
	DustPoolTransforms.SetNum(DustCount); FlarePoolTransforms.SetNum(FlareCount);
	for (int32 I = 0; I < DustCount; ++I) DustPoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < FlareCount; ++I) FlarePoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	// P19: gravel-chunk pools (4 tumbling scanned-stone ISMs) + sand-grain streak pool (FuelWorldWheelSpray.cpp)
	// ── P19 车轮抛射池：四套翻滚砾石 HISM + 沙粒运动模糊条带池（FuelWorldWheelSpray.cpp）──
	BuildWheelSprayPools();
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateParticles
// 作用：天气粒子与后处理相机参数每帧更新（在 Tick 中调用）。
//   1) 取玩家相机位置/旋转/视场角与视口宽高比，算出前/右/上基向量与 TanH/TanV，写入 StarMID 与 CelestialMID
//      （相机基向量），并计算 CelestialMID 的 SunVignette（视线越朝向太阳越大 × 太阳在地平线以上 × 晴天 1.0/其他天气 0.55）；
//   2) Dt<=0 直接返回；累计 ParticleTime；
//   3) 雷雨：650 个雨滴沿风向斜落（速度 2700..3900cm/s），在相机周围 ±38m×±18m 盒形区域折返（Wrap），
//      用 MakeFromZ 对准速度方向、缩放 (0.018,0.018,0.8×尺寸) 拉成长条，批量写回 RainISM；
//   4) 暴风雪：520 个雪花随风漂移并带正弦摆动（±55cm/s），速度 230..420cm/s 下落，随机旋转，批量写回 SnowISM；
//   5) 沙尘暴视觉由 UFuelSandstormComponent 驱动（流沙条带、沙幕、飞石、游走龙卷风、地表沙粒堆积）。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateParticles(float Dt)
{
	// ── 取玩家相机位置（无相机时回退为玩家 Pawn 位置 + 4m 高），并记录到 LastCamPos 供粒子近相机淡出使用 ──
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	FVector CamPos = LastCamPos;
	if (PCM) CamPos = PCM->GetCameraLocation();
	else if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) CamPos = Pawn->GetActorLocation() + FVector(0.f, 0.f, 400.f);
	LastCamPos = CamPos;
	// P14 starfield: hand the post-process blendable the live camera basis so each pixel can rebuild its world-space
	// view ray (the material multiplies NDC by TanH/TanV and adds it to CamFwd along CamRight/CamUp).
	// P27: the M_FuelCelestial blendable (sun/moon discs + facing-sun vignette) consumes the same basis.
	// ── P14/P27：把实时相机基向量（前/右/上）与 TanH/TanV 写入星空与天体后处理材质，供每个像素重建世界空间视线 ──
	if (StarMID || CelestialMID)
	{
		FRotator CamRot = FRotator::ZeroRotator;
		float FovDeg = 75.f; // PlayerCameraManager FOV is the horizontal field of view
		if (PCM) { CamRot = PCM->GetCameraRotation(); FovDeg = PCM->GetFOVAngle(); }
		float Aspect = 16.f / 9.f;
		if (GEngine && GEngine->GameViewport)
		{
			FVector2D VpSz(0.f, 0.f);
			GEngine->GameViewport->GetViewportSize(VpSz);
			if (VpSz.Y > 1.f) Aspect = static_cast<float>(VpSz.X / VpSz.Y);
		}
		const FRotationMatrix RM(CamRot);
		const FVector FwdAxis = RM.GetUnitAxis(EAxis::X), RightAxis = RM.GetUnitAxis(EAxis::Y), UpAxis = RM.GetUnitAxis(EAxis::Z);
		const float TanH = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDeg, 30.f, 140.f) * 0.5f));
		const float TanV = TanH / FMath::Max(Aspect, 0.3f);
		const FLinearColor FwdC(FwdAxis.X, FwdAxis.Y, FwdAxis.Z, 0.f), RightC(RightAxis.X, RightAxis.Y, RightAxis.Z, 0.f), UpC(UpAxis.X, UpAxis.Y, UpAxis.Z, 0.f);
		if (StarMID)
		{
			StarMID->SetVectorParameterValue(TEXT("CamFwd"), FwdC);
			StarMID->SetVectorParameterValue(TEXT("CamRight"), RightC);
			StarMID->SetVectorParameterValue(TEXT("CamUp"), UpC);
			StarMID->SetScalarParameterValue(TEXT("TanH"), TanH);
			StarMID->SetScalarParameterValue(TEXT("TanV"), TanV);
		}
		if (CelestialMID)
		{
			CelestialMID->SetVectorParameterValue(TEXT("CamFwd"), FwdC);
			CelestialMID->SetVectorParameterValue(TEXT("CamRight"), RightC);
			CelestialMID->SetVectorParameterValue(TEXT("CamUp"), UpC);
			CelestialMID->SetScalarParameterValue(TEXT("TanH"), TanH);
			CelestialMID->SetScalarParameterValue(TEXT("TanV"), TanV);
			// P27 facing-sun vignette: ramps up as the view axis turns toward the sun while it is above the horizon
			// ── P27 面向太阳晕影：视线与太阳夹角越小（Facing→1）越强，还需太阳在地平线以上；晴天满强度，其他天气 0.55 ──
			const float Facing = FMath::Clamp(FVector::DotProduct(FwdAxis, SunDir), 0.f, 1.f);
			const float SunUp = FMath::Clamp(SunElevationDeg / 5.f, 0.f, 1.f);
			const float WxVig = (TargetWeather == EFuelWeather::Clear) ? 1.f : 0.55f;
			const float SunVig = FMath::SmoothStep(0.58f, 0.94f, Facing) * SunUp * WxVig;
			CelestialMID->SetScalarParameterValue(TEXT("SunVignette"), SunVig);
		}
	}
	// ── Dt<=0（仅刷新相机参数）时不再推进粒子 ──
	if (Dt <= 0.f) return;
	ParticleTime += Dt;
	const float T = ParticleTime;
	const FVector Wind(CurWindX, CurWindY, 0.f);

	// ── 环绕折返：粒子飞出以相机为中心（加 CenterOffset）的盒形区域后从另一侧回绕，保证相机周围始终粒子充足 ──
	auto Wrap = [&CamPos](FVector& P, const FVector& Half, const FVector& CenterOffset)
	{
		const FVector C = CamPos + CenterOffset;
		FVector O = P - C;
		if (O.X > Half.X) O.X -= Half.X * 2.f; else if (O.X < -Half.X) O.X += Half.X * 2.f;
		if (O.Y > Half.Y) O.Y -= Half.Y * 2.f; else if (O.Y < -Half.Y) O.Y += Half.Y * 2.f;
		if (O.Z > Half.Z) O.Z -= Half.Z * 2.f; else if (O.Z < -Half.Z) O.Z += Half.Z * 2.f;
		P = C + O;
	};

	// ── 雷雨：650 个雨滴（拉伸立方体）随风斜落并折返，用 MakeFromZ 对齐速度方向 ──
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

	// ── 暴风雪：520 个雪花（球体）随风流与正弦摆动飘落，绕 Z 自转，尺寸带呼吸变化 ──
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

	// Sandstorm weather visuals are driven by UFuelSandstormComponent (blowing sand streaks, veils, flying stones,
	// roaming tornado funnels and dynamic surface drifts), integrated in Tick.
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SpawnDustPuff
// 作用：从尘烟池按循环游标 DustCursor 取下一个槽位并覆盖为新的活跃粒子（位置/初速度/寿命/起始与终止尺寸）。
// 说明：池满时直接覆盖最旧的粒子（环形缓冲），保证发射永不失败、无动态分配。
// ----------------------------------------------------------------------------
void AFuelWorld::SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm, const FVector& Carry)
{
	if (DustPool.Num() == 0) return;
	FPuff& P = DustPool[DustCursor % DustPool.Num()];
	DustCursor = (DustCursor + 1) % DustPool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
	P.Carry = Carry;
	// P34: random tumble pose + ellipsoid proportions + seed so every puff is a differently shaped rolling billow
	// ── P34：随机初始朝向 + 慢速翻滚轴 + 三轴椭球比例 + 湍流相位种子，让每团烟形状各异、边升边滚 ──
	const FVector RA(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.6f, 0.6f));
	P.Rot = FQuat(RA.GetSafeNormal(), FMath::FRandRange(0.f, 2.f * PI));
	if (RA.IsNearlyZero()) P.Rot = FQuat::Identity;
	P.SpinAxis = FVector(FMath::FRandRange(-0.7f, 0.7f), FMath::FRandRange(-0.7f, 0.7f), 1.f).GetSafeNormal();
	P.SpinRate = FMath::FRandRange(-0.55f, 0.55f);
	// ── P34s 广告牌椭团比例（宽 0.80..1.36 / 高 0.78..1.16）：拉长/压扁的团更容易和邻团咬合成片，而不是一个个圆球 ──
	const float AX = FMath::FRandRange(0.80f, 1.36f), AY = FMath::FRandRange(0.78f, 1.16f), AZ = FMath::FRandRange(0.82f, 1.02f);
	P.Aspect = FVector(AX, AY, AZ);
	P.Seed = FMath::FRand();
}

// 信号弹烟雾池生成：同上，按 FlareCursor 环形覆盖（带发光色的细高烟雾柱）
void AFuelWorld::SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (FlarePool.Num() == 0) return;
	FPuff& P = FlarePool[FlareCursor % FlarePool.Num()];
	FlareCursor = (FlareCursor + 1) % FlarePool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SpawnBurst
// 作用：在 Pos 处向四周（随机方位角、水平 180..620cm/s、竖直 260..700cm/s，均按 Scale 缩放）一次性喷出 Count 个
//   信号弹池烟雾粒子（寿命 0.8..1.5s，尺寸 16→46cm × Scale），用于撞击/落地/爆炸式尘烟爆发。
// ----------------------------------------------------------------------------
void AFuelWorld::SpawnBurst(const FVector& Pos, int32 Count, float Scale)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const float Ang = FMath::FRandRange(0.f, 2.f * PI);
		const float Spd = FMath::FRandRange(180.f, 620.f) * Scale;
		const FVector V(FMath::Cos(Ang) * Spd, FMath::Sin(Ang) * Spd, FMath::FRandRange(260.f, 700.f) * Scale);
		SpawnFlarePuff(Pos + FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), 60.f), V, FMath::FRandRange(0.8f, 1.5f), 16.f * Scale, 46.f * Scale);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdatePuffPool
// 作用：推进尘烟池或信号弹池并写回 ISM：非活跃/寿命到期的粒子移到 z=-50000cm 隐藏；活跃粒子 aging、位置积分、
//   速度按 exp(-1.15Dt) 衰减；P26 热浮力随风力变化（无风仅 8cm/s²、大风 70cm/s²），且风力 <0.30 时限制上升速度
//   （“无风的情况下不要扬太高”，烟团贴近地面停留）；尺寸按 sqrt(寿命比) 从 StartSize 膨胀到 EndSize ×0.78；
//   近相机淡出（尘烟池 3m→0.7m，信号弹池 7.5m→1.8m 内尺寸线性缩到 0，避免烟雾糊满镜头）；寿命最后 28% 线性缩小淡出；
//   最终以 (S, S, 0.82S) 略压扁的缩放写入变换并批量更新 ISM。
// ----------------------------------------------------------------------------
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
		// ── 更新年龄，超寿命则失活并隐藏 ──
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			P.bActive = false;
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		// 判空已在上方完成，这里确定当前池类型（尘烟池启用 P34 翻滚/湍流/贴地约束）
		const bool bDustPool = (&Pool == &DustPool);
		const float WindK = FMath::Clamp(FMath::Sqrt(CurWindX * CurWindX + CurWindY * CurWindY) / 900.f, 0.f, 1.f);
		if (bDustPool)
		{
			// ── P34 湍流卷吸：以年龄+种子驱动的正弦加速度，让相邻烟团互相掺混、左右摆动、边升边滚 ──
			const float Ph = P.Seed * 6.2831853f;
			const float Sw = 140.f;
			P.Vel.X += (FMath::Sin(P.Age * 3.1f + Ph) + 0.45f * FMath::Sin(P.Age * 5.3f + Ph * 2.7f)) * Sw * Dt;
			P.Vel.Y += (FMath::Cos(P.Age * 2.7f + Ph * 1.7f) + 0.45f * FMath::Cos(P.Age * 4.6f + Ph * 3.1f)) * Sw * Dt;
			P.Vel.Z += FMath::Sin(P.Age * 2.4f + Ph * 2.3f) * 42.f * Dt;
		}
		if (bDustPool)
		{
			// ── P34u 抛射“加力段”：出轮后头 0.09s 内沿当前相对速度方向再加速度（轮胎把沙尘甩出去的二次加速），
			//    随后按 1.45/s 的阻力衰减 → 甩出有冲劲、到顶点后自然失速散开 ──
			if (P.Age < 0.09f)
			{
				const float VS = P.Vel.Size();
				if (VS > 1.f) P.Vel += (P.Vel / VS) * (1400.f * Dt);
			}
			// ── P34u 双分量运动：Carry = 车速尾流携带（只继承 30..55% 车速、以 0.10/s 缓慢衰减，车会很快把它甩在身后）；
			//    Vel = 相对抛射速度（初速向后上方，1.45/s 阻力快速衰减 → 世界系里刚出轮接近静止，之后慢慢向前漂散）──
			P.Carry *= FMath::Exp(-0.10f * Dt);
			P.Vel *= FMath::Exp(-1.45f * Dt);
			P.Pos += (P.Carry + P.Vel) * Dt;
		}
		else
		{
			P.Pos += P.Vel * Dt;
			P.Vel *= FMath::Exp(-1.15f * Dt);
		}
		// P26 ("无风的情况下不要扬太高"): thermal lift follows the wind — calm air barely lifts the plume (10 cm/s²
		// vs 70), and with no wind the upward speed is capped while the puff still lingers low over the ground.
		// ── P26 热浮力随风力：WindK = 风速/9m/s（0..1），加速度 8 + 62×WindK cm/s²（无风时几乎不上升）──
		P.Vel.Z += (8.f + 62.f * WindK) * Dt;
		// ── 微风/无风时钳制上升速度（P34r：0 风上限 170→320cm/s，随风力升到 470；既保留“无风不扬太高”，又能堆出参考图那样高高扬起的浓密云墙）──
		if (WindK < 0.30f) P.Vel.Z = FMath::Min(P.Vel.Z, FMath::Lerp(320.f, 470.f, WindK / 0.30f));
		const float T = P.Age / P.Life;
		// ── P34 尺寸曲线：1-(1-T)^1.9，出生后迅速膨大再趋缓（云团主体快速成形，尾段缓慢摊开）──
		const float Grow = 1.f - FMath::Pow(1.f - T, 1.9f);
		// ── P34s 单团尺寸上限 520→460cm（主团上限随级配缩小，避免大圆球排排站）──
		float Size = FMath::Min(FMath::Lerp(P.StartSize, P.EndSize, Grow), 460.f);
		// ── P34u 贴地约束：尘烟牌中心不低于“地形高 + 0.38×尺寸”（原 0.30），广告牌底部不再插进地面切出“平贴地的深色块” ──
		if (bDustPool)
		{
			const float FloorZ = FFuelTerrain::HeightCm(P.Pos.X, P.Pos.Y) + Size * 0.38f;
			if (P.Pos.Z < FloorZ)
			{
				P.Pos.Z = FloorZ;
				if (P.Vel.Z < 0.f) P.Vel.Z *= -0.15f;
			}
		}
		// P0: near-camera fade - a puff that drifts inside the lens shrinks away instead of blanketing the screen.
		// P11: the chase camera rides inside the wheel-dust plume, so dust only fades within ~3 m of the lens.
		// ── 近相机淡出距离：尘烟池 300→70cm，信号弹池 750→180cm ──
		const float FadeStart = bDustPool ? 300.f : 750.f;
		const float FadeEnd = bDustPool ? 70.f : 180.f;
		const float CamDist = FVector::Dist(P.Pos, LastCamPos);
		if (CamDist < FadeStart) Size *= FMath::Clamp((CamDist - FadeEnd) / (FadeStart - FadeEnd), 0.f, 1.f);
		// ── 末段淡出：寿命最后 30% 平滑缩到 0（smoothstep），避免大烟团突然消失 ──
		float Fade = 1.f;
		if (T > 0.70f)
		{
			const float K = FMath::Clamp((1.f - T) / 0.30f, 0.f, 1.f);
			Fade = FMath::Max(0.02f, K * K * (3.f - 2.f * K));
		}
		const float S = (Size / 100.f) * Fade;
		if (bDustPool)
		{
			// ── P34q 尘团：相机朝向广告牌（Plane 网格，本地 +Z 为法线、XY 为贴图平面）──
			//   把每个烟团每帧转向相机，让 sprite 的絮状剪影与内部花椰菜细节完整可见（球体会被球轮廓裁成圆球）；
			//   平面本地 +Y 尽量对齐世界上方（烘焙的“顶亮底暗”受光才正确），再叠加每团固定随机滚转 + 缓慢自转
			FVector ToCam = LastCamPos - P.Pos;
			if (!ToCam.Normalize()) ToCam = FVector(0.f, 0.f, 1.f);
			FVector XHint = FVector::CrossProduct(FVector::UpVector, ToCam);
			if (XHint.SizeSquared() < 1e-6f) XHint = FVector(1.f, 0.f, 0.f);
			const FQuat Face = FRotationMatrix::MakeFromZX(ToCam, XHint).ToQuat();
			const float Roll = FMath::Clamp((P.Seed * 2.f - 1.f) * 0.40f + P.SpinRate * P.Age * 0.30f, -0.70f, 0.70f);
			const FQuat Q = Face * FQuat(FVector(0.f, 0.f, 1.f), Roll);
			Xf[I] = FTransform(Q, P.Pos, FVector(S * P.Aspect.X, S * P.Aspect.Y, 1.f));
		}
		else
		{
			// ── 信号弹烟雾：保持原样（无旋转，Z 压扁 0.82 贴近地面）──
			Xf[I] = FTransform(FQuat::Identity, P.Pos, FVector(S, S, S * 0.82f));
		}
	}
	ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateWheelDustTrails
// 作用：车轮“roostertail”拖尾三层发射器的主体（每帧在 Tick 中调用，FuelWorldWheelSpray.cpp 提供砾石/沙粒的生成与推进）。
// 流程：1) 遍历所有 AFuelVehicle：车速 <3m/s、后轴双轮离地、距相机 >650m 的车辆跳过；用最近的后轮接地点查询西奈赛段
//      并取该赛段的强度系数 SurfInten 与尺寸系数 SurfSize（SS1..SS10：海岸/沙丘/峡谷/珊瑚海岸/干谷/盐碱地/山地/迷宫/
//      碎石/城市）；
//   2) 计算速度因子 SpeedF（0..94km/h）、侧滑因子 SlipF（横向滑移 8m/s 封顶）、油门挖掘力 PowF（油门平滑值 + 氮气 0.35，
//      AI 车 ×0.7），得到三层发射速率：尘烟 Rate = 48+92·速度+82·打滑+56·油门、砾石 GritRate = 9+38·速度+22·打滑+26·油门、
//      沙粒 GrainRate = 110+540·速度+175·打滑+195·油门，再乘地表强度系数；
//   3) 可选环境变量 FR_DUST_LOG=1 时每 0.5s 打印一层诊断（活跃尘烟/近距离数量/ youngest 年龄/尺寸/砾石与沙粒占用）；
//   4) 按发射速率的加权随机挑选车辆（PickTrail），后轮左右交替（PickWheel，若该轮离地则切换另一轮），全部预算乘以
//      P27 车辆单独画质倍率 FFuelGraphics::GetVehicleFxScale()，用累加器按整数发射（单帧上限防卡顿爆发）：
//      - 尘烟层：在接地点上方抬升一个显示半径（避免球心低于地面被切出硬边椭圆）生成柔边烟团，速度 = 车速 9..21% +
//        向后 100..260cm/s + 侧向（车速侧滑 35% + 侧扇 ±(55+70·打滑)）+ 向上 180..420cm/s + 风 35%；寿命 0.95..1.65s，
//        膨胀 2.6..3.8 倍（P28 收紧增长与寿命，让拖尾在追尾视角下连续贴地而不是散成团块）；
//      - 砾石层：EmitWheelGrit（FuelWorldWheelSpray.cpp）；
//      - 沙粒层：EmitWheelGrain（FuelWorldWheelSpray.cpp）。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateWheelDustTrails(float Dt)
{
	if (Dt <= 0.f || DustPool.Num() == 0 || !GetWorld()) return;
	// Sinai surface response SS1..SS10: coastal, dunes, canyon, coral coast, wadi, salt pan, mountain, maze, gravel, city.
	// ── 西奈 SS1..SS10 地表响应系数：海岸/沙丘/峡谷/珊瑚海岸/干谷/盐碱地/山地/迷宫/碎石/城市 ──
	static const float SurfInten[10] = { 0.85f, 1.00f, 0.75f, 0.85f, 0.55f, 0.60f, 0.80f, 1.00f, 0.85f, 0.25f };
	static const float SurfSize[10] = { 0.95f, 1.15f, 0.85f, 0.95f, 0.70f, 0.80f, 0.85f, 1.15f, 0.90f, 0.60f };
	// P19 roostertail: one emitter entry per car carries all three layer rates (soft dust plume / gravel / sand grains).
	struct FTrailVeh { AFuelVehicle* V; float Rate; float GritRate; float GrainRate; float Inten; float Size; };
	TArray<FTrailVeh, TInlineAllocator<12>> Trail;
	float TotalRate = 0.f, TotalGrit = 0.f, TotalGrain = 0.f;
	for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
	{
		AFuelVehicle* V = *It;
		if (!V) continue;
		const float Spd = V->GetVelocityM().Size(); // m/s
		// ── 车速低于约 11km/h 或后轴双轮离地：不发射尾流 ──
		if (Spd < 3.f) continue;                    // < ~11 km/h: no rooster tail
		if (!V->IsWheelGrounded(2) && !V->IsWheelGrounded(3)) continue; // rear axle airborne
		// keep the pool for cars near the camera (far AI cars must not eat the 384 slots)
		// ── 只让距相机 650m 内的车辆参与（远处 AI 车不能抢光粒子池）──
		if (FVector::DistSquared(V->GetActorLocation(), LastCamPos) > FMath::Square(65000.f)) continue;
		int32 Sg = 0; float Dcm = 0.f;
		const FVector C0 = V->GetWheelContactWorld(V->IsWheelGrounded(2) ? 2 : 3);
		// ── 用后轮接地点查询所属西奈赛段（0..9），取该赛段的地表强度/尺寸系数（非西奈地图用 0.80/0.95）──
		FFuelTerrain::SinaiNearest(C0.X, C0.Y, Sg, Dcm);
		const bool bSinai = FFuelTerrain::IsSinaiX(C0.X);
		Sg = FMath::Clamp(Sg, 0, 9);
		const float Inten = bSinai ? SurfInten[Sg] : 0.80f;
		const float SizeK = bSinai ? SurfSize[Sg] : 0.95f;
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);        // 0 .. ~94 km/h
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f); // lateral slide (m/s)
		// digging force: throttle (+ boost) is what actually rips the surface up (launch / corner exit), coasting is calmer
		// ── 油门挖掘力：油门 (+ 氮气 0.35) 决定刨起量（起步/出弯更猛，滑行时更小）；AI 车与地表系数再缩放 ──
		const float PowF = FMath::Clamp(FMath::Max(V->ThrottleSmoothed, 0.f) + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);
		const float CarK = (V->IsAIDriven() ? 0.7f : 1.f) * Inten;
		// open-source style particle emission budget: f(speed, drift, throttle, surface); AI cars kick up a little less
		// P19 pass 2: plume / gravel / grain budgets raised so the roostertail reads at chase-cam distance
		// ── P34n 三层发射速率（粒子/秒）：烟尘继续加密（云墙要连成一片，不能看出来是一颗颗独立烟球）──
		const float Rate = (240.f + 380.f * SpeedF + 230.f * SlipF + 220.f * PowF) * CarK;
		const float GritRate = (16.f + 58.f * SpeedF + 30.f * SlipF + 42.f * PowF) * CarK;
		const float GrainRate = (70.f + 320.f * SpeedF + 130.f * SlipF + 130.f * PowF) * CarK;
		Trail.Add({ V, Rate, GritRate, GrainRate, Inten, SizeK });
		TotalRate += Rate; TotalGrit += GritRate; TotalGrain += GrainRate;
	}
	// QA diag (`FR_DUST_LOG=1`): how many cars emit, emission budget and live puffs.
	{
		static float DustLogAcc = 0.f;
		if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_DUST_LOG")).IsEmpty())
		{
			DustLogAcc += Dt;
			if (DustLogAcc >= 0.5f)
			{
				int32 NearCnt = 0, Active = 0; float MinAge = 1e9f; FVector YP = FVector::ZeroVector; float YSz = 0.f, YD = 0.f;
				for (const FPuff& P : DustPool) if (P.bActive) { ++Active; const float D = FVector::Dist(P.Pos, LastCamPos); if (D < 1500.f) ++NearCnt; if (P.Age < MinAge) { MinAge = P.Age; YP = P.Pos; YSz = P.StartSize; YD = D; } }
				int32 GritActive = 0, GrainActive = 0;
				for (const TArray<FSprayGrit>& GP : GritPools) for (const FSprayGrit& G : GP) if (G.bActive) ++GritActive;
				for (const FSprayGrain& S : GrainPool) if (S.bActive) ++GrainActive;
				int32 GritSlots = 0;
				for (const TArray<FSprayGrit>& GP : GritPools) GritSlots += GP.Num();
				UE_LOG(LogTemp, Display, TEXT("[FR-DUST] trail=%d active=%d near15m=%d young age=%.2f startSz=%.0f camDist=%.0f | grit=%d/%d grain=%d/%d rates=%.0f/%.0f/%.0f"),
					Trail.Num(), Active, NearCnt, MinAge, YSz, YD, GritActive, GritSlots, GrainActive, GrainPool.Num(), TotalRate, TotalGrit, TotalGrain);
				DustLogAcc = 0.f;
			}
		}
	}
	if (Trail.Num() == 0 || TotalRate <= 0.f) { WheelDustAccum = 0.f; WheelGritAccum = 0.f; WheelGrainAccum = 0.f; return; }

	// weighted emitter pick across the nearby cars (Layer: 0 = dust plume, 1 = gravel, 2 = sand grains)
	// ── 按指定层的发射速率加权随机挑选一台车 ──
	auto PickTrail = [&Trail](int32 Layer) -> const FTrailVeh&
	{
		float Total = 0.f;
		for (int32 I = 0; I < Trail.Num(); ++I) Total += (Layer == 0) ? Trail[I].Rate : (Layer == 1) ? Trail[I].GritRate : Trail[I].GrainRate;
		float Pick = FMath::FRand() * Total;
		for (int32 I = 0; I < Trail.Num(); ++I)
		{
			Pick -= (Layer == 0) ? Trail[I].Rate : (Layer == 1) ? Trail[I].GritRate : Trail[I].GrainRate;
			if (Pick <= 0.f) return Trail[I];
		}
		return Trail.Last();
	};
	// alternate rear wheels; fall back to the other side / last contact if one wheel is light
	// ── 后轮（2 左 / 3 右）交替选择；选中的轮子离地则回退到另一侧或最后接地点 ──
	auto PickWheel = [](AFuelVehicle* V, int32& Counter) -> int32
	{
		int32 Wheel = 2 + (Counter++ & 1);
		if (!V->IsWheelGrounded(Wheel)) Wheel = (Wheel == 2) ? 3 : 2;
		if (!V->IsWheelGrounded(Wheel)) Wheel = V->IsWheelGrounded(2) ? 2 : 3;
		return Wheel;
	};

	// ---- layer 1: soft dust plume ----
	// P27: vehicle-only quality tier scales the whole wheel-FX emission budget (LOW 0.5x .. ULTRA 1.25x)
	// ── P27 车辆单独画质档位：缩放全部车轮特效发射预算（LOW 0.5× .. ULTRA 1.25×）──
	const float VehFx = FFuelGraphics::GetVehicleFxScale();
	// ── P34 单帧上限抬到 20×VehFx：高帧率下也要喂饱更大更密的体积尘云 ──
	WheelDustAccum = FMath::Min(WheelDustAccum + TotalRate * Dt * VehFx, 20.f * VehFx); // cap the burst after a long frame hitch
	// ── 第 1 层：柔边伪体积尘烟团（每次累加器 ≥1 发射一个）──
	while (WheelDustAccum >= 1.f)
	{
		WheelDustAccum -= 1.f;
		const FTrailVeh& E = PickTrail(0);
		AFuelVehicle* V = E.V;
		const float Spd = V->GetVelocityM().Size();
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		const int32 Wheel = PickWheel(V, WheelDustWheel);
		const FVector C = V->GetWheelContactWorld(Wheel);
		const FVector Vcm = V->GetVelocityM() * 100.f;
		const FVector FwdCm = V->GetForward2D() * 100.f;
		const FVector Right2D = V->GetRight2D();
		const float LatV = FVector::DotProduct(Vcm, Right2D); // cm/s sideways -> rooster-tail side spray
		// ── P34e 尺寸（云团改为紧跟车尾，不再靠超大尺寸补偿可见性）：起始直径 0.6..1.1m × 地表/速度/侧滑系数（SS2 高速约 0.9~1.6m），
		//    终态再膨大 1.9..2.7 倍 → 1.7~4.2m 的翻滚云团错落叠在车尾，形成贴车的浓密体积云尾巴 ──
		// ── P34q：改为广告牌后 sprite 实体只占贴图中间约 55%（球体时圆心填满整个轮廓），整体尺寸 ×1.75 保持屏幕上的云团体量 ──
		const float SizeM = E.Size * (0.88f + 0.36f * SpeedF + 0.28f * SlipF) * 1.75f;
		// ── P34n 三级拼装花椰菜云：主团 0.62..1.04m（体积主体）+ 小花椰菜团 0.18..0.46m（44%）+ 细絮团 0.11..0.24m（16%）
		//    P34n：主团更大、侧向扇散收窄、抖动减小 → 烟团彼此重叠连成一片浓密云墙，而不是散开成一颗颗“空壳”──
		// ── P34t 级配回调：细絮团 20%（<0.20）+ 小花椰菜团 48%（<0.68）+ 主团 32%（P34s 24/52/24 时云柱偏细偏高）──
		const float TierR = FMath::FRand();
		const bool bTiny = TierR < 0.20f;
		const bool bFloret = !bTiny && TierR < 0.68f;
		float StartSz, EndSz, Life, Lift, SideFanAmp, SideOff, JitR;
		if (bTiny)
		{
			StartSz = FMath::FRandRange(11.f, 24.f) * SizeM;
			EndSz = StartSz * FMath::FRandRange(1.6f, 2.3f);
			Life = FMath::Lerp(0.36f, 0.62f, SpeedF) * FMath::FRandRange(0.80f, 1.20f);
			Lift = FMath::FRandRange(15.f, 190.f) + StartSz * 0.42f;
			SideFanAmp = 85.f + 130.f * SlipF;
			SideOff = FMath::FRandRange(-55.f, 55.f);
			JitR = 45.f;
		}
		else if (bFloret)
		{
			StartSz = FMath::FRandRange(18.f, 46.f) * SizeM;
			EndSz = StartSz * FMath::FRandRange(1.7f, 2.3f);
			Life = FMath::Lerp(0.46f, 0.80f, SpeedF) * FMath::FRandRange(0.80f, 1.20f);
			Lift = FMath::FRandRange(20.f, 170.f) + StartSz * 0.42f;
			SideFanAmp = 70.f + 120.f * SlipF;
			SideOff = FMath::FRandRange(-45.f, 45.f);
			JitR = 38.f;
		}
		else
		{
			StartSz = FMath::FRandRange(54.f, 88.f) * SizeM;
			EndSz = StartSz * FMath::FRandRange(1.8f, 2.35f);
			Life = FMath::Lerp(0.95f, 1.55f, SpeedF) * FMath::FRandRange(0.80f, 1.15f);
			Lift = StartSz * 0.42f * FMath::FRandRange(0.92f, 1.12f);
			SideFanAmp = 55.f + 80.f * SlipF;
			SideOff = FMath::FRandRange(-30.f, 30.f);
			JitR = 26.f;
		}
		const FVector Jit(FMath::FRandRange(-JitR, JitR), FMath::FRandRange(-JitR, JitR), 0.f);
		// ── 出生抬升：球体半径约 0.5×StartSz，抬高 0.42×StartSz 保证出生瞬间不切地；之后由 UpdatePuffPool 贴地约束接管 ──
		// ── P34g 初速：Carry = 车速 95..101%（贴近车尾的尾流携带：高速下烟团也咬在车后 1~3m，不再被甩出追随相机画面）；
		//    相对速度 Vel = 轻微后抛 15..160 ×（0.6+0.5·速度）+ 侧向侧滑/扇散 ±SideFanAmp + 上抛（小花椰菜团 300..820 / 大团 180..560）──
		// ── P34t 上抛速度：细絮团 240..640 / 小花椰菜团 250..700 / 主团 290..800，整体再乘 (0.75+0.40·速度+0.30·打滑) → 云墙高度介于 P34r 与 P34s 之间 ──
		const float UpLo = bTiny ? 240.f : (bFloret ? 250.f : 290.f);
		const float UpHi = bTiny ? 640.f : (bFloret ? 700.f : 800.f);
		const float SideFan = FMath::FRandRange(-1.f, 1.f) * SideFanAmp;
		// ── P34u 修正甩尘物理：沙子/烟尘必须是从车轮“向后甩出去”的抛射体，而不是从车后方飘出来 ──
		//   ① 动量：尘团只继承 30..55% 车速（Carry 缓慢衰减 0.10/s），不再 1:1 跟着车飘；
		//   ② 初速：沿车后方向（±扇散）相对车体 0.30..0.62×车速 + 90..300cm/s 的后抛速度，叠加侧滑/扇散侧向与 240..800 上抛
		//      → 世界系里刚出轮时几乎“定在甩出点”，随后被车甩在身后形成拖尾云墙；
		//   ③ 加速度：出轮后 0.09s 内沿抛射方向再加力 1400cm/s²（轮胎甩出的二次加速，见 UpdatePuffPool），
		//      之后靠 1.45/s 阻力衰减 + 浮力（8+62·WindK）继续上升 + 湍流摆动 → “甩出→加速→减速→消散”完整曲线 ──
		const FVector Carry = Vcm * FMath::FRandRange(0.30f, 0.55f) + FVector(CurWindX, CurWindY, 0.f) * 0.25f;
		const float CarSpeed = Vcm.Size();
		const float BackSpd = CarSpeed * FMath::FRandRange(0.30f, 0.62f) + FMath::FRandRange(90.f, 300.f);
		const float FanYaw = FMath::DegreesToRadians(FMath::FRandRange(-1.f, 1.f) * (10.f + 12.f * SlipF));
		const FVector BackDir = (-FwdCm * FMath::Cos(FanYaw) + Right2D * FMath::Sin(FanYaw)).GetSafeNormal();
		const FVector PuffVel = BackDir * BackSpd
			+ Right2D * (LatV * 0.30f + SideFan + SideOff)
			+ FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(UpLo, UpHi) * (0.75f + 0.40f * SpeedF + 0.30f * SlipF));
		// ── 生成烟团：接地点 + 随机抖动 + 抬升；Carry 让云团跟随车尾翻卷 ──
		SpawnDustPuff(C + Jit + FVector(0.f, 0.f, Lift), PuffVel, Life, StartSz, EndSz, Carry);
	}

	// ---- layer 2: ballistic gravel chunks (FuelWorldWheelSpray.cpp) ----
	WheelGritAccum = FMath::Min(WheelGritAccum + TotalGrit * Dt * VehFx, 14.f * VehFx);
	// ── 第 2 层：弹道砾石（翻滚扫描石网格，见 FuelWorldWheelSpray.cpp EmitWheelGrit）──
	while (WheelGritAccum >= 1.f)
	{
		WheelGritAccum -= 1.f;
		const FTrailVeh& E = PickTrail(1);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		EmitWheelGrit(V, PickWheel(V, WheelGritWheel), E.Inten, E.Size, SpeedF, SlipF);
	}

	// ---- layer 3: motion-blurred sand grain streaks (FuelWorldWheelSpray.cpp) ----
	WheelGrainAccum = FMath::Min(WheelGrainAccum + TotalGrain * Dt * VehFx, 90.f * VehFx);
	// ── 第 3 层：运动模糊沙粒条带（见 FuelWorldWheelSpray.cpp EmitWheelGrain）──
	while (WheelGrainAccum >= 1.f)
	{
		WheelGrainAccum -= 1.f;
		const FTrailVeh& E = PickTrail(2);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		EmitWheelGrain(V, PickWheel(V, WheelGrainWheel), E.Inten, E.Size, SpeedF, SlipF);
	}
}

// 设置信号弹烟雾位置列表：非空即激活（Tick 中沿每个位置持续喷出上升烟雾）
void AFuelWorld::SetFlarePositions(const TArray<FVector>& Positions)
{
	FlarePositions = Positions;
	bFlareActive = Positions.Num() > 0;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SetCheckpointMarker
// 作用：显示/隐藏某赛事第 ControlIdx 个控制点的检查点标记：主世界/环道地图更新检查点门柱（PrimeMap::UpdateCheckpointPylons），
//   同时在该点上方 40cm 处放置（或清空）信号弹烟雾柱（西奈地图的标记即信号弹烟雾）。
// ----------------------------------------------------------------------------
void AFuelWorld::SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	const FVector CP = FFuelTracks::ControlPosCm(EventIdx, ControlIdx);
	// Checkpoint flare pylons belong to the Prime Ridge / circuit maps (own actor + colliders).
	if (PrimeMap) PrimeMap->UpdateCheckpointPylons(EventIdx, ControlIdx, bVisible);
	if (bVisible)
	{
		SetFlarePositions({ CP + FVector(0.f, 0.f, 40.f) });
	}
	else
	{
		SetFlarePositions({});
	}
}

// 转发给 PrimeMap：显示/隐藏主世界全部燃料缓存（自由探索模式用）
void AFuelWorld::SetCachesVisible(bool bVisible)
{
	if (PrimeMap) PrimeMap->SetCachesVisible(bVisible);
}

// 转发给 PrimeMap：把指定燃料缓存标记为已收集（隐藏并计入存档）
void AFuelWorld::CollectCache(int32 Index)
{
	if (PrimeMap) PrimeMap->CollectCache(Index);
}

// 转发给 PrimeMap：按位掩码恢复已收集的燃料缓存状态（读档用）
void AFuelWorld::SetCacheCollectedMask(int32 Mask)
{
	if (PrimeMap) PrimeMap->SetCacheCollectedMask(Mask);
}

// 转发给沙暴引擎：以 Tag 为标记把当前指标写入日志
void AFuelWorld::LogSandstormMetrics(const FString& Tag) const
{
	if (Sandstorm) Sandstorm->LogMetrics(*Tag);
}

// 返回沙暴引擎的指标摘要行（无引擎返回空串），供 QA/调试显示
FString AFuelWorld::GetSandstormDiag() const
{
	return Sandstorm ? Sandstorm->GetMetricsLine() : FString();
}
