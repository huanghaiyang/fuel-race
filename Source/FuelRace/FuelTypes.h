// ============================================================================
// 文件：FuelTypes.h
// 所属模块：基础类型 / 全局数据接口（Core Types）
// 文件职责：
//   定义整个游戏共享的数据类型、常量与查询接口，是各模块（GameMode / World /
//   Vehicle / HUD / Graphics）之间最基础的一层契约。全部为纯数据或函数声明，
//   具体实现分散在 FuelTypes.cpp / FuelTypesData.cpp / FuelTypesTerrain.cpp /
//   FuelTypesTuning.cpp 中。
// 主要内容：
//   1. 枚举：天气 EFuelWeather、游戏流程 EFuelFlow、生物群系/赛段 EFuelBiome；
//   2. 数据结构：车辆规格 FVehicleSpec、赛事定义 FFuelEventDef、赛道采样 FTrackData；
//   3. 全局常量命名空间 FuelConst（主世界 + 西奈 40km 地图参数、QA 网格参数）；
//   4. 命名空间接口：FFuelTerrain（地形高度/法线/颜色/抓地/雪量/生物群系及西奈专用查询）、
//      FFuelTracks（赛事赛道采样与路径点）、FFuelEvents（赛事表）、FFuelVehicles（车辆表）、
//      FFuelText（文本格式化）；
//   5. P16 调校系统：FuelTune（8 个调校滑块）、FVehicleTuning（解码后的物理修正）、
//      FuelParts（模块化零件槽位）、FFuelEventEnv（赛前环境覆盖）、FuelEnv（环境 UI 文案/档位）。
// 坐标约定：
//   - 世界坐标单位统一为厘米（cm），X 向东、Y 向北、Z 向上；
//   - 西奈地图内部常用“本地米”（lx, ly ∈ [-20000, 20000]），
//     换算：WorldCm = (SinaiOriginXCm + lx*100, ly*100)，见 SinaiLocalToWorldCm / SinaiWorldToLocalM。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "FuelTypes.generated.h"

UENUM(BlueprintType)
// ============================================================================
// 天气类型
//   Clear     晴天（默认）
//   Sandstorm 沙尘暴（能见度下降、沙粒吹打屏幕、风沙粒子增强）
//   Thunder   雷雨（更暗的天空、雨水、湿滑抓地）
//   Blizzard  暴风雪（雪覆盖、低能见度）
// ============================================================================
enum class EFuelWeather : uint8
{
	Clear,
	Sandstorm,
	Thunder,
	Blizzard
};

UENUM(BlueprintType)
// ============================================================================
// 游戏流程状态机（由 AFuelGameMode 驱动，HUD/输入/物理都按当前状态分支）
//   Menu      主菜单（车辆/环境设置、选赛事）
//   Countdown 发车倒计时（车辆锁定、可看仪表）
//   Racing    正式比赛计时中
//   Paused    暂停菜单
//   Results   完赛结算
//   FreeRide  自由探索（无计时，收集燃料缓存）
//   Loading   P5 资源加载 / 世界构建管线（加载画面）；玩家确认开赛后才进入
// ============================================================================
enum class EFuelFlow : uint8
{
	Menu,
	Countdown,
	Racing,
	Paused,
	Results,
	FreeRide,
	/** P5: resource loading / world build pipeline (loading screen). Only entered when the player commits to play. */
	Loading
};

UENUM(BlueprintType)
// ============================================================================
// 生物群系 / 赛段区域标识
//   Hub..Alpine              主世界（Prime Ridge）通用群系
//   SinaiStart..SinaiCity    西奈沙漠拉力赛 SS1..SS10 共 10 个赛段区域，
//                            用于地表材质混合、提示文案与赛段命名
// ============================================================================
enum class EFuelBiome : uint8
{
	Hub,
	Dunes,
	Canyon,
	Basalt,
	Alpine,
	// Sinai desert rally raid zones (SS1 .. SS10)
	SinaiStart,
	SinaiDunes,
	SinaiCanyon,
	SinaiCoast,
	SinaiWadi,
	SinaiSalt,
	SinaiMountain,
	SinaiMaze,
	SinaiGravel,
	SinaiCity
};

