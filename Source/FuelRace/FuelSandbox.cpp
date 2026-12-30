// ============================================================================
// 文件：FuelSandbox.cpp
// 所属模块：沙盒/沙暴引擎（AFuelSandboxActor 构造、初始化、每帧 Tick 调度、诊断输出）
// 文件职责：
//   - AFuelSandboxActor()：PostPhysics Tick；根组件；创建沙床 ProceduralMesh（不异步烘焙、无碰撞、投影、Movable）与体积盒
//     StaticMesh（无碰撞、不投影、不接收贴花）；把龙卷风基线参数（环量 2.6e8 / 涡核 1100cm / 特征半径 3400cm / 高度
//     30000cm）赋给当前值。
//   - SurfaceBaseZ(WX,WY,OutRoad)：沙床显示用的地表基高 = 西奈地形网格高度；在赛道走廊内（路半宽+25cm 到 +7400cm）把沙面
//     抬高 6→2.5cm（紧邻路面防止沙埋赛道），走廊外偏移逐渐降到 -55cm 再夹到 ≥0（外圈不抬升）；可选输出赛道遮罩。
//   - SampleSandH / SampleSandRoad：在世界坐标（cm）对 256×256 沙厚/道路遮罩做双线性采样（越界夹到网格边缘）。
//   - InitSandbox(CamLoc, CamFwd)：沙盒/场景展示初始化：记相机与右向 → 排龙卷风调度（P3 单次生命周期，远处生成不由车旁突现）
//     → QA 命令行 `-SbTwisterNear=<米>`（60..900m）可把龙卷风拉到相机前方检查半速漏斗 → 沙床以龙卷风为中心 → 由视角推断
//     模拟太阳光方向 → InitSand/InitTwisterParticles/InitFunnelMesh/InitFluid/InitWindField/InitAmbientStorm → 预热 40 步
//     （2 秒）让沙面纹理可读 → 上传沙床网格 → 标记完成并应用风暴淡入与日志。
//   - InitProduction(CamLoc, CamFwd, WindCmS)：正式沙暴入口：bProduction=true，全局风至少 500cm/s 正向；排单次龙卷风调度
//     （在相机空间：320-360m 外生成 → 靠近并长大到约 115m → 在赛道旁维持满尺寸 → 飘远消散且不再重生）；太阳方向；沙床补丁中心
//     在相机前方 46m；初始化全部子系统（不初始化阵风场）；预热 8 步；上传沙床；初始化流体盒并跟随；日志 prod_init。
//   - UpdateProduction(...)：由 UFuelSandstormComponent 每帧写入最新相机位置/前向（水平归一化）/右向、全局风（>1 时更新，
//     X 至少 500）与全局淡入 Fade（0..1）。
//   - Tick(Dt)：dt 夹 0..0.1s；相机来源（生产模式用外部写入的相机并 UpdateProdFollow/UpdateProdFluidBox→统计 TwisterLastMs，
//     沙盒模式从 PlayerCameraManager 取相机并同样跑单次龙卷风跟随）；UpdateTwisterAxis；沙床约 5Hz（累加≥0.24s，StepWindAndFlux
//     + StepSand，记录 Wind/Sand 耗时 EMA）；局部 3D 流体约 10Hz（≥0.15s，StepFluid）；ApplyStormFade；龙卷风与环境风暴：
//     当龙卷风未结束且距相机 <2.6km 时每帧推进（StepTwister + UpdateFunnelMesh + 上传细丝/薄纱 ISM），否则按 0.08s 节流
//     ~12Hz 推进且不重传实例（P14 远距性能 LOD）；吹沙条带/飞石 ISM 每帧上传；阵风稳定流体场 10Hz；StepAmbientStorm；
//     记录 Twister 耗时 EMA；网格与体积图集约 8Hz（≥0.125s，UploadSandMesh + UploadVolumeAtlas）；每 1.5s 输出一次诊断日志。
//   - GetMetricsLine / GetDiag / LogDiag：单行指标 / 详细诊断串（各阶段 EMA 毫秒、总耗时、沙床沉积均值/最大/冲刷、尘密度、
//     龙卷风粒子高度范围与平均尺寸）/ 带标签输出 [FR-SANDBOX] 日志。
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
#include "HAL/PlatformMisc.h"
#include "FuelSandboxInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::AFuelSandboxActor
// 作用：创建沙暴引擎 Actor 的默认组件与参数（详见文件头）：PostPhysics Tick、根 Scene、沙床 ProceduralMesh、体积盒
//   StaticMesh，并把龙卷风基线参数赋值给运行时当前值。
// ----------------------------------------------------------------------------
AFuelSandboxActor::AFuelSandboxActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	// ── 沙床显示网格：ProceduralMesh，同步烘焙（bUseAsyncCooking=false）、无碰撞、投阴影、Movable ──
	SandMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SandMesh"));
	SandMesh->SetupAttachment(Root);
	SandMesh->bUseAsyncCooking = false;
	SandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SandMesh->SetCastShadow(true);
	SandMesh->SetMobility(EComponentMobility::Movable);

	// ── 体积尘采样盒：无碰撞、不投影、不接收贴花（材质 M_SandVolume 在盒内做光线步进采样 3D 图集）──
	VolumeBox = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VolumeBox"));
	VolumeBox->SetupAttachment(Root);
	VolumeBox->SetMobility(EComponentMobility::Movable);
	VolumeBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VolumeBox->SetCastShadow(false);
	VolumeBox->bReceivesDecals = false;

	// ── 龙卷风基线（满尺寸）参数：P52 放大 1.6 倍 → 环量 Γ=6.656e8 cm²/s、涡核半径 17.5m、特征半径 55m、高度 480m；SetTornadoSize 按生长系数从基线重算 ──
	TornadoGammaBase = 6.656e8f; TornadoCoreBase = 1750.f; TornadoR0Base = 5500.f; TornadoHeightBase = 48000.f;
	TornadoGamma = TornadoGammaBase; TornadoCoreCm = TornadoCoreBase; TornadoR0Cm = TornadoR0Base; TornadoHeightCm = TornadoHeightBase;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::EndPlay（P66-8 及时销毁）
