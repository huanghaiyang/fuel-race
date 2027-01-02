// ============================================================================
// 文件：FuelWorld.h
// 所属模块：世界（World，全局场景服务）
// 文件职责：
//   定义 AFuelWorld —— 整个游戏共享的“世界服务”Actor，负责：
//   1. 光照 / 天空 / 雾 / 后处理 / 体积云 / 星空 / 日月与晕影 / 热浪 / 风场 MPC；
//   2. 24 小时昼夜循环（太阳/月亮轨迹、时段外观、时间流速倍率）与 4 小时天气日程；
//   3. 天气表现与粒子（雨/雪/沙尘/尘烟/信号弹/车轮尘烟拖尾/车轮砂石抛射/屏幕沙粒）；
//   4. 沙暴引擎组件 FUELSandstormComponent 的驱动与诊断；
//   5. 道具生成与材质工厂（SpawnProp / SpawnPropAt / ApplyPalette / GetXxxMID）与建筑 PBR 材质；
//   6. 解析式场景碰撞注册表（实心碰撞体 + 可撞飞小道具 + 可碾压植被碎石 + 可撞断的流式树木 + 被碾飞的碎石）；
//   7. P5 分步构建：RunBuildStep(0..11) 逐帧推进加载条；以及西奈地图对外门面接口。
// 与之协作的文件：
//   - 地图内容：FuelSinaiMap.* （AFuelSinaiMap：西奈 40km 地图）与 FuelPrimeMap.*（主世界 Prime Ridge）；
//   - 实现拆分：FuelWorld.cpp（生命周期/构建入口/API 转发）、FuelWorldMaterials.cpp（材质与道具生成）、
//     FuelWorldAtmosphere.cpp（光照/昼夜/天气/云/风）、FuelWorldCollision.cpp（碰撞与碾压）、
//     FuelWorldParticles.cpp（粒子池与车轮烟尘）、FuelWorldWheelSpray.cpp（砂石/沙粒抛射池）、
//     FuelWorldScreenSand.cpp（沙暴吹打屏幕）、FuelWorldTreeKnock.cpp（树木撞断与碎石飞溅）。
// 说明：AFuelSinaiMap 与 AFuelPrimeMap 是友元类，可以直接访问本类的道具生成/材质工厂等内部接口。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "FuelWorld.generated.h"

class AFuelSinaiMap;
class AFuelPrimeMap;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UVolumetricCloudComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class USoundBase;
class UAudioComponent;
class UFuelSandstormComponent;
class AFuelVehicle;

/**
 * AFuelWorld — shared world services for the whole game:
 *   lighting / sky / fog / post-process, weather + particles + puff pools, the sandstorm engine, the prop
 *   material factory (SpawnProp / SpawnPropAt / ApplyPalette) and the analytic scene-collision registry
 *   (solid colliders + knockable small props).
 * Map-specific content lives in its own actor / file:
 *   - AFuelSinaiMap  (FuelSinaiMap.h/.cpp)  : Sinai desert rally, Event 0 (terrain, sea, road, overlays, props, QA grid)
 *   - AFuelPrimeMap  (FuelPrimeMap.h/.cpp)  : Prime Ridge hub + Storm / Whiteout circuit maps (terrain, ribbons, props, caches, scatter)
 * This actor only spawns them, forwards the small public API surface and provides the shared services.
 */
UCLASS()
// ============================================================================
// AFuelWorld —— 全局世界服务 Actor（完整职责见文件头注释）
//   本 Actor 只负责共享服务与对外门面：具体地图内容（地形/海面/道路/贴花/摆件）由 SinaiMap 与
//   PrimeMap 两个子 Actor 各自管理；Tick 中按顺序驱动碰撞、粒子、天气、昼夜、沙暴与树木/碎石物理。
// ============================================================================
class FUELRACE_API AFuelWorld : public AActor
{
	GENERATED_BODY()

	friend class AFuelSinaiMap;
	friend class AFuelPrimeMap;

public:
	AFuelWorld();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	// P71-2: 退出赛事销毁场景时的世界清场（停音频/复位 MPC/销毁独立地图 Actor 与沙暴引擎/清空粒子池与碰撞注册表/解引用 MID）；
	//   半构建状态（RunBuildStep 未跑完）与重复调用均安全，不崩、不泄漏野指针 ──
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// 一次性同步构建整个世界（非分步模式；编辑器/旧流程用）。分步模式见 RunBuildStep
	void BuildWorld();

