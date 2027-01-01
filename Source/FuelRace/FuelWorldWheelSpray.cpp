// ============================================================================
// 文件：FuelWorldWheelSpray.cpp
// 所属模块：世界（World P19 车轮卷起沙石向后甩——“roostertail”砾石与沙粒两层）
// 文件职责：
//   与 FuelWorldParticles.cpp 的软尘烟层共同组成车轮三层抛射；三层共用 UpdateWheelDustTrails 的车辆/车轮选择：
//   1) EmitWheelGrit / UpdateWheelSpray 中的砾石段：
//      - 四套扫描岩石网格 SM_Grit_01..04（约 200 三角面的分片，轴心在包围盒中心，1 倍缩放为 3..10.5cm 真实碎石），
//        每套池容量 152/128/128/104 共 512 槽，用 M_SinaiGround 材质配原石 PBR（diff + _N + _arm），投射阴影；
//      - 发射：按 30%/28%/24%/18% 概率选变体，环形游标覆盖槽位；尺寸以 (0.80..1.55) 幂分布 × 地表/油门系数；
//        速度 = 车速惯性 12..42% + 车后 ±(24°+14°×侧滑) 扇形 300..800cm/s + 侧向散开 ±150 + 上抛 300..760cm/s；
//        随机翻滚轴与 8..24rad/s 角速度；寿命 1.15..2.05s；
//      - 模拟：重力 980 + 空气阻力 exp(-0.30Dt)；与地形高度 + 半径 做接触：入射 >85cm/s、反弹 <2 次且仍有水平速度时
//        反弹（弹性 0.30..0.44，平面摩擦 ×0.52，重新随机翻滚，并受节流/距离限制生成落地尘）；否则逐渐停住；
//        寿命最后 0.25s 缩放淡出；批量写回各变体 ISM。
//   2) EmitWheelGrain / UpdateWheelSpray 中的沙粒段：
//      - 1200 槽引擎 Plane + M_SandTwister 条带材质（T_TwisterPuff，暖沙金色，随昼夜/日照/风暴动态调色）；
//      - 发射：更窄的扇形 ±(15°+11°×侧滑)，车速惯性 15..50% + 后抛 360..1150cm/s + 上抛 230..820cm/s，寿命 0.16..0.42s；
//        条带长度按速度 12..88cm、半宽 1.8..4.2cm；
//      - 模拟：重力 0.55g + 强阻力 exp(-1.45Dt)；正弦包络 pop-in/out；近相机 55..195cm 淡出；朝向为面向相机、
//        长边沿速度在相机平面的投影；批量写回 GrainISM。
//   3) 尘烟材质 DustPuffMID 的 BaseColor 每帧按“追尾相机脚下地面颜色 FFuelTerrain::ColorAt”动态着色（P26：沙地沙色、
//      砾石灰色、峡谷红土，混合 26% 暖白并归一化亮度，夜间/风暴变暗），不再使用固定白色。
//   所有池均为 ISM（一次绘制调用），在 BuildWheelSprayPools 中一次性创建，运行期不产生 UObject 分配。
// ============================================================================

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
	// ── 四种砾石变体的网格资源路径（SM_Grit_01..04）与对应扫描 PBR 贴图名前缀 ──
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
	// Pool slots per variant (P34: 512 -> 840 chunk slots so a dense fringe of clods arcs along the top of the dust cloud).
	// ── 四种砾石变体的池槽位数（P34：合计 840，让土块沿烟云顶部形成密集飞溅带，约 200 三角面/块，开销很低）──
	const int32 GritCounts[4] = { 240, 220, 200, 180 };
	// Mean half-extent of each mesh at scale 1 (cm): contact radius so a tumbling chunk never sinks in the sand.
	const float GritRadiusCm[4] = { 3.0f, 1.7f, 3.4f, 2.5f };
	// Sand-grain streak slots (2-tri planes).
	// ── 沙粒条带池槽位数（每粒为 2 三角面的 Plane）；P35：1200→2000 让云内沙粒飞溅明显可见（“加入粒子效果”）──
	const int32 GrainCount = 1200; // P96c：2000→1200（每帧整池 BatchUpdate/代理重建随池规模线性，活跃沙粒远少于 1200）
	const float HiddenZ = -50000.f;

	// P72-B 冷暖收敛（根因见 FuelWorldAtmosphere.cpp 天气太阳色标定）：
	//   雷雨太阳色 (0.55,0.68,0.95)、暴雪 (0.78,0.88,1.0) 与蓝调时刻天光偏冷，直接乘进沙尘受光色会把
	//   尘团/沙粒/尘幕染成蓝/绿；地面色相归一化在浅色盐碱地 B≥G≥R 时也会放大微冷白相。
	// 规则：输出色蓝通道不超过红通道、绿通道不超过红通道×1.06，切断冷色染入沙尘/车辙的链路；暖中性变化与整体亮度保留。
	constexpr float kSprayGreenCap = 1.06f;
	inline FLinearColor NeutralWarm(const FLinearColor& In)
	{
		FLinearColor Out = In;
		Out.B = FMath::Min(Out.B, Out.R);
		Out.G = FMath::Min(Out.G, Out.R * kSprayGreenCap);
		Out.A = 1.f;
		return Out;
	}
}