// 作用：沙暴结束时（UFuelSandstormComponent 在 StormAlpha<=0.01 时 EngineActor->Destroy()）不等 GC 自动扫尾，立刻：
//   1) 把运行时 NewObject 出来的组件（漏斗壳 FunnelMesh、6 组卷起物 TwDebrisISM）与 4 个 ISM（细丝/薄纱/条带/飞石）
//      从 InstanceComponents 摘除 → Unregister → DestroyComponent，立刻归还渲染资源；
//   2) 释放全部 MID（材质实例）与 CreateTransient 的 VolAtlasTex（下次重建才再分配）；
//   3) 清空 256×256 沙床场、32×32×16 流体场、图集像素、粒子/变换缓存、显示网格缓冲等大数组（Empty 归还堆内存）；
//   4) 复位切片作业状态为 Idle，防止 Actor 复用（同一帧内重初始化）时串状态。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	auto KillComp = [this](auto& C)
	{
		if (!C) return;
		RemoveInstanceComponent(C);
		C->UnregisterComponent();
		C->DestroyComponent();
		C = nullptr;
	};
	// 1) 运行时子组件：漏斗双壳网格 + 卷起物 6 组 ISM + 粒子/环境 4 个 ISM（StreakISM/StoneISM 等由 InitAmbientStorm/InitTwisterParticles 用 NewObject 建）
	KillComp(FunnelMesh);
	KillComp(TwisterISM);
	KillComp(VeilISM);
	KillComp(StreakISM);
	KillComp(StoneISM);
	for (int32 M = 0; M < TwDebrisISM.Num(); ++M)
	{
		UInstancedStaticMeshComponent* C = TwDebrisISM[M];
		KillComp(C);
	}
	TwDebrisISM.Empty();

	// 2) MID / 临时贴图引用释放（置空后由引擎按引用回收；VolAtlasTex 是 CreateTransient 贴图，无其他引用即释放 GPU 资源）
	SandMID = nullptr; TwisterMID = nullptr; VeilMID = nullptr; StreakMID = nullptr; StoneMID = nullptr;
	FunnelCoreMID = nullptr; FunnelOuterMID = nullptr; FunnelRopeInnerMID = nullptr; FunnelRopeOuterMID = nullptr; VolumeMID = nullptr;
	VolAtlasTex = nullptr;
	if (VolumeBox) { VolumeBox->SetMaterial(0, nullptr); VolumeBox->SetStaticMesh(nullptr); }

	// 3) 模拟/显示缓冲释放
	SandH.Empty(); SandTmp.Empty(); SandQx.Empty(); SandQy.Empty(); SandShadow.Empty(); SandRoad.Empty(); SandLee.Empty(); SandDirX.Empty(); SandDirY.Empty();
	DispVerts.Empty(); DispNormals.Empty(); DispUVs.Empty(); DispColors.Empty(); DispTangents.Empty(); DispBaseZ.Empty(); DispRoad.Empty();
	FilamentNodes.Empty(); FilamentRZ.Empty();
	TwisterParticles.Empty(); TwisterXf.Empty(); VeilXf.Empty();
	TwDebris.Empty(); TwDebrisXf.Empty(); TwDebrisInit.Empty();
	Streaks.Empty(); Stones.Empty(); StreakXfs.Empty(); StoneXfs.Empty();
	Fu.Empty(); Fv.Empty(); Fw.Empty(); Fd.Empty(); FuT.Empty(); FvT.Empty(); FwT.Empty(); FdT.Empty(); Fp.Empty(); FpT.Empty(); Fdiv.Empty();
	AtlasPixels.Empty();
	FunnelCoreV.Empty(); FunnelOuterV.Empty(); FunnelCoreN.Empty(); FunnelOuterN.Empty(); FunnelCoreUV.Empty(); FunnelOuterUV.Empty();
	FunnelCoreC.Empty(); FunnelOuterC.Empty(); FunnelCoreT.Empty(); FunnelOuterT.Empty();
	RopeInV.Empty(); RopeOutV.Empty(); RopeInN.Empty(); RopeOutN.Empty(); RopeInUV.Empty(); RopeOutUV.Empty();
	RopeInC.Empty(); RopeOutC.Empty(); RopeInT.Empty(); RopeOutT.Empty();

	// 4) 复位作业与初始化状态
	SandJob = ESandJob::Idle; SandJobPhase = 0; SandJobRow = 0; bSandJobChain = false;
	FluidJob = EFluidJob::Idle; FluidPhase = 0; FluidIter = 0; FluidRowIdx = 0;
	bInited = false;
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] endplay: released runtime components + buffers"));
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::SurfaceBaseZ
// 作用：求沙床显示顶点使用的地表基高（cm）：基础为西奈地形网格高度 SinaiMeshHeightCm；找出最近赛道段（SinaiNearest）与
//   该段路半宽 RoadHalf，在 [Inner=路半宽+25cm, Inner+7400cm] 走廊内把沙面抬高：内半段（45%）6→2.5cm 线性过渡，外半段
//   2.5→-55cm 衰减（走廊外不抬升），最终偏移只取正值叠加，即紧贴路面处略抬高、远处回到纯地形；OutRoad 可带回赛道遮罩。
// ----------------------------------------------------------------------------
float AFuelSandboxActor::SurfaceBaseZ(float WX, float WY, float* OutRoad) const
{
	// ── 基础地表高度取西奈近景细网格高度（P79：沙床在沙暴启动时初始化，可能早于 P71 patch 激活，必须直接用细网格
	//    高度，避免缓存的粗网格基高在 patch 激活后被细面切成大面积沙床/贴图碎块）；查最近赛道段与路半宽（P66-4：一次 AABB 剪枝遍历同时给出最近赛段/距离与路面遮罩，替代原两次全量遍历）──
	const float Ground = FFuelTerrain::SinaiFineHeightCm(WX, WY);
	int32 Stage = 1;
	float Dist = 1e9f;
	float Mask = 0.f;
	FFuelTerrain::SinaiNearestAndMask(WX, WY, Stage, Dist, Mask);
	const float RoadHalf = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1));
	const float Inner = RoadHalf + 25.f;
	// ── 赛道走廊保护跨度 74m：近路段抬高 6→2.5cm（防沙埋路），外段偏移衰减到 -55cm；负偏移最后被夹掉（仅保留正向抬升）──
	const float Span = 7400.f;
	float ZOff = -999.f;
	if (Dist < Inner + Span)
	{
		const float MidDist = FMath::Lerp(Inner, Inner + Span, 0.45f);
		if (Dist < MidDist) ZOff = FMath::Lerp(6.f, 2.5f, FMath::Clamp((Dist - Inner) / FMath::Max(1.f, MidDist - Inner), 0.f, 1.f));
		else ZOff = FMath::Lerp(2.5f, -55.f, FMath::Clamp((Dist - MidDist) / FMath::Max(1.f, Inner + Span - MidDist), 0.f, 1.f));
	}
	if (OutRoad) *OutRoad = Mask;
	return Ground + (ZOff > 0.f ? ZOff : 0.f);
}

