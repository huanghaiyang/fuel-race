// ============================================================================
// 文件：FuelVehicle.h
// 所属模块：载具（AFuelVehicle：玩家/AI 车辆 Pawn 的类声明——配置、输入、调校、零件、遥测、物理与视觉状态）
// 文件职责：
//   - 模块化组装（P16）：BodyRoot 承载车身网格 BodyMesh 与全部零件组件 PartMeshes（按 SM_<Car>_<Slot> 装配）；
//     EffRestLength() 给出叠加 RideHeightCm 调校后的弹簧自由长度。
//   - 公共 API：生命周期（BeginPlay/Tick）、配置（ConfigureVehicle/ApplyAppearance/ApplyVehicleQuality P27 车辆单独画质）、
//     放置与复位（PlaceOnGround/PlaceAtWorld/RecoverToTrack/ResetVehicleState）、控制权（SetControlsEnabled/SetAIControlled/
//     SetAutoPilot/SetScriptedInput 脚本驾驶 QA）、冻结（SetFrozen，不丢动量地暂停模拟）、展厅（SetShowroomMode）、
//     镜头（CycleCamera/SetPadLook 右摇杆水平视角）、输入注入（SetPadInput 手柄模拟通道、SetWindAccelM 沙暴/龙卷风风阻加速度）、
//     玩法（SetTargetControl/OnBoostPickup/ApplyExternalPush 车对车碰撞推挤/ApplyContactSeparate 硬分离/AddDamage 车损）、
//     调校与升级（SetPlayerTuning 视野/转向/辅助、SetUpgrades 引擎/轮胎/氮气 0..3 级、SetTuning P16 手动车库调校、
//     SetPartsConfig P16 空气动力套件等零件选项）、AI 难度（SetDifficultySkill）。
//   - 查询接口：朝向/速度/档位（GetGear、GetGearRatio）、镜头视角偏航（GetLookYawDeg）、车轮接触与坐标、规格 GetSpec 等。
//   - 公开状态：赛事记账（圈数/检查点/计时/逆行/卡死/翻车计时等，由 GameMode 维护）、HUD 与天气用遥测（速度/RPM/氮气/
//     平滑输入/抓地/滞空/打滑/路面名/区域名等）、QA 遥测（俯仰峰值/均值、接地时间、俯仰角速度峰值、滞空峰值、静态/可撞/碾压
//     碰撞计数、最大撞击速度、最高速度、车底最大穿地深度）。
//   - 组件与运行状态：根 SceneRoot 下悬挂、引擎/风噪/氮气音频、车灯、火焰 MID、车漆/车轮 MID；配置（车型/颜色/AI/冻结/
//     展厅/技能/车手名/赛事/控制点/镜头模式与平滑状态/右摇杆视角）；P23 自动变速箱状态（Gear/GearRatio/GearShiftT/Dir）；
//     键盘与手柄输入；刚体状态（PosM/VelM/WindAccelM/RotQ/OmegaW/HeaveVel，米·秒·弧度）；四轮状态（悬挂压缩、轮速、角速度、
//     接地、接触点、载荷、地形预滤波 WheelGroundFiltered、P28 片状岩石颠簸 SlabBump）；QA 脚本输入；P1 调校/升级/车损；
//     P16 调校 Tuning 与零件装配标志；平滑状态（镜头/俯仰）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "FuelTypes.h"
#include "FuelCollision2D.h"
#include "ProceduralMeshComponent.h"
#include "FuelVehicle.generated.h"

class UStaticMeshComponent;
class UCameraComponent;
class USpotLightComponent;
class UAudioComponent;
class UMaterialInstanceDynamic;

UCLASS()
// ── AFuelVehicle：车辆 Pawn（玩家或 AI 驾驶）——本声明涵盖模块化零件装配、调校/零件 API、遥测与物理/视觉状态 ──
class FUELRACE_API AFuelVehicle : public APawn
{
	GENERATED_BODY()

public:
	// 构造函数：创建根组件、车身/零件/车轮/火焰网格、镜头、车灯、音频组件并初始化默认状态 ──
	AFuelVehicle();