USTRUCT(BlueprintType)
// ============================================================================
// 车辆规格定义（3 台可选车的静态参数表，数据见 FuelTypesData.cpp）
//   Name/ClassLabel/Tagline  显示名、级别标签、宣传语
//   BodyAsset/WheelAsset     车体/车轮网格资源名
//   其余为物理参数（质量、引擎加速、极速、操控、抓地、悬挂弹簧/阻尼、几何尺寸、惯性等）
//   StatXxx 为 UI 星级条显示的文本，Colors/ColorNames 为涂装颜色表
// ============================================================================
struct FVehicleSpec
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() FString ClassLabel;
	UPROPERTY() FString Tagline;
	UPROPERTY() FString BodyAsset;
	UPROPERTY() FString WheelAsset;
	// ── 物理参数：质量(kg)、引擎加速度(m/s²)、氮气加速度、极速(m/s)、操控系数、抓地系数 ──
	UPROPERTY() float Mass = 1400.f;
	UPROPERTY() float EngineAccel = 11.f;
	UPROPERTY() float BoostAccel = 7.f;
	UPROPERTY() float TopSpeed = 56.f;
	UPROPERTY() float Handling = 1.f;
	UPROPERTY() float Grip = 1.f;
	// ── 悬挂与几何：弹簧刚度(N/m)、阻尼、自然长度(m)、车轮半径(m)、前/后轴纵向位置(m)、半轮距(m) ──
	UPROPERTY() float SpringK = 46000.f;
	UPROPERTY() float SpringC = 4800.f;
	UPROPERTY() float RestLength = 0.42f;
	UPROPERTY() float WheelRadius = 0.46f;
	UPROPERTY() float FrontAxle = 1.55f;
	UPROPERTY() float RearAxle = -1.50f;
	UPROPERTY() float TrackHalf = 0.92f;
	// ── 氮气容量、绕 X/Y/Z 三轴转动惯量（翻滚/俯仰/偏航） ──
	UPROPERTY() float BoostCapacity = 100.f;
	UPROPERTY() float RollInertia = 1800.f;
	UPROPERTY() float PitchInertia = 3000.f;
	UPROPERTY() float YawInertia = 2300.f;
	// ── UI 展示：加速/极速/抓地/操控 四项星级文本，以及涂装颜色数组与颜色名称数组 ──
	UPROPERTY() FString StatAccel;
	UPROPERTY() FString StatSpeed;
	UPROPERTY() FString StatGrip;
	UPROPERTY() FString StatHandling;
	UPROPERTY() TArray<FLinearColor> Colors;
	UPROPERTY() TArray<FString> ColorNames;
};

USTRUCT(BlueprintType)
// ============================================================================
// 赛事定义（Event）
//   既支持闭合环道（ControlMeters 首尾相接、绕圈），也支持点对点开放赛（bOpen = true，
//   西奈拉力赛即为开放赛：控制点 0 为起点、最后一个控制点为终点，途经 GateControls 处的门）。
//   数据见 FuelTypesData.cpp 的 FFuelEvents。
// ============================================================================
struct FFuelEventDef
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() FString Subtitle;
	UPROPERTY() FString Description;
	UPROPERTY() EFuelWeather Weather = EFuelWeather::Clear;
	UPROPERTY() int32 Laps = 1;
	UPROPERTY() float ParGold = 120.f;
	UPROPERTY() float ParSilver = 140.f;
	UPROPERTY() float ParBronze = 165.f;
	UPROPERTY() float RewardGold = 3000.f;
	UPROPERTY() FLinearColor Accent = FLinearColor(1.f, 0.35f, 0.05f);
	UPROPERTY() FString WeatherName;
	// Closed Catmull-Rom control loop in metres (X east, Y north).
	// Open events (bOpen) use a plain Catmull-Rom chain: control 0 is the start, the last control is the finish.
	// ── 路线控制点（单位：米，X 向东、Y 向北）。闭合赛为 Catmull-Rom 控制环；开放赛为开放控制链 ──
	TArray<FVector2D> ControlMeters;
	// Open point-to-point rally event: no lap wrap, progress runs from the start grid to the finish line.
	// ── 开放点对点赛事标记（不绕圈，进度从发车格到终点线）；GateRadiusCm：检查点/门的触发半径（厘米）；GateControls：带门的控制点下标（按行进顺序，最后一项为终点线） ──
	bool bOpen = false;
	float GateRadiusCm = 3600.f;
	// Control indices carrying a gate, in driving order. The final entry is the finish line.
	TArray<int32> GateControls;
	// Stage display names ("SS1 · ...") for open events.
	// ── 开放赛事各赛段显示名（如 "SS1 · 海湾起点"） ──
	TArray<FString> StageNames;
};