	// ---- P5 staged world build (deferred loading) ------------------------------------------------------------
	// The interactive boot spawns this actor only when the player commits to play and then drives the build from
	// the loading screen: RunBuildStep(0) .. RunBuildStep(NumBuildSteps()-1), one per frame, so the loading bar
	// advances between the heavy phases. bManualBuild must be set (via SpawnActorDeferred) before BeginPlay.
	// P5 手动构建开关：须在 BeginPlay 之前通过 SpawnActorDeferred 设为 true，BeginPlay 不会自动构建，
	// 由加载界面逐帧调用 RunBuildStep(0..NumBuildSteps()-1) 推进；交互式启动只在玩家确认开赛后才生成本 Actor
	bool bManualBuild = false;
	/** True once the final build step ran (lighting / weather / particles / sandstorm alive); Tick guards on it. */
	// 最终构建步完成（光照/天气/粒子/沙暴已就绪）后为 true；Tick 以此作为守卫
	bool IsWorldBuilt() const { return bWeatherBuilt; }
	/** Number of incremental build steps (heavy phases are split: prime terrain / prime props / lighting / sinai ...). */
	// 分步构建总步数（固定 12 步）；BuildStepName 返回某步在加载界面显示的中文/英文说明；RunBuildStep 同步执行一步（阻塞，重步骤可能耗时数秒）
	static int32 NumBuildSteps() { return 12; }
	/** Human-readable caption for step (shown on the loading screen). */
	static const TCHAR* BuildStepName(int32 Step);
	/** Runs build step Step (0-based, once each, in ascending order). Blocking: heavy steps can take seconds. */
	void RunBuildStep(int32 Step);
	// 设置目标天气（Clear/Sandstorm/Thunder/Blizzard）并过渡过去；bInstant=true 跳过渐变立即生效
	void SetWeather(EFuelWeather InWeather, bool bInstant);
	/** P16 pre-event environment override: cloud coverage bias (-0.4..+0.5), wind multiplier (0.5..1.5) and tornado mode
	 *  (0 OFF / 1 STANDARD / 2 STRONG). Persists across later SetWeather calls (the bias is re-applied to the target). */
	// P16 赛前环境覆盖：云量偏移（-0.4..+0.5）、风力倍率（0.5..1.5）、龙卷风模式（0 关/1 标准/2 强）。
	// 设置后会持续保留（后续 SetWeather 时云量偏移仍会重新叠加到目标参数上）
	void SetEnvOverride(float InCloudBias, float InWindScale, int32 InTornadoMode);
	// 小地图/路线显示：ShowRoute 切换当前显示的赛事路线；SetCheckpointMarker 显示/隐藏指定赛事控制点的检查点标记；
	// SetCachesVisible / CollectCache / SetCacheCollectedMask 控制自由探索燃料缓存可见性与已收集状态；GetCachePositions/GetCachePosition 查询缓存位置
	void ShowRoute(int32 EventIdx);
	void SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible);
	void SetCachesVisible(bool bVisible);
	void CollectCache(int32 Index);
	void SetCacheCollectedMask(int32 Mask);
	const TArray<FVector>& GetCachePositions() const;
	// 天气/状态只读访问器：当前目标天气、当前抓地系数、大灯系数、当前风向风速（cm/s，XY）、当前雾浓度、当前路线视图索引
	FVector GetCachePosition(int32 Index) const;

	EFuelWeather GetWeather() const { return TargetWeather; }
	float GetWeatherGrip() const { return CurGrip; }
	float GetHeadlightFactor() const { return CurHeadlightFactor; }
	FVector GetWindVectorCm() const { return FVector(CurWindX, CurWindY, 0.f); }
	float GetFogDensityNow() const { return CurFogDensity; }
	// P80：当前降雨量 0..1 / 全模型湿润度 0..1 / 沙暴扬沙强度 0..1（Vehicle 污渍系统与风沙/雨滴击打车身音效读取）
	float GetRainAmount() const { return RainAmount; }
	float GetWetness() const { return Wetness; }
	float GetSandstormIntensity() const { return FMath::Clamp(ScreenSandAlpha, 0.f, 1.f); }
	int32 GetActiveRouteView() const { return ActiveRouteView; }

	// P76-2：每帧多处的车辆遍历统一走缓存（0.5s 刷新一次），避免每帧多次 TActorIterator 全场景扫描；
	// 失效的 weak 指针由调用方用 Get() 判空跳过。
	const TArray<TWeakObjectPtr<AFuelVehicle>>& GetCachedVehicles(float Dt);
	AFuelVehicle* GetCachedPlayerVehicle(float Dt);

	// ---- Dynamic 24h day/night cycle + weather timetable (reference design: UE Day Sequence + Simple Day/Night Cycle:
	// a 24h clock drives an astronomical sun/moon trajectory; sun elevation picks the look (night / twilight / golden /
	// day) and a deterministic 4-hour weather schedule blends clear / sandstorm / thunder through the existing weather rig).
	float GetTimeOfDayHours() const { return TimeOfDayHours; }
	// 把当前 24 小时制时间格式化为显示字符串（"HH:MM"）
	FString GetTimeString() const;
	/** Jump the 24h clock (hours in [0,24)); re-syncs the 4-hour weather slot so manual/event weather is kept to its boundary. */
	// 直接跳到指定时刻（0..24）；会重新同步 4 小时天气槽，保持手动/赛事天气在其时段边界内
	void SetTimeOfDayHours(float Hours);
	/** Real minutes for a full 24h cycle (default 24 → 1 real second = 1 game minute; QA: -DayMinutes=). */
	// 现实时间多少分钟走完 24 小时（默认 24 分钟 → 现实 1 秒 = 游戏 1 分钟；QA 可用 -DayMinutes= 覆盖）；范围 0.5..600
	void SetDayMinutes(float InMinutes) { DayMinutes = FMath::Clamp(InMinutes, 0.5f, 600.f); }
	/** P28 (user: "环境菜单支持调整时间流速"): day-cycle speed multiplier. 0 freezes the clock, 1 = normal 24 min day. */
	// P28 环境菜单“时间流速”倍率：0 冻结时钟，1 = 正常（24 分钟一天），最大 32 倍；GetEnvTimeScale 读取
	void SetEnvTimeScale(float Scale) { EnvTimeScale = FMath::Clamp(Scale, 0.f, 32.f); }
	float GetEnvTimeScale() const { return EnvTimeScale; }
	// 是否启用 4 小时自动天气日程（默认开启）；IsDynamicWeatherEnabled 读取；SetDayMinutes/SetTimeOfDayHours 配合使用
	void SetDynamicWeatherEnabled(bool bEnable) { bDynamicWeather = bEnable; }
	bool IsDynamicWeatherEnabled() const { return bDynamicWeather; }
	// P75：暂停菜单期间冻结整个世界模拟（昼夜时钟/自动天气/雨雪沙暴/粒子尘效/车辙流式/环境音），恢复时原样继续
	void SetSimulationPaused(bool bPaused);
	bool IsSimulationPaused() const { return bSimPaused; }
	float GetSunElevationDeg() const { return SunElevationDeg; }
	// 天体方向与光照只读量：太阳高度角（度，夜间为负）、太阳方向（地→日单位向量）、月亮方向、当前太阳颜色
	FVector GetSunDirection() const { return SunDir; }
	FVector GetMoonDirection() const { return MoonDir; }
	FLinearColor GetCurrentSunColor() const { return CurSunColor; }
	// P4 atmosphere depth layering + desert heat shimmer (0 at night / storms, ~1 at hot noon)
	// P4 大气纵深与沙漠热浪：热浪强度（夜间/风暴为 0，正午最热约 1）、远景空气透视倍率、第二层（远距离悬浮霾）雾浓度
	float GetHeatHazeStrength() const { return CurHeatHazeStrength; }
	float GetAerialPerspectiveScale() const { return CurAerialFinal; }
	float GetSecondFogDensity() const { return CurSecondFogFinal; }

	// ── P35：FPuff（尘烟/信号弹共用粒子结构）上移到公有区，供下方 SpawnDustPuff 返回其指针 ──
	// 通用烟雾粒子（尘烟/信号弹共用池元素）：位置、速度、年龄/寿命、起止尺寸、是否激活
	struct FPuff
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.f;
		float StartSize = 100.f;
		float EndSize = 300.f;
		bool bActive = false;
		// ── P34：伪体积翻滚尘团（仅尘烟池使用；信号弹池保持默认值=不旋转/正球）──
		FQuat Rot = FQuat::Identity;                 // 当前翻滚姿态（随机初始朝向 + 慢速自转）
		FVector SpinAxis = FVector::UpVector;        // 自转轴（世界空间，单位向量）
		float SpinRate = 0.f;                        // 自转角速度 rad/s
		FVector Aspect = FVector::OneVector;         // 三轴椭球比例（打破千篇一律的正球轮廓）
		float Seed = 0.f;                            // 随机种子（湍流摆动相位）
		FVector Carry = FVector::ZeroVector;         // 气流携带速度（继承车速的尾流分量，缓慢衰减，让尘云跟着车尾翻卷而不是立刻被甩在身后）
		// ── P35 分层贴地翻滚尘云（仅尘烟池使用；信号弹池保持默认值）──
		//   目标：底层贴地浓密尘墙（暗）→ 中层沿轨道翻卷（暖）→ 顶层受光絮团（亮），三层一起卷动流动
		FVector RollC = FVector::ZeroVector;         // 卷动轨道中心（由 Carry+Drift 携带移动）
		FVector RollB = FVector::ForwardVector;      // 轨道平面水平基向量（车后抛方向，单位向量）
		float RollR = 0.f;                           // 轨道半径 cm（随年龄扩张）
		float RollPhase = 0.f;                       // 当前轨道相位 rad（位置 = RollC + (cosφ·RollB + sinφ·Up)·R）
		float RollW = 0.f;                           // 卷动角速度 rad/s（带符号：正=贴地→后→上→前 的浪卷方向）
		FVector Drift = FVector::ZeroVector;         // 贴地横向铺展速度 cm/s（底层尘墙向两侧/后方弥漫，指数衰减）
		float Buoy = 1.f;                            // 浮力与上升上限系数（底层 0.10 / 中层 0.35 / 顶层 1.0）
		float UpCap = 320.f;                         // 无风时上升速度上限 cm/s（底层 55 贴地 / 中层 0 / 顶层 560 高扬受光）
		float LitBias = 0.f;                         // 自定义数据 0：明暗偏移（写入 0.5+LitBias；核心暗、云顶亮）
		float OpK = 1.f;                             // 自定义数据 1：不透明度倍率（底层厚 1.28、顶层薄 0.72）
		uint8 bRoll = 0;                             // 1 = 走“轨道卷动”运动（中层翻卷团），0 = 自由弹道+漂移
		// ── P35c 地形高度缓存（每帧对 4000+ 烟团调用 HeightCm 太贵：移动超过 150cm 才重采样）──
		FVector GRef = FVector(1e9f, 1e9f, 0.f);     // 上次采样地形高度的参考位置（XY）
		float GZ = 0.f;                              // 参考位置处的地形高度 cm
		// ── P36 气动惯性（仅尘烟池）：颗粒相对空气的速度以 τ=FlowTau 弛豫到当地气流 u（Stokes 曳力线性化）
		//   dv/dt = (u − v)/τ + 浮力；u = 风 + 尾流 Carry + Lamb-Oseen 涡街 + 无散度 Curl 湍流 ──
		float FlowTau = 0.34f;                       // 弛豫时间常数 s（底层 0.42 重尘团 / 中层 0.30 / 顶层 0.52 轻絮团）
		// ── P37 逆光透光絮边强度（写入 CustomData[2]）：底层 0.35（贴地暗核几乎不透光）/ 中层 0.80 / 顶层 1.25（逆光金边最亮）──
		float RimK = 1.f;
	};
	// ── P36 流体力学：车轮后方脱落的横向涡管（Lamb-Oseen 涡街）──
	//   车在近地面前进时，车轮/车身底部不断脱落横向涡丝（涡轴≈车右向）；正环量 Γ 让：
	//   贴地处气流向后（把尘墙沿地面拖走）→ 后缘气流上升（把尘卷起）→ 顶部气流向前（把卷起的尘推回车尾）
	//   → 从侧面看就是参考图里那种从车轮向后的“滚滚向前翻卷”的尘浪。涡核随粘性扩散扩张 r_c(t)=r_c0·(1+0.85t/Life)，
	//   环量按能量耗散指数衰减 Γ(t)=Γ0·e^{−t/0.95}。尘团不自带轨道，只被涡量场 + 湍流 + 曳力带着走。
	struct FVortexEddy
	{
		FVector C = FVector::ZeroVector;       // 涡核中心（世界 cm）
		FVector Axis = FVector::RightVector;   // 涡轴（单位向量；≈车右向，涡丝横在车后）
		float Gamma = 0.f;                     // 环量 Γ（cm²/s）
		float CoreR = 60.f;                    // 当前涡核半径 r_c（cm）
		float CoreR0 = 60.f;                   // 初始涡核半径
		float Age = 0.f;                       // 年龄 s
		float Life = 1.8f;                     // 寿命 s
		FVector Carry = FVector::ZeroVector;   // 涡核随尾流/风漂移的速度 cm/s（指数衰减）
		uint8 bActive = 0;                     // 1 = 槽位占用
	};
	// ── P47 雨天视觉：雨丝（相机朝向拉长条带）/ 溅水花 / 竖直尘幕（DustVeil）粒子结构 ──
	struct FRainStreak
	{
		FVector Pos = FVector::ZeroVector;
		float Seed = 0.f;
		float Speed = 1800.f;      // 下落速度 cm/s
		float LenK = 1.f;          // 长度倍率
		float Wid = 2.4f;          // 条带宽度 cm
		float Drift = 0.f;         // 风向斜率附加扰动
	};
	struct FRainSplash
	{
		FVector Pos = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.34f;
		float Seed = 0.f;
		float Size = 24.f;
		bool bActive = false;
	};
	// P47 尘幕（贴地竖直尘帘）：底部固定贴地、底宽顶窄；速度含尾流携带/后抛/外溅，指数曳力衰减
	struct FDustVeil
	{
		FVector Pos = FVector::ZeroVector;     // 底边中心（世界 cm，贴地）
		FVector Vel = FVector::ZeroVector;     // cm/s
		FVector Carry = FVector::ZeroVector;   // 尾流携带分量（指数衰减）
		float Age = 0.f;
		float Life = 1.1f;
		float Seed = 0.f;
		float W0 = 90.f, H0 = 70.f;            // 出生尺寸 cm
		float W1 = 220.f, H1 = 160.f;          // 死亡尺寸 cm
		float OpK = 1.f;                       // 不透明度倍率
		float DriftK = 1.f;                    // 漂移/外扩强度
		bool bActive = false;
	};
	// 粒子池接口：生成一团尘土烟（DustPool，返回该烟团指针供调用方写入分层/卷动参数，P35）、一团信号弹烟雾（FlarePool，带发光）、一次尘土爆发（SpawnBurst 多个尘烟）
	FPuff* SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm, const FVector& Carry = FVector::ZeroVector);
	void SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm);
	// 在 Pos 处一次性生成 Count 个尘烟粒子（尺寸按 Scale 缩放），用于撞击/落地/爆发效果
	void SpawnBurst(const FVector& Pos, int32 Count, float Scale);
	// P19 wheel roostertail: launch one ballistic gravel chunk / one motion-blurred sand grain from a grounded rear
	// wheel (called by the pooled wheel-dust emitter in FuelWorldParticles.cpp; pools live in FuelWorldWheelSpray.cpp).
	// P19 车轮抛射（“roostertail”）：从接地后轮发射一颗弹道砾石（EmitWheelGrit）或一颗带运动模糊的沙粒（EmitWheelGrain）；
	// 参数：车辆、轮索引（0..3）、强度、尺寸倍率、车速系数、打滑系数。由 FuelWorldParticles.cpp 的轮尘发射器调用
	void EmitWheelGrit(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF);
	void EmitWheelGrain(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF);
	// 设置信号弹（Flare）位置列表：Tick 会沿这些位置生成带上升/横向漂移的发光烟雾粒子。P56 起检查点烟雾柱已取消，当前无调用方传入位置（保留接口备用）
	void SetFlarePositions(const TArray<FVector>& Positions);
	// P56：当前是否有激活的信号弹喷烟点（QA 巡检用；检查点烟雾取消后应恒为 false）
	bool IsFlareActive() const;
	/** Sandstorm engine diagnostics (QA): log the current particle / drift / timing metrics line. */
	// 沙暴引擎诊断：把当前粒子数/漂移/耗时等指标写入日志（Tag 为标记）；GetSandstormDiag 返回诊断摘要串
	void LogSandstormMetrics(const FString& Tag) const;
	FString GetSandstormDiag() const;

	// Sinai map facade (AFuelSinaiMap owns the implementation):
	// World-cm point on the Sinai stage centreline at Fraction (0..1) of that stage's length, on the carved terrain.
	// 西奈地图门面：返回第 Stage 赛段中心线上 Fraction（0..1）处的世界厘米坐标（贴合地形），OutDir 可选输出切向
	FVector SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir = nullptr) const;
	// Dev-only QA grid matrix (100 m cells A1..S20) visibility toggle; no-op in Shipping builds.
	// 开发用 QA 网格（100m 格子 A1..S20）显示开关；Shipping 构建中为空操作（no-op）。IsDevGridVisible 读取状态
	void SetDevGridVisible(bool bVisible);
	bool IsDevGridVisible() const;
	// Length of Sinai sampler stage K (ctrl GateControl[K-1] -> GateControl[K]); stage 0 = SS1 ... stage 9 = SS10. Metres.
	// 西奈某赛段（0=SS1..9=SS10）的长度（米）
	float SinaiStageLengthM(int32 Stage) const;

	// ---------------------------------------------------------------------------------------------------------
	// Scene collision (vehicle body vs static world + knockable small props)
	// ---------------------------------------------------------------------------------------------------------
	// ============================================================================
	// 一次碰撞求解的结果（ResolveVehicleCollisions 返回）
	//   ImpactMps 本步最强法向撞击速度（m/s）；bStaticHit 撞到实心碰撞体（墙/门架/建筑/崖壁/树）；
	//   bPropKnocked 撞飞了可撞飞小道具；HitCol 撞到的实心碰撞体下标（-1 无），
	//   HitCenterCm / HitRadiusCm / HitZMinCm / HitZMaxCm 该碰撞体中心/半径/高度范围（QA 命中日志用）。
	// ============================================================================
	struct FFuelVehicleHit
	{
		float ImpactMps = 0.f;      // strongest normal impact speed resolved this step
		bool bStaticHit = false;    // pushed back by a solid collider (wall, gantry leg, building, cliff, tree...)
		bool bPropKnocked = false;  // a small knockable prop was sent flying
		// P25 QA (read by the player-only hit log in AFuelVehicle::UpdatePhysics): what solid collider was hit.
		int32 HitCol = -1;
		FVector HitCenterCm = FVector::ZeroVector;
		float HitRadiusCm = 0.f;
		float HitZMinCm = 0.f;
		float HitZMaxCm = 0.f;
	};

	/** Resolve the vehicle body against every registered scene collider. The body is modelled as three circles
	 *  along the chassis (front / centre / rear). Solid colliders push the car out and reflect its velocity;
	 *  knockable small props (barriers, markers, flag poles, tire stacks, roadside boards, small containers) are
	 *  launched away and stop blocking the car. PosM / VelM / OmegaW use the vehicle's units (m, m/s, rad/s). */
	// ----------------------------------------------------------------------------
	// 函数：ResolveVehicleCollisions
	// 作用：把车体与所有已注册的场景碰撞体做碰撞求解。车体简化为沿底盘纵向排列的 3 个圆（前/中/后）。
	//   实心碰撞体：把车推出去并反射速度（法向速度衰减）；可撞飞小道具（路障、路标、旗杆、轮胎堆、路边广告牌、
	//   小容器等）：直接击飞并停止阻挡车辆。
	// 参数：PosM/VelM/OmegaW —— 车辆位置(m)/速度(m/s)/角速度(rad/s)（世界系，原地修改）；
	//   RotQ 车辆朝向四元数；HalfWidthM 半宽；FrontM/RearM 前/后圆相对质心距离；MassKg 质量；
	//   HullLocalCm —— P75 可选：车辆本地 XY 低多边形凸包（cm，CCW），非空时用轮廓多边形替代旧 3 圆近似。
	// 返回：FFuelVehicleHit 本步碰撞摘要。
	// ----------------------------------------------------------------------------
	FFuelVehicleHit ResolveVehicleCollisions(FVector& PosM, FVector& VelM, FVector& OmegaW, const FQuat& RotQ,
		float HalfWidthM, float FrontM, float RearM, float MassKg, const TArray<FVector2D>* HullLocalCm = nullptr);

	/** Integrate every knocked prop (gravity, tumbling, ground bounce, friction). Called from Tick. */
	// 推进所有被撞飞道具的运动（重力、翻滚、落地反弹、摩擦停止），由 Tick 每帧调用；ResetKnockables 复位所有可撞飞物到静止姿态并重新启用碰撞
	void UpdateKnockables(float Dt);
	/** Restore every knockable prop to its rest pose and re-arm its collider (new event / free ride / reset). */
	void ResetKnockables();
	// 只读统计：碰撞体总数、可撞飞物总数、已撞飞数量（CountKnockedProps）
	int32 GetColliderCount() const { return Colliders.Num(); }
	int32 GetKnockableCount() const { return Knockables.Num(); }
	int32 CountKnockedProps() const;
	// QA：把 FromCm 半径 RadiusCm 内的已启用碰撞体打印到日志
	void LogCollidersNear(const FVector& FromCm, float RadiusCm) const;
	/** QA: scans every enabled collider against the Event-0 (Sinai) racing line and logs those that intrude into the
	 *  drivable lane (road half width + vehicle half width). Used to find static colliders that block the route. */
	// QA：扫描所有已启用碰撞体与 Event 0（西奈拉力）赛车线的距离，打印侵入可行驶车道（路面半宽+车半宽）内的静态碰撞体，用于排查挡路物
	void LogRouteClearance(float RoadHalfWidthM, float VehicleHalfWidthM) const;
	/** Centre (cm) + current transform (cm) of the nearest knockable prop, for QA scripting. */
	// QA 脚本用：取距 FromCm 最近（MaxDistCm 内）的可撞飞道具的中心（cm）与当前朝向；找不到返回 false
	bool GetNearestKnockableInfo(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, FQuat& OutRot) const;

	// ---------------------------------------------------------------------------------------------------------
	// P97 AI 自主避障：轻量障碍查询。返回 [ZMinCm, ZMaxCm] 高度带内、水平距离 ≤ MaxDistCm 的已启用实心碰撞体
	// （不返回可碾压批次；圆形障碍 bRound=true 时 HalfX=半径，OBB 时 HalfX/HalfY/YawRad 为世界 XY 朝向半尺寸）。
	// ---------------------------------------------------------------------------------------------------------
	struct FFuelObstacleInfo
	{
		FVector2D Center = FVector2D::ZeroVector; // world XY (cm)
		float HalfX = 0.f;                        // cm (radius when bRound)
		float HalfY = 0.f;                        // cm
		float YawRad = 0.f;
		bool bRound = true;
	};
	int32 GatherNearbyObstacles(const FVector& CenterCm, float MaxDistCm, float ZMinCm, float ZMaxCm, TArray<FFuelObstacleInfo>& Out) const;

	// ---------------------------------------------------------------------------------------------------------
	// P24: dynamic scatter collision.  The scenery streamer (AFuelSinaiMap) creates / destroys scatter cells around the
	// camera at run time ("物体改为动态生成"), so both registries are incremental: solid colliders live in a slot pool
	// inside Colliders (free list, bEnabled toggled on release) and crushables are keyed per streamed cell batch
	// inside a hashed 12 m grid.  These do NOT block the car: grass tufts, gravel, low scrub and small rocks get
	// flattened into the sand by the chassis footprint (with a puff of dust), so off-road feels physical.
	// ---------------------------------------------------------------------------------------------------------
	/** Reserve a round solid collider slot (pooled inside Colliders). Returns the slot index for ReleaseDynamicColliders.
	 *  TreeKnockIdx >= 0 links the slot to a streamed scatter tree that can be uprooted by a hard hit (P26). */
	// ----------------------------------------------------------------------------
	// P24 动态散布碰撞（随流式散布 cell 创建/销毁）：以下接口均为增量式注册/注销。
	//   AcquireDynamicRoundCollider：从 Colliders 的空闲槽池里申请一个圆形实心碰撞体槽位，返回槽位下标；
	//     TreeKnockIdx >= 0 时把该碰撞体关联到一棵可被撞断的流式树（见 RegisterScatterTree）。
	//   ReleaseDynamicColliders：停用并回收一组槽位（散布 cell 卸载时调用）。
	// ----------------------------------------------------------------------------
	int32 AcquireDynamicRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 TreeKnockIdx = -1);
	/** Disable + recycle the given collider slots (a streamed scatter cell being unloaded). */
	void ReleaseDynamicColliders(const TArray<int32>& Slots);
	/** Register one HISM instance batch as crushable. RadiusFactor scales the mesh XY bounds into the touch radius.
	 *  bFlingable: pebble / gravel batches — when the car is cornering these get kicked sideways instead of flattened.
	 *  P28: InstanceBase = index of the first instance of this batch inside the HISM (streamed cells append to a
	 *  pooled slot, so the batch no longer starts at instance 0); bAffectsSuspension: flat slab rocks are neither
	 *  flattened nor flung — they jolt the suspension instead (ResolveCrushables reports their touch points). */
	// ----------------------------------------------------------------------------
	// 函数：RegisterISMCrushableBatch
	// 作用：把一个 HISM 实例批次注册为“可碾压物”（草、碎石、低矮灌木、小石头等），返回批次 ID。
	// 参数：ISM 所属植被/杂物组件；Xf 该批实例的静息变换；RadiusFactor 网格 XY 包围盒 → 触碰半径的系数；
	//   FlattenZScale 碾平后的 Z 缩放；bFlingable 是否为可被“碾飞”的碎石/砾石类（转弯时侧向踢飞而不是压扁）；
	//   InstanceBase 该批在 HISM 中的首个实例下标（流式 cell 追加到共享池时不再从 0 开始）；
	//   bAffectsSuspension 片状岩板：既不压扁也不飞，而是冲击悬挂（ResolveCrushables 通过 OutSlabHits 报告触点）。
	// ----------------------------------------------------------------------------
	int32 RegisterISMCrushableBatch(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float RadiusFactor, float FlattenZScale, bool bFlingable = false, int32 InstanceBase = 0, bool bAffectsSuspension = false, const TArray<int32>* SubIdx = nullptr);
	/** Unregister a batch and free every grid entry it owns (a streamed scatter cell being unloaded). */
	// 注销可碾压批次并释放它占用的全部 12m 哈希网格条目（流式散布 cell 卸载时调用）
	void UnregisterCrushableBatch(int32 BatchId);
	/** Flatten / flick every uncrushed instance touched by the three chassis circles this physics step. Returns the count.
	 *  Slab batches (bAffectsSuspension) append their touch point to OutSlabHits (if given) instead. */
	// ----------------------------------------------------------------------------
	// 函数：ResolveCrushables
	// 作用：本物理步内把车体三个圆（前/中/后）碰到的尚未碾压的实例逐个压扁（Z 缩到 FlattenZScale）或踢飞（bFlingable 且正在转弯）；
	//   返回本步处理的实例数量。片状岩板批次则把触点追加到 OutSlabHits（非空时），供悬挂产生冲击。
	// 参数补充：LateralSlipMps 车辆横向滑移速度；YawRateRad 偏航角速度（用于决定踢飞方向与强度）。
	// ----------------------------------------------------------------------------
	int32 ResolveCrushables(const FVector& PosM, const FVector& Fwd2D, float HalfWidthM, float FrontM, float RearM, float LateralSlipMps = 0.f, float YawRateRad = 0.f, TArray<FVector>* OutSlabHits = nullptr);

	// ---- P26: uprootable streamed trees + flicked pebbles ----------------------------------------------------
	/** Register the rest pose of one streamed tree instance. Returns the tree index stored on its collider. */
	// P26 可撞断流式树：RegisterScatterTree 记录一棵树的静息姿态并返回树索引（存在对应碰撞体槽上）；
	// 车辆撞到树碰撞体时由 TryKnockTree 判断冲击是否足够大——足够则连根拔起（绕树根倾倒、沿撞击方向飞出、弹一次、躺平）
	int32 RegisterScatterTree(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& Xf, float HeightCm);
	/** Called by the collision resolver when the car hits a tree collider: uproots it if the impact is hard enough. */
	bool TryKnockTree(int32 TreeIdx, const FVector& Normal, float ImpactMps, const FVector& VehicleVelCmS, const FVector& HitPosCm);
	/** Integrate uprooted trees: topple about the trunk base, fly with the hit velocity, bounce once, settle. */
	// 推进所有被撞断树木的物理（绕树根倾倒、平动飞行、一次落地反弹、最终躺稳），由 Tick 调用
	void UpdateTreeKnocks(float Dt);
	// 把一颗可碾压的碎石/砾石实例从静息姿态弹出（设置初始速度、旋转轴与角速度），加入 FlyingRocks 列表；UpdateFlyingRocks 每帧推进它们的抛体运动
	void FlingCrushableRock(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& RestXf, float RadiusCm, float HalfHeightCm, const FVector& Vel, const FVector& AngAxis, float AngSpeed);
	void UpdateFlyingRocks(float Dt);
	// P43 QA：查找距 FromCm 最近（水平距离 ≤ MaxDistCm）且仍直立的可撞断“树/木质物”碰撞体，返回 Colliders 下标（找不到返回 -1）
	int32 FindNearestTreeCollider(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, float& OutRadiusCm, float& OutZMinCm, float& OutZMaxCm) const;
	// P43 QA：统计当前已登记的可撞断记录数（含已躺稳残骸）与其中可撞倒（未倒、ISM 有效）的数量
	void GetTreeKnockStats(int32& OutTotal, int32& OutStanding, int32& OutActive, int32& OutSettled) const;
	// 延迟释放的树碰撞体槽位列表（避免在碰撞求解过程中直接回收槽位，Tick 末统一处理）
	TArray<int32> DeferredTreeFree;
	int32 GetCrushableCount() const { return CrushableItemCount; }
	// P91 QA：调试用西奈地图访问器（oasis 巡游读取已生成池塘坐标）
	AFuelSinaiMap* GetSinaiMapQA() const { return SinaiMap; }

