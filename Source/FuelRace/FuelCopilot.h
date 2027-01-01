// ============================================================================
// 文件：FuelCopilot.h
// 所属模块：领航系统（Co-driver / Pace Notes，P44 几何路书 + P45 全要素路书）
// 文件职责：
//   拉力赛领航员/路书系统的数据与算法接口（纯计算，不依赖 HUD 或渲染）：
//   - EFuelPaceSurface / EFuelPaceFlag：WRC 全要素路书词汇表——路面类型（柏油/砾石/沙地/泥地/盐壳/碎石/岩石/雪地
//     + 预留 冰面/涉水/草地）与地形/操作特征位（坡顶/跳坡/凹谷/颠簸/陡上坡/陡下坡 + 预留 松软/变窄/勿切弯/注意/刹车/桥/涉水/隧道）；
//   - FFuelPaceSurfaceRun：连续同类型路面分段（路面变化倒计时用）；
//   - FFuelPaceNote：一条路书提示 = 赛道上的一个弯道，或一段“直道”（bStraight=true）：
//     弯道带入口/出口/弯心里程、总转角、最小半径、强度 1..6、特征修饰（短/长弯、收紧/放开），
//     直道只带起止里程（用于在长直道上按 ≤400m 分段播报，保证路书足够密集）；
//     P45 起每一项还带：主导路面 Surface + 地形特征位 Flags（坡顶/跳坡/凹谷/颠簸/陡坡）；
//   - FFuelPaceRoute：整条路线的 2m 等距重采样折线 + 累计里程 + 全部路书项（按赛事惰性构建并缓存）；
//   - FFuelCopilotState：运行时状态（存在 AFuelGameMode::Copilot 中，每帧由 HUD 绘制时推进）：
//     玩家沿路线的进度(米)、所在折线下标、相对中心线横向偏移(米)；
//   - FFuelPaceQuery：查询结果：当前路书项（弯道或直道分段）+ 距目标点距离 + 是否正在弯中 +
//     后续 3 个弯道项（不含直道分段）+ 是否已无路书；
//     P93 开放路线时序：主卡片始终预告“下一个要做的弯”（≤400m 直接报弯并倒计时到入口；更远时由直道项占主卡片，
//     倒计时 = 到下一弯入口的剩余直道；入弯后 NOW 保持 15m 即切到下一弯）——不再等上一弯出完/直道分段到头才切；
//   - 命名空间 FFuelCopilot：GetRoute（构建/取缓存）、Update（用玩家位置更新状态）、Query（生成提示）。
//
// 算法概要（BuildRoute，P44b 加密版——路书尽可能详细；P93 起曲率改为解析样条）：
//   1. 取 FFuelEvents::Get(EventIdx).ControlMeters，按 Catmull-Rom 样条（与 FFuelTracks::EnsureInit 同一条曲线）每段
//      ~0.5m 稠密采样取解析位置与解析曲率 κ=(P'×P'')/|P'|³（rad/m，正=右转），沿弧长每 2 m 重采样得到 PtsM/DistM 与
//      2m 网格曲率；闭合环道（!Def.bOpen）从“曲率最小点”旋转起点，保证没有弯道跨过 0/总长 边界；
//      （旧做法是对 16 段/控制点折线按 2m 线性加密再 ±8m 弦差分：样点间距 2~28m，弯道被压成折线顶点尖角，
//       西奈 SS1 215 条弯里 31 条强度判错、21 条漏检 —— P93 已废弃）
//   2. 2m 网格曲率再做 ±3 点（±6m）均值平滑（滤掉控制点附近的小抖动）；
//   3. 弯道检测：把连续同号且 |κ| ≥ 1/1200（半径 ≤ 1200m 的缓弯也算）的点归为一个弯道，中间允许 ≤4 点（8m）
//      的弱弯/近直间隔；累计转角 |θ| ≥ 7° 即记为有效路书（直道上的微小摆动忽略）；
//   4. 弯道参数：强度按最小转弯半径分级（≥420m→1 全油门缓弯；≥220m→2；≥110m→3；≥55m→4；≥26m→5；
//      <26m→6 发夹弯；总转角 ≥150° 至少 5、≥200° 记 6）；弧长 <26m 记“短弯”、>95m 记“长弯”；
//      弯前后半段转角对比判断“收紧 / 放开”；
//   5. 直道补全（P44b）：相邻弯道之间（以及起点到首弯、末弯到终点）的纯直道间隔 ≥110m 时，按每段
//      ≤400m 等分为若干“直道”路书项（如 3.3km 长直道 → 9 段“直道 ~370m”连续播报），
//      彻底消除“下一个路书在几公里外”的空窗；环道跨 0/总长 的直道间隔跳过不补；
//   6. 全程 O(N)（N≈2.6 万点），一次构建 <1ms（P45 路面分类 + 纵断面特征约几 ms），按赛事缓存（最多 FFuelEvents::Count() 条）。
//   7. P45 全要素：
//      - 路面：每个 2m 点用 FFuelTerrain 查询（西奈=最近赛段+半宽判定，主世界=积雪/赛道遮罩/生物群系）归到 EFuelPaceSurface，
//        压缩成 SurfaceRuns（<24m 碎段并入邻段），并给每个路书项挂主导路面；
//      - 地形特征：沿路线取真实地表高度的纵断面 → 坡顶(Crest)/跳坡(Jump)/凹谷(Dip)/陡坡(SteepUp/SteepDown)/颠簸(Bumps)，
//        取“本项区间 + 弯入口前 24m”内的特征位或写入 Flags；预留特征与预留路面的接入点见 FuelCopilot.cpp 注释；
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
// P45 路书全要素：路面类型 / 地形特征 / 操作警示（WRC 路书口径；地图里没有的项在代码中预留）
// ============================================================================