// ============================================================================
// 赛道路径采样数据（由 FFuelTracks::Get 返回，供车辆进度判定、HUD 小地图、AI 寻路使用）
//   Samples          采样点世界坐标（厘米，含雕刻后的高度）
//   SampleDirs       每个采样点的 XY 单位切向（前进方向）
//   SampleDistances  每个采样点的累计里程（米）
//   ControlToSample  控制点下标 -> 最近采样点下标（用于查门/分段）
//   LengthMeters     赛道总长度（米）
// ============================================================================
struct FTrackData
{
	TArray<FVector> Samples;       // cm, world XYZ including carved height
	TArray<FVector> SampleDirs;    // unit XY tangent
	TArray<float> SampleDistances; // cumulative metres
	TArray<int32> ControlToSample;
	float LengthMeters = 0.f;
};

// ============================================================================
// P56 检查点拱门锚点（FFuelTracks::GateAnchor 的返回值）
//   PosCm      锚点世界坐标：XY 在路线上；Z = ±8.5m 两立柱地面高度的中点（门架落地时再下沉，见 FuelSinaiProps）
//   Dir        锚点处路线单位切向（XY）
//   GlonPct    纵向坡度（沿路线 ±7m 高差 / 14m，%）
//   GcrossPct  横向坡度（左右 ±8.5m 立柱高差 / 17m，%）
//   LegGapM    中心与两立柱处地面高差的最大值（米）
//   DsM        相对门控制点的沿线偏移（米，正 = 前进方向；0 = 控制点原地）
//   RollDeg    让横梁贴合 ±8.5m 横坡所需的绕切线滚转角（度，仅日志参考；实际摆放按各自立柱跨距重算）
//   bCrest     是否坡顶：中心比前后 ±4m 都高，且至少高出 15cm
//   Tier       0 = ±30m 内即找到平地；1 = 搜索窗（±120m 内且不越过相邻门）内找到平地；2 = 全窗取坡度最小折中
// ============================================================================
struct FGateAnchor
{
	FVector PosCm = FVector::ZeroVector;
	FVector Dir = FVector::ForwardVector;
	float GlonPct = 0.f;
	float GcrossPct = 0.f;
	float LegGapM = 0.f;
	float DsM = 0.f;
	float RollDeg = 0.f;
	bool bCrest = false;
	bool bValid = false;
	int32 Tier = 2;
};

// ============================================================================
// 全局常量（编译期）
//   主世界（Prime Ridge）尺寸：WorldHalfCm 半边长、PlayHalfCm 可玩半边长、TerrainCells 地形格数、VistaCount 远景数量、HubGroundOffsetCm 基地地面抬高
//   西奈地图：坐标原点/半边长/可玩半边长/地形格数（2049² 顶点，约 19.5m 一格）/X 阈值/赛段数
// ============================================================================
namespace FuelConst
{
	constexpr float WorldHalfCm = 130000.f;
	constexpr float PlayHalfCm = 111000.f;
	constexpr int32 TerrainCells = 300;
	constexpr int32 VistaCount = 12;
	constexpr float HubGroundOffsetCm = 860.f;

