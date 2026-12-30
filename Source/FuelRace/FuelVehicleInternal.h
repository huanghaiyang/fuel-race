// ============================================================================
// 文件：FuelVehicleInternal.h
// 所属模块：载具（车辆物理内部辅助：轮位符号、崎岖路面俯仰抑制参数、P23 六速自动变速箱常量）
// 文件职责：
//   1. VehicleLocal 命名空间：
//      - AxleSigns[4]：四轮在车身局部坐标中的前后/左右符号（0 左前(+,-)、1 右前(+,+)、2 左后(-,-)、3 右后(-,+)）。
//      - FPitchFixParams + PitchFix()：崎岖路面俯仰保护参数（单例，首次调用时从命令行解析）——
//        (1) 接地俯仰阻尼（≥2 轮接地时抑制悬挂前后摇摆模态，相当于防倾杆的纵向对偶，不增加弹簧刚度）；
//        (2) 腾空自动找平（让车身缓慢对齐即将落地的坡度，沙丘飞跃/山脊跳不落地不打尾不栽头）。
//        命令行 -NoPitchFix 关闭（QA 对照用）；-PitchK=/-PitchC=/-PitchDead=/-PitchAirK=/-PitchAirC=/-PitchLoadG=/
//        -PitchCap=/-PitchFilter=1 可覆盖各增益而无需重新编译。MaxLoadG 为单轮悬挂缓冲块上限（P26：3.2→2.6g；P33：2.6→1.9g，配合软弹簧进一步降低过坎弹飞，
//        减少冲坡顶起飞）；DeadSin 为车身自由俯仰死区正弦；AirK/AirC 为腾空找平刚度/阻尼；bFilter 为零相位地形预滤波
//        （默认关：会在沙丘凹处让车轮卸载）。
//      - bPitchFilterOn()：俯仰保护已启用且开启预滤波时为 true。
//      - SlotKey()：把部件槽位 FName 归一化为小写并去掉空格/下划线/连字符，便于按槽名匹配。
//   2. FuelGear 命名空间（P23：六速自动变速箱，“分档位加速”）：
//      每档覆盖极速的一段直到红线，档内驱动力包络衰减、升档后跳回高位→每档低转有劲、接近红线渐弱；最高档达到完整 300km/h。
//      NumGears=6；TopFrac 各档红线速度占极速比例（0.150/0.270/0.400/0.560/0.750/1.040，第 6 档 >1 使风阻+包络正好收敛于极速）；
//      Mul 各档扭矩放大（1.34/1.20/1.08/1.00/0.95/0.90）；UpShiftR=0.82 升档、DownShiftR=0.42 降档（滞回低于换挡后转速）；
//      ShiftCutS=0.16s 换挡扭矩切断时长、ShiftCutTorque=0.35 换挡期间剩余扭矩比例；DragFactor=0.06 风阻标定使最高档收敛于 TopSpeed。
// ============================================================================

#pragma once

namespace VehicleLocal
{
	// ── VehicleLocal：四轮局部符号（0 左前(+X,-Y)、1 右前(+,+)、2 左后(-,-)、3 右后(-,+)）──
	const FVector2D AxleSigns[4] = { FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, -1), FVector2D(-1, 1) };

	// Rough-road pitch guard: (1) an active pitch damper while >= 2 wheels are planted (damps the suspension's
	// fore/aft rocking mode, the lateral twin of the anti-roll bar, without adding spring stiffness) and (2) an
	// airborne auto-level that gently aligns the chassis with the slope it is about to land on, so dune launches
	// and ridge jumps land flat instead of tail-first / nose-first. The QA pitch test can pass -NoPitchFix to
	// measure the unguarded behaviour as an A/B reference; normal play always keeps it enabled. Every gain can be
	// overridden from the command line so a tuning sweep does not need a rebuild:
	// -PitchK= -PitchC= -PitchDead= -PitchAirK= -PitchAirC= -PitchLoadG= -PitchCap= -PitchFilter=1
	// ── FPitchFixParams：崎岖路面俯仰保护参数（接地俯仰阻尼 + 腾空自动找平，均可由命令行覆盖，-NoPitchFix 关闭）──
	struct FPitchFixParams
	{
		bool bEnabled = true;
		float GainK = 0.f;       // grounded attitude stiffness (rad/s^2 per unit excess sin(pitch)); 0 = pure damper
		float GainC = 10.f;      // grounded pitch-rate damping (1/s), halved on 2-wheel contact
		float DeadSin = 0.045f;  // attitude dead-zone in sin(pitch): ~2.6 degrees of free chassis pitch (GainK / AirK only)
		// ── P46 减少触地反弹：1.9g → 1.75g（单轮缓冲块上限再压低，落地/过坎的顶升尖峰更小）──
		float MaxLoadG = 1.75f;  // per-wheel suspension bump-stop ceiling in g (P26: 3.2 -> 2.6; P33: 2.6 -> 1.9; P46: 1.9 -> 1.75)
		float RateCap = 0.f;     // hard cap on grounded pitch rate (rad/s); 0 disables
		float AirK = 7.f;        // airborne auto-level stiffness toward the landing slope (0 = leave the car free; P80 16→7 降低空中“自摆正”人工感)
		float AirC = 2.2f;       // airborne pitch-rate damping (1/s; P80 4→2.2 保留更多起跳角动量)
		bool bFilter = false;    // optional zero-phase terrain pre-filter (off: it unloaded wheels in dune dips)
	};
