// ============================================================================
// 文件：FuelSandboxWind.cpp
// 所属模块：沙盒/沙暴引擎 —— 阵风稳定流体场、体积盒跟随、沙床滚动、环境风暴粒子（吹沙条带+飞石）、风暴淡入、风力/加速度查询、
//          沙床风场输沙通量与沙床演化（崩溃/冲刷/沉积）
// 文件职责：
//   - InitWindField()：初始化 32×32 的 Stam 稳定流体阵风场（ThirdParty/StableFluids.h），清累加器。
//   - StepWindField(Dt)：沿风暴风向注入 3 个移动力偶极子阵风包（相位/位置随时间变化，符号交替，强度随风速 X/2000、Y/2000 缩放），
//     再由 WindField.Step 做半拉格朗日对流+投影，得到不可压的移动涡旋而非驻波正弦。
//   - SampleWindField(P)：把世界点映射到“相机包裹”的 30m 格子归一化场坐标（以 LastCamLoc 为中心 30000cm 跨度），场外返回 0，
//     场内双线性采样并夹各分量 ±1.6。
//   - UpdateProdFluidBox()：让 3D 流体盒（48m×48m×28.8m）跟随龙卷风（X/Y 居中，底=基高-220cm）：原点变化时更新 FluidOrigin，
//     并同步体积盒世界位置与 MID 的 BoxMin/BoxMax。
//   - RollSandTo(NewCenter)：把 72m 沙床滚动到新中心（整数格平移）：位移超过整个沙床则全部清零重来；否则各数组按 (SX,SY) 平移
//     补填默认值（厚度/通量/遮罩/风向 0、背风阻尼 1）；更新 SandOrigin/ProdPatchCenter；重算 121×121 显示顶点的世界 X/Y、
//     UV、基高 DispBaseZ 与道路遮罩 DispRoad。
//   - InitAmbientStorm()：固定种子 4471；分配 1700 条吹沙条带与 220 颗飞石及其实例变换缓存；RandomPoint lambda 在相机前方
//     的半盒内（±HalfBox，沿相机 F/R 轴）取随机点并按地形高度+随机高度（高度幂次分布）落点；条带：长度 55..210cm×随机(0.75±)、
//     宽 3.5..11cm×随机、ZBias 12..240cm（Saltation 层内，P14 “风沙屏幕效果不能是白色条带”改为更短更细飞得更低）；
//     飞石：半径 2.6..14cm（按 Seed^2.2 分布）、高度上限（大颗粒可到 340cm）、初速 = 基风×随机、随机旋转轴/角速度/初始姿态；
//     网格：条带用引擎 Plane，飞石优先岩石网格 SM_Rock_01/02（记录其包围球半径 StoneMeshRadius，夹 5..400cm）；运行时建 StreakISM
//     （软粒子 M_SandTwister + T_TwisterPuff，BaseColor 土色 (0.40,0.27,0.155)、Opacity 0.20、Gain 0.85，P14 替换刺眼白色）与
//     StoneISM（M_SinaiGround + T_PH_Rubble/_N/_R，Tint(0.95,0.80,0.62)、UVScale 2.2，投影）；两者 BoundsScale 1500 防剔除；
//     -SbDebugTwister 时套基础材质；输出日志。
//   - StepAmbientStorm(Dt, bUpload)：条带：按 ParticleWindAt 平流（速度×(0.75+0.45Seed)），在相机系 ±36m 盒内回绕并重置高度到
//     地面+ZBias；未回绕时做跃移浮动 Z→地面+ZBias+55sin(…)×Min(1,Dt×3.5)；构造面向相机且沿风速对齐的四边形（长=风速方向、
//     短=ToCam×Long），P14 近镜头（<90cm 起 450cm 内淡出）NearFade 平方缩放长宽，避免贴近镜头时糊满屏；飞石：出盒（±30m/高
//     32m）重生在相机前方向盒（U -22..26m、W ±27m）随机高度与初速/旋转；否则气动阻力（向 0.92×风速弛豫）、重力 980、
//     湍流扰流、位置积分；落地反弹（Z 反向×0.34、小平跳归零、水平速度衰减 3.5/s、角速衰减 2.5/s）；空中角速渐增到 18；
//     旋转四元数积分；实例缩放 = 半径/网格基准半径 × 不规则三轴比例 (0.72+0.5Seed, 0.62+0.42Frac, 0.66+0.46Frac)（绝不规则球）。
//   - ApplyStormFade()：按全局淡入 F（生产模式 ProdFade，否则 1）缩放漏斗四壳/细丝/薄纱/体积尘/条带的透明度或密度（DensityScale 0.045×F）。
//   - GetWindAccelAt(PosCm)：车辆用风加速度（m/s²）：1) 环境风压 = 基风水平分量×0.0010×Fade（约 20m/s 风暴≈2m/s²）+ 0.8 侧向
//     阵风摆动；2) 龙卷风（在基高-4m 到 0.8 高度内、水平距离 <Reach=max(5200,2.6R0)）：影响剖面 (1-D/Reach)²，内吸 11×Prof、
//     切向旋转 10×Prof、上升 1.3×Prof×(1-0.6×高度占比)（均为加速度、×Fade）；总加速度上限 12m/s²。
//   - BaseWindAt(P)：背景风暴风（cm/s）：风速（生产取天气风 X≥500，沙盒 2050/520）×阵风包络 Gust(0.72+0.28sin sin+0.10sin)
//     + 两个时空正弦扰动 + 阵风流体的移动涡场 SampleWindField×0.80×WX。
//   - ParticleWindAt(P)：粒子用风 = 解析龙卷风场 TwisterFlowAt + 背景风（扣除龙卷风场自带的环境 950/260 部分，避免重复叠加）。
//   - StepWindAndFlux(Dt)：沙床约 5Hz 的第一步：256×256 逐格算风速：基风×阵风 + 正弦扰动 + 龙卷风切向（Burgers-Lamb 剖面
//     Γ_eff×R/(R²+Rc²)，Γ_eff=Γ×TornadoSpinScale 半速）+ 半径 2400cm 附近高斯径向入流环 420；由摩擦速度 u* = √Cd×Speed
//     （Cd=0.0035）与阈值 u*t=30 得超额剪切 Ex=u*²-u*t²>0 时 Bagnold 饱和跃移通量 Q=Kq×(u*/100)×Ex（Kq=1.55e-3）；
//     写入 SandQx/Qy 与单位风向 SandDir；第二步 Werner 背风影区：若上风向 4 格处沙面高出 >5cm（沙面升高 Rise），该格通量按
//     Shelter=clamp(1-(Rise-5)/14, 0.12, 1) 逐步（×Dt×6 平滑）削弱，写入 SandLee。
//   - StepSand(Dt)：沙床约 5Hz 的第二步：
//     1) 通量散度 D=-div(Q)×Dt：道路上（SandRoad）作用 ×(1-0.94×Road) 且只允许侵蚀（D≤0）防止沙堆埋路；叠加湍流扩散（Burn=0.0035）
//        + 龙卷风：距轴 <52m 时核心 R<850cm 高斯冲刷（-4.0/s），外墙 R≈2850cm 高斯沉积环（+0.9/s），赛道格减少 95%（×1-0.95Road）；
//        道路上已有沙厚>0.5cm 再额外侵蚀回 0.5；
//     2) 休止角崩塌（Werner 1995）：阈值 Thr=18.3cm（约 tan33°×格宽），1 次 Jacobi 松弛：比任一 4 邻格高出超过 Thr 的差额 ×0.22
//        向下坡转移（从本格扣除，邻格由下一轮对方格自己处理）；
//     3) 夹取到 [-34, +32]cm × 边缘 10 格 Smooth01 淡出，并统计 SandDepMean/Mean 最大 SandDepMax 冲刷 SandScourMin。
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
#include "Async/ParallelFor.h"
#include "FuelSandboxInternal.h"

