// ============================================================================
// 文件：FuelWorldRain.cpp（P47）
// 作用：雨天视觉系统——全部在 AFuelWorld 内实现：
//   1) BuildRainFX：创建雨丝 ISM（4800 条拉长柔边雨条，M_RainStreak）、远景雨幕卡 ISM（8 张，M_RainCurtain）、
//      地面溅水花 ISM（260 槽，M_RainSplash）、镜头雨滴后处理混合材质（M_RainScreenDrops，Before Bloom，权重 1/Amount 驱动）、
//      湿润度 MPC（MPC_FuelWet.Wetness）。
//   2) UpdateRainFX：每帧推进 RainAmount（雷雨 0→1 渐入/渐出）与 Wetness（湿透快 0.20/s、风干慢 0.028/s）并写入 MPC；
//      雨丝按真实下落速度（15..21.5 m/s）+ 风斜更新，相机朝向条带（局部 Y=下落方向、X=宽度、Z=面向相机），近相机淡出；
//      雨幕卡绕相机前方环形排布（垂直朝向相机、贴图滚动）；溅水花围绕相机前下方地形生成并扩散淡出；
//      镜头雨滴 Amount/Aspect 写入后处理 MID。
//   说明：观感目标——高密度、有纵深层次（近处清晰长雨丝 + 中远景雨幕 + 地面水花 + 镜头水珠）；
//      暴雨时全模型 PBR 湿润（粗糙度↓、反照率↓）由各主材质读取 MPC_FuelWet.Wetness 实现（见 Tools/add_wetness_to_materials.py）。
//      P51：另写 MPC_FuelWet.VegWetness（植被土壤保水：随雨 0.22/s 上升、雨停 0.010/s 慢干），供 M_SinaiTerrain 在植被遮罩处加湿
//      （遮罩存于 SinaiSplatB.a，Tools/build_veg_mask.py 生成；shader 在 Tools/upgrade_terrain_material.py）。
// ============================================================================
#include "FuelWorld.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "FuelTypes.h"
#include "FuelVehicle.h"
#include "EngineUtils.h"

namespace FuelRainLocal
{
	static const FVector HidePos(0.f, 0.f, -50000.f);
	static const FTransform HideXf(HidePos);

	// 雨丝数量 / 雨幕卡数量 / 水花槽数
	constexpr int32 NumStreaks = 6000;
	constexpr int32 NumCurtains = 8;
	constexpr int32 NumSplash = 260;
	constexpr float BoundsHalfXY = 2900.f;
	constexpr float BoundsHalfZ = 1650.f;

