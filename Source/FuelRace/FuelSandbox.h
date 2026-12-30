// ============================================================================
// 文件：FuelSandbox.h
// 所属模块：沙盒/沙暴引擎（AFuelSandboxActor 声明）
// 文件职责：
//   AFuelSandboxActor 是混合分层沙暴引擎 Actor（原 P0 算法沙盒，同时作为正式沙暴/龙卷风引擎运行）。内部包含：
//   1) 2D 风场（u* 摩擦速度）+ 256×256 沙床：Bagnold 输沙通量散度、Werner 背风影区遮蔽、休止角崩塌、赛道走廊保护、龙卷风
//      冲刷核心 + 外围沉积环；正式模式中沙床随玩家滚动（围绕车/龙卷风持续堆出沙丘）。
//   2) 32×32×16 局部欧拉 3D 尘气解算：半拉格朗日对流、浮力、涡量约束（vorticity confinement）、Jacobi 压力投影。
//   3) 16 切片图集 + 半透明光线步进材质 M_SandVolume 读取 GPU 纹理图集做体积尘。
//   4) 双壳旋转漏斗网格（M_SandFunnelShell：快速螺旋 UV 滚动 + 旋转臂 alpha/波纹）、细丝粒子、外层薄纱与地面碎屑裙。
//   5) 环境风暴：相机包裹的吹沙条带（StreakCount 1700）+ 翻滚飞石（StoneCount 220，弹道 + 阻力 + 涡旋卷吸）。
//   本头文件列出：公开接口（初始化/生产模式更新/龙卷风模式/查询车速的风推加速度/诊断与指标）、全部组件与 MID 指针、
//   沙床数组与显示网格缓冲、龙卷风参数与状态机（P3 单次生命周期：接近→盘旋→远离消失；P14 离车≥1km、半速、全图游走）、
//   细丝/薄纱粒子与双壳网格顶点缓冲、螺旋尘绳网格、环境风暴粒子、局部流体网格与图集像素缓冲、生产跟随状态、计时统计、
//   以及私有辅助函数声明（采样/初始化/各子系统步进/龙卷风/风场/流体/上传）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "ThirdParty/StableFluids.h"
#include "FuelSandbox.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

/**
 * Hybrid layered sandstorm engine (formerly P0 algorithm sandbox; also runs as the production storm engine).
 *
 * Systems:
 *  1) 2D wind field (u* friction velocity) + 256x256 sand bed: Bagnold flux divergence, Werner lee-shadow shelter,
 *     angle-of-repose avalanching, road-corridor protection, tornado scour core + deposition ring. In production
 *     the bed rolls along with the player so drifts accumulate around the car / tornado cell.
 *  2) 32x32x16 local Eulerian 3D dust solver: semi-Lagrangian advection, buoyancy, vorticity confinement, Jacobi projection.
 *  3) 16-slice atlas + translucent raymarch material (M_SandVolume) reading the GPU texture atlas.
 *  4) Two-shell rotating funnel mesh (M_SandFunnelShell: fast helical UV scroll + rotating arm alpha/ripple),
 *     filament-shell tornado particles, outer veil and ground debris skirt.
 *  5) Ambient storm: camera-wrapped blowing sand streaks (1400) + tumbling flying stones (240, ballistic + drag + vortex pickup).
 */
UCLASS()
// ----------------------------------------------------------------------------
// 类：AFuelSandboxActor
// 作用：混合分层沙暴 / 龙卷风引擎（详见文件头 1~5 项系统说明）。
// ----------------------------------------------------------------------------
class AFuelSandboxActor : public AActor
{
	GENERATED_BODY()

public:
	// 构造函数：创建全部组件（见下方成员：沙床网格、双壳漏斗、体积盒、各类 ISM/材质 MID 等）并设置 Tick 与初始化参数 ──
	AFuelSandboxActor();

	// 每帧驱动：按各自累加器节流推进沙床/风场/流体/龙卷风/环境风暴，更新网格与材质参数并上传 GPU 数据，统计各阶段耗时 ──
	virtual void Tick(float DeltaSeconds) override;