	// Sinai desert rally map (Event 0). Local metres (lx, ly) -> world cm (SinaiOriginXCm + lx*100, ly*100).
	// 40 km x 40 km open desert: the origin sits far enough east that the whole square (including the
	// south-west Red Sea shelf) stays clear of Prime Ridge and satisfies IsSinaiX().
	// ── 西奈 40km×40km 开放沙漠（Event 0）：原点放在世界 X=22km 处，保证整块地图（含西南红海陆架）
	//    远离主世界 Prime Ridge 并满足 IsSinaiX() 判定；本地米 (lx,ly) -> 世界厘米 (SinaiOriginXCm + lx*100, ly*100) ──
	constexpr float SinaiOriginXCm = 2200000.f;   // 22 km east of world origin
	constexpr float SinaiHalfCm = 2000000.f;      // 40 km x 40 km terrain (local lx, ly in [-20000, 20000] m)
	constexpr float SinaiPlayHalfCm = 1990000.f;  // drivable half extent (rim wall sits inside this)
	constexpr int32 SinaiTerrainCells = 2048;     // 2049^2 verts (~19.5 m cells == Content/Data/SinaiHeight.bin nodes)
	constexpr float SinaiThresholdXCm = 160000.f; // world X above this belongs to the Sinai map
	constexpr int32 SinaiStageCount = 10;
	// ── P72 赛事车手规模：总车手上限 16（1 玩家 + 最多 15 名 AI），下限 2（单车对 1 名 AI），默认 4（兼容旧档 1 玩家 + 3 AI）──
	constexpr int32 MinDrivers = 2;
	constexpr int32 MaxDrivers = 16;
	constexpr int32 DefaultDrivers = 4;
	// Dev QA matrix on the 40 km Sinai map: 1 km cells, columns A..AN (local lx -20000..20000 m),
	// rows 1..40 (row 1 = north, ly 19000..20000 m down to row 40 = ly -20000..-19000 m).
	// ── QA 巡检网格：40km 地图按 1km 格子划分，列 A..AN（lx -20000..20000 m），行 1..40（第 1 行在最北 ly 19000..20000 m） ──
	constexpr int32 SinaiGridCols = 40;
	constexpr int32 SinaiGridRows = 40;
	constexpr float SinaiGridCellCm = 100000.f;
	constexpr float SinaiGridMinLxM = -20000.f;
	constexpr float SinaiGridMaxLyM = 20000.f;
}

// ============================================================================
// 地形查询接口（FFuelTerrain）
//   高度/法线/颜色/赛道路面遮罩/抓地/雪量/生物群系/水面高度；
//   Sinai* 为西奈 40km 地图专用查询（解析高度、渲染网格高度、分层权重、盐碱权重、顶点融合采样、
//   抓地/路面遮罩/地表名、路面半宽、最近赛道、本地/世界坐标互换、QA 网格名与格心）。
// ============================================================================
namespace FFuelTerrain
{
	// 原始解析高度（主世界，未雕刻路面）；HeightCm 为含赛道雕刻后的最终高度；NormalAt 返回单位法线；ColorAt 返回地表颜色；TrackMaskAt 返回赛道路面遮罩 0..1；GripAt 抓地系数；SnowAmountAt 积雪量 0..1；BiomeAt 所属生物群系；BiomeName 本地化名；WaterLevelCm 水面高度
	float RawHeightCm(float X, float Y);
	float HeightCm(float X, float Y);
	FVector NormalAt(float X, float Y);
	FLinearColor ColorAt(float X, float Y);
	float TrackMaskAt(float X, float Y);
	float GripAt(float X, float Y);
	float SnowAmountAt(float X, float Y);
	EFuelBiome BiomeAt(float X, float Y);
	FString BiomeName(EFuelBiome Biome);
	float WaterLevelCm();

