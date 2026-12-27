// ============================================================================
// 文件：FuelCopilot.h
// 所属模块：领航系统（Co-driver / Pace Notes，P44）
// 文件职责：
//   拉力赛领航员/路书系统的数据与算法接口（纯计算，不依赖 HUD 或渲染）：
//   - FFuelPaceNote：一条路书提示 = 赛道上的一个弯道，或一段“直道”（bStraight=true）：
//     弯道带入口/出口/弯心里程、总转角、最小半径、强度 1..6、特征修饰（短/长弯、收紧/放开）；
//     直道只带起止里程（用于在长直道上按 ≤400m 分段播报，保证路书足够密集）；
//   - FFuelPaceRoute：整条路线的 2m 等距重采样折线 + 累计里程 + 全部路书项（按赛事惰性构建并缓存）；
//   - FFuelCopilotState：运行时状态（存在 AFuelGameMode::Copilot 中，每帧由 HUD 绘制时推进）：
//     玩家沿路线的进度(米)、所在折线下标、相对中心线横向偏移(米)；
//   - FFuelPaceQuery：查询结果：当前路书项（弯道或直道分段）+ 距目标点距离 + 是否正在弯中 +
//     后续 3 个弯道项（不含直道分段）+ 是否已无路书；
//   - 命名空间 FFuelCopilot：GetRoute（构建/取缓存）、Update（用玩家位置更新状态）、Query（生成提示）。
//
// 算法概要（BuildRoute，P44b 加密版——路书尽可能详细）：
//   1. 取 FFuelTracks::Get(EventIdx) 的采样点（XY 转米），沿折线每 2 m 线性重采样得到 PtsM/DistM；
//      闭合环道（!Def.bOpen）从“曲率最小点”旋转起点，保证没有弯道跨过 0/总长 边界；
//   2. 在每个重采样点用 ±2 点（8m 弦）的航向差求带符号转向率 κ（rad/m，正=右转），再做 ±3 点（±6m）均值平滑；
//   3. 弯道检测：把连续同号且 |κ| ≥ 1/1200（半径 ≤ 1200m 的缓弯也算）的点归为一个弯道，中间允许 ≤4 点（8m）
//      的弱弯/近直间隔；累计转角 |θ| ≥ 7° 即记为有效路书（直道上的微小摆动忽略）；
//   4. 弯道参数：强度按最小转弯半径分级（≥420m→1 全油门缓弯；≥220m→2；≥110m→3；≥55m→4；≥26m→5；
//      <26m→6 发夹弯；总转角 ≥150° 至少 5、≥200° 记 6）；弧长 <26m 记“短弯”、>95m 记“长弯”；
//      弯前后半段转角对比判断“收紧 / 放开”；
//   5. 直道补全（P44b）：相邻弯道之间（以及起点到首弯、末弯到终点）的纯直道间隔 ≥110m 时，按每段
//      ≤400m 等分为若干“直道”路书项（如 3.3km 长直道 → 9 段“直道 ~370m”连续播报），
//      彻底消除“下一个路书在几公里外”的空窗；环道跨 0/总长 的直道间隔跳过不补；
//   6. 全程 O(N)（N≈2.6 万点），一次构建 <1ms，按赛事缓存（最多 FFuelEvents::Count() 条）。
//
// 运行时定位（Update）：
//   以玩家当前位置在折线上的局部窗口（上一帧游标 -20..+40 点 = -40m..+80m）内找最近点，避免交叉
//   路线处跳变；局部最近距离 > 60m（起步、传送、冲出路线）时退化为全局搜索；再投影到相邻线段得到
//   精确里程 ProgressM 与带符号横向偏移 LateralM（正=路线右侧）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "FuelTypes.h"

// ============================================================================
// FFuelPaceNote —— 一条路书（弯道，或 bStraight=true 的“直道”分段）
//   StartM/EndM/ApexM/MidM 均为沿路线的里程（米）；AngleDeg 带符号：正 = 右弯、负 = 左弯。
//   直道项：bStraight=true，Severity=0，AngleDeg=0，RadiusM=0，bShort/bLong/Modifier 均无效；
//           其 EndM 即下一弯的入口（或终点）。
// ============================================================================
struct FUELRACE_API FFuelPaceNote
{
	float StartM = 0.f;   // 弯道入口里程（开始打方向处，米）；直道项为直道段起点
	float EndM = 0.f;     // 弯道出口里程（米）；直道项为直道段终点（= 下一弯入口）
	float ApexM = 0.f;    // 弯心里程（曲率最大处，米；直道为 MidM）
	float MidM = 0.f;     // 弯中里程（StartM..EndM 中点，HUD/小地图标记用）
	float AngleDeg = 0.f; // 总航向变化（度，正 = 右弯，负 = 左弯）
	float RadiusM = 0.f;  // 弯道最小转弯半径（米）
	float LengthM = 0.f;  // 弯道弧长（米）= EndM - StartM；直道项为分段长度
	int32 Severity = 1;   // 强度 1..6（1 = 全油门缓弯/高速弯 … 6 = 发夹弯）；直道项为 0
	uint8 Modifier = 0;   // 特征修饰：0 无；1 收紧（越走越急）；2 放开（越走越缓）
	bool bStraight = false; // true = 直道分段（无方向/强度，用于长直道连续播报）
	bool bShort = false;  // 短弯（弧长 < 26m）
	bool bLong = false;   // 长弯（弧长 > 95m）
};