// 函数：PitchFix —— 首次调用时解析命令行参数并缓存为静态单例：-NoPitchFix 关闭；-PitchK= 接地姿态刚度、-PitchC= 接地俯仰角速度阻尼（1/s，两轮接地时减半）、-PitchDead= 自由度死区 sin(pitch)（约 2.6°）、-PitchLoadG= 单轮缓冲上限 g、-PitchCap= 接地俯仰角速度硬上限、-PitchAirK=/-PitchAirC= 腾空找平刚度/阻尼、-PitchFilter=1 零相位地形预滤波 ──
inline 	const FPitchFixParams& PitchFix()
	{
		static FPitchFixParams P = []()
		{
			FPitchFixParams Q;
			const TCHAR* Cmd = FCommandLine::Get();
			Q.bEnabled = !FParse::Param(Cmd, TEXT("NoPitchFix"));
			FParse::Value(Cmd, TEXT("PitchK="), Q.GainK);
			FParse::Value(Cmd, TEXT("PitchC="), Q.GainC);
			FParse::Value(Cmd, TEXT("PitchDead="), Q.DeadSin);
			FParse::Value(Cmd, TEXT("PitchLoadG="), Q.MaxLoadG);
			FParse::Value(Cmd, TEXT("PitchCap="), Q.RateCap);
			FParse::Value(Cmd, TEXT("PitchAirK="), Q.AirK);
			FParse::Value(Cmd, TEXT("PitchAirC="), Q.AirC);
			int32 F = 0; FParse::Value(Cmd, TEXT("PitchFilter="), F); Q.bFilter = F != 0;
			return Q;
		}();
		return P;
	}
// 函数：bPitchFilterOn —— 俯仰保护启用且显式开启预滤波时返回 true（默认关：预滤波会在沙丘凹处让车轮卸载）──
inline 	bool bPitchFilterOn()
	{
		const FPitchFixParams& P = PitchFix();
		return P.bEnabled && P.bFilter;
	}

// 函数：SlotKey —— 部件槽位名归一化：转小写并去掉空格/下划线/连字符，用于与 SM_<Car>_<Slot> 网格名匹配 ──
inline 	FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		return S;
	}
}

// P23: automatic 6-speed gearbox ("分档位加速"). Each gear covers a slice of the car's top speed up to its redline;
// the drive envelope falls off inside the gear and jumps back up on the up-shift, so every gear pulls hard at low
// rpm and fades toward redline before the next gear kicks in.  Top gear reaches the full 300 km/h top speed.
// ── FuelGear：P23 六速自动变速箱常量（“分档位加速”、极速 300km/h）──
namespace FuelGear
{
	// ── 档位数 6；TopFrac 各档红线速度占极速的比例（第 6 档 1.04>1，配合风阻让极速精确收敛在 TopSpeed）；Mul 各档扭矩放大倍数（低档短齿比放大扭矩，高档为长腿巡航）──
	constexpr int32 NumGears = 6;
	// Speed at redline in each gear as a fraction of the car's top speed (TopFrac[5] > 1 so the aero drag + envelope
	// converge exactly at TopSpeed instead of below it).
	constexpr float TopFrac[NumGears] = { 0.150f, 0.270f, 0.400f, 0.560f, 0.750f, 1.040f };
	// Torque multiplication per gear: short low gears multiply torque, top gear is the long-legged cruiser.
	constexpr float Mul[NumGears] = { 1.34f, 1.20f, 1.08f, 1.00f, 0.95f, 0.90f };
	// ── 换挡逻辑：档内转速比 ≥0.82 升档，≤0.42 降档（滞回低于换挡后转速，防抖）；一次换挡切断扭矩 0.16s，期间保留 35% 扭矩；DragFactor 0.06 为风阻标定使最高档正好收敛于极速 ──
	constexpr float UpShiftR = 0.82f;     // in-gear rpm fraction that triggers an up-shift
	constexpr float DownShiftR = 0.42f;   // in-gear rpm fraction that triggers a down-shift (hysteresis below every post-shift rpm)
	constexpr float ShiftCutS = 0.16f;    // torque cut duration of one shift (s)
	constexpr float ShiftCutTorque = 0.35f; // torque fraction left while the box is mid-shift
	constexpr float DragFactor = 0.06f;   // aero drag scale calibrated so top gear converges at TopSpeed (was 0.82)
}
