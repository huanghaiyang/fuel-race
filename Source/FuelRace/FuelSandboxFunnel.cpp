// ============================================================================
// 文件：FuelSandboxFunnel.cpp
// 所属模块：沙盒/沙暴引擎 —— 龙卷风的可见表现：细丝/薄纱粒子（ISM）、双壳尘漏斗网格（ProceduralMesh）+ 螺旋尘绳
// 文件职责：
//   - InitTwisterParticles()：按固定种子 20261221 生成 1600 个核心壁粒子（Kind 0：5 条丝带臂 Strand=I%5，Tp 0..1，尺寸随高度
//     130→430cm×随机 0.6..1.4）+ 2600 个薄纱池粒子（约 60% Kind 1 外包围尘片 Tp 0..1 尺寸 280→700cm；约 40% Kind 2 地面
//     碎屑裙 Tp∈[0,0.085] 尺寸 200..460cm）；按漏斗半径剖面 R(T)=R0×(0.34+0.90T^0.58+0.8T^6) 与各自半径倍率（核心 1.0、
//     外纱 1.15..1.7、碎屑裙 1.2..2.1）算出螺旋初始位置（相位含臂偏移与高度扭曲角 Tp×7.5/4.0）写入 TwisterXf/VeilXf；运行时
//     新建两个 ISM（引擎 Plane，无碰撞/不投影/不接收贴花/不影响距离场，AddInstances 初始化、UpdateBounds、BoundsScale 1500
//     防止移动时被视锥剔除）；共享 M_SandTwister 软粒子母材质 + T_TwisterPuff 贴图：核心 MID 棕色 (0.66,0.50,0.34) 透明 0.36
//     Gain 0.55，薄纱 MID 浅太阳晒褪色 (0.80,0.64,0.46) 透明 0.32；-SbDebugTwister 时套基础材质便于调试；输出诊断日志。
//   - InitFunnelMesh()：建双壳漏斗网格（40 环×36 段，共用同一套索引，顶点/法线每帧更新）+ 两组×3 条螺旋尘绳（56 环×8 边）；
//     UV：漏斗壳 U 随高度剪切（螺旋扭转的纤维纹理），内壳 U=A×2+T×3.05、V=T×2.5，外壳 U=A+T×2.15、V=T×2；尘绳 U 绕管一周、
//     V 沿绳 7/6 平铺；运行时新建 ProceduralMesh（不异步烘焙、不投影），4 个 section：0 内核、1 外袖、2 内尘绳、3 外尘绳；同一母
//     材质 M_SandFunnelShell + T_FunnelShell 建 4 个 MID：内核深棕 (0.30,0.19,0.095) 不透明 Gain 2.9；外袖 (0.42,0.29,0.16)
//     透明 0.62 Gain 1.45；内尘绳 (0.32,0.20,0.10) Gain 2.6；外尘绳 (0.50,0.35,0.20) 透明 0.72 Gain 1.25；-SbDebugTwister 时
//     四 section 换基础材质便于定位；输出日志。
//   - UpdateFunnelMesh(Dt)：（P28 修“龙卷风贴图是白色的”）该母材质为 Unlit，旧版浅色叠加被 tonemap 成近白柱：每 0.25s 取龙卷风
//     脚下地面反照率 FFuelTerrain::ColorAt→归一化色相 Hue，按亮度/去饱和重设 4 个 MID 的 BaseColor（核心 0.25/去饱和 0.30、
//     外袖 0.39/0.38、内绳 0.29/0.30、外绳 0.46/0.42，单通道≤0.62），让漏斗呈被太阳照亮的尘土色。每帧重算两壳顶点：
//     半径剖面同粒子；法线由径向斜率得 Nz（夹 -0.55..0.25）；轴按 TornadoAxisAt(T) 横向弯曲；半径叠加 3/5/7 次谐波波纹
//     （相位含 SimTime×TornadoSpinScale —— P14 半速）；着色：半兰伯特包裹光照 Lerp(0.36,1.06) + 朝向相机边缘光（核心 0.05、
//     外袖 0.16）×Wrap 权重，内核整体 ×0.62 处于自身阴影、上限 0.98/0.90；alpha 底部 3.5% 与顶部（核心 16%/外袖 22%）渐隐、
//     随高度 1→0.72、轻微脉动；再乘/遮 2 条核心或 3 条外袖的螺旋明暗臂（Arm 主 + Arm2 次，与波纹相位锁相，明脊暗谷沿螺旋
//     向上扫动）；写入顶点色 (偏暖的 Shade×Wrap 权重, Alpha)；上传两壳；设置 ScrollU/V（核心 -2.6/-2.15×TS，外袖 -1.45/-1.55×TS）
//     让贴图螺旋向上流动；调用 UpdateFunnelRopes 并设尘绳 V 滚动（内 -3.2×TS、外 -2.4×TS）。
//   - UpdateFunnelRopes(Dt)：两组尘绳（内 RadFactor 0.90/Tube 0.145/1.85 圈/自转 6.6rad/s；外 1.16/0.105/1.20 圈/4.2rad/s），
//     均乘 SimTime×TornadoSpinScale（P14 半速）；每条绳角度 A=A0+T×2π×圈数+KS×自转速度 → 软木塞螺旋向上；两端 sin 收尖
//     并入漏斗；中心线 0.06 呼吸摆动模拟湍流；法线朝外，包裹光照 Lerp(0.58,1.16) 内组 ×0.86、上限 1.08；alpha = 底部/顶部
//     渐隐×上冲脉冲（T×22 相位）×(内 0.96/外 0.85)；分别上传 section 2/3。
// ============================================================================