// ============================================================================
// FFuelPaceRoute —— 整条赛道的路书（惰性构建并缓存）
//   PtsM 为 2m 等距重采样的路线折线（XY，单位米），DistM[i] 为 PtsM[i] 处的累计里程（米）。
//   bLoop=true 时 PtsM[N-1] → PtsM[0] 之间还有一段闭合段，LengthM 为完整一圈的长度。
// ============================================================================
struct FUELRACE_API FFuelPaceRoute
{
	TArray<FVector2D> PtsM;      // 2m 等距重采样折线（米，XY）
	TArray<float> DistM;         // 累计里程（米），与 PtsM 等长且严格递增
	float LengthM = 0.f;         // 路线总长（米）
	float StepM = 2.f;           // 重采样步长（米），DistM 的均匀间距
	bool bLoop = false;          // 是否闭合环道（环道在 DistM.Last() 与 LengthM 之间仍有闭合段）
	TArray<FFuelPaceNote> Notes; // 全部弯道路书（按 StartM 升序，互不重叠）
};

// ============================================================================
// FFuelCopilotState —— 领航运行时状态（存在 AFuelGameMode::Copilot 中）
// ============================================================================
struct FUELRACE_API FFuelCopilotState
{
	int32 EventIdx = -1;   // 当前状态所属的赛事索引（与 SelectedEvent 不一致时自动重新定位）
	int32 Cursor = 0;      // 玩家在 PtsM 上的最近点下标（局部窗口搜索的起点）
	float ProgressM = 0.f; // 玩家沿路线的进度（米，0..LengthM）
	float LateralM = 0.f;  // 相对路线中心线的横向偏移（米，正 = 路线右侧，负 = 左侧）
	bool bValid = false;   // 是否已成功定位（未定位/无路线时为 false）
};

// ============================================================================
// FFuelPaceQuery —— 一次路书查询的结果（HUD 每帧调用 FFuelCopilot::Query 得到）
//   目标点口径：弯道项 = 弯入口 StartM；直道项 = 直道终点 EndM（即下一弯入口），
//   因此面板上的距离数字始终在倒计时“还有多远到下一个动作”。
// ============================================================================
struct FUELRACE_API FFuelPaceQuery
{
	int32 CurIndex = -1;                     // 当前目标路书项在 Notes 中的下标（-1 = 前方无路书/已到终点）
	float CurDistM = 0.f;                    // 距当前目标点的剩余距离（米，≥0；已在弯中为 0）
	bool bInCorner = false;                  // 是否正在当前目标弯中（ProgressM ∈ [StartM, EndM]，直道项恒为 false）
	bool bRouteDone = false;                 // 开放赛道：身后已无路书项（可提示终点距离）
	int32 Count = 0;                         // 已填充的后续路书项数量（0..3，均为弯道项）
	int32 UpIndex[3] = { -1, -1, -1 };       // 后续弯道项在 Notes 中的下标
	float UpDistM[3] = { 0.f, 0.f, 0.f };    // 距后续弯道入口 StartM 的剩余距离（米）
};

// ============================================================================
// 命名空间 FFuelCopilot —— 领航系统对外接口
// ============================================================================
namespace FFuelCopilot
{
	// 取得（必要时构建并缓存）指定赛事的路书；赛事非法或无路线时返回 nullptr
	const FFuelPaceRoute* GetRoute(int32 EventIdx);

	// 用玩家当前位置（厘米）更新领航状态（局部窗口搜索 + 偏离 >60m 时全局兜底 + 线段投影求精确里程/横向偏移）
	void Update(int32 EventIdx, const FVector& PosCm, FFuelCopilotState& St);

	// 按给定路线与进度生成当前/后续路书提示
	void Query(const FFuelPaceRoute& R, float ProgressM, FFuelPaceQuery& Out);
}