	// ---- Sinai rally map helpers (all coordinates are world cm unless prefixed Local, which use local metres) ----
	// 判断世界坐标 X 是否落在西奈地图范围（X > SinaiThresholdXCm）
	bool IsSinaiX(float X);
	// 西奈地图解析高度（原始高度场）
	float SinaiRawHeightCm(float X, float Y);
	// Height of the rendered Sinai terrain mesh (piecewise-linear 451x451 grid) at world cm (X, Y). Ribbons,
	// ground overlays and props use this so they sit flush on the visible triangles instead of the analytic surface.
	// 西奈“渲染网格”高度：在 4097×4097 高度场网格上做双线性/三角插值，得到屏幕上实际可见地形的表面高度；道路带、地面贴片与摆件都用它对齐，避免与解析高度错位造成穿模或悬浮
	float SinaiMeshHeightCm(float X, float Y);
	// P79：始终返回 P71 近景细网格高度（SinaiGridCmImpl，4097² 细格三角插值）；BuildOverlays / 沙暴沙床等需与
	// 可见近景细面严格对齐的静态/半静态网格使用，避免构建早于 P71 patch 激活时拿到粗网格高度而被细面埋成碎块。
	float SinaiFineHeightCm(float X, float Y);
	// 西奈地表颜色（顶点色/材质混合用）
	FLinearColor SinaiColorAt(float X, float Y);
	// Seven surface blend weights packed for M_SinaiTerrain: Dune, Coast, Canyon, Wadi, Salt, Gravel, Rubble.
	// 西奈地表 7 层混合权重（打包给材质 M_SinaiTerrain）：0 沙丘 Dune、1 海岸 Coast、2 峡谷 Canyon、3 干谷 Wadi、4 盐碱 Salt、5 砾石 Gravel、6 碎石堆 Rubble
	void SinaiLayerWeightsAt(float X, float Y, float OutW[7]);
	/** P28: sabkha / salt-crust weight (0..1) used by the scatter streamer: the salt pan around the SS6 stage line
	 *  (same 125..195 m falloff as layer 4 of SinaiWeightsCore) carries no plants and only sparse rocks / giant rocks;
	 *  the edge fades out smoothly over that 70 m band. */
	// 盐碱（sabkha）权重 0..1：SS6 盐盘周边 125..195 m 衰减带内为 1，边缘 70 m 带内平滑渐变为 0；散布系统据此在盐碱地禁止植物、只稀疏摆岩石/巨型岩石
	float SinaiSaltWeight(float X, float Y);
	// P8: fused per-vertex sample for terrain baking — layer weights + colour from a single 10-stage distance pass.
	// Thread-safe once the game thread has called SinaiLayerWeightsAt/SinaiColorAt once (lazy geometry warm-up).
	// P8 地形烘焙用的融合采样：一次 10 级距离计算同时给出 7 层权重与地表颜色（线程安全：主线程调用过一次后即可并行调用）
	void SinaiVertexAt(float X, float Y, float OutW[7], FLinearColor& OutColor);
	// 西奈地面抓地系数、赛道路面遮罩、地表类型名（中文/英文由本地化决定）、某赛段路面半宽（厘米）
	float SinaiGripAt(float X, float Y);
	float SinaiTrackMaskAt(float X, float Y);
	FString SinaiSurfaceName(float X, float Y);
	float SinaiRoadHalfWidthCm(int32 StageIdx);
	// 查询距 (X,Y) 最近的赛道所属赛段下标与距离（厘米）
	void SinaiNearest(float X, float Y, int32& OutStage, float& OutDistCm);
	// P66-4：一次遍历同时给出最近赛段/距离（厘米）与赛道路面遮罩（= SinaiTrackMaskAt，0..1）；带赛段 AABB 剪枝，比 SinaiNearest + SinaiTrackMaskAt 两次全量遍历快数倍
	void SinaiNearestAndMask(float X, float Y, int32& OutStage, float& OutDistCm, float& OutMask);
	// 西奈本地米坐标 (lx,ly) -> 世界厘米坐标（X = SinaiOriginXCm + lx*100，Y = ly*100，Z 直接传入厘米）
	FVector SinaiLocalToWorldCm(float LX, float LY, float ZCm = 0.f);
	// 世界厘米 -> 西奈本地米坐标（SinaiLocalToWorldCm 的逆变换）
	FVector2D SinaiWorldToLocalM(const FVector& WorldCm);
	// Dev QA matrix helpers: cell id ("Q10") of a world point, and the centre (world cm) of a cell id.
	// QA 网格命名：世界坐标 -> 格子名（如 "Q10"）；SinaiGridCenterCm 为反向查询（格子名 -> 格子中心世界厘米坐标）
	FString SinaiGridNameCm(float X, float Y);
	bool SinaiGridCenterCm(const FString& CellName, float& OutX, float& OutY);
}

// ============================================================================
// 赛事赛道采样接口（FFuelTracks）
//   EnsureInit 惰性初始化全部赛道采样；Get 取指定赛事；SetActiveEvent/GetActiveEvent 记录
//   当前激活赛事（西奈几何驱动赛段采样与地表分层）；其余为采样点查询、控制点位置/方向、
//   两点间插值、是否开放赛、门数量与门对应控制点下标。
// ============================================================================
namespace FFuelTracks
{
	void EnsureInit();
	const FTrackData& Get(int32 EventIdx);
	// Event whose Sinai geometry drives stage samplers / terrain layer lookups (set by AFuelGameMode::StartEvent).
	void SetActiveEvent(int32 EventIdx);
	int32 GetActiveEvent();
	bool IsSinaiEvent(int32 EventIdx);
	int32 NearestSampleIndex(int32 EventIdx, const FVector& Pos);
	FVector ControlPosCm(int32 EventIdx, int32 ControlIdx);
	FVector ControlDir(int32 EventIdx, int32 ControlIdx);
	FVector RoutePointCm(int32 EventIdx, int32 ControlIdx, float Fraction);
	bool IsOpen(int32 EventIdx);
	int32 GateCount(int32 EventIdx);
	int32 GateControl(int32 EventIdx, int32 GateIdx);
	// P56：检查点拱门选址（平地优先、坡顶加成、绝不落在明显斜坡腰上；结果按赛事+控制点缓存并打印 [FR-GATE] 日志）
	const FGateAnchor& GateAnchor(int32 EventIdx, int32 ControlIdx);
	FVector GateAnchorPosCm(int32 EventIdx, int32 ControlIdx);
	FVector GateAnchorDir(int32 EventIdx, int32 ControlIdx);
}