	// P66-8（用户："不用的对象需要及时销毁！"）：沙暴/龙卷风引擎结束时显式销毁全部运行时组件、MID/临时贴图并清空模拟缓冲，
	//   不等 GC 周期扫尾（风暴结束后 EngineActor->Destroy() 立即释放 GPU/CPU 资源）──
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Positions the diorama relative to the gameplay camera (parked car at SS2). */
	// 沙盒演示初始化：把沙暴场景按给定相机位置/朝向摆好（停放的车辆位于 SS2 处的展示用伪景）──
	void InitSandbox(const FVector& CamLoc, const FVector& CamFwd);

	/** Production engine entry: storm cell anchored ahead of the camera and continuously following the player. */
	// 正式引擎入口 InitProduction：风暴单元锚定在相机前方并持续跟随玩家；WindCmS 为天气系统给出的全局风向风速（cm/s）──
	void InitProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS);

	/** P16: pre-event environment option — 0 = no tornado this session, 1 = standard (default), 2 = strong (1.3x). */
	// P16 赛前环境选项：龙卷风模式 0=本次不生成、1=标准（默认）、2=强（1.3 倍）──
	void SetTornadoMode(int32 Mode);

	/** Called every frame by UFuelSandstormComponent: camera, weather wind, global storm fade (0..1). */
	// 每帧由 UFuelSandstormComponent 调用：传入相机位置/前向、天气风、全局风暴强度淡入淡出（0..1），驱动生产跟随与可见度 ──
	void UpdateProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS, float Fade);

	/** Wind push + tornado vortex acceleration (m/s^2) for a vehicle at a world-cm position. */
	// 查询世界某点（cm）车辆受到的加速度（m/s²）：基础风推 + 龙卷风 Lamb-Oseen 涡旋卷吸 + 离心/上升分量（写入 AFuelVehicle::WindAccelM）──
	FVector GetWindAccelAt(const FVector& PosCm) const;

	// 诊断/指标/日志：GetDiag 返回完整诊断串，GetMetricsLine 返回单行指标（供 QA 日志），LogDiag 按 Tag 输出日志；GetDepMaxCm/Mean 返回沙床沉积最大/平均厚度（cm），IsProduction 区分正式/沙盒模式 ──
	FString GetDiag() const;
	FString GetMetricsLine() const;
	void LogDiag(const TCHAR* Tag) const;
	float GetDepMaxCm() const { return SandDepMax; }
	float GetDepMeanCm() const { return SandDepMean; }
	bool IsProduction() const { return bProduction; }

	// ── P52 QA 查询接口：龙卷风当前状态（位置/基高/当前与全尺寸高度/半径/生长系数/风力系数/成形时长/卷起物件数），供 AutoMode 30 取景与诊断 ──
	FVector2D GetTornadoXY() const { return TornadoXY; }
	float GetTornadoBaseZ() const { return TornadoBaseZ; }
	float GetTornadoHeightCm() const { return TornadoHeightCm; }
	float GetTornadoFullHeightCm() const { return TornadoHeightBase; }
	float GetTornadoR0Cm() const { return TornadoR0Cm; }
	float GetTornadoGrow() const { return TornadoGrow; }
	float GetTornadoWindK() const { return TornadoWindK; }
	float GetTornadoBirthDur() const { return TornadoBirthDur; }
	int32 GetTornadoDebrisCount() const { return TwDebris.Num(); }