// EFuelPaceSurface —— 路面类型（WRC 路书里的路面描述词）
//   西奈拉力（Event 0/3/4/5）与主世界（Event 2 极地白障 / Event 1 风暴追击）实际会用到：
//     Tarmac 柏油、Gravel 砾石、Sand 沙地、Mud 泥地、Salt 盐壳、Rubble 碎石、Rock 岩石、Snow 雪地；
//   预留（地图里没有对应赛段/数据源；枚举、本地化词条（SURF ...）、HUD 路面条渲染路径已就绪，
//   只需在 FuelCopilot.cpp 的 ClassifySurfaceAt 里补检测分支）：
//     Ice 冰面、Water 涉水、Grass 草地。
enum class EFuelPaceSurface : uint8
{
	Unknown = 0, // 未知（未分类）
	Tarmac,      // 柏油/铺装（SS1 高速公路、SS10 城市柏油与铺装广场）
	Gravel,      // 砾石（峡谷砾石、海岸砾石、山地砾石、碎石砾、压实土路）
	Sand,        // 沙地（沙丘沙道、沙丘迷宫、海岸沙、松散沙）
	Mud,         // 泥地（龟裂泥地、干谷泥、湿泥）
	Salt,        // 盐壳（盐盆、sabkha 盐碱壳）
	Rubble,      // 碎石/岩屑（碎石堆、岩屑坡、砾石场）
	Rock,        // 岩石（红砂岩、岩石坡、湿玄武岩）
	Snow,        // 雪地（极地白障雪岭）
	Ice,         // 冰面（预留）
	Water,       // 涉水（预留）
	Grass,       // 草地（预留）
	Count
};

// EFuelPaceFlag —— 地形/环境特征位标志（一条路书项可同时带多个特征）
//   已实现检测：Crest 坡顶、Jump 跳坡、Dip 凹谷、Bumps 颠簸、SteepUp 陡上坡、SteepDown 陡下坡；
//   预留（本地化词条（FLAG ...）与 HUD 渲染路径已通，检测器留空并注明接入方式）：
//     Loose 松软、Narrows 变窄、DontCut 勿切弯、Caution 注意、Brake 刹车、Bridge 桥、Water 涉水、Tunnel 隧道。
namespace EFuelPaceFlag
{
	enum Type : uint32
	{
		None      = 0,
		Crest     = 1u << 0,  // 坡顶（上坡转下坡，视线被挡）
		Jump      = 1u << 1,  // 跳坡（陡坡顶，高速会腾空）
		Dip       = 1u << 2,  // 凹谷/低洼（下坡接上坡，压缩悬挂）
		Bumps     = 1u << 3,  // 颠簸/搓板（高频起伏）
		SteepUp   = 1u << 4,  // 陡上坡
		SteepDown = 1u << 5,  // 陡下坡
		Loose     = 1u << 6,  // 松软路面（预留：路面条已用独立 bLoose 展示）
		Narrows   = 1u << 7,  // 变窄（预留：需要路面宽度数据）
		DontCut   = 1u << 8,  // 勿切弯（预留：需要弯心障碍/落差数据）
		Caution   = 1u << 9,  // 注意（预留：综合危险提示）
		Brake     = 1u << 10, // 刹车（预留：需要制动距离模型）
		Bridge    = 1u << 11, // 桥（预留：需要桥梁几何数据）
		Water     = 1u << 12, // 涉水（预留：需要水深数据）
		Tunnel    = 1u << 13, // 隧道（预留）
	};
}