	// 生命周期：BeginPlay 初始化音频与外观；Tick 每帧执行输入读取→物理步进→视觉/镜头/音频更新 ──
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// 配置车辆：车型、颜色序号、是否 AI、车手名、AI 技能、所属赛事、P72 车漆质感下标；随后调用 ApplyAppearance ──
	void ConfigureVehicle(int32 InVehicleType, int32 InColorIndex, bool bInAI, const FString& InDriverName, float InSkill, int32 InEventIdx, int32 InFinish = 0);
	// 应用外观：按车型装配模块化零件（SM_<Car>_<Slot>）或回退为整车身网格，并给车漆/车轮创建参数化 MID 上色 ──
	void ApplyAppearance();
	/** P27: apply the vehicle-only quality tier (FFuelGraphics::GetVehicleQuality) to the car components. */
	// P27：把“车辆单独画质档位”（FFuelGraphics::GetVehicleQuality）应用到车辆各组件（阴影/材质/特效细节等）──
	void ApplyVehicleQuality();
	// P81-1 车灯局部阴影距离 LOD：仅车辆 ULTRA 档（Q=3）且 bAllowShadow=true（玩家车/近距 AI）时车灯投射阴影
	void SetHeadlightShadowLOD(bool bAllowShadow);
	// ── P84：玩家可手动开关车灯（L / 手柄十字键上）；默认开启，关闭时大灯强度归零 ──
	void ToggleHeadlights();
	bool AreHeadlightsOn() const { return bHeadlightsOn; }
	float GetHeadlightIntensityForQA() const { return LastHeadlightIntensity; }
	// 放置与复位：PlaceOnGround 按 (Xcm,Ycm) 贴地并把车头朝 ForwardXY，PlaceAtWorld 用给定地面坐标直接放置，RecoverToTrack 把车复位到赛道（默认放回身后安全点）──
	void PlaceOnGround(float Xcm, float Ycm, const FVector& ForwardXY, bool bSnapCamNow = true);
	// 按世界地面坐标（cm）与朝向放置车辆，bSnapCamNow 决定是否立即对齐镜头 ──
	void PlaceAtWorld(const FVector& GroundPosCm, const FVector& ForwardXY, bool bSnapCamNow = true);
	// 复位到赛道：bBehind=true 放到上一个已完成控制点之后的赛道上并清零速度 ──
	void RecoverToTrack(bool bBehind = true);
	// 启用/禁用玩家控制（菜单、倒计时、结算时禁用；禁用期间物理仍按已冻结/惯性运行）──
	void SetControlsEnabled(bool bEnabled);
	// 切换 AI 驾驶（AI 输入由 UpdateAIInput 生成，读取控制点目标）──
	void SetAIControlled(bool bAI);
	// 自动驾驶演示开关（AutoDemo 用）──
	void SetAutoPilot(bool bIn) { bAutoPilot = bIn; }
	/** Linear aerodynamic acceleration (m/s^2) pushed by the sandstorm / tornado vortex; overwritten by AFuelWorld every tick. */
	// 沙暴/龙卷风涡旋施加的线性风阻加速度（m/s²），AFuelWorld 每帧写入 ──
	void SetWindAccelM(const FVector& InAccelM) { WindAccelM = InAccelM; }
	/** P23: halt / resume the simulation without touching momentum. bZeroVelocity=true also clears VelM/OmegaW. */
	// P23：暂停/恢复模拟而不触碰动量（打开菜单时车辆保留速度）；bZeroVelocity=true 同时清零线速度与角速度 ──
	void SetFrozen(bool bInFrozen, bool bZeroVelocity = false);
	// 展厅模式（菜单背景/车库）：车辆原地展示、环绕旋转（bGarageOrbit 为车库环绕镜头模式）──
	void SetShowroomMode(bool bInShowroom, bool bInGarageOrbit = false);
	// ── P84-12：室内车房地面高度覆盖（cm）；传入 <= -1e8 表示关闭覆盖、照常采样地图地形 ──
	void SetShowroomGroundZ(float InGroundZCm);
	// 切换镜头模式（追尾/引擎盖/远景等）──
	void CycleCamera();
	/** P23: right stick horizontal (-1..1) -> camera look-around yaw (chase orbit / hood cam head turn). */
	// P23：右摇杆水平轴（-1..1）→ 镜头环视偏航（追尾镜头绕车旋转 / 引擎盖镜头转头），Tick 内平滑 ──
	void SetPadLook(float InPadLookX);
	/** Analog gamepad channels pushed by the player controller every frame (merged with keyboard in ReadPlayerInput). */
	// 手柄模拟通道（玩家控制器每帧写入，与键盘在 ReadPlayerInput 中合并）──
	void SetPadInput(float InPadThrottle, float InPadBrake, float InPadSteer, bool bInPadHandbrake, bool bInPadBoost);
	// 重置动态状态（速度、角速度、悬挂、变速箱、氮气、滞空/打滑等），用于开赛/复位 ──
	void ResetVehicleState();
	// P71-2: 退出赛事销毁场景前停止全部 9 个循环音频组件（Stop + 清 Sound/音量），防止车辆 Actor 销毁后残留发声与野指针 ──
	void StopAllAudio();
	// 设置 AI/进度判定当前目标控制点下标 ──
	void SetTargetControl(int32 InControlIdx);
	// 拾取氮气补充 ──
	void OnBoostPickup(float Amount);
	/** P1: player camera / steering tuning + drive assist (applied live from the saved profile). */
	// P1：玩家镜头/转向调校 + 驾驶辅助（按存档实时生效）：视野 60..110、转向灵敏度 0.4..1.6 ──
	void SetPlayerTuning(float InFOV, float InSteerSens, bool bInAssist) { TunedFOV = FMath::Clamp(InFOV, 60.f, 110.f); TunedSens = FMath::Clamp(InSteerSens, 0.4f, 1.6f); bAssist = bInAssist; }
	/** P1: garage upgrades (0..3 each) -> engine / tyres / nitro multipliers. */
	// P1：车库升级等级（引擎/轮胎/氮气各 0..3）→ 动力、抓地、氮气倍率 ──
	void SetUpgrades(int32 EngineLv, int32 TiresLv, int32 NitroLv);
	/** P16: manual garage tuning (live). Passing nullptr (or all defaults) restores the stock setup. */
	// P16：手动车库调校（实时生效）；传 nullptr 或全默认恢复原厂设定 ──
	void SetTuning(const FVehicleTuning& InTuning);
	/** P16: modular part-pack state (fuel: lightweight aero pack hides the accessory mesh and drops 18 kg). */
	// P16：模块化零件包状态（如轻量化空气动力套件：隐藏附件网格并减重 18kg）──
	void SetPartsConfig(int32 InAeroOption);
	/** P16: number of modular part components currently assembled (0 when falling back to the combined mesh). */
	// P16：当前装配的模块化零件组件数（回退到整车身网格时为 0）；IsPartAssembled() 判断是否由分件网格组装 ──
	int32 GetPartComponentCount() const { return PartMeshes.Num(); }
	/** P16: true when this vehicle was assembled from the modular part meshes (SM_<Car>_<Slot>). */
	// P16：是否由模块化零件网格（SM_<Car>_<Slot>）组装而成 ──
	bool IsPartAssembled() const { return bPartAssembled; }
	/** P1: vehicle-to-vehicle bump: push velocity along DirXY, kick yaw and shake the camera. */
	// P1：车对车碰撞推挤——沿 DirXY 推速度、施加偏航冲击并震动镜头 ──
	void ApplyExternalPush(const FVector& DirXY, float SpeedMps, float YawKick = 0.f);
	/** P0: hard positional separation from another car (metres, XY only). Keeps capsules from interpenetrating. */
	// P0：与另一辆车硬性位置分离（米，仅 XY），防止胶囊体相互穿插 ──
	void ApplyContactSeparate(const FVector& OffsetM);
	/** P1: accumulate body damage 0..1 (penalises engine output, shown on the HUD). */
	// P1：累积车身损伤 0..1（降低引擎输出并在 HUD 显示车损）──
	void AddDamage(float Amount) { Damage = FMath::Clamp(Damage + Amount, 0.f, 1.f); }
	float GetDamage() const { return Damage; }
	// 设置 AI 技能系数（0.75..1.12）──
	void SetDifficultySkill(float InSkill) { Skill = FMath::Clamp(InSkill, 0.75f, 1.12f); }
	/** QA scripted driving (AutoMode 6 / 7): overrides the player input while active (AI is unaffected). */
	// QA 脚本驾驶（AutoMode 6/7）：激活时覆盖玩家输入（AI 不受影响）；ClearScriptedInput 解除 ──
	void SetScriptedInput(float InTh, float InBr, float InSt, bool bInHb, bool bInBst);
	void ClearScriptedInput() { bScriptedDrive = false; }
	/** Zero the pitch / collision QA counters (called on spawn, place and before an AutoMode 6 / 7 phase). */
	// 清零俯仰/碰撞 QA 计数器（出车、放置及每个 AutoMode 6/7 阶段前调用）──
	void ResetQaStats();
	// QA telemetry (read by the autopilot pitch test and the collision test)
	// ── QA 遥测（自动俯仰测试与碰撞测试读取）：接地俯仰峰/积分/时长、俯仰角速度峰值、滞空峰值、静态/可撞/碾压次数、最大撞击速度、最高速度、车底最大穿地深度 ──
	float QaPitchPeakDeg = 0.f;      // max |body pitch relative to the terrain plane| while 2+ wheels are planted
	float QaPitchSumDeg = 0.f;       // integral of |pitch| over grounded time (divide by QaPitchTime for the mean)
	float QaPitchTime = 0.f;
	float QaPitchRatePeak = 0.f;     // max |pitch angular rate| rad/s while grounded
	float QaAirTimePeak = 0.f;
	int32 QaStaticHits = 0;
	int32 QaKnockHits = 0;
	int32 QaCrushHits = 0;   // P23: soft scatter instances flattened by the chassis
	float QaMaxImpactMps = 0.f;
	float QaTopSpeedMps = 0.f;
	float QaMaxBodyPenCm = 0.f;      // deepest underbody (skid-plate) ground penetration seen during the run
	// P58 弹飞诊断遥测（bump 巡检读取）：地面接触产生的最大净向上加速度（g）、最大向上垂直速度（m/s）、护板探针最大穿透（cm）与力峰值（g）、有探针穿透的子步数 ──
	float QaMaxUpAccelG = 0.f;
	float QaMaxVelZMps = 0.f;
	float QaProbeMaxPenCm = 0.f;
	float QaProbeMaxForceG = 0.f;
	int32 QaProbeSteps = 0;

