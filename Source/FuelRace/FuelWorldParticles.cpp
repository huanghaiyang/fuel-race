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
#include "FuelTypesInternal.h"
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
	//   CustomFloats > 0 时开启每实例自定义数据（P35：尘烟池用 2 个浮点——[0]=明暗偏移、[1]=不透明度倍率，实现分层着色）
	auto MakePoolISM = [this, Sphere, PlaneMesh](const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count, int32 CustomFloats = 0)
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
		// ── P35 每实例自定义数据必须在 AddInstances 之前设置数量（否则 PerInstanceSMData 没有 CustomData 槽）──
		ISM->NumCustomDataFloats = CustomFloats;
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), Count);
		ISM->AddInstances(Init, false, true, false);
		return ISM;
	};

	// ── 池容量：P35 尘烟 2400→3600（三层贴地翻滚尘云同时存在：底层尘墙寿命 1.5..2.4s 需要更多槽位撑住浓密感）、信号弹烟雾 144 个 ──
	// P96c：4200→2400（实测活跃尘团远低于此；每帧整池 BatchUpdate + 代理重建的 CPU 成本随池规模线性增长，GPU 观感不受影响）
	const int32 DustCount = 2400, FlareCount = 144; // P11: 128 -> 384 so every car can carry a continuous wheel dust trail
	// P19: 384 -> 512 -> 640 so the denser roostertail plume + gravel impact puffs never starve each other
	// soft radial sprite: lower opacity + smaller footprint than the old opaque-looking spheres
	// P11: brighter, denser warm dust so the wheel trail reads against sun-lit sand (was 0.30 opacity, too faint).
	// ── 尘烟材质与信号弹烟雾材质（信号弹烟雾更暗更淡），并初始化池数组与默认隐藏变换 ──
	DustPuffMID = MakeMID(FLinearColor(0.92f, 0.84f, 0.72f), 0.95f);
	// P34q：尘团池用 Plane 网格（相机朝向广告牌，见 UpdatePuffPool）；信号弹烟雾仍用球体
	// P35：尘团池开启 2 个每实例自定义数据（明暗偏移 / 不透明度倍率）；P37 再加第 3 个：逆光絮边强度 RimK
	DustPuffISM = MakePoolISM(TEXT("DustPuffISM"), PlaneMesh ? PlaneMesh : Sphere, DustPuffMID, DustCount, 4);
	FlarePuffISM = MakePoolISM(TEXT("FlarePuffISM"), Sphere, MakeMID(FLinearColor(0.80f, 0.62f, 0.42f), 0.34f), FlareCount);
	// ── P100 涉水水花池：冷蓝白半透明广告牌（与尘团同一柔边 sprite 材质，仅颜色/透明度不同）；320 槽足够 4 轮连续水幕 ──
	const int32 WaterCount = 320;
	{
		UMaterialInstanceDynamic* WaterMID = MakeMID(FLinearColor(0.80f, 0.91f, 0.98f), 0.82f);
		WaterPuffISM = MakePoolISM(TEXT("WaterPuffISM"), PlaneMesh ? PlaneMesh : Sphere, WaterMID, WaterCount, 4);
	}
	DustPool.SetNum(DustCount); FlarePool.SetNum(FlareCount);
	DustPoolTransforms.SetNum(DustCount); FlarePoolTransforms.SetNum(FlareCount);
	WaterPool.SetNum(WaterCount); WaterPoolTransforms.SetNum(WaterCount);
	for (int32 I = 0; I < WaterCount; ++I) WaterPoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	WaterCursor = 0; WheelWaterAccum = 0.f;
	// ── P36 涡街池：96 槽 Lamb-Oseen 涡管（UpdateDustEddies / SampleEddyFlow / EmitDustEddy）──
	DustEddies.SetNum(96);
	EddyCursor = 0; EddyAccum = 0.f;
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
	if (StarMID || CelestialMID || MountainMID)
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
		// P102 distant mountains: same live camera basis + world camera position (cm) so every pixel can rebuild its
		// world-space view ray and start the heightfield march from the camera's map-local position.
		// ── P102 远山：写入同一套相机基向量/视场与相机世界坐标（厘米），供像素重建世界视线并从相机本地位置起步进 ──
		if (MountainMID)
		{
			MountainMID->SetVectorParameterValue(TEXT("CamFwd"), FwdC);
			MountainMID->SetVectorParameterValue(TEXT("CamRight"), RightC);
			MountainMID->SetVectorParameterValue(TEXT("CamUp"), UpC);
			MountainMID->SetScalarParameterValue(TEXT("TanH"), TanH);
			MountainMID->SetScalarParameterValue(TEXT("TanV"), TanV);
			MountainMID->SetVectorParameterValue(TEXT("CamPos"), FLinearColor(static_cast<float>(CamPos.X), static_cast<float>(CamPos.Y), static_cast<float>(CamPos.Z), 0.f));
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
//   P35：返回该烟团指针，调用方可继续写入分层/卷动字段（bRoll/RollC/RollB/RollR/RollPhase/RollW/Drift/Buoy/LitBias/OpK）；
//   槽位被复用前先把 P35 字段全部复位为默认值，避免上一团的分层/卷动状态残留到新团上。
// ----------------------------------------------------------------------------
AFuelWorld::FPuff* AFuelWorld::SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm, const FVector& Carry)
{
	if (DustPool.Num() == 0) return nullptr;
	FPuff& P = DustPool[DustCursor % DustPool.Num()];
	DustCursor = (DustCursor + 1) % DustPool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
	P.Carry = Carry;
	// ── P35 复位分层/卷动字段（槽位复用必须清零，否则旧团状态污染新团）──
	P.RollC = FVector::ZeroVector; P.RollB = FVector::ForwardVector; P.RollR = 0.f; P.RollPhase = 0.f; P.RollW = 0.f;
	P.Drift = FVector::ZeroVector; P.Buoy = 1.f; P.UpCap = 320.f; P.LitBias = 0.f; P.OpK = 1.f; P.bRoll = 0;
	P.FlowTau = 0.34f; // P36 惯性弛豫时间默认值（调用方按层覆盖）
	P.RimK = 1.f;      // P37 逆光絮边强度默认值（调用方按层覆盖）
	P.GRef = FVector(1e9f, 1e9f, 0.f); P.GZ = 0.f;
	// P34: random tumble pose + ellipsoid proportions + seed so every puff is a differently shaped rolling billow
	// ── P34：随机初始朝向 + 慢速翻滚轴 + 三轴椭球比例 + 湍流相位种子，让每团烟形状各异、边升边滚 ──
	const FVector RA(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.6f, 0.6f));
	P.Rot = FQuat(RA.GetSafeNormal(), FMath::FRandRange(0.f, 2.f * PI));
	if (RA.IsNearlyZero()) P.Rot = FQuat::Identity;
	P.SpinAxis = FVector(FMath::FRandRange(-0.7f, 0.7f), FMath::FRandRange(-0.7f, 0.7f), 1.f).GetSafeNormal();
	P.SpinRate = FMath::FRandRange(-0.55f, 0.55f);
	// P34s 广告牌椭团比例（宽 0.80..1.36 / 高 0.78..1.16）：拉长/压扁的团更容易和邻团咬合成片，而不是一个个圆球
	// ── P42 更宽扁的椭团（宽 0.92..1.50 / 高 0.80..1.14）：整体横向铺开，减少“竖直麦束”感，团与团更容易横向咬合成云墙 ──
	const float AX = FMath::FRandRange(0.92f, 1.50f), AY = FMath::FRandRange(0.80f, 1.14f), AZ = FMath::FRandRange(0.82f, 1.02f);
	P.Aspect = FVector(AX, AY, AZ);
	P.Seed = FMath::FRand();
	return &P;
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
// P36 流体力学工具：无散度 Curl 噪声（二维流函数 ψ 的旋度，∇·u ≡ 0 的不可压缩湍流）
//   ψ(x,y) = S1·sin(a1)·cos(b1) + S2·sin(a2)·cos(b2)
//   u = (∂ψ/∂y, −∂ψ/∂x, 0)
//   主涡：k1 = 2π/420cm（波长 ~4.2m），相位随 t 演化 0.9/−0.7 rad/s，|u|max ≈ S1·k1 ≈ 330cm/s
//   细涡：k2 = 2π/190cm（波长 ~1.9m），|u|max ≈ S2·k2 ≈ 172cm/s
//   高度 z 进相位（×0.004/×0.007），不同高度的涡错开 → 尘云被拉成丝、绕成涡，而不是整块平移
// ----------------------------------------------------------------------------
static FVector FuelDustCurlNoise(const FVector& P, float T)
{
	const float K1 = 2.f * PI / 420.f, K2 = 2.f * PI / 190.f;
	const float Pz = P.Z * 0.004f;
	const float A1 = K1 * P.X + T * 0.9f + Pz;
	const float B1 = K1 * P.Y - T * 0.7f;
	const float A2 = K2 * P.X * 1.1f - T * 1.7f + Pz * 1.7f;
	const float B2 = K2 * P.Y * 0.95f + T * 1.4f;
	const float S1 = 22000.f, S2 = 5200.f;
	const float Ux = -S1 * K1 * FMath::Sin(A1) * FMath::Sin(B1) - S2 * K2 * FMath::Sin(A2) * FMath::Sin(B2);
	const float Uy = -S1 * K1 * FMath::Cos(A1) * FMath::Cos(B1) - S2 * K2 * FMath::Cos(A2) * FMath::Cos(B2);
	return FVector(Ux, Uy, 0.f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SampleEddyFlow
// 作用：P36 Lamb-Oseen 涡街速度场——求 P 点处全部活跃涡管诱导出的速度（cm/s），并把切向量级累加到 OutSwirl。
//   r = P − C；r_perp = r − Axis·(r·Axis)（到涡轴的垂直距离向量），d = |r_perp|；
//   v_θ = Γ/(2πd) · (1 − e^{−d²/r_c²})   （d→0 线性为 0、d≫r_c 衰减为 1/d 势涡：真实粘性涡核）
//   速度方向 = Axis × r_perp_hat（正 Γ 且 Axis≈车右向时：贴地向后、后缘上升、顶部向前 → 翻滚尘浪）
//   4.5r_c 以外的远场忽略（势涡 1/d 已很弱，省算力）。
// ----------------------------------------------------------------------------
FVector AFuelWorld::SampleEddyFlow(const FVector& P, float& OutSwirl) const
{
	FVector V = FVector::ZeroVector;
	OutSwirl = 0.f;
	for (const FVortexEddy& E : DustEddies)
	{
		if (!E.bActive) continue;
		const FVector R = P - E.C;
		const float Ax = FVector::DotProduct(R, E.Axis);
		const FVector Perp = R - E.Axis * Ax;
		const float D2 = Perp.SizeSquared();
		const float Rc2 = E.CoreR * E.CoreR;
		if (D2 > Rc2 * 20.f) continue;
		const float D = FMath::Sqrt(D2) + 1.f;
		const float F = E.Gamma / (2.f * PI * D) * (1.f - FMath::Exp(-D2 / Rc2));
		V += FVector::CrossProduct(E.Axis, Perp) * (F / D);
		OutSwirl += F / 110.f; // 切向速度 330cm/s ≈ 3rad/s 的翻滚角速度量级
	}
	return V;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateDustEddies
// 作用：推进涡街池（每帧一次，仅尘烟池）。
//   Age 递增，超寿命失活；涡核半径随粘性扩散线性扩张 r_c = r_c0·(1 + 0.85·t/Life)；
//   环量按湍流能量耗散指数衰减 Γ *= e^{−dt/0.95}；涡核中心被 Carry + 0.55×风 带走（Carry 自身 0.45/s 衰减）；
//   涡核不低于“地形高 + 0.55×r_c”（贴地滚动的涡管压在地面上，不会掉进地里）。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateDustEddies(float Dt)
{
	const FVector WindV(CurWindX, CurWindY, 0.f);
	for (FVortexEddy& E : DustEddies)
	{
		if (!E.bActive) continue;
		E.Age += Dt;
		if (E.Age >= E.Life) { E.bActive = 0; continue; }
		const float T = E.Age / E.Life;
		E.CoreR = E.CoreR0 * (1.f + 0.85f * T);
		E.Gamma *= FMath::Exp(-Dt / 0.95f);
		E.C += (E.Carry + WindV * 0.55f) * Dt;
		E.Carry *= FMath::Exp(-0.45f * Dt);
		const float Gz = FFuelTerrain::HeightCm(E.C.X, E.C.Y);
		const float Fz = Gz + E.CoreR * 0.55f;
		if (E.C.Z < Fz) E.C.Z = Fz;
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::EmitDustEddy
// 作用：在车轮接地点后方脱落一根横向涡管（Lamb-Oseen 涡丝）：
//   - 涡轴 ≈ 车右向（±14° 随机偏航），即涡丝横在车后；
//   - 初始核半径 r_c0 = 42..88cm × (0.85 + 0.30·SpeedF)；
//   - 核处切向速度 Vt = clamp(车速×10..20% + 120, 180, 620) × (0.85 + 0.35·PowF)；
//   - 环量 Γ = 2π·r_c·Vt / 0.64（Lamb-Oseen 在 d≈1.12r_c 处峰值速度 = 0.64·Γ/(2πr_c)）；
//   - 中心位于接地点后 0..40cm、上方 0.85·r_c；Carry = 车速×(0.28..0.46) + 风×0.35（涡管随尾流后移逐渐减速）。
//   12% 概率反向（负 Γ）产生少量反向小涡，让流场不呆板。
// ----------------------------------------------------------------------------
void AFuelWorld::EmitDustEddy(AFuelVehicle* V, int32 Wheel, float SpeedF, float PowF)
{
	if (!V || DustEddies.Num() == 0) return;
	FVortexEddy& E = DustEddies[EddyCursor % DustEddies.Num()];
	EddyCursor = (EddyCursor + 1) % DustEddies.Num();
	const FVector C = V->GetWheelContactWorld(Wheel);
	const FVector Right = V->GetRight2D();
	const FVector Fwd = V->GetForward2D();
	const FVector Vcm = V->GetVelocityM() * 100.f;
	const float CarSpd = Vcm.Size();
	// ── P64（压低尾部沙尘）：涡核半径 50..105 → 42..86cm、切向速度上限 200..680 → 170..420，涡街只贴地翻卷不把尘团卷到车顶 ──
	const float R0 = FMath::FRandRange(42.f, 86.f) * (0.85f + 0.30f * SpeedF);
	const float Vt = FMath::Clamp(CarSpd * FMath::FRandRange(0.12f, 0.22f) + 140.f, 170.f, 420.f) * (0.85f + 0.35f * PowF);
	const float Sign = (FMath::FRand() < 0.12f) ? -1.f : 1.f;
	E.C = C + FVector(FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(-20.f, 20.f), R0 * 0.85f) - Fwd * FMath::FRandRange(0.f, 40.f);
	{
		const float Gz = FFuelTerrain::HeightCm(E.C.X, E.C.Y);
		if (E.C.Z < Gz + R0 * 0.55f) E.C.Z = Gz + R0 * 0.55f;
	}
	const float Yaw = FMath::DegreesToRadians(FMath::FRandRange(-1.f, 1.f) * 14.f);
	E.Axis = (-Fwd * FMath::Sin(Yaw) + Right * FMath::Cos(Yaw)).GetSafeNormal();
	E.CoreR0 = R0; E.CoreR = R0;
	E.Gamma = Sign * 2.f * PI * R0 * Vt / 0.64f;
	E.Age = 0.f; E.Life = FMath::FRandRange(1.5f, 2.3f);
	E.Carry = Vcm * FMath::FRandRange(0.28f, 0.46f) + FVector(CurWindX, CurWindY, 0.f) * 0.35f;
	E.bActive = 1;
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
	TArray<FTransform>& Xf = (&Pool == &DustPool) ? DustPoolTransforms : ((&Pool == &WaterPool) ? WaterPoolTransforms : FlarePoolTransforms);
	const bool bWaterPoolTop = (&Pool == &WaterPool);
	const bool bBillboardTop = (&Pool == &DustPool) || bWaterPoolTop;
	// ── P36 先推进涡街（尘烟池）：涡核老化/核半径扩张/环量耗散/尾流漂移/贴地约束 ──
	if (&Pool == &DustPool) UpdateDustEddies(Dt);
	int32 P96Active = 0;
	if (&Pool == &DustPool && !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_TICKTIME")).IsEmpty())
	{
		for (const FPuff& Q : Pool) if (Q.bActive) ++P96Active;
		static int32 P96MaxAct = 0; static double P96NextLog = 0.0;
		P96MaxAct = FMath::Max(P96MaxAct, P96Active);
		const double NowLog = FPlatformTime::Seconds();
		if (P96NextLog == 0.0) P96NextLog = NowLog + 1.0;
		if (NowLog >= P96NextLog)
		{
			UE_LOG(LogTemp, Display, TEXT("[P96PUFF] active=%d poolMax=2400 (peak in window=%d)"), P96Active, P96MaxAct);
			P96MaxAct = 0; P96NextLog = NowLog + 1.0;
		}
	}
	// P96 QA 实测（A/B 同温度）：MarkRenderInstancesDirty 的 PrimitiveInstanceDataManager 路径会让 GPU 帧耗从 24ms 飙到 34–50ms，
	//   因此默认保留旧的整池 BatchUpdate + MarkRenderStateDirty（经典实例缓冲路径，CPU 每帧 ~2.4ms 换来 GPU 低 10–25ms）；
	//   FR_P96_NEWISM=1 才启用新的稀疏实例数据脏标记路径（仅用于后续排查）
	static const bool bP96NewISM = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_NEWISM")) == TEXT("1");
	bool bAnyChanged = false;
	for (int32 I = 0; I < Pool.Num(); ++I)
	{
		FPuff& P = Pool[I];
		// P96c：非活跃槽位在失活那一帧已经写回 -50000 隐藏，之后直接跳过（旧版每帧把 4200 个槽位整池 BatchUpdate + 重建代理）
		if (!P.bActive) continue;
		// ── 更新年龄，超寿命则失活并隐藏 ──
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			P.bActive = false;
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			if (bP96NewISM) ISM->UpdateInstanceTransform(I, Xf[I], true, false, false);
			bAnyChanged = true;
			continue;
		}
		// 判空已在上方完成，这里确定当前池类型（尘烟池启用 P34 翻滚/湍流/贴地约束）
		const bool bDustPool = (&Pool == &DustPool);
		const float WindK = FMath::Clamp(FMath::Sqrt(CurWindX * CurWindX + CurWindY * CurWindY) / 900.f, 0.f, 1.f);
		if (bDustPool)
		{
			// ══ P36 气动/流体力学尘团 ══（取代 P35 的“人为轨道 + 分量衰减”模型）
			//   把每团尘当作惯性颗粒（dust as inertial particle），不自己带轨道，只被真实流场 u 用曳力拖着走：
			//     dv/dt = (u − v)/τ + 浮力        （Stokes 曳力线性化：松弛时间 τ = FlowTau）
			//   流场 u = 环境风×0.85 + 尾流 Carry（车速携带、0.22/s 衰减） + Lamb-Oseen 涡街 EddyV + 无散度 Curl 湍流 CurlV
			//   → 贴地尘墙被涡街底部向后拖、后缘被上升气流卷起、顶部被向前推回：真实的“翻滚尘浪”；
			//   → Curl 湍流满足 ∇·u=0（流函数旋度），尘云会像真实烟羽一样被拉成丝、绕成涡，而不是各自乱飘。
			float Swirl = 0.f;
			const FVector EddyV = SampleEddyFlow(P.Pos, Swirl);
			const FVector CurlV = FuelDustCurlNoise(P.Pos, ParticleTime);
			const FVector FlowV = FVector(CurWindX * 0.85f, CurWindY * 0.85f, 0.f) + P.Carry + EddyV + CurlV;
			const float K = 1.f - FMath::Exp(-Dt / FMath::Max(0.05f, P.FlowTau));
			// 竖直方向弛豫更慢（τ_z = 2·τ，下限 0.28s）：尘团被轮胎向上甩出后靠惯性继续爬升，曳力主要耗散水平相对速度
			// （否则 Up 初速在 0.3s 内就被抹平，尘云整团压回地面 → p36 首拍只剩贴地暗条的根因）
			const float Kz = 1.f - FMath::Exp(-Dt / FMath::Max(0.28f, P.FlowTau * 2.0f));
			P.Vel.X += (FlowV.X - P.Vel.X) * K;
			P.Vel.Y += (FlowV.Y - P.Vel.Y) * K;
			P.Vel.Z += (FlowV.Z - P.Vel.Z) * Kz;
			P.Carry *= FMath::Exp(-0.22f * Dt);
			P.Pos += P.Vel * Dt;
			// 广告牌翻滚由当地涡量驱动（涡街切向速度量级 Swirl + 自身随机自转）：涡越强、翻卷越快
			P.RollPhase += (Swirl * 1.35f + P.SpinRate * 0.22f) * Dt;
		}
		else if (bWaterPoolTop)
		{
			// P100 wading splash: ballistic droplets with gravity, light air drag and wind push
			P.Pos += P.Vel * Dt;
			P.Vel.X += (CurWindX * 0.6f - P.Vel.X) * FMath::Min(1.f, 1.6f * Dt);
			P.Vel.Y += (CurWindY * 0.6f - P.Vel.Y) * FMath::Min(1.f, 1.6f * Dt);
			P.Vel.Z -= 760.f * Dt;
		}
		else
		{
			P.Pos += P.Vel * Dt;
			P.Vel *= FMath::Exp(-1.15f * Dt);
		}
		// P26 ("无风的情况下不要扬太高"): thermal lift follows the wind — calm air barely lifts the plume (10 cm/s²
		// vs 70), and with no wind the upward speed is capped while the puff still lingers low over the ground.
		// ── P26/P35 热浮力随风力：WindK = 风速/9m/s（0..1），加速度 (8 + 62×WindK)×Buoy cm/s²；Buoy 分层：底层 0.10（贴地）、中层 0.35、顶层 0.85 ──
		if (!bWaterPoolTop) P.Vel.Z += (8.f + 62.f * WindK) * P.Buoy * Dt;
		// ── P35b/P35c 上升速度上限：尘烟按层各自 UpCap（底层 55、中层 0、顶层 560），无风时随风力略放宽 ≤1.3×；
		//   信号弹烟雾保持原上限 320..470 ──
		// ── P64（用户：“压低车位沙尘，现在飞的漫天都是”）：尘烟池的 UpCap **无条件生效** —— 旧版只在 WindK<0.30（无风）时夹，
		//    有风/沙暴天浮力 (8+62·WindK)·Buoy 持续给尘团加速却没人管上限 → 尘云被顶到车顶和镜头上方；
		//    现在任何风力下都夹在 UpCap×(1..1.15)，信号弹烟雾保留原条件分支 ──
		if (bDustPool)
		{
			P.Vel.Z = FMath::Min(P.Vel.Z, P.UpCap * FMath::Lerp(1.f, 1.15f, FMath::Clamp(WindK / 0.30f, 0.f, 1.f)));
		}
		else if (bWaterPoolTop)
		{
			// droplets falling back into the water/ground vanish quickly
			if (P.Vel.Z < -520.f) P.Vel.Z = -520.f;
		}
		else if (WindK < 0.30f)
		{
			P.Vel.Z = FMath::Min(P.Vel.Z, FMath::Lerp(320.f, 470.f, WindK / 0.30f));
		}
		const float T = P.Age / P.Life;
		// ── P34 尺寸曲线：1-(1-T)^1.9，出生后迅速膨大再趋缓（云团主体快速成形，尾段缓慢摊开）──
		const float Grow = 1.f - FMath::Pow(1.f - T, 1.9f);
		// ── P42 单团尺寸上限 330cm（P34v 300 → 330，云体更饱满，仍不至于单一团盖屏）──
		float Size = FMath::Min(FMath::Lerp(P.StartSize, P.EndSize, Grow), 330.f);
		// ── P35 贴地约束：尘烟牌中心不低于“地形高 + 0.42×尺寸”（广告牌半高≈0.49×尺寸 → 底部微嵌入地面 0.07×尺寸，
		//    读成尘云“压在地上漫开”而不是悬空；卷动轨道团在轨道下半圈会被压平沿地面滑行，像滚地尘浪）──
		if (bDustPool)
		{
			// ── P35c 地形高度缓存：烟团水平移动超过 150cm 才重新采样 HeightCm（否则复用 P.GZ），4000+ 烟团的每帧开销大幅下降 ──
			if (FMath::Abs(P.Pos.X - P.GRef.X) > 150.f || FMath::Abs(P.Pos.Y - P.GRef.Y) > 150.f || P.GRef.X > 1e8f)
			{
				P.GZ = FFuelTerrain::HeightCm(P.Pos.X, P.Pos.Y);
				P.GRef = FVector(P.Pos.X, P.Pos.Y, 0.f);
			}
			const float FloorZ = P.GZ + Size * 0.42f;
			if (P.Pos.Z < FloorZ)
			{
				P.Pos.Z = FloorZ;
				if (P.Vel.Z < 0.f) P.Vel.Z *= -0.15f;
			}
			// ── P64 离地软天花板：尘团中心离地高度上限 = 180 + 0.30×当前尺寸（≈2.0–2.4m，正好在追尾相机视线/车顶附近以下）；
			//    超过上限时只允许“向下回压”的竖直速度（(CeilZ−Z)×2.5，指数回落，不硬切位置），尘云就在车后 2m 内贴着地面翻滚 ──
			const float CeilZ = P.GZ + 180.f + Size * 0.30f;
			if (P.Pos.Z > CeilZ)
			{
				P.Vel.Z = FMath::Min(P.Vel.Z, (CeilZ - P.Pos.Z) * 2.5f);
			}
		}
		else if (bWaterPoolTop)
		{
			const float GZw = FFuelTerrain::HeightCm(P.Pos.X, P.Pos.Y);
			if (P.Pos.Z < GZw - 8.f)
			{
				P.bActive = false;
				Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
				if (bP96NewISM) ISM->UpdateInstanceTransform(I, Xf[I], true, false, false);
				bAnyChanged = true;
				continue;
			}
		}
		// P0: near-camera fade - a puff that drifts inside the lens shrinks away instead of blanketing the screen.
		// P11: the chase camera rides inside the wheel-dust plume, so dust only fades within ~3 m of the lens.
		// ── P36f 近相机淡出（按“相机到团心的距离 / 该团当前尺寸”动态判定）：
		//   固定 190cm（p36c/d 糊屏）或 1.05×Size（p36e chase1 仍被 2..3m 大团盖屏）都不对；
		//   改为 FadeStart = 1.55×Size + 80cm、FadeEnd = 0.70×Size + 25cm：大团在团心离相机 ~1.5 倍直径时就开始淡出，
		//   保证追尾相机不会被尘团吞没（能看清车），同时中小团仍能贴近镜头保留体积感 ──
		// P47c：近相机淡化范围扩大（Size×1.75+80 起 → Size×2.45+130 起）：追尾相机就悬在车后 5m 的尘团里，
//   低速时尘团相对车速慢、积在镜头周围成“米色奶雾墙”（p47d chase1）；扩大淡出区间让近镜尘团先变薄变透，远处车后云团不变
		const float FadeStart = bDustPool ? (Size * 2.45f + 130.f) : (bWaterPoolTop ? (Size * 1.8f + 90.f) : 750.f);
		const float FadeEnd = bDustPool ? FMath::Max(60.f, Size * 1.05f + 45.f) : (bWaterPoolTop ? FMath::Max(45.f, Size * 0.8f + 30.f) : 180.f);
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
		if (bBillboardTop)
		{
			//   把每个烟团每帧转向相机，让 sprite 的絮状剪影与内部花椰菜细节完整可见（球体会被球轮廓裁成圆球）；
			//   平面本地 +Y 尽量对齐世界上方（烘焙的“顶亮底暗”受光才正确），再叠加每团固定随机滚转 + 缓慢自转
			FVector ToCam = LastCamPos - P.Pos;
			if (!ToCam.Normalize()) ToCam = FVector(0.f, 0.f, 1.f);
			FVector XHint = FVector::CrossProduct(FVector::UpVector, ToCam);
			if (XHint.SizeSquared() < 1e-6f) XHint = FVector(1.f, 0.f, 0.f);
			const FQuat Face = FRotationMatrix::MakeFromZX(ToCam, XHint).ToQuat();
			// ── P36 广告牌滚转：RollPhase 由当地涡量（SampleEddyFlow 的切向速度量级）逐帧积分，被涡街卷着的尘团
			//    连 sprite 内部的花椰菜纹理一起翻滚；积分值钳制在 ±2.6rad，避免长时间原地打转 ──
			const float Roll = (P.Seed * 2.f - 1.f) * 0.40f + FMath::Clamp(P.RollPhase, -2.6f, 2.6f) * 0.75f;
			const FQuat Q = Face * FQuat(FVector(0.f, 0.f, 1.f), Roll);
			Xf[I] = FTransform(Q, P.Pos, FVector(S * P.Aspect.X, S * P.Aspect.Y, 1.f));
			// ── P35 写入每实例自定义数据：[0]=明暗偏移（0.5 为中性；底层尘墙 <0.5 更暗、顶层絮团 >0.5 更亮），
			//    [1]=不透明度倍率（底层 1.28 更厚实、顶层 0.72 更轻薄）→ 同一张材质也能做出三层明暗/厚薄层次 ──
			// P47b 近相机淡出同时写入不透明度：旧版只缩尺寸，大团贴近镜头仍是一张糊屏的亮色平板（spray1 追尾视角被米色平片包住）
			const float NearOpK = bBillboardTop ? FMath::Clamp((CamDist - FadeEnd) / FMath::Max(1.f, FadeStart - FadeEnd), 0.12f, 1.f) : 1.f;
			const float OpKOut = P.OpK * NearOpK;
			if (ISM->NumCustomDataFloats >= 1)
			{
				// [0]=明暗偏移 [1]=不透明度倍率 [2]=逆光絮边强度 [3]=体积渲染尘团图集格号；一次 SetCustomData 替代 4 次 SetCustomDataValue
				float CD[4] = {
					0.5f + P.LitBias,
					OpKOut,
					P.RimK,
					FMath::Clamp(FMath::FloorToFloat(FMath::Frac(P.Seed * 13.37f) * 16.f), 0.f, 15.f)
				};
				ISM->SetCustomData(I, MakeArrayView(CD, FMath::Min(ISM->NumCustomDataFloats, 4)), false);
			}
		}
		else
		{
			// ── 信号弹烟雾：保持原样（无旋转，Z 压扁 0.82 贴近地面）──
			Xf[I] = FTransform(FQuat::Identity, P.Pos, FVector(S, S, S * 0.82f));
		}
		// P96c：仅对活跃烟团写入变换；失活槽位只在失活那一帧写回隐藏位
		if (bP96NewISM) ISM->UpdateInstanceTransform(I, Xf[I], true, false, false);
		bAnyChanged = true;
	}
	// 默认走经典实例缓冲路径（整池 BatchUpdate + MarkRenderStateDirty）；GPU 表现明显优于稀疏实例数据脏标记路径
	if (bAnyChanged)
	{
		if (bP96NewISM) ISM->MarkRenderInstancesDirty();
		else ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
	}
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
// P100: local water-surface lookup (oasis pond discs at their WaterZ, sea at Z=0 when the ground is below it).
// Returns the surface Z and writes the wading depth at (X,Y); returns -1e9 when dry.
static float FuelWaterSurfaceAt(float X, float Y, float GroundZ, float& OutDepth)
{
	OutDepth = 0.f;
	float Surf = -1e9f;
	for (const FSinaiPondSite& PS : SinaiPondSites())
	{
		if (PS.WaterR <= 0.f) continue;
		const float DX = X - PS.X, DY = Y - PS.Y;
		if (DX * DX + DY * DY <= PS.WaterR * PS.WaterR)
		{
			const float D = PS.WaterZ - GroundZ;
			if (D > OutDepth) { OutDepth = D; Surf = PS.WaterZ; }
		}
	}
	if (GroundZ < 0.f && -GroundZ > OutDepth) { OutDepth = -GroundZ; Surf = 0.f; }
	return Surf;
}

void AFuelWorld::UpdateWheelDustTrails(float Dt)
{
	if (Dt <= 0.f || DustPool.Num() == 0 || !GetWorld()) return;
	// QA 环境变量 FR_NO_DUST=1：本进程关闭车轮扬尘/砾石/沙粒（P49 挡泥板软体行驶近景实拍时避免尘团遮挡；正常游戏不设置）
	static const bool bNoDustQA = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_NO_DUST")) == TEXT("1");
	if (bNoDustQA) return;
	// Sinai surface response SS1..SS10: coastal, dunes, canyon, coral coast, wadi, salt pan, mountain, maze, gravel, city.
	// ── 西奈 SS1..SS10 地表响应系数：海岸/沙丘/峡谷/珊瑚海岸/干谷/盐碱地/山地/迷宫/碎石/城市 ──
	static const float SurfInten[10] = { 0.85f, 1.00f, 0.75f, 0.85f, 0.55f, 0.60f, 0.80f, 1.00f, 0.85f, 0.25f };
	static const float SurfSize[10] = { 0.95f, 1.15f, 0.85f, 0.95f, 0.70f, 0.80f, 0.85f, 1.15f, 0.90f, 0.60f };
	// ── P61（用户：“降低车辆尾部沙尘的透明度”）：尾尘不透明度倍率 —— 在发射时乘到每团 OpK 上（配合 UpdateWheelSpray 的
	//    DustPuffMID Opacity×0.78，整团约 -44%），只影响车轮尾尘三层，不影响撞击尘/落地尘等其他 SpawnDustPuff 调用 ──
	constexpr float TailDustOpacityK = 0.72f;
	// P19 roostertail: one emitter entry per car carries all three layer rates (soft dust plume / gravel / sand grains).
	// P36：每车再加一个涡街发射率 EddyRate（Lamb-Oseen 横向涡管，颗/秒）
	struct FTrailVeh { AFuelVehicle* V; float Rate; float GritRate; float GrainRate; float EddyRate; float VeilRate; float WaterRate; float WadeF; float Inten; float Size; };
	TArray<FTrailVeh, TInlineAllocator<12>> Trail;
	float TotalRate = 0.f, TotalGrit = 0.f, TotalGrain = 0.f, TotalEddy = 0.f, TotalVeil = 0.f, TotalWater = 0.f;
	for (const TWeakObjectPtr<AFuelVehicle>& VP : GetCachedVehicles(0.f))
	{
		AFuelVehicle* V = VP.Get();
		if (!V) continue;
		const float Spd = V->GetVelocityM().Size(); // m/s
		// ── 车速低于约 11km/h 或后轴双轮离地：不发射尾流 ──
		if (Spd < 3.f) continue;                    // < ~11 km/h: no rooster tail
		if (!V->IsWheelGrounded(0) && !V->IsWheelGrounded(1) && !V->IsWheelGrounded(2) && !V->IsWheelGrounded(3)) continue; // P39：四轮全离地才不发射
		// keep the pool for cars near the camera (far AI cars must not eat the 384 slots)
		// ── 只让距相机 650m 内的车辆参与（远处 AI 车不能抢光粒子池）──
		if (FVector::DistSquared(V->GetActorLocation(), LastCamPos) > FMath::Square(65000.f)) continue;
		int32 Sg = 0; float Dcm = 0.f;
		const FVector C0 = V->GetWheelContactWorld(V->IsWheelGrounded(2) ? 2 : (V->IsWheelGrounded(3) ? 3 : (V->IsWheelGrounded(0) ? 0 : 1)));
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
		// ── P39 沙尘量 ∝ 车速：SpeedQ = (Spd/40m/s)^1.5（11km/h≈0.02 几乎无尘 → 60km/h≈0.27 轻度扬尘 → 100km/h≈0.58 → 144km/h+ = 1 满额）
		//    旧公式常数项 800 让 11km/h 就有 1/3 满额尘量（低速也糊一团），现在发射率几乎完全由车速主导 ──
		const float SpeedQ = FMath::Pow(FMath::Clamp(Spd / 40.f, 0.f, 1.f), 1.5f);
		const float ThrK = FMath::Clamp(Spd / 14.f, 0.f, 1.f);            // 原地轰油门（车不动）刨起的尘土很少
		// ── P47 加厚：尘团 Rate 上调 ~1.24×；新增第 4 类扬尘“竖直尘幕” VeilRate（贴地尘帘，见 FuelWorldDustVeil.cpp）──
		// ── P64（用户：“压低车位沙尘，现在飞的漫天都是，影响视野”）：尘团 / 砾石 / 沙粒 / 涡街发射率统一下调（尘团 3600→3000、砾石 105→85、
		//    沙粒 860→760、涡街 15→10），配合下面三层压低后的高度，尘云变矮变短但保持“贴地尘墙 + 中层翻卷 + 云顶絮团”的层次 ──
		// P86（用户：“下雨天减少车尾沙尘，取而代之的是湿润的泥沙”）：雨天空气潮湿/地面含水，尘烟/砾石/沙粒按雨量重配比——
		// 尘烟与尘幕大幅压减（重雨 -82%/-97%），硬砾石略减（-35%），泥沙条带（GrainRate）反增最多 +130% 表现湿泥飞溅。
		const float RainW = FMath::Clamp(RainAmount, 0.f, 1.f);
		const float DustRainK = 1.f - 0.82f * RainW;
		const float GritRainK = 1.f - 0.35f * RainW;
		const float GrainRainK = 1.f + 1.30f * RainW;
		// ── P100 涉水判定：车心落在池塘水线内（或海面 Z<0 的浅滩）且浸深 > 8cm → 按 8..63cm 渐入 WadeF 0..1 ──
		float WadeF = 0.f;
		{
			const FVector CarCm = V->GetChassisWorldPosM() * 100.f;
			const float GZc = FFuelTerrain::HeightCm(CarCm.X, CarCm.Y);
			float WDepth = 0.f;
			for (const FSinaiPondSite& PS : SinaiPondSites())
			{
				if (PS.WaterR <= 0.f) continue;
				const float DX = CarCm.X - PS.X, DY = CarCm.Y - PS.Y;
				if (DX * DX + DY * DY <= PS.WaterR * PS.WaterR) WDepth = FMath::Max(WDepth, PS.WaterZ - GZc);
			}
			if (GZc < 0.f) WDepth = FMath::Max(WDepth, -GZc);
			WadeF = FMath::Clamp((WDepth - 8.f) / 55.f, 0.f, 1.f);
		}
		// 涉水时移除尾部沙尘（Rate/Grit/Grain/Eddy/Veil 全部乘 1-WadeF），改为水花层 WaterRate
		const float DryK = 1.f - WadeF;
		const float Rate = (80.f + 3000.f * SpeedQ + 520.f * SlipF + 320.f * PowF * ThrK) * CarK * DustRainK * DryK;
		// ── P39 砾石 / 沙粒 / 涡街发射率同样改为车速主导 ──
		const float GritRate = (4.f + 85.f * SpeedQ + 30.f * SlipF + 22.f * PowF * ThrK) * CarK * GritRainK * DryK;
		const float GrainRate = (28.f + 760.f * SpeedQ + 190.f * SlipF + 110.f * PowF * ThrK) * CarK * GrainRainK * DryK;
		const float EddyRate = (1.0f + 10.f * SpeedQ + 2.f * PowF) * CarK * DustRainK * DryK;
		// P47c：竖直尘幕降为贴地低矮薄帘（p47b 实拍：大幕卡在低速起步时糊满镜头两侧 → 只当车后低处的一层薄尘帘）
		const float VeilRate = (1.f + 18.f * SpeedQ + 5.f * SlipF + 3.f * PowF * ThrK) * CarK * DustRainK * DustRainK * DryK;
		// P100 水花：涉水越深/车速越快越密（涉水瞬间车头推起白蓝水雾 + 四轮向外抛洒）
		const float WaterRate = WadeF * (260.f + 2300.f * SpeedQ + 680.f * SlipF + 520.f * PowF * ThrK) * (V->IsAIDriven() ? 0.6f : 1.f) * (1.f - 0.25f * RainW);
		Trail.Add({ V, Rate, GritRate, GrainRate, EddyRate, VeilRate, WaterRate, WadeF, Inten, SizeK });
		TotalRate += Rate; TotalGrit += GritRate; TotalGrain += GrainRate; TotalEddy += EddyRate; TotalVeil += VeilRate; TotalWater += WaterRate;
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
	if (Trail.Num() == 0 || (TotalRate <= 0.f && TotalWater <= 0.f)) { WheelDustAccum = 0.f; WheelGritAccum = 0.f; WheelGrainAccum = 0.f; EddyAccum = 0.f; DustVeilAccum = 0.f; WheelWaterAccum = 0.f; return; }

	// weighted emitter pick across the nearby cars (Layer: 0 = dust plume, 1 = gravel, 2 = sand grains, 3 = vortex eddies, 4 = dust veils)
	// ── 按指定层的发射速率加权随机挑选一台车（P36 增加第 3 层：涡街；P47 增加第 4 层：竖直尘幕）──
	auto LayerRate = [](const FTrailVeh& T, int32 Layer) -> float
	{
		return (Layer == 0) ? T.Rate : (Layer == 1) ? T.GritRate : (Layer == 2) ? T.GrainRate : (Layer == 3) ? T.EddyRate : (Layer == 5) ? T.WaterRate : T.VeilRate;
	};
	auto PickTrail = [&Trail, &LayerRate](int32 Layer) -> const FTrailVeh&
	{
		float Total = 0.f;
		for (int32 I = 0; I < Trail.Num(); ++I) Total += LayerRate(Trail[I], Layer);
		float Pick = FMath::FRand() * Total;
		for (int32 I = 0; I < Trail.Num(); ++I)
		{
			Pick -= LayerRate(Trail[I], Layer);
			if (Pick <= 0.f) return Trail[I];
		}
		return Trail.Last();
	};
	// P39：四个车轮都参与溅尘（0=前左 1=前右 2=后左 3=后右）；左右交替保证两侧都向外甩，
	//   后轮为主、前轮按 FrontChance 概率参与（前轮扬尘量本就比后轮小）
	auto PickWheel = [](AFuelVehicle* V, int32& Counter, float FrontChance = 0.f) -> int32
	{
		const int32 Side = (Counter++ & 1);                       // 0=左侧 1=右侧
		const bool bFront = (FMath::FRand() < FrontChance);
		const int32 RearBase = bFront ? 0 : 2;
		const int32 Order[4] = {
			RearBase + Side,               // 首选：抽中的轴 × 交替侧
			(bFront ? 2 : 0) + Side,       // 同侧另一轴
			RearBase + (1 - Side),         // 另一侧
			(bFront ? 2 : 0) + (1 - Side)
		};
		for (int32 K = 0; K < 4; ++K) if (V->IsWheelGrounded(Order[K])) return Order[K];
		return Order[0];
	};

	// ---- layer 1: soft dust plume ----
	// P27: vehicle-only quality tier scales the whole wheel-FX emission budget (LOW 0.5x .. ULTRA 1.25x)
	// ── P27 车辆单独画质档位：缩放全部车轮特效发射预算（LOW 0.5× .. ULTRA 1.25×）──
	const float VehFx = FFuelGraphics::GetVehicleFxScale();
	// ── P34 单帧上限抬到 20×VehFx：高帧率下也要喂饱更大更密的体积尘云 ──
	WheelDustAccum = FMath::Min(WheelDustAccum + TotalRate * Dt * VehFx, 68.f * VehFx); // cap the burst after a long frame hitch (P47: 54→68)
	// ── 第 1 层：柔边伪体积尘烟团（每次累加器 ≥1 发射一个）──
	while (WheelDustAccum >= 1.f)
	{
		WheelDustAccum -= 1.f;
		const FTrailVeh& E = PickTrail(0);
		AFuelVehicle* V = E.V;
		const float Spd = V->GetVelocityM().Size();
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		const int32 Wheel = PickWheel(V, WheelDustWheel, 0.30f);
		const FVector C = V->GetWheelContactWorld(Wheel);
		const FVector Vcm = V->GetVelocityM() * 100.f;
		const FVector FwdCm = V->GetForward2D() * 100.f;
		const FVector Right2D = V->GetRight2D();
		const float LatV = FVector::DotProduct(Vcm, Right2D); // cm/s sideways -> rooster-tail side spray
		// ── P39 四轮向外溅射：右轮（1/3）向外 = +Right2D，左轮（0/2）向外 = -Right2D；前轮外溅强度取后轮的 0.62 ──
		const float Side = (Wheel == 1 || Wheel == 3) ? 1.f : -1.f;
		const float OutK = (Wheel >= 2) ? 1.0f : 0.62f;
		const FVector OutDir = Right2D * Side;
		// ── P42 单团基础倍率 1.45→1.52：整体云体放大 ~5%，云墙更饱满 ──
		const float SizeM = E.Size * (0.88f + 0.36f * SpeedF + 0.28f * SlipF) * 1.52f;
		// ── P35 层配比：0..0.30 底层尘墙（贴地浓密暗核）/ 0.30..0.70 中层翻卷（轨道卷动）/ 0.70..1.0 顶层受光絮团（亮金云顶）──
		//    （p35 首拍底层占比 42% 且过暗 → 整团读成一块深褐色平地；改为 30% 并把中层翻卷提到 40%、顶层 30%）
		// ── P47 层配比：底层尘墙 28% / 中层翻卷 48% / 顶层受光絮团 24%（P47b 回调顶层占比：p47a 实拍顶层太薄 → 车后只见贴地暗雾、没有向上翻卷云冠）──
		// ── P64：配比 28/48/24 → 40/44/16（重心压回贴地暗墙；顶层高絮团只留少量做云冠）──
		const float TierR = FMath::FRand();
		const int32 Tier = (TierR < 0.40f) ? 0 : (TierR < 0.84f) ? 1 : 2;
		const float CarSpeed = Vcm.Size();
		const FVector WindV(CurWindX, CurWindY, 0.f);
		// ── 后抛主方向：绕车正后方 ±(10°+12°·侧滑) 扇散 ──
		const float FanYaw = FMath::DegreesToRadians(FMath::FRandRange(-1.f, 1.f) * (10.f + 12.f * SlipF));
		const FVector BackDir = (-FwdCm * FMath::Cos(FanYaw) + Right2D * FMath::Sin(FanYaw)).GetSafeNormal();
		float StartSz, EndSz, Life, Lift, SideFanAmp, SideOff, JitR, UpLo, UpHi, OutLo, OutHi;
		float Buoy = 1.f, LitBias = 0.f, OpK = 1.f, UpCap = 320.f, CarryK = 0.40f;
		float BackMulA = 0.30f, BackMulB = 0.62f, BackAddA = 90.f, BackAddB = 300.f;
		float DriftSide = 0.f, DriftBack = 0.f;
		// ── P36 惯性弛豫时间 τ：底层重尘团 0.42（跟流慢、沿地面拖行）/ 中层 0.30（被涡街卷着翻）/ 顶层轻絮 0.52（弹道更远、受浮力高扬）──
		// ── P37 逆光透光絮边 RimK：底层 0.35（贴地暗核几乎不透光）/ 中层 0.80 / 顶层 1.25（逆光金边最亮）──
		float FlowTau = 0.34f, RimK = 0.80f;
		if (Tier == 0)
		{
			// ── 底层尘墙：大团、长命、低浮力 → 一出生就被涡街贴地气流（向后 200..500cm/s）沿地面拖走，形成浓密暗色尘墙 ──
			// ── P64 压低：EndSz 2.0..2.6 → 1.7..2.2、Life 1.30..2.05 → 1.05..1.65、Lift 基准 0.40→0.32 且随机 +0..60→+0..34、
			//    Up 30..130 → 16..66、Out 70..180 → 46..120、SideFan 90+140 → 70+110、UpCap 75 → 48 ──
			StartSz = FMath::FRandRange(22.f, 40.f) * SizeM;
			EndSz = StartSz * FMath::FRandRange(1.70f, 2.20f);
			Life = FMath::FRandRange(1.05f, 1.65f) * (0.85f + 0.30f * SpeedF);
			// Lift 加 0..34cm 随机抬高：底层尘墙不是同高的一张薄饼，而是厚薄起伏的低尘堆
			Lift = StartSz * 0.32f + 3.f + FMath::FRandRange(0.f, 34.f);
			UpLo = 16.f; UpHi = 66.f;      // P47：贴地尘墙也带一点上抛（旧 10..70 太贴地 → 追尾视角只见贴地暗雾）
			OutLo = 46.f; OutHi = 120.f;   // P39 底层尘墙向外铺出的侧向速度（贴地沙帘）
			SideFanAmp = 70.f + 110.f * SlipF;
			SideOff = FMath::FRandRange(-60.f, 60.f);
			JitR = 30.f;
			CarryK = FMath::FRandRange(0.28f, 0.44f);
			BackMulA = 0.20f; BackMulB = 0.42f; BackAddA = 40.f; BackAddB = 140.f;
			DriftSide = 60.f + 90.f * SlipF; DriftBack = 40.f;
			// ── P42 底层压暗加厚：LitBias -0.02→-0.09、OpK 1.15→1.28、RimK 0.35→0.40 → 深赭色浓密尘墙基座（参考图暗部占比大）──
			Buoy = 0.08f; UpCap = 48.f; LitBias = -0.06f; OpK = 1.18f; FlowTau = 0.42f; RimK = 0.40f;
		}
		else if (Tier == 1)
		{
			// ── 中层翻卷：中等团、τ 最小（最跟流）→ 被车轮后方脱落的涡管（涡核在 0.6..1.5m 高）带着公转翻卷；
			//    涡街贴地向后→后缘上升→顶部向前，尘团自然绕涡核滚成浪头，配合 Swirl 驱动的 sprite 翻滚 ──
			// ── P64 压低：StartSz 16..34 → 14..28、EndSz 2.0..2.5 → 1.55..1.95、Life 1.0..1.5 → 0.82..1.20、
			//    Lift 0.55·Sz+18..88 → 0.40·Sz+8..38、Up 320..640 → 120..280、Out 120..280 → 76..180、Buoy 0.35→0.16、UpCap 340→150 ──
			StartSz = FMath::FRandRange(14.f, 28.f) * SizeM;
			EndSz = StartSz * FMath::FRandRange(1.55f, 1.95f);
			Life = FMath::FRandRange(0.82f, 1.20f) * (0.85f + 0.30f * SpeedF);
			Lift = StartSz * 0.40f + FMath::FRandRange(8.f, 38.f);   // P47：中层抬升高度上调，追尾视角 0.2~0.5s 内就翻到 1.5~3m
			UpLo = 120.f; UpHi = 280.f;
			OutLo = 76.f; OutHi = 180.f;   // P39 中层翻卷向外甩出
			SideFanAmp = 52.f + 72.f * SlipF;
			SideOff = FMath::FRandRange(-36.f, 36.f);
			JitR = 26.f;
			CarryK = FMath::FRandRange(0.28f, 0.46f);
			BackMulA = 0.22f; BackMulB = 0.46f; BackAddA = 50.f; BackAddB = 170.f;
			DriftSide = 60.f + 86.f * SlipF; DriftBack = 60.f;
			// ── P42 中层不透明度略提（1.00→1.05），LitBias 回到中性 0.00，与底层暗核/顶层亮冠拉开层次 ──
			Buoy = 0.16f; UpCap = 150.f; LitBias = 0.05f; OpK = 1.10f; FlowTau = 0.30f; RimK = 0.80f;
		}
		else
		{
			// ── 顶层受光絮团：小团、轻（τ 0.52，初速高）→ 弹道冲到 3..5m 高处被阳光照亮成暖金云顶，再被风剪切成絮状飞散 ──
			// ── P64 压低：StartSz 12..26 → 10..19、EndSz 1.60..2.00 → 1.35..1.65、Life 0.65..1.10 → 0.50..0.85、
			//    Lift 0.50·Sz+10 → 0.34·Sz+6、Up 700..1250 → 190..400、Out 170..400 → 80..200、Buoy 1.0→0.36、UpCap 680→260 ──
			StartSz = FMath::FRandRange(10.f, 19.f) * SizeM;
			EndSz = StartSz * FMath::FRandRange(1.35f, 1.65f);
			Life = FMath::FRandRange(0.50f, 0.85f) * (0.85f + 0.30f * SpeedF);
			Lift = StartSz * 0.34f + 6.f;   // P47：顶层云冠抬高出尘口，更快进入受光层
			UpLo = 190.f; UpHi = 400.f;
			OutLo = 80.f; OutHi = 200.f;   // P39 顶层受光絮团向外上方飞散
			SideFanAmp = 55.f + 85.f * SlipF;
			SideOff = FMath::FRandRange(-45.f, 45.f);
			JitR = 26.f;
			CarryK = FMath::FRandRange(0.30f, 0.48f);
			BackMulA = 0.24f; BackMulB = 0.52f; BackAddA = 70.f; BackAddB = 230.f;
			DriftSide = 70.f + 100.f * SlipF; DriftBack = 50.f;
			// ── P42 顶层受光云冠加强：LitBias 0.05→0.12、RimK 1.25→1.38、OpK 0.80→0.78 → 亮金云顶 + 更强逆光絮边 ──
			Buoy = 0.36f; UpCap = 260.f; LitBias = 0.14f; OpK = 0.85f; FlowTau = 0.48f; RimK = 1.30f;
		}
		const FVector Jit(FMath::FRandRange(-JitR, JitR), FMath::FRandRange(-JitR, JitR), 0.f);
		// ── 动量携带：Carry = 30..52% 车速 + 风 24%（尾流携带速度，0.22/s 衰减）；Drift 直接叠进初速度（贴地横向/后向铺展的甩出分量）──
		const FVector Carry = Vcm * CarryK + WindV * 0.24f;
		const FVector Drift = Right2D * (FMath::FRandRange(-1.f, 1.f) * DriftSide) + BackDir * (FMath::FRandRange(0.30f, 1.f) * DriftBack) + Right2D * SideOff;
		// ── 后抛/上抛初速分量：BackSpd 沿 BackDir 向后甩出；SideFan 侧向扇散；UpSpd 竖向抛起（随速度/侧滑放大）──
		const float BackSpd = CarSpeed * FMath::FRandRange(BackMulA, BackMulB) + FMath::FRandRange(BackAddA, BackAddB);
		const float SideFan = FMath::FRandRange(-1.f, 1.f) * SideFanAmp;
		const float UpSpd = FMath::FRandRange(UpLo, UpHi) * (0.75f + 0.40f * SpeedF + 0.30f * SlipF) * ((Wheel >= 2) ? 1.f : 0.78f);
		// ── P39 向外溅射速度：沿本侧轮外侧方向（随车速增大），前轮 ×OutK 0.62 ──
		const float OutSpd = FMath::FRandRange(OutLo, OutHi) * (0.55f + 0.75f * SpeedF) * OutK;
		// ── 统一初速：世界系初速 = Carry（尾流携带的前向分量）+ 车轮向后甩出 BackDir×BackSpd + 侧滑/扇散 + Drift + 上抛 + 向外溅射；
		//   之后交给惯性颗粒模型（曳力弛豫到流场 + 涡街 + 无散度湍流）。若不含 Carry，尘团出生瞬间相对流场落后 ~10m/s 会被甩得过快过散
		const FVector PuffVel = Carry + BackDir * BackSpd + Right2D * (LatV * 0.30f + SideFan) + OutDir * OutSpd + Drift
			+ FVector(FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(-50.f, 50.f), UpSpd);
		FPuff* NewP = SpawnDustPuff(C + OutDir * (8.f + 16.f * OutK) + Jit + FVector(0.f, 0.f, Lift), PuffVel, Life, StartSz, EndSz, Carry);
		if (NewP)
		{
			// ── 分层着色/厚薄参数 + P36 惯性弛豫时间 + P37 逆光絮边强度：写入每实例自定义数据（见 UpdatePuffPool 广告牌写回处）；
			//    LitBias 附带 ±0.05 的每团随机抖动（按 Seed）→ 同一层内也有受光/背光错落的斑驳感 ──
			NewP->Buoy = Buoy; NewP->UpCap = UpCap; NewP->OpK = OpK * TailDustOpacityK; NewP->FlowTau = FlowTau; NewP->RimK = RimK;
			NewP->LitBias = LitBias + (NewP->Seed * 2.f - 1.f) * 0.05f;
		}
	}

	// ---- P36 layer 0（涡街）：在车轮接地点后方脱落 Lamb-Oseen 横向涡管（每根寿命 1.3..2.1s，池 96 槽） ----
	EddyAccum = FMath::Min(EddyAccum + TotalEddy * Dt * VehFx, 4.f);
	while (EddyAccum >= 1.f)
	{
		EddyAccum -= 1.f;
		const FTrailVeh& E = PickTrail(3);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float PowF = FMath::Clamp(FMath::Max(V->ThrottleSmoothed, 0.f) + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);
		EmitDustEddy(V, PickWheel(V, WheelEddyWheel, 0.0f), SpeedF, PowF); // P39 涡街仍只由后轮脱落（前轮不产生尾流涡管）
	}

	// ---- layer 2: ballistic gravel chunks (FuelWorldWheelSpray.cpp) ----
	WheelGritAccum = FMath::Min(WheelGritAccum + TotalGrit * Dt * VehFx, 18.f * VehFx); // P35: 14→18 适配更密的云内飞石
	// ── 第 2 层：弹道砾石（翻滚扫描石网格，见 FuelWorldWheelSpray.cpp EmitWheelGrit）──
	while (WheelGritAccum >= 1.f)
	{
		WheelGritAccum -= 1.f;
		const FTrailVeh& E = PickTrail(1);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		EmitWheelGrit(V, PickWheel(V, WheelGritWheel, 0.20f), E.Inten, E.Size, SpeedF, SlipF); // P39 四轮（前轮 20%）
	}

	// ---- layer 3: motion-blurred sand grain streaks (FuelWorldWheelSpray.cpp) ----
	WheelGrainAccum = FMath::Min(WheelGrainAccum + TotalGrain * Dt * VehFx, 130.f * VehFx); // P35: 90→130 适配更密的沙粒条带
	// ── 第 3 层：运动模糊沙粒条带（见 FuelWorldWheelSpray.cpp EmitWheelGrain）──
	while (WheelGrainAccum >= 1.f)
	{
		WheelGrainAccum -= 1.f;
		const FTrailVeh& E = PickTrail(2);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		EmitWheelGrain(V, PickWheel(V, WheelGrainWheel, 0.30f), E.Inten, E.Size, SpeedF, SlipF); // P39 四轮（前轮 30%）
	}

	// ---- layer 4 (P47): vertical dust veils (bottom-dense / top-thin shader curtains, FuelWorldDustVeil.cpp) ----
	// ── 第 4 层：贴地竖直尘幕（四轮向外溅射，后轮为主；底浓顶淡 + 底暗顶亮，由 M_DustVeil 完成自下而上渐弱）──
	DustVeilAccum = FMath::Min(DustVeilAccum + TotalVeil * Dt * VehFx, 6.f * VehFx);
	while (DustVeilAccum >= 1.f)
	{
		DustVeilAccum -= 1.f;
		const FTrailVeh& E = PickTrail(4);
		AFuelVehicle* V = E.V;
		const float Spd = V->GetVelocityM().Size();
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		const float PowF = FMath::Clamp(FMath::Max(V->ThrottleSmoothed, 0.f) + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);
		EmitDustVeil(V, PickWheel(V, DustVeilWheel, 0.22f), E.Inten, E.Size, SpeedF, SlipF, PowF);
	}

	// ---- P100 layer 5: wading splash (cool blue-white billboards thrown up/outward by the tires, no dust when wading) ----
	if (TotalWater > 0.f && WaterPool.Num() > 0)
	{
		WheelWaterAccum = FMath::Min(WheelWaterAccum + TotalWater * Dt * VehFx, 36.f * VehFx);
		while (WheelWaterAccum >= 1.f)
		{
			WheelWaterAccum -= 1.f;
			const FTrailVeh& E = PickTrail(5);
			AFuelVehicle* V = E.V;
			const float Spd = V->GetVelocityM().Size();
			const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);
			const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
			const float PowF = FMath::Clamp(FMath::Max(V->ThrottleSmoothed, 0.f) + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);
			const int32 Wheel = PickWheel(V, WheelWaterWheel, 0.40f);
			const FVector C = V->GetWheelContactWorld(Wheel);
			float WDepth = 0.f;
			const float SurfZ = FuelWaterSurfaceAt(C.X, C.Y, C.Z, WDepth);
			const float WaterZ = (SurfZ > -1e8f) ? SurfZ : C.Z;
			const FVector Vcm = V->GetVelocityM() * 100.f;
			const FVector FwdCm = V->GetForward2D() * 100.f;
			const FVector Right2D = V->GetRight2D();
			const float Side = (Wheel == 1 || Wheel == 3) ? 1.f : -1.f;
			const FVector OutDir = Right2D * Side;
			const float OutK = (Wheel >= 2) ? 1.0f : 0.65f;
			const float DeepK = FMath::Clamp((WDepth - 6.f) / 50.f, 0.25f, 1.f);
			FPuff& P = WaterPool[WaterCursor % WaterPool.Num()];
			WaterCursor = (WaterCursor + 1) % WaterPool.Num();
			P = FPuff();
			const FVector Jit(FMath::FRandRange(-16.f, 16.f), FMath::FRandRange(-16.f, 16.f), 0.f);
			const float UpSpd = FMath::FRandRange(150.f, 360.f) * (0.65f + 0.55f * SpeedF + 0.25f * SlipF) * DeepK + 90.f * SpeedF;
			const float OutSpd = FMath::FRandRange(70.f, 230.f) * (0.55f + 0.75f * SpeedF + 0.30f * SlipF) * OutK * DeepK;
			P.Pos = FVector(C.X, C.Y, WaterZ + FMath::FRandRange(3.f, 14.f)) + OutDir * (10.f + 18.f * OutK) + Jit;
			P.Vel = Vcm * 0.26f + OutDir * OutSpd + FVector(0.f, 0.f, UpSpd) - FwdCm * FMath::FRandRange(0.04f, 0.16f)
				+ FVector(FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(-40.f, 40.f), 0.f);
			P.Age = 0.f;
			P.Life = FMath::FRandRange(0.32f, 0.68f) * (0.85f + 0.30f * SpeedF);
			P.StartSize = FMath::FRandRange(12.f, 24.f) * (0.80f + 0.55f * SpeedF) * (0.85f + 0.25f * PowF);
			P.EndSize = P.StartSize * FMath::FRandRange(2.2f, 3.4f);
			P.Aspect = FVector(FMath::FRandRange(0.85f, 1.30f), FMath::FRandRange(0.80f, 1.15f), 1.f);
			P.Buoy = 0.f; P.OpK = FMath::FRandRange(0.85f, 1.10f); P.LitBias = 0.06f; P.RimK = 1.25f;
			P.Seed = FMath::FRand();
			P.bActive = true;
		}
	}
	else
	{
		WheelWaterAccum = 0.f;
	}
}

// 设置信号弹烟雾位置列表：非空即激活（Tick 中沿每个位置持续喷出上升烟雾）。P56 起检查点烟雾柱取消，当前无调用方传入非空列表
void AFuelWorld::SetFlarePositions(const TArray<FVector>& Positions)
{
	FlarePositions = Positions;
	bFlareActive = Positions.Num() > 0;
}

// P56：是否有激活的信号弹喷烟点（QA 巡检用）
bool AFuelWorld::IsFlareActive() const
{
	return bFlareActive;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SetCheckpointMarker
// 作用：显示/隐藏某赛事第 ControlIdx 个控制点的检查点标记：主世界/环道地图更新检查点门柱（PrimeMap::UpdateCheckpointPylons）。
//   P56（用户“将烟雾去掉”）：检查点上方 40cm 的信号弹烟雾柱已取消 —— 西奈开放赛的检查点改由拱门标记
//   （AFuelSinaiMap::BuildCheckpointGates），这里只清空可能残留的 FlarePositions，不再设置新的喷烟点。
// ----------------------------------------------------------------------------
void AFuelWorld::SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	// Checkpoint flare pylons belong to the Prime Ridge / circuit maps (own actor + colliders).
	if (PrimeMap) PrimeMap->UpdateCheckpointPylons(EventIdx, ControlIdx, bVisible);
	// ── P56：不再在检查点放信号弹烟雾（FlarePool 保留为空转，接口留给将来需要烟雾的玩法）──
	if (bFlareActive) SetFlarePositions({});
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