#include "FuelSandbox.h"
#include "FuelTypes.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "FuelSandboxInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitTwisterParticles
// 作用：初始化细丝/薄纱/碎屑裙粒子池并创建两个运行时 ISM 及软粒子材质 MID（详见文件头）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitTwisterParticles()
{
	TwisterParticles.SetNum(TwisterCount);
	TwisterXf.SetNum(CoreCount);
	VeilXf.SetNum(VeilCount);
	FilamentNodes.SetNum(Filaments);
	FilamentRZ.SetNum(Filaments);
	FRandomStream Rng(20261221);
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		P.Seed = Rng.FRand();
		P.Phase = Rng.FRand() * 2.f * PI;
		if (I < CoreCount)
		{
			// Dense helical wall: 5 ribbon arms; Phase drifts with Omega(Tp) so the arms shear into spirals.
			// ── 核心壁粒子（I<CoreCount）：5 条丝带臂（Strand=I%5），高度占比 Tp 随机 0..1，尺寸随高度 130→430cm ×(0.6+0.8×Seed)；Phase 随 Ω(Tp) 漂移使臂扭成螺旋 ──
			P.Kind = 0;
			P.Strand = I % 5;
			P.Tp = Rng.FRand();
			P.Size = FMath::Lerp(130.f, 430.f, P.Tp) * (0.60f + 0.80f * P.Seed);
		}
		else if (((I - CoreCount) % 5) < 3)
		{
			// Soft outer wisps (~60% of veil pool): wide translucent dust sheets around the funnel.
			// ── 外层薄纱（薄纱池约 60% 的粒子）：3 条错开，Tp 0..1，尺寸 280→700cm×(0.65+0.7×Seed)，宽大半透明尘片围在漏斗外 ──
			P.Kind = 1;
			P.Strand = I % 3;
			P.Tp = Rng.FRand();
			P.Size = FMath::Lerp(280.f, 700.f, P.Tp) * (0.65f + 0.70f * P.Seed);
		}
		else
		{
			// Ground debris skirt (~40% of veil pool): fast low dust ring hugging the base of the vortex.
			// ── 地面碎屑裙（薄纱池约 40%）：Tp∈[0,0.085] 贴近底部高速绕行的尘环，尺寸 200..460cm ──
			P.Kind = 2;
			P.Strand = 0;
			P.Tp = Rng.FRand() * 0.085f;
			P.Size = FMath::Lerp(200.f, 460.f, P.Seed);
		}
		// P52: keep the initial (unscaled) size as Size0 — the ground skirt's per-frame scale multiplies Size0 instead of its own
		// previous output (the old `P.Size * factor` feedback compounded every frame and made skirt puffs flicker in size).
		// ── P52：记录初始基准尺寸 Size0（地面碎屑裙逐帧缩放改为乘 Size0，修掉旧代码 P.Size 自乘反馈造成的尺寸闪变）──
		P.Size0 = P.Size;
		// ── 漏斗半径剖面 R(T)：T^0.58 缓扩 + T^6 顶部急剧外翻；按类型乘半径倍率（核心 1.0、外纱 1.15..1.70、碎屑裙 1.2..2.1）；方位角 = Phase + 臂偏移 + Tp×扭曲量（核心 7.5、其他 4.0）；写入初始实例变换 ──
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(P.Tp, 0.58f) + 0.8f * FMath::Pow(P.Tp, 6.f));
		const float Rad = (P.Kind == 2 ? Rw * (1.2f + 0.9f * P.Seed) : Rw * (P.Kind == 1 ? 1.15f + 0.55f * P.Seed : 1.0f));
		const float Ang = P.Phase + P.Strand * (2.f * PI / (P.Kind == 0 ? 5.f : 3.f)) + P.Tp * (P.Kind == 0 ? 7.5f : 4.0f);
		const FTransform InitXf(FVector(TornadoXY.X + FMath::Cos(Ang) * Rad, TornadoXY.Y + FMath::Sin(Ang) * Rad, TornadoBaseZ + P.Tp * TornadoHeightCm));
		if (I < CoreCount) TwisterXf[I] = InitXf; else VeilXf[I - CoreCount] = InitXf;
	}

	// Two runtime-created ISMs sharing the soft-sprite master material: dense core wall + outer dust envelope / ground skirt.
	if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"));
		UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		const bool bDebug = FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister"));
		UMaterialInterface* Basic = bDebug ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")) : nullptr;
		// ── 运行时 ISM 构造 lambda：NewObject→AddInstanceComponent→挂根→Register→设 Plane 网格/Movable/无碰撞/不投影/不接收贴花/关闭距离场影响→AddInstances 初始实例→UpdateBounds ──
		auto MakeISM = [this, Plane](const TCHAR* Name, const TArray<FTransform>& Init) -> UInstancedStaticMeshComponent*
		{
			UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
			AddInstanceComponent(ISM);
			ISM->SetupAttachment(RootComponent);
			ISM->RegisterComponent();
			ISM->SetStaticMesh(Plane);
			ISM->SetMobility(EComponentMobility::Movable);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetGenerateOverlapEvents(false);
			ISM->SetCastShadow(false);
			ISM->SetReceivesDecals(false);
			ISM->bAffectDistanceFieldLighting = false;
			ISM->AddInstances(Init, false, true, false);
			ISM->UpdateBounds();
			return ISM;
		};
		TwisterISM = MakeISM(TEXT("TwisterISM"), TwisterXf);
		VeilISM = MakeISM(TEXT("VeilISM"), VeilXf);
		// ── 包围盒放大 1500 倍：实例每帧移动时避免视锥/遮挡剔除误判导致整片细丝闪烁消失 ──
		if (TwisterISM) TwisterISM->SetBoundsScale(1500.f);
		if (VeilISM) VeilISM->SetBoundsScale(1500.f);
		if (Master)
		{
			// Core wisps: sparse soft accents hugging the shell (the shell mesh carries the main silhouette).
			TwisterMID = UMaterialInstanceDynamic::Create(Master, this);
			if (Tex) TwisterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			// ── 核心细丝 MID（M_SandTwister + T_TwisterPuff）：P52-4 初始改暖沙褐 (0.42,0.29,0.17)、Opacity 0.34、Gain 0.55（随后每 0.25s 按地面色重设 BaseColor）──
			TwisterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.42f, 0.29f, 0.17f, 1.f));
			TwisterMID->SetScalarParameterValue(TEXT("Opacity"), 0.34f);
			TwisterMID->SetScalarParameterValue(TEXT("Gain"), 0.55f);
			TwisterISM->SetMaterial(0, TwisterMID);
			// Outer wisps + base skirt: paler, sun-bleached dust with softer coverage.
			VeilMID = UMaterialInstanceDynamic::Create(Master, this);
			if (Tex) VeilMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			// ── 外层薄纱 + 地面碎屑裙 MID：P52-4 初始改沙黄褐 (0.54,0.40,0.24)、Opacity 0.30、Gain 0.55（不再用固定浅米白；随后按地面色重设）──
			VeilMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.54f, 0.40f, 0.24f, 1.f));
			VeilMID->SetScalarParameterValue(TEXT("Opacity"), 0.30f);
			VeilMID->SetScalarParameterValue(TEXT("Gain"), 0.55f);
			VeilISM->SetMaterial(0, VeilMID);
		}
		if (Basic)
		{
			TwisterISM->SetMaterial(0, Basic);
			VeilISM->SetMaterial(0, Basic);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] twister filaments=%d particles=%d core=%d veil=%d (ism=%d/%d mid=%d/%d) R0=%.0f height=%.0f gamma=%.0f"),
		Filaments, TwisterCount, CoreCount, VeilCount, TwisterISM ? 1 : 0, VeilISM ? 1 : 0, TwisterMID ? 1 : 0, VeilMID ? 1 : 0,
		TornadoR0Cm, TornadoHeightCm, TornadoGamma);
	if (TwisterISM)
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] ism reg=%d vis=%d hidden=%d mat=%s bounds=(%.0f,%.0f,%.0f)+/-(%.0f,%.0f,%.0f) xf0=(%.0f,%.0f,%.0f) xfN=(%.0f,%.0f,%.0f)"),
			TwisterISM->IsRegistered() ? 1 : 0, TwisterISM->IsVisible() ? 1 : 0, TwisterISM->bHiddenInGame ? 1 : 0,
			TwisterISM->GetMaterial(0) ? *TwisterISM->GetMaterial(0)->GetName() : TEXT("null"),
			TwisterISM->Bounds.Origin.X, TwisterISM->Bounds.Origin.Y, TwisterISM->Bounds.Origin.Z,
			TwisterISM->Bounds.BoxExtent.X, TwisterISM->Bounds.BoxExtent.Y, TwisterISM->Bounds.BoxExtent.Z,
			TwisterXf[0].GetLocation().X, TwisterXf[0].GetLocation().Y, TwisterXf[0].GetLocation().Z,
			TwisterXf[CoreCount - 1].GetLocation().X, TwisterXf[CoreCount - 1].GetLocation().Y, TwisterXf[CoreCount - 1].GetLocation().Z);
		if (VeilISM)
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] veil reg=%d vis=%d mat=%s bounds=(%.0f,%.0f,%.0f)+/-(%.0f,%.0f,%.0f)"),
				VeilISM->IsRegistered() ? 1 : 0, VeilISM->IsVisible() ? 1 : 0,
				VeilISM->GetMaterial(0) ? *VeilISM->GetMaterial(0)->GetName() : TEXT("null"),
				VeilISM->Bounds.Origin.X, VeilISM->Bounds.Origin.Y, VeilISM->Bounds.Origin.Z,
				VeilISM->Bounds.BoxExtent.X, VeilISM->Bounds.BoxExtent.Y, VeilISM->Bounds.BoxExtent.Z);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitFunnelMesh
// 作用：创建双壳漏斗网格 + 螺旋尘绳网格的顶点缓冲/索引/UV，创建运行时 ProceduralMesh 的 4 个 section，并用 M_SandFunnelShell
//   建 4 个 MID（详见文件头）；-SbDebugTwister 时换成基础材质。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitFunnelMesh()
{
	const int32 VCount = FunnelRings * (FunnelSegs + 1);
	auto Alloc = [VCount](TArray<FVector>& V, TArray<FVector>& N, TArray<FVector2D>& UV, TArray<FLinearColor>& C, TArray<FProcMeshTangent>& T)
	{
		V.SetNumZeroed(VCount); N.SetNumZeroed(VCount); UV.SetNumZeroed(VCount);
		C.Init(FLinearColor::White, VCount); T.SetNum(VCount);
	};
	// ── 分配内核/外袖两壳顶点缓冲（40×(36+1) 顶点/壳，法线零值、顶点色白）──
	Alloc(FunnelCoreV, FunnelCoreN, FunnelCoreUV, FunnelCoreC, FunnelCoreT);
	Alloc(FunnelOuterV, FunnelOuterN, FunnelOuterUV, FunnelOuterC, FunnelOuterT);

	TArray<int32> Tris;
	Tris.Reserve((FunnelRings - 1) * FunnelSegs * 6);
	// ── 两壳共用的一套环绕三角索引：每环带每段 2 个三角形，共 (Rings-1)×Segs×6 个索引 ──
	for (int32 R = 0; R < FunnelRings - 1; ++R)
	{
		for (int32 J = 0; J < FunnelSegs; ++J)
		{
			const int32 I0 = R * (FunnelSegs + 1) + J;
			const int32 I1 = I0 + 1;
			const int32 I2 = I0 + (FunnelSegs + 1);
			const int32 I3 = I2 + 1;
			Tris.Append({ I0, I1, I2, I1, I3, I2 });
		}
	}
	for (int32 R = 0; R < FunnelRings; ++R)
	{
		const float T = static_cast<float>(R) / (FunnelRings - 1);
		for (int32 J = 0; J <= FunnelSegs; ++J)
		{
			const int32 Idx = R * (FunnelSegs + 1) + J;
			const float A = static_cast<float>(J) / FunnelSegs;
			// Helical UV mapping: U shears with height so the fibre mask screws upward around the flank (twisted-rope look).
			// ── 螺旋 UV：U 随高度 T 剪切（核心 3.05、外袖 2.15 圈偏移）使纤维遮罩沿侧壁螺旋上升，呈扭绳观感；V 沿高度 T×2.5 / T×2 ──
			FunnelCoreUV[Idx] = FVector2D(A * 2.0f + T * 3.05f, T * 2.5f);
			FunnelOuterUV[Idx] = FVector2D(A * 1.0f + T * 2.15f, T * 2.0f);
		}
	}

	// Helical dust ropes: 3 strands per set, each a tube rolled along the funnel flank (twist handled in UpdateFunnelRopes).
		RopeInV.SetNumZeroed(RopeVerts); RopeInN.SetNumZeroed(RopeVerts); RopeInUV.SetNumZeroed(RopeVerts);
		RopeInC.Init(FLinearColor::White, RopeVerts); RopeInT.SetNum(RopeVerts);
		RopeOutV.SetNumZeroed(RopeVerts); RopeOutN.SetNumZeroed(RopeVerts); RopeOutUV.SetNumZeroed(RopeVerts);
		RopeOutC.Init(FLinearColor::White, RopeVerts); RopeOutT.SetNum(RopeVerts);
		for (int32 H = 0; H < RopeHelices; ++H)
		{
			const int32 Base = H * RopeVertsPerHelix;
			for (int32 R = 0; R < RopeRings; ++R)
			{
				const float T = static_cast<float>(R) / (RopeRings - 1);
				for (int32 J = 0; J <= RopeSides; ++J)
				{
					const int32 Idx = Base + R * (RopeSides + 1) + J;
					const float U = static_cast<float>(J) / RopeSides;
					// U wraps around the tube once; V runs 7 tiles along the rope so the fibre mask reads as flowing strands.
					// ── 尘绳 UV：U 绕管一周（0..1），V 沿绳长 7 段（内）/6 段（外）平铺，让纤维遮罩读作流动的尘丝 ──
					RopeInUV[Idx] = FVector2D(U, T * 7.0f);
					RopeOutUV[Idx] = FVector2D(U, T * 6.0f);
				}
			}
		}
		TArray<int32> RopeTris;
		RopeTris.Reserve(RopeHelices * (RopeRings - 1) * RopeSides * 6);
		for (int32 H = 0; H < RopeHelices; ++H)
		{
			const int32 Base = H * RopeVertsPerHelix;
			for (int32 R = 0; R < RopeRings - 1; ++R)
			{
				for (int32 J = 0; J < RopeSides; ++J)
				{
					const int32 I0 = Base + R * (RopeSides + 1) + J;
					const int32 I1 = I0 + 1;
					const int32 I2 = I0 + (RopeSides + 1);
					const int32 I3 = I2 + 1;
					RopeTris.Append({ I0, I1, I2, I1, I3, I2 });
				}
			}
		}

		// ── 运行时创建漏斗 ProceduralMesh 组件：挂根、Movable、无碰撞/重叠、不投影、不接收贴花、同步烘焙、不影响距离场 ──
		FunnelMesh = NewObject<UProceduralMeshComponent>(this, TEXT("FunnelMesh"));
		AddInstanceComponent(FunnelMesh);
		FunnelMesh->SetupAttachment(RootComponent);
		FunnelMesh->RegisterComponent();
		FunnelMesh->SetMobility(EComponentMobility::Movable);
		FunnelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FunnelMesh->SetGenerateOverlapEvents(false);
		FunnelMesh->SetCastShadow(false);
		FunnelMesh->SetReceivesDecals(false);
		FunnelMesh->bUseAsyncCooking = false;
		FunnelMesh->bAffectDistanceFieldLighting = false;
		// ── 4 个 section：0 内核双壳索引、1 外袖、2 内尘绳（RopeTris）、3 外尘绳 ──
		FunnelMesh->CreateMeshSection_LinearColor(0, FunnelCoreV, Tris, FunnelCoreN, FunnelCoreUV, FunnelCoreC, FunnelCoreT, false);
		FunnelMesh->CreateMeshSection_LinearColor(1, FunnelOuterV, Tris, FunnelOuterN, FunnelOuterUV, FunnelOuterC, FunnelOuterT, false);
		FunnelMesh->CreateMeshSection_LinearColor(2, RopeInV, RopeTris, RopeInN, RopeInUV, RopeInC, RopeInT, false);
		FunnelMesh->CreateMeshSection_LinearColor(3, RopeOutV, RopeTris, RopeOutN, RopeOutUV, RopeOutC, RopeOutT, false);
		FunnelMesh->SetRelativeLocation(FVector::ZeroVector);

	// ── 漏斗母材质 M_SandFunnelShell + T_FunnelShell 贴图；4 个 MID 的初始 BaseColor/Opacity/Gain 见下面各自注释（P28 后在 UpdateFunnelMesh 中按地面反照率动态重设 BaseColor）──
	if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandFunnelShell.M_SandFunnelShell")))
	{
		// Inner core: shadowed umber dust, dense and heavier in tone.
		FunnelCoreMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelCoreMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		// ── section 0 内核：深暗乌褐尘、不透明、Gain 2.75（密度最重）；P52-4：初始色同步压暗去白，运行 0.25s 后由 UpdateFunnelMesh 按地面色动态覆盖 ──
		FunnelCoreMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.24f, 0.145f, 0.07f, 1.f));
		FunnelCoreMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
		FunnelCoreMID->SetScalarParameterValue(TEXT("Gain"), 2.75f);
		FunnelCoreMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(0, FunnelCoreMID);
		// Outer sleeve: sun-bleached sand dust, pale and translucent.
		FunnelOuterMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelOuterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		// ── section 1 外袖：P52-4 压暗减透明（0.36,0.235,0.12，不透明 0.55、Gain 1.15），避免叠层泛白 ──
		FunnelOuterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.36f, 0.235f, 0.12f, 1.f));
		FunnelOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.55f);
		FunnelOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.15f);
		FunnelOuterMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(1, FunnelOuterMID);
		// Inner helical dust ropes: dark, dense umber strands.
		FunnelRopeInnerMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelRopeInnerMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelRopeInnerMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.25f, 0.155f, 0.075f, 1.f));
		FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Opacity"), 0.62f);
		FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Gain"), 2.40f);
		FunnelRopeInnerMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(2, FunnelRopeInnerMID);
		// Outer helical bands: pale sunlit sand ribbons.
		FunnelRopeOuterMID = UMaterialInstanceDynamic::Create(Master, this);
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_FunnelShell.T_FunnelShell"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			FunnelRopeOuterMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		FunnelRopeOuterMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.38f, 0.255f, 0.135f, 1.f));
		FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.44f);
		FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.15f);
		FunnelRopeOuterMID->SetVectorParameterValue(TEXT("UVTiling"), FLinearColor(1.f, 1.f, 0.f, 0.f));
		FunnelMesh->SetMaterial(3, FunnelRopeOuterMID);
	}
	// ── QA 命令行 -SbDebugTwister：4 个 section 全部改用引擎基础材质，方便单独定位漏斗几何 ──
	if (FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister")))
	{
		if (UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			for (int32 S = 0; S < 4; ++S) FunnelMesh->SetMaterial(S, Basic);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] funnel mesh rings=%d segs=%d verts/shell=%d core=%d outer=%d"),
		FunnelRings, FunnelSegs, VCount, FunnelCoreMID ? 1 : 0, FunnelOuterMID ? 1 : 0);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UpdateFunnelMesh
// 作用：每帧重算漏斗两壳网格（位置/法线/顶点色含光照与螺旋明暗臂）并上传，设置螺旋滚动；每 0.25s 按龙卷风脚下地面反照率
//   重设 4 个漏斗 MID 的 BaseColor（P28 修复“龙卷风贴图发白”）；最后调用 UpdateFunnelRopes 并设置尘绳贴图滚动（详见文件头）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UpdateFunnelMesh(float Dt)
{
	if (!FunnelMesh) return;
	// P28 ("龙卷风贴图是白色的"): M_SandFunnelShell is UNLIT — stacked shells at pale base colours tone-mapped to a
	// near-white column. Re-tint every shell with the ground albedo under the vortex so the funnel reads as sun-lit earth.
	// P52-4 ("龙卷风条带不应是白色，应按地面/周围环境动态改变"): average FIVE ground albedo samples (vortex centre + four
	// points 0.6×R0 around it — "surrounding environment"), keep the hue SATURATED (Desat 0.06..0.20 instead of 0.30..0.42)
	// and DARK (L 0.17..0.28, channel cap 0.42 instead of 0.62), and tint the two particle MIDs (Twister/Veil) too — the old
	// fixed pale (0.66,0.50,0.34)/(0.80,0.64,0.46) puffs were the white veil; ropes/sleeve were cream ribbons from the high L.
	{
		static float TintAccum = 0.f;
		TintAccum += Dt;
		// ── P52-4：每 0.25s 采样一次龙卷风脚下地面反照率（中心 + 四周 0.6×R0 共 5 点取均值）→ 亮度 Lum(≥0.08)→归一化色相 Hue，
		//    4 个壳 MID + 2 个粒子 MID 全部按 Hue 重设 BaseColor（低去饱和 0.05..0.15 保留土色、低亮度 0.15..0.26、单通道≤0.40，去白）──
		if (TintAccum >= 0.25f)
		{
			TintAccum = 0.f;
			const float RS = FMath::Max(TornadoR0Cm * 0.6f, 300.f);
			FLinearColor G = FFuelTerrain::ColorAt(TornadoXY.X, TornadoXY.Y);
			G += FFuelTerrain::ColorAt(TornadoXY.X + RS, TornadoXY.Y);
			G += FFuelTerrain::ColorAt(TornadoXY.X - RS, TornadoXY.Y);
			G += FFuelTerrain::ColorAt(TornadoXY.X, TornadoXY.Y + RS);
			G += FFuelTerrain::ColorAt(TornadoXY.X, TornadoXY.Y - RS);
			G *= 0.2f;
			const float Lum = FMath::Max(0.08f, 0.30f * G.R + 0.59f * G.G + 0.11f * G.B);
			FunnelTintG = FLinearColor(G.R, G.G, G.B, Lum);
			const FLinearColor Hue(G.R / Lum, G.G / Lum, G.B / Lum, 1.f);
			// ── Tint lambda：色相向白去饱和 Desat 后乘亮度 L，并夹每通道≤0.40（避免 Unlit 材质再被 tonemap 成白色带）──
			auto Tint = [&Hue](float L, float Desat) -> FLinearColor
			{
				const FLinearColor C = FMath::Lerp(Hue, FLinearColor(1.f, 1.f, 1.f, 1.f), Desat) * L;
				return FLinearColor(FMath::Min(C.R, 0.40f), FMath::Min(C.G, 0.40f), FMath::Min(C.B, 0.40f), 1.f);
			};
			if (FunnelCoreMID) FunnelCoreMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.150f, 0.05f));
			if (FunnelOuterMID) FunnelOuterMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.225f, 0.12f));
			if (FunnelRopeInnerMID) FunnelRopeInnerMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.165f, 0.06f));
			if (FunnelRopeOuterMID) FunnelRopeOuterMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.255f, 0.14f));
			if (TwisterMID) TwisterMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.340f, 0.12f));
			if (VeilMID) VeilMID->SetVectorParameterValue(TEXT("BaseColor"), Tint(0.440f, 0.20f));
		}
	}
	const float H = TornadoHeightCm;
	// ── P14：壳波纹与贴图滚动使用 SimTime×0.5（转速减半）──
	const float TS = SimTime * TornadoSpinScale; // P14: spin rate halved (shell ripple + scroll)
	const float K2PI = 2.f * PI;
	for (int32 Shell = 0; Shell < 2; ++Shell)
	{
		const bool bCore = Shell == 0;
		// ── 双壳半径缩放：内核 0.74×、外袖 1.06×；ZBase 内核 -40cm、外袖 -70cm 略埋入地面 ──
		const float RScale = bCore ? 0.74f : 1.06f;
		TArray<FVector>& V = bCore ? FunnelCoreV : FunnelOuterV;
		TArray<FVector>& N = bCore ? FunnelCoreN : FunnelOuterN;
		TArray<FLinearColor>& C = bCore ? FunnelCoreC : FunnelOuterC;
		const float TopT = 1.0f;
		const float ZBase = TornadoBaseZ + (bCore ? -40.f : -70.f);
		for (int32 R = 0; R < FunnelRings; ++R)
		{
			const float T = static_cast<float>(R) / (FunnelRings - 1);
			const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
			// Radial slope -> normal tilt (surface widening upward faces slightly downward).
			const float Tp = FMath::Min(1.f, T + 0.04f), Tm = FMath::Max(0.f, T - 0.04f);
			const float Rp = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tp, 0.58f) + 0.8f * FMath::Pow(Tp, 6.f));
			const float Rm = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tm, 0.58f) + 0.8f * FMath::Pow(Tm, 6.f));
			// ── 由上下邻环半径差估算径向斜率→法线 Z 分量 Nz（向上张开的表面法线略朝下），夹 -0.55..0.25 ──
			const float Nz = FMath::Clamp(-(Rp - Rm) * RScale / (H * 0.08f) * 0.85f, -0.55f, 0.25f);
			float Ax, Ay; TornadoAxisAt(T, Ax, Ay);
			const float Z = ZBase + T * H * TopT;
			for (int32 J = 0; J <= FunnelSegs; ++J)
			{
				const int32 Idx = R * (FunnelSegs + 1) + J;
				const float A = (static_cast<float>(J) / FunnelSegs) * K2PI;
				float Ripple;
				// Rotation speed: arms sweep the wall at ~1.2-1.6 rev/s so rotation is unmistakable even in a still frame.
				// Height-coupled phase terms (T*N) turn the flutes into helical ribs that screw UP the flank.
				if (bCore)
					// ── 半径波纹：3/5/7 次谐波（外袖 2/4/7 次）叠加，相位含 TS 与高度耦合项 T×N，使竖槽变成沿侧壁螺旋上升的肋条；半径最小 20cm ──
					Ripple = 0.110f * FMath::Sin(3.f * A - 6.4f * TS + T * 18.f) + 0.055f * FMath::Sin(5.f * A + 8.2f * TS - T * 27.f) + 0.032f * FMath::Sin(7.f * A + 3.4f * TS + T * 11.f);
				else
					Ripple = 0.140f * FMath::Sin(2.f * A - 4.2f * TS + T * 14.f) + 0.070f * FMath::Sin(4.f * A + 6.2f * TS - T * 21.f) + 0.038f * FMath::Sin(7.f * A - 9.0f * TS + T * 9.f);
				const float Rad = FMath::Max(20.f, Rw * RScale * (1.f + Ripple));
				const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
				const FVector P(TornadoXY.X + Ax + Ca * Rad, TornadoXY.Y + Ay + Sa * Rad, Z);
				const FVector Nrm = FVector(Ca, Sa, Nz).GetSafeNormal();
				const FVector ToCam = (LastCamLoc - P).GetSafeNormal();
				const float DNL = FVector::DotProduct(Nrm, SunDir);
				const float Wrap = FMath::Clamp(DNL * 0.5f + 0.5f, 0.f, 1.f);
				const float WrapS = Wrap * Wrap * (3.f - 2.f * Wrap);
				float Shade = FMath::Lerp(0.36f, 1.06f, WrapS);
				// ── 着色：半兰伯特包裹光照 WrapS 平滑后 Shade=Lerp(0.36,1.06)（避免暗面死黑）；朝向相机的边缘光 Rim=(1-N·V)^2.2 ×（核心 0.05/外袖 0.16）×Wrap ──
				const float Rim = FMath::Pow(1.f - FMath::Clamp(FVector::DotProduct(Nrm, ToCam), 0.f, 1.f), 2.2f);
				Shade += Rim * (bCore ? 0.05f : 0.16f) * (0.45f + 0.55f * Wrap);
				// ── 内核整体压暗 ×0.62（处于自身阴影中），亮部上限 0.98（核心）/0.90（外袖）──
				if (bCore) Shade *= 0.62f; // inner core sits in its own shadow
				Shade = FMath::Min(Shade, bCore ? 0.98f : 0.90f);
				// ── 透明渐隐：底部 3.5% 淡入、顶部（核心 16%/外袖 22%）淡出；随高度 1→0.72；再叠加 3 次谐波 0.92±0.08 的轻微脉动 ──
				float Alpha = Smooth01(T / 0.035f) * Smooth01((1.f - T) / (bCore ? 0.16f : 0.22f));
				Alpha *= FMath::Lerp(1.0f, 0.72f, T);
				Alpha *= 0.92f + 0.08f * FMath::Sin(3.f * A - TS * 2.6f + T * 7.f);
				V[Idx] = P;
				N[Idx] = Nrm;
				// Rotating spiral density/shading arms (2 heavy arms on the core, 3 wider on the sleeve) locked to the
				// ripple phase above: bright sunlit ridges and dark troughs sweep around and UP the funnel as helices.
				// ── 旋转螺旋明暗臂：核心 2 条、外袖 3 条（Arm 主相位 + Arm2 1.6 倍频副臂，均含 -TS×2.3 旋转与 T 项上卷）；核心：Alpha×(0.86+0.16Arm) 保持轮廓实心、Shade×(0.64+0.48Arm+0.12Arm2)；外袖：Alpha×(0.58+0.28Arm)、Shade×(0.68+0.42Arm+0.10Arm2) ──
				const float ArmPh = bCore ? (2.f * A - 6.2f * TS + T * 14.f) : (3.f * A - 4.2f * TS + T * 10.5f);
				const float Arm = 0.5f + 0.5f * FMath::Sin(ArmPh);
				const float Arm2 = 0.5f + 0.5f * FMath::Sin(ArmPh * 1.6f + 1.1f - TS * 2.3f);
				if (bCore)
				{
					// Keep the silhouette solid; rotation reads through sweeping light/dark spiral bands.
					Alpha *= 0.86f + 0.16f * Arm;
					Shade *= 0.64f + 0.48f * Arm + 0.12f * Arm2;
				}
				else
				{
					Alpha *= 0.58f + 0.28f * Arm;
					Shade *= 0.68f + 0.42f * Arm + 0.10f * Arm2;
				}
				// ── P52-4：顶点色改为近中性的带暖明暗（R 0.95..1.0 / G 0.90..0.96 / B 0.82..0.90 ×Shade），不额外往蓝白偏，色相交给 BaseColor ──
				C[Idx] = FLinearColor(Shade * (0.95f + 0.05f * Wrap), Shade * (0.90f + 0.06f * Wrap), Shade * (0.82f + 0.08f * Wrap), FMath::Clamp(Alpha, 0.f, 1.f));
			}
		}
	}
	// ── 上传内核与外袖两壳的顶点/法线/UV/顶点色/切线 ──
	FunnelMesh->UpdateMeshSection_LinearColor(0, FunnelCoreV, FunnelCoreN, FunnelCoreUV, FunnelCoreC, FunnelCoreT);
	FunnelMesh->UpdateMeshSection_LinearColor(1, FunnelOuterV, FunnelOuterN, FunnelOuterUV, FunnelOuterC, FunnelOuterT);
	// Fast helical scroll: the core pattern sweeps ~2.6 tiles/s sideways (du/dt > 0 means left-to-right on the wall)
	// while V pulls the fibre mask upward (-V) so the surface streams up the funnel like a twisted rope.
	// ── 贴图螺旋滚动（已随 TS 半速）：核心 ScrollU=-2.6×TS、ScrollV=-2.15×TS（v 向上拉 = 沿漏斗上升）；外袖 -1.45×TS / -1.55×TS；随后调用 UpdateFunnelRopes 并设尘绳 V 滚动：内 -3.2×TS、外 -2.4×TS（U 不滚）──
	if (FunnelCoreMID) { FunnelCoreMID->SetScalarParameterValue(TEXT("ScrollU"), -TS * 2.6f); FunnelCoreMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 2.15f); }
	if (FunnelOuterMID) { FunnelOuterMID->SetScalarParameterValue(TEXT("ScrollU"), -TS * 1.45f); FunnelOuterMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 1.55f); }
	UpdateFunnelRopes(Dt);
	if (FunnelRopeInnerMID) { FunnelRopeInnerMID->SetScalarParameterValue(TEXT("ScrollU"), 0.f); FunnelRopeInnerMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 3.2f); }
	if (FunnelRopeOuterMID) { FunnelRopeOuterMID->SetScalarParameterValue(TEXT("ScrollU"), 0.f); FunnelRopeOuterMID->SetScalarParameterValue(TEXT("ScrollV"), -TS * 2.4f); }
}