	// 查询接口：二维前向/右向、速度、速度 km/h、前向速度、氮气比例、车轮接触点/世界坐标、是否接地/氮气中/AI、车手名/车型/颜色/镜头模式、规格 GetSpec ──
	FVector GetForward2D() const;
	FVector GetRight2D() const;
	FVector GetVelocityM() const { return VelM; }
	float GetSpeedKmh() const { return SpeedKmh; }
	float GetForwardSpeed() const { return ForwardSpeed; }
	float GetBoostFraction() const { return MaxBoost > 0.f ? FMath::Clamp(BoostMeter / MaxBoost, 0.f, 1.f) : 0.f; }
	FVector GetWheelContactWorld(int32 Index) const;
	FVector GetWheelWorldLocation(int32 Index) const;
	bool IsWheelGrounded(int32 Index) const { return Index >= 0 && Index < 4 && bWheelContact[Index]; }
	FVector GetChassisWorldPosM() const { return PosM; }
	// P91 QA：空中姿态测试读取车身姿态/腾空时间；QaLaunchAir 将车抬到空中并给初速度
	FQuat GetChassisQuat() const { return RotQ; }
	float GetAirborneTimer() const { return AirborneTimer; }
	// P91 QA 遥测：前轮转角、接地轮数、偏航角速度（供 vdyn 转向轨迹诊断）
	float GetSteerAngleRad() const { return SteerAngleRad; }
	int32 GetGroundedCount() const { return NumGrounded; }
	float GetYawRate() const { return OmegaW.Z; }
	// P91 QA：vdyn 纯操控台架测试时跳过世界静态碰撞体（树木/岩石/围栏），避免圆圈轨迹撞上散布物污染甩尾指标
	bool bQaSkipWorldCollision = false;
	void QaLaunchAir(float HeightM, const FVector& InVelM);
	// P95 QA：把当前可见车身/零件/车轮网格的全部 LOD0 顶点与地形高度逐点比较，输出真实“可见穿地”深度；
	//   同时记录贴地探针数、悬挂长度、接地状态与地形坡度，用于车体陷入地面专项巡检（仅 QA 调用，正常游玩零开销）。
	void QaLogMeshPenetration(const FString& Tag) const;
	// P95 QA：固定机位覆盖（用于低机位侧面实拍车体与地形交界），UpdateCamera 顶部优先使用，随后恢复 false 即回正常镜头
	bool bQaCamOverride = false;
	FVector QaCamPos = FVector::ZeroVector;
	FVector QaCamTarget = FVector::ZeroVector;
	float QaCamFOV = 52.f;
	// P75：由车身网格俯视轮廓提取的低多边形碰撞体（本地 XY 凸包 cm，CCW，最多 12 顶点）；BuildCollisionHull 在 ApplyAppearance 装配网格后调用
	TArray<FVector2D> CollisionHullLocalCm;
	// ── P84：由真实车身网格底部顶点栅格化出的地形碰撞探针（**BodyRoot 本地** cm，含 Z）。崎岖路面/高海拔陡坡上
	//   仅 8 个护板探针会漏掉翼子板/侧裙/保险杠最低点，导致可见网格切入地形；积分后用这些探针做贴地钳制。
	//   P85：探针改为相对 BodyRoot 存储，物理步进时叠加当前车身视觉高度（静态压缩补偿 + 轮拱防穿抬升）。──
	TArray<FVector> TerrainProbeLocalCm;
	// P85：静态姿态下让最低车身探针保有 4cm 离地余量的额外抬升量（cm）；由 BuildCollisionHull 按探针最低点算一次
	float TerrainProbeStaticLiftCm = 0.f;
	// P79：凸包最大半径缓存（BuildCollisionHull 时算一次），避免车车碰撞每帧每对重复遍历凸包顶点
	mutable float CollisionHullRadiusCm = 0.f;
	void BuildCollisionHull();
	void GetCollisionHullWorld2D(const FVector& PosCm, const FQuat& InRotQ, FuelCollision2D::FPoly& Out) const;
	float GetCollisionHullRadiusCm() const;
	bool IsGroundedAny() const { return NumGrounded > 0; }
	bool IsBoostingNow() const { return bBoosting; }
	bool IsAIDriven() const { return bAIControlled; }
	FString GetDriverName() const { return DriverName; }
	int32 GetVehicleType() const { return VehicleType; }
	int32 GetColorIndex() const { return ColorIndex; }
	/** P72: paint finish index (FuelPaint::FinishCount). */
	// P72：车漆质感下标（FuelPaint::FinishCount）
	int32 GetFinishIndex() const { return FinishIndex; }
	int32 GetCameraMode() const { return CameraMode; }
	/** P23: current forward gear 1..6 (0 = reverse / neutral while stopped). */
	// P23：当前前进档 1..6（0=倒档/静止空档）；GetGearRatio 返回档内归一化转速 0..1（HUD/音频用）；GetLookYawDeg 返回右摇杆环视偏航角（度）──
	int32 GetGear() const { return Gear; }
	/** P23: normalised engine rpm inside the current gear (0..1) for the HUD / audio. */
	float GetGearRatio() const { return GearRatio; }
	/** P23: current camera look-around yaw in degrees (right stick). */
	float GetLookYawDeg() const { return CamLookYawDeg; }
	// 返回当前车型规格（质量、引擎、极速、悬挂、轮胎、尺寸等常量表）──
	const FVehicleSpec& GetSpec() const;