// ---------------------------------------------------------------------------------------------------------
// Pool construction (called at the end of AFuelWorld::BuildPuffPools)
// ---------------------------------------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildWheelSprayPools
// 作用：创建 P19 车轮抛射的全部粒子池（在 BuildPuffPools 末尾调用，分步构建第 10 步内完成）：
//   1) 砾石：对 4 种变体分别创建 HISM（网格缺失时回退 SM_FH_Stone01），关闭碰撞、开启阴影（受光翻滚碎石的小阴影是写实关键）、
//      BoundsScale 600 防误剔除；用 M_SinaiGround 母材质建 MID 并绑定 diff/_N/_arm 贴图（缺失回退 T_PH_Rubble）、
//      Tint 暖沙色、UVScale 1.35；预分配全部实例藏在 z=-50000cm；GritPools/GritXfs/GritCursor 同步初始化；
//   2) 沙粒：引擎 Plane + M_SandTwister 建 GrainISM 与 GrainMID（Tex=T_TwisterPuff，BaseColor 暖沙金 (0.80,0.62,0.36)，
//      Opacity 0.62，Gain 1.0），预分配 1200 个隐藏实例；
//   3) 复位所有发射累加器/轮索引/落地尘冷却，并打印池容量日志 [FR-SPRAY]。
// ----------------------------------------------------------------------------
void AFuelWorld::BuildWheelSprayPools()
{
	using namespace FuelSprayLocal;
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* StreakMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* StreakTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* FallbackStone = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_FH_Stone01.SM_FH_Stone01"), nullptr, LOAD_NoWarn | LOAD_Quiet);

	// ── 小工具：按贴图名加载 /Game/FuelRace/Textures/<Name>.<Name>（静默，缺失返回 nullptr）──
	auto LoadTex = [](const FString& N) -> UTexture*
	{
		return LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
	};

	GritISMs.Reset(); GritMIDs.Reset(); GritPools.Reset(); GritXfs.Reset(); GritCursor.Reset();
	const FTransform Hidden(FVector(0.f, 0.f, HiddenZ));
	// ── 逐变体创建砾石 HISM 与 PBR 材质 MID，并初始化 GritISMs/GritPools/GritXfs/GritCursor ──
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
			// ── 受光翻滚的碎石投射小阴影（写实感关键线索）；BoundsScale 600 避免实例飞出包围盒被误裁剪 ──
			ISM->SetCastShadow(true); // sun-lit tumbling chunks throwing tiny shadows = the realism cue
			ISM->SetReceivesDecals(false);
			ISM->bAffectDistanceFieldLighting = false;
			ISM->SetBoundsScale(600.f);
			if (GroundMaster)
			{
				// ── 砾石 PBR 材质：Tex 反照率 / NormalTex 法线 / RoughTex 粗糙度（打包 _arm），暖沙 Tint，UVScale 1.35 ──
				MID = UMaterialInstanceDynamic::Create(GroundMaster, this);
				const FString TexName = GritTexNames[Vari];
				UTexture* Tex = LoadTex(TexName);
				if (!Tex) Tex = LoadTex(TEXT("T_PH_Rubble"));
				UTexture* Nrm = LoadTex(TexName + TEXT("_N"));
				UTexture* Arm = LoadTex(TexName + TEXT("_arm"));
				if (Tex) MID->SetTextureParameterValue(TEXT("Tex"), Tex);
				if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
				if (Arm) MID->SetTextureParameterValue(TEXT("RoughTex"), Arm);
				// P34r 砾石 Tint 调暗 (0.98,0.88,0.74)→(0.72,0.60,0.45)：之前太亮读成“橙色纸片”，改为深色碎石块
				MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.72f, 0.60f, 0.45f, 1.f));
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
	// ── 沙粒条带池：引擎 Plane + M_SandTwister（自发光 = Tex×BaseColor，透明度 = Tex.A×Opacity×Gain），不投影不贴花 ──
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
	// P47：创建竖直尘幕池（贴地尘帘层，与尘团同配色，见 FuelWorldDustVeil.cpp）
	BuildDustVeils();

	UE_LOG(LogTemp, Display, TEXT("[FR-SPRAY] pools: gritISMs=%d gritSlots=%d grainISM=%d grainSlots=%d"),
		GritISMs.Num(), GritCounts[0] + GritCounts[1] + GritCounts[2] + GritCounts[3], GrainISM ? 1 : 0, GrainPool.Num());
}