// 赛事表接口：All 返回全部赛事定义，Get 按索引取单个，Count 返回数量（数据在 FuelTypesData.cpp）
namespace FFuelEvents
{
	const TArray<FFuelEventDef>& All();
	const FFuelEventDef& Get(int32 Index);
	int32 Count();
}

// 车辆表接口：All 返回全部车辆规格，Get 按索引取单个，Count 返回数量（数据在 FuelTypesData.cpp）
namespace FFuelVehicles
{
	const TArray<FVehicleSpec>& All();
	const FVehicleSpec& Get(int32 Index);
	int32 Count();
}

// ============================================================================================
// P72: paint finishes (车漆质感) and shared paint helpers
//   质感通过既有材质参数实现：PBR 路径走 M_FuelVehiclePBR 的 MetallicScale/MetallicAdd/RoughnessScale/
//   RoughnessMin（基线 0=原厂金属，数值与 P65 完全一致，保证不回退金属质感与不变黑基线）；
//   参数化兜底路径走 M_FuelParam 的 Metallic/Roughness/EmissiveStrength。
// ============================================================================================
namespace FuelPaint
{
	// ── 一种车漆质感的材质参数集：PBR 路径调制金属度/粗糙度，参数化兜底路径直接给金属度/粗糙度/自发光 ──
	struct FFinishEntry
	{
		FString Name;
		// M_FuelVehiclePBR 金属/粗糙度调制（P85 基线：MetallicScale=0.50 / MetallicAdd=0.48 / RoughnessScale=0.58 / RoughnessMin=0.28）
		float MetallicScale = 0.50f;
		float MetallicAdd = 0.48f;
		float RoughnessScale = 0.58f;
		float RoughnessMin = 0.28f;
		// M_FuelParam 兜底路径：金属度、粗糙度、自发光强度
		float ParamMetallic = 0.48f;
		float ParamRoughness = 0.35f;
		float ParamEmissive = 0.f;
	};

	/** Number of paint finishes (0 = stock metallic, the P65 baseline). */
	// 质感数量（0=原厂金属，即 P65 基线）
	int32 FinishCount();
	/** Finish definition by index (clamped). */
	// 按下标取质感定义（越界夹到 0）
	const FFinishEntry& GetFinish(int32 Index);
	/** Localised finish display name. */
	// 质感本地化显示名
	FString FinishName(int32 Index);
	/** Clamp a finish index to the legal range. */
	// 把质感下标夹到合法范围
	int32 ClampFinish(int32 Index);
}

// 文本工具：天气名、用时格式化（如 "01:23.45"）、西奈赛段名（"SS3 · 岩石峡谷"，下标夹到 0..9）
namespace FFuelText
{
	FString WeatherName(EFuelWeather Weather);
	FString FormatTime(float Seconds);
	// "SS3 · ROCK CANYON" style stage label for the Sinai event (clamped 0..9).
	FString StageName(int32 StageIdx);
}

// ============================================================================================
// P16: Vehicle tuning (garage setup), modular part slots, and pre-event environment setup
// ============================================================================================
struct FVehicleTuning;
// ============================================================================
// P16 车库调校（FuelTune）
//   每台车有 8 个归一化滑块（0..1，0.5 = 原厂中点），对应 ESlider：
//     Power 引擎加速倍率 0.85..1.15；TopSpeed 极速(主减速比) 0.92..1.08；
//     Grip 轮胎抓地 0.85..1.15；Steering 转向锁角/操控 0.85..1.15；
//     RideHeight 离地高度偏移 -3..+3 cm；SpringRate 弹簧刚度 0.80..1.30；
//     AntiRoll 防倾杆 0.70..1.40；Boost 氮气 0.85..1.15
//   函数：ValueFromNorm 归一化值->物理值；DeltaFromNorm ->-1..+1 偏差；FormatNorm 生成 UI 文本；
//        SliderName 本地化行名；PresetCount/PresetName/PresetValues/MatchPreset 预设；
//        DecodeTuning 把 8 滑块+空气套件选项解码为 FVehicleTuning；NormalizeTuningArrays 修正存档数组长度并夹值。
// ============================================================================
namespace FuelTune
{
	constexpr int32 NumSliders = 8;
	constexpr float DefaultNorm = 0.5f;