	// Race bookkeeping (owned by GameMode)
	// ── 赛事记账（由 GameMode 维护）：圈数、序列、完赛/用时、进度、检查点数、复位次数、上一圈起点、最佳圈、检查点闪烁、逆行标记与计时、卡死计时、翻车计时 ──
	int32 RaceLap = 0;
	int32 RaceSeq = 0;
	bool bRaceFinished = false;
	float FinishTime = -1.f;
	float RaceProgress = 0.f;
	int32 CheckpointCount = 0;
	int32 Resets = 0;
	float LastLapStart = 0.f;
	float BestLap = -1.f;
	float CheckpointFlash = 0.f;
	bool bWrongWay = false;
	float WrongWayTimer = 0.f;
	float StuckTimer = 0.f;
	float FlipTimer = 0.f;

	// Gameplay telemetry for HUD and weather FX
	// ── HUD 与天气特效用玩法遥测：速度、前向速度、RPM、氮气量/上限、平滑后的转向/油门/刹车、路面抓地、滞空/落地、打滑量、氮气中/在赛道上、路面名、区域名、展示角 ──
	float SpeedKmh = 0.f;
	float ForwardSpeed = 0.f;
	float EngineRPM = 0.f;
	float BoostMeter = 100.f;
	float MaxBoost = 100.f;
	float SteerSmoothed = 0.f;
	float ThrottleSmoothed = 0.f;
	float BrakeSmoothed = 0.f;
	float SurfaceGrip = 1.f;
	float AirTime = 0.f;
	float LastLanding = 0.f;
	/** P34u：落地抓地稳定窗口（秒）。腾空后轮子第一次接地起的 0.65s 内，给侧向抓地兜底并主动收掉侧滑速度，修复“落地侧向打滑严重” */
	float LandingTractionT = 0.f;
	// P80：落地稳定强度 0.25..1（按落地瞬间垂直冲击速度缩放）与腾空期间记录的最大下落速度（m/s）
	float LandingStrength = 1.f;
	float AirImpactSpeedMps = 0.f;
	// P99b：离地瞬间仍按住的地面输入（原始 W/S/A/D 或摇杆量）。腾空后只把“超出该保持量”的新增输入当空中姿态控制，
	//   解决冲坡/过桥头时玩家正常按住油门或方向，却被空中姿态逻辑当成持续抬头/侧倾输入而整辆车后空翻/侧翻。
	float AirHoldThrottle = 0.f;
	float AirHoldBrake = 0.f;
	float AirHoldSteer = 0.f;
	float SlipAmount = 0.f;
	/** P50：四轮纵向轮滑量 -1..1（>0 驱动空转 / <0 制动抱死，0=完全附着；由轮胎摩擦圆与纵向需求力的比值算出） */
	float WheelSlip[4] = { 0.f, 0.f, 0.f, 0.f };
	/** P50：四轮最大轮滑强度 |WheelSlip|（HUD / QA 遥测用） */
	float GetWheelSlipMax() const { return FMath::Max(FMath::Max(FMath::Abs(WheelSlip[0]), FMath::Abs(WheelSlip[1])), FMath::Max(FMath::Abs(WheelSlip[2]), FMath::Abs(WheelSlip[3]))); }
	bool bBoosting = false;
	/** 氮气用空后的再使用锁：BoostMeter 见底后置 true，回充到 ≥10% MaxBoost 才解除（期间无法再次加速），避免见底立即回充又点火造成抖动 */
	bool bBoostLockedEmpty = false;
	bool bOnTrack = false;
	FString SurfaceName = TEXT("PACKED DIRT");
	FString CurrentZone = TEXT("BASE CAMP");
	float ShowcaseAngle = 0.6f;

protected:
	// ── 组件成员（UPROPERTY 防 GC）：根、车身、零件、车轮、火焰、镜头、左右车灯、引擎/风/氮气音频、火焰 MID、车漆与车轮 MID ──
	UPROPERTY() TObjectPtr<USceneComponent> RootScene;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> BodyMesh;
	// P16: modular part assembly. BodyRoot carries the body-mesh + part components so the ride-height tuning
	// (and the spring rest-length preview) can move the whole body without touching the wheels.
	// ── P16：模块化零件装配——BodyRoot 承载车身网格与全部零件组件，使离地高度调校（及弹簧自由长预览）可整体抬升/降低车身而不影响车轮 ──
	UPROPERTY() TObjectPtr<USceneComponent> BodyRoot;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PartMeshes;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> WheelMeshes;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FlameMeshes;
	UPROPERTY() TObjectPtr<UCameraComponent> CameraComp;
	UPROPERTY() TObjectPtr<USpotLightComponent> HeadlightL;
	UPROPERTY() TObjectPtr<USpotLightComponent> HeadlightR;
	UPROPERTY() TObjectPtr<UAudioComponent> EngineAudio;      // P62：怠速层（SFX_Engine_Idle）
	// ── P62 音频分层组件：引擎低/中/高档层（SFX_Engine_Low/Mid/High）+ 真实录音燃烧颗粒层（SFX_Engine_Grit）+ 轮胎路面层 + 侧滑层 ──
	UPROPERTY() TObjectPtr<UAudioComponent> EngineLowAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> EngineMidAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> EngineHighAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> EngineGritAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> WindAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> BoostAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> TireAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> SkidAudio;
	// P80：风沙/雨滴打击车身循环层（沙暴时随车速/阵风增强的沙粒击打车体声，下雨时随雨量与车速增强的雨点敲击车顶/机盖声）
	UPROPERTY() TObjectPtr<UAudioComponent> SandBodyAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> RainBodyAudio;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FlameMID;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> PaintMIDs;
	// P92-2：车灯关闭时要一起熄灭的灯罩自发光 MID —— 参数化路径收集 headlight/lampwhite 材质，内建 PBR 路径记录车身自发光图集 MID
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> HeadlightLampMIDs;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BodyEmissiveMID;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> WheelMIDs;
	// ── P49：后轮软体挡泥板（左后 0 / 右后 1 两片共用一个程序化网格段；程序化生成，不改原车建模）──
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> MudflapMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MudflapMID;

private:
	// ── 私有每帧函数：读取玩家输入、AI 输入、物理步进 SimulateStep、视觉/镜头/音频更新、单轮视觉、参数化材质、音频初始化、车灯更新 ──
	void ReadPlayerInput(float Dt);
	void UpdateAIInput(float Dt);
	void SimulateStep(float Dt);
	void UpdateVisuals(float Dt, bool bUpdateMudflaps = true);
	void UpdateCamera(float Dt);
	void UpdateAudio(float Dt);
	// P80：车辆污渍系统（蒙尘/泥渍/水渍）——按天气、路面、车速、打滑与落地累积，节流写入车辆专属 MID 参数
	void UpdateDirt(float Dt, bool bSkipApply);
	// P80：把当前污渍值写入车漆/车轮 MID（仅在变化超过阈值时写入，避免每帧 SET 开销）
	void ApplyDirtToMIDs();
	void UpdateWheelVisual(int32 Index);
	// P49：构建后轮挡泥板（ApplyAppearance 末尾调用；按车型规格算挂点/尺寸并建程序化网格段）
	void BuildMudflaps();
	// P49：每帧推进两片后轮挡泥板的 Verlet 软体模拟（气动/重力/约束/后轮碰撞/地面），写回网格顶点与法线
	void UpdateMudflaps(float Dt);
	UMaterialInstanceDynamic* MakeParamMaterial(const FLinearColor& Color, float Metallic, float Roughness, float Emissive, FName ParamSet = NAME_None);
	void SetupAudio();
	void UpdateHeadlights();
	// P76-4：远景 AI 车辆表现 LOD 的视觉累积计时（>80m 时 10Hz 更新车轮/火焰）与大灯强度缓存
	float VisLodAccum = 0.f;
	float LastHeadlightIntensity = -1.e9f;
	bool bHeadlightsOn = true;
	// P92-2：上次写入灯罩/车身自发光 MID 的开关状态（-1=尚未应用；变化时才写材质参数）
	int8 LastHeadlightEmissiveState = -1;
	// P27：上次推送到组件的车辆画质档位（-1=尚未应用；见 ApplyVehicleQuality）──
	int32 AppliedVehQuality = -1;   // P27: last vehicle-quality tier pushed to the components (see ApplyVehicleQuality)
	// P81-1：车灯阴影距离 LOD 状态（-1=尚未应用 / 0=关闭 / 1=开启；仅 Q>=3 且近距时开启）
	int8 HeadlightShadowLODState = -1;
	float SpecFrontSafe() const;
	/** P16: effective spring rest length after the ride-height tuning offset (metres). */
	// P16：叠加离地高度调校偏移后的有效弹簧自由长度（米）──
	float EffRestLength() const { return GetSpec().RestLength + Tuning.RideHeightCm * 0.01f; }