// ---------------------------------------------------------------------------------------------------------
// Emission (called from UpdateWheelDustTrails for each pooled emitter tick)
// ---------------------------------------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::EmitWheelGrit
// 作用：从指定后轮发射一颗弹道砾石（由 UpdateWheelDustTrails 的砾石层累加器按概率调用）。
// 参数：V 车辆；Wheel 轮索引；Inten 地表强度；SizeK 地表尺寸系数；SpeedF 速度因子 (0..1)；SlipF 侧滑因子 (0..1)。
// 流程：按 30%/28%/24%/18% 概率挑选变体 0..3 → 环形游标取槽 → 尺寸 Base = Lerp(0.80,1.55, rand^1.5) × (0.84+0.30·SizeK)
//   × (0.85+0.35·PowF)（PowF=油门+氮气 0.35）并加各轴 ±14~18% 不规则比例 → 半径 = 变体基准半径×Base×0.92 →
//   发射扇区绕后方向 ±(24°+14°·SlipF)，后抛 300..800cm/s ×(0.72+0.45·SpeedF+0.34·PowF)，上抛 300..760cm/s ×
//   (0.70+0.45·SpeedF+0.25·SlipF) → 初速度 = 车速惯性 12..42% + 后抛 + 侧向 ±150cm/s，竖直 = 上抛 →
//   出生位置在轮后 8..38cm、侧向 ±15cm、离地 半径+2cm → 随机翻滚轴与 8..24rad/s 角速度，初始随机朝向，寿命 1.15..2.05s。
// ----------------------------------------------------------------------------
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
	// ── 变体分布：中等卵石（变体 0/1）为主 58%，长碎片与细小砾石占其余；环形游标覆盖槽位 ──
	const int32 Vari = (R < 0.30f) ? 0 : (R < 0.58f) ? 1 : (R < 0.82f) ? 2 : 3;
	if (!GritPools.IsValidIndex(Vari) || GritPools[Vari].Num() == 0) return;
	const int32 Slot = GritCursor[Vari];
	GritCursor[Vari] = (Slot + 1) % GritPools[Vari].Num();
	FSprayGrit& G = GritPools[Vari][Slot];

	// Chunk size: mesh at 1.0 is the real scanned stone (3..10.5 cm); a long tail of bigger fist-sized chunks sells the
	// roostertail from the chase camera.
	// ── P34 尺寸：幂分布更偏向细碎土块（0.55..1.55，长尾保留拳头大石块），三轴加 ±14~18% 不规则缩放；砾石半径按其基准×Base×0.92 ──
	const float Base = FMath::Lerp(0.55f, 1.55f, FMath::Pow(FMath::FRand(), 1.70f)) * (0.84f + 0.30f * SizeK) * (0.85f + 0.35f * PowF);
	const FVector Sc(Base * FMath::FRandRange(0.86f, 1.14f), Base * FMath::FRandRange(0.86f, 1.14f), Base * FMath::FRandRange(0.82f, 1.18f));
	const float Radius = GritRadiusCm[Vari] * Base * 0.92f;

	// Launch: a tyre rolling over a stone squeezes it backwards and lifts it. It keeps a share of the car's velocity
	// (inertia), gets kicked up + rearwards inside a ±(24°+14°) fan, with a sideways scatter that grows in a slide.
	// ── P34 发射方向：绕正后方 ±(24°+14°×侧滑) 扇形；后抛 340..880、上抛 420..1050（抛物线更高，土块沿烟云上缘划弧飞溅）──
	// ── P64（用户：“压低车位沙尘，现在飞的漫天都是”）……砾石上抛 420..1050 → 240..560、后抛 340..880 → 300..760：
	//    石子从“飞过车顶”回到贴着尘浪上缘 1..2m 的小抛物线，仍保留翻滚弹跳 ──
	const float Yaw = FMath::FRandRange(-1.f, 1.f) * FMath::DegreesToRadians(24.f + 14.f * SlipF);
	const FVector Back = (-Fwd * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw)).GetSafeNormal();
	const float BackSpd = FMath::FRandRange(300.f, 760.f) * (0.75f + 0.45f * SpeedF + 0.36f * PowF);
	const float UpSpd = FMath::FRandRange(240.f, 560.f) * (0.72f + 0.42f * SpeedF + 0.25f * SlipF);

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

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::EmitWheelGrain
// 作用：从指定后轮发射一颗运动模糊沙粒条带（由 UpdateWheelDustTrails 的沙粒层累加器调用）。
//   比砾石更轻更快：扇形更窄 ±(15°+11°·SlipF)，后抛 360..1150cm/s ×(0.68+0.50·SpeedF+0.35·PowF)×(0.85+0.30·SizeK)，
//   上抛 230..820cm/s ×(0.70+0.45·SpeedF)，继承车速 15..50%，侧向 ±120；出生在轮后 8..32cm、离地 4..24cm；
//   寿命 0.16..0.42s（×尺寸系数）；条带长度 = 速度×0.012..0.023 夹在 12..88cm，半宽 1.8..4.2cm（×尺寸系数），随机种子。
// ----------------------------------------------------------------------------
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
	// ── 发射扇形比砾石更窄、寿命更长，让沙粒像一片水雾般拖在车后（而不是蒲公英式炸开）──
	// ── P64：沙粒上抛 230..820 → 120..400、后抛 360..1150 → 320..900，沙帘压回贴地尘浪高度以内 ──
	const float Yaw = FMath::FRandRange(-1.f, 1.f) * FMath::DegreesToRadians(15.f + 11.f * SlipF);
	const FVector Back = (-Fwd * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw)).GetSafeNormal();
	const float BackSpd = FMath::FRandRange(320.f, 900.f) * (0.68f + 0.50f * SpeedF + 0.35f * PowF) * (0.85f + 0.30f * SizeK);
	const float UpSpd = FMath::FRandRange(120.f, 400.f) * (0.70f + 0.45f * SpeedF);

	G.Pos = C - Fwd * FMath::FRandRange(8.f, 32.f) + FVector(FMath::FRandRange(-16.f, 16.f), FMath::FRandRange(-16.f, 16.f), FMath::FRandRange(4.f, 24.f));
	G.Vel = Vcm * FMath::FRandRange(0.15f, 0.50f) + Back * BackSpd + Right * FMath::FRandRange(-120.f, 120.f);
	G.Vel.Z = UpSpd;
	G.Age = 0.f;
	G.Life = FMath::FRandRange(0.16f, 0.42f) * (0.85f + 0.40f * SizeK);
	const float Spd = G.Vel.Size();
	// ── P35 沙粒条带更亮更粗（云内飞溅的沙粒粒子效果）：半宽 1.4..3.4→1.8..4.0 cm，条带长上限 64→72cm ──
	G.Len = FMath::Clamp(Spd * FMath::FRandRange(0.010f, 0.019f), 10.f, 72.f);
	G.Wid = FMath::FRandRange(1.8f, 4.0f) * (0.8f + 0.4f * SizeK);
	G.Seed = FMath::FRand();
	G.bActive = true;
}

