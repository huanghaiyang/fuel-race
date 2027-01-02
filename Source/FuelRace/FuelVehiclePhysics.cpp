// ============================================================================
// 文件：FuelVehiclePhysics.cpp
// 所属模块：载具物理（AFuelVehicle::SimulateStep 单步车辆动力学解算 + AFuelVehicle::Tick 每帧驱动/状态机/遥测）
// 文件职责：
//   一、SimulateStep(Dt) —— 纯物理积分子步（Tick 每帧固定切 3 步，本文件不涉及渲染与输入采集）：
//     1. 调校解码：把 FVehicleTuning（P16 车库手动调校，默认 0.5 归一化=原厂值）乘到质量/动力/氮气/极速/转向/抓地/
//        弹簧刚度/阻尼/自由长上；初始化合力（重力）与合力矩。
//     2. 转向：最大锁角随速度从 40° 过渡到 15.5°（0.55 次幂衰减，P33），悬空时效力 45%；转向角 = 平滑输入×锁角×调校。
//     3. 油门/刹车/倒车仲裁：前进中踩刹车→制动；刹车踩到底且无油门→倒车（-0.55）；控制禁用时强制满刹车。
//     4. AI 限速：AI 车手按技能把极速压到 68%~72%，玩家 100%（P23 玩家极速提到 300km/h 后保持 AI 约 215 的节奏）；
//        氮气状态额外 ×1.10。
//     5. P23 自动变速箱：按档位齿比上限 TopFrac 判升档（>UpShiftR）与降档（<DownShiftR，滞回），换挡有 ShiftCutS 的扭矩
//        切断与方向标记；GearRatio 为当前档位转速占比 0..1。
//     6. 驱动加速度：前进档加速度 = 引擎加速度×档位扭矩系数 Mul×Envelope(1-r²)×换挡切断×油门；
//        (1+0.06×引擎升级)×(1-0.22×车损) + 氮气附加（×(1+0.14×氮气升级)）；倒车 -60%；松油门时按档位施加发动机制动。
//     7. 四轮循环（I=0..3，前轮 0/1 后轮 2/3）：锚点=轴距/轮距变换到世界；地面高度/法线来自 FFuelTerrain；加 SlabBump（P28
//        片状岩石瞬时颠簸）；算悬挂压缩、接地判定、悬挂长度；接地方位切平面上的前进/侧向速度；
//        - 弹簧+两级渐进阻尼（P23/P26/P33）：拐点 0.65m/s，高速段压缩只透传 26%、回弹 55%（回弹阀 1.35×）+ 最后 14% 行程渐进辅助弹簧
//          ×1.5 + 单轮载荷上限（默认 1.9g，避免过坎弹飞）；
//        - 侧向力：-VLat×侧向刚度（9.2×质量），夹在 μ×Fz（μ=1.70×地表抓地；手刹时后轮 μ×0.4 漂移）；
//        - 纵向力：驱动 24%/26% 前后分配（手刹时后轮无驱动）、制动力前 30%/后 20%、手刹 18%、滚阻；
//        - 汇总轮力与绕质心力矩累加进合力/合力矩。
//     8. 防倾杆（≥2 轮接地）：滚转超过 0.055rad 死区后施加回正刚度与阻尼（按接地轮数 7.5/3.5 阻尼）。
//     9. 俯仰稳定（PitchFix 开关）：接地时俯仰阻尼（+可选死区姿态弹簧）；腾空时朝落点地形法线自动调平（AirK/AirC）。
//    10. 空气阻力：系数按 质量×引擎加速度/TopSpeed² 标定，使极速收敛到规格值（P23 按 300km/h 重新标定）。
//    11. 车底 8 探针护板（skid plates）：非常硬的弹簧（5200×M）+阻尼（150×M）+最多 10g 力 + 刮擦摩擦，防车身骑坡/扎沙。
//    12. 积分：线速度/位置（叠加沙暴风场加速度 WindAccelM）；角速度按机体系惯量张量（Roll/Pitch/Yaw 惯量）积分，
//        地面阻尼 1.15、空中 0.35，角速度上限 6rad/s，接地时 PitchFix.RateCap 限制俯仰角速度；四元数积分旋转。
//    13. 车体中心不得低于地面 +0.34m（轻微反弹）；随后 2 轮“积分后穿地钳制”：用最终姿态重算 8 探针，把车身整体抬出地面
//        直到全部探针在地表之上（残差记入 QaMaxBodyPenCm）。
//    14. 场地硬边界：西奈地图内用 SinaiPlayHalf（以 SinaiOriginX 为中心）反弹，否则旧地图 PlayHalf 反弹（速度反向×0.25）。
//    15. 场景碰撞：调用 AFuelWorld::ResolveVehicleCollisions（静态碰撞体推开并回弹、撞到触发 CameraShake；可撞飞小物件计
//        QaKnockHits/QaMaxImpactMps；玩家实撞输出 [P25QA] PlayerHit 日志）；再对可碾压散布物调用 ResolveCrushables（草/
//        碎石/小灌木/小石→轻减速+镜头震动），片状岩石不飞但给最近车轮 SlabBump 颠簸（P28）。
//   二、Tick(DeltaSeconds) —— 每帧入口：
//     - dt 夹在 0.1ms..45ms；车辆单独画质变化时实时重应用（P27）；展厅模式只更新姿态/镜头/音频/车灯并复位仪表状态；
//     - 输入：AI/自动驾驶 → UpdateAIInput，否则 ReadPlayerInput；右摇杆视角（PadLookX→CamLookYawDeg ±115°，松开回中）；
//     - 冻结时清零输入；否则把转向/油门/刹车向目标平滑（P33：转向速率 AI 10.0/玩家 15.0；灵敏度与辅助在此每帧作用一次）；
//     - 氮气：需控制启用、未冻结、按住氮气、油门>0.1 且余量>0.5；消耗 23/s，否则回充 8/s 到 MaxBoost；冻结不消耗不回充；
//     - 未冻结时跑 3 个 SimulateStep 子步，衰减 SlabBump，记录俯仰 QA 峰值、极速/滞空峰值；
//     - 遥测：前向速度/SpeedKmh/侧滑 SlipAmount；引擎转速由档位比+油门+氮气合成；生物群系/赛道遮罩/积雪→当前区域与
//       地表名称（本地化）；腾空计时与落地记录；翻车计时（车顶朝下 2.1s 玩家/1.15s AI 触发 RecoverToTrack）；卡死计时
//       （玩家油门/刹车但速度<1.15m/s 判卡住，AI 超 3.2s 自动恢复）；逆行检测相对下一控制点（偏移 >60m 且夹角>110° 累计
//       1.4s）；最后 SetActorLocationAndRotation 同步外观。
//     - 冻结分支：不推进模拟但保留动量，继续上报真实车速（P23 修复“打开菜单车速归零”）。
//     - 帧末：UpdateVisuals / UpdateCamera / UpdateAudio / UpdateHeadlights，并衰减 CameraShakeTime。
// ============================================================================