// 函数：AFuelSandboxActor::InitWindField —— 初始化 32×32 稳定流体阵风场并清零累加器 ──
void AFuelSandboxActor::InitWindField()
{
	WindField.Init(32);
	WindFieldAccum = 0.f;
	AmbientDtAccum = 0.f;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepWindField
// 作用：推进阵风稳定流体场（约 10Hz）：沿风暴风向注入 3 个相位错开的移动力偶极子（位置在场上做椭圆运动，符号交替，强度按全局风速
//   X/2000、Y/2000+0.6 缩放，持续 Dt 时间），再由 Stam 求解器 Step(Dt, 粘度 2e-5, 浮力/耗散 2.4, 速度衰减 0.975) 做对流+投影，
//   得到会移动的不可压涡旋阵风（非驻波正弦）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepWindField(float Dt)
{
	if (WindField.U.size() != static_cast<size_t>(WindField.N) * WindField.N) WindField.Init(32);
	const int32 N = WindField.N;
	const float T = SimTime;
	// Travelling gust packets: moving force dipoles injected along the storm wind, then advected + projected by the
	// Stam stable-fluids solver (incompressible eddies instead of standing sine waves).
	const float WX = bProduction ? FMath::Max(ProdWindCm.X, 500.f) : 2050.f;
	const float WY = bProduction ? ProdWindCm.Y : 520.f;
	// ── 注入 3 个移动阵风包：相位 Ph=t×(0.21+0.07K)+2.1K，位置绕场心做椭圆运动，力方向沿风向且随相位正余弦振荡，偶数包与奇数包反向 ──
	for (int32 K = 0; K < 3; ++K)
	{
		const float Ph = T * (0.21f + 0.07f * K) + K * 2.1f;
		const int32 I = static_cast<int32>(N * 0.5f + N * 0.36f * FMath::Sin(Ph + 0.7f * K));
		const int32 J = static_cast<int32>(N * 0.5f + N * 0.36f * FMath::Cos(Ph * 0.83f + 1.3f * K));
		const float Sign = (K % 2 == 0) ? 1.f : -1.f;
		WindField.AddForce(I, J, Sign * (WX / 2000.f) * 2.6f * FMath::Cos(Ph * 1.7f), -Sign * (WY / 2000.f + 0.6f) * 2.6f * FMath::Sin(Ph * 1.3f), Dt);
	}
	// ── Stam 稳定流体步进：运动粘度 2e-5、浮力/涡量强度 2.4、耗散 0.975 ──
	WindField.Step(Dt, 0.00002f, 2.4f, 0.975f);
}

// 函数：AFuelSandboxActor::SampleWindField —— 把世界位置映射到以相机为中心的 30m 格归一化坐标（U=(X-LastCamX)/30000+0.5），场外返回 0；场内双线性采样涡场速度并夹各分量 ±1.6 ──
FVector2D AFuelSandboxActor::SampleWindField(const FVector& P) const
{
	if (WindField.U.empty()) return FVector2D::ZeroVector;
	// field frame follows the camera (wrapped), 30 m cells
	const float U = (P.X - LastCamLoc.X) / WindFieldSpan + 0.5f;
	const float V = (P.Y - LastCamLoc.Y) / WindFieldSpan + 0.5f;
	// ── 场坐标系跟随相机（跨度 WindFieldSpan=30000cm，每格约 9.4m 实际按 30m 节距说明），超出盒返回 0 ──
	if (U < 0.f || U > 1.f || V < 0.f || V > 1.f) return FVector2D::ZeroVector;
	float OutFu, OutFv;
	WindField.Sample(U, V, OutFu, OutFv);
	return FVector2D(FMath::Clamp(OutFu, -1.6f, 1.6f), FMath::Clamp(OutFv, -1.6f, 1.6f));
}

// 函数：AFuelSandboxActor::UpdateProdFluidBox —— 让 3D 流体盒跟随龙卷风：原点变化 >0.25cm 时更新 FluidOrigin（并置已初始化）；同步体积盒组件世界位置到盒中心及 VolumeMID 的 BoxMin/BoxMax（光线步进采样范围）──
void AFuelSandboxActor::UpdateProdFluidBox()
{
	const FVector NewOrigin(TornadoXY.X - FNx * FCellCm * 0.5f, TornadoXY.Y - FNy * FCellCm * 0.5f, TornadoBaseZ - 220.f);
	if (!bFluidBoxInit || !NewOrigin.Equals(FluidOrigin, 0.25f))
	{
		FluidOrigin = NewOrigin;
		bFluidBoxInit = true;
	}
	if (VolumeBox && VolumeBox->GetStaticMesh())
	{
		const FVector Ext(FNx * FCellCm, FNy * FCellCm, FNz * FCellZCm);
		if (!VolumeBox->GetComponentLocation().Equals(FluidOrigin + Ext * 0.5f, 0.25f))
			VolumeBox->SetWorldLocation(FluidOrigin + Ext * 0.5f);
		if (VolumeMID)
		{
			VolumeMID->SetVectorParameterValue(TEXT("BoxMin"), FLinearColor(FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, 0.f));
			VolumeMID->SetVectorParameterValue(TEXT("BoxMax"), FLinearColor(FluidOrigin.X + Ext.X, FluidOrigin.Y + Ext.Y, FluidOrigin.Z + Ext.Z, 1.f));
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::RollSandTo
// 作用：把 72m 沙床平移滚动到新中心（供玩家前进/龙卷风靠近时复用已模拟的沙面）：按格差 (SX,SY) 对沙厚/道路遮罩/背风阻尼/
//   通量/风向各数组做循环平移，新进入的行列补默认值；位移 ≥ 整个沙床（256 格）则整体清零重建；更新 SandOrigin 与
//   ProdPatchCenter；最后重算 121×121 显示顶点的世界 XY、UV、基高与道路遮罩（沙厚不丢，远处沙丘跟着世界走）。
// P66-4 性能修复（实测单次 Roll ≈130~146ms、每前进 20m 触发一次，即 tickMs max 的来源）：
//   1) 7 个沙床数组从"每次 SetNumUninitialized 新分配整块 + 逐格边界分支"改为 RollScratch 双缓冲原地滚动（Swap，零分配，顺序读写）；
//   2) 显示网格顶点基高走 AABB 剪枝的 SinaiNearestAndMask（SurfaceBaseZ 内），并 ParallelFor 按行并行（每行写互斥下标）；
//   3) 两段耗时记入 RollCellsMs/RollBaseMs 并输出 [FR-SANDBOX] roll_sand 日志供 QA 核对峰值是否被削平。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::RollSandTo(const FVector2D& NewCenter)
{
	const double T0 = FPlatformTime::Seconds();
	const FVector2D CurCenter = SandOrigin + FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);
	const int32 SX = FMath::RoundToInt((NewCenter.X - CurCenter.X) / SandCellCm);
	const int32 SY = FMath::RoundToInt((NewCenter.Y - CurCenter.Y) / SandCellCm);
	const int32 N = SandN;
	if (SX != 0 || SY != 0)
	{
		// ── 位移超过整个沙床：全部数组重置（SandLee=1，其余 0）──
		if (FMath::Abs(SX) >= N || FMath::Abs(SY) >= N)
		{
			SandH.Init(0.f, N * N); SandRoad.Init(0.f, N * N); SandLee.Init(1.f, N * N);
			SandQx.Init(0.f, N * N); SandQy.Init(0.f, N * N); SandDirX.Init(0.f, N * N); SandDirY.Init(0.f, N * N);
		}
		else
		{
			// ── P66-4 双缓冲滚动：Scratch 写完后与 Arr Swap（旧缓冲留给下一个数组复用，全程零分配）──
			if (RollScratch.Num() != N * N) RollScratch.SetNumUninitialized(N * N);
			auto Roll = [N, SX, SY](TArray<float>& Arr, TArray<float>& Tmp, float Fill)
			{
				const float* Src = Arr.GetData();
				float* Dst = Tmp.GetData();
				const int32 I0 = FMath::Max(0, -SX), I1 = FMath::Min(N, N - SX);
				for (int32 J = 0; J < N; ++J)
				{
					const int32 SJ = J + SY;
					float* Row = Dst + J * N;
					if (SJ < 0 || SJ >= N)
					{
						for (int32 I = 0; I < N; ++I) Row[I] = Fill;
						continue;
					}
					const float* SRow = Src + SJ * N;
					for (int32 I = 0; I < I0; ++I) Row[I] = Fill;
					for (int32 I = I0; I < I1; ++I) Row[I] = SRow[I + SX];
					for (int32 I = I1; I < N; ++I) Row[I] = Fill;
				}
				Swap(Arr, Tmp);
			};
			Roll(SandH, RollScratch, 0.f); Roll(SandRoad, RollScratch, 0.f); Roll(SandLee, RollScratch, 1.f);
			Roll(SandQx, RollScratch, 0.f); Roll(SandQy, RollScratch, 0.f); Roll(SandDirX, RollScratch, 0.f); Roll(SandDirY, RollScratch, 0.f);
		}
	}
	SandOrigin = NewCenter - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);
	ProdPatchCenter = NewCenter;
	const double T1 = FPlatformTime::Seconds();

	// Recompute display mesh world coordinates + cached ground height / road mask for the new footprint.
	// ── 重算显示网格：每顶点新世界 XY、以 4600cm 平铺的 UV、SurfaceBaseZ 基高与道路遮罩（P66-4：ParallelFor 按行并行）──
	const int32 VN = DispVertsPerSide;
	const float Ox = SandOrigin.X, Oy = SandOrigin.Y;
	// 主线程先调用一次，确保西奈几何与赛段 AABB 缓存已构建（并行体内只读）
	{
		int32 S0 = 0; float D0 = 0.f, R0 = 0.f;
		FFuelTerrain::SinaiMeshHeightCm(Ox, Oy);
		FFuelTerrain::SinaiNearestAndMask(Ox, Oy, S0, D0, R0);
	}
	float* BaseZ = DispBaseZ.GetData();
	float* RoadP = DispRoad.GetData();
	FVector* Verts = DispVerts.GetData();
	FVector2D* UVs = DispUVs.GetData();
	ParallelFor(VN, [this, VN, Ox, Oy, BaseZ, RoadP, Verts, UVs](int32 J)
	{
		const float FY = static_cast<float>(J) / DispN;
		const float WY = Oy + FY * SandSpanCm;
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			const float FX = static_cast<float>(I) / DispN;
			const float WX = Ox + FX * SandSpanCm;
			float Road = 0.f;
			BaseZ[Idx] = SurfaceBaseZ(WX, WY, &Road);
			RoadP[Idx] = Road;
			Verts[Idx].X = WX;
			Verts[Idx].Y = WY;
			UVs[Idx] = FVector2D(WX / 4600.f, WY / 4600.f);
		}
	});
	const double T2 = FPlatformTime::Seconds();
	RollCellsMs = static_cast<float>((T1 - T0) * 1000.0);
	RollBaseMs = static_cast<float>((T2 - T1) * 1000.0);
	// P76-2：roll_sand 格心平移事件日志按 1s 节流，避免高速行驶时每 ~0.5s 同步刷盘
	{
		static double LastRollLogSec = 0.0;
		const double RollNowSec = FPlatformTime::Seconds();
		if (RollNowSec - LastRollLogSec >= 1.0)
		{
			LastRollLogSec = RollNowSec;
			UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] roll_sand shift=(%d,%d) cells=%.2fms base=%.2fms"), SX, SY, RollCellsMs, RollBaseMs);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitAmbientStorm
// 作用：初始化环境风暴粒子（1700 吹沙条带 + 220 飞石）与运行时 ISM/材质（详见文件头）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitAmbientStorm()
{
	AmbRng.Initialize(4471);
	Streaks.SetNum(StreakCount);
	Stones.SetNum(StoneCount);
	StreakXfs.Init(FTransform::Identity, StreakCount);
	StoneXfs.Init(FTransform::Identity, StoneCount);
	const FVector Cam = LastCamLoc;
	const FVector R = LastCamRight;
	FVector F = FVector::CrossProduct(R, FVector::UpVector).GetSafeNormal();
	if (F.IsNearlyZero()) F = FVector::ForwardVector;

	// ── RandomPoint lambda：在相机前/右轴向 ±HalfBox 的半盒内随机取水平点，再按地形高度 + Lerp(MinH,MaxH,rand^HeightPow) 定高度 ──
	auto RandomPoint = [this, Cam, F, R](float HalfBox, float MinH, float MaxH, float HeightPow) -> FVector
	{
		const float U = AmbRng.FRandRange(-HalfBox, HalfBox);
		const float V = AmbRng.FRandRange(-HalfBox, HalfBox);
		const float PX = Cam.X + F.X * U + R.X * V;
		const float PY = Cam.Y + F.Y * U + R.Y * V;
		const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
		const float H = FMath::Lerp(MinH, MaxH, FMath::Pow(AmbRng.FRand(), HeightPow));
		return FVector(PX, PY, G + H);
	};

	// Blowing sand streaks: wrapped inside a camera-anchored 72 m box and advected by the storm wind field.
	for (int32 I = 0; I < StreakCount; ++I)
	{
		FStreak& S = Streaks[I];
		S.Seed = AmbRng.FRand();
		// P14 (user: 风沙在屏幕上的效果不能是白色条带): shorter, thinner, lower-flying grains born in the saltation layer
		// ── P14（用户：风沙屏幕效果不能是白色条带）：条带更短（55..210cm×随机）、更细（宽 3.5..11cm×随机）、飞得更低（ZBias 12..240cm 按 Seed² 偏贴地），出生在跃移沙层 ──
		S.Len = AmbRng.FRandRange(55.f, 210.f) * (0.75f + 0.5f * S.Seed);
		S.Wid = AmbRng.FRandRange(3.5f, 11.f) * (0.6f + 0.6f * S.Seed);
		S.ZBias = FMath::Lerp(12.f, 240.f, FMath::Pow(S.Seed, 2.0f));
		S.Pos = RandomPoint(3400.f, 12.f, 240.f, 2.0f);
	}
	// Flying stones: gravel chunks scattered in the same camera box, low to the ground.
	for (int32 I = 0; I < StoneCount; ++I)
	{
		FStone& S = Stones[I];
		S.Seed = AmbRng.FRand();
		// ── 飞石：半径 2.6..14cm（Seed^2.2 偏小颗粒）；高度上限 340cm（约 12% 大颗粒）其余 200cm；初始速度 = 基风×(0.4+0.5Seed)（方向随风）、随机旋转轴/角速度 3..12rad/s/初始四元数 ──
		S.Radius = FMath::Lerp(2.6f, 14.f, FMath::Pow(S.Seed, 2.2f));
		const float MaxH = S.Seed > 0.88f ? 340.f : 200.f;
		S.Pos = RandomPoint(2400.f, S.Radius + 2.f, MaxH, 2.2f);
		S.Vel = BaseWindAt(S.Pos) * (0.4f + 0.5f * AmbRng.FRand());
		S.AngAxis = FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-0.6f, 0.6f)).GetSafeNormal();
		if (S.AngAxis.IsNearlyZero()) S.AngAxis = FVector::UpVector;
		S.AngSpeed = AmbRng.FRandRange(3.f, 12.f);
		S.Rot = FQuat(FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f)).GetSafeNormal(), AmbRng.FRandRange(0.f, 6.28f));
	}

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// P2: real rock-chunk mesh for flying stones (falls back to a squashed engine sphere if unavailable)
	// ── P2：飞石改用真实岩石碎块网格 SM_Rock_01（缺失退 SM_Rock_02，再缺失退压扁的引擎球）；按其包围球半径设 StoneMeshRadius（夹 5..400cm）──
	UStaticMesh* RockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Rock_01.SM_Rock_01"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RockMesh) RockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Rock_02.SM_Rock_02"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UStaticMesh* StoneMesh = RockMesh ? RockMesh : Sphere;
	StoneMeshRadius = 50.f;
	if (RockMesh)
	{
		const float BR = static_cast<float>(RockMesh->GetBounds().SphereRadius);
		StoneMeshRadius = FMath::Clamp(BR > 1.f ? BR : 50.f, 5.f, 400.f);
	}
	UMaterialInterface* PuffMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"));
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	const bool bDebug = FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister"));
	UMaterialInterface* Basic = bDebug ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")) : nullptr;

	// ── MakeISM lambda：运行时创建 ISM（挂根/注册/设网格/Movable/无碰撞/不重叠/按 bShadow 投影/不接收贴花/关距离场）→ AddInstances → UpdateBounds → BoundsScale 1500 防相机包裹实例被距离剔除 ──
	auto MakeISM = [this](const TCHAR* Name, UStaticMesh* Mesh, const TArray<FTransform>& Init, bool bShadow) -> UInstancedStaticMeshComponent*
	{
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(RootComponent);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Mesh);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(bShadow);
		ISM->SetReceivesDecals(false);
		ISM->bAffectDistanceFieldLighting = false;
		ISM->AddInstances(Init, false, true, false);
		ISM->UpdateBounds();
		ISM->SetBoundsScale(1500.f); // camera-wrapped instances: keep the batch out of distance culling
		return ISM;
	};
	if (Plane)
	{
		StreakISM = MakeISM(TEXT("AmbientStreakISM"), Plane, StreakXfs, false);
		if (PuffMaster)
		{
			StreakMID = UMaterialInstanceDynamic::Create(PuffMaster, this);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StreakMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			// P14: earthy dust tone instead of glowing cream-white -> reads as wind-blown sand grains, not white strips
			// ── P14：条带用土黄色尘色 (0.40,0.27,0.155)、Opacity 0.20、Gain 0.85（不再是发光奶白，读作被风吹起的沙粒而非白条）──
			StreakMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.40f, 0.27f, 0.155f, 1.f));
			StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.20f);
			StreakMID->SetScalarParameterValue(TEXT("Gain"), 0.85f);
			StreakISM->SetMaterial(0, StreakMID);
		}
		if (Basic) StreakISM->SetMaterial(0, Basic);
	}
	if (StoneMesh)
	{
		StoneISM = MakeISM(TEXT("AmbientStoneISM"), StoneMesh, StoneXfs, true);
		// ── 飞石材质：M_SinaiGround 的 MID + 碎石贴图 T_PH_Rubble/_N/_R，Tint (0.95,0.80,0.62)、UVScale 2.2，打开投影 ──
		if (GroundMaster)
		{
			StoneMID = UMaterialInstanceDynamic::Create(GroundMaster, this);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble.T_PH_Rubble"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble_N.T_PH_Rubble_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
			if (UTexture* Rgh = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble_R.T_PH_Rubble_R"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("RoughTex"), Rgh);
			StoneMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.95f, 0.80f, 0.62f, 1.f));
			StoneMID->SetScalarParameterValue(TEXT("UVScale"), 2.2f);
			StoneISM->SetMaterial(0, StoneMID);
		}
		if (Basic) StoneISM->SetMaterial(0, Basic);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] ambient storm streaks=%d stones=%d streakISM=%d stoneISM=%d"),
		Streaks.Num(), Stones.Num(), StreakISM ? 1 : 0, StoneISM ? 1 : 0);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepAmbientStorm
// 作用：每帧推进环境风暴粒子并生成实例变换（详见文件头）：吹沙条带在相机 ±36m 盒内回绕并沿风速对齐成面向相机的四边形（近镜头
//   淡出防止糊屏）；飞石做带气动阻力、重力、湍流、落地反弹、角速度衰减的弹道运动，并按不规则三轴比例写 StoneXfs。
// 参数：Dt —— 帧时长（秒）；bUpload —— 是否在此函数内上传实例（Tick 中统一上传故传 false）
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepAmbientStorm(float Dt, bool bUpload)
{
	if (Streaks.Num() != StreakCount || Stones.Num() != StoneCount) return;
	const FVector Cam = LastCamLoc;
	const FVector R = LastCamRight;
	const FVector F = FVector::CrossProduct(R, FVector::UpVector).GetSafeNormal();
	if (F.IsNearlyZero()) return;
	const float Half = 3600.f;
	const float WrapSpan = Half * 2.f;
	const float T = SimTime;

	// ---- blowing sand streaks ----
	for (int32 I = 0; I < StreakCount; ++I)
	{
		FStreak& S = Streaks[I];
		const FVector V = ParticleWindAt(S.Pos);
		// ── 条带随风平流（速度 = 粒子风 ParticleWindAt ×(0.75+0.45Seed)）──
		S.Pos += V * Dt * (0.75f + 0.45f * S.Seed);
		if (StreakISM)
		{
			FVector Local = S.Pos - Cam;
			float U = FVector::DotProduct(Local, F);
			float W = FVector::DotProduct(Local, R);
			bool bWrapped = false;
			if (U > Half) { U -= WrapSpan; bWrapped = true; } else if (U < -Half) { U += WrapSpan; bWrapped = true; }
			if (W > Half) { W -= WrapSpan; bWrapped = true; } else if (W < -Half) { W += WrapSpan; bWrapped = true; }
			if (bWrapped)
			{
				const float PX = Cam.X + F.X * U + R.X * W;
				const float PY = Cam.Y + F.Y * U + R.Y * W;
				const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
				S.Pos = FVector(PX, PY, G + S.ZBias);
			}
			else
			{
				// Saltation hop + keep streaks inside the dust layer above the terrain.
				const float G = FFuelTerrain::SinaiMeshHeightCm(S.Pos.X, S.Pos.Y);
				// ── 未回绕时做跃移：目标高度 = 地面 + ZBias + 55×sin(自身频率 t+相位) cm，按 Min(1,Dt×3.5) 向目标靠拢，保持条带在贴地尘层内 ──
				const float Hover = FMath::Sin(T * (2.2f + 2.4f * S.Seed) + S.Seed * 37.f) * 55.f;
				const float TargetZ = G + S.ZBias + Hover;
				S.Pos.Z += (TargetZ - S.Pos.Z) * FMath::Min(1.f, Dt * 3.5f);
			}
		}
		// Build the camera-facing velocity-aligned quad.
		const FVector Vn = V.SizeSquared() > 100.f ? V : F * 1200.f;
		// ── 构造面向相机且沿风速对齐的四边形：Long = 风速在像平面投影（退化时沿相机前向），Short = ToCam×Long ──
		const FVector ToCam = (Cam - S.Pos).GetSafeNormal();
		FVector Long = Vn - ToCam * FVector::DotProduct(Vn, ToCam);
		if (!Long.Normalize()) Long = F;
		const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
		const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(S.Pos, 1.f));
		FTransform Xf(M);
		// P14: fade streaks out as they reach the lens (they used to fill the screen as wide white bands)
		const float CamDist = FVector::Dist(S.Pos, Cam);
		// ── P14：条带接近镜头时淡出（距离 <90cm 完全消失，450cm 内平方渐显），避免以前糊满屏的宽白带；长宽按 NearFade 缩放 ──
		const float NearFade = FMath::Clamp((CamDist - 90.f) / 450.f, 0.f, 1.f) * FMath::Clamp((CamDist - 90.f) / 450.f, 0.f, 1.f);
		Xf.SetScale3D(FVector(S.Len / 100.f * NearFade, S.Wid / 100.f * NearFade, 1.f));
		StreakXfs[I] = Xf;
	}

	// ---- flying stones: ballistic + aerodynamic drag + vortex pickup + bounce ----
	for (int32 I = 0; I < StoneCount; ++I)
	{
		FStone& S = Stones[I];
		FVector Local = S.Pos - Cam;
		float U = FVector::DotProduct(Local, F);
		float W = FVector::DotProduct(Local, R);
		// ── 飞石出盒（相机系前后/左右 ±30m 或高差 >32m）则重生：在相机前 U∈[-22m,26m]、W∈±27m 内按地形随机落点（大颗粒可到 420cm 高），初速=粒子风×(0.35+0.45Seed)+竖直 -80..220cm/s，随机姿态与角速 ──
		bool bRespawn = (U > 3000.f || U < -3000.f || W > 3000.f || W < -3000.f || Local.Z > 3200.f);
		if (bRespawn)
		{
			const float NU = AmbRng.FRandRange(-2200.f, 2600.f);
			const float NW = AmbRng.FRandRange(-2700.f, 2700.f);
			const float PX = Cam.X + F.X * NU + R.X * NW;
			const float PY = Cam.Y + F.Y * NU + R.Y * NW;
			const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
			const float MaxH = AmbRng.FRand() > 0.88f ? 420.f : 190.f;
			S.Pos = FVector(PX, PY, G + S.Radius + FMath::Lerp(3.f, MaxH, FMath::Pow(AmbRng.FRand(), 2.2f)));
			S.Vel = ParticleWindAt(S.Pos) * (0.35f + 0.45f * AmbRng.FRand());
			S.Vel.Z += AmbRng.FRandRange(-80.f, 220.f);
			S.Rot = FQuat(FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f)).GetSafeNormal(), AmbRng.FRandRange(0.f, 6.28f));
			S.AngSpeed = AmbRng.FRandRange(3.f, 12.f);
		}
		else
		{
			const FVector WindP = ParticleWindAt(S.Pos);
			const float Drag = (0.42f + 0.55f * S.Seed);
			// ── 气动阻力：速度向 0.92×局部风速弛豫（Drag=0.42+0.55Seed）；重力 980×Dt×(0.72+0.3Seed)；叠加 320cm/s² 的时空正弦扰流；位置积分 ──
			S.Vel += (WindP * 0.92f - S.Vel) * FMath::Min(1.f, Drag * Dt);
			S.Vel.Z -= 980.f * Dt * (0.72f + 0.30f * S.Seed);
			S.Vel.X += 320.f * FMath::Sin(S.Pos.Y * 0.011f + T * 2.9f + S.Seed * 23.f) * Dt;
			S.Vel.Y += 320.f * FMath::Cos(S.Pos.X * 0.009f + T * 2.3f + S.Seed * 19.f) * Dt;
			S.Pos += S.Vel * Dt;
			const float G = FFuelTerrain::SinaiMeshHeightCm(S.Pos.X, S.Pos.Y);
			// ── 落地：贴地，向下速度反向×0.34 反弹，|Vz|<70 归零防抖，水平速度按 3.5/s、角速度按 2.5/s 衰减；空中角速渐增到 18rad/s ──
			if (S.Pos.Z < G + S.Radius)
			{
				S.Pos.Z = G + S.Radius;
				if (S.Vel.Z < 0.f) S.Vel.Z = -S.Vel.Z * 0.34f;
				if (FMath::Abs(S.Vel.Z) < 70.f) S.Vel.Z = 0.f;
				S.Vel.X *= (1.f - FMath::Min(1.f, Dt * 3.5f));
				S.Vel.Y *= (1.f - FMath::Min(1.f, Dt * 3.5f));
				S.AngSpeed *= (1.f - FMath::Min(1.f, Dt * 2.5f));
			}
			else
			{
				S.AngSpeed = FMath::Min(18.f, S.AngSpeed + 6.f * Dt);
			}
			S.Rot = FQuat(S.AngAxis, S.AngSpeed * Dt) * S.Rot;
			S.Rot.Normalize();
		}
		const float Sc = S.Radius / FMath::Max(StoneMeshRadius, 4.f);
		// irregular chunk proportions (never a perfect ball)
		// ── 不规则碎块比例（0.72..1.22、0.62..1.04、0.66..1.12，绝不规则球）× 半径缩放 Sc → StoneXfs[I] ──
		const FVector Sq(0.72f + 0.5f * S.Seed, 0.62f + 0.42f * FMath::Frac(S.Seed * 7.31f), 0.66f + 0.46f * FMath::Frac(S.Seed * 3.17f));
		StoneXfs[I] = FTransform(S.Rot, S.Pos, Sq * Sc);
	}

	// P2 perf: particle instance matrix uploads alternate frames (streak/stone at half rate, veil at half rate) — same visuals, less CPU.
}