// 函数：AFuelSandboxActor::SampleSandH —— 世界坐标(cm) → 沙床网格浮点下标（夹 0..SandN-1.001），对 4 个角点沙厚做双线性插值 ──
float AFuelSandboxActor::SampleSandH(float WX, float WY) const
{
	const float FX = FMath::Clamp((WX - SandOrigin.X) / SandCellCm, 0.f, SandN - 1.001f);
	const float FY = FMath::Clamp((WY - SandOrigin.Y) / SandCellCm, 0.f, SandN - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY);
	const float TX = FX - I, TY = FY - J;
	const int32 I1 = FMath::Min(I + 1, SandN - 1), J1 = FMath::Min(J + 1, SandN - 1);
	// ── 双线性插值：先 X 向 A-B、C-D 插值，再 Y 向合并 ──
	const float A = SandH[J * SandN + I], B = SandH[J * SandN + I1];
	const float C = SandH[J1 * SandN + I], D = SandH[J1 * SandN + I1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

// 函数：AFuelSandboxActor::SampleSandRoad —— 同 SampleSandH 的双线性方式采样每格道路走廊保护遮罩（0..1）──
float AFuelSandboxActor::SampleSandRoad(float WX, float WY) const
{
	const float FX = FMath::Clamp((WX - SandOrigin.X) / SandCellCm, 0.f, SandN - 1.001f);
	const float FY = FMath::Clamp((WY - SandOrigin.Y) / SandCellCm, 0.f, SandN - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY);
	const float TX = FX - I, TY = FY - J;
	const int32 I1 = FMath::Min(I + 1, SandN - 1), J1 = FMath::Min(J + 1, SandN - 1);
	// ── 道路遮罩四角双线性插值 ──
	const float A = SandRoad[J * SandN + I], B = SandRoad[J * SandN + I1];
	const float C = SandRoad[J1 * SandN + I], D = SandRoad[J1 * SandN + I1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitSandbox（沙盒/展示伪景初始化，bProduction=false）
// 作用：保存相机位置/右向 → InitTornadoSchedule 排单次龙卷风生命周期（远处生成，不在车旁突现）→ 支持 QA 命令行
//   -SbTwisterNear=<米> 把龙卷风拉到相机前方 60..900m（仅检查用，正式模式永远≥1km 成形）→ 沙床以龙卷风为中心铺开 →
//   由视角推断太阳方向 → 初始化沙床/细丝/漏斗/流体/阵风/环境风暴 → 预热 2 秒（40×0.05s 风通量+沙床）→ 上传沙床网格 →
//   bInited=true、应用淡入、输出诊断日志。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitSandbox(const FVector& CamLoc, const FVector& CamFwd)
{
	LastCamLoc = CamLoc;
	FVector FwdFlat(CamFwd.X, CamFwd.Y, 0.f);
	if (!FwdFlat.Normalize()) FwdFlat = FVector::ForwardVector;
	LastCamRight = FVector::CrossProduct(FVector::UpVector, FwdFlat).GetSafeNormal();

	// P52 QA (AutoMode 30 tornado): environment overrides for close-up inspection of the sandbox funnel — production never reads these
	// and always keeps the >= 1 km formation floor.
	//   FR_QA_TW_DIST=<m>  place the funnel at a fixed distance straight ahead of the parked camera (40..2500 m)
	//   FR_QA_TW_AZ=<deg>  ... rotated to the right of that axis (default 0)
	//   FR_QA_TW_BIRTH=<s> override the grow-in duration TornadoBirthDur (2..120 s)
	// ── P52 QA 环境变量（仅沙盒/QA 生效，正式模式不读取、仍保持 ≥1km 成形）：固定距离/偏角/成形时长 ──
	float QaTwDist = 0.f, QaTwAz = 0.f, QaTwBirth = 0.f;
	{
		const FString DistS = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_TW_DIST"));
		if (!DistS.IsEmpty()) QaTwDist = FCString::Atof(*DistS);
		const FString AzS = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_TW_AZ"));
		if (!AzS.IsEmpty()) QaTwAz = FCString::Atof(*AzS);
		const FString BirthS = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_TW_BIRTH"));
		if (!BirthS.IsEmpty()) QaTwBirth = FCString::Atof(*BirthS);
		if (QaTwBirth > 0.f) TornadoBirthDur = FMath::Clamp(QaTwBirth, 2.f, 120.f);
	}

	// P3: single-shot storm cell — born far out on the horizon and driven in by the scheduled approach (InitTornadoSchedule),
	// never popping into existence right next to the vehicle.
	InitTornadoSchedule(CamLoc, FwdFlat);
	// QA only: `-SbTwisterNear=<metres>` pulls the sandbox diorama's funnel onto the camera axis so the (spin x0.5)
	// funnel mesh can be inspected; production storms always keep the >= 1 km formation floor.
	{
		float NearM = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("SbTwisterNear="), NearM) && NearM > 60.f && NearM < 900.f)
		{
			TornadoXY = FVector2D(CamLoc.X + FwdFlat.X * NearM * 100.f, CamLoc.Y + FwdFlat.Y * NearM * 100.f);
			TornadoSpawnDist = NearM * 100.f;
			// ── QA 近距开关生效：把龙卷风放到相机正前方 NearM 米（取消角度偏移/保持距离），基高 = 该处地形高度至少 60cm ──
			TornadoAngStart = 0.f; TornadoAngHold = 0.f; TornadoHoldDist = TornadoSpawnDist;
			TornadoBaseZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
		}
	}
	// ── P52 QA 环境变量生效：把漏斗放到相机前方 QaTwDist 米、右偏 QaTwAz 度处（仅沙盒）──
	if (QaTwDist > 40.f && QaTwDist < 2500.f)
	{
		const float Az = FMath::DegreesToRadians(QaTwAz);
		const float C = FMath::Cos(Az), S = FMath::Sin(Az);
		const FVector2D Dir(FwdFlat.X * C - FwdFlat.Y * S, FwdFlat.X * S + FwdFlat.Y * C);
		TornadoXY = FVector2D(CamLoc.X + Dir.X * QaTwDist * 100.f, CamLoc.Y + Dir.Y * QaTwDist * 100.f);
		TornadoSpawnDist = QaTwDist * 100.f;
		TornadoAngStart = 0.f; TornadoAngHold = 0.f; TornadoHoldDist = TornadoSpawnDist;
		TornadoBaseZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
	}
	SandOrigin = TornadoXY - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);

	// Sun azimuth inferred from the parked view: key light comes from screen-right, slightly behind camera, high in the sky.
	// ── 太阳方向（沙盒模式由停放视角推断：画面右侧略偏后、较高）──
	SunDir = (LastCamRight * 0.78f - FwdFlat * 0.35f + FVector::UpVector * 0.55f).GetSafeNormal();

	InitSand();
	InitTwisterParticles();
	InitFunnelMesh();
	// P52：建 6 组卷起物（草/灌木/枯枝/石子）ISM
	InitTwisterDebris();
	InitFluid();
	InitWindField();
	InitAmbientStorm();
	bProduction = false;
	// Let the sand bed settle a couple of seconds before the first frame is shown so patterns are already readable.
	// ── 预热 40 步（2 秒）让沙床风蚀/堆积图案在首帧之前就稳定可读，然后上传网格 ──
	for (int32 I = 0; I < 40; ++I) { StepWindAndFlux(0.05f); StepSand(0.05f); }
	UploadSandMesh();
	bInited = true;
	ApplyStormFade();
	LogDiag(TEXT("init"));
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitProduction（正式沙暴引擎初始化，bProduction=true）
// 作用：重置生产跟随状态（相机未就绪、流体盒未初始化、ProdFade=0）；全局风取天气风 X 至少 500cm/s；太阳方向；InitTornadoSchedule
//   排单次生命周期（相机空间：320-360m 外生成，靠近到约 115m 并长大，在赛车线旁满尺寸停留，然后飘远消散永不重生）；沙床
//   补丁中心设在相机前方 46m（路边沙丘可见且漏斗在补丁内）；初始化沙床/细丝/漏斗/流体/环境风暴（不初始化阵风场）；预热 8 步；
//   上传沙床；标记 bInited 与 bFluidBoxInit，前帧相机 = 当前相机并 UpdateProdFluidBox；ApplyStormFade；输出 prod_init 日志。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS)
{
	bProduction = true;
	// ── 重置相机就绪/流体盒/淡入状态；全局风取天气风（X 至少 500cm/s，去掉垂直分量）──
	bProdHasCam = false;
	bFluidBoxInit = false;
	ProdFade = 0.f;
	ProdWindCm = FVector(FMath::Max(WindCmS.X, 500.f), WindCmS.Y, 0.f);
	FVector FwdFlat(CamFwd.X, CamFwd.Y, 0.f);
	if (!FwdFlat.Normalize()) FwdFlat = FVector::ForwardVector;
	LastCamLoc = CamLoc;
	LastCamRight = FVector::CrossProduct(FVector::UpVector, FwdFlat).GetSafeNormal();

	// P3 storm cell: single-shot lifecycle scheduled in camera space — spawns 320-360 m out, closes in to ~115 m while growing,
	// holds at full size beside the racing line, then recedes and dissolves for good.
	InitTornadoSchedule(CamLoc, FwdFlat);
	SunDir = (LastCamRight * 0.70f - FwdFlat * 0.30f + FVector::UpVector * 0.65f).GetSafeNormal();
	// Sand bed centred ~46 m ahead of the camera: roadside drifts stay visible while the funnel stands inside the patch.
	// ── 沙床补丁中心放在相机前方 46m，使路边沙丘可见且龙卷风位于补丁内；SandOrigin 为补丁最小角 ──
	ProdPatchCenter = FVector2D(CamLoc.X + FwdFlat.X * 4600.f, CamLoc.Y + FwdFlat.Y * 4600.f);
	SandOrigin = ProdPatchCenter - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);

	InitSand();
	InitTwisterParticles();
	InitFunnelMesh();
	// P52：建 6 组卷起物（草/灌木/枯枝/石子）ISM
	InitTwisterDebris();
	InitFluid();
	InitAmbientStorm();
	const double TP0 = FPlatformTime::Seconds();
	// ── 预热 8 步（0.4 秒）让新补丁有初始沙纹；上传沙床；流体盒初始化并立即对齐相机；应用淡入并输出日志 ──
	// P66-4：预热/上传单列计时（preheatMs/uploadMs），便于定位沙暴启动瞬间的剩余卡顿
	for (int32 I = 0; I < 8; ++I) { StepWindAndFlux(0.05f); StepSand(0.05f); }
	const double TP1 = FPlatformTime::Seconds();
	UploadSandMesh();
	const double TP2 = FPlatformTime::Seconds();
	bInited = true;
	bFluidBoxInit = true;
	ProdCamPrev = CamLoc;
	UpdateProdFluidBox();
	ApplyStormFade();
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] prod_init anchor=(%.0f,%.0f) side=%.0f baseZ=%.0f wind=(%.0f,%.0f) preheatMs=%.1f uploadMs=%.1f"),
		TornadoXY.X, TornadoXY.Y, ProdSide, TornadoBaseZ, ProdWindCm.X, ProdWindCm.Y,
		static_cast<float>((TP1 - TP0) * 1000.0), static_cast<float>((TP2 - TP1) * 1000.0));
	LogDiag(TEXT("prod_init"));
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UpdateProduction
// 作用：生产模式下由 UFuelSandstormComponent 每帧调用：记录相机位置；相机前向水平归一化写入 ProdCamFwd，右向 = Up×Fwd；
//   天气风水平分量 >1 时更新 ProdWindCm（X 至少 500）；ProdFade 夹 0..1；同步 LastCamLoc/LastCamRight（供粒子上传使用）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UpdateProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS, float Fade)
{
	ProdCamLoc = CamLoc;
	FVector F = CamFwd;
	F.Z = 0.f;
	if (F.Normalize()) ProdCamFwd = F;
	ProdCamRight = FVector::CrossProduct(FVector::UpVector, ProdCamFwd).GetSafeNormal();
	// ── 天气风非零时更新全局风（保证始终有正向风 X≥500cm/s）──
	if (WindCmS.SizeSquared2D() > 1.f) ProdWindCm = FVector(FMath::Max(WindCmS.X, 500.f), WindCmS.Y, 0.f);
	ProdFade = FMath::Clamp(Fade, 0.f, 1.f);
	LastCamLoc = CamLoc;
	LastCamRight = ProdCamRight;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::Tick
// 作用：沙暴引擎每帧总调度（详见文件头 Tick 流程）：相机来源 → 龙卷风轴 → 5Hz 沙床 → 10Hz 流体 → ApplyStormFade →
//   龙卷风/环境风暴（P14 远距 12Hz LOD）→ 10Hz 阵风场 → StepAmbientStorm → 8Hz 网格/体积图集上传 → 1.5s 诊断日志；
//   各阶段用 FPlatformTime 计时并维护指数滑动平均（*EmaMs）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bInited) return;
	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	SimTime += Dt;
	const double T0 = FPlatformTime::Seconds();

	// Camera (for billboards); production mode uses the camera passed by UFuelSandstormComponent.
	// ── 相机来源：正式模式用外部传入的相机（bProdHasCam 标记）并更新生产跟随与流体盒位置；沙盒模式从 0 号玩家相机管理器读取位置/右向，并同步 ProdCamLoc/Fwd 后同样跑跟随 ──
	if (bProduction)
	{
		if (!bProdHasCam) { ProdCamPrev = ProdCamLoc; }
		UpdateProdFollow(Dt);
		UpdateProdFluidBox();
	}
	else if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		LastCamLoc = PCM->GetCameraLocation();
		const FRotationMatrix RM(PCM->GetCameraRotation());
		const FVector Fwd = RM.GetUnitAxis(EAxis::X);
		LastCamRight = FVector::CrossProduct(FVector::UpVector, FVector(Fwd.X, Fwd.Y, 0.f)).GetSafeNormal();
		// P3: diorama / sandbox mode runs the same single-shot tornado lifecycle relative to the player camera.
		ProdCamLoc = LastCamLoc;
		ProdCamFwd = FVector::CrossProduct(LastCamRight, FVector::UpVector);
		if (!bProdHasCam) ProdCamPrev = ProdCamLoc;
		UpdateProdFollow(Dt);
	}

	// ── 相机跟随阶段耗时 → TwisterLastMs（随后被龙卷风+环境风暴阶段的计时覆盖）──
	TwisterLastMs = static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0);
	UpdateTwisterAxis(Dt);

	// Sand bed at ~5 Hz — P66 burst-sliced: instead of a once-per-0.24s 10 ms (wind+flux) + 3 ms (bed) spike, a job is
	// started when the accumulator is full and only ~2 ms of it is executed per Tick (RunSandJob below); the WindFlux
	// phase chains straight into the SandBed phase with whatever budget is left. Wind/sand EMA now measures ~2ms/frame slices.
	// ── P66 沙床约 5Hz 切片：累计 ≥0.24s 且作业空闲时启动 WindFlux（完成后在剩余预算内自动接 SandBed）；每帧只推进 2ms 预算 ──
	SandAccum += Dt;
	if (SandJob == ESandJob::Idle && SandAccum >= 0.24f)
	{
		StartSandJob(ESandJob::WindFlux, SandAccum);
		bSandJobChain = true;
		SandAccum = 0.f;
	}
	if (SandJob != ESandJob::Idle && bInited)
	{
		RunSandJob(2.0f);
	}

	// Local 3D fluid at ~10 Hz — P66 burst-sliced (was an 11 ms single-frame step every 0.15 s): job started when the
	// accumulator is full, then ~2 ms of slices per Tick.
	// ── P66 局部 3D 流体约 10Hz 切片：累计 ≥0.15s 且作业空闲时启动，每帧只推进 2ms 预算（原 11ms 突发）──
	FluidAccum += Dt;
	// P75：局部 3D 流体步进间隔 0.15s→0.20s（5Hz→降约 25% 解算开销；尘气体积本身平滑，观感无明显差异）
	if (FluidJob == EFluidJob::Idle && FluidAccum >= 0.20f)
	{
		StartFluidJob(FluidAccum);
		FluidAccum = 0.f;
	}
	if (FluidJob != EFluidJob::Idle && bInited)
	{
		RunFluidJob(2.0f);
	}

	// Twister particles, funnel shell and ambient storm particles.  P14 perf: the funnel now roams the whole map and
	// is born >= 1 km away, so while it is farther than 2.6 km from the camera its 4.2k particles + funnel shell tick
	// at ~12 Hz and the twister ISMs are not re-uploaded every frame (identical look at that distance, less CPU).
	const double TT = FPlatformTime::Seconds();
	ApplyStormFade();
	TwisterDtAccum += Dt;
	FunnelDtAccum += Dt;
	// ── P14 性能 LOD：龙卷风未结束且距相机 <2.6km 时每帧推进细丝/薄纱粒子与漏斗壳并重传两个 ISM；更远（或已结束）时按 0.08s≈12Hz 推进且不每帧重传（远距观感相同但省 CPU）──
	const float TornadoCamDist = FVector2D::Distance(TornadoXY, FVector2D(LastCamLoc.X, LastCamLoc.Y));
	// P75：龙卷风细节模式距离 2.6km→1.5km（出生点仍 ≥1km，近中距离观感不变；远距 12Hz LOD + 不逐帧重传，省 CPU）
	const bool bTwisterDetail = (TornadoState < 3) && (TornadoCamDist < 150000.f);
	if (bTwisterDetail || TwisterDtAccum >= 0.08f)
	{
		const float TwDt = TwisterDtAccum;
		StepTwister(TwDt);
		// P52: orbiting debris (grass / shrubs / twigs / stones lifted around the funnel) rides the same cadence as the particles.
		// ── P52：卷起物（草/灌木/枯枝/石子绕漏斗旋转上升）与粒子同步节奏推进 ──
		StepTwisterDebris(TwDt);
		// P66 性能：漏斗壳+尘绳顶点（2×40×37 + 2×3×56×9 ≈ 6000 顶点，每帧 CPU 重算 + 4 次 UpdateMeshSection 上传）降到 20Hz；
		//  材质 UV 滚动由时间连续驱动，粒子/卷起物仍每帧更新，观感不变，省下最贵的一段每帧龙卷风 CPU。
		// ── 细节模式（<2.6km）下 UpdateFunnelMesh 限频到 20Hz（0.05s）；远距 12Hz 路径保持原节奏 ──
		if (!bTwisterDetail || FunnelDtAccum >= 0.05f)
		{
			UpdateFunnelMesh(TwDt);
			FunnelDtAccum = 0.f;
		}
		TwisterDtAccum = 0.f;
		if (TwisterISM) TwisterISM->BatchUpdateInstancesTransforms(0, TwisterXf, true, true, true);
		if (VeilISM) VeilISM->BatchUpdateInstancesTransforms(0, VeilXf, true, true, true);
		// ── P52：6 组卷起物 ISM 批量上传实例变换 ──
		for (int32 M = 0; M < TwDebrisISM.Num(); ++M)
		{
			if (TwDebrisISM[M] && TwDebrisXf.IsValidIndex(M)) TwDebrisISM[M]->BatchUpdateInstancesTransforms(0, TwDebrisXf[M], true, true, true);
		}
	}
	// ── P75：环境吹沙条带/飞石 30Hz 节流更新（1700 条带 + 220 飞石原每帧全量算 + 两次整批上传）；
	//    30fps 上限下节奏完全一致，高帧率时省 CPU/上传 ──
	AmbientDtAccum += Dt;
	if (AmbientDtAccum >= 0.033f)
	{
		if (StreakISM) StreakISM->BatchUpdateInstancesTransforms(0, StreakXfs, true, true, true);
		if (StoneISM) StoneISM->BatchUpdateInstancesTransforms(0, StoneXfs, true, true, true);
		StepAmbientStorm(AmbientDtAccum, false);
		AmbientDtAccum = 0.f;
	}
	WindFieldAccum += Dt;
	// ── 阵风稳定流体场 10Hz 步进；StepAmbientStorm 每帧推进环境风暴粒子（bUpload=false 时不自传实例，由上面统一上传）──
	if (WindFieldAccum >= 0.10f)
	{
		StepWindField(WindFieldAccum);
		WindFieldAccum = 0.f;
	}
	TwisterLastMs = static_cast<float>((FPlatformTime::Seconds() - TT) * 1000.0);
	TwisterEmaMs = TwisterEmaMs * 0.85f + TwisterLastMs * 0.15f;

	// Mesh + volume upload — P66: 8 Hz → 6.25 Hz, and each upload is skipped while its producer job is mid-slice
	// (never upload a field that is halfway through a divergence/Jacobi slice); retry next frame if both were skipped.
	// ── 网格 + 体积图集约 6.25Hz（0.16s）上传：若对应解算作业正在切片中途则跳过（不传半成品场），两者都跳过则下一帧重试 ──
	UploadAccum += Dt;
	if (UploadAccum >= 0.16f)
	{
		const double TU = FPlatformTime::Seconds();
		bool bUp = false;
		if (SandJob == ESandJob::Idle) { UploadSandMesh(); bUp = true; }
		if (FluidJob == EFluidJob::Idle) { UploadVolumeAtlas(); bUp = true; }
		if (bUp)
		{
			UploadLastMs = static_cast<float>((FPlatformTime::Seconds() - TU) * 1000.0);
			UploadEmaMs = UploadEmaMs * 0.85f + UploadLastMs * 0.15f;
			UploadAccum = 0.f;
		}
		else
		{
			UploadAccum = 0.15f;
		}
	}

	// ── P66-4：记录本帧 Tick 总耗时并更新 EMA/峰值（供 [FR-SANDBOX] tick 日志里的 tickMs 输出）──
	TickFrameLastMs = static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0);
	TickFrameEmaMs = TickFrameEmaMs * 0.9f + TickFrameLastMs * 0.1f;
	TickFrameMaxMs = FMath::Max(TickFrameMaxMs, TickFrameLastMs);
	LogAccum += Dt;
	// ── 每 1.5 秒输出一次带耗时的诊断日志（[FR-SANDBOX] tick ...），随后清零窗口峰值 ──
	if (LogAccum >= 1.5f)
	{
		LogAccum = 0.f;
		LogDiag(TEXT("tick"));
		TickFrameMaxMs = 0.f;
	}
}