#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
#include "FuelGraphics.h"
#include "FuelAudio.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Logging/LogMacros.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "FuelVehicleInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::SimulateStep
// 作用：车辆动力学单子步（详见文件头“一、SimulateStep”15 条）：输入转向/油门/刹车状态已在 Tick 中平滑好，本函数负责
//   转向锁角、自动换挡、驱动力、四轮弹簧阻尼/轮胎力、防倾杆、俯仰稳定、风阻、底部护板、积分、穿地钳制、场地边界与场景碰撞。
// 参数：Dt —— 子步时长（秒，Tick 中为帧时长/3）
// ----------------------------------------------------------------------------
void AFuelVehicle::SimulateStep(float Dt)
{
	const FVehicleSpec& Spec = GetSpec();
	const FVector BodyFwd = RotQ.GetForwardVector();
	const FVector BodyRight = RotQ.GetRightVector();

	// P16: garage tuning modifiers decoded once per step (all default to the stock spec values at 0.5 norm).
	// ── P16 调校系数解码一次（默认 0.5 归一化即原厂规格）：质量/动力/氮气/极速/转向/抓地/弹簧刚度/阻尼/自由长 ──
	const float TuneMass = Spec.Mass * Tuning.MassScale;
	const float TuneEngineAccel = Spec.EngineAccel * Tuning.Power;
	const float TuneBoostAccel = Spec.BoostAccel * Tuning.Boost;
	const float TuneTopSpeed = Spec.TopSpeed * Tuning.TopSpeed;
	const float TuneHandling = Spec.Handling * Tuning.Steering;
	const float TuneGrip = Spec.Grip * Tuning.Grip;
	const float TuneSpringK = Spec.SpringK * Tuning.SpringRate;
	const float TuneSpringC = Spec.SpringC * Tuning.SpringCDamp;
	const float TuneRestLen = Spec.RestLength + Tuning.RideHeightCm * 0.01f;

	// ── 本子步合力（初始为重力）与绕质心合力矩 ──
	FVector ForceSum(0.f, 0.f, -9.81f * TuneMass);
	FVector TorqueSum = FVector::ZeroVector;

	FVector Fwd2D(BodyFwd.X, BodyFwd.Y, 0.f);
	if (!Fwd2D.Normalize()) Fwd2D = FVector::ForwardVector;
	// ── 车身水平前向速度（m/s，带符号：负值=倒车），后面转向衰减/换挡/刹车仲裁都用它 ──
	const float SpeedAlong = FVector::DotProduct(VelM, Fwd2D);

	const float SpeedAbs = FMath::Abs(SpeedAlong);

	// ── P50：抓地总倍率（调校 × 玩家轮胎升级 × 辅助 × 天气）与车心处 μ（横摆闭环上限用）；四轮各自按接地点地表采样 ──
	// ── P64：μ 的计算提前到这里——下面的“贴抓地上限锁角”要先用它反推本速度下可用的最大前轮转角 ──
	float WeatherGrip = 1.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		WeatherGrip = GM->GetWeatherGrip();
	}
	const float GripMul = TuneGrip * (bAIControlled ? 1.f : (1.f + 0.05f * UpgTires) * (bAssist ? 1.05f : 1.f)) * WeatherGrip;
	// ── 轮胎摩擦系数 μ = 1.70 × 地表抓地（P26 1.17→1.32；P28 1.32→1.46；P33 1.46→1.70 让入弯更跟脚、弯中侧向极限更高）──
	// P33: lateral budget up again (1.46 -> 1.70) so the car carries more speed through bends and rotates without scrubbing.
	// ── P61（用户：“车辆转向困难”）：基础 μ 1.70 → 1.82（+7%），横摆上限与四轮侧向预算同步抬升，沙地全油门也不再推头 ──
	const float Mu = 1.82f * FFuelTerrain::GripAt(PosM.X * 100.f, PosM.Y * 100.f) * GripMul;

	// P33 ("优化转弯，更灵活些"): more lock at both ends (36/11.5 -> 40/15.5 deg) and a gentler fall-off exponent (0.62 -> 0.55),
	// so the steering rack keeps a useful angle deeper into the speed range.
	// ── P26 更易转弯：最大锁角 34°→36°、高速保留 11.5°、指数 0.7→0.62；P33 再放宽到 40°/15.5°、指数 0.55，乘转向调校 ──
	// ── P46 强化转弯：锁角 40°/15.5° → 46°/19°、指数 0.55 → 0.50（中高速保留更多转角），配合转向齿条加快与偏航辅助 ──
	// ── P61：锁角 46°/19° 指数 0.50 → 50°/28° 指数 0.58 —— 低速原地掉头 50°，但高速仍留 28° 以上 ──
	// ── P64（用户第 3 次反馈“行驶时转向困难”）：固定速度曲线 → **按抓地上限反推的速度敏感锁角** ──
	//   旧曲线在 100 / 150 / 200 km/h 仍留 35° / 33° / 31.5° 锁角，而 LatStiff=M×10.2 的线性侧向刚度在 <1° 滑移角就饱和：
	//   多出来的舵角既不会带来更多转向（横摆闭环目标 YawDes 早被 YawCap=μg/v 截断），只会在车身系里留下 BD·sinδ 的刮擦阻力
	//   （75 km/h 满舵 ≈0.57g 减速、vdyn 76→59 km/h/3s），体感就是“打了方向只减速、车不往弯里走”。
	//   现在由抓地上限反推最大前轮转角：tanδ_max = 1.15 × YawCap × L / v = 1.15 × μgL / v²，夹在 2°..50°——
	//   低于 ~26 km/h 仍是 50° 掉头角；40 / 60 / 100 / 150 km/h 分别 ≈27° / 12.7° / 4.6° / 2.1°，满舵的横摆需求正好落在 YawCap 附近，
	//   前轮不再被拧死刮地，整个速度区间内转向输入都保持线性、跟手（Ridge Handling 0.88 时 1.15×0.88≈1.01 仍能吃满横摆上限）。
	// ── P100 item 7/8（参考 Pacejka《Tire and Vehicle Dynamics》第 3 版魔术公式 + Milliken《Race Car Vehicle Dynamics》
	//    自行车模型转向逆增益）：速度敏感转向机 —— 低速保留 36° 锁角（原地掉头），随车速平滑收窄到高速 10.8°（150km/h）；
	//    不再用“抓地上限反推 2° 锁角”把高速方向盘几乎锁死（旧版 150km/h 满舵仅 2.1°，所以用户觉得高速打方向没用）。
	//    高速时轮胎自身按 Pacejka 饱和到 μg，多余舵角只会让前轮滑移，不会甩头。──
	const float SpeedLockK = FMath::Lerp(1.0f, 0.30f, FMath::Clamp((SpeedAbs - 8.f) / 40.f, 0.f, 1.f));
	const float SteerMaxRad = FMath::DegreesToRadians(36.f) * SpeedLockK * TuneHandling;
	// ── 实际前轮转角：平滑输入×最大锁角，四轮腾空时效力降为 45%（不能凭空转向）──
	SteerAngleRad = SteerSmoothed * SteerMaxRad * (NumGrounded > 0 ? 1.f : 0.45f);

	// Throttle / brake / reverse arbitration
	// ── 油门/刹车/倒车仲裁：前进中踩刹车→制动；倒车中踩油门→先制动；刹车踩到底且基本无油门→倒车；控制禁用时强制满刹车 ──
	float DriveCmd = 0.f;
	float BrakeCmd = 0.f;
	const float Th = bControlsEnabled ? ThrottleSmoothed : 0.f;
	const float Br = bControlsEnabled ? BrakeSmoothed : 1.f;
	if (Th > 0.01f)
	{
		if (SpeedAlong < -1.0f) BrakeCmd = 1.f;
		else DriveCmd = Th;
	}
	if (Br > 0.01f)
	{
		if (SpeedAlong > 1.0f) BrakeCmd = FMath::Max(BrakeCmd, Br);
		else if (Th < 0.05f) DriveCmd = -0.55f * Br;
	}
	if (!bControlsEnabled)
	{
		BrakeCmd = 1.f;
		DriveCmd = 0.f;
	}

	// P23: AI rivals keep their pre-P23 pace (the player's top speed went to 300 km/h; the AI envelope is scaled to ~215
	// so the rally stays racy without the bots overshooting every bend).
	// ── P23：AI 按技能系数（0.68..0.72）压低极速，玩家 1.0（极速已提升到 300km/h）──
	const float AISpeedScale = bAIControlled ? FMath::Lerp(0.68f, 0.72f, FMath::Clamp((Skill - 0.85f) / 0.15f, 0.f, 1.f)) : 1.f;
	// ── 当前有效极速 = 规格极速×调校×AI 系数×氮气加成(1.10) ──
	const float TopSpeed = TuneTopSpeed * AISpeedScale * (bBoosting ? 1.10f : 1.f);

	// ---- P23: automatic gearbox state machine ------------------------------------------------------------
	// Runs on forward speed: shift up near the redline of the current gear while on throttle, and drop a gear as
	// soon as the car falls below 42 % of the gear below's rpm band (engine braking / braking into a corner).
	{
		// ── P23 自动变速箱状态机：换挡冷却 GearShiftT 归零后，前进油门中速度超过当前档上限×UpShiftR 则升档（切扭矩 ShiftCutS），低于降档阈值×DownShiftR 则降档（更短切断）；下面再把速度换算为当前档转速比 GearRatio（0..1）──
		const float VRef = FMath::Max(TopSpeed, 1.f);
		const float SpeedPos = FMath::Max(SpeedAlong, 0.f);
		if (GearShiftT <= 0.f)
		{
			if (Gear < FuelGear::NumGears && DriveCmd > 0.05f && SpeedPos > FuelGear::UpShiftR * VRef * FuelGear::TopFrac[Gear - 1])
			{
				++Gear;
				GearShiftT = FuelGear::ShiftCutS;
				GearShiftDir = 1.f;
			}
			else if (Gear > 1 && SpeedPos < FuelGear::DownShiftR * VRef * FuelGear::TopFrac[Gear - 1])
			{
				--Gear;
				GearShiftT = FuelGear::ShiftCutS * 0.6f;
				GearShiftDir = -1.f;
			}
		}
		const int32 Gi = FMath::Clamp(Gear - 1, 0, FuelGear::NumGears - 1);
		// ── 当前档转速占比 0..1（驱动包络与引擎转速表都基于它）──
		GearRatio = FMath::Clamp(SpeedPos / FMath::Max(VRef * FuelGear::TopFrac[Gi], 1.f), 0.f, 1.f);
	}

	float DriveAccel = 0.f;
	if (DriveCmd > 0.f)
	{
		const int32 Gi = FMath::Clamp(Gear - 1, 0, FuelGear::NumGears - 1);
		// Per-gear torque curve: strong at low rpm in a short gear, fading toward that gear's redline, then the
		// up-shift drops the rpm back down and the next gear pulls again.
		// ── 每档扭矩曲线：低档低速扭矩强，接近红线 Envelope 衰减到 0（升档后转速回落、下一档重新拉起来）；换挡冷却期 ×ShiftCutTorque ──
		// ── P100 item 8：平顶扭矩曲线 Tq(r)=0.62+0.55r-0.24r²（低转 0.62、峰值 ~0.93 @ r=1.15，夹 r≤1），
		//    并叠加功率限制 PowerK=0.62×TopSpeed/max(v,12)（≤1）—— 高速轮上驱动力 ∝ 1/v，模拟恒功率发动机，
		//    不再出现旧版 1-r² 在 0.82 换挡点前掉到 0.33 的“后段突然没劲”。换挡切断期 ×ShiftCutTorque。──
		const float TqR = FMath::Clamp(GearRatio, 0.f, 1.f);
		const float TqCurve = 0.62f + 0.55f * TqR - 0.24f * TqR * TqR;
		const float PowerK = FMath::Min(1.f, 0.62f * TopSpeed / FMath::Max(FMath::Abs(SpeedAlong), 12.f));
		const float ShiftCut = GearShiftT > 0.f ? FuelGear::ShiftCutTorque : 1.f;
		// P33: steering sensitivity + drive assist are applied ONCE per frame in Tick (before SteerSmoothed) instead of
		// scaling InSteer inside every physics substep. The old in-substep scaling ran 3x per frame on a value that is
		// reset by ReadPlayerInput each frame, so the sensitivity slider and the assist curve never reached SteerSmoothed.
		// ── P33：转向灵敏度与驾驶辅助已移到 Tick 中、在 SteerSmoothed 平滑之前每帧作用一次（旧写法在子步内改 InSteer，每帧 3 次且下帧即被输入覆盖，等于失效）──
		// ── 引擎加速度：AI 按技能插值 0.86..1.0；玩家 ×(1+0.06×引擎升级)×(1-0.22×车损)；氮气时再加 BoostAccel×(1+0.14×氮气升级)；最后乘档位扭矩 Mul×包络×换挡切断×油门开度 → DriveAccel ──
		const float Eng = TuneEngineAccel * (bAIControlled ? FMath::Lerp(0.86f, 1.0f, Skill) : (1.f + 0.06f * UpgEngine) * (1.f - 0.22f * Damage)) + (bBoosting ? TuneBoostAccel * (bAIControlled ? 1.f : 1.f + 0.14f * UpgNitro) : 0.f);
		DriveAccel = Eng * FuelGear::Mul[Gi] * TqCurve * PowerK * ShiftCut * DriveCmd;
	}
	else if (DriveCmd < 0.f)
	{
		// ── 倒车驱动：倒车极速为正向的 40%，加速度按 (1-比²) 衰减并 ×2 补偿倒车档短齿比 ──
		const float RevRatio = FMath::Clamp(-SpeedAlong / (TuneTopSpeed * 0.40f), 0.f, 1.25f);
		DriveAccel = -TuneEngineAccel * 0.60f * (1.f - RevRatio * RevRatio) * (-DriveCmd) * 2.f;
	}
	else if (SpeedAlong > 1.f)
	{
		// Off-throttle engine braking: short gears brake the car noticeably, top gear just trickles down. This
		// replaces the old oversized aero drag that was only there to cap the top speed.
		const int32 Gi = FMath::Clamp(Gear - 1, 0, FuelGear::NumGears - 1);
		// ── 松油门发动机制动：低档制动力明显、高档轻微，替代旧版为压极速而设的过大空气阻力（直接扣到合力上）──
		const float EngBrake = TuneEngineAccel * 0.085f * FuelGear::Mul[Gi] * (0.55f + GearRatio);
		ForceSum -= Fwd2D * (TuneMass * EngBrake);
	}

	// ── 车辆当前世界坐标（米→厘米，地形查询接口用 cm）──
	const float PosXcm = PosM.X * 100.f;
	const float PosYcm = PosM.Y * 100.f;
	// ── P64：GripMul / Mu 已提到 SimulateStep 头部（贴抓地上限的锁角要先用到 μ），这里不再重复计算 ──

	// ── 四轮循环（0=左前 1=右前 2=左后 3=右后）：逐轮计算悬挂接地、弹簧阻尼载荷与轮胎纵向/侧向力，并累计合力与力矩 ──
	int32 Grounded = 0;
	for (int32 I = 0; I < 4; ++I)
	{
		const bool bFront = I < 2;
		const float SideSign = VehicleLocal::AxleSigns[I].Y;
		const float AxleX = bFront ? Spec.FrontAxle : Spec.RearAxle;
		const FVector AnchorLocalM(AxleX, SideSign * Spec.TrackHalf, 0.f);
		const FVector AnchorW = PosM + RotQ.RotateVector(AnchorLocalM);
		// ── P95 轮心采样点：轮胎接地点应在“轮心正下方”，而不是 Z=0 的悬架锚点正下方。
		//   车身在坡面上侧倾/俯仰时，轮心沿车身向下偏移 WheelSusp 会带来水平位移 WheelSusp·sin(tilt)
		//   （27° 侧倾、0.32m 悬架 ≈ 14.5cm）；旧代码在锚点 XY 取地面高度，坡面上 14.5cm×tan27° ≈ 7.4cm
		//   的地面高差直接变成“一侧轮胎陷进坡面、另一侧悬空”。这里用上一子步的 WheelSusp 推出轮心 XY 再采地面。
		const FVector UpW = RotQ.GetUpVector();
		const float UpZ = FMath::Clamp(UpW.Z, 0.45f, 1.f);
		const FVector WheelCenterGuess = AnchorW - UpW * WheelSusp[I];
		float GroundZ = FFuelTerrain::HeightCm(WheelCenterGuess.X * 100.f, WheelCenterGuess.Y * 100.f) * 0.01f;
		const float GroundZRaw = GroundZ; // 轮心正下方真实地表高度（不含坡度几何抬升/轮胎柔性），供接地点与离地间隙遥测
		const FVector GN = FFuelTerrain::NormalAt(WheelCenterGuess.X * 100.f, WheelCenterGuess.Y * 100.f);
		if (VehicleLocal::bPitchFilterOn())
		{
			// Optional (off by default): wide zero-phase terrain average; kept only for A/B tuning experiments.
			const FVector2D Vel2D(VelM.X, VelM.Y);
			const float Speed2D = Vel2D.Size();
			if (Speed2D > 2.5f)
			{
				const FVector2D Dir = Vel2D / Speed2D;
				const float L = FMath::Clamp(Speed2D * 0.028f, 0.25f, 1.5f);
				const float Hf = FFuelTerrain::HeightCm((WheelCenterGuess.X + Dir.X * L) * 100.f, (WheelCenterGuess.Y + Dir.Y * L) * 100.f) * 0.01f;
				const float Hb = FFuelTerrain::HeightCm((WheelCenterGuess.X - Dir.X * L) * 100.f, (WheelCenterGuess.Y - Dir.Y * L) * 100.f) * 0.01f;
				const float AvgZ = GroundZ * 0.5f + (Hf + Hb) * 0.25f;
				const float Residual = FMath::Clamp(AvgZ - GroundZ, -0.22f, 0.30f);
				if (!bWheelGroundValid[I]) { WheelGroundFiltered[I] = Residual; bWheelGroundValid[I] = true; }
				else WheelGroundFiltered[I] += (Residual - WheelGroundFiltered[I]) * (1.f - FMath::Exp(-Dt * 26.f));
				GroundZ += WheelGroundFiltered[I];
			}
			else
			{
				bWheelGroundValid[I] = false;
				WheelGroundFiltered[I] = 0.f;
			}
		}

		// P28: flat slab rocks never move — the wheel rides up over the slab for a moment (suspension jolt)
		// ── P28：片状岩石不移动，车轮压上去瞬间抬升地面高度（向该轮悬挂注入一次颠簸），下方衰减逻辑会把冲击抹平 ──
		GroundZ += SlabBump[I];
		// ── P50 轮胎垂直柔性（Tire Compliance）：接地面高度经二阶临界阻尼跟随（≈7Hz、偏移限幅 ±5cm）吸收碎石/沙纹高频抖动；
		//    首帧/离地时不滤波直接落位（落地无延迟），稳态坡度与静态压缩不变 ──
		{
			const bool bNearGround = (AnchorW.Z - GroundZ) < (TuneRestLen * UpZ + Spec.WheelRadius + 0.05f) && AnchorW.Z > GroundZ - 0.25f;
			if (!bWheelTireValid[I] || !bNearGround)
			{
				WheelTireZ[I] = GroundZ;
				WheelTireV[I] = 0.f;
				bWheelTireValid[I] = bNearGround;
			}
			else
			{
				const float TireW = 2.f * PI * 7.f;
				const float TireAcc = (GroundZ - WheelTireZ[I]) * TireW * TireW - 2.f * TireW * WheelTireV[I];
				WheelTireV[I] += TireAcc * Dt;
				WheelTireZ[I] += WheelTireV[I] * Dt;
				const float TireDev = WheelTireZ[I] - GroundZ;
				if (TireDev > 0.05f) { WheelTireZ[I] = GroundZ + 0.05f; WheelTireV[I] = FMath::Min(WheelTireV[I], 0.f); }
				else if (TireDev < -0.05f) { WheelTireZ[I] = GroundZ - 0.05f; WheelTireV[I] = FMath::Max(WheelTireV[I], 0.f); }
				GroundZ = WheelTireZ[I];
			}
		}
		// ── P95 坡面轮胎几何校正：单点竖直采样地面高度时，轮心只比“轮心正下方地面”高 R；但在倾角 α 的坡面上，
		//   车轮随车身贴合坡面后，轮胎最低点沿坡面法线距轮心 R，轮心必须高出该点地面 R·√(1−(N·Axle)²)/N.z
		//   （平地对齐坡面时=N·cosα，即 R/cosα）。不做此校正，整车相对坡面多沉 R(1/cosα−1)：25°≈5.1cm、34°≈9.5cm，
		//   叠加轮胎宽度/倾角误差后轮胎下沿埋进坡面 8~19cm、侧裙/车底贴地——即“车体陷入地面”。
		//   N·Axle 项处理车身未与坡面对齐（例如水平放在斜坡上/侧倾滞后）时轮胎只有单边着地的情形，此时校正自然回落到 0。
		{
			FVector AxleLocal(0.f, 1.f, 0.f);
			if (bFront && FMath::Abs(SteerAngleRad) > 0.001f) AxleLocal = FQuat(FVector::UpVector, -SteerAngleRad).RotateVector(AxleLocal);
			const FVector AxleAxisW = RotQ.RotateVector(AxleLocal);
			const float AxisDotN = FVector::DotProduct(GN, AxleAxisW);
			const float CosTilt = FMath::Sqrt(FMath::Max(0.05f, 1.f - AxisDotN * AxisDotN));
			const float NzSafe = FMath::Max(GN.Z, 0.45f);
			GroundZ += FMath::Clamp(Spec.WheelRadius * (CosTilt / NzSafe - 1.f), 0.f, 0.22f);
		}
		// ── 悬挂几何（P95 坡面版）：目标轮心高度 TargetCenterZ = 地面 + 轮半径（GroundZ 已含坡度校正）；
		//   轮心 = 锚点 − Up·WheelSusp，所以沿车身向上量取的悬架长 RawSuspLen = (AnchorZ − TargetCenterZ)/UpZ。
		//   旧代码直接用竖直差当悬架长，车身在 27° 坡面侧倾时轮心又整体多沉 0.30×(1−cos27°)≈3cm。
		//   压缩>0 接地；悬挂长夹 0.06..自由长+0.14；记录轮心正下方的接地点。──
		const float TargetCenterZ = GroundZ + Spec.WheelRadius;
		const float RawSuspLen = (AnchorW.Z - TargetCenterZ) / UpZ;
		const float Compression = TuneRestLen - RawSuspLen;
		const bool bContact = Compression > 0.f && AnchorW.Z > GroundZ - 0.25f;
		bWheelContact[I] = bContact;
		WheelSusp[I] = FMath::Clamp(RawSuspLen, 0.06f, TuneRestLen + 0.14f);
		const FVector WheelCenterW = AnchorW - UpW * WheelSusp[I];
		WheelContactWorld[I] = FVector(WheelCenterW.X, WheelCenterW.Y, GroundZRaw) * 100.f;

		if (!bContact)
		{
			WheelLoad[I] = 0.f;
			continue;
		}

		++Grounded;
		const FVector ContactW(WheelCenterW.X, WheelCenterW.Y, GroundZRaw);
		const FVector R = ContactW - PosM;
		const FVector PointVel = VelM + FVector::CrossProduct(OmegaW, R);

		// Suspension spring/damper along the contact normal.
		// P23 suspension tune ("优化车辆悬挂"):
		//   * digressive (two-stage) damper: full low-speed damping for body control over ripples / braking, then a
		//     blow-off knee that only passes ~42 % of the high-speed part so sharp rocks and big landings are
		//     absorbed by the damper instead of spiking into the bump stop and kicking the car into the air;
		//   * asymmetric valving (90 % bump / 115 % rebound) so the car settles after a crest instead of pogo-ing;
		//   * progressive helper spring over the last 18 % of travel: a firm bump stop, but with a rising rate
		//     instead of the old hard load ceiling only.
		const float SuspVel = FVector::DotProduct(PointVel, GN);
		const float CompClamped = FMath::Min(Compression, TuneRestLen + 0.12f);
		const float VComp = -SuspVel; // > 0 while compressing
		const float AbsV = FMath::Abs(VComp);
		// P26 ("车辆减震弹力系数过高，还是容易弹飞"): lower the energy a bump can store and bleed it off faster —
		//   * softer progressive helper spring (4.5 -> 2.4 x K) and a lower single-wheel load ceiling (2.6 g);
		//   * a longer, firmer damper knee: knee speed 0.55 -> 0.90 m/s, only 35 % blow-off above it (was 58 %);
		//   * bump valving 100 % / rebound 150 % (rebound pulls the body back down quickly -> no secondary hop).
		// P33 ("降低弹跳系数，否则没法开"): the springs are now much softer (see BuildVehicles: static sag ~28 % of travel,
		//   ride frequency ~1.4 Hz) and the dampers are tuned around that:
		//   * knee earlier (0.90 -> 0.65 m/s) so the damper takes load at ordinary terrain speeds;
		//   * compression blow-off only 26 % (sharp rocks / landings are absorbed, not stored);
		//   * rebound blow-off raised to 55 % x 1.35 valving: the spring cannot throw the body back up (no pogo);
		//   * progressive helper starts later (82 -> 86 % travel) and is softer (2.4 -> 1.5 x K);
		//   * per-wheel load ceiling 2.6 -> 1.9 g (PitchFix default) so no single bump can launch the chassis.
		// ── P26 减震降弹跳：阻尼拐点 0.55→0.90 m/s，超过拐点只透传 35%（旧 58%）；压缩行程 100% / 回弹 150% ──
		// ── P33 降弹跳：拐点 0.65 m/s；压缩高速段透传 26%（软吸收尖石/落地），回弹高速段透传 55%×回弹阀 1.35（把车身拉住不回弹）；辅助弹簧起点 0.86×自由长、刚度 1.5×K；单轮载荷上限 1.9g ──
		const float KneeVel = 0.65f; // m/s: above this the damper is in blow-off
		const float HiCompFrac = 0.26f; // compression: share of high-speed damper velocity that still makes force
		// ── P46 减少触地反弹：高速段回弹占比 0.55 → 0.60、回弹阀 1.35 → 1.45（落地后悬挂回弹更“吸”，不顶起车身）──
		const float HiRebFrac = 0.60f;  // rebound: stronger share so the spring cannot launch the body back up
		const float DampShape = FMath::Min(AbsV, KneeVel) + FMath::Max(0.f, AbsV - KneeVel) * (VComp > 0.f ? HiCompFrac : HiRebFrac);
		// ── 两级（渐进式）阻尼：拐点以下全阻尼（细碎颠簸/制动姿态受控），拐点以上压缩/回弹分别 blow-off；压缩 100% / 回弹 145% 阀值 ──
		const float Damper = TuneSpringC * (VComp > 0.f ? 1.00f : 1.45f) * (VComp >= 0.f ? DampShape : -DampShape);
		float Fz = TuneSpringK * CompClamped + Damper;
		// ── 渐进式辅助弹簧：最后 14% 行程刚度逐渐 +1.5×K（软限位，取代旧版硬截断）；弹簧力 Fz = K×压缩 + 阻尼 ──
		const float BumpStart = TuneRestLen * 0.86f;
		if (CompClamped > BumpStart)
		{
			Fz += TuneSpringK * 1.5f * (CompClamped - BumpStart);
		}
		// Per-wheel load ceiling: a single crest bump can no longer launch the nose with an unlimited spring spike.
		// ── 单轮载荷上限（P33 默认 1.9g，P46 1.9→1.75g；可由 PitchFix 覆盖），弹簧尖峰无法再抬起车头；载荷夹 0..MaxWheelLoad 并记入 WheelLoad[I] ──
		const float LoadCapG = VehicleLocal::PitchFix().bEnabled ? VehicleLocal::PitchFix().MaxLoadG : 1.75f;
		const float MaxWheelLoad = TuneMass * 9.81f * LoadCapG;
		Fz = FMath::Clamp(Fz, 0.f, MaxWheelLoad);
		WheelLoad[I] = Fz;

		FVector WF = FVector::VectorPlaneProject(BodyFwd, GN).GetSafeNormal();
		if (WF.IsNearlyZero()) WF = BodyFwd;
		FVector WR = FVector::CrossProduct(GN, WF).GetSafeNormal();
		const float A = bFront ? SteerAngleRad : 0.f;
		const float CosA = FMath::Cos(A);
		const float SinA = FMath::Sin(A);
		const FVector WF2 = (WF * CosA + WR * SinA).GetSafeNormal();
		const FVector WR2 = (WR * CosA - WF * SinA).GetSafeNormal();
		const float VLong = FVector::DotProduct(PointVel, WF2);
		const float VLat = FVector::DotProduct(PointVel, WR2);

		const bool bHandbrake = bInHandbrake && bControlsEnabled;
		// ── P50：每轮在各自接地点采样地表 Grip（赛道/路外沙地混合过渡、四轮附着不同），乘同一抓地倍率 ──
		// ── P91 抓地平衡：四轮基准 μ 与整车中心 Mu 对齐（1.70→1.82）；前轮侧向仅 +6%（原 +14%）。
		//    旧版“前轮 +14%、后轮不加 + 转向时驱动 83% 压给后轴”是 P86 绕桩 3 秒甩尾 180°（spin=1）的根因。──
		float MuWheel = 1.82f * FFuelTerrain::GripAt(WheelContactWorld[I].X, WheelContactWorld[I].Y) * GripMul;
		if (!bFront && bHandbrake) MuWheel *= 0.55f; // 手刹后轴抓地 ×0.55，保留可漂移但要可控
		if (bFront) MuWheel *= 1.06f;
		// ── P34u 落地抓地兜底：落地后的 0.65s 内，即使悬挂回弹让某轮 Fz 瞬时变低（软弹簧+阻尼回弹 → 轮胎卸载打滑），
		//    该轮仍按至少 0.42g 的等效载荷提供侧向/纵向抓地，避免“落地瞬间轮子离地/卸载 → 整车横着滑出去” ──
		// ── P46 落地侧滑加重修正：兜底载荷 0.42g → 0.70g（落地瞬间即使悬挂把轮子“卸”掉也保有七成载荷的侧向抓地）──
		const float FzGrip = ((LandingTractionT > 0.f) ? FMath::Max(Fz, TuneMass * 9.81f * 0.70f) : Fz)
			+ TuneMass * 9.81f * 0.12f * FMath::Square(FMath::Clamp(FMath::Abs(VLong) / 42.f, 0.f, 1.15f)); // P86：高速气动下压力增载（42m/s ≈ +12% 抓地）
		const float MaxLat = MuWheel * FzGrip;

		// ── P50 纵向力需求（驱动前后 24%/26%、制动前 30%/后 20% ≤0.90×MaxLat、手刹、滚阻）：先算需求，再交给摩擦圆截断 ──
		// ── P61：驱动偏置由前后 24%/26% 改为 20%/28%（总和仍 1.0，总驱动力不变）—— 给前轮多留 ~1/5 的摩擦圆侧向预算，
		//    全油门转弯时前轮不再被纵向力吃满侧向抓地（转向困难的主因之一），后轮略多驱动也有助于车尾顺势带出弯 ──
		float FLong = 0.f;
		// ── P91 驱动偏置回归平衡：直行前后 27%/21%，转向时前轴再 +3%、后轴 −3%（前 62.5% / 后 37.5%）。
		//    P86 的“后轴 40%/轮（83% 总驱动）”在 0.5 油门满舵时吃光后轮摩擦圆、触发甩尾；改为前轴多驱动既帮车头入弯又保住后轴侧向余量。──
		const float SteerLoad = FMath::Clamp(FMath::Abs(SteerAngleRad) / 0.42f, 0.f, 1.f);
		const float DriveBias = bFront ? (0.27f + 0.03f * SteerLoad) : (0.21f - 0.03f * SteerLoad);
		if (DriveCmd > 0.f)
		{
			if (!(bHandbrake && !bFront)) FLong += DriveAccel * TuneMass * DriveBias;
		}
		else if (DriveCmd < 0.f)
		{
			if (!(bHandbrake && !bFront)) FLong += DriveAccel * TuneMass * DriveBias;
		}

		// ── 制动力：前 30%/后 20% 分配，最大 26×M×偏置×刹车量，且不超过“一个子步内停下”的力（+8N 下限），避免倒车 ──
		// ── P46 刹车甩尾修复①：制动力再按每轮轮胎摩擦上限（0.90×MaxLat）截断——旧版 26×M×Bias 在沙地上约合 2.6g“抱死式”刹车，
		//    瞬间把车身按下去让后轴卸载、后轮失抓 → 直刹也甩尾；现在按每轮可用抓地出制动（保留前 60%/后 40% 偏置），
		//    制动更线性，后轴不再被“刹空” ──
		if (BrakeCmd > 0.f)
		{
			const float Bias = bFront ? 0.30f : 0.20f;
			const float StopForce = FMath::Abs(VLong) * TuneMass * 0.25f / FMath::Max(Dt, 1e-4f);
			const float GripBrake = 0.90f * MaxLat;
			const float FBrake = FMath::Min(FMath::Min(26.f * TuneMass * Bias * BrakeCmd, GripBrake), StopForce + 8.f);
			FLong -= FMath::Sign(VLong) * FBrake;
		}
		if (bHandbrake && !bFront)
		{
			const float StopForce = FMath::Abs(VLong) * TuneMass * 0.25f / FMath::Max(Dt, 1e-4f);
			const float FHand = FMath::Min(FMath::Abs(VLong) * TuneMass * 0.10f / FMath::Max(Dt, 1e-4f), StopForce + 8.f); // P86：后轮手刹制动力 0.18→0.10，避免锁死后轴掀尾
			FLong -= FMath::Sign(VLong) * FHand;
		}

		// Rolling resistance keeps a stationary car planted and bleeds a little off-road speed.
		// ── 滚动阻力：上限随 |VLong| 缩放（不会过冲反向），实际取 0.016×Fz+15N 与上限的较小值；保持静止车辆稳定并轻微削减非铺装速度 ──
		const float RollCap = TuneMass * 0.25f * FMath::Abs(VLong) / FMath::Max(Dt, 1e-4f);
		FLong -= FMath::Sign(VLong) * FMath::Min(RollCap, 0.016f * Fz + 15.f);

		// ── P50 轮胎摩擦圆（组合滑移）：纵向需求超过 μFz 的部分变成轮端滑转（驱动空转 >0 / 制动抱死 <0，WheelSlip 峰值保持+衰减），
		//    打滑时纵向力按动摩擦 0.94× 封顶；侧向力只能用剩余容量 sqrt(μFz² − FLong²)，空转还再削 45% → 物理的推头/甩尾 ──
		const float AbsLongDes = FMath::Abs(FLong);
		float SlipNow = 0.f;
		if (AbsLongDes > MaxLat && MaxLat > 1.f)
		{
			SlipNow = FMath::Clamp((AbsLongDes / MaxLat - 1.f) * 2.2f, 0.f, 1.f) * FMath::Sign(FLong);
			FLong = FMath::Sign(FLong) * MaxLat * 0.94f;
		}
		const float SlipDecay = WheelSlip[I] * FMath::Exp(-9.f * Dt);
		WheelSlip[I] = FMath::Abs(SlipNow) > FMath::Abs(SlipDecay) ? SlipNow : SlipDecay;

		// ── 侧向轮胎力：-VLat×LatStiff，夹在摩擦圆剩余容量 ±LatBudget 内（P50：不再与纵向力各自满额叠加）──
		// ── 侧向轮胎力（P100 item 8）：简化 Pacejka 魔术公式 Fy = -D·sin(C·atan(Bα − E(Bα − atan(Bα))))，
		//    B=11, C=1.5, E=0.45（小滑移刚度 B·C·(1−E)≈9.1/rad，峰值滑移角约 7–9° 后轻微回落），α=atan2(VLat, max(|VLong|,3.5))；
		//    D=MaxLat（=μ·Fz），最后夹在摩擦圆侧向余量 LatBudget 内。取代旧版纯线性 -VLat×LatStiff（<1° 就饱和、无手感）。──
		const float Alpha = FMath::Atan2(VLat, FMath::Max(FMath::Abs(VLong), 3.5f));
		const float Bx = 11.0f * Alpha;
		const float FyNorm = FMath::Sin(1.5f * FMath::Atan(Bx - 0.45f * (Bx - FMath::Atan(Bx))));
		const float LatBudget = FMath::Sqrt(FMath::Max(0.f, MaxLat * MaxLat - FLong * FLong)) * (1.f - 0.22f * FMath::Abs(WheelSlip[I]));
		const float FLat = FMath::Clamp(-MaxLat * FyNorm, -LatBudget, LatBudget);

		// ── 汇总单个车轮受力（法向 + 侧向 + 纵向）并累加到合力与绕质心力矩 ──
		const FVector WheelForce = GN * Fz + WR2 * FLat + WF2 * FLong;
		ForceSum += WheelForce;
		TorqueSum += FVector::CrossProduct(R, WheelForce);
	}
	NumGrounded = Grounded;

	// ── P46 强化转弯 + 刹车稳定：横摆角速度闭环（“打多少转多少”）──
	//   目标横摆率 = 几何转弯率 v/L·tan(δ)，但不超过当前抓地能提供的侧向加速度上限（μg/v）——高速时不会甩头，
	//   中低速打方向车头立刻进弯；制动时把反馈增益加大并把目标收回几何值：直刹时由路面横坡/载荷不均引起的横摆被迅速压回 0，
	//   治“加速后一按刹车就侧弯甩尾”；手刹（漂移）时不介入，保留甩尾玩法。
	// ── P100 item 7/8：删掉旧版“人为横摆闭环直接注入力矩”（YawDes−Yaw)*4.2~6.5 rad/s²，即使车已撞偏/掉头也会把车继续
	//    往反方向拧）。横摆现在完全由四轮 Pacejka 侧向力的真实力矩产生（自行车模型自转向）；这里只保留轻度 ESC：
	//    仅在侧偏角 |β|>14° 的失控边缘施加 ≤0.8 rad/s² 的修正力矩，且手刹漂移时不介入；同时加 0.5/s 横摆阻尼模拟轮胎回正。──
	if (Grounded >= 2 && bControlsEnabled && SpeedAbs > 1.5f)
	{
		const float YawNow = FVector::DotProduct(OmegaW, FVector::UpVector);
		const FVector VH(VelM.X, VelM.Y, 0.f);
		const bool bHasVH = VH.SizeSquared() > 16.f;
		const float VelYawErr = bHasVH ? FMath::Atan2(Fwd2D.X * VH.Y - Fwd2D.Y * VH.X, FVector::DotProduct(Fwd2D, VH)) : 0.f;
		float YawCorr = -YawNow * 0.50f; // mild natural yaw damping
		if (!bInHandbrake)
		{
			const float AbsB = FMath::Abs(VelYawErr);
			if (AbsB > 0.24f)
			{
				const float Excess = FMath::Sign(VelYawErr) * (AbsB - 0.24f);
				YawCorr += FMath::Clamp(Excess * 5.0f, -0.80f, 0.80f);
			}
		}
		TorqueSum += FVector::UpVector * (FMath::Clamp(YawCorr, -0.9f, 0.9f) * Spec.YawInertia);
	}

	// Anti-roll stabiliser: a soft restoring torque while at least two wheels are planted, so a
	// high-speed slide leans hard without tripping the chassis over onto its side.
	// ── P99b：只剩 1 轮接地（冲坡顶/桥头过渡瞬间）也保留弱化的防倾杆，避免单轮弹簧把车身侧向踢翻 ──
	if (Grounded >= 1)
	{
		const FVector GN0 = FFuelTerrain::NormalAt(PosXcm, PosYcm);
		const FVector RightW = RotQ.GetRightVector();
		const float SinRoll = FVector::DotProduct(RightW, GN0); // >0: right side dipped below the ground plane
		const float RollExcess = FMath::Sign(SinRoll) * FMath::Max(0.f, FMath::Abs(SinRoll) - 0.055f);
		// ── 防倾杆（≥2 轮接地）：车体相对地面法线的侧倾超过 0.055rad 死区才介入，回正刚度 = 侧倾惯量×60×调校；阻尼按接地轮数取 9.0/4.2×√调校（P33：7.5/3.5→9.0/4.2，软弹簧下抑制左右摇摆）──
		//     P99b：1 轮接地时刚度/阻尼按 0.35 倍弱化介入，只吸收离地瞬间的侧倾踢击，不干扰正常单轮压坎
		const float RollSingle = Grounded >= 2 ? 1.f : 0.35f;
		const float RollRate = FVector::DotProduct(OmegaW, Fwd2D);
		const float RollK = Spec.RollInertia * 60.f * Tuning.AntiRoll * RollSingle;
		const float RollC = Spec.RollInertia * (Grounded >= 3 ? 9.0f : (Grounded == 2 ? 4.2f : 2.2f)) * FMath::Sqrt(Tuning.AntiRoll);
		TorqueSum += Fwd2D * (-RollExcess * RollK - RollRate * RollC);
	}

	// Pitch stabiliser (rough-road wheelie / nose-dive guard): the lateral-axis twin of the anti-roll bar.
	// While at least two wheels are planted it pulls the chassis back parallel to the terrain plane under the car
	// with strong damping, so gravel chatter, wadi rocks and sharp crests cannot throw the nose skywards or dig it
	// into the ground. Airborne cars (dune launches, jumps) keep their full pitch freedom.
	if (VehicleLocal::PitchFix().bEnabled)
	{
		// ── 俯仰稳定（PitchFix，开关由 VehicleLocal 控制）：与防倾杆对偶的纵轴稳定器，防止碎石/沙丘坎把车头甩上天或扎进地；腾空车辆保留完整俯仰自由度 ──
		const VehicleLocal::FPitchFixParams& PF = VehicleLocal::PitchFix();
		const FVector RightAxis = RotQ.GetRightVector();
		const float PitchRate = FVector::DotProduct(OmegaW, RightAxis);
		if (Grounded >= 1)
		{
			// Grounded: active pitch damper (pure damping of the suspension's fore/aft rocking mode, no extra
			// stiffness that would fight the springs) + optional dead-zoned attitude spring if GainK > 0.
			// Sign convention: a positive rotation about the right axis (+Y) tilts the nose DOWN, so SinPitch > 0
			// (nose up relative to the ground plane) needs a positive restoring torque; a nose-up pitch rate is
			// negative about the right axis and must be opposed by a positive damping torque.
			// ── P99b：接地轮数 1 时也保留弱化俯仰阻尼/姿态弹簧（0.25/0.35 倍），防止过坡顶只剩单轮支撑时被踢出大俯仰角速度 ──
			const float GroundFactor = Grounded >= 3 ? 1.f : (Grounded == 2 ? 0.5f : 0.25f);
			const float AttFactor = Grounded >= 2 ? 1.f : 0.35f;
			const float DampC = Spec.PitchInertia * PF.GainC * GroundFactor;
			float TorqueP = -PitchRate * DampC;
			if (PF.GainK > 0.f)
			{
				const FVector GN0 = FFuelTerrain::NormalAt(PosXcm, PosYcm);
				const float SinPitch = FVector::DotProduct(BodyFwd, GN0); // >0: nose up relative to the ground plane
				const float PitchExcess = FMath::Sign(SinPitch) * FMath::Max(0.f, FMath::Abs(SinPitch) - PF.DeadSin);
				TorqueP += PitchExcess * PF.GainK * AttFactor * Spec.PitchInertia;
			}
			TorqueSum += RightAxis * TorqueP;
		}
		else if (Grounded == 0)
		{
			// ── P99b 空中姿态：把 W/S（俯仰）与 A/D（横滚）做成“相对落点坡面的目标倾角”PD 控制（俯仰 ±28°、横滚 ±22°），
			//    而不是原来的持续角速度目标（W/D 按住 0.9s 就转 50°+、约 1.5s 滞空必然翻成 90°+ 后空翻/侧翻）。
			//    同时只把“起跳后新增/加大”的输入算作姿态控制：冲坡时一直按住的油门/方向记为 AirHold*，不触发空中翻滚；
			//    无新增输入时目标为 0（朝预测落点地形法线柔和调平，保留 AirK/AirC 的 P80 手感）。──
			const bool bPlayerAirInput = bControlsEnabled && !bAIControlled && !bAutoPilot;
			float AirPitchIn = 0.f;
			float AirRollIn = 0.f;
			if (bPlayerAirInput)
			{
				// 只取“超过离地时保持量”的部分：按住 W 起飞后松开/保持都不再持续抬头；向另一侧打方向也要先抵消原保持量。
				const float HoldTh = FMath::Max(AirHoldThrottle, 0.f);
				const float HoldBr = FMath::Max(AirHoldBrake, 0.f);
				const float HoldR = FMath::Max(AirHoldSteer, 0.f);
				const float HoldL = FMath::Max(-AirHoldSteer, 0.f);
				const float PitchPos = FMath::Max(0.f, ThrottleSmoothed - HoldTh) - FMath::Max(0.f, BrakeSmoothed - HoldBr);
				const float RollPos = FMath::Max(0.f, SteerSmoothed - HoldR) - FMath::Max(0.f, -SteerSmoothed - HoldL);
				AirPitchIn = FMath::Abs(PitchPos) > 0.08f ? FMath::Clamp(PitchPos, -1.f, 1.f) : 0.f;
				AirRollIn = FMath::Abs(RollPos) > 0.08f ? FMath::Clamp(RollPos, -1.f, 1.f) : 0.f;
			}
			if (PF.AirK > 0.f && AirborneTimer > 0.08f)
			{
				const float AirMaxPitchRad = FMath::DegreesToRadians(28.f);
				const float AirMaxRollSin = FMath::Sin(FMath::DegreesToRadians(22.f));
				// 按弹道预测落点地形法线：俯仰角 = asin(Fwd·N)（>0 抬头），横滚 sin = Right·N（>0 右侧抬高）。
				const float GroundZ = FFuelTerrain::HeightCm(PosM.X * 100.f, PosM.Y * 100.f) * 0.01f;
				const float H = FMath::Max(PosM.Z - GroundZ - 0.35f, 0.05f);
				const float Vz = VelM.Z;
				const float TLand = FMath::Clamp((Vz + FMath::Sqrt(FMath::Max(Vz * Vz + 2.f * 9.81f * H, 0.f))) / 9.81f, 0.06f, 1.2f);
				const FVector Predict = PosM + FVector(VelM.X, VelM.Y, 0.f) * TLand;
				const FVector GNA = FFuelTerrain::NormalAt(Predict.X * 100.f, Predict.Y * 100.f);
				const FVector FwdAxis = RotQ.GetForwardVector();
				const float SinPitch = FVector::DotProduct(BodyFwd, GNA);
				const float PitchAng = FMath::Asin(FMath::Clamp(SinPitch, -1.f, 1.f));
				// W=抬头（+目标俯仰），S=压头；D=右倾（Right·N 取负），A=左倾。
				float PitchErr = PitchAng - AirPitchIn * AirMaxPitchRad;
				if (AirPitchIn == 0.f) PitchErr = FMath::Sign(PitchErr) * FMath::Max(0.f, FMath::Abs(PitchErr) - PF.DeadSin);
				const float SinRoll = FVector::DotProduct(RightAxis, GNA);
				float RollErr = SinRoll - (-AirRollIn * AirMaxRollSin);
				if (AirRollIn == 0.f) RollErr = FMath::Sign(RollErr) * FMath::Max(0.f, FMath::Abs(RollErr) - 0.02f);
				const float AirPitchRate = FVector::DotProduct(OmegaW, RightAxis);
				const float AirRollRate = FVector::DotProduct(OmegaW, FwdAxis);
				const float AirPitchK = PF.AirK * 0.7f;
				const float AirPitchC = PF.AirC * 0.9f;
				const float AirRollK = PF.AirK * 0.55f;
				const float AirRollC = PF.AirC * 0.9f;
				TorqueSum += RightAxis * ((PitchErr * AirPitchK - AirPitchRate * AirPitchC) * Spec.PitchInertia);
				TorqueSum += FwdAxis * ((-RollErr * AirRollK - AirRollRate * AirRollC) * Spec.RollInertia);
			}
		}
	}

	// Aerodynamic drag tuned so the envelope + drag converge around the spec top speed (P23: calibrated for the
	// 300 km/h top gear; off-throttle deceleration now comes mostly from engine braking above).
	// ── 空气阻力：DragCoeff = M×引擎加速度/TopSpeed²，使动力包络与风阻在规格极速附近收敛（P23 已按 300km/h 标定）；松油门减速主要由上面发动机制动承担 ──
	const float Speed3D = VelM.Size();
	if (Speed3D > 0.05f)
	{
		const float DragCoeff = TuneMass * TuneEngineAccel / FMath::Max(TuneTopSpeed * TuneTopSpeed, 1.f);
		// P100 item 8: DragFactor retuned 0.06 -> 0.50 to match the flat torque curve + 1/v power limit above
		// (top gear now reaches TopSpeed instead of the old envelope fading to zero).
		ForceSum -= VelM * (Speed3D * DragCoeff * 0.50f);
	}
	// ── P50 气动下压力：随速度² 增长，作用点偏车尾 0.35m（气动焦点后移 → 高速后轴载荷↑、尾部更稳），极速时约 0.25g ──
	if (Speed3D > 3.f)
	{
		const float VFrac = Speed3D / FMath::Max(TuneTopSpeed, 1.f);
		const float DownN = TuneMass * 9.81f * 0.25f * VFrac * VFrac;
		const FVector FDown = -RotQ.GetUpVector() * DownN;
		const FVector AeroArm = RotQ.RotateVector(FVector(-0.35f, 0.f, 0.f));
		ForceSum += FDown;
		TorqueSum += FVector::CrossProduct(AeroArm, FDown);
	}
	// ── P50 空中空气动力：风标对正（车头朝水平速度方向）+ 横摆气动阻尼 → 跳台/沙丘飞跃落地时不再横着拍地 ──
	if (Grounded == 0 && SpeedAbs > 4.f)
	{
		FVector VH(VelM.X, VelM.Y, 0.f);
		if (VH.Normalize())
		{
			const float YawRateAir = FVector::DotProduct(OmegaW, FVector::UpVector);
			const float CrossZ = Fwd2D.X * VH.Y - Fwd2D.Y * VH.X;
			const float YawErr = FMath::Atan2(CrossZ, FVector::DotProduct(Fwd2D, VH));
			// P80：横摆风标与阻尼下调（2.6/1.8/3.5 → 1.5/1.4/2.2），保留更多空中横摆惯性，不再像被磁铁吸回航向
			const float YawAccAir = FMath::Clamp(YawErr * 1.5f - YawRateAir * 1.4f, -2.2f, 2.2f);
			TorqueSum += FVector::UpVector * (YawAccAir * Spec.YawInertia);
		}
	}

	// Underbody ground guards ("skid plates"): 8 probes on the chassis underside.
	// ── P58 护板探针（8 个：前后端中点、前后轴两侧、车侧中段两侧；位于轮底面之上 6cm，正常悬挂行程不触发）：由“刚性罚弹簧”改为“无弹性软土接触” ──
	// 旧版 F = clamp(5200·M·Pen − 150·M·VN, 0, 10g·M)：穿透 1~2cm 即打满 10g/探针，多探针叠加 20~30g，且沿坡面法线把水平车速放大成向上速度，
	// 在粗糙地形的山脊/小突起上给整车注入 8~25 m/s 的向上速度，直接把车弹飞（P58 bump QA 修复前实测 worstVz=8.1 m/s、upG=11.4g、probePen=18cm）。
	// 现在每个穿透探针只做两件事（不产生任何罚弹簧式的主动推力、不回弹）：
	//   1) 竖直方向无弹性支撑冲量：抵消探针点（含俯仰/侧倾角速度贡献）的向下速度——含有效质量 1/m + n·((I⁻¹(r×n))×r)，冲量沿世界 +Z；
	//   2) 刮擦阻力：护板压地时按探针点水平滑移速度施加拖拽力（单探针上限 0.4g，模拟护板刮进沙土/砾石，只减速不抬升）。
	// 残余穿透仍由积分后的位置钳制（PosM.Z += WorstPen，不注入垂直速度）兜底：车体不会沉入地面，也不会被弹飞。
	{
		const float BottomZ = -Spec.WheelRadius + 0.06f;
		const float SideHalf = Spec.TrackHalf + 0.03f;
		const float Fx = Spec.FrontAxle + 0.62f;
		const float Rx = Spec.RearAxle - 0.62f;
		const float Fx2 = Spec.FrontAxle + 0.30f;
		const float Rx2 = Spec.RearAxle - 0.30f;
		const FVector LocalProbes[8] = {
			FVector(Fx, 0.f, BottomZ), FVector(Rx, 0.f, BottomZ),
			FVector(Fx2, -SideHalf, BottomZ), FVector(Fx2, SideHalf, BottomZ),
			FVector(Rx2, -SideHalf, BottomZ), FVector(Rx2, SideHalf, BottomZ),
			FVector(0.f, -SideHalf, BottomZ), FVector(0.f, SideHalf, BottomZ) };
		// ── 机身系逆惯量：I⁻¹·τ = Rotate(Unrotate(τ) / (Roll, Pitch, Yaw) 惯量) ──
		const FVector InvInertiaLocal(1.f / FMath::Max(Spec.RollInertia, 1.f), 1.f / FMath::Max(Spec.PitchInertia, 1.f), 1.f / FMath::Max(Spec.YawInertia, 1.f));
		auto ApplyInvInertia = [&](const FVector& T) -> FVector
		{
			return RotQ.RotateVector(RotQ.UnrotateVector(T) * InvInertiaLocal);
		};
		// ── 探针点 r 沿方向 N 的广义逆质量 k = 1/m + N·((I⁻¹(r×N)) × r) ──
		auto EffMassInv = [&](const FVector& R, const FVector& N) -> float
		{
			const FVector RN = FVector::CrossProduct(R, N);
			return 1.f / FMath::Max(TuneMass, 1.f) + FVector::DotProduct(N, FVector::CrossProduct(ApplyInvInertia(RN), R));
		};
		const float ScrapeRate = TuneMass * 2.5f;            // 刮擦阻力：2.5/s × 水平滑移速度
		const float ScrapeCap = TuneMass * 9.81f * 0.40f;    // 单探针刮擦力上限 0.4g（多探针合计 ≤ ~1g 量级）
		float WorstPen = 0.f;
		float StepProbeForce = 0.f; // P58 QA: 本子步 8 个护板探针等效法向力（冲量/Dt）总和
		for (int32 ProbeIdx = 0; ProbeIdx < 8; ++ProbeIdx)
		{
			const FVector OffW = RotQ.RotateVector(LocalProbes[ProbeIdx]);
			const FVector WPos = PosM + OffW;
			const float GZ = FFuelTerrain::HeightCm(WPos.X * 100.f, WPos.Y * 100.f) * 0.01f;
			const float Pen = GZ - WPos.Z;
			WorstPen = FMath::Max(WorstPen, Pen);
			if (Pen <= 0.f) continue;
			const FVector PV = VelM + FVector::CrossProduct(OmegaW, OffW);
			// 1) 竖直无弹性支撑：只抵消向下速度（PV.Z<0），冲量沿世界 +Z，同步更新线速度与角速度（不把水平速度经坡面法线放大成向上速度）
			if (PV.Z < 0.f)
			{
				const float Kz = FMath::Max(EffMassInv(OffW, FVector::UpVector), 1e-6f);
				const float Jz = -PV.Z / Kz;
				const FVector Imp(0.f, 0.f, Jz);
				VelM += Imp / FMath::Max(TuneMass, 1.f);
				OmegaW += ApplyInvInertia(FVector::CrossProduct(OffW, Imp));
				StepProbeForce += Jz / FMath::Max(Dt, 1e-4f);
			}
			// 2) 刮擦阻力：探针点水平滑移 → 反向拖拽（有上限，不会把车猛拽停，也不会产生垂直冲量）
			const FVector VH(PV.X, PV.Y, 0.f);
			const float VHLen = VH.Size();
			if (VHLen > 1e-3f)
			{
				const float DragMag = FMath::Min(VHLen * ScrapeRate, ScrapeCap);
				const FVector DragF = -(VH / VHLen) * DragMag;
				ForceSum += DragF;
				TorqueSum += FVector::CrossProduct(OffW, DragF);
			}
		}
		// ── P58 QA：记录护板探针穿透深度/等效法向力峰值与子步数（用于 bump 巡检测试“地形小突起弹飞”修复前后对比）──
		if (WorstPen > 0.004f)
		{
			++QaProbeSteps;
			QaProbeMaxPenCm = FMath::Max(QaProbeMaxPenCm, WorstPen * 100.f);
		}
		QaProbeMaxForceG = FMath::Max(QaProbeMaxForceG, StepProbeForce / (TuneMass * 9.81f));
		// P58 QA：积分前的净向上加速度峰值（g，已扣掉重力 1g）= (轮/重力/阻力合力 + 护板冲量等效法向力) / (m·g) + 1；修复后应回落到悬挂上限附近
		QaMaxUpAccelG = FMath::Max(QaMaxUpAccelG, (ForceSum.Z + StepProbeForce) / (TuneMass * 9.81f) + 1.f);
		(void)WorstPen; // force stage; the durable "no sink" metric is recorded by the post-step clamp below
	}

	// Integrate linear motion (external wind / vortex acceleration from the sandstorm engine, m/s^2)
	// ── 线运动积分：a = 合力/质量 + 外部风场/龙卷风加速度（来自沙暴引擎），更新速度与位置 ──
	const FVector Accel = ForceSum / TuneMass + WindAccelM;
	VelM += Accel * Dt;
	PosM += VelM * Dt;
	// ── P34u 落地收侧滑：落地稳定窗口内且至少两轮接地时，把“车身侧向速度分量”按 exp(-6/s) 快速收掉（约 0.3s 消除 85%），
	//    前向分量不动 → 修掉“落地后整车横着滑出去”的手感 ──
	// ── P46 落地侧滑加重修正：衰减率 6/s → 14/s（0.2s 消掉 ~94% 侧向滑移）；窗口内同时压掉向上的弹起速度与多余横摆 ──
	if (LandingTractionT > 0.f && Grounded >= 2)
	{
		// P80：按实际落地冲击缩放（轻落 0.25 → 侧滑 6.5/s、上弹 2.7/s、横摆 1.5/s；重落 1.0 时保持 P46 的 14/8/5/s）
		const float LS = FMath::Clamp(LandingStrength, 0.25f, 1.f);
		const float LatRate = 4.f + 10.f * LS;
		const float UpRate = 1.5f + 6.5f * LS;
		const float YawRate = 1.f + 4.f * LS;
		FVector FH(BodyFwd.X, BodyFwd.Y, 0.f);
		if (FH.Normalize())
		{
			const FVector RH = FVector::CrossProduct(FVector::UpVector, FH);
			const float VLatNow = FVector::DotProduct(VelM, RH);
			VelM += RH * (VLatNow * (FMath::Exp(-LatRate * Dt) - 1.f));
		}
		// 落地吸能：窗口内向上的速度按 exp(-UpRate/s) 衰减，减少“触地—弹起”二次离地（重落保持 P46 强度）
		if (VelM.Z > 0.f) VelM.Z *= FMath::Exp(-UpRate * Dt);
		// 落地横摆收敛：抑制落地时车身被不平衡地面“拧”出的横摆角速度
		const float YawLand = FVector::DotProduct(OmegaW, FVector::UpVector);
		OmegaW -= FVector::UpVector * (YawLand * (1.f - FMath::Exp(-YawRate * Dt)));
		// ── P91 落地防翘尾：落地窗口内对俯仰/横滚角速度追加 4~10/s 阻尼，吸收触地瞬间前后轴不平衡冲击造成的尾跳 ──
		const FVector LRight = RotQ.GetRightVector();
		const FVector LFwd = RotQ.GetForwardVector();
		const float LPitch = FVector::DotProduct(OmegaW, LRight);
		const float LRoll = FVector::DotProduct(OmegaW, LFwd);
		OmegaW -= LRight * (LPitch * (1.f - FMath::Exp(-(4.f + 6.f * LS) * Dt)));
		OmegaW -= LFwd * (LRoll * (1.f - FMath::Exp(-(3.f + 4.f * LS) * Dt)));
	}
	else if (BrakeCmd > 0.15f && SpeedAbs > 6.f && Grounded >= 2 && !bInHandbrake)
	{
		// ── P46 刹车甩尾修复②：重刹时把“车身侧滑速度”按 exp(-2.5/s) 收掉（ESC 式），抵消路面横坡/载荷不均带来的侧向漂移 ──
		FVector FH(BodyFwd.X, BodyFwd.Y, 0.f);
		if (FH.Normalize())
		{
			const FVector RH = FVector::CrossProduct(FVector::UpVector, FH);
			const float VLatNow = FVector::DotProduct(VelM, RH);
			VelM += RH * (VLatNow * (FMath::Exp(-2.5f * Dt) - 1.f));
		}
	}

	// Integrate angular motion using the body-aligned inertia tensor
	// ── 角运动积分：合力矩转到机体系，按 Roll/Pitch/Yaw 三轴惯量求角加速度；角速度按接地(1.15)/腾空(0.35)指数阻尼，上限 6rad/s；用轴角四元数积分姿态并归一化 ──
	const FVector TorqueLocal = RotQ.UnrotateVector(TorqueSum);
	const FVector AngAccLocal(TorqueLocal.X / Spec.RollInertia, TorqueLocal.Y / Spec.PitchInertia, TorqueLocal.Z / Spec.YawInertia);
	const FVector AngAccW = RotQ.RotateVector(AngAccLocal);
	OmegaW += AngAccW * Dt;
	const float AngDamp = Grounded > 0 ? 1.15f : 0.35f;
	OmegaW *= FMath::Exp(-AngDamp * Dt);
	if (OmegaW.SizeSquared() > 36.f) OmegaW = OmegaW.GetSafeNormal() * 6.f;
	// ── 接地时俯仰角速度安全上限（PitchFix.RateCap）；空中翻滚不受限 ──
	if (Grounded >= 2 && VehicleLocal::PitchFix().bEnabled && VehicleLocal::PitchFix().RateCap > 0.f)
	{
		// Safety cap on chassis pitch rate while the wheels are planted (airborne flips are untouched).
		const FVector RightAxis = RotQ.GetRightVector();
		const float PitchOmega = FVector::DotProduct(OmegaW, RightAxis);
		const float MaxPitchOmega = VehicleLocal::PitchFix().RateCap;
		if (FMath::Abs(PitchOmega) > MaxPitchOmega)
		{
			OmegaW -= RightAxis * (PitchOmega - FMath::Clamp(PitchOmega, -MaxPitchOmega, MaxPitchOmega));
		}
	}

	const float OmegaLen = OmegaW.Size();
	if (OmegaLen > 1e-5f)
	{
		const FQuat DQ(OmegaW / OmegaLen, OmegaLen * Dt);
		RotQ = (DQ * RotQ).GetNormalized();
	}

	// Chassis never sinks through the terrain; soft bounce if it bottoms out.
	// ── 车体中心不得低于地表 +0.34m：触底时把 Z 抬回、向下速度几乎吸收（P33 反弹 12%→3%，不再像皮球一样顶起）、水平速度与角速度略衰减 ──
	const float GroundHere = FFuelTerrain::HeightCm(PosM.X * 100.f, PosM.Y * 100.f) * 0.01f;
	const float MinCenter = GroundHere + 0.34f;
	if (PosM.Z < MinCenter)
	{
		PosM.Z = MinCenter;
		if (VelM.Z < 0.f) VelM.Z = -VelM.Z * 0.03f;
		VelM.X *= 0.985f;
		VelM.Y *= 0.985f;
		OmegaW *= 0.94f;
	}

	// Post-integration underbody safety clamp: the spring/damper probes above only limit landing velocity, so a
	// fast nose-first landing on a dune slip face can still carry the chassis >30 cm into the sand within one
	// step. Re-evaluate the same 8 skid-plate probes with the final pose and lift the body out of the terrain
	// (killing downward speed and bleeding spin) until every probe sits on or above the surface. The residual
	// after this clamp is what QaMaxBodyPenCm records, i.e. the worst penetration that can ever be rendered.
	{
		const float BottomZ = -Spec.WheelRadius + 0.06f;
		const float SideHalf = Spec.TrackHalf + 0.03f;
		const float Fx = Spec.FrontAxle + 0.62f;
		const float Rx = Spec.RearAxle - 0.62f;
		const float Fx2 = Spec.FrontAxle + 0.30f;
		const float Rx2 = Spec.RearAxle - 0.30f;
		const int32 NumFixed = 12;
		const FVector LocalProbes[12] = {
			FVector(Fx, 0.f, BottomZ), FVector(Rx, 0.f, BottomZ),
			FVector(Fx2, -SideHalf, BottomZ), FVector(Fx2, SideHalf, BottomZ),
			FVector(Rx2, -SideHalf, BottomZ), FVector(Rx2, SideHalf, BottomZ),
			FVector(0.f, -SideHalf, BottomZ), FVector(0.f, SideHalf, BottomZ),
			FVector(Fx, -SideHalf, BottomZ), FVector(Fx, SideHalf, BottomZ),
			FVector(Rx, -SideHalf, BottomZ), FVector(Rx, SideHalf, BottomZ) };
		float ResidualPen = 0.f;
		// ── P100 item 6：颠簸路段仍穿模的修正 ──
		//  (a) 固定护板探针 8→12（补上四个车身角，侧裙/保险杠角不再落在探针网格外）；
		//  (b) 地形曲率安全垫：在车心沿车身前后/左右各取 ±35cm 高度，二阶差分估计局部曲率；
		//      探针间距 ~27×30cm 之间的地表凸起/三角网对角脊可能高于探针采样 1~3cm，按曲率抬高 GZ 0.22×ΔH（夹 0~6cm）；
		//      另加 1.2cm 网格/渲染插值安全余量；
		//  (c) 钳制轮数 3→4，收敛阈值 0.4cm→0.2cm，并在结束后实测残余穿透写入 QaMaxBodyPenCm（旧版最后一轮直接写 0 掩盖残余）。──
		const FVector Hf2D = Fwd2D;
		const FVector Hr2D = FVector(-Hf2D.Y, Hf2D.X, 0.f);
		const float HcPad = FFuelTerrain::HeightCm(PosM.X * 100.f, PosM.Y * 100.f) * 0.01f;
		auto HAtPad = [this](const FVector& P) { return FFuelTerrain::HeightCm(P.X * 100.f, P.Y * 100.f) * 0.01f; };
		const float Dpad = 0.35f;
		const float Cf = HAtPad(PosM + Hf2D * Dpad) + HAtPad(PosM - Hf2D * Dpad) - 2.f * HcPad;
		const float Cr = HAtPad(PosM + Hr2D * Dpad) + HAtPad(PosM - Hr2D * Dpad) - 2.f * HcPad;
		const float CurvPadM = FMath::Clamp(0.22f * FMath::Max(0.f, FMath::Max(Cf, Cr)), 0.f, 0.06f) + 0.012f;
		// ── P84/P85：除 12 个护板探针外，再加入由真实车身网格底部栅格化出的 30~45 个探针（侧裙/翼子板/保险杠最低点）。
		//   探针存的是 BodyRoot 本地坐标（P85），这里叠加当前车身视觉高度 ComputeBodyRootZCm()：
		//   静态已补偿悬挂压缩并保留 ≥4cm 离地余量，正常行驶不再触发钳制抢轮胎载荷（修复无法驱动/空转不前进）；
		//   仅在真正过坎/落地压缩超过余量时最多 4 轮抬升，防止可见网格切入地形。──
		auto ComputeWorstBodyPen = [&]() -> float
		{
			float WorstPen = 0.f;
			const float BodyRootRelZM = ComputeBodyRootZCm() * 0.01f;
			auto EvalLocal = [&](const FVector& LP)
			{
				const FVector WPos = PosM + RotQ.RotateVector(LP);
				const float GZ = FFuelTerrain::HeightCm(WPos.X * 100.f, WPos.Y * 100.f) * 0.01f + CurvPadM;
				WorstPen = FMath::Max(WorstPen, GZ - WPos.Z);
			};
			for (int32 ProbeIdx = 0; ProbeIdx < NumFixed; ++ProbeIdx) EvalLocal(LocalProbes[ProbeIdx]);
			for (const FVector& LP : TerrainProbeLocalCm)
			{
				EvalLocal(FVector(LP.X * 0.01f, LP.Y * 0.01f, LP.Z * 0.01f + BodyRootRelZM));
			}
			return WorstPen;
		};
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			const float WorstPen = ComputeWorstBodyPen();
			if (WorstPen <= 0.002f)
			{
				ResidualPen = FMath::Max(0.f, WorstPen);
				break;
			}
			PosM.Z += WorstPen;
			if (VelM.Z < 0.f) VelM.Z = 0.f;
			OmegaW *= 0.88f;
		}
		ResidualPen = FMath::Max(0.f, ComputeWorstBodyPen());
		// ── 积分后二次穿地钳制：复用上面 8 个护板探针的本地坐标（BottomZ/侧半宽/前后 X），最多 2 轮：若最深穿透>4mm 则整车抬升该量、清零向下速度、角速度×0.88；残留穿透记入 QaMaxBodyPenCm 作为渲染可见的最大穿地量 ──
		QaMaxBodyPenCm = FMath::Max(QaMaxBodyPenCm, ResidualPen * 100.f);
		PosM.Z = FMath::Max(PosM.Z, MinCenter);
	}

	// Hard play-area boundary (inside the enclosing mountain wall / Sinai massif rim).
	// ── 硬性可玩区边界：西奈地图以东经原点 ±SinaiPlayHalf 为界，其它地图用 ±PlayHalf；越界则拉回并把法向速度反向×0.25 ──
	if (PosM.X > FuelConst::SinaiThresholdXCm * 0.01f)
	{
		const float OX = FuelConst::SinaiOriginXCm * 0.01f;
		const float SL = FuelConst::SinaiPlayHalfCm * 0.01f;
		if (PosM.X > OX + SL) { PosM.X = OX + SL; VelM.X = -FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.X < OX - SL) { PosM.X = OX - SL; VelM.X = FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.Y > SL) { PosM.Y = SL; VelM.Y = -FMath::Abs(VelM.Y) * 0.25f; }
		if (PosM.Y < -SL) { PosM.Y = -SL; VelM.Y = FMath::Abs(VelM.Y) * 0.25f; }
	}
	else
	{
		const float LimM = FuelConst::PlayHalfCm * 0.01f;
		if (PosM.X > LimM) { PosM.X = LimM; VelM.X = -FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.X < -LimM) { PosM.X = -LimM; VelM.X = FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.Y > LimM) { PosM.Y = LimM; VelM.Y = -FMath::Abs(VelM.Y) * 0.25f; }
		if (PosM.Y < -LimM) { PosM.Y = -LimM; VelM.Y = FMath::Abs(VelM.Y) * 0.25f; }
	}

	// Scene collision: solid colliders (terrain ridges, gantry legs, walls, grandstands, cliffs, trees...) push
	// the car out and bounce it; knockable small props (water barriers, markers, flag poles, tire stacks, boards)
	// are launched away and stop blocking the car.
	// ── 场景碰撞：调用 AFuelWorld::ResolveVehicleCollisions（静态碰撞体推开回弹、可撞飞小道具被抛飞、触发镜头抖动与玩家碰撞日志）；随后在非 AI/非展厅/未冻结时调用 ResolveCrushables 碾平草丛/碎石/小灌木（轻微减速+镜头微震）──
	if (AFuelGameMode* GM2 = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		if (AFuelWorld* W = (bQaSkipWorldCollision ? nullptr : GM2->World))
		{
			const float HalfW = Spec.TrackHalf + 0.10f;
			const AFuelWorld::FFuelVehicleHit Hit = W->ResolveVehicleCollisions(PosM, VelM, OmegaW, RotQ, HalfW, Spec.FrontAxle, Spec.RearAxle, TuneMass,
				CollisionHullLocalCm.Num() >= 3 ? &CollisionHullLocalCm : nullptr);
			// ── 静态碰撞命中：计 QaStaticHits、记录最大撞击速度、按冲击大小（>2m/s）设置 0.12..0.42s 镜头抖动；玩家 >1.5m/s 输出 [P25QA] PlayerHit 遥测日志 ──
			if (Hit.bStaticHit)
			{
				++QaStaticHits;
				QaMaxImpactMps = FMath::Max(QaMaxImpactMps, Hit.ImpactMps);
				if (Hit.ImpactMps > 2.0f) CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(Hit.ImpactMps * 0.035f, 0.12f, 0.42f));
				// P62：玩家碰撞音——>5.5m/s 播重撞（金属闷响+碎裂尾音），否则轻撞；0.16s 冷却防连环触发
				if (!bAIControlled && !bShowroom && !bFrozen && Hit.ImpactMps > 1.2f && CollisionSfxCooldown <= 0.f)
				{
					CollisionSfxCooldown = 0.16f;
					const TCHAR* Snd = Hit.ImpactMps > 5.5f ? TEXT("SFX_Collision_Heavy") : TEXT("SFX_Collision_Light");
					FuelAudio::Play2D(GetWorld(), Snd, FMath::Clamp(0.32f + Hit.ImpactMps * 0.07f, 0.32f, 0.95f), 1.0f, 0.06f);
				}
				// P25 QA: player-only solid-hit telemetry (AI cars hit the same colliders but must not be logged here).
				if (!bAIControlled && Hit.ImpactMps > 1.5f)
				{
					UE_LOG(LogTemp, Display, TEXT("[P25QA] PlayerHit t=%.1f impact=%.1f kmh=%.0f pos=(%.1f,%.1f) col#%d center=(%.0f,%.0f,%.0f) R=%.0f Z=[%.0f,%.0f]"),
						GetWorld()->GetTimeSeconds(), Hit.ImpactMps, VelM.Size() * 3.6f, PosM.X, PosM.Y,
						Hit.HitCol, Hit.HitCenterCm.X, Hit.HitCenterCm.Y, Hit.HitCenterCm.Z, Hit.HitRadiusCm, Hit.HitZMinCm, Hit.HitZMaxCm);
				}
			}
			// ── 可撞飞小道具（水马/路标/旗杆/轮胎堆/广告牌等）被撞飞：计 QaKnockHits、更新最大撞击速度、>3m/s 设 0.08..0.22s 镜头抖动 ──
			if (Hit.bPropKnocked)
			{
				++QaKnockHits;
				QaMaxImpactMps = FMath::Max(QaMaxImpactMps, Hit.ImpactMps);
				if (Hit.ImpactMps > 3.0f) CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(Hit.ImpactMps * 0.018f, 0.08f, 0.22f));
				// P62：撞飞道具音（水马/路标/旗杆/轮胎堆等清脆撞击）
				if (!bAIControlled && !bShowroom && !bFrozen && Hit.ImpactMps > 1.0f && PropSfxCooldown <= 0.f)
				{
					PropSfxCooldown = 0.14f;
					FuelAudio::Play2D(GetWorld(), TEXT("SFX_Prop_Hit"), FMath::Clamp(0.35f + Hit.ImpactMps * 0.06f, 0.35f, 0.85f), 1.0f, 0.10f);
				}
			}
			// P23: soft scatter (grass / gravel / low scrub / small rocks) gets flattened under the chassis.
			// It never blocks the car — just a light scrub drag plus a faint chassis / camera rumble.
			// ── P23 软性散布物（草/碎石/低灌木/小石）在车底被压平：不挡车，只给轻微阻力与车身/镜头微震；P26 传入侧滑速度与偏航角速度，转弯时碎石会被横向踢飞 ──
			if (!bAIControlled && !bShowroom && !bFrozen)
			{
				// P26: pass the car's lateral slip + yaw rate so pebbles / gravel get flicked sideways when cornering
				const FVector Right2D = FVector::CrossProduct(FVector::UpVector, Fwd2D);
				const float LatSlipMps = FVector::DotProduct(VelM, Right2D);
				const float CrushYawRate = OmegaW.Z;
				TArray<FVector> SlabHits;
				SlabHits.Reserve(4);
				const int32 Crushed = W->ResolveCrushables(PosM, Fwd2D, HalfW, Spec.FrontAxle, Spec.RearAxle, LatSlipMps, CrushYawRate, &SlabHits);
				if (Crushed > 0)
				{
					QaCrushHits += Crushed;
					const float Slow = 1.f - 0.0035f * FMath::Min(Crushed, 10);
					VelM.X *= Slow; VelM.Y *= Slow;
					CameraShakeTime = FMath::Max(CameraShakeTime, 0.045f);
					// P62：压过草丛/碎石/小灌木的碎屑声（随碾压数量略增，0.30s 冷却防连响）
					if (CrushSfxCooldown <= 0.f)
					{
						CrushSfxCooldown = 0.30f;
						FuelAudio::Play2D(GetWorld(), TEXT("SFX_Crush"), FMath::Clamp(0.30f + 0.035f * FMath::Min(Crushed, 8), 0.30f, 0.60f), 1.0f, 0.12f);
					}
				}
				// P28: slab rocks (never flung / flattened) kick the suspension at the wheel nearest the touch point.
				// ── P28 片状岩石：永不飞、永不压平，按碰撞点相对车身的前后/左右方向选最近车轮，给该轮注入 0.035..0.09m 的 SlabBump（P33 由 0.06..0.15 下调，随车速增大，×0.8..1.2 随机）并设 0.05s 镜头抖动，模拟车轮被石板顶起的一下悬挂冲击 ──
				for (int32 SI = 0; SI < SlabHits.Num(); ++SI)
				{
					const FVector D = SlabHits[SI] - PosM * 100.f;
					const float AlongM = FVector::DotProduct(D, Fwd2D) * 0.01f;
					const float LatM = FVector::DotProduct(D, Right2D) * 0.01f;
					const int32 WI = (AlongM >= 0.f ? 0 : 2) + (LatM >= 0.f ? 1 : 0);
					const float Hard = FMath::Clamp(VelM.Size() * 0.004f, 0.035f, 0.09f);
					SlabBump[WI] = FMath::Max(SlabBump[WI], Hard * FMath::FRandRange(0.8f, 1.2f));
					CameraShakeTime = FMath::Max(CameraShakeTime, 0.05f);
					// P62：片状岩石顶起悬挂的闷响（0.11s 冷却，随机音高）
					if (SlabSfxCooldown <= 0.f)
					{
						SlabSfxCooldown = 0.11f;
						FuelAudio::Play2D(GetWorld(), TEXT("SFX_Suspension"), FMath::Clamp(0.40f + VelM.Size() * 0.012f, 0.40f, 0.72f), 1.0f, 0.12f);
					}
				}
			}
		}
	}
	// P58 QA：本子步结束时的向上垂直速度峰值（m/s）——正常过坎 < 3，被突起弹飞时可达 10~25
	QaMaxVelZMps = FMath::Max(QaMaxVelZMps, VelM.Z);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::Tick