	// Configuration
	// ── 配置状态：车型、颜色、AI/自动驾驶、控制启用、冻结、展厅/车库环绕、镜头对齐、音频就绪、技能、车手名、赛事/目标控制点/镜头模式、平滑镜头距离 ──
	int32 VehicleType = 0;
	int32 ColorIndex = 0;
	// ── P72：车漆质感下标（0=原厂金属基线，见 FuelPaint::FinishCount）──
	int32 FinishIndex = 0;
	bool bAIControlled = false;
	bool bAutoPilot = false;
	bool bControlsEnabled = false;
	bool bFrozen = true;
	bool bShowroom = true;
	bool bGarageOrbit = false;
	// ── P84-12：室内车房地面 Z 覆盖（避免地图地形高度把车/相机顶到地下或高空）──
	bool bShowroomGroundOverride = false;
	float ShowroomGroundZCm = 0.f;
	bool bSnapCamera = true;
	bool bAudioReady = false;
	float Skill = 1.f;
	FString DriverName;
	int32 EventIdx = 0;
	int32 TargetControlIdx = 1;
	int32 CameraMode = 0;
	// ── P97 AI 自主避障状态：雷达扫描节流计时、横向避让偏移（m，+右/-左）目标与平滑值、避障刹车 0..1、选定绕行侧（±1）、
	//    通道最小净空/正前方最近障碍距离（诊断）、日志节流计时、卡死脱困倒车计时/冷却/反打方向 ──
	float AIObsScanT = 0.f;
	float AIObsTargetOffM = 0.f;
	float AIObsOffsetM = 0.f;
	float AIObsBrake = 0.f;
	float AIObsMinClearM = 99.f;
	float AIObsNearestM = 1e9f;
	float AIObsSteerSide = 0.f;
	float AIObsLogT = 0.f;
	float AIReverseT = 0.f;
	float AIReverseCooldown = 0.f;
	float AIReverseSteer = 0.f;
	float CameraDistanceSmoothed = 820.f;
	// P23: rigid-attach chase camera state (yaw smoothing + vertical smoothing only -> no fore/aft pumping)
	// ── P23：刚性附着式追尾镜头状态（仅平滑偏航与竖直方向 → 无前后抽搐）；右摇杆环视偏航（度）在 Tick 内平滑 ──
	float CamYawSmoothed = 0.f;
	float CamAnchorZ = 0.f;
	float CamLiftCm = 0.f;
	// P91: 追尾镜头非线性过渡状态（临界阻尼弹簧：速度缓动 / 纵向加速度缓动 / 距离与 FOV 缓动）
	float CamSpeedEase = 0.f;
	float CamSpeedEaseVel = 0.f;
	float CamAccelSmoothed = 0.f;
	float CamPrevForwardSpeed = 0.f;
	bool bHasCamSpeedPrev = false;
	float CamDistEase = 0.f;
	float CamDistEaseVel = 0.f;
	float CamFovEase = 0.f;
	float CamFovEaseVel = 0.f;
	// P23: right-stick look-around (degrees), smoothed in Tick
	float PadLookX = 0.f;
	float CamLookYawDeg = 0.f;
	// P23: automatic gearbox state
	// ── P23：自动变速箱状态——当前档位 1..6、档内归一化转速、换挡扭矩切断剩余时间（>0 表示换挡中）、换挡方向（+1 升/-1 降）──
	int32 Gear = 1;
	float GearRatio = 0.f;       // normalised in-gear rpm 0..1
	float GearShiftT = 0.f;      // > 0 while a shift is cutting torque
	float GearShiftDir = 0.f;    // +1 up, -1 down (for the HUD / audio blip)
	// ── P62 音频运行状态：换挡/松油/氮气上升沿检测、引擎切音、四路面轮胎混合权重[沙/砾石/柏油盐/岩石]、轮胎采样计时、
	//    飞溅/排气回火/碰撞/道具/碾压/片岩颠簸音效冷却、侧滑增益平滑 ──
	float PrevGearShiftT = 0.f;
	float PrevGearShiftDir = 0.f;
	float PrevThrottleForAudio = 0.f;
	bool bPrevBoostingForAudio = false;
	float AudioEngineCut = 1.f;
	float TireMix[4] = { 1.f, 0.f, 0.f, 0.f };
	float TireMixTarget[4] = { 1.f, 0.f, 0.f, 0.f };
	int32 TireSurfCurrent = 0;
	float TireSwitchDip = 1.f;
	float TireSampleTimer = 0.f;
	float TireSprayCooldown = 0.f;
	float SkidGainSmoothed = 0.f;
	float ExhaustPopCooldown = 0.f;
	float CollisionSfxCooldown = 0.f;
	float PropSfxCooldown = 0.f;
	float CrushSfxCooldown = 0.f;
	float SlabSfxCooldown = 0.f;
	float OpponentSfxCooldown = 0.f;
	// ── P80 污渍状态：DirtDust 蒙尘 0..1、DirtMud 泥渍 0..1、WaterStain 水渍 0..1；累计计时节流 10Hz 写入 MID；
	//    Applied* 为上次写入 MID 的值（变化 >0.004 才写），PrevDirtAirTime 用于检测落地扬尘/泥水飞溅 ──
	float DirtDust = 0.f;
	float DirtMud = 0.f;
	float WaterStain = 0.f;
	float DirtAccum = 0.f;
	float PrevDirtAirTime = 0.f;
	float AppliedDirtDust = -1.f;
	float AppliedDirtMud = -1.f;
	float AppliedWaterStain = -1.f;