// 函数：GetMetricsLine —— 单行指标（prod 标志、淡入 alpha、条带/飞石数、已初始化、沉积最大/均值 cm、引擎总耗时 ms + 详细诊断）供 QA 指标日志使用 ──
FString AFuelSandboxActor::GetMetricsLine() const
{
	return FString::Printf(TEXT("prod=%d alpha=%.2f streaks=%d stones=%d tornados=%d depMaxCm=%.1f depMeanCm=%.2f engMs=%.3f | %s"),
		bProduction ? 1 : 0, bProduction ? ProdFade : 1.f, StreakCount, StoneCount, bInited ? 1 : 0,
		SandDepMax, SandDepMean,
		WindEmaMs + SandEmaMs + FluidEmaMs + TwisterEmaMs + UploadEmaMs, *GetDiag());
}

// 函数：GetDiag —— 详细诊断串：模拟时间、风/沙/流体/龙卷风/上传各阶段 EMA 毫秒与总耗时、沙床沉积均值最大与最大冲刷、尘密度均值最大、龙卷风粒子 Tp 范围与平均尺寸 ──
FString AFuelSandboxActor::GetDiag() const
{
	float PTMin = 1.f, PTMax = 0.f, PSizeAvg = 0.f;
	for (const FParticle& P : TwisterParticles)
	{
		PTMin = FMath::Min(PTMin, P.Tp); PTMax = FMath::Max(PTMax, P.Tp);
		PSizeAvg += P.Size;
	}
	PSizeAvg /= FMath::Max(1, TwisterParticles.Num());
	return FString::Printf(TEXT("t=%.1f | ema ms: wind=%.2f sand=%.2f fluid=%.2f twister=%.2f upload=%.2f | total=%.2f | tickMs last=%.2f ema=%.2f max=%.2f | sand mean=%.1f max=%.1f scour=%.1f | dust mean=%.3f max=%.2f | tw Tp=[%.2f..%.2f] size=%.0f | P52 grow=%.3f R0=%.0f H=%.0f core=%.0f gamma=%.2e windK=%.2f state=%d debris=%d | P52-4 tintG=%.2f,%.2f,%.2f lum=%.2f"),
		SimTime, WindEmaMs, SandEmaMs, FluidEmaMs, TwisterEmaMs, UploadEmaMs,
		WindEmaMs + SandEmaMs + FluidEmaMs + TwisterEmaMs + UploadEmaMs, TickFrameLastMs, TickFrameEmaMs, TickFrameMaxMs, SandDepMean, SandDepMax, SandScourMin, FluidMean, FluidMax,
		PTMin, PTMax, PSizeAvg, TornadoGrow, TornadoR0Cm, TornadoHeightCm, TornadoCoreCm, TornadoGamma, TornadoWindK, TornadoState, TwDebris.Num(),
		FunnelTintG.R, FunnelTintG.G, FunnelTintG.B, FunnelTintG.A);
}

// 函数：LogDiag —— 以 [FR-SANDBOX] <Tag> 前缀输出 GetDiag 诊断串 ──
void AFuelSandboxActor::LogDiag(const TCHAR* Tag) const
{
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] %s %s"), Tag, *GetDiag());
}