	// 8 个调校滑块枚举（取值即滑块下标；Count 为数量）
	enum ESlider
	{
		Power = 0,     // EngineAccel multiplier            0.85 .. 1.15
		TopSpeed,      // TopSpeed multiplier (final drive) 0.92 .. 1.08
		Grip,          // tyre grip multiplier              0.85 .. 1.15
		Steering,      // steering lock / handling          0.85 .. 1.15
		RideHeight,    // rest length offset                -3.0 .. +3.0 cm
		SpringRate,    // spring rate multiplier            0.80 .. 1.30
		AntiRoll,      // anti-roll bar multiplier          0.70 .. 1.40
		Boost,         // nitro boost multiplier            0.85 .. 1.15
		Count
	};

	/** Normalised slider value (0..1, 0.5 = stock) -> physical value: a multiplier, or cm for RideHeight. */
	// 归一化滑块值（0..1，0.5=原厂）-> 物理值：倍率系数（RideHeight 为厘米偏移）
	float ValueFromNorm(int32 Idx, float Norm);
	/** Normalised slider value (0..1) -> signed display ratio (-1..+1) around the stock centre. */
	// 归一化滑块值 -> 相对原厂的带符号偏差（-1..+1），供 UI 显示进度条
	float DeltaFromNorm(int32 Idx, float Norm);
	/** Normalised slider value -> percentage shown in the UI (e.g. 1.07 -> "107%", RideHeight -> "+1.5 cm"). */
	// 生成 UI 显示文本（如 1.07 -> "107%"，RideHeight -> "+1.5 cm"）
	FString FormatNorm(int32 Idx, float Norm);
	/** Localised slider row name. */
	// 滑块行的本地化名称
	FString SliderName(int32 Idx);

	// 调校预设数量 / 预设名 / 读取某预设的 8 个归一化值 / 判断当前 8 个值是否匹配某个预设（返回预设下标，-1 为自定义）
	int32 PresetCount();
	FString PresetName(int32 PresetIdx);
	/** Normalised values for one preset (8 entries). */
	void PresetValues(int32 PresetIdx, float Out[NumSliders]);
	/** True when the 8 normalised values equal a preset's values. */
	int32 MatchPreset(const float* Norms);

	/** Decodes the 8 normalised sliders + equipped aero pack option into physical modifiers. */
	// 将 8 个归一化滑块值 + 已装空气套件选项解码成物理修正量 FVehicleTuning
	FVehicleTuning DecodeTuning(const float* Norms, int32 AeroOption);
	/** Resizes / clamps the persisted tuning (3 x 8) and part option (3 x 6) arrays. */
	// 修正存档中的调校数组（3 车 × 8 滑块）与零件数组（3 车 × 6 槽位）的长度并把数值夹到合法范围
	void NormalizeTuningArrays(TArray<float>& VehicleTune, TArray<int32>& VehicleParts, int32 VehicleCount);
}

/** Physical modifiers decoded from the garage tuning sliders (+ equipped part packs). */
struct FVehicleTuning
{
	// ============================================================================
	// 车库调校解码后的物理修正量（乘在车辆规格/物理参数上）
	//   Power/TopSpeed/Grip/Steering/SpringRate/AntiRoll/Boost 为倍率，RideHeightCm 为离地高度偏移（cm）
	//   SpringCDamp 为由弹簧刚度推导的阻尼倍率，MassScale 为轻量化套件带来的质量倍率
	// ============================================================================
	float Power = 1.f;
	float TopSpeed = 1.f;
	float Grip = 1.f;
	float Steering = 1.f;
	float RideHeightCm = 0.f;
	float SpringRate = 1.f;
	float AntiRoll = 1.f;
	float Boost = 1.f;
	// derived
	float SpringCDamp = 1.f;
	float MassScale = 1.f;
};