// ---------------------------------------------------------------------------------------------------------
// Simulation + ISM upload (called every frame from AFuelWorld::Tick right after UpdateWheelDustTrails)
// ---------------------------------------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateWheelSpray
// 作用：每帧推进车轮抛射的砾石与沙粒并写回 ISM（Tick 中紧接 UpdateWheelDustTrails 调用）。
//   1) 材质动态调色：GrainMID 按昼夜因子（0.10..1.0）× 日照色（与 CurSunColor 混 45%）× 风暴衰减（1.10-0.32·CloudStorm）
//      与暖沙金 (1.04,0.82,0.52) 相乘，透明度 0.34..0.70 随昼夜，保证夜间不自发光、沙暴中不发白；
//      DustPuffMID 取 FFuelTerrain::ColorAt(相机位置) 的地面主色，抬亮度 Lift（0.55..1.9 有界，防止曝白）并混 26% 暖白，
//      再乘昼夜与风暴衰减（P26 烟尘随地面颜色动态调整）；
//   2) 砾石：年龄/寿命（超时隐藏）；重力 980cm/s² + 空气阻力 exp(-0.30Dt)；地形高度 + 半径 为地板，触地时若入射速度 >85cm/s、
//      反弹次数 <2 且水平速度² >900 则反弹（竖直 ×0.30..0.44、水平 ×0.52、±8..18rad/s 新翻滚轴），
//      并（冷却 0.045s 且距相机 38m 内）生成一团落地尘 PS=半径×7（14..44cm）；否则竖直清零并按 exp(-5.5Dt)/exp(-4.0Dt)
//      滑停；按 角轴×角速度×Dt 更新四元数自转；最后 0.25s 缩放淡出避免突然消失；批量写回并更新包围盒；
//   3) 沙粒：重力 0.55g + 强阻力 exp(-1.45Dt)；包络 Env = sqrt(sin(π·age/life)) 淡入淡出；距相机 55..195cm 近距淡出；
//      构造面向相机的条带矩阵（X 长边 = 速度在垂相机平面上的投影，Y 短边 = 相机方向 × 长边，Z 指向相机），缩放 (Len, Wid, 1)；
//      批量写回并更新包围盒。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateWheelSpray(float Dt)
{
	using namespace FuelSprayLocal;
	if (Dt <= 0.f) return;
	static const bool bP96NewISM = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_NEWISM")) == TEXT("1");
	const FVector Cam = LastCamPos;

	// ── P64（用户：“尘色如果是实时计算的，可以优化下，减少 probe 频率，提升性能”）：
	//    尘色确实是每帧实时算的（FFuelTerrain::ColorAt = SinaiColorM 的 10 段折线投影 + 3×Fbm，SS3 附近还有 16 细分曲线投影）。
	//    原来 GrainMID 与 DustPuffMID 各调一次 ColorAt、DustPuffMID 再调一次 HeightCm → 每帧 3 次。
	//    现在共用一份缓存：距上次采样 ≥0.25s 或相机水平位移 >600cm（约 10m/s 车速下 1 次/0.6s）才重采样 ──
	DustProbeAge += Dt;
	{
		const float DX = Cam.X - DustProbeXY.X;
		const float DY = Cam.Y - DustProbeXY.Y;
		if (DustProbeAge >= 0.25f || DX * DX + DY * DY > 600.f * 600.f)
		{
			DustProbeAge = 0.f;
			DustProbeXY = FVector2D(Cam.X, Cam.Y);
			DustProbeColor = FFuelTerrain::ColorAt(Cam.X, Cam.Y);
			DustProbeGroundZ = FFuelTerrain::HeightCm(Cam.X, Cam.Y);
		}
	}
	const FLinearColor GroundCol = DustProbeColor;

	// ---- sun / clock driven tint so the spray obeys the 24h cycle (no self-glowing grains or dust at night) ----
	// ── P34 沙粒条带调色：改为跟随地面主色（不再用亮金白），压低不透明度，避免读成白色羽毛状划痕 ──
	if (GrainMID)
	{
		const float DayL = FMath::Lerp(0.10f, 1.0f, CurDayFactor);
		const float StormL = FMath::Clamp(1.08f - 0.30f * CurCloudStorm, 0.60f, 1.08f);
		const FLinearColor G = GroundCol;
		const float Lum = FMath::Max(0.06f, 0.30f * G.R + 0.59f * G.G + 0.11f * G.B);
		const float Lift = FMath::Clamp(1.02f / FMath::Max(Lum, 0.22f), 0.62f, 1.75f);
		// P72-B：地面色相与太阳 tint 均过冷暖收敛，沙粒条带不继承冷蓝/偏绿相
		const FLinearColor Mix = NeutralWarm(FMath::Lerp(G, FLinearColor(1.0f, 0.88f, 0.70f), 0.12f) * Lift);
		const FLinearColor SunTint = NeutralWarm(FMath::Lerp(FLinearColor::White, CurSunColor, 0.40f));
		const float L = DayL * StormL;
		// P86：雨天把飞溅条带从干沙金调成深褐湿润泥沙色（保留昼夜/风暴亮度），并提高一点不透明度让湿泥可见
		const float MudK = FMath::Clamp(RainAmount, 0.f, 1.f);
		const FLinearColor DryCol(Mix.R * SunTint.R * L, Mix.G * SunTint.G * L, Mix.B * SunTint.B * L, 1.f);
		const FLinearColor MudCol(0.30f * SunTint.R * L, 0.21f * SunTint.G * L, 0.14f * SunTint.B * L, 1.f);
		const FLinearColor OutCol = FMath::Lerp(DryCol, MudCol, MudK * 0.90f);
		GrainMID->SetVectorParameterValue(TEXT("BaseColor"), OutCol);
		GrainMID->SetScalarParameterValue(TEXT("Opacity"), FMath::Lerp(0.30f, 0.62f, CurDayFactor) * (1.f + 0.30f * MudK)); // P35/P86：雨水泥沙更醒目
	}
	// ── P40 沙尘颜色匹配地面颜色（用户：“沙尘匹配地面颜色！”）：
	//   旧 P36 调色把地面色相向暖白混 60%、再乘固定暖金 SunColor(0.84,0.48,0.24) → 沙丘/砾石/盐碱/红岩全被染成同一种棕金。
	//   材质最终色 = BaseColor × lerp(ShadeColor, SunColor, lit)，改为“地面反照率 G 的色相贯穿三段”：
	//     Gn = G 归一化亮度（纯色相，亮度=1）；GnS = 以 1 为中心把色相饱和度放大约 1.55×（Gn + (Gn−1)·0.55，夹 0.2..1.8）
	//        —— 粉尘在阳光下的散射色比地面漫反射更集中，饱和度略高于地面反照率才读得出“沙=暖金 / 盐=灰白 / 红岩=赭红”
	//     BaseColor  = lerp(White, GnS, 0.10) × Day × Storm
	//     SunColor   = lerp(GnS, White, 0.10) × 0.52 × SunTint × SunL   （p40 首拍 0.62 且未增饱和 → 线性 R 1.26 被 tonemap 洗成灰白）
	//     ShadeColor = lerp(GnS, White, 0.05) × 0.12 × ShadeL
	//   例（线性）：沙丘 G(0.68,0.53,0.35)→受光≈(0.69,0.47,0.25) 暖沙金；盐碱 G(0.89,0.89,0.90)→≈(0.52,0.50,0.48) 灰白尘；
	//              砾石 G(0.42,0.40,0.36)→≈(0.55,0.46,0.37) 灰褐尘；红岩 G(0.50,0.31,0.20)→≈(0.88,0.44,0.19) 赭红尘。
	if (DustPuffMID)
	{
		// ── P64：地面主色取上面节流缓存的 GroundCol（原每帧一次 FFuelTerrain::ColorAt），与 GrainMID / DustVeilMID 共用 ──
		const FLinearColor G = GroundCol;
		const float Lum = FMath::Max(0.05f, 0.30f * G.R + 0.59f * G.G + 0.11f * G.B);
		const FLinearColor Gn(FMath::Clamp(G.R / Lum, 0.f, 2.2f), FMath::Clamp(G.G / Lum, 0.f, 2.2f), FMath::Clamp(G.B / Lum, 0.f, 2.2f), 1.f);
		FLinearColor GnS(
			FMath::Clamp(Gn.R + (Gn.R - 1.f) * 0.35f, 0.20f, 1.80f),
			FMath::Clamp(Gn.G + (Gn.G - 1.f) * 0.35f, 0.20f, 1.80f),
			FMath::Clamp(Gn.B + (Gn.B - 1.f) * 0.35f, 0.20f, 1.80f), 1.f);
		// P72-B：色相饱和度放大后再过冷暖收敛——盐碱/浅色地 B≥G≥R 时，微蓝白相不再被放大进 Base/Sun/Shade 三段
		GnS = NeutralWarm(GnS);
		const float Day = FMath::Lerp(0.20f, 1.0f, CurDayFactor);
		const float Storm = FMath::Clamp(1.06f - 0.30f * CurCloudStorm, 0.58f, 1.06f);
		// P47b：雷雨时尘团/尘幕不是自发光体 → 随雨量压暗（否则阴雨天里一片亮金尘云很违和）
		const float RainDim = FMath::Lerp(1.f, 0.46f, FMath::Clamp(RainAmount, 0.f, 1.f));
		const float L = Day * Storm * RainDim;
		// ── P47 色调微调：BaseColor 混白 0.10→0.16（去黄雾感）、SunColor 强度 0.47→0.52 且混白 0.10→0.18（受光云顶更亮更接近天然沙尘散射）──
		const FLinearColor Base = FMath::Lerp(FLinearColor::White, GnS, 0.16f);
		DustPuffMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(Base.R * L, Base.G * L, Base.B * L, 1.f));
		// 光照方向：SunDir 是“地面指向太阳”的单位向量；夜间/异常时回退左上方 45°
		const FVector Ld = SunDir.IsNearlyZero() ? FVector(0.35f, 0.25f, 0.90f) : SunDir.GetSafeNormal();
		DustPuffMID->SetVectorParameterValue(TEXT("LightDir"), FLinearColor(Ld.X, Ld.Y, Ld.Z, 0.f));
		const float SunL = FMath::Lerp(0.42f, 1.0f, CurDayFactor) * FMath::Lerp(1.f, 0.55f, FMath::Clamp(RainAmount, 0.f, 1.f));
		const float ShadeL = FMath::Lerp(0.55f, 1.0f, CurDayFactor);
		const FLinearColor SunTint = NeutralWarm(FMath::Lerp(FLinearColor::White, CurSunColor, 0.35f));
		const FLinearColor SunC = FMath::Lerp(GnS, FLinearColor::White, 0.18f);
		DustPuffMID->SetVectorParameterValue(TEXT("SunColor"), FLinearColor(SunC.R * SunTint.R * 0.52f * SunL, SunC.G * SunTint.G * 0.52f * SunL, SunC.B * SunTint.B * 0.52f * SunL, 1.f));
		const FLinearColor ShdC = FMath::Lerp(GnS, FLinearColor::White, 0.05f);
		DustPuffMID->SetVectorParameterValue(TEXT("ShadeColor"), FLinearColor(ShdC.R * 0.115f * ShadeL, ShdC.G * 0.115f * ShadeL, ShdC.B * 0.115f * ShadeL, 1.f));
		// P72-B QA 遥测：P76-2 起 2s 节流打印地面反照率/收敛后 tint/三段尘色，便于核对日出/正午/黄昏与四类天气下不偏蓝绿
		{
			static float ColorLogTimer = 0.f;
			ColorLogTimer += Dt;
			if (ColorLogTimer >= 2.f)
			{
				ColorLogTimer = 0.f;
				UE_LOG(LogTemp, Display, TEXT("[FR-RUTCOLOR] ground=(%.3f,%.3f,%.3f) sunTint=(%.3f,%.3f,%.3f) base=(%.3f,%.3f,%.3f) sun=(%.3f,%.3f,%.3f) shade=(%.3f,%.3f,%.3f) day=%.2f storm=%.2f rain=%.2f"),
					G.R, G.G, G.B, SunTint.R, SunTint.G, SunTint.B, Base.R, Base.G, Base.B,
					SunC.R * SunTint.R * 0.52f * SunL, SunC.G * SunTint.G * 0.52f * SunL, SunC.B * SunTint.B * 0.52f * SunL,
					ShdC.R * 0.115f * ShadeL, ShdC.G * 0.115f * ShadeL, ShdC.B * 0.115f * ShadeL,
					CurDayFactor, CurCloudStorm, RainAmount);
			}
		}
		// ── P61（用户：“降低车辆尾部沙尘的透明度”）：尘团材质全局 Opacity ×0.78（与粒子端 TailDustOpacityK=0.72 叠加，约 -44%），
		//    尾部尘云更通透，透过尘幕仍能看清车尾和路面 ──
		DustPuffMID->SetScalarParameterValue(TEXT("Opacity"), FMath::Lerp(0.62f, 1.0f, CurDayFactor) * 0.78f);
		// P37 逆光透光絮边亮度倍率（材质内改为 sprite 薄边×细节撕裂×迎日窗口×RimK）：p36 的 0.10 是按旧“死代码”调的，
		// 现在乘满后约 1.0×SunColor 形成暖金亮边；夜间压到 0.10 不自发光
		DustPuffMID->SetScalarParameterValue(TEXT("BackGlow"), FMath::Lerp(0.08f, 0.50f, CurDayFactor));
		DustPuffMID->SetScalarParameterValue(TEXT("RimPower"), 0.38f);
		// 云内高度梯度：云底 Z = 相机脚下地形高；p36 的 1/220 让中段直接跳到受光色（只剩黑/白两档）→ p36b 放缓到 1/340，
		//   贴地尘墙深赭、1..2m 的中层翻卷处在暖金橙过渡带、2.5m+ 云顶暖金
		DustPuffMID->SetScalarParameterValue(TEXT("CloudBaseZ"), DustProbeGroundZ); // P64：复用缓存的相机脚下地形高
		// ── P42 云体高度梯度跨度 340→400cm：整片云从底到顶的明暗过渡更细腻（减少一大块均匀亮黄、顶部不过早饱和）──
	DustPuffMID->SetScalarParameterValue(TEXT("CloudInvTop"), 1.f / 400.f);
		// ── P47 竖直尘幕（M_DustVeil）共用同一套地面匹配配色：底暗顶亮 + 底浓顶淡在材质内完成 ──
		if (DustVeilMID)
		{
			DustVeilMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(Base.R * L, Base.G * L, Base.B * L, 1.f));
			DustVeilMID->SetVectorParameterValue(TEXT("SunColor"), FLinearColor(SunC.R * SunTint.R * 0.55f * SunL, SunC.G * SunTint.G * 0.55f * SunL, SunC.B * SunTint.B * 0.55f * SunL, 1.f));
			DustVeilMID->SetVectorParameterValue(TEXT("ShadeColor"), FLinearColor(ShdC.R * 0.13f * ShadeL, ShdC.G * 0.13f * ShadeL, ShdC.B * 0.13f * ShadeL, 1.f));
			// P61：尘幕 Opacity 再 ×0.72（与尘团同步降低尾部沙尘不透明度）
			DustVeilMID->SetScalarParameterValue(TEXT("Opacity"), FMath::Lerp(0.42f, 0.58f, CurDayFactor) * 0.72f);
		}
	}
	GritDustCooldown = FMath::Max(0.f, GritDustCooldown - Dt);

	// ---- gravel chunks: gravity + drag, terrain contact, 2 tumbling bounces, settle, fade ----
	// ── 砾石段：逐变体推进池中活跃粒子（非激活槽位保持在 z=-50000 隐藏）──
	for (int32 Vari = 0; Vari < GritPools.Num(); ++Vari)
	{
		TArray<FSprayGrit>& Pool = GritPools[Vari];
		if (Pool.Num() == 0 || !GritXfs.IsValidIndex(Vari)) continue;
		TArray<FTransform>& Xf = GritXfs[Vari];
		UInstancedStaticMeshComponent* GritISM = GritISMs.IsValidIndex(Vari) ? GritISMs[Vari].Get() : nullptr;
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
				if (GritISM && bP96NewISM) GritISM->UpdateInstanceTransform(I, Xf[I], true, false, false);
				continue;
			}
			G.Vel.Z -= 980.f * Dt;
			// ── 重力 980cm/s² + 空气阻力 exp(-0.30Dt)，位置积分 ──
			G.Vel *= FMath::Exp(-0.30f * Dt); // air drag
			G.Pos += G.Vel * Dt;

			const float Gz = FFuelTerrain::HeightCm(G.Pos.X, G.Pos.Y);
			const float Floor = Gz + G.Radius;
			if (G.Pos.Z <= Floor)
			{
				G.Pos.Z = Floor;
				const float Vz = -G.Vel.Z; // downward impact speed
				const float Horiz2 = G.Vel.X * G.Vel.X + G.Vel.Y * G.Vel.Y;
				// ── 反弹条件：入射速度 >85cm/s、反弹未超 2 次且仍有水平速度（>30cm/s）：垂直 ×0.30..0.44、平面摩擦 ×0.52、重新随机翻滚 ──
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
						// ── 落地尘：0.045s 冷却限流且仅 38m 内的反弹才冒尘，避免抢光车轮烟尘预算；尘团尺寸 PS = 半径×7（14..44cm），抬升 PS×0.39 ──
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
			// ── 寿命最后 0.25s 缩放淡出以免突然消失；写回实例变换（姿态、位置、缩放×Fade）──
			const float Fade = FMath::Clamp((G.Life - G.Age) / 0.25f, 0.f, 1.f);
			Xf[I] = FTransform(G.Rot, G.Pos, G.Scale * Fade);
			if (GritISM && bP96NewISM) GritISM->UpdateInstanceTransform(I, Xf[I], true, false, false);
		}
		if (GritISM && bAny)
		{
			// 默认保留旧路径（BatchUpdate + MarkRenderStateDirty）：实测新实例数据路径 GPU 帧耗反而高 10–25ms
			if (bP96NewISM) GritISM->MarkRenderInstancesDirty();
			else GritISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
		}
	}

	// ---- sand grain streaks: light gravity + strong drag, camera-facing quads aligned with velocity ----
	// ── 沙粒条带段：轻重力 0.55g + 强阻力 exp(-1.45Dt)，面向相机、长边沿速度方向的四边形 ──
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
				if (bP96NewISM) GrainISM->UpdateInstanceTransform(I, GrainXfs[I], true, false, false);
				continue;
			}
			S.Vel.Z -= 980.f * 0.55f * Dt;
			S.Vel *= FMath::Exp(-1.45f * Dt);
			S.Pos += S.Vel * Dt;
			const float T = FMath::Clamp(S.Age / S.Life, 0.f, 1.f);
			// ── 包络：sqrt(sin(π·T)) 出生淡入、死亡淡出；同时计算近相机淡出 NearFade ──
			const float Env = FMath::Sqrt(FMath::Sin(PI * T)); // pop-in / pop-out envelope
			const float CamDist = FVector::Dist(S.Pos, Cam);
			// ── 距相机 55..195cm 内逐渐缩小，避免条带贴近镜头糊屏 ──
			const float NearFade = FMath::Clamp((CamDist - 55.f) / 140.f, 0.f, 1.f);
			const FVector ToCam = (Cam - S.Pos).GetSafeNormal();
			FVector Long = S.Vel - ToCam * FVector::DotProduct(S.Vel, ToCam);
			if (!Long.Normalize())
			{
				Long = FVector::CrossProduct(ToCam, FVector::UpVector).GetSafeNormal();
				if (Long.IsNearlyZero()) Long = FVector::ForwardVector;
			}
			// ── 条带基向量：Long = 速度在相机平面的投影（归一化），Short = 相机方向 × Long；矩阵列 (Long, Short, ToCam, Pos) 即面向相机的条带 ──
			const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
			const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(S.Pos, 1.f));
			FTransform Xf(M);
			const float Sc = Env * NearFade;
			Xf.SetScale3D(FVector(S.Len / 100.f * Sc, S.Wid / 100.f * Sc, 1.f));
			GrainXfs[I] = Xf;
			if (bP96NewISM) GrainISM->UpdateInstanceTransform(I, Xf, true, false, false);
		}
		if (bAny)
		{
			// 默认保留旧路径（BatchUpdate + MarkRenderStateDirty）：实测新实例数据路径 GPU 帧耗反而高 10–25ms
			if (bP96NewISM) GrainISM->MarkRenderInstancesDirty();
			else GrainISM->BatchUpdateInstancesTransforms(0, GrainXfs, true, true, true);
		}
	}
}