private:
	// ---- components ----
	// ── 组件：沙床显示网格（DispN×DispN 四边形，按沙厚位移）、细丝/薄纱/条带/飞石四个 ISM、漏斗网格、体积盒 ──
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SandMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> TwisterISM; // loose core wisps around the funnel wall
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> VeilISM;    // soft outer dust wisps + ground debris skirt
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> StreakISM;  // ambient blowing sand streaks
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> StoneISM;   // ambient flying stones
	// ── 龙卷风双壳漏斗网格（section 0 内核深色浓尘，section 1 外层浅色尘袖）；下方为各组件对应的材质实例 MID 指针 ──
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> FunnelMesh;      // two-shell dust funnel (section 0 core, section 1 outer)
	// ── 体积尘采样盒（M_SandVolume 光线步进），VolAtlasTex 为其读取的 16 切片 3D 图集贴图 ──
	UPROPERTY() TObjectPtr<UStaticMeshComponent> VolumeBox;
	UPROPERTY() TObjectPtr<UTexture2D> VolAtlasTex;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SandMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TwisterMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VeilMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StreakMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StoneMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelCoreMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelOuterMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelRopeInnerMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelRopeOuterMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VolumeMID;

	// ---- sand bed (2D, cm) ----
	// ── 沙床模拟网格 256×256，每格 28.125cm，覆盖 72m×72m；显示网格 120×120 四边形 ──
	static constexpr int32 SandN = 256;          // simulation nodes per side
	static constexpr float SandCellCm = 28.125f; // 72 m span
	static constexpr float SandSpanCm = SandCellCm * (SandN - 1);
	static constexpr int32 DispN = 120;          // rendered quads per side (121 verts)
	static constexpr int32 DispVertsPerSide = DispN + 1;

	// ── 沙床状态数组：SandH 相对初始床面的沉积厚度（cm，可为负=风蚀）；SandTmp 临时缓冲；SandQx/Qy 输沙通量；SandShadow 背风影；SandRoad 每格道路走廊保护遮罩；SandLee 背风坡侵蚀阻尼；SandDirX/Y 风向分量 ──
	TArray<float> SandH;       // deposit thickness relative to initial bed, cm (can be negative = deflation)
	TArray<float> SandTmp;
	TArray<float> SandQx;
	TArray<float> SandQy;
	TArray<float> SandShadow;
	TArray<float> SandRoad;    // cached road-corridor mask per sim cell
	// ── 背风影侵蚀阻尼（由缓存的沙面高度梯度算得）──
	TArray<float> SandLee;     // lee-side erosion damping (from cached height gradient)
	TArray<float> SandDirX;
	TArray<float> SandDirY;
	TArray<float> RollScratch; // P66-4：RollSandTo 双缓冲滚动的复用缓冲（首次分配后零分配，Swap 轮换）
	FVector2D SandOrigin = FVector2D::ZeroVector;

	// ── 显示网格缓冲：顶点/法线/UV/颜色/切线及每顶点缓存的地表基高 DispBaseZ 与道路遮罩 DispRoad ──
	TArray<FVector> DispVerts;
	TArray<FVector> DispNormals;
	TArray<FVector2D> DispUVs;
	TArray<FLinearColor> DispColors;
	TArray<FProcMeshTangent> DispTangents;
	TArray<float> DispBaseZ;   // cached ground / dune-strip surface height at display vertex
	// P79：UploadSandMesh 高度暂存（复用，避免每次上传动态分配 14641 float；Z 直接写入 DispVerts，无需第二块临时数组）
	TArray<float> DispScratchH;
	TArray<float> DispRoad;    // cached road mask at display vertex

	// ---- tornado (TwisterForge-like) ----
	// ── P52 龙卷风（类 TwisterForge）参数：全尺寸漏斗高 480m、特征半径 R0 55m、涡核 17.5m、环量 Γ=6.656e8 cm²/s（Lamb-Oseen，×1.6² 随尺寸放大）；
	//    P52：成形从极小尘柱开始（TornadoBirthC0），高度/半径/环量/风力系数（TornadoWindK）随生长系数 C 逐级放大 ──
	static constexpr int32 Filaments = 40;
	static constexpr float TornadoBirthC0 = 0.06f; // P52: growth factor the funnel starts from at birth (tiny dust column)
	float TornadoHeightCm = 48000.f; // funnel height (grows with TornadoGrow)
	float TornadoGamma = 6.656e8f;   // circulation cm^2/s (Lamb-Oseen)
	float TornadoCoreCm = 1750.f;    // vortex core radius
	float TornadoR0Cm = 5500.f;      // funnel characteristic radius
	// base (full-grown) sizes; P52: enlarged 1.6x over the old 300 m / 34 m / 11 m funnel (volume ~4x); STRONG mode = x1.3 on top
	float TornadoHeightBase = 48000.f, TornadoR0Base = 5500.f, TornadoCoreBase = 1750.f, TornadoGammaBase = 6.656e8f;
	// P52: wind strength factor derived from the growth factor (0 at birth -> 1 grown): scales suction/swirl/updraft + particle rise
	float TornadoWindK = 1.f;
	// ── P52-4：龙卷风脚下+四周地表反照率 5 点均值采样结果（RGB=地面色，A=亮度 Lum），供 GetDiag 校验动态变色 ──
	FLinearColor FunnelTintG = FLinearColor(0.69f, 0.46f, 0.235f, 0.5f);
	bool bTornadoAnchorValid = false;
	float TornadoLife = 0.f, TornadoLifeSpan = 90.f, TornadoSpawnAge = 0.f, TornadoGrow = 1.f;
	float TornadoHeading = 0.f, TornadoWanderSeed = 0.f, TornadoSpeed = 240.f;
	int32 TornadoAnchorCounter = 0;