protected:
	// ──【组件】根组件；SinaiMap 西奈地图子 Actor；PrimeMap 主世界（Prime Ridge）子 Actor ──
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	// Maps (each map owns its meshes / materials / runtime state in its own class + file).
	UPROPERTY() TObjectPtr<AFuelSinaiMap> SinaiMap;
	UPROPERTY() TObjectPtr<AFuelPrimeMap> PrimeMap;

	// Shared prop material factory (used by both maps through SpawnPropAt / ApplyPalette).
	// 共享道具材质母版（路牌/岩石/霓虹等调色板材质，两个地图通过 SpawnPropAt/ApplyPalette 共用）
	UPROPERTY() TObjectPtr<UMaterialInterface> SignMaster;
	// ──【光照/天空/大气】太阳平行光、夜间冷色补光（月亮光，太阳落山后淡入）、天光、天空大气、指数高度雾、后处理体积 ──
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> SunLight;
	// Soft bluish night fill light (opposite the sun; no atmosphere light). Fades in when the sun drops below the horizon.
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> MoonLight;
	UPROPERTY() TObjectPtr<USkyLightComponent> SkyLight;
	UPROPERTY() TObjectPtr<USkyAtmosphereComponent> SkyAtmosphere;
	UPROPERTY() TObjectPtr<UExponentialHeightFogComponent> HeightFog;
	UPROPERTY() TObjectPtr<UPostProcessComponent> PostProcess;
	// P10: volumetric cloud deck (engine sample material /Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst).
	// Per-weather coverage / density / albedo tint / storm layer are written every frame from UpdateWeatherVisuals.
	// P10 体积云层（引擎示例材质 m_SimpleVolumetricCloud_Inst 实例）：覆盖度/密度/反照率/风暴层参数每帧由 UpdateWeatherVisuals 写入
	UPROPERTY() TObjectPtr<UVolumetricCloudComponent> CloudLayer;
	UPROPERTY() TObjectPtr<UMaterialInterface> CloudMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CloudMID;
	// P4: post-process heat-haze blendable (M_HeatHaze MID) attached to the unbound FUEL post process volume.
	// P4 热浪后处理混合材质（M_HeatHaze）；P14 夜空星野（M_FuelStars）；P27 日月圆盘与面向太阳晕影（M_FuelCelestial）——均为后处理材质动态实例 MID
	UPROPERTY() TObjectPtr<UMaterialInterface> HeatHazeMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> HeatHazeMID;
	// P14: night-sky starfield post-process blendable (M_FuelStars MID; Night + camera basis written every frame).
	UPROPERTY() TObjectPtr<UMaterialInterface> StarMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StarMID;
	// P27: post-process sun / moon discs + facing-sun vignette (replaces the 2D HUD discs)
	UPROPERTY() TObjectPtr<UMaterialInterface> CelestialMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CelestialMID;
	// P102: heightfield-raymarched distant mountain range (M_FuelMountains MID; camera basis written in UpdateParticles,
	// SunDir / SunColor / Daylight / WeatherVis written in UpdateWeatherVisuals).
	// P102 远山：高度场光线步进的后处理远山混合材质（M_FuelMountains）；相机基向量在 UpdateParticles 写入，光照/天气参数在 UpdateWeatherVisuals 写入
	UPROPERTY() TObjectPtr<UMaterialInterface> MountainMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MountainMID;
	// P6: wind-driven sand-flow shader driver (MPC_FuelWind, sampled by M_SinaiTerrain for ripple creep / gust sheets /
	// saltation streaks / spindrift). Written every frame in UpdateWeatherVisuals from the weather wind vector.
	// P6 风场材质参数集合（MPC_FuelWind 及其实例）：每帧写入天气风向量/阵风/风沙相位，供 M_SinaiTerrain 做流沙蠕动、阵风波纹、跃移条纹与雪雾 ──
	UPROPERTY() TObjectPtr<class UMaterialParameterCollection> WindMPC;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollectionInstance> WindMPCInst;

	// ──【天气粒子组件】雨、雪、飞沙、尘烟、信号弹烟雾的 ISM 以及沙暴引擎组件 ──
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> SnowISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustPuffISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> FlarePuffISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> WaterPuffISM; // P100: wading splash pool (billboard sprite, cool blue-white)
	UPROPERTY() TObjectPtr<UFuelSandstormComponent> Sandstorm;

	// ──【P47 雨天系统组件】雨丝/雨幕/溅水花 ISM 及其 MID、镜头雨滴后处理 MID、湿润度 MPC（MPC_FuelWet）、尘幕 ISM/MID ──
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainStreakISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RainStreakMID;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainCurtainISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RainCurtainMID;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainSplashISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RainSplashMID;
	UPROPERTY() TObjectPtr<UMaterialInterface> RainScreenMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RainScreenMID;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollection> WetMPC;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollectionInstance> WetMPCInst;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustVeilISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DustVeilMID;

	// Every standalone prop component spawned through SpawnPropAt (both maps' props end up here for collision / QA).
	// 经 SpawnPropAt 生成的全部独立道具组件（两个地图的道具都在这里，供碰撞注册与 QA 使用）
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PropComponents;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> PaletteMIDs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ParticleMIDs;
	// 道具参数化母材质与粒子母材质、建筑 PBR 母材质（M_BuildingPBR）、MID 缓存表、雷声音效 ──
	UPROPERTY() TObjectPtr<UMaterialInterface> ParamMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> ParticleMaster;
	// City building master material (M_BuildingPBR: Poly Haven CC0 plaster / clay / white render / sandstone / concrete)
	UPROPERTY() TObjectPtr<UMaterialInterface> BuildingPBRMaster;
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> MIDCache;
	UPROPERTY() TObjectPtr<USoundBase> ThunderSound;
	// ── P62 环境/天气音频：4 个循环组件（沙漠风 / 沙暴 / 雨 / 龙卷风）+ 远雷变体（近雷沿用 ThunderSound）──
	UPROPERTY() TObjectPtr<USoundBase> ThunderFarSound;
	UPROPERTY() TObjectPtr<UAudioComponent> AmbWindAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> AmbSandstormAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> AmbRainAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> AmbTornadoAudio;