	inline float WrapCentered(float V, float Center, float Half)
	{
		float R = FMath::Fmod(V - Center + Half, Half * 2.f);
		if (R < 0.f) R += Half * 2.f;
		return Center + R - Half;
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildRainFX
// 作用：构建雨天视觉系统组件与材质实例（由 BuildWeatherFX 末尾调用一次）。
// ----------------------------------------------------------------------------
void AFuelWorld::BuildRainFX()
{
	using namespace FuelRainLocal;
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	auto MakeFxISM = [this, Plane](const TCHAR* Name, UMaterialInterface* Mat, int32 Count, int32 CustomFloats) -> UInstancedStaticMeshComponent*
	{
		if (!Plane || !Mat) return nullptr;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Plane);
		ISM->SetMaterial(0, Mat);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		ISM->NumCustomDataFloats = CustomFloats;
		TArray<FTransform> Init;
		Init.Init(HideXf, Count);
		ISM->AddInstances(Init, false, true, false);
		ISM->SetVisibility(false);
		return ISM;
	};

	// ---- 1) 雨丝 ----
	UMaterialInterface* StreakMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RainStreak.M_RainStreak"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (StreakMat)
	{
		RainStreakMID = UMaterialInstanceDynamic::Create(StreakMat, this);
		RainStreakMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.78f, 0.84f, 0.94f));
		RainStreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		RainStreakISM = MakeFxISM(TEXT("RainStreakISM"), RainStreakMID, NumStreaks, 0);
		FRandomStream R(4471);
		RainStreaks.SetNum(NumStreaks);
		RainStreakXfs.Init(HideXf, NumStreaks);
		for (FRainStreak& S : RainStreaks)
		{
			S.Pos = FVector(R.FRandRange(-BoundsHalfXY, BoundsHalfXY), R.FRandRange(-BoundsHalfXY, BoundsHalfXY), R.FRandRange(-BoundsHalfZ, BoundsHalfZ));
			S.Seed = R.FRandRange(0.f, 1.f);
			S.Speed = R.FRandRange(1500.f, 2150.f);        // 15..21.5 m/s（暴雨雨滴下落速度 + 运动模糊拉长）
			S.LenK = R.FRandRange(0.72f, 1.45f);
			S.Wid = R.FRandRange(0.55f, 1.45f);            // cm（P47b：1.3..3.4 → 0.9..2.2 → 0.55..1.45，更细的雨丝）
			S.Drift = R.FRandRange(-1.f, 1.f);
		}
	}

	// ---- 2) 远景雨幕卡 ----
	UMaterialInterface* CurtainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RainCurtain.M_RainCurtain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (CurtainMat)
	{
		RainCurtainMID = UMaterialInstanceDynamic::Create(CurtainMat, this);
		RainCurtainMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.74f, 0.80f, 0.90f));
		RainCurtainMID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		RainCurtainISM = MakeFxISM(TEXT("RainCurtainISM"), RainCurtainMID, NumCurtains, 0);
	}

	// ---- 3) 溅水花池 ----
	UMaterialInterface* SplashMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RainSplash.M_RainSplash"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (SplashMat)
	{
		RainSplashMID = UMaterialInstanceDynamic::Create(SplashMat, this);
		RainSplashMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.80f, 0.87f, 0.95f));
		RainSplashMID->SetScalarParameterValue(TEXT("Opacity"), 0.60f);
		RainSplashISM = MakeFxISM(TEXT("RainSplashISM"), RainSplashMID, NumSplash, 2);
		RainSplashPool.SetNum(NumSplash);
		RainSplashXfs.Init(HideXf, NumSplash);
		RainSplashCursor = 0;
		RainSplashAccum = 0.f;
	}

	// ---- 4) 镜头雨滴后处理 ----
	RainScreenMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RainScreenDrops.M_RainScreenDrops"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (RainScreenMat && PostProcess)
	{
		RainScreenMID = UMaterialInstanceDynamic::Create(RainScreenMat, this);
		RainScreenMID->SetScalarParameterValue(TEXT("Amount"), 0.f);
		RainScreenMID->SetScalarParameterValue(TEXT("Aspect"), 1.7778f);
		PostProcess->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, RainScreenMID));
	}

	// ---- 5) 全模型湿润度 MPC ----
	WetMPC = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/FuelRace/Materials/MPC_FuelWet.MPC_FuelWet"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (WetMPC)
	{
		WetMPCInst = GetWorld() ? GetWorld()->GetParameterCollectionInstance(WetMPC) : nullptr;
		if (WetMPCInst)
		{
			WetMPCInst->SetScalarParameterValue(TEXT("Wetness"), 0.f);
			WetMPCInst->SetScalarParameterValue(TEXT("VegWetness"), 0.f);
		}
	}

	RainAmount = 0.f; Wetness = 0.f; VegWetness = 0.f; RainCurtainSpin = 0.f;
	RainFront = 0.f; RainStage = 0; RainPrevVelM = FVector::ZeroVector; RainAccelLong = 0.f; RainAccelLat = 0.f;
	RainScreenDynX = 0.f; RainScreenDynY = 0.f; RainScreenSpeedK = 0.f; RainScreenShake = 0.f; RainScreenFlowX = 0.f; RainScreenFlowY = 0.f; RainAirTimePrev = 0.f; RainLandKick = 0.f;
	UE_LOG(LogTemp, Display, TEXT("[FR-RAIN] BuildRainFX streakISM=%s(%d) curtainISM=%s(%d) splashISM=%s(%d) screenMID=%s wetMPC=%s"),
		RainStreakISM ? TEXT("ok") : TEXT("null"), RainStreaks.Num(),
		RainCurtainISM ? TEXT("ok") : TEXT("null"), NumCurtains,
		RainSplashISM ? TEXT("ok") : TEXT("null"), RainSplashPool.Num(),
		RainScreenMID ? TEXT("ok") : TEXT("null"), WetMPCInst ? TEXT("ok") : TEXT("null"));
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateRainFX
// 作用：每帧推进雨量/湿润度并更新雨丝、雨幕卡、溅水花、镜头雨滴参数（Tick 中 UpdateParticles 之后调用）。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateRainFX(float Dt)
{
	using namespace FuelRainLocal;
	if (!GetWorld()) return;

	// ---- P66 降雨分级（小雨 → 大雨 → 暴雨）+ 湿润度 ----
	// 用户："天气切换过于生硬，尤其是雨天，应该先小雨再大雨甚至暴雨"
	//   RainFront 是 0..3 的连续“雨锋进度”：雷雨天气时以 1/5.5 每秒推进（约 5.5s 升到小雨满、再 5.5s 大雨、再 5.5s 暴雨，约 16.5s 走完），
	//   雨停放晴时以 1/3.6 每秒倒退（约 10.8s 退回无雨）。RainAmount 由 RainFront 分段平滑映射：小雨峰值 0.24、大雨 0.58、暴雨 1.0，
	//   再做一阶平滑（tau≈0.42s）避免任何台阶感；雨丝/雨幕/水花/湿润/镜头雨滴/音频都按这个连续雨量渐进。
	{
		const bool bWantRain = (TargetWeather == EFuelWeather::Thunder);
		if (bWantRain) RainFront = FMath::Min(3.f, RainFront + Dt / 5.5f);
		else if (RainFront > 0.f) RainFront = FMath::Max(0.f, RainFront - Dt / 3.6f);
		const int32 NewStage = RainFront <= 0.001f ? 0 : FMath::Clamp(FMath::CeilToInt(RainFront - 0.0001f), 1, 3);
		if (NewStage != RainStage)
		{
			RainStage = NewStage;
			UE_LOG(LogTemp, Display, TEXT("[FR-RAIN] stage=%d (%s) front=%.2f"), RainStage,
				RainStage == 0 ? TEXT("none") : (RainStage == 1 ? TEXT("drizzle") : (RainStage == 2 ? TEXT("heavy") : TEXT("downpour"))), RainFront);
		}
		float Tgt = 0.f;
		if (RainFront <= 0.f) Tgt = 0.f;
		else if (RainFront < 1.f) Tgt = FMath::Lerp(0.f, 0.24f, FMath::SmoothStep(0.f, 1.f, RainFront));
		else if (RainFront < 2.f) Tgt = FMath::Lerp(0.24f, 0.58f, FMath::SmoothStep(0.f, 1.f, RainFront - 1.f));
		else Tgt = FMath::Lerp(0.58f, 1.0f, FMath::SmoothStep(0.f, 1.f, FMath::Min(RainFront - 2.f, 1.f)));
		RainAmount = FMath::FInterpTo(RainAmount, Tgt, Dt, 2.4f);
		if (RainAmount < 0.001f && Tgt <= 0.f) RainAmount = 0.f;
	}
	// P47b：暴雨湿润上限 0.62（原 1.15 把地面压成“冰面/雪地”泛白蓝）；湿透快 0.20/s、风干慢 0.028/s
	const float WetTgt = FMath::Clamp(RainAmount * 0.45f, 0.f, 0.45f);
	Wetness = FMath::FInterpConstantTo(Wetness, WetTgt, Dt, WetTgt > Wetness ? 0.20f : 0.028f);
	if (WetMPCInst) WetMPCInst->SetScalarParameterValue(TEXT("Wetness"), Wetness);
	// P51 植被地面保水：VegWetness 跟随雨量（0→1），湿透 0.22/s，雨停后仅 0.010/s 缓慢风干（裸地风干 0.028/s，比裸地慢约 2.8 倍）；
	//      地形材质 M_SinaiTerrain 在植被遮罩（SinaiSplatB.a）处把 Wetness*1.15 + VegWetness*0.12 + VegDamp(0.18) 作为有效湿度。
	const float VegTgt = FMath::Clamp(RainAmount, 0.f, 1.f);
	VegWetness = FMath::FInterpConstantTo(VegWetness, VegTgt, Dt, VegTgt > VegWetness ? 0.22f : 0.010f);
	if (WetMPCInst) WetMPCInst->SetScalarParameterValue(TEXT("VegWetness"), VegWetness);

	// ---- P66 镜头雨滴动力学：读取玩家车（非 AI）的速度/加速度/离地/落地，驱动 M_RainScreenDrops 的 DynX / DynY / SpeedK / Shake ----
	//   加速 → 雨珠被后推向下（+V）并拖出下拖尾；刹车 → 雨珠上飘（-V）变短；转弯 → 雨珠向弯外侧滑（DynX）；
	//   跳跃滞空 → 失重上浮（DynY→-0.45）；落地 → Shake 冲击抖动一下再衰减。
	{
		float ALong = 0.f, ALat = 0.f, SpeedKmh = 0.f;
		bool bAir = false, bHaveVeh = false;
		float AirTimeNow = 0.f;
		if (Dt > 1e-4f)
		{
			// P76-2：走 AFuelWorld 车辆缓存（原每帧 TActorIterator 全场景扫描）
			if (AFuelVehicle* V = GetCachedPlayerVehicle(Dt))
			{
				bHaveVeh = true;
				const FVector Vm = V->GetVelocityM();
				SpeedKmh = V->GetSpeedKmh();
				AirTimeNow = V->AirTime;
				bAir = !V->IsGroundedAny() && AirTimeNow > 0.10f;
				if (RainPrevVelM.IsNearlyZero() && Vm.SizeSquared() > 1.f)
				{
					RainPrevVelM = Vm; // 首帧只建立基准，不产生虚假加速度尖峰
				}
				else
				{
					const FVector Acc = (Vm - RainPrevVelM) / Dt;
					ALong = FMath::Clamp(FVector::DotProduct(Acc, V->GetForward2D()), -40.f, 40.f);
					ALat = FMath::Clamp(FVector::DotProduct(Acc, V->GetRight2D()), -40.f, 40.f);
				}
				RainPrevVelM = Vm;
				// 落地检测：上一帧还在滞空（AirTime 明显 >0），这一帧 LastLanding 刚从 0 开始计时 → 记一次冲击
				if (V->LastLanding > 0.f && V->LastLanding <= Dt * 1.6f + 0.002f && RainAirTimePrev > 0.12f)
				{
					RainLandKick = FMath::Clamp(0.35f + RainAirTimePrev * 1.1f, 0.35f, 1.f);
				}
				RainAirTimePrev = AirTimeNow;
			}
		}
		// 平滑（保留一部分瞬时感）：tau≈0.12s
		RainAccelLong = FMath::FInterpTo(RainAccelLong, ALong, Dt, 8.f);
		RainAccelLat = FMath::FInterpTo(RainAccelLat, ALat, Dt, 8.f);
		const float TgtSpeedK = FMath::Clamp(SpeedKmh / 150.f, 0.f, 1.f);
		RainScreenSpeedK = FMath::FInterpTo(RainScreenSpeedK, TgtSpeedK, Dt, 4.f);
		RainLandKick = FMath::Max(0.f, RainLandKick - Dt * 2.4f);
		// 屏幕坐标：+X 向右、+Y 向下（UE 后处理 ViewportUV 的 V 向下）→ 横向加速度朝右（ALat>0）时雨珠向左滑（DynX<0）
		const float TgtDynX = FMath::Clamp(-RainAccelLat / 13.f, -1.f, 1.f);
		float TgtDynY = FMath::Clamp(RainAccelLong / 9.f, -1.f, 1.f); // 加速(+)/刹车(-) → 向下(+) / 向上(-)
		if (bAir) TgtDynY = FMath::Lerp(TgtDynY, -0.45f, 0.85f);       // 滞空失重：雨珠上浮
		RainScreenDynX = FMath::FInterpTo(RainScreenDynX, TgtDynX, Dt, 7.f);
		RainScreenDynY = FMath::FInterpTo(RainScreenDynY, TgtDynY, Dt, 7.f);
		const float TgtShake = FMath::Clamp((bAir ? 0.35f + 0.25f * FMath::Min(AirTimeNow, 1.f) : 0.f) + RainLandKick, 0.f, 1.f);
		RainScreenShake = FMath::FInterpTo(RainScreenShake, TgtShake, Dt, 14.f);
		// ── P84：屏幕雨滴真实流动相位：车速带来迎面水流（向下流），转向/侧滑把水膜推向一侧，
		//   腾空时几乎悬停（仅缓慢漂移），落地瞬间向下猛冲一下；积分后取小数循环，宏观上水珠持续滑过屏幕。──
		const float FlowVx = -RainScreenDynX * 0.34f - ALat * 0.008f;
		float FlowVy = 0.12f + 0.42f * RainScreenSpeedK + RainScreenDynY * 0.30f;
		if (bAir) FlowVy *= 0.22f; // 腾空：水珠悬停，只轻微下滑
		FlowVy += RainLandKick * 0.55f; // 落地冲击：向下滑落加速
		RainScreenFlowX = FMath::Frac(RainScreenFlowX + FlowVx * Dt + 1.f);
		RainScreenFlowY = FMath::Frac(RainScreenFlowY + FlowVy * Dt + 1.f);
		(void)bHaveVeh;
	}

	// 屏幕雨滴后处理：Amount 随雨量淡入（小雨量时只有稀疏水珠）；Aspect 由视口宽高比驱动；DynX/DynY/SpeedK/Shake 响应车辆动态
	float Aspect = 1.7778f;
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D VS(0.f, 0.f);
		GEngine->GameViewport->GetViewportSize(VS);
		if (VS.Y > 1.f) Aspect = FMath::Clamp(static_cast<float>(VS.X / VS.Y), 0.5f, 3.5f);
	}
	if (RainScreenMID)
	{
		const float Scr = FMath::SmoothStep(0.04f, 0.85f, RainAmount);
		RainScreenMID->SetScalarParameterValue(TEXT("Amount"), Scr);
		RainScreenMID->SetScalarParameterValue(TEXT("Aspect"), Aspect);
		RainScreenMID->SetScalarParameterValue(TEXT("DynX"), RainScreenDynX);
		RainScreenMID->SetScalarParameterValue(TEXT("DynY"), RainScreenDynY);
		RainScreenMID->SetScalarParameterValue(TEXT("SpeedK"), RainScreenSpeedK);
		RainScreenMID->SetScalarParameterValue(TEXT("Shake"), RainScreenShake);
		RainScreenMID->SetScalarParameterValue(TEXT("FlowX"), RainScreenFlowX);
		RainScreenMID->SetScalarParameterValue(TEXT("FlowY"), RainScreenFlowY);
	}

	const bool bRain = RainAmount > 0.015f;
	if (RainStreakISM && RainStreakISM->IsVisible() != bRain) RainStreakISM->SetVisibility(bRain);
	if (RainCurtainISM && RainCurtainISM->IsVisible() != bRain) RainCurtainISM->SetVisibility(bRain);
	if (RainSplashISM && RainSplashISM->IsVisible() != bRain) RainSplashISM->SetVisibility(bRain);
	if (!bRain || Dt <= 0.f) return;

	// ---- 相机与风 ----
	FVector CamPos = LastCamPos;
	FRotator CamRot = FRotator::ZeroRotator;
	if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		CamPos = PCM->GetCameraLocation();
		CamRot = PCM->GetCameraRotation();
	}
	LastCamPos = CamPos;
	const FVector CamFwd = CamRot.Vector();
	const FVector Fwd2D = FVector(CamFwd.X, CamFwd.Y, 0.f).GetSafeNormal();
	const FVector RainWind(CurWindX * 0.85f, CurWindY * 0.85f, 0.f);

	// 天空/暴雨色调（夜间更暗、白天冷灰蓝）
	const FLinearColor SkyCol = FMath::Lerp(FLinearColor(0.30f, 0.38f, 0.50f), FLinearColor(0.80f, 0.86f, 0.95f), FMath::Clamp(CurDayFactor, 0.f, 1.f));
	const float TintK = 0.85f + 0.45f * RainAmount;

	// ---- 1) 雨丝 ----
	if (RainStreakISM && RainStreaks.Num() > 0)
	{
		RainStreakMID->SetVectorParameterValue(TEXT("Color"), SkyCol * (0.55f + 0.28f * RainAmount));
		// P66：小雨只启用 45% 雨丝且更淡，大雨 78%，暴雨全量——让“小雨→大雨→暴雨”在密度上也能读出来
		RainStreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.04f + 0.19f * RainAmount);
		const FVector Center = CamPos + CamFwd * 700.f + FVector(0.f, 0.f, 620.f);
		const int32 ActiveStreaks = FMath::Clamp(FMath::CeilToInt(RainStreaks.Num() * (0.28f + 0.72f * RainAmount)), 1, RainStreaks.Num());
		for (int32 I = 0; I < ActiveStreaks; ++I)
		{
			FRainStreak& S = RainStreaks[I];
			const FVector Vel(RainWind.X + S.Drift * 55.f, RainWind.Y - S.Drift * 55.f, -S.Speed);
			S.Pos += Vel * Dt;
			S.Pos.X = WrapCentered(S.Pos.X, Center.X, BoundsHalfXY);
			S.Pos.Y = WrapCentered(S.Pos.Y, Center.Y, BoundsHalfXY);
			S.Pos.Z = WrapCentered(S.Pos.Z, Center.Z, BoundsHalfZ);

			const FVector ToCam = CamPos - S.Pos;
			const float Dist = static_cast<float>(ToCam.Size());
			if (Dist < 160.f)
			{
				RainStreakXfs[I] = HideXf;
				continue;
			}
			const FVector Dir = Vel.GetSafeNormal();
			FVector Right = FVector::CrossProduct(Dir, ToCam / Dist);
			if (Right.SizeSquared() < 1e-4f)
			{
				RainStreakXfs[I] = HideXf;
				continue;
			}
			Right.Normalize();
			const FQuat Q = FRotationMatrix::MakeFromXY(Right, Dir).ToQuat();
			const float NearK = FMath::Clamp((Dist - 160.f) / 520.f, 0.f, 1.f) * FMath::Clamp((Dist - 3200.f) / 1400.f, 0.25f, 1.f);
			const float Len = FMath::Clamp(S.Speed * 0.038f * S.LenK, 22.f, 150.f);
			RainStreakXfs[I] = FTransform(Q, S.Pos, FVector(S.Wid / 100.f * NearK, Len / 100.f * NearK, 1.f));
		}
		// 超出当前活跃数的雨丝藏到相机下方（雨变小/停时不能留半空静止的旧雨丝）
		for (int32 I = ActiveStreaks; I < RainStreakXfs.Num(); ++I)
		{
			if (RainStreakXfs[I].GetLocation().Z > -10000.f) RainStreakXfs[I] = HideXf;
		}
		RainStreakISM->BatchUpdateInstancesTransforms(0, RainStreakXfs, true, true, true);
	}

	// ---- 2) 雨幕卡（远景雨线密度）----
	if (RainCurtainISM)
	{
		RainCurtainSpin += Dt * 0.03f;
		if (RainCurtainMID)
		{
			RainCurtainMID->SetVectorParameterValue(TEXT("Color"), SkyCol * 0.85f);
			RainCurtainMID->SetScalarParameterValue(TEXT("Opacity"), 0.025f * RainAmount); // P47b: 近景雨幕卡过亮会被看成宽竖条，压成很淡的远景湿雾
		}
		const float CamYaw = FMath::Atan2(CamFwd.Y, CamFwd.X);
		TArray<FTransform> Xfs;
		Xfs.SetNum(NumCurtains);
		for (int32 I = 0; I < NumCurtains; ++I)
		{
			const float Ang = CamYaw + (static_cast<float>(I) + 0.5f) / NumCurtains * 2.f * PI + RainCurtainSpin + ((I & 1) ? 0.17f : -0.07f);
			const float Rad = 1450.f + static_cast<float>(I % 3) * 520.f;
			FVector P = CamPos + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * Rad;
			P.Z = CamPos.Z + 160.f + ((I & 1) ? 130.f : -30.f);
			FVector ToCamH = CamPos - P;
			ToCamH.Z = 0.f;
			ToCamH = ToCamH.GetSafeNormal();
			const FQuat Q = FRotationMatrix::MakeFromZY(ToCamH, FVector::UpVector).ToQuat();
			const float W = 3600.f + static_cast<float>(I % 2) * 1300.f;
			const float H = 2500.f + static_cast<float>(I % 3) * 260.f;
			// 卡片随风轻微漂移（视觉上像雨幕在流动）
			P += FVector(CurWindX, CurWindY, 0.f) * 0.35f;
			Xfs[I] = FTransform(Q, P, FVector(W / 100.f, H / 100.f, 1.f));
		}
		RainCurtainISM->BatchUpdateInstancesTransforms(0, Xfs, true, true, true);
	}

	// ---- 3) 地面溅水花 ----
	if (RainSplashISM && RainSplashPool.Num() > 0)
	{
		const FVector Focus = CamPos + Fwd2D * 650.f;
		RainSplashAccum = FMath::Min(RainSplashAccum + Dt * 170.f * RainAmount, 22.f);
		while (RainSplashAccum >= 1.f)
		{
			RainSplashAccum -= 1.f;
			FRainSplash& Sp = RainSplashPool[RainSplashCursor];
			RainSplashCursor = (RainSplashCursor + 1) % RainSplashPool.Num();
			const float A = FMath::FRand() * 2.f * PI;
			const float Rad = 260.f + FMath::Sqrt(FMath::FRand()) * 2050.f;
			const float X = Focus.X + FMath::Cos(A) * Rad;
			const float Y = Focus.Y + FMath::Sin(A) * Rad;
			const float Z = FFuelTerrain::HeightCm(X, Y);
			Sp.Pos = FVector(X, Y, Z + 1.8f);
			Sp.Age = 0.f;
			Sp.Life = FMath::FRandRange(0.24f, 0.40f);
			Sp.Seed = FMath::FRand();
			Sp.Size = FMath::FRandRange(8.f, 20.f) * (0.8f + 0.45f * RainAmount);
			Sp.bActive = true;
		}
		for (int32 I = 0; I < RainSplashPool.Num(); ++I)
		{
			FRainSplash& Sp = RainSplashPool[I];
			if (!Sp.bActive)
			{
				RainSplashXfs[I] = HideXf;
				continue;
			}
			Sp.Age += Dt;
			if (Sp.Age >= Sp.Life)
			{
				Sp.bActive = false;
				RainSplashXfs[I] = HideXf;
				continue;
			}
			const float T = Sp.Age / Sp.Life;
			const float Sz = Sp.Size * (0.35f + 0.95f * T);
			const FQuat Q = FRotator(0.f, Sp.Seed * 360.f, 0.f).Quaternion();
			RainSplashXfs[I] = FTransform(Q, Sp.Pos, FVector(Sz / 100.f, Sz / 100.f, 1.f));
			RainSplashISM->SetCustomDataValue(I, 0, T, false);
			RainSplashISM->SetCustomDataValue(I, 1, Sp.Seed, false);
		}
		RainSplashISM->BatchUpdateInstancesTransforms(0, RainSplashXfs, true, true, true);
	}

	// P47 QA 诊断日志（可选：设环境变量 FR_RAIN_LOG=1）
	{
		static float RainLogAcc = 0.f;
		if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_RAIN_LOG")).IsEmpty())
		{
			RainLogAcc += Dt;
			if (RainLogAcc >= 1.f)
			{
				RainLogAcc = 0.f;
				int32 SplashAct = 0;
				for (const FRainSplash& Sp : RainSplashPool) if (Sp.bActive) ++SplashAct;
				UE_LOG(LogTemp, Display, TEXT("[FR-RAIN] stage=%d front=%.2f amount=%.2f wet=%.2f vegwet=%.2f streaks=%d splash=%d wind=(%.0f,%.0f) camZ=%.0f | dynX=%.2f dynY=%.2f spdK=%.2f shake=%.2f"),
					RainStage, RainFront, RainAmount, Wetness, VegWetness, RainStreaks.Num(), SplashAct, CurWindX, CurWindY, CamPos.Z,
					RainScreenDynX, RainScreenDynY, RainScreenSpeedK, RainScreenShake);
			}
		}
	}
}