// P3 single-shot tornado lifecycle: 0=Approach (far -> near, growing), 1=Hold (full size beside the car), 2=Recede (drifts off & dissolves), 3=Done (never respawns this session)
// ── P3 单次龙卷风生命周期状态：0=Approach（远处靠近并长大）、1=Hold（在车旁保持满尺寸）、2=Recede（飘远消散）、3=Done（本次会话不再重生）；TornadoStateT 为当前状态已持续时间，TornadoAngStart/Hold 为起始/保持角度占比，TornadoSpawnDist/HoldDist 为生成/保持距离 ──
int32 TornadoState = 0;
float TornadoStateT = 0.f;
float TornadoAngStart = 0.3f, TornadoAngHold = 0.45f;
float TornadoSpawnDist = 33000.f, TornadoHoldDist = 11500.f;
float TornadoApproachDur = 12.5f, TornadoHoldDur = 17.f, TornadoRecedeDur = 12.f;
bool bTornadoDone = false;
	// P16: pre-event environment option (0 = off, 1 = standard, 2 = strong)
	// ── P16 赛前环境选项：0 关闭 / 1 标准 / 2 强（1.3 倍）；下面 bTornadoDone 表示本场已结束不再重生 ──
	int32 TornadoMode = 1;
	// P14 (user): tornado forms >= 1 km from the car (never near it), spins at HALF speed and then roams the whole
	// map on its own (meander heading; map rim + car proximity are repulsors, nothing attracts it to the vehicle).
	float TornadoBirthDur = 18.f;       // grow-in duration at the spot where it formed
	// ── P14（用户要求）：龙卷风成形点离车≥1km（TornadoBirthDur 18s 原地长成）、所有旋转项（粒子、壳滚动、尘绳、Lamb-Oseen 风、跃移）统一 ×0.5 半速；TornadoRoamYaw 为全图漫游朝向（rad）；TwisterDtAccum 为约 12Hz 的远距细丝 LOD 累加器 ──
	float TornadoSpinScale = 0.5f;      // halves every rotational term (particles, shell scroll, ropes, Lamb-Oseen wind, saltation)
	float TornadoRoamYaw = 0.f;         // current roaming heading (rad)
	float TwisterDtAccum = 0.f;         // accumulator for the far-distance (~12 Hz) twister LOD
	float FunnelDtAccum = 0.f;          // P66：细节模式下漏斗壳 UpdateFunnelMesh 限频 20Hz（0.05s）的累加器
	// Stable-fluids gust field (Stam 1999, see ThirdParty/StableFluids.h): advected eddies sampled by BaseWindAt
	// ── 稳定流体阵风场（Stam 1999，见 ThirdParty/StableFluids.h）：被对流的涡旋由 BaseWindAt 采样叠加到背景风；WindFieldAccum 为步进累加器，WindFieldSpan 为风场覆盖跨度（cm）──
	FuelThirdParty::FFuelStableFluids2D WindField;
	float WindFieldAccum = 0.f;
	float WindFieldSpan = 30000.f;
	float AmbientDtAccum = 0.f;       // P75：环境吹沙条带/飞石 30Hz 节流累加器
	FVector2D TornadoXY = FVector2D::ZeroVector;
	float TornadoBaseZ = 0.f;
	float TornadoPhase = 0.f;
	TArray<FVector> FilamentNodes;
	TArray<float> FilamentRZ;      // funnel radius by node

	// ---- twister particles ----
	// ── 细丝粒子数：CoreCount 1600 个贴壁核心细丝（TwisterISM）+ VeilCount 2600 个外层尘纱与地面碎屑裙（VeilISM）──
	static constexpr int32 CoreCount = 1600;   // TwisterISM: loose wisps riding the funnel wall
	static constexpr int32 VeilCount = 2600;   // VeilISM: outer dust wisps + ground debris skirt
	static constexpr int32 TwisterCount = CoreCount + VeilCount;

	// ---- dust funnel shell mesh (2 shells: dense dark core + pale outer sleeve) ----
	// ── 双壳尘漏斗网格：40 环 × 36 段，各壳独立顶点/法线/UV/颜色/切线缓冲 ──
	static constexpr int32 FunnelRings = 40;
	static constexpr int32 FunnelSegs = 36;
	TArray<FVector> FunnelCoreV, FunnelOuterV;
	TArray<FVector> FunnelCoreN, FunnelOuterN;
	TArray<FVector2D> FunnelCoreUV, FunnelOuterUV;
	TArray<FLinearColor> FunnelCoreC, FunnelOuterC;
	TArray<FProcMeshTangent> FunnelCoreT, FunnelOuterT;
	// Helical dust ropes (2 sets x 3 helices) wrapping upward around the funnel: makes the twist+updraft unmistakable.
	// ── 螺旋尘绳（2 组×3 条螺旋绕漏斗向上缠绕，强化学 Twist+Updraft 的螺旋上升观感）：56 环 × 8 边 ──
	static constexpr int32 RopeHelices = 3;
	static constexpr int32 RopeRings = 56;
	static constexpr int32 RopeSides = 8;
	static constexpr int32 RopeVertsPerHelix = RopeRings * (RopeSides + 1);
	static constexpr int32 RopeVerts = RopeHelices * RopeVertsPerHelix;
	TArray<FVector> RopeInV, RopeInN, RopeOutV, RopeOutN;
	TArray<FVector2D> RopeInUV, RopeOutUV;
	TArray<FLinearColor> RopeInC, RopeOutC;
	TArray<FProcMeshTangent> RopeInT, RopeOutT;
	FVector SunDir = FVector(0.5f, -0.4f, 0.75f);
	// Particle roles: 0 = core wall (Tp = height fraction), 1 = outer envelope, 2 = ground debris skirt (Tp in [0, 0.085]).
	// ── 粒子角色：Kind 0=核心壁（Tp 为高度占比）、1=外包围层、2=地面碎屑裙（Tp∈[0,0.085]）；TwisterXf/VeilXf 为待上传的实例变换缓存 ──
	struct FParticle { float Tp = 0.f; float Phase = 0.f; float Size = 100.f; float Size0 = 100.f; float Seed = 0.f; int32 Strand = 0; int32 Kind = 0; };
	TArray<FParticle> TwisterParticles;
	TArray<FTransform> TwisterXf; // core instances [0, CoreCount)
	TArray<FTransform> VeilXf;    // veil instances [0, VeilCount)

	// ---- P52 tornado debris: grass tufts / shrubs / twigs / stones lifted and orbiting around the funnel ----
	// ── P52 龙卷风卷起物：6 种外部散布网格（草丛/灌木/枯枝/碎石…）× 每类 DebrisPerKind 个实例，共 DebrisCount 个真实网格物件绕漏斗旋转上升 ──
	//   Kind 0 = 轻质草丛（绕全高螺旋上升）、1 = 枯枝/树皮（中低层上升后抛散）、2 = 石子/碎块（贴地低位绕基部环转）
	static constexpr int32 DebrisMeshCount = 6;
	static constexpr int32 DebrisPerKind = 80;
	static constexpr int32 DebrisCount = DebrisMeshCount * DebrisPerKind;
	struct FTwDebris
	{
		float Seed = 0.f;       // 0..1 随机种子
		float Phase = 0.f;      // 当前方位角（绕轴）
		float RadFactor = 1.4f; // 轨道半径 = 当前壁半径 Rw(Tp) × RadFactor
		float Tp = 0.f;         // 当前高度占比（0..1 × TornadoHeightCm）
		float MaxTp = 1.f;      // 到达该高度占比即被抛散并回到地面重生
		float Rise = 0.f;       // 上升速度占满高度的比例/秒（乘风力系数）
		float AngK = 1.f;       // 角速度系数（相对壁面 Ω）
		float Size = 1.f;       // 网格缩放（米制 1 倍基准 → 实际米制尺寸）
		float SpinRate = 4.f;   // 自转/翻滚角速度 rad/s
		FVector SpinAxis = FVector::UpVector;
		FQuat Spin = FQuat::Identity;
		float Hop = 0.f;        // 贴地弹跳相位（石子）
		float HopAmp = 0.f;     // 贴地弹跳幅度 cm
		int32 Kind = 0;
		int32 MeshIdx = 0;      // 所属 ISM 槽（0..DebrisMeshCount-1）
	};
	TArray<FTwDebris> TwDebris;
	TArray<TArray<FTransform>> TwDebrisXf;   // 每个 ISM 的实例变换缓存（DebrisMeshCount 组 × DebrisPerKind）
	TArray<TArray<FTransform>> TwDebrisInit; // AddInstances 用初始变换（与 TwDebrisXf 同布局）
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> TwDebrisISM;

	// ---- ambient storm particles (blowing sand streaks + flying stones) ----
	// ── 环境风暴粒子：Streak 1700 条吹沙条带（Pos/Len/Wid/Seed/ZBias），Stone 220 颗飞石（位置/速度/旋转/角轴/角速/半径/种子），及实例变换缓存与随机流 ──
	static constexpr int32 StreakCount = 1700;
	static constexpr int32 StoneCount = 220;
	struct FStreak { FVector Pos = FVector::ZeroVector; float Len = 300.f; float Wid = 40.f; float Seed = 0.f; float ZBias = 0.f; };
	struct FStone { FVector Pos = FVector::ZeroVector; FVector Vel = FVector::ZeroVector; FQuat Rot = FQuat::Identity; FVector AngAxis = FVector::UpVector; float AngSpeed = 6.f; float Radius = 6.f; float Seed = 0.f; };
	TArray<FStreak> Streaks;
	TArray<FStone> Stones;
	TArray<FTransform> StreakXfs;
	TArray<FTransform> StoneXfs;
	FRandomStream AmbRng;
	FRandomStream DebRng; // P52：卷起物重生/重随机的随机流（InitTwisterDebris 用固定种子 5220701 初始化）

	// ---- 3D local fluid ----
	// ── 局部 3D 欧拉流体尘气：32×32×16 网格，单元 120cm×120cm×180cm（48m×48m×28.8m）；图集为 8 列×2 行共 16 切片，每片 32×32 ──
	static constexpr int32 FNx = 32;
	static constexpr int32 FNy = 32;
	static constexpr int32 FNz = 16;
	static constexpr int32 FTotal = FNx * FNy * FNz;
	static constexpr float FCellCm = 120.f; // 48 x 48 m footprint, 16 cells * 180 cm height
	static constexpr float FCellZCm = 180.f;
	static constexpr int32 AtlasCols = 8;
	static constexpr int32 AtlasRows = 2;   // 16 slices exactly
	static constexpr int32 AtlasW = AtlasCols * FNx;
	static constexpr int32 AtlasH = AtlasRows * FNy;

	// ── 流体场数组：Fu/Fv/Fw 速度三分量、Fd 尘密度；带 T 后缀为临时/中间量；Fp 压力、Fdiv 散度；FluidOrigin 为网格世界最小角（cm）──
	TArray<float> Fu, Fv, Fw, Fd;
	TArray<float> FuT, FvT, FwT, FdT;
	TArray<float> Fp, FpT, Fdiv;
	FVector FluidOrigin = FVector::ZeroVector; // world cm (min corner)
	// ── 体积图集像素（BGRA8，AtlasW×AtlasH）与更新区域 AtlasRegion ──
	TArray<uint8> AtlasPixels;                 // BGRA8
	FUpdateTextureRegion2D AtlasRegion;

	// ---- production / follow state ----
	bool bProduction = false;
	float ProdFade = 1.f;
	bool bProdHasCam = false;
	// ── 生产/跟随状态：ProdFade 全局淡入淡出、上一帧相机位置 ProdCamLoc/ProdCamPrev/前向/右向、全局风 ProdWindCm、风暴单元在车侧 ProdSide、龙卷风与车保持间距 ProdTornadoGap、沙床补丁中心 ProdPatchCenter、体积盒是否初始化 bFluidBoxInit ──
	FVector ProdCamLoc = FVector::ZeroVector;
	FVector ProdCamFwd = FVector::ForwardVector;
	FVector ProdCamRight = FVector::RightVector;
	FVector ProdCamPrev = FVector::ZeroVector;
	FVector ProdWindCm = FVector(2050.f, 520.f, 0.f);
	float ProdSide = 1.f;
	float ProdTornadoGap = 7000.f;
	FVector2D ProdPatchCenter = FVector2D::ZeroVector;
	bool bFluidBoxInit = false;

	// ---- timing ----
	// ── 计时：各子系统累加器（Sand/Fluid/Upload/Log）与模拟总时长 SimTime；各阶段毫秒耗时与指数滑动平均（*LastMs/*EmaMs）；沉积统计 SandDepMean/Max、SandScourMin；流体统计 FluidMean/Max；上次相机位置/右向；bInited 初始化标记 ──
	float SandAccum = 0.f;
	float FluidAccum = 0.f;
	float UploadAccum = 0.f;
	float LogAccum = 0.f;
	float SimTime = 0.f;
	float SandLastMs = 0.f, SandEmaMs = 0.f;
	float WindLastMs = 0.f, WindEmaMs = 0.f;
	float FluidLastMs = 0.f, FluidEmaMs = 0.f;
	float TwisterLastMs = 0.f, TwisterEmaMs = 0.f;
	float UploadLastMs = 0.f, UploadEmaMs = 0.f;
	// ── P66-4：沙暴引擎 Tick 整帧耗时（最近值 / EMA / 1.5s 日志窗口内峰值）——验证分帧预算切片把原来的 15~25ms 单帧突发压平 ──
	float TickFrameLastMs = 0.f, TickFrameEmaMs = 0.f, TickFrameMaxMs = 0.f;
	// ── P66-4：最近一次 RollSandTo 的两段耗时（沙床数组滚动 / 显示网格基高重算，ms）——验证 130~146ms 峰值是否被削平 ──
	float RollCellsMs = 0.f, RollBaseMs = 0.f;
	float SandDepMean = 0.f, SandDepMax = 0.f, SandScourMin = 0.f;
	float FluidMean = 0.f, FluidMax = 0.f;
	FVector LastCamLoc = FVector::ZeroVector;
	FVector LastCamRight = FVector::RightVector;
	bool bInited = false;

	// ---- helpers ----
	// ── 辅助：按世界坐标（cm）双线性采样沙床沉积厚度 / 道路遮罩 / 地表基高（可输出道路遮罩）；InitSand 初始化沙床与显示网格；RollSandTo 把沙床随车滚动到新中心 ──
	float SampleSandH(float WX, float WY) const;
	float SampleSandRoad(float WX, float WY) const;
	float SurfaceBaseZ(float WX, float WY, float* OutRoad = nullptr) const;
	void InitSand();
	void RollSandTo(const FVector2D& NewCenter);
	// ── 步进：StepWindAndFlux 风场+输沙通量；StepSand 沙床更新（崩塌/沉积/显示网格）；UpdateTwisterAxis 更新龙卷风移动轴；InitFunnelMesh/UpdateFunnelMesh/UpdateFunnelRopes 初始化并刷新双壳漏斗与螺旋尘绳；TornadoAxisAt 返回漏斗高度占比 T 处的轴横向弯曲 ──
	void StepWindAndFlux(float Dt);
	void StepSand(float Dt);
	// ── P66 分帧预算切片（用户："沙尘暴来时会很卡，能否优化下"）：把原先 wind≈10ms / sand≈3ms / fluid≈11ms 的整块突发拆成可恢复阶段机，
	//    每个 Tick 用 RunSandJob / RunFluidJob 只推进 ~2ms 预算；SandAccum/FluidAccum 在步进开始时清零；
	//    bSandJobChain=true 时 WindFlux 完成后自动接 SandBed 并在同一预算内继续。InitSand/InitFluid 会把 job 复位到 Idle ──
	enum class ESandJob : uint8 { Idle, WindFlux, SandBed };
	ESandJob SandJob = ESandJob::Idle;
	int32 SandJobPhase = 0;
	int32 SandJobRow = 0;
	float SandJobDt = 0.24f;
	float SandJobElapsedMs = 0.f;
	float SandJobMean = 0.f, SandJobMax = -1e9f, SandJobMin = 1e9f;
	bool bSandJobChain = false;
	void StartSandJob(ESandJob Job, float Dt);
	bool RunSandJob(float BudgetMs);
	bool IsSandJobActive() const { return SandJob != ESandJob::Idle; }
	enum class EFluidJob : uint8 { Idle, Step };
	EFluidJob FluidJob = EFluidJob::Idle;
	int32 FluidPhase = 0;
	int32 FluidIter = 0;
	int32 FluidRowIdx = 0;
	float FluidJobDt = 0.09f;
	float FluidJobElapsedMs = 0.f;
	void StartFluidJob(float Dt);
	bool RunFluidJob(float BudgetMs);
	bool IsFluidJobActive() const { return FluidJob != EFluidJob::Idle; }
	void UpdateTwisterAxis(float Dt);
	void InitFunnelMesh();
	void UpdateFunnelMesh(float Dt);
	void UpdateFunnelRopes(float Dt);
	void TornadoAxisAt(float T, float& OutX, float& OutY) const; // lateral bend of the funnel axis at height fraction T
	// ── 风场采样：TwisterFlowAt 龙卷风速度场（可选输出径向/切向分量）、BaseWindAt 背景风（含阵风流体场）、ParticleWindAt 粒子用风（含细丝扰动）──
	FVector TwisterFlowAt(const FVector& P, float* OutR = nullptr, float* OutRw = nullptr) const;
	FVector BaseWindAt(const FVector& P) const;
	FVector ParticleWindAt(const FVector& P) const;
	void InitTwisterParticles();
	// ── 步进：StepTwister 细丝/薄纱粒子、InitAmbientStorm/StepAmbientStorm 环境吹沙条带与飞石（bUpload 控制是否上传实例）、TickParity 奇偶帧分帧标记、ApplyStormFade 按 ProdFade 应用可见度/密度缩放 ──
	void StepTwister(float Dt);
	// ── P52 卷起物：InitTwisterDebris 建 6 组外部网格 ISM 并初始化实例；StepTwisterDebris 每帧推进绕漏斗的螺旋上升/环绕运动（位置/姿态/缩放写入 TwDebrisXf）──
	void InitTwisterDebris();
	void StepTwisterDebris(float Dt);
	void InitAmbientStorm();
	void StepAmbientStorm(float Dt, bool bUpload = true);
	int32 TickParity = 0;
	void ApplyStormFade();
	void UpdateProdFollow(float Dt);
	// ── 龙卷风调度与尺寸：InitTornadoSchedule 决定何时何地生成/状态切换（离车≥1km、按模式定大小）、SetTornadoSize 按倍率 S 重算高度/半径/涡核/环量 ──
	void InitTornadoSchedule(const FVector& CamLoc, const FVector& FwdFlat);
	void SetTornadoSize(float S);
	void InitWindField();
	// ── 阵风稳定流体场：InitWindField 初始化、StepWindField 步进（对流出涡旋）、SampleWindField 在世界点采样附加风速；StoneMeshRadius 为飞石网格基准半径 ──
	void StepWindField(float Dt);
	FVector2D SampleWindField(const FVector& P) const;
	float StoneMeshRadius = 50.f;
	// ── 局部流体与上传：UpdateProdFluidBox 让体积盒跟随相机、InitFluid 清空场、StepFluid 单步解算、UploadVolumeAtlas/UploadSandMesh 上传图集与沙床网格到 GPU ──
	void UpdateProdFluidBox();
	void InitFluid();
	void StepFluid(float Dt);
	void UploadVolumeAtlas();
	void UploadSandMesh();
	// ── 流体网格下标 (I,J,K)→线性下标；SampleFluidVel/SampleFluidDensity 按浮点网格坐标三线性采样速度/密度（渲染与光线步进射线用）──
	int32 FIdx(int32 I, int32 J, int32 K) const { return (K * FNy + J) * FNx + I; }
	FVector SampleFluidVel(float FX, float FY, float FZ) const; // grid coords (float)
	float SampleFluidDensity(float FX, float FY, float FZ) const;
};