// 作用：车辆每帧主循环（详见文件头“二、Tick”）：dt 夹取 → 车辆画质热同步 → 展厅分支 → 输入采集/右摇杆视角 → 控制平滑 →
//   氮气消耗/回充 → 3 个物理子步 → 遥测/仪表/翻车/卡死/逆行检测 → 同步 Actor 变换 → 外观/镜头/音频/车灯更新 → 抖动衰减。
// 参数：DeltaSeconds —— 本帧时长（秒）
// ----------------------------------------------------------------------------
void AFuelVehicle::Tick(float DeltaSeconds)
{
	FFuelP96Scope P96ActScope(FP96A_VEH);
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(FMath::Max(DeltaSeconds, 0.0001f), 0.045f);

	// P27: live-sync the vehicle-only quality tier when it was changed in the options menu.
	// ── P27：选项菜单改动车辆单独画质后实时同步 ──
	if (AppliedVehQuality != FFuelGraphics::GetVehicleQuality()) { ApplyVehicleQuality(); }

	// ── 展厅模式：四轮悬挂取自由长、不接地，只同步位置/车轮外观，隐藏氮气火焰，仪表归零（转速怠速 0.12、1 档），不跑物理 ──
	if (bShowroom)
	{
		ShowroomTime += Dt;
		const FVehicleSpec& Spec = GetSpec();
		for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = EffRestLength(); bWheelContact[I] = false; }
		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
		for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
		for (UStaticMeshComponent* Flame : FlameMeshes) if (Flame) Flame->SetVisibility(false);
		SpeedKmh = 0.f; ForwardSpeed = 0.f; EngineRPM = 0.12f; bBoosting = false; NumGrounded = 4; AirTime = 0.f;
		Gear = 1; GearRatio = 0.f; GearShiftT = 0.f; CamLookYawDeg = 0.f;
		UpdateCamera(Dt);
		UpdateAudio(Dt);
		UpdateHeadlights();
		// ── P49：展厅/菜单背景里车辆静止展示，挡泥板仍要随风轻摆（展厅分支不经 UpdateVisuals，这里单独推进）──
		UpdateMudflaps(Dt);
		return;
	}

	// ── P75：暂停菜单期间世界模拟已冻结且本车 bFrozen —— 输入/外观/尘效/音频/镜头等每帧工作全部跳过（暂停页纯渲染）──
	if (bFrozen)
	{
		if (AFuelGameMode* PauseGM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr)
		{
			if (PauseGM->World && PauseGM->World->IsSimulationPaused()) return;
		}
	}

	// P76-4：远景 AI 车辆表现 LOD —— 距玩家相机 > 80m 的 AI 车只做物理/AI，不做每帧表现工作：
	//   车轮/氮气火焰视觉降到 10Hz、跳过挡泥板 Verlet 软体、跳过镜头与音频、大灯强度随视觉节拍更新。
	const bool bAIPresentation = bAIControlled && !bShowroom;
	bool bFarAILod = false;
	if (bAIPresentation)
	{
		FVector RefPos = PosM * 100.f;
		if (UWorld* W = GetWorld())
		{
			if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(W, 0)) RefPos = PCM->GetCameraLocation();
			else if (APawn* PPawn = UGameplayStatics::GetPlayerPawn(W, 0)) RefPos = PPawn->GetActorLocation();
		}
		bFarAILod = FVector::DistSquared(PosM * 100.f, RefPos) > FMath::Square(8000.f);
	}

	// ── 输入来源：AI/自动驾驶走 UpdateAIInput，玩家走 ReadPlayerInput（键盘/手柄写 InThrottle/InBrake/InSteer/PadLookX 等）──
	if (bAIControlled || bAutoPilot) UpdateAIInput(Dt);
	else ReadPlayerInput(Dt);

	// P23: right-stick look-around yaw (smoothed; springs back to centre when the stick is released)
	{
		// ── P23 右摇杆水平看视野：目标偏航 ±115°，推杆时 9/s 逼近、松开时 5.5/s 回中；同时衰减换挡计时 GearShiftT ──
		const float LookTarget = FMath::Clamp(PadLookX, -1.f, 1.f) * 115.f;
		const float LookRate = FMath::Abs(PadLookX) > 0.05f ? 9.f : 5.5f;
		CamLookYawDeg = FMath::FInterpTo(CamLookYawDeg, LookTarget, Dt, LookRate);
		GearShiftT = FMath::Max(0.f, GearShiftT - Dt);
	}

	if (!bFrozen)
	{
		// ── 控制输入平滑（P26 转向齿条更快 7.0/8.5→8.0/11.0；P33 更快更跟手：转向 10.0(AI)/15.0(玩家)）：转向、油门 9、刹车 12 的指数逼近 ──
		// P46 强化转弯：转向齿条响应 15 → 22（AI 10 → 14），打方向“跟手”不拖沓
		// P61：转向齿条响应 22 → 28（AI 14 → 18），键盘/手柄打方向几乎即时到位
		const float SteerRate = (bAIControlled || bAutoPilot) ? 18.0f : 28.0f; // P26: 8.0 / 11.0; P33: 10.0 / 15.0; P46: 14.0 / 22.0; P61: 18.0 / 28.0
		// P33: steering sensitivity (0.6..1.4) and the optional drive assist are applied ONCE here on the target that feeds
		// the smoothing filter, so the slider actually changes the steering and the assist only trims ~10 % of lock at top
		// speed under throttle (was up to 22 % and, being applied inside the physics substeps, never reached SteerSmoothed).
		// ── P33：转向灵敏度与驾驶辅助在平滑前作用于目标值（每帧一次）；辅助仅在全油门高速时最多收 10% 锁角，保持低速与收油时转向完全跟手 ──
		float SteerTarget = FMath::Clamp(InSteer * TunedSens, -1.f, 1.f);
		// ── P64：删除驾驶辅助在全油门高速时削 4% 锁角（P33 10% → P61 4%）——锁角现在已按抓地上限反推，这一刀只是净损失；
		//    辅助对抓地的 +5%（见 SimulateStep 的 GripMul）保留 ──
		SteerSmoothed = FMath::FInterpTo(SteerSmoothed, SteerTarget, Dt, SteerRate);
		ThrottleSmoothed = FMath::FInterpTo(ThrottleSmoothed, InThrottle, Dt, 9.f);
		BrakeSmoothed = FMath::FInterpTo(BrakeSmoothed, InBrake, Dt, 12.f);
	}
	else
	{
		InThrottle = InBrake = InSteer = 0.f;
		bInBoost = false;
		SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
	}

	// ── 氮气状态：需控制启用+未冻结+按住氮气+油门>0.1+余量>0.5+未处于用空锁定；激活时每秒消耗 23，否则每秒回充 8 到 MaxBoost ──
	// 用空（BoostMeter 见底）后置 bBoostLockedEmpty，必须回充到 ≥10% MaxBoost 才解锁，期间按氮气键不会点火（回充照常进行）。
	const float BoostUnlockMeter = 0.10f * MaxBoost;
	if (bBoostLockedEmpty && BoostMeter >= BoostUnlockMeter - 1e-3f) bBoostLockedEmpty = false;
	const bool bWantBoost = bControlsEnabled && !bFrozen && bInBoost && InThrottle > 0.1f && BoostMeter > 0.5f && !bBoostLockedEmpty;
	bBoosting = bWantBoost;
	if (bBoosting)
	{
		BoostMeter = FMath::Max(0.f, BoostMeter - 23.f * Dt);
		if (BoostMeter <= 0.5f)
		{
			BoostMeter = 0.f;
			bBoostLockedEmpty = true;
			bBoosting = false;
		}
	}
	else if (!bFrozen)
	{
		BoostMeter = FMath::Min(MaxBoost, BoostMeter + 8.0f * Dt);
	}

	if (!bFrozen)
	{
		// ── 物理固定 3 子步积分（提升高速碰撞稳定性）；随后让 SlabBump 以 1.1/s 衰减（约 0.1s 消退，一块石板只颠一下）──
		// ── P34u：落地抓地稳定窗口倒计时（在子步消耗之前先递减）──
		LandingTractionT = FMath::Max(0.f, LandingTractionT - Dt);
		const int32 Steps = 3;
		const float SDt = Dt / static_cast<float>(Steps);
		for (int32 S = 0; S < Steps; ++S) SimulateStep(SDt);
		// ── P99b：整帧结束仍处于接地状态时，记录当前原始输入作为“起跳时仍按住的地面输入”；离地帧不再覆盖，保持离地前最后一帧的值 ──
		if (NumGrounded > 0)
		{
			AirHoldThrottle = InThrottle;
			AirHoldBrake = InBrake;
			AirHoldSteer = InSteer;
		}
		// P28: let a slab-rock jolt die away (~0.1 s) so the suspension absorbs one clean bump per slab
		for (int32 I = 0; I < 4; ++I) SlabBump[I] = FMath::Max(0.f, SlabBump[I] - Dt * 1.1f);

		// QA telemetry: chassis pitch relative to the terrain plane under the car (wheelie / nose-dive magnitude).
		// ── QA 遥测：车身相对车下地形平面的俯仰角（抬头/点头幅度）峰值与均值、俯仰角速度峰值，供 QA 报告评估稳定性 ──
		if (NumGrounded >= 2)
		{
			const FVector GN0 = FFuelTerrain::NormalAt(PosM.X * 100.f, PosM.Y * 100.f);
			const float SinPitch = FVector::DotProduct(RotQ.GetForwardVector(), GN0);
			const float PitchDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinPitch, -1.f, 1.f)));
			QaPitchPeakDeg = FMath::Max(QaPitchPeakDeg, FMath::Abs(PitchDeg));
			QaPitchSumDeg += FMath::Abs(PitchDeg) * Dt;
			QaPitchTime += Dt;
			QaPitchRatePeak = FMath::Max(QaPitchRatePeak, FMath::Abs(FVector::DotProduct(OmegaW, RotQ.GetRightVector())));
		}
		QaTopSpeedMps = FMath::Max(QaTopSpeedMps, VelM.Size());
		QaAirTimePeak = FMath::Max(QaAirTimePeak, AirTime);

		// Telemetry
		const FVector Fwd2D = GetForward2D();
		const FVector Right2D = GetRight2D();
		ForwardSpeed = FVector::DotProduct(VelM, Fwd2D);
		// P50：车速改用水平速度模长（漂移/侧滑时不再低估实际车速）
		SpeedKmh = FVector(VelM.X, VelM.Y, 0.f).Size() * 3.6f;
		SlipAmount = FMath::Abs(FVector::DotProduct(VelM, Right2D));
		const FVehicleSpec& Spec = GetSpec();
		// P23: engine rpm follows the gearbox (saw-tooth across shifts) instead of raw road speed.
		// ── P23 引擎转速跟随变速箱（换挡呈锯齿波）而非单纯路速：0.16 怠速 + 0.74×档位比 + 0.10×油门 + 0.08 氮气 ──
		EngineRPM = FMath::Clamp(0.16f + GearRatio * 0.74f + ThrottleSmoothed * 0.10f + (bBoosting ? 0.08f : 0.f), 0.1f, 1.05f);

		const float PX = PosM.X * 100.f, PY = PosM.Y * 100.f;
		// ── 地表信息：生物群系名、赛道遮罩（>0.62 判定在赛道上）、积雪量→当前区域/地表显示名（本地化），并按规格/调校/地形计算 SurfaceGrip ──
		const EFuelBiome Biome = FFuelTerrain::BiomeAt(PX, PY);
		CurrentZone = FFuelTerrain::BiomeName(Biome);
		const float TM = FFuelTerrain::TrackMaskAt(PX, PY);
		bOnTrack = TM > 0.62f;
		const float Snow = FFuelTerrain::SnowAmountAt(PX, PY);
		SurfaceGrip = Spec.Grip * Tuning.Grip * FFuelTerrain::GripAt(PX, PY);
		if (Snow > 0.35f) SurfaceName = FFuelLoc::T(TEXT("SNOW & ICE"));
		else if (Biome >= EFuelBiome::SinaiStart) SurfaceName = FFuelTerrain::SinaiSurfaceName(PX, PY);
		else if (TM > 0.55f) SurfaceName = FFuelLoc::T(TEXT("PACKED DIRT"));
		else if (Biome == EFuelBiome::Canyon) SurfaceName = FFuelLoc::T(TEXT("SANDSTONE"));
		else if (Biome == EFuelBiome::Basalt) SurfaceName = FFuelLoc::T(TEXT("WET BASALT"));
		else SurfaceName = FFuelLoc::T(TEXT("LOOSE SAND"));

		// ── 腾空计时：四轮离地累计 AirborneTimer/AirTime；落地时若滞空>0.25s 记入 LastLanding ──
		if (NumGrounded == 0)
		{
			AirborneTimer += Dt;
			AirTime = AirborneTimer;
			// P80：记录腾空期间最大下落速度，用于落地稳定窗口/强度按真实冲击缩放
			AirImpactSpeedMps = FMath::Max(AirImpactSpeedMps, FMath::Max(0.f, -VelM.Z));
		}
		else
		{
			if (AirborneTimer > 0.25f)
			{
				LastLanding = AirborneTimer;
				// P62：重落地音（滞空越久越响，0.35..0.95），随机音高
				if (!bAIControlled && !bShowroom)
				{
					FuelAudio::Play2D(GetWorld(), TEXT("SFX_Landing"), FMath::Clamp(0.35f + AirborneTimer * 0.26f, 0.35f, 0.95f), 1.0f, 0.05f);
				}
			}
			// ── P34u/P46/P80 落地抓地稳定：滞空 >0.08s 后重新接地 → 按实际冲击开窗口；轻跳只给短而弱的稳定，
			//    重落地保持 0.90s 强稳定（P46 参数在 Strength=1 时完全一致）─
			if (AirborneTimer > 0.08f)
			{
				const float ImpactK = FMath::Clamp((AirImpactSpeedMps - 1.f) / 10.f, 0.f, 1.f);
				LandingStrength = 0.25f + 0.75f * ImpactK;
				LandingTractionT = 0.25f + 0.65f * ImpactK;
			}
			AirborneTimer = 0.f;
			AirTime = 0.f;
			AirImpactSpeedMps = 0.f;
		}

		// ── 翻车检测：车顶朝下（up.z<0.12）持续计时，超过阈值（玩家 2.1s / AI 1.15s）触发 RecoverToTrack 归位并计 Resets ──
		if (RotQ.GetUpVector().Z < 0.12f) FlipTimer += Dt;
		else FlipTimer = FMath::Max(0.f, FlipTimer - Dt * 2.5f);
		const float FlipThreshold = bAIControlled ? 1.15f : 2.1f;
		if (FlipTimer > FlipThreshold)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] RecoverFlip ai=%d pos=(%.0f,%.0f,%.0f) spd=%.1f"), bAIControlled ? 1 : 0, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f, VelM.Size());
			RecoverToTrack(bAIControlled);
			++Resets;
		}

		const bool bTryingToMove = bControlsEnabled && (InThrottle > 0.3f || InBrake > 0.3f);
		// ── 卡住检测：玩家踩油门/刹车但速度<1.15m/s 且未氮气时累计 StuckTimer；AI 超过 3.2s 自动 RecoverToTrack 脱困 ──
		if (bTryingToMove && VelM.Size() < 1.15f && !bBoosting) StuckTimer += Dt;
		else StuckTimer = 0.f;
		if (bAIControlled && StuckTimer > 3.2f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] RecoverStuck ai=%d pos=(%.0f,%.0f,%.0f) spd=%.2f"), 1, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f, VelM.Size());
			RecoverToTrack(false);
			++Resets;
		}

		// Wrong-way detection is relative to the active checkpoint target.
		if (!bAIControlled && bControlsEnabled)
		{
			// ── 逆行检测：以当前检查点目标控制点为基准，距离>60m 且车头与目标方向夹角>110° 持续 1.4s 置 bWrongWay；否则计时回落 ──
			const FVector AimCm = FFuelTracks::ControlPosCm(EventIdx, TargetControlIdx);
			FVector ToC(AimCm.X - PX, AimCm.Y - PY, 0.f);
			if (ToC.Size() > 6000.f && FVector::DotProduct(ToC.GetSafeNormal(), Fwd2D) < -0.35f)
			{
				WrongWayTimer += Dt;
				bWrongWay = WrongWayTimer > 1.4f;
			}
			else
			{
				WrongWayTimer = FMath::Max(0.f, WrongWayTimer - Dt * 2.f);
				bWrongWay = WrongWayTimer > 1.4f;
			}
		}
		else
		{
			bWrongWay = false;
		}

		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
	}
	else
	{
		// P23: paused / frozen - the simulation is halted but the car keeps its momentum (SetFrozen no longer zeroes
		// VelM), so keep reporting the true forward speed instead of snapping the speedometer to 0.
		const FVector Fwd2D = GetForward2D();
		ForwardSpeed = FVector::DotProduct(VelM, Fwd2D);
		// P50：车速改用水平速度模长（与正常分支一致）
		SpeedKmh = FVector(VelM.X, VelM.Y, 0.f).Size() * 3.6f;
		SlipAmount = FMath::Abs(FVector::DotProduct(VelM, GetRight2D()));
		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
	}

	// ── 帧末：更新车身/车轮外观与氮气火焰、镜头跟随、音频音量音高、车灯开关；递减镜头抖动计时 ──
	if (bFarAILod)
	{
		// P76-4：远景 AI 车表现 10Hz 更新（一次推进累积时间），挡泥板软体跳过并复位运动学差分基准，回近景时无冲击
		VisLodAccum += Dt;
		if (VisLodAccum >= 0.1f)
		{
			UpdateVisuals(VisLodAccum, false);
			UpdateHeadlights();
			VisLodAccum = 0.f;
		}
		bMudHasLastPin = false;
	}
	else
	{
		const float StepDt = VisLodAccum + Dt;
		VisLodAccum = 0.f;
		UpdateVisuals(StepDt, true);
		UpdateHeadlights();
	}
	UpdateCamera(Dt);
	UpdateAudio(Dt);
	// P80：污渍系统（10Hz 节流；远景 AI 仅累积不写 MID）
	UpdateDirt(Dt, bFarAILod);
	CameraShakeTime = FMath::Max(0.f, CameraShakeTime - Dt);
}