// ============================================================================
// P16 模块化零件槽位（FuelParts）
//   每台车 6 个槽位：Engine 引擎 / Tires 轮胎 / Nitro 氮气（这三项复用旧升级等级 0..3）、
//   Suspension 悬挂长行程套件、AeroKit 车顶套件（0 原厂 / 1 轻量化）、BodyKit 车身套件（预留）。
//   函数：OptionCount 某槽位可选项数、SlotName/OptionName/OptionDesc 本地化文案、
//        UpgradeTrackForSlot 槽位对应的升级轨道（0..2，非升级槽返回 -1）、
//        MeshSlotCount/MeshSlotName 每台车的分件网格槽（SM_<Car>_<Slot>，需与 Blender 分件代理一致）、
//        AccessoryMeshSlot 可拆卸附件网格槽（轻量化套件时隐藏）。
// ============================================================================
namespace FuelParts
{
	// 零件槽位枚举：Engine/Tires/Nitro 复用升级等级，Suspension/AeroKit/BodyKit 为 P16 新增模块化零件
	enum ESlot
	{
		Engine = 0,     // stock engine (level = upgrade lv)
		Tires,          // stock tyres (level = upgrade lv)
		Nitro,          // stock nitrous (level = upgrade lv)
		Suspension,     // factory long-travel kit
		AeroKit,        // roof kit / wing: 0 = stock pack, 1 = lightweight (stripped, -18 kg)
		BodyKit,        // factory bodywork (reserved for future body kits)
		Count
	};

	int32 OptionCount(int32 Slot);
	FString SlotName(int32 Slot);
	FString OptionName(int32 Slot, int32 Option);
	FString OptionDesc(int32 Slot, int32 Option);
	/** True when the slot maps to an existing upgrade track (Engine/Tires/Nitro) and can be levelled in the garage. */
	int32 UpgradeTrackForSlot(int32 Slot);

	/** Modular part mesh slots loaded per vehicle (SM_<Car>_<Slot>). Must mirror the Blender PartProxy slots. */
	int32 MeshSlotCount();
	const TCHAR* MeshSlotName(int32 MeshSlotIndex);
	/** Index of the removable accessory slot inside MeshSlotCount() (hide it for the lightweight aero pack). */
	int32 AccessoryMeshSlot();
}

/** P16: pre-event environment override edited on the Event Setup screen (persisted in the save game). */
// ============================================================================
// P16 赛前环境覆盖（在 Event Setup 页面编辑，存入存档 FFuelEventEnv 字段）
//   bCustom=false 时沿用赛事签名的时间/天气；true 时用下列自选参数：
//   Hour 0..24 开赛时刻；Weather 天气；CloudBias 云量偏移 -0.4..+0.5；
//   WindScale 风力倍率 0.5..1.5；Tornado 龙卷风 0 关/1 标准/2 强；
//   TimeScale P28 昼夜时间流速倍率（0 冻结时钟，1 正常 24 分钟一天，最大 32 倍）
// ============================================================================
struct FFuelEventEnv
{
	bool bCustom = false;          // false: follow the event's signature hour & weather
	float Hour = 8.4f;             // 0..24
	EFuelWeather Weather = EFuelWeather::Clear;
	float CloudBias = 0.f;         // -0.4 .. +0.5 added to the weather's cloud coverage
	float WindScale = 1.f;         // 0.5 .. 1.5
	int32 Tornado = 1;             // 0 off, 1 standard, 2 strong
	float TimeScale = 1.f;         // P28: day-cycle speed multiplier (0 = frozen clock, 1 = normal 24 min day, up to 32x)
};

// 环境设置 UI 辅助：龙卷风档位数量/名称、时刻格式化（"08:24"）、时段名（黎明/上午/正午/下午/黄昏/夜晚）、P28 时间流速档位（步进数量/取值/按值查下标/显示名）
namespace FuelEnv
{
	int32 TornadoModeCount();
	FString TornadoModeName(int32 Mode);
	/** "08:24" style clock text for the Event Setup row. */
	FString FormatHour(float Hour);
	/** Localised day-phase label (DAWN / MORNING / MIDDAY / AFTERNOON / DUSK / NIGHT). */
	FString PhaseName(float Hour);
	/** P28: Event Setup "TIME SPEED" steps (0x paused, 1x … 32x) for the day-cycle multiplier. */
	int32 TimeScaleStepCount();
	float TimeScaleStep(int32 Index);
	int32 TimeScaleStepIndex(float Scale);
	FString TimeScaleName(float Scale);
}