// 函数：AFuelSandboxActor::ApplyStormFade —— 按全局淡入 F（生产 ProdFade / 沙盒 1）写各材质的不透明度/密度：漏斗内核/内绳 1.0×F、外袖 0.62×F、外绳 0.72×F、核心细丝 0.36×F、薄纱 0.32×F、体积尘 DensityScale 0.045×F、条带 0.20×F ──
void AFuelSandboxActor::ApplyStormFade()
{
	const float F = bProduction ? ProdFade : 1.f;
	if (FunnelCoreMID) { FunnelCoreMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f * F); FunnelCoreMID->SetScalarParameterValue(TEXT("Gain"), 2.90f); }
	if (FunnelOuterMID) { FunnelOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.62f * F); FunnelOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.45f); }
	if (FunnelRopeInnerMID) { FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f * F); FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Gain"), 2.60f); }
	if (FunnelRopeOuterMID) { FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.72f * F); FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.25f); }
	if (TwisterMID) TwisterMID->SetScalarParameterValue(TEXT("Opacity"), 0.36f * F);
	if (VeilMID) VeilMID->SetScalarParameterValue(TEXT("Opacity"), 0.32f * F);
	if (VolumeMID) VolumeMID->SetScalarParameterValue(TEXT("DensityScale"), 0.045f * F);
	if (StreakMID) StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.20f * F);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::GetWindAccelAt