	// Inputs
	// ── 键盘输入状态（油门/刹车/转向/手刹/氮气）；手柄模拟通道 PadThrottle..bPadBoost 由玩家控制器写入 ──
	float InThrottle = 0.f;
	float InBrake = 0.f;
	float InSteer = 0.f;
	bool bInHandbrake = false;
	bool bInBoost = false;
	// Gamepad channels (set by AFuelPlayerController)
	// ── 手柄模拟输入通道（玩家控制器每帧写入）──
	float PadThrottle = 0.f;
	float PadBrake = 0.f;
	float PadSteer = 0.f;
	bool bPadHandbrake = false;
	bool bPadBoost = false;

	// Rigid-body state (metres / seconds / radians)
	// ── 刚体状态（米/秒/弧度）：位置、线速度、风阻加速度、朝向四元数、角速度（世界系）、升沉速度 ──
	FVector PosM = FVector::ZeroVector;
	FVector VelM = FVector::ZeroVector;
	FVector WindAccelM = FVector::ZeroVector;
	FQuat RotQ = FQuat::Identity;
	FVector OmegaW = FVector::ZeroVector;
	float HeaveVel = 0.f;

	// ── 四轮状态：悬挂压缩量、轮速/角速度、接地标记、接触世界坐标、载荷 ──
	float WheelSusp[4] = { 0.43f, 0.43f, 0.43f, 0.43f };
	float WheelSpin[4] = { 0.f, 0.f, 0.f, 0.f };
	float WheelOmega[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bWheelContact[4] = { false, false, false, false };
	FVector WheelContactWorld[4];
	float WheelLoad[4] = { 0.f, 0.f, 0.f, 0.f };
	// Symmetric (zero-phase) terrain pre-filter state: effective contact height per wheel after smoothing the
	// high-frequency road chatter so rough stages cannot kick the chassis into wheelies / nose dives.
	// ── 对称（零相位）地形预滤波状态：各轮平滑后的有效接触高度，抑制高频路面抖动避免崎岖赛段把车弹成抬头/栽头 ──
	float WheelGroundFiltered[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bWheelGroundValid[4] = { false, false, false, false };
	// P50：轮胎垂直柔性（tire compliance）二阶跟随状态——滤波后的接地面高度（m）、变化速度（m/s）、是否有效
	float WheelTireZ[4] = { 0.f, 0.f, 0.f, 0.f };
	float WheelTireV[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bWheelTireValid[4] = { false, false, false, false };
	// P28: flat slab-rock jolt (metres added to the ground height under a wheel for a few physics steps).  Slab rocks
	// are never flattened or flung — driving over one kicks the suspension instead.
	// ── P28 片状岩石颠簸：压在轮下的地面高度在若干物理步内临时增加（米）——片状岩石不被碾平也不被撞飞，而是顶起悬挂 ──
	float SlabBump[4] = { 0.f, 0.f, 0.f, 0.f };
	// QA scripted input (AutoMode 6 / 7)
	// ── QA 脚本输入（AutoMode 6/7）：油门/刹车/转向/手刹/氮气覆盖值与激活标记 ──
	bool bScriptedDrive = false;
	float ScriptTh = 0.f, ScriptBr = 0.f, ScriptSt = 0.f;
	bool bScriptHb = false, bScriptBst = false;
	// ── 运行计数：接地轮数、滞空计时、怠速计时、氮气闲置、转向角（弧度）、镜头震动计时 ──
	int32 NumGrounded = 0;
	float AirborneTimer = 0.f;
	float IdleTime = 0.f;
	float BoostIdle = 0.f;
	float SteerAngleRad = 0.f;
	float CameraShakeTime = 0.f;
	// P1 tuning / progression / damage state
	// ── P1 调校/升级/车损状态：视野、转向灵敏度、驾驶辅助、引擎/轮胎/氮气升级等级 ──
	float TunedFOV = 82.f;
	float TunedSens = 1.f;
	bool bAssist = true;
	int32 UpgEngine = 0;
	int32 UpgTires = 0;
	int32 UpgNitro = 0;
	// P16 tuning / modular parts state
	// ── P16 调校状态：手动车库调校参数、空气动力套件选项、是否分件装配、车损 0..1、展厅时间 ──
	FVehicleTuning Tuning;
	int32 AeroPackOption = 0;
	bool bPartAssembled = false;
	// 根据当前调校悬挂参数计算并更新车身高度（BodyRoot 相对车轮的位置）──
	void UpdateBodyHeight();
	// P85：静态悬挂压缩量（米，mg/4K）与车身视觉高度（BodyRoot 相对 Actor 的 Z，cm：展厅=-Rest；行驶=补偿静态压缩+轮拱限位抬升）
	float ComputeStaticSagM() const;
	float ComputeBodyRootZCm() const;
	float Damage = 0.f;
	float ShowroomTime = 0.f;
	FVector SmoothedCamPos = FVector::ZeroVector;
	FVector SmoothedCamTarget = FVector::ZeroVector;
	bool bHasCamState = false;
	// 平滑后的车身俯仰（外观/镜头用）──
	float BodyPitchSmoothed = 0.f;

	// ── P49：后轮挡泥板软体状态（每片 6 列 × 9 行 = 54 粒子，两片共 108；Verlet 位置为组件/BodyRoot 局部坐标 cm）──
	static constexpr int32 MudNX = 5;                               // 横向分段（6 列）
	static constexpr int32 MudNY = 8;                               // 纵向分段（9 行）
	static constexpr int32 MudRow = MudNX + 1;                      // 每行顶点数
	static constexpr int32 MudPerFlap = MudRow * (MudNY + 1);       // 每片顶点数 54
	static constexpr int32 MudTotal = MudPerFlap * 2;               // 两片共 108
	float MudWidthCm = 44.f;      // 挡泥板宽（胎宽 + 8cm）
	float MudHeightCm = 35.f;     // 挡泥板高（后轴上方挂点 → 下缘）
	float MudMountX = -210.f;     // 顶部固定行 X（BodyRoot 局部，cm；后轴后方）
	float MudMountZ = -4.f;       // 顶部固定行 Z（BodyRoot 局部，cm；后轮中心平面为 0）
	float MudCenterY = 92.f;      // 左右挡泥板中心 ±Y（半轮距 cm）
	float MudSimTime = 0.f;
	float MudLogTimer = 0.f;
	bool bMudflapsBuilt = false;
	FVector MudLastPinCenter = FVector::ZeroVector;   // 上一帧挂点中心世界坐标（差分车体速度，并检测瞬移复位）
	bool bMudHasLastPin = false;
	FVector MudBodyVel = FVector::ZeroVector;         // 车体（挂点中心）世界速度 cm/s（逐帧差分）
	FVector MudBodyAcc = FVector::ZeroVector;         // 车体世界加速度 cm/s²（低通平滑，局部系惯性力 -a）
	FVector MudOmegaL = FVector::ZeroVector;          // 车体角速度（组件局部系 rad/s）
	FQuat MudLastQ = FQuat::Identity;                 // 上一帧组件姿态（差分角速度）
	TArray<FVector> MudPos;                               // 粒子当前位置（组件局部系 cm）
	TArray<FVector> MudPrev;                              // 上一子步位置（Verlet，组件局部系）
	TArray<FVector> MudVerts;                             // 写回网格的局部坐标（= MudPos）
	TArray<FVector> MudNormals;
	TArray<FVector2D> MudUVs;
	TArray<FLinearColor> MudColors;                       // R = 泥沙脏污量（上净下脏）
	TArray<FProcMeshTangent> MudTangents;
	TArray<int32> MudTris;
};