// Helical dust ropes: tubes rolled around the funnel flank. Angle = base + twist*T + spin*t, so each rope visibly
// corkscrews UP the funnel while the whole pattern turns (inner faster than outer, same rotation sense as the shell).
// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UpdateFunnelRopes
// 作用：重算两组×3 条绕漏斗侧壁螺旋上升的尘绳管状网格并上传 section 2/3（详见文件头）：角度 = 基角 + T×2π×圈数 + KS×自转，
//   两端收尖、中心线呼吸摆动、包裹光照、上冲脉冲 alpha。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UpdateFunnelRopes(float Dt)
{
	if (!FunnelMesh || RopeInV.Num() != RopeVerts) return;
	const float H = TornadoHeightCm;
	// ── P14：尘绳自转使用 SimTime×0.5（半速）──
	const float KS = SimTime * TornadoSpinScale; // P14: rope spin rate halved
	const float K2PI = 2.f * PI;
	for (int32 SetIdx = 0; SetIdx < 2; ++SetIdx)
	{
		const bool bInner = SetIdx == 0;
		TArray<FVector>& V = bInner ? RopeInV : RopeOutV;
		TArray<FVector>& N = bInner ? RopeInN : RopeOutN;
		TArray<FLinearColor>& C = bInner ? RopeInC : RopeOutC;
		const float RadFactor = bInner ? 0.86f : 1.10f;
		const float TubeFactor = bInner ? 0.060f : 0.042f;
		// ── P52-4：尘绳改为细软尘缕（原 0.145/0.105 在 R0×1.6 后粗成 13~23m 的"藤编带"抢戏且发白）：内组 RadFactor 0.86/Tube 0.060/1.85 圈/自转 6.6rad/s，
		//    外组 1.10/0.042/1.20 圈/4.2rad/s；内组收进内核壳（0.74）与外袖（1.06）之间半遮挡，外组贴外袖外侧；管径减至约 1/2.4，端部更早收尖溶入尘体 ──
		const float TwistTurns = bInner ? 1.85f : 1.20f;   // full turns each rope wraps from base to top
		const float SpinRate = bInner ? 6.6f : 4.2f;       // rad/s around the axis
		const float ZBase = TornadoBaseZ + (bInner ? 60.f : -20.f);
		for (int32 HIdx = 0; HIdx < RopeHelices; ++HIdx)
		{
			const int32 Base = HIdx * RopeVertsPerHelix;
			const float A0 = HIdx * (K2PI / RopeHelices);
			for (int32 R = 0; R < RopeRings; ++R)
			{
				const float T = static_cast<float>(R) / (RopeRings - 1);
				// Taper to points at both ends so ropes merge into the funnel instead of ending as cut pipes.
				// ── 沿高度 T 取 sin 收尖：两端为尖点并入漏斗，而不是截断的管子；半径剖面 Rshape 同漏斗壳并乘 RadFactor，管半径 ×Taper^0.55（最小 14cm）──
				const float Taper = FMath::Sin(FMath::Clamp(T, 0.f, 1.f) * PI);
				const float Rshape = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
				const float Rc = FMath::Max(30.f, Rshape * RadFactor);
				const float TubeR = FMath::Max(10.f, Rshape * TubeFactor) * FMath::Pow(FMath::Max(Taper, 0.02f), 0.72f);
				// ── 螺旋角 A：起始角 A0（3 条均分 2π）+ 随高度扭 TwistTurns 整圈 + 整体自转 KS×SpinRate；中心线叠加 6% 呼吸摆动（湍流感）──
				const float A = A0 + T * K2PI * TwistTurns + KS * SpinRate;
				// Slight breathing wobble of the rope centreline so it reads as turbulent dust, not a metal spring.
				const float RWob = 1.f + 0.06f * FMath::Sin(T * 15.f - KS * 5.2f + HIdx * 2.1f);
				float Ax, Ay; TornadoAxisAt(T, Ax, Ay);
				const FVector Center(TornadoXY.X + Ax + FMath::Cos(A) * Rc * RWob, TornadoXY.Y + Ay + FMath::Sin(A) * Rc * RWob, ZBase + T * H);
				const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
				const FVector Radial(Ca, Sa, 0.f);
				const FVector Up(0.f, 0.f, 1.f);
				const float Fade = Smooth01(T / 0.05f) * Smooth01((1.f - T) / 0.22f);
				// Pulses travel up each rope (~2.2 tiles/s in T) so the updraft reads even in motion.
				// ── 上冲脉冲：T×22 相位沿绳向上传播（约 2.2 段/秒），即使静止画面也能读出上升气流；alpha = 底/顶渐隐 × Pulse ×（P52-4 内 0.88/外 0.76，压淡尘缕不抢壳体）──
				const float Pulse = 0.74f + 0.26f * FMath::Sin(T * 22.f - KS * 8.0f + HIdx * 2.3f);
				for (int32 J = 0; J <= RopeSides; ++J)
				{
					const int32 Idx = Base + R * (RopeSides + 1) + J;
					const float Phi = (static_cast<float>(J) / RopeSides) * K2PI;
					const float Cp = FMath::Cos(Phi), Sp = FMath::Sin(Phi);
					const FVector Nrm = (Radial * Cp + Up * Sp).GetSafeNormal();
					V[Idx] = Center + Nrm * TubeR;
					N[Idx] = Nrm;
					const float DNL = FVector::DotProduct(Nrm, SunDir);
					const float Wrap = FMath::Clamp(DNL * 0.5f + 0.5f, 0.f, 1.f);
					const float WrapS = Wrap * Wrap * (3.f - 2.f * Wrap);
					// ── P52-4：尘缕半兰伯特 Shade 区间压到 0.44..0.94（内组再 ×0.82、上限 0.90），避免叠加后过亮显白 ──
					float Shade = FMath::Lerp(0.44f, 0.94f, WrapS);
					if (bInner) Shade *= 0.82f;
					Shade = FMath::Min(Shade, 0.90f);
					const float Alpha = FMath::Clamp(Fade * Pulse * (bInner ? 0.88f : 0.76f), 0.f, 1.f);
					C[Idx] = FLinearColor(Shade, Shade * 0.97f, Shade * 0.93f, Alpha);
				}
			}
		}
		if (bInner) FunnelMesh->UpdateMeshSection_LinearColor(2, RopeInV, RopeInN, RopeInUV, RopeInC, RopeInT);
		else FunnelMesh->UpdateMeshSection_LinearColor(3, RopeOutV, RopeOutN, RopeOutUV, RopeOutC, RopeOutT);
	}
}