private:
	// ============================================================================
	// 一种天气的完整外观/物理参数（MakeWeatherParams 生成，UpdateWeatherVisuals 在 Cur/Tgt 之间插值）
	//   太阳强度/颜色/俯仰/偏航，天光强度/颜色，雾浓度/颜色/衰减，Mie/Rayleigh 散射系数，曝光偏移，
	//   大灯系数，抓地，风向分量；
	//   P10 体积云：CloudCoverage 覆盖度偏移、CloudDensity 消光/km、CloudAlbedo 反照率（A 为吸收色调）、CloudStorm 风暴云（暗砧+闪电胞）
	// ============================================================================
	struct FWeatherParams
	{
		float SunIntensity = 9.f;
		FLinearColor SunColor = FLinearColor(1.f, 0.78f, 0.56f);
		float SunPitch = -24.f;
		float SunYaw = -55.f;
		float SkyIntensity = 1.25f;
		FLinearColor SkyColor = FLinearColor(0.85f, 0.9f, 1.f);
		float FogDensity = 0.012f;
		FLinearColor FogColor = FLinearColor(0.68f, 0.42f, 0.23f);
		float FogFalloff = 0.18f;
		float MieScale = 1.4f;
		float RayleighScale = 1.0f;
		float ExposureBias = 0.25f;
		float HeadlightFactor = 0.f;
		float Grip = 1.f;
		float WindX = 0.f;
		float WindY = 0.f;
		// P10: volumetric cloud deck look (engine m_SimpleVolumetricCloud_Inst parameters).
		float CloudCoverage = -0.30f;                       // Cloud_GlobalCoverage bias (-1 = empty sky .. +1 = overcast)
		float CloudDensity = 0.008f;                        // Cloud_GlobalDensity (extinction per km)
		FLinearColor CloudAlbedo = FLinearColor(0.98f, 0.98f, 0.98f, 0.5f); // Cloud_AlbedoColor (alpha = absorption tint)
		float CloudStorm = 0.f;                             // StormClouds scalar (dark anvil + lightning cells)
	};

	// P35：FPuff 结构体已上移至公有区（SpawnDustPuff 返回其指针），此处不再重复定义。

	// P19 wheel roostertail particles (FuelWorldWheelSpray.cpp) ------------------------------------------------
	// Ballistic gravel chunk: real (decimated scanned) rock mesh, gravity + air drag + ground bounce + tumble.
	// ============================================================================
	// P19 车轮抛射——弹道砾石（真实扫描碎石网格，重力 + 空气阻力 + 落地反弹 + 翻滚）
	//   Pos/Vel（cm，cm/s）、AngAxis/Rot/AngSpeed 翻滚姿态、Scale 各轴不规则比例、Radius 接触半径、Age/Life、
	//   GroundZ 地面高度、Bounces 已反弹次数、Variant 对应 GritPools 里哪一套网格池、bActive 是否激活
	// ============================================================================
	struct FSprayGrit
	{
		FVector Pos = FVector::ZeroVector;   // world cm (geometric centre of the chunk)
		FVector Vel = FVector::ZeroVector;   // cm/s
		FVector AngAxis = FVector::UpVector; // world-space tumble axis
		FQuat Rot = FQuat::Identity;
		FVector Scale = FVector::OneVector;  // per-axis irregular proportions x base size multiplier
		float AngSpeed = 0.f;                // rad/s
		float Radius = 2.5f;                 // contact radius cm (half of the smallest extent)
		float Age = 0.f;
		float Life = 1.6f;
		float GroundZ = 0.f;
		uint8 Bounces = 0;
		uint8 Variant = 0;                   // index into GritPools
		bool bActive = false;
	};
	// Motion-blurred sand grain: camera-facing streak quad along its velocity (M_SandTwister, warm sun-lit sand).
	// ============================================================================
	// P19 车轮抛射——运动模糊沙粒：朝向相机的条带四边形（材质 M_SandTwister，暖色阳照沙粒）
	//   Pos/Vel/Age/Life、Len 出生时条带长度（cm）、Wid 半宽单位、Seed 随机种子
	// ============================================================================
	struct FSprayGrain
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.3f;
		float Len = 24.f;                    // streak length at birth (cm)
		float Wid = 2.6f;                    // streak half-width units
		float Seed = 0.f;
		bool bActive = false;
	};

	/** Analytic collision primitive (world cm). Round = vertical cylinder (HalfExt.X = radius), otherwise an
	 *  upright oriented box (HalfExt = local half extents, YawRad around Z). ZMin / ZMax bound the vertical span. */
	// ============================================================================
	// 解析式碰撞体（世界厘米）：bRound=true 为竖直圆柱（HalfExt.X = 半径），否则为竖直有向盒
	//   （HalfExt 本地半尺寸，YawRad 绕 Z 偏航）；ZMin/ZMax 为竖直范围；BoundRadius 包围球半径；
	//   KnockIdx 关联的可撞飞道具下标；TreeIdx 关联的可撞断树下标；bEnabled 是否启用（动态槽回收时置 false）
	// ============================================================================
	struct FFuelCollider
	{
		FVector Center = FVector::ZeroVector;
		FVector HalfExt = FVector::ZeroVector;
		float YawRad = 0.f;
		float BoundRadius = 0.f;
		float ZMin = 0.f;
		float ZMax = 0.f;
		int32 KnockIdx = -1;
		int32 TreeIdx = -1;      // P26: uprootable streamed scatter tree index (-1 = none)
		int64 GridKey = 0;       // P100: spatial-hash bucket key (0 = not indexed, 1 = huge list)
		bool bRound = false;
		bool bEnabled = true;
	};

	/** Small prop that can be launched away by a vehicle impact (ISM instance or standalone component). */
	// ============================================================================
	// 可被车辆撞飞的小道具（ISM 实例或独立组件）
	//   ISM/InstanceIdx 或 Comp 指向来源；ColliderIdx 对应碰撞体；RestXf 原始世界变换；
	//   HalfExtCm 车体坐标系半尺寸；LocalCenterCm 网格本地包围盒中心；Scale 缩放；
	//   RestCenter/RestQ 静息中心与朝向；CurCenter/CurQ 当前；LinVel(cm/s)/AngVel(rad/s)；MassKg 质量；
	//   bActive 是否被撞飞中；bSettled 是否已落地静止
	// ============================================================================
	struct FFuelKnockable
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		UStaticMeshComponent* Comp = nullptr;
		int32 InstanceIdx = -1;
		int32 ColliderIdx = -1;
		FTransform RestXf;                           // original source transform (component or ISM instance, world space)
		FVector HalfExtCm = FVector::ZeroVector;     // body-frame half extents (cm, scaled)
		FVector LocalCenterCm = FVector::ZeroVector; // mesh-local bounds centre (cm, unscaled)
		FVector Scale = FVector::OneVector;
		FVector RestCenter = FVector::ZeroVector;    // world cm
		FQuat RestQ = FQuat::Identity;
		FVector CurCenter = FVector::ZeroVector;
		FQuat CurQ = FQuat::Identity;
		FVector LinVel = FVector::ZeroVector;        // cm/s
		FVector AngVel = FVector::ZeroVector;        // rad/s (world axis)
		float MassKg = 40.f;
		bool bActive = false;
		bool bSettled = false;
	};

	/** P26: streamed scatter tree uprooted by a hard hit: pivots on its trunk base, topples along the hit direction,
	 *  flies a little, bounces once and settles lying on the ground. Reuses the HISM instance transform. */
	// ============================================================================
	// P26 可撞断流式树：ISM + InstanceIdx 指向实例；ColliderIdx 对应碰撞体；RestXf 静息变换；
	//   Pivot 树根世界坐标；LinVel 根部速度；TiltAxis 倾倒轴、FallDir 倒向；HeightCm 缩放后树高；
	//   Tilt 当前倾角（0 直立 .. PI/2 躺平）、TiltRate 倾角速度(rad/s)；GroundZ 树根地形高度；
	//   bActive 是否被撞倒中；bSettled 是否已躺稳
	// ============================================================================
	struct FFuelTreeKnock
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		int32 InstanceIdx = -1;
		int32 ColliderIdx = -1;
		FTransform RestXf;
		FVector Pivot = FVector::ZeroVector;   // world cm (trunk base)
		FVector LinVel = FVector::ZeroVector;  // base velocity cm/s
		FVector TiltAxis = FVector::RightVector;
		FVector FallDir = FVector::ForwardVector;
		float HeightCm = 1500.f;               // scaled tree height
		float Tilt = 0.f;                      // rad, 0 upright .. PI/2 lying
		float TiltRate = 0.f;                  // rad/s
		float GroundZ = 0.f;                   // terrain under the pivot
		bool bActive = false;
		bool bSettled = false;
	};
	/** P26: crushed pebble / gravel instance kicked sideways while the car corners over it. */
	// ============================================================================
	// P26 被车碾飞的碎石/砾石实例：ISM + InstanceIdx + RestXf 静息姿态；CenterCm 几何中心；
	//   Vel 速度；AngAxis/Spin/AngSpeed 自转；RadiusCm/HalfHeightCm 尺寸；GroundZ 地面高度；
	//   Age 存活时间、Bounces 已反弹次数、bActive 是否激活
	// ============================================================================
	struct FFuelFlyingRock
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		int32 InstanceIdx = -1;
		FTransform RestXf;
		FVector CenterCm = FVector::ZeroVector; // geometric centre (world cm)
		FVector Vel = FVector::ZeroVector;
		FVector AngAxis = FVector::UpVector;
		FQuat Spin = FQuat::Identity;
		float AngSpeed = 0.f;
		float RadiusCm = 18.f;
		float HalfHeightCm = 10.f;
		float GroundZ = 0.f;
		float Age = 0.f;
		uint8 Bounces = 0;
		bool bActive = false;
	};
	TArray<FFuelTreeKnock> TreeKnocks;
	TArray<FFuelFlyingRock> FlyingRocks;

	// ──【碰撞注册辅助】添加有向盒碰撞体（AddBoxCollider）与圆柱碰撞体（AddRoundCollider），返回碰撞体下标 ──
	int32 AddBoxCollider(const FVector& CenterCm, const FVector& HalfExtCm, float YawRad, float ZMinCm, float ZMaxCm, int32 KnockIdx = -1, bool bEnabled = true);
	int32 AddRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 KnockIdx = -1, bool bEnabled = true);
	// 由静态网格组件包围盒自动生成实心 OBB 碰撞体（RegisterPropCollider）或指定半径圆柱体（RegisterPropRoundCollider）；RegisterPropKnockable 生成可撞飞 OBB
	void RegisterPropCollider(UStaticMeshComponent* Comp);                 // solid OBB from the mesh bounds
	void RegisterPropRoundCollider(UStaticMeshComponent* Comp, float RadiusCm);
	void RegisterPropKnockable(UStaticMeshComponent* Comp, float MassKg); // knockable OBB from the mesh bounds
	void RegisterISMColliders(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, bool bRound, float RoundRadiusCm, float RoundFactor);
	/** Large rock slabs (cliffs / mesas / spires / scanned cliffs): the mesh AABB is up to 30 x 60 m and, once rotated onto a
	 *  canyon rim, its box corners used to wall off the road on bends. This derives a handful of round colliders from the
	 *  mesh's actual plan-view vertex footprint instead (tighter than the AABB, still solid where the rock really is). */
	// ----------------------------------------------------------------------------
	// 大型岩板（崖壁/台地/石柱/扫描崖壁）专用碰撞：网格 AABB 可达 30×60m，旋转后在峡谷弯道会封死道路；
	// 本函数按网格实际俯视顶点足迹推导若干圆形碰撞体（比 AABB 贴合，且该实心处依然实心）。
	// NudgeRocksClearOfRoute：把岩板实例（按地形裁剪的车辆高度足迹）水平推开赛道，直到距车道 LaneClearCm。
	// ----------------------------------------------------------------------------
	void RegisterRockISM(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, int32 MaxCirclesPerInstance = 4);
	/** Pushes rock instances (terrain-clipped, car-height footprint) horizontally away from the racing line until they clear
	 *  the lane by LaneClearCm — canyon-rim slabs that used to cut across hairpin apexes no longer wall off the road. */
	void NudgeRocksClearOfRoute(TArray<FTransform>& Xf, const TCHAR* MeshName, int32 MaxCirclesPerInstance, float LaneClearCm);
	// 为 ISM 的全部实例注册可撞飞碰撞体（每个实例一个）；RegisterGantryLegs 为门架两侧立柱注册盒碰撞体；RegisterBillboardPosts 为广告牌立柱注册碰撞体
	void RegisterISMKnockables(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float MassKg);
	void RegisterGantryLegs(UStaticMeshComponent* Comp, float HalfSpanM, float LegHalfXM, float LegHalfYM, float LegHeightM);
	void RegisterBillboardPosts(UStaticMeshComponent* Comp);
	// 触发某个可撞飞物被击飞：按法向/撞击速度/触点/车速设置初速度与角速度并激活运动；RawRegisterKnockable/ApplyKnockableTransform 为底层登记与变换应用
	void KnockProp(int32 KnockIdx, const FVector& Normal, float ImpactCmS, const FVector& ContactCm, const FVector& VehicleVelCmS);
	void RawRegisterKnockable(UInstancedStaticMeshComponent* ISM, UStaticMeshComponent* Comp, int32 InstanceIdx, const FTransform& WorldXf, float MassKg);
	void ApplyKnockableTransform(FFuelKnockable& K, const FVector& CenterCm, const FQuat& Q);

	// ──【碰撞与物理状态】碰撞体数组、可撞飞物数组 ──
	TArray<FFuelCollider> Colliders;
	TArray<FFuelKnockable> Knockables;
	// P100 (collision LOD): uniform 2D spatial hash over collider centres (cell 25 m). Vehicles and AI queries only test
	// colliders in the cells overlapping their reach instead of scanning the whole array every sub-step / AI tick.
	// Huge colliders (BoundRadius > cell) sit in HugeColliderIdx and are always tested.
	static constexpr float ColliderGridCellCm = 2500.f;
	TMap<int64, TArray<int32>> ColliderGrid;
	TArray<int32> HugeColliderIdx;
	void IndexCollider(int32 Idx);
	void UnindexCollider(int32 Idx);
	void QueryColliderGrid(float XCm, float YCm, float RadiusCm, TArray<int32, TInlineAllocator<64>>& Out) const;
	// P24: recycled slots inside Colliders owned by streamed scatter cells (free list).
	// P24 流式散布 cell 占用的碰撞体空闲槽位表（释放后槽位可被复用）
	TArray<int32> DynColliderFreeList;
	// P24: crushable scatter batches + hashed 12 m grid (one TMap bucket per grid cell; entry = BatchId << 32 | item).
	// ============================================================================
	// 可碾压批次（一个 HISM 中连续的若干实例）：ISM、RestXf（下标==批内项号）、RadiusCm/HalfHeightCm 每项尺寸、
	//   bCrushed 是否已压扁、GridKeys 该批占用的 12m 网格键（注销用）、FlattenZ 压扁后的 Z 缩放、bFlingable 可踢飞、
	//   InstanceBase 该批在 HISM 中首个实例下标、bAffectsSuspension 片状岩板（不压扁不踢飞，只冲击悬挂）
	// ============================================================================
	struct FFuelCrushableBatch
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		TArray<FTransform> RestXf;     // instance index == item index inside the batch's HISM
		TArray<float> RadiusCm;
		TArray<float> HalfHeightCm;
		TArray<uint8> bCrushed;
		TArray<int64> GridKeys;        // unique grid cells this batch touches (fast unregister)
		float FlattenZ = 0.12f;
		bool bFlingable = false;      // P26: pebbles / gravel flick sideways when the car corners over them
		int32 InstanceBase = 0;       // P28: first HISM instance index owned by this batch (appended streamed cells)
		bool bAffectsSuspension = false; // P28: flat slab rocks: never flattened / flung, they jolt the suspension
		// P43: 批次内第 i 项对应的 HISM 实例下标（植物按“大株=实体碰撞 / 小株=可碾压”拆分登记时，实例下标不再等于 InstanceBase+i；
		// 为空表示沿用旧约定 InstanceBase + i）
		TArray<int32> InstIdx;
	};
	// 可碾压批次表（BatchId -> 批次）与 12m 网格哈希索引（键 = 网格单元，值 = (BatchId<<32)|item）；NextCrushBatchId 自增 ID；CrushableItemCount 总项数；CrushMaxRadiusCm 最大半径
	TMap<int32, FFuelCrushableBatch> CrushBatches;
	TMap<int64, TArray<uint64>> CrushGrid;
	int32 NextCrushBatchId = 1;
	int32 CrushableItemCount = 0;
	float CrushMaxRadiusCm = 0.f;
	// Footprint-collider diagnostics (dumped to a text file when `-AutoDiag=<path>` is passed, since Shipping builds have no log).
	// 岩板足迹碰撞诊断计数（网格数/实例数/顶点数/无 CPU 数据数/生成的圆数）；Shipping 无日志时由 -AutoDiag=<path> 导出到文本文件
	int32 DiagRockMeshes = 0;
	int32 DiagRockInstances = 0;
	int32 DiagRockVerts = 0;
	int32 DiagRockNoCpuData = 0;
	int32 DiagRockCircles = 0;

	// ──【构建阶段】构建光照/天空/雾/后处理（BuildLighting）、天气粒子组件（BuildWeatherFX）、尘烟/信号弹池（BuildPuffPools）、车轮抛射池（BuildWheelSprayPools）──
	void BuildLighting();
	void BuildWeatherFX();
	// P47：构建/更新雨天视觉系统（雨丝 ISM、雨幕卡、溅水花、镜头雨滴后处理、湿润 MPC 写入）与车辆尘幕层
	void BuildRainFX();
	void UpdateRainFX(float Dt);
	void BuildDustVeils();
	void UpdateDustVeils(float Dt);
	void EmitDustVeil(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF, float PowF);
	void BuildPuffPools();
	// P19 wheel roostertail (FuelWorldWheelSpray.cpp): gravel-chunk pools + sand-grain streak pool
	void BuildWheelSprayPools();
	void UpdateWheelSpray(float Dt);
	void UpdateParticles(float Dt);
	void UpdatePuffPool(TArray<FPuff>& Pool, UInstancedStaticMeshComponent* ISM, float Dt);
	// ── P36 气动/流体力学尘烟：涡街采样 + 涡核发射/推进 ──
	// SampleEddyFlow：求 P 点处所有活跃 Lamb-Oseen 涡的诱导速度（cm/s）并叠加切向速度量级到 OutSwirl（rad/s 量级，驱动广告牌翻滚）
	FVector SampleEddyFlow(const FVector& P, float& OutSwirl) const;
	// UpdateDustEddies：推进所有涡核（年龄/核半径扩张/环量耗散/尾流漂移/贴地约束）
	void UpdateDustEddies(float Dt);
	// EmitDustEddy：在某车轮接地点后方脱落一根横向涡管（参数由当前车速/油门决定）
	void EmitDustEddy(class AFuelVehicle* V, int32 Wheel, float SpeedF, float PowF);
	// P11: rally wheel dust trail — pooled soft puffs emitted from grounded rear wheels (rate = speed x drift/slip x surface)
	// P11 拉力轮尘拖尾：由接地后轮按“车速 × 打滑/漂移 × 地表”的速率发射带透明度的柔边烟团 ──
	void UpdateWheelDustTrails(float Dt);
	void UpdateWeatherVisuals(float Dt);
	// P81-1 阴影 LOD：同步阴影画质档位（VSM clipmap / CSM 级联距离）+ 相机高度/车速运行时 LOD + 车灯局部阴影距离 LOD
	void UpdateShadowLOD(float Dt);
	// P62：环境/天气循环音频（风/沙暴/雨/龙卷风随天气·雨量·风速·相机到龙卷风距离实时混音）+ 延迟雷声播放
	void UpdateAmbientAudio(float Dt);
	// P62：闪电触发时调用——随机选近雷/远雷、随机 0.15..2.4s 延迟与音量，由 UpdateAmbientAudio 到点播放
	void QueueThunder();
	// 推进 24h 时钟（受 EnvTimeScale 缩放）与 4h 天气日程，更新太阳/月亮方向、月相与时相因子；UpdateWeatherVisuals 再把时钟外观与天气参数混合写入渲染组件；MakeWeatherParams 返回某天气的目标参数表
	void UpdateDayCycle(float Dt);
	FWeatherParams MakeWeatherParams(EFuelWeather W) const;

	// ──【道具生成与材质工厂】按资源路径在指定位置生成静态网格道具，并按调色板生成/复用材质 MID：
	// SpawnProp（自动贴地）、SpawnPropAt（完整旋转）、ApplyPalette（套用配色/雪盖/路牌变体）、
	// GetPaletteMID / GetBuildingPBRMID / GetSignMID（三类材质实例缓存）──
	UStaticMeshComponent* SpawnProp(const FString& AssetPath, const FVector& PosCm, float YawDeg, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor = FLinearColor(1.f, 0.24f, 0.025f), bool bOnGround = true, float ExtraYaw = 0.f, bool bSnowCap = false, int32 SignVariant = -1);
	UStaticMeshComponent* SpawnPropAt(const FString& AssetPath, const FVector& PosCm, const FRotator& Rot, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap = false, int32 SignVariant = -1);
	void ApplyPalette(UStaticMeshComponent* Comp, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant = -1);
	UMaterialInstanceDynamic* GetPaletteMID(const FString& Key, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap);
	UMaterialInstanceDynamic* GetBuildingPBRMID(const FString& Key);
	UMaterialInstanceDynamic* GetSignMID(const FString& SlotKey, int32 Variant);

	// 信号弹位置列表及发射状态（bFlareActive、FlareAccum、FlareSideAccum 为累计计时器）
	TArray<FVector> FlarePositions;
	bool bFlareActive = false;
	float FlareAccum = 0.f;
	float FlareSideAccum = 0.f;
	// P11 wheel dust trail emission state
	// P11 轮尘拖尾发射累加器与当前轮索引（WheelDustWheel）
	float WheelDustAccum = 0.f;
	int32 WheelDustWheel = 0;
	// P19 wheel roostertail pools (FuelWorldWheelSpray.cpp): 4 tumbling gravel-chunk ISMs + 1 sand-grain streak ISM
	// P19 车轮抛射池：4 套砾石 HISM 及其材质实例（GritISMs/GritMIDs）、沙粒条带 ISM 与材质（GrainISM/GrainMID）、尘烟材质（DustPuffMID）；
	// GritPools/GrainPool 粒子对象池、GritXfs/GrainXfs 变换缓存、游标与各轮发射累加器（WheelGritAccum/WheelGrainAccum/WheelGritWheel/WheelGrainWheel/GritDustCooldown）
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> GritISMs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> GritMIDs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> GrainISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GrainMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DustPuffMID;
	TArray<TArray<FSprayGrit>> GritPools;
	TArray<TArray<FTransform>> GritXfs;
	TArray<int32> GritCursor;
	TArray<FSprayGrain> GrainPool;
	TArray<FTransform> GrainXfs;
	int32 GrainCursor = 0;
	float WheelGritAccum = 0.f;
	float WheelGrainAccum = 0.f;
	int32 WheelGritWheel = 0;
	int32 WheelGrainWheel = 0;
	int32 WheelEddyWheel = 0; // P36 涡街发射的左右轮交替计数
	float GritDustCooldown = 0.f;
	// ── P64：车轮尘色 / 尘底高度 probe 缓存 —— UpdateWheelSpray 原来每帧调 2 次 FFuelTerrain::ColorAt + 1 次 HeightCm
	//   （ColorAt → SinaiColorM → 10 段 DistToStageM + 3×Fbm，SS3 附近还做 16 细分 Catmull-Rom 投影；60fps ≈ 120 次/秒）。
	//   现在 GrainMID / DustPuffMID / DustVeilMID / CloudBaseZ 共用这一份缓存：≥0.25s 或相机水平位移 >600cm 才重采样 ──
	FLinearColor DustProbeColor = FLinearColor(0.55f, 0.45f, 0.33f, 1.f);
	float DustProbeGroundZ = 0.f;
	FVector2D DustProbeXY = FVector2D(1e9f, 1e9f);
	float DustProbeAge = 1e9f;
	// P26 sandstorm "sand stinging the lens": camera-space streak quads (FuelWorldScreenSand.cpp)
	// P26 沙暴“沙粒吹打镜头”：相机空间条带四边形的状态（相对右/前/上坐标 RelR/RelF/RelU 及其速度，条带长 Len、半宽 Wid、bActive）
	struct FScreenGrain { float RelR = 0.f, RelF = 0.f, RelU = 0.f; float VelF = 0.f, VelR = 0.f, VelU = 0.f; float Len = 24.f, Wid = 2.6f; bool bActive = false; };
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ScreenSandISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ScreenSandMID;
	TArray<FScreenGrain> ScreenSandPool;
	TArray<FTransform> ScreenSandXfs;
	float ScreenSandAlpha = 0.f;
	// 更新屏幕沙粒（相机空间生成/漂移/回收），alpha 由 Sandstorm 引擎的扬沙强度驱动（ScreenSandAlpha），仅在强沙尘天气可见
	void UpdateScreenSand(float Dt);

	// ──【天气状态】目标天气与 P16 赛前环境覆盖（云量偏移/风力倍率/龙卷风模式） ──
	EFuelWeather TargetWeather = EFuelWeather::Clear;
	// ── P62 延迟雷声状态：待播倒计时（<=0 且 bThunderPending 时播放一次）、是否远雷、音量 ──
	float ThunderPendingTime = 0.f;
	float ThunderPendingVol = 0.7f;
	bool bThunderPending = false;
	bool bThunderPendingFar = false;
	// P16 pre-event environment override (see SetEnvOverride): cloud coverage bias, wind multiplier, tornado mode.
	float EnvCloudBias = 0.f;
	float EnvWindScale = 1.f;
	int32 EnvTornadoMode = 1;
	// ---- 24h clock + weather schedule state ----
	// ──【昼夜与天气日程】当前游戏时刻 [0,24)、一天对应的现实分钟数（默认 24）、时间流速倍率（P28，0 冻结）、
	// 4 小时自动天气日程开关、已过天数（种子）、当前 4 小时天气槽（0..5）、太阳高度角/方向、月亮方向与月相角 ──
	float TimeOfDayHours = 8.5f;       // game hours [0,24)
	float DayMinutes = 96.f;           // real minutes per full 24h cycle (P91-3: 24 -> 96 so a clear morning stays daylight through a full event; 1 real second = 15 game seconds)
	float EnvTimeScale = 1.f;          // P28: Event Setup "TIME SPEED" multiplier (0 = clock frozen)
	bool bDynamicWeather = true;       // 4-hour auto weather schedule (Clear / Sandstorm / Thunder)
	bool bSimPaused = false;           // P75: paused via pause menu -> World/SinaiMap/Sandbox tick frozen until resume
	int32 DayIndex = 0;                // days elapsed since world build (seeds the schedule)
	int32 WeatherSlotIndex = -1;       // 4-hour block currently loaded (0..5)
	float SunElevationDeg = 0.f;       // current solar elevation (deg, negative at night)
	FVector SunDir = FVector(0.f, 0.f, 1.f); // unit vector from ground toward the sun (world)
	FVector MoonDir = FVector(0.3f, 0.2f, 0.9f); // unit vector toward the moon disc (opposite sun, clamped above horizon)
	float MoonPhaseRad = 0.6f;         // P27: lunar phase angle driving the M_FuelCelestial terminator (0 = full)
	// Clock-derived look blended with the weather params every frame (see UpdateWeatherVisuals).
	// ──【时钟派生的外观】白昼/黑夜因子（0 夜..1 昼）、夜间大灯下限、太阳强度/颜色、天光强度/颜色、雾浓度/颜色、曝光、Rayleigh/Mie 散射 ──
	float CurDayFactor = 1.f;          // 0 night .. 1 full day
	float CurNightFactor = 0.f;        // 1 - day
	float CurHeadlightNight = 0.f;     // night/twilight headlight floor
	float CurSunIntensity = 8.f;
	FLinearColor CurSunColor = FLinearColor(1.f, 0.92f, 0.82f);
	float CurSkyIntensity = 1.42f;
	FLinearColor CurSkyColor = FLinearColor(0.82f, 0.89f, 1.f);
	float CurFogDensityFinal = 0.0022f;
	FLinearColor CurFogColorFinal = FLinearColor(0.66f, 0.73f, 0.84f);
	float CurExposureFinal = 0.3f;
	float CurRayleighFinal = 1.35f;
	float CurMieFinal = 0.5f;
	// P4 aerial depth layering: far-distance aerial perspective scale, long-range suspended haze (2nd fog layer),
	// sun-facing directional fog glow and desert heat-shimmer strength (all derived from sun elevation + weather).
	// ──【P4 大气纵深】远景空气透视倍率、远距离悬浮霾（第二层雾）浓度、面向太阳的定向雾内散射颜色、热浪强度 ──
	float CurAerialFinal = 2.15f;
	float CurSecondFogFinal = 0.0007f;
	FLinearColor CurDirInscatterFinal = FLinearColor(0.85f, 0.72f, 0.55f);
	float CurHeatHazeStrength = 0.f;
	// P10 volumetric cloud state (cross-faded with the weather like the rest of FWeatherParams, tinted by clock).
	// ──【P10 体积云】当前覆盖度偏移、密度、反照率、风暴云强度（与天气参数一样平滑过渡并按时刻染色）──
	float CurCloudCoverage = -0.30f;
	float CurCloudDensity = 0.008f;
	FLinearColor CurCloudAlbedo = FLinearColor(0.98f, 0.98f, 0.98f, 0.5f);
	float CurCloudStorm = 0.f;
	// P6 wind shader state: integrated advection distance (metres) handed to the material, gust envelope clock, level.
	// ──【P6 风场着色器】累计平流距离（米）、阵风包络时钟、当前风力等级 ──
	float WindPhaseM = 0.f;
	float WindGustT = 0.f;
	float CurWindStrength = 0.f;
	// 当前/目标天气参数（平滑插值）；CurGrip/CurFogDensity/CurHeadlightFactor/CurWindX/CurWindY 为对外读取的当前生效值；LightningTimer/FlashTimer/FlashIntensity 为雷雨闪电计时与闪光强度
	FWeatherParams CurParams;
	FWeatherParams TgtParams;
	float CurGrip = 1.f;
	float CurFogDensity = 0.012f;
	float CurHeadlightFactor = 0.f;
	float CurWindX = 0.f;
	float CurWindY = 0.f;
	float LightningTimer = 4.f;
	float FlashTimer = 0.f;
	float FlashIntensity = 0.f;

	// 天气粒子（雨/雪/沙）的单个粒子：位置、速度、相位、种子、尺寸
	struct FParticle { FVector Pos; FVector Vel; float Phase; float Seed; float Size; };
	// 雨/雪/沙粒粒子数组及对应的每帧变换缓存（Transforms）
	TArray<FParticle> RainParts;
	TArray<FParticle> SnowParts;
	TArray<FParticle> SandParts;
	TArray<FTransform> RainTransforms;
	TArray<FTransform> SnowTransforms;
	TArray<FTransform> SandTransforms;

	// ──【P47 雨天系统状态】雨丝/水花池与变换缓存、雨量 RainAmount（0..1 当前降雨强度）、
	//   Wetness（0..1 全模型湿润度：湿透快、风干慢，写入 MPC_FuelWet）、雨幕卡慢转相位 RainCurtainSpin ──
	// ──【P51 植被地面保水】VegWetness（0..1 植被土壤额外含水：随雨上升快、雨停后极慢风干，写入 MPC_FuelWet.VegWetness）──
	TArray<FRainStreak> RainStreaks;
	TArray<FTransform> RainStreakXfs;
	TArray<FRainSplash> RainSplashPool;
	TArray<FTransform> RainSplashXfs;
	int32 RainSplashCursor = 0;
	float RainSplashAccum = 0.f;
	float RainAmount = 0.f;
	float Wetness = 0.f;
	float VegWetness = 0.f;
	float RainCurtainSpin = 0.f;
	// ──【P66 降雨分级 + 镜头雨滴车辆动力学】RainFront：0..3 连续“雨锋”进度（1 小雨 / 2 大雨 / 3 暴雨，来时约 16.5s 走完、退时约 10.8s 回落）；
	//   RainStage：当前档位 0..3（仅用于日志/诊断）；ScreenDropDynX/Y（-1..1 屏幕右/下方向的雨滴滑移驱动，来自横向/纵向加速度）、
	//   ScreenDropSpeedK（0..1 车速/气流系数）、ScreenDropShake（0..1 颠簸冲击：起跳失重/落地弹跳，驱动雨珠抖动与上抛）──
	float RainFront = 0.f;
	int32 RainStage = 0;
	FVector RainPrevVelM = FVector::ZeroVector;
	float RainAccelLong = 0.f;
	float RainAccelLat = 0.f;
	float RainScreenDynX = 0.f;
	float RainScreenDynY = 0.f;
	float RainScreenSpeedK = 0.f;
	float RainScreenShake = 0.f;
	// P84：屏幕雨珠实际流动位移（0..1 循环平流相位，每帧按车速/加减速/转向/腾空/落地积分，让水珠真正滑过屏幕而不是在固定格内原地晃动）
	float RainScreenFlowX = 0.f;
	float RainScreenFlowY = 0.f;
	float RainAirTimePrev = 0.f;
	float RainLandKick = 0.f;
	// ──【P47 尘幕层状态】尘幕池/变换缓存/游标/发射累加器（FuelWorldDustVeil.cpp）──
	TArray<FDustVeil> DustVeilPool;
	TArray<FTransform> DustVeilXfs;
	int32 DustVeilCursor = 0;
	float DustVeilAccum = 0.f;
	int32 DustVeilWheel = 0;

	// 尘烟池/信号弹池及其变换缓存与循环游标（DustCursor/FlareCursor） ──
	TArray<FPuff> DustPool;
	TArray<FPuff> FlarePool;
	TArray<FPuff> WaterPool; // P100 wading / pond splash sprites
	TArray<FTransform> DustPoolTransforms;
	TArray<FTransform> FlarePoolTransforms;
	TArray<FTransform> WaterPoolTransforms;
	int32 DustCursor = 0;
	int32 FlareCursor = 0;
	int32 WaterCursor = 0;
	int32 WheelWaterWheel = 0;
	float WheelWaterAccum = 0.f; // P100 wading splash emission accumulator
	// ── P36 流体力学涡街池（固定 96 槽环形复用）与发射累加器 ──
	TArray<FVortexEddy> DustEddies;   // 活跃涡管池（UpdateDustEddies/SampleEddyFlow 用）
	int32 EddyCursor = 0;             // 下一次复用的槽位
	float EddyAccum = 0.f;            // 涡核发射速率累加器（满 1 发一根）

	// ──【杂项】上一帧相机位置（判断相机移动/传送）、世界是否已构建完成、粒子累计时间、当前激活路线视图 ──
	FVector LastCamPos = FVector::ZeroVector;
	bool bWeatherBuilt = false;
	// ── P81-1 阴影 LOD 运行时状态：设置代次、运行时状态 key（高度档位<<8 | 车速档位）、冷却/采样计时、天体投影开关滞回状态 ──
	uint32 AppliedShadowLODGeneration = MAX_uint32;
	int32 ShadowLODStateKey = -1;
	int32 ShadowAltitudeLOD = 0;
	int32 ShadowSpeedBiasStep = 0;
	float ShadowLODCooldown = 0.f;
	float ShadowLODCheckTimer = 0.f;
	int8 SunShadowCasterState = -1;   // 1 太阳投影 / 0 不投影（夜间残余光只喂 SkyAtmosphere，不建方向光 VSM）
	int8 MoonShadowCasterState = -1;  // 1 月亮投影 / 0 不投影（仅夜间且太阳不投影时启用，避免两张方向光 VSM 同时渲染）
	// ── P81-2 阴影动态刷新频率控制状态：已写入组件的太阳/月亮方向与有效标记、刷新窗口累积器/间隔/频率、
	//    平滑帧耗时（ms）、日志计时与刷新/保持帧计数器 ──
	FVector AppliedSunLightDir = FVector::ZeroVector;
	FVector AppliedMoonLightDir = FVector::ZeroVector;
	bool bSunLightDirApplied = false;
	bool bMoonLightDirApplied = false;
	float ShadowRefreshAccum = 0.f;
	float ShadowRefreshInterval = 0.25f;
	float ShadowRefreshHz = 4.f;
	float ShadowFrameMsSmoothed = 16.67f;
	float ShadowRefreshLogTimer = 4.f;
	uint32 ShadowRefreshFrames = 0;
	uint32 ShadowSunRotationUpdates = 0;
	uint32 ShadowMoonRotationUpdates = 0;
	uint32 ShadowLightHeldFrames = 0;
	// P71-2: EndPlay 重入守卫（Destroy 路径可能重复进入）；true 后清场逻辑只跑一次 ──
	bool bEndPlayed = false;
	float ParticleTime = 0.f;
	int32 ActiveRouteView = -1;
	// P67-2：上次已实际重建路线视图（道路印痕/走廊/标记）的赛事下标（-2=尚未构建）；同赛事重复 ShowRoute 不再重建，避免菜单来回切导致卡顿
	int32 LastRouteBuiltFor = -2;
	// P76-2：车辆遍历缓存（非 UPROPERTY，只存 weak 指针；每 0.5s 重建一次）
	TArray<TWeakObjectPtr<AFuelVehicle>> VehicleCache;
	float VehicleCacheTimer = 0.f;
};
// ── P96 QA：游戏线程 Actor Tick 归因探针（FR_P96_TICKTIME=1 时 GameMode 每秒打印 [P96ACT]）──
enum EFuelP96Act : int32 { FP96A_MAP = 0, FP96A_WORLD, FP96A_VEH, FP96A_GM, FP96A_PC, FP96A_COUNT };
extern double GFuelP96ActSec[FP96A_COUNT];
extern int32 GFuelP96ActCalls[FP96A_COUNT];
struct FFuelP96Scope
{
	int32 I; double T0;
	explicit FFuelP96Scope(int32 InI) : I(InI), T0(FPlatformTime::Seconds()) {}
	~FFuelP96Scope() { GFuelP96ActSec[I] += FPlatformTime::Seconds() - T0; ++GFuelP96ActCalls[I]; }
};