// ============================================================================
// FFuelPaceSurfaceRun —— 路面上的一段连续同类型路面（P45）
//   StartM/EndM 为沿路线的里程（米），全部 run 按里程升序且首尾相接覆盖 [0, LengthM]。
//   用途：HUD 路面条显示“当前位置路面 + 下一次路面变化倒计时”。
// ============================================================================
struct FUELRACE_API FFuelPaceSurfaceRun
{
	float StartM = 0.f;   // 段起点里程（米）
	float EndM = 0.f;     // 段终点里程（米）
	uint8 Surface = 0;    // 路面类型（EFuelPaceSurface）
	bool bLoose = false;  // 松软（沙丘/松砾/泥泞，段内多数点判定）
};

// ============================================================================
// FFuelPaceNote —— 一条路书（弯道，或 bStraight=true 的“直道”分段）
//   StartM/EndM/ApexM/MidM 均为沿路线的里程（米）；AngleDeg 带符号：正 = 右弯、负 = 左弯。
//   直道项：bStraight=true，Severity=0，AngleDeg=0，RadiusM=0，bShort/bLong/Modifier 均无效；
//           其 EndM 即下一弯的入口（或终点）。
//   P45 全要素：Surface = 本项区间内的主导路面类型（EFuelPaceSurface）；
//               Flags = 地形特征位或（EFuelPaceFlag::Type：坡顶/跳坡/凹谷/颠簸/陡坡…）。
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
	uint8 Surface = 0;    // P45：本路书项区间内的主导路面类型（EFuelPaceSurface）
	uint8 Modifier = 0;   // 特征修饰：0 无；1 收紧（越走越急）；2 放开（越走越缓）
	bool bStraight = false; // true = 直道分段（无方向/强度，用于长直道连续播报）
	bool bShort = false;  // 短弯（弧长 < 26m）
	bool bLong = false;   // 长弯（弧长 > 95m）
	uint32 Flags = 0;     // P45：地形特征位标志（EFuelPaceFlag::Type 位或：坡顶/跳坡/凹谷/颠簸/陡坡…）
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
	TArray<FFuelPaceNote> Notes; // 全部路书项（弯道 + 直道分段，按 StartM 升序，互不重叠）
	TArray<FFuelPaceSurfaceRun> SurfaceRuns; // P45：路面分段（按里程升序覆盖 0..LengthM，已合并 <24m 碎段）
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
//   目标点口径：弯道项 = 弯入口 StartM；直道项（P93）= 下一弯入口 StartM（整段直道剩余，跨直道分段连续递减；无下一弯时为终点），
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
	// ── P45：路面（当前位置路面 + 下一次路面变化）──
	uint8 Surface = 0;                       // 玩家当前位置的路面类型（EFuelPaceSurface）
	bool bSurfaceLoose = false;              // 当前位置路面是否松软
	uint8 NextSurface = 0;                   // 下一次路面变化后的类型（Unknown = 前方无变化）
	float NextSurfaceDistM = -1.f;           // 距下一次路面变化的剩余距离（米，<0 = 无变化）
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

	// 按给定路线与进度生成当前/后续路书提示（含 P45 路面信息）
	void Query(const FFuelPaceRoute& R, float ProgressM, FFuelPaceQuery& Out);

	// P45：路面类型 → 本地化 key（如 "SURF GRAVEL"），HUD 用 FFuelLoc::T(SurfaceLocKey(Surface)) 渲染；
	//      预留路面（冰面/涉水/草地）同样有词条，未来检测器返回新值即可直接显示
	const TCHAR* SurfaceLocKey(uint8 Surface);

	// P45：按优先级取一个特征位集合里第 Index 个已置位特征的本地化 key（如 "FLAG CREST"）；
	//      Index 从 0 开始，超出已置位个数返回 nullptr。预留特征位（变窄/勿切弯/注意/刹车/桥/涉水/隧道）也在表中
	const TCHAR* FlagLocKey(uint32 Flags, int32 Index);
}