// 作用：返回处于世界点 PosCm（cm）的车辆受到的风加速度（m/s²，写入 AFuelVehicle::WindAccelM）：环境风压 + 龙卷风卷吸/旋转/上升；
//   总大小夹到 12m/s²；Fade≤0.02（无风暴）返回 0。
// ----------------------------------------------------------------------------
FVector AFuelSandboxActor::GetWindAccelAt(const FVector& PosCm) const
{
	const float Fade = bProduction ? ProdFade : 1.f;
	if (Fade <= 0.02f) return FVector::ZeroVector;
	FVector Out = FVector::ZeroVector;
	// 1) Ambient storm wind pressure (crosswind push + buffeting).
	const FVector Base = BaseWindAt(PosCm);
	// ── 1) 环境风压：基风水平分量×0.0010×Fade（20m/s 风暴约 2m/s² 侧推）+ 0.8×Fade 的侧向阵风摆动 ──
	Out += FVector(Base.X, Base.Y, 0.f) * (0.0010f * Fade); // ~2 m/s^2 in a 20 m/s storm wind
	Out.Y += 0.8f * Fade * FMath::Sin(SimTime * 0.9f + PosCm.X * 0.00002f);
	// 2) Tornado vortex: inward suction + tangential swirl + updraft lift.
	const float Dz = PosCm.Z - TornadoBaseZ;
	if (Dz > -400.f && Dz < TornadoHeightCm * 0.8f)
	{
		const float DX = PosCm.X - TornadoXY.X, DY = PosCm.Y - TornadoXY.Y;
		const float D = FMath::Sqrt(DX * DX + DY * DY) + 1.f;
		const float Reach = FMath::Max(5200.f, TornadoR0Cm * 2.6f);
		if (D < Reach)
		{
			const float Q = D / Reach;
			const float Prof = FMath::Square(1.f - Q);
			const float Rx = DX / D, Ry = DY / D;
			// ── 2) 龙卷风涡旋：高度在 [基高-4m, 0.8×高度] 且水平距离 D<Reach=max(5200cm, 2.6×R0) 时，剖面 Prof=(1-D/Reach)²；向内吸 11×Prof、切向涡旋 10×Prof、上升 1.3×Prof×(1-0.6×高度占比)，均 ×Fade×TornadoWindK（P52：风力随成形由 0 渐强到 1，刚成形的细尘柱几乎不吸车）──
			const float WK = TornadoWindK;
			const float Suck = 11.0f * Prof * Fade * WK;
			const float Swirl = 10.0f * Prof * Fade * WK;
			Out.X += -Rx * Suck - Ry * Swirl;
			Out.Y += -Ry * Suck + Rx * Swirl;
			Out.Z += 1.3f * Prof * Fade * WK * (1.f - 0.6f * FMath::Clamp(Dz / (TornadoHeightCm * 0.8f), 0.f, 1.f));
		}
	}
	// ── 加速度上限 12m/s²（144 的平方根）防止极端叠加把车吹飞 ──
	if (Out.SizeSquared() > 144.f) Out = Out.GetSafeNormal() * 12.f;
	return Out;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::BaseWindAt
// 作用：背景风暴风（cm/s）：全局风速（生产：天气风 X≥500 / 沙盒 2050,520）×阵风包络 Gust（0.72+0.28 双正弦拍频+0.10 高频）
//   + 260/220 的两个时空正弦扰动 + 阵风流体场 SampleWindField(P)×WX×0.80 的不可压移动涡（Z=0）。
// ----------------------------------------------------------------------------
FVector AFuelSandboxActor::BaseWindAt(const FVector& P) const
{
	const float T = SimTime;
	const float Gust = 0.72f + 0.28f * FMath::Sin(T * 1.9f) * FMath::Sin(T * 0.63f + 1.1f) + 0.10f * FMath::Sin(T * 5.1f);
	const float WX = bProduction ? FMath::Max(ProdWindCm.X, 500.f) : 2050.f;
	const float WY = bProduction ? ProdWindCm.Y : 520.f;
	// + Stam stable-fluids eddy field (travelling incompressible gusts)
	// ── 叠加 Stam 稳定流体阵风场（移动的不可压涡旋），水平分量乘全局风速 X ×0.80 ──
	const FVector2D Wf = SampleWindField(P);
	return FVector(
		WX * Gust + 260.f * FMath::Sin(P.Y * 0.0016f + T * 1.3f) + Wf.X * WX * 0.80f,
		WY * Gust + 220.f * FMath::Sin(P.X * 0.0019f + T * 0.9f) + Wf.Y * WX * 0.80f,
		0.f);
}

// 函数：AFuelSandboxActor::ParticleWindAt —— 粒子/飞石用风：解析龙卷风场 TwisterFlowAt + 背景风 BaseWindAt（扣除龙卷风场自带的环境分量 950/260，避免重复计入）──
FVector AFuelSandboxActor::ParticleWindAt(const FVector& P) const
{
	// Analytic twister flow (vortex + updraft + its own ambient 950/260) blended with the weather's storm wind.
	const FVector Tf = TwisterFlowAt(P);
	const FVector Base = BaseWindAt(P);
	return Tf + FVector(Base.X - 950.f, Base.Y - 260.f, 0.f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StartSandJob / RunSandJob / StepWindAndFlux / StepSand（P66 分帧预算切片）
// 作用：原 P14/P52 版 StepWindAndFlux（≈10ms）与 StepSand（≈3ms）是整块突发，5Hz 触发一次就把两三个 30fps 帧顶爆（用户："沙尘暴来时会很卡"）。
//   P66 拆成 5 个可恢复阶段，每 Tick 只花 ~2ms 预算（RunSandJob(BudgetMs)）：
//     WindFlux 阶段 0：逐行 J 计算基风+阵风+龙卷风切向/入流 → 摩擦速度 u* → Bagnold 饱和输沙通量 SandQx/Qy + 风向 SandDir；写满 N 行后进阶段 1
//     WindFlux 阶段 1：逐行 Werner 背风影区遮蔽（上风向 4 格采样沙厚 → Shelter 平滑到 SandLee 并乘到通量）；完成后记 WindLastMs/WindEmaMs，
//                      bSandJobChain=true 时自动接 SandBed 继续（同一 Tick 内剩余预算）
//     SandBed  阶段 0：逐行通量散度堆积/侵蚀（赛道保护/只许侵蚀）+ 扩散 + 龙卷风源汇 → 写 SandTmp；完成后 SandH=SandTmp 并拷贝 SandTmp=SandH 准备崩塌
//     SandBed  阶段 1：逐行休止角崩塌（1 轮 Jacobi，读 SandH 写 SandTmp）；完成后 SandH=SandTmp
//     SandBed  阶段 2：逐行夹取 [-34,+32]cm × 边缘 10 格淡出 + 统计 SandDepMean/Max/ScourMin；完成后记 SandLastMs/SandEmaMs
//   物理解算与原版逐格一致（同公式、同顺序无关的并行安全写法），只是把工作摊到多帧；SandJobRow=N 表示当前阶段扫完。
// 参数：Job/Dt —— 作业类型与累加步长（≈0.24s）；BudgetMs —— 本帧允许耗时上限（测试/预热用 1e9 表示一次跑完）
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StartSandJob(ESandJob Job, float Dt)
{
	SandJob = Job;
	SandJobPhase = 0;
	SandJobRow = 0;
	SandJobDt = Dt;
	SandJobElapsedMs = 0.f;
	if (Job == ESandJob::SandBed)
	{
		SandJobMean = 0.f; SandJobMax = -1e9f; SandJobMin = 1e9f;
	}
}

bool AFuelSandboxActor::RunSandJob(float BudgetMs)
{
	const int32 N = SandN;
	for (;;)
	{
		if (SandJob == ESandJob::Idle) return true;
		const double T0 = FPlatformTime::Seconds();
		double LastT = T0;
		auto Flush = [&]() { const double Now = FPlatformTime::Seconds(); SandJobElapsedMs += static_cast<float>((Now - LastT) * 1000.0); LastT = Now; };
		auto OutOfBudget = [&]() { return static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0) > BudgetMs; };

		if (SandJob == ESandJob::WindFlux)
		{
			const float Dt = SandJobDt;
			if (SandJobPhase == 0)
			{
				const float T = SimTime;
				// Gust envelope shared by all cells.
				// ── 基风 + 阵风包络 + 两个低频正弦阵风摆动（180/260cm/s 量级）──
				const float Gust = 0.72f + 0.28f * FMath::Sin(T * 1.9f) * FMath::Sin(T * 0.63f + 1.1f) + 0.10f * FMath::Sin(T * 5.1f);
				const FVector2D Wind0 = bProduction ? FVector2D(FMath::Max(ProdWindCm.X, 500.f), ProdWindCm.Y) : FVector2D(2050.f, 520.f);
				const FVector2D BaseWind(Wind0.X * Gust + 180.f * FMath::Sin(T * 2.3f), Wind0.Y * Gust + 260.f * FMath::Sin(T * 1.3f + 0.7f));
				const float Cd = 0.0035f;
				const float UstarT = 30.f;
				const float Kq = 1.55e-3f;
				// P14: saltation vortex spin halved alongside the visible funnel (same TornadoSpinScale as TwisterFlowAt).
				const float Gamma = TornadoGamma * TornadoSpinScale, Rc = TornadoCoreCm;
				// P52: inflow ring follows the funnel girth (centre 0.70×R0, width max(0.5×R0,7m)) and its strength ramps with growth (TornadoWindK).
				const float InflowC = 0.70f * TornadoR0Cm, InflowW = FMath::Max(0.5f * TornadoR0Cm, 700.f), InflowAmp = 420.f * TornadoWindK;

				while (SandJobRow < N)
				{
					const int32 J = SandJobRow;
					for (int32 I = 0; I < N; ++I)
					{
						const float WX = SandOrigin.X + I * SandCellCm;
						const float WY = SandOrigin.Y + J * SandCellCm;
						float UX = BaseWind.X + 320.f * FMath::Sin(WX * 0.0021f + WY * 0.0013f + T * 1.4f);
						float UY = BaseWind.Y + 260.f * FMath::Sin(WX * 0.0016f - WY * 0.0019f + T * 1.1f);
						const float DX = WX - TornadoXY.X, DY = WY - TornadoXY.Y;
						const float R = FMath::Sqrt(DX * DX + DY * DY) + 1.e-3f;
						// ── 龙卷风风场（P14 半速；P52 入流环随 R0/风力系数缩放）：Burgers-Lamb 切向剖面 + 壁外高斯入流环 ──
						const float Vt = Gamma * R / (R * R + Rc * Rc);
						UX += -DY / R * Vt;
						UY += DX / R * Vt;
						const float Inflow = InflowAmp * FMath::Exp(-FMath::Square((R - InflowC) / InflowW));
						UX += -DX / R * Inflow;
						UY += -DY / R * Inflow;

						const float Speed = FMath::Sqrt(UX * UX + UY * UY);
						const float Ustar = FMath::Sqrt(Cd) * Speed;
						const float Ex = FMath::Max(Ustar * Ustar - UstarT * UstarT, 0.f);
						const float Q = Kq * (Ustar / 100.f) * Ex; // saturated saltation flux magnitude (cm^2/s)
						const float InvS = Speed > 1.f ? 1.f / Speed : 0.f;
						// ── Bagnold 饱和跃移通量：u*=√Cd×Speed，超额剪切 Ex=max(u*²-u*t²,0)，Q=Kq×(u*/100)×Ex；通量矢量 = Q×单位风向 ──
						SandQx[J * N + I] = Q * UX * InvS;
						SandQy[J * N + I] = Q * UY * InvS;
						SandDirX[J * N + I] = UX * InvS;
						SandDirY[J * N + I] = UY * InvS;
					}
					++SandJobRow;
					if (OutOfBudget()) { Flush(); return false; }
				}
				SandJobPhase = 1;
				SandJobRow = 0;
			}
			if (SandJobPhase == 1)
			{
				// Lee-side shelter: if the bed rises steeply upwind within ~4 cells, the local flux is starved (Werner-type shadow zone).
				const float Travel = 4.f * SandCellCm;
				while (SandJobRow < N)
				{
					const int32 J = SandJobRow;
					for (int32 I = 0; I < N; ++I)
					{
						const int32 Idx = J * N + I;
						const float WX = SandOrigin.X + I * SandCellCm, WY = SandOrigin.Y + J * SandCellCm;
						const float UX = SandDirX[Idx], UY = SandDirY[Idx];
						const float H0 = SandH[Idx];
						const float HUp = SampleSandH(WX - UX * Travel, WY - UY * Travel);
						const float Rise = H0 - HUp;
						// ── Werner 背风影区：Shelter=clamp(1-(Rise-5)/14, 0.12..1)，用 min(1,Dt×6) 平滑过渡后乘到通量 ──
						const float Shelter = Rise > 5.f ? FMath::Clamp(1.f - (Rise - 5.f) / 14.f, 0.12f, 1.f) : 1.f;
						SandLee[Idx] = 1.f + (Shelter - 1.f) * FMath::Min(1.f, Dt * 6.f);
						SandQx[Idx] *= SandLee[Idx];
						SandQy[Idx] *= SandLee[Idx];
					}
					++SandJobRow;
					if (OutOfBudget()) { Flush(); return false; }
				}
				Flush();
				WindLastMs = SandJobElapsedMs;
				WindEmaMs = 0.9f * WindEmaMs + 0.1f * WindLastMs;
				if (bSandJobChain) { bSandJobChain = false; StartSandJob(ESandJob::SandBed, SandJobDt); continue; }
				SandJob = ESandJob::Idle;
				return true;
			}
		}
		else if (SandJob == ESandJob::SandBed)
		{
			const float Dt = SandJobDt;
			if (SandJobPhase == 0)
			{
				// 1) Flux divergence + tornado source/sink + gentle lateral diffusion.
				const float Inv2C = 1.f / (2.f * SandCellCm);
				const float Burn = 0.0035f; // turbulent diffusion smoothing
				// P52: tornado scour / deposition-ring geometry follows the funnel girth (strengths ramp with growth)
				const float ScourSig = FMath::Max(0.25f * TornadoR0Cm, 500.f), ScourR = 1.6f * TornadoR0Cm;
				const float RingC = 0.82f * TornadoR0Cm, RingSig = FMath::Max(0.185f * TornadoR0Cm, 400.f), SrcK = 0.25f + 0.75f * TornadoWindK;
				while (SandJobRow < N)
				{
					const int32 J = SandJobRow;
					for (int32 I = 0; I < N; ++I)
					{
						const int32 Idx = J * N + I;
						const float Road = SandRoad[Idx];
						const int32 IL = FMath::Max(I - 1, 0), IR = FMath::Min(I + 1, N - 1);
						const int32 JD = FMath::Max(J - 1, 0), JU = FMath::Min(J + 1, N - 1);
						const float Div = (SandQx[J * N + IR] - SandQx[J * N + IL] + SandQy[JU * N + I] - SandQy[JD * N + I]) * Inv2C;
						// ── 通量散度堆积：D = -div(Q)×Dt，赛道上作用 ×(1-0.94Road) 且只许侵蚀（D≤0）──
						float D = -Div * Dt * (1.f - 0.94f * Road);
						if (Road > 0.5f) D = FMath::Min(D, 0.f);

						const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f);
						const float Eco = SandH[Idx];
						D += Burn * Dt * (SandH[J * N + IL] + SandH[J * N + IR] + SandH[JD * N + I] + SandH[JU * N + I] - 4.f * Eco) / (SandCellCm * SandCellCm) * 60.f;

						const float WX = SandOrigin.X + I * SandCellCm, WY = SandOrigin.Y + J * SandCellCm;
						const float R = FMath::Sqrt(FMath::Square(WX - TornadoXY.X) + FMath::Square(WY - TornadoXY.Y));
						// ── 龙卷风源汇：核心高斯冲刷 + 0.82×R0 外墙沉积环；赛道格削弱 95% ──
						if (R < ScourR && Edge > 0.01f)
						{
							const float Scour = FMath::Exp(-FMath::Square(R / ScourSig));
							const float Ring = FMath::Exp(-FMath::Square((R - RingC) / RingSig));
							D += Edge * (1.f - 0.95f * Road) * (-4.0f * Scour + 0.9f * Ring) * SrcK * Dt;
						}
						if (Road > 0.5f && Eco > 0.5f) D -= (Eco - 0.5f) * FMath::Min(1.f, Dt * 6.f);
						SandTmp[Idx] = SandH[Idx] + D;
					}
					++SandJobRow;
					if (OutOfBudget()) { Flush(); return false; }
				}
				SandH = SandTmp;
				// 崩塌前把旧场拷进 SandTmp（Jacobi：读 SandH 写 SandTmp）
				SandTmp = SandH;
				SandJobPhase = 1;
				SandJobRow = 0;
			}
			if (SandJobPhase == 1)
			{
				// 2) Angle-of-repose avalanching (Werner 1995 style): one Jacobi relaxation pass, tan(33 deg) * cell ~ 18.3 cm.
				const float Thr = 18.3f;
				const float Rate = 0.22f;
				while (SandJobRow < N - 2)
				{
					const int32 J = SandJobRow + 1;
					for (int32 I = 1; I < N - 1; ++I)
					{
						const int32 Idx = J * N + I;
						const float Hc = SandH[Idx];
						float Delta = 0.f;
						const int32 Nb[4] = { Idx - 1, Idx + 1, Idx - N, Idx + N };
						for (int32 K = 0; K < 4; ++K)
						{
							const float Diff = Hc - SandH[Nb[K]];
							if (Diff > Thr) Delta -= Rate * (Diff - Thr);
						}
						SandTmp[Idx] = Hc + Delta;
					}
					++SandJobRow;
					if (OutOfBudget()) { Flush(); return false; }
				}
				SandH = SandTmp;
				SandJobPhase = 2;
				SandJobRow = 0;
			}
			if (SandJobPhase == 2)
			{
				// 3) Clamp + boundary fade + stats.
				while (SandJobRow < N)
				{
					const int32 J = SandJobRow;
					for (int32 I = 0; I < N; ++I)
					{
						const int32 Idx = J * N + I;
						const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f);
						// ── 沙厚夹在 [-34, +32]cm × 边缘 10 格 Smooth01 淡出；同时汇总均值/最大沉积/最大冲刷 ──
						float H = FMath::Clamp(SandH[Idx], -34.f, 32.f) * Edge;
						SandH[Idx] = H;
						SandJobMean += H; SandJobMax = FMath::Max(SandJobMax, H); SandJobMin = FMath::Min(SandJobMin, H);
					}
					++SandJobRow;
					if (OutOfBudget()) { Flush(); return false; }
				}
				Flush();
				SandDepMean = SandJobMean / (N * N);
				SandDepMax = SandJobMax;
				SandScourMin = SandJobMin;
				SandLastMs = SandJobElapsedMs;
				SandEmaMs = 0.9f * SandEmaMs + 0.1f * SandLastMs;
				SandJob = ESandJob::Idle;
				return true;
			}
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepWindAndFlux —— 兼容旧调用（InitSandbox / InitProduction 预热）：无预算限制，一次跑完 WindFlux 作业 ──
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepWindAndFlux(float Dt)
{
	bSandJobChain = false;
	StartSandJob(ESandJob::WindFlux, Dt);
	RunSandJob(1.0e9f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepSand —— 兼容旧调用（预热）：无预算限制，一次跑完 SandBed 作业（散度→崩塌→夹取统计）──
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepSand(float Dt)
{
	bSandJobChain = false;
	StartSandJob(ESandJob::SandBed, Dt);
	RunSandJob(1.0e9f);
}
