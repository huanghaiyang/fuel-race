// ============================================================================
// 文件：FuelSinaiFlags.cpp
// 所属模块：西奈地图（P2/P3 Verlet 布料旗帜）
// 文件职责：
//   实现西奈拉力赛旗杆上的布料旗帜模拟（Jakobsen 2001 "Advanced Character Physics" 的 Verlet 质点-约束方法）：
//   1. BuildClothFlags(PoleXf)：为每根旗杆（最多 96 面旗）创建 12×8 段（13×9 = 117 顶点）的布料网格，全部旗帜共用一张
//      ProceduralMesh；旗宽 150cm、高 92cm；顶行（I=0）为固定在旗杆顶下方 16cm 的悬挂列（每帧强制拉直）；
//      初始状态沿每旗的初始平均风向展开并带横向蛇形偏移与相位错开（首帧即有行进褶皱，不是平布）；
//      共用材质 M_FlagCloth（暖白 Tint，缺失告警用默认材质）；ClothMesh 在首次调用时懒创建（Movable、无碰撞、投影、BoundsScale 6）。
//   2. UpdateClothFlags(Dt)：每帧推进全部旗帜布料：
//      - 风源：天气风场（Host->GetWindVectorCm）风速 >80cm/s 时直接用；否则用带阵风包络的沙漠环境微风；
//        每面旗的平均风向做平滑插值（ClothWindDir），风向改变时旗帜缓慢摆过去而不是瞬移；
//      - 子步：固定约 1/120s 子步（最多 4 步），保证显式积分器在不同帧率下稳定；
//      - 气动力（逐四边形）：由四边形法线 + 局部相对风速计算法向压差阻力（KA·|Vn|·Vn，二次方）与切向蒙皮摩擦（KT），
//        叠加空间阵风噪声 G1 与垂直湍流 G2（在平展布面上催生行进褶皱），气动加速度上限 3200cm/s²，与重力 980cm/s² 一起进入
//        每旗按顶点累加的加速度缓冲 AccBuf；
//      - Verlet 积分：I=0 的悬挂列跳过（保持固定）；其余顶点 P += (P-Prev)×Damp + Acc×H²（Damp ≈ 1-0.30H，含空气阻尼）；
//      - 约束松弛（6 次迭代）：结构约束（横向 SegW、纵向 SegH 刚度 1.0）、剪切约束（两条对角线 Diag 刚度 0.85）、
//        弯曲约束（隔点 SegW/SegH 的 2 倍距，刚度 0.22）；悬挂列有顶点时只移动另一侧；随后强制悬挂列沿旗杆竖直排直，
//        并对其余顶点做旗杆圆柱碰撞（半径 6cm，位于 PinTop.Z-Hf-8 .. PinTop.Z+8 范围内时沿径向推出）；
//      - 每帧末尾：由相邻顶点差分求每顶点法线（∂P/∂v × ∂P/∂u）与切线（沿 U 方向），一次 UpdateMeshSection 写回全部旗帜。
// ============================================================================

// Sinai desert rally map (Event 0) — every builder and runtime state that belongs to THIS map only.
// Extracted from FuelWorld.cpp so each map lives in its own file / actor. AFuelWorld keeps shared services
// (prop factory SpawnPropAt/ApplyPalette, scene collider registry, lighting, weather, sandstorm, particles).
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Async/ParallelFor.h"
#include "FuelSinaiInternal.h"


// =================================================================================================
// P2: Verlet cloth flags (Jakobsen 2001) + roadside pebble / desert-plant dressing
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildClothFlags
// 作用：按旗杆变换数组初始化全部布料旗帜（最多 96 面）及共享 ProceduralMesh（懒创建）。
// 流程：创建 ClothMesh（Movable、无碰撞、投影、BoundsScale 6 给随风摆动留足包围盒）；查询旗杆网格 SM_Sinai_FlagPole 的实际高度
//   PoleH（120..2000cm 有效，否则 430cm）；计算每旗总顶点数并分配全部数组（位置/上一帧位置/相位/顶部固定点/旗杆 XY/平滑风向/
//   法线/UV/颜色/切线）；为每面旗：旗杆 XY、顶部固定点 Top = 杆底 + PoleH - 16cm、相位 = Frac(F×0.618)×2π（黄金比例错开），
//   初始平均风向角 A0 = 0.9 + 0.35·sin(1.71F)，布料从顶行向下沿 D0 展开 0.94×W 并带 5cm 蛇形偏移，I=0 列即固定悬挂列；
//   生成三角形 (A,C,B)(B,C,D)；写入网格段并套 M_FlagCloth 的 MID（Tint 暖白），记录到 MapMIDs；打印 [FR-CLOTH] 日志。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildClothFlags(const TArray<FTransform>& PoleXf)
{
	if (!Host || PoleXf.Num() == 0) return;
	// ── 懒创建共享布料网格组件（投影开启、BoundsScale 6 防止风摆被裁剪）──
	if (!ClothMesh)
	{
		ClothMesh = NewObject<UProceduralMeshComponent>(this, TEXT("ClothFlagMesh"));
		AddInstanceComponent(ClothMesh);
		ClothMesh->SetupAttachment(SceneRoot);
		ClothMesh->RegisterComponent();
		ClothMesh->SetMobility(EComponentMobility::Movable);
		ClothMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ClothMesh->SetCastShadow(true);
		ClothMesh->bUseAsyncCooking = false;
		ClothMesh->SetBoundsScale(6.f);
	}
	// ── 取旗杆网格实际高度（120..2000cm 有效，否则用默认 430cm）──
	float PoleH = 430.f;
	if (UStaticMesh* PM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(TEXT("SM_Sinai_FlagPole"))))
	{
		const FBoxSphereBounds B = PM->GetBounds();
		const float H = static_cast<float>(B.BoxExtent.Z) * 2.f;
		if (H > 120.f && H < 2000.f) PoleH = H;
	}
	// ── 旗数上限 96；旗面 150×92cm，网格 12×8 段；每旗分配 117 个顶点 ──
	const int32 MaxFlags = FMath::Min(PoleXf.Num(), 96);
	const float W = 150.f, Hf = 92.f;
	const float SegW = W / ClothNX, SegH = Hf / ClothNY;
	ClothFlagCount = MaxFlags;
	const int32 Total = MaxFlags * ClothVertsPerFlag;
	ClothPos.SetNumZeroed(Total);
	ClothPrev.SetNumZeroed(Total);
	ClothPhase.SetNumZeroed(MaxFlags);
	ClothPinTop.SetNumZeroed(MaxFlags);
	ClothPoleXY.SetNumZeroed(MaxFlags);
	ClothWindDir.Init(FVector(0.848f, 0.530f, 0.f), MaxFlags);
	ClothSimTime = 0.f;
	ClothNormals.Init(FVector::UpVector, Total);
	ClothUVs.SetNumZeroed(Total);
	ClothColors.Init(FLinearColor::White, Total);
	ClothTangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), Total);
	TArray<int32> Tris;
	for (int32 F = 0; F < MaxFlags; ++F)
	{
		// ── 每面旗：记录旗杆 XY、顶部固定点 Top = 杆底 + PoleH - 16cm、黄金比例相位、初始风向与展开蛇形偏移 ──
		const FTransform& X = PoleXf[F];
		const FVector Base = X.GetLocation();
		ClothPoleXY[F] = FVector2D(Base.X, Base.Y);
		const FVector Top(Base.X, Base.Y, Base.Z + PoleH - 16.f);
		ClothPinTop[F] = Top;
		ClothPhase[F] = FMath::Frac(F * 0.6180339f) * 6.28f;
		// P3: start unfurled down a per-flag mean wind so the very first frames already carry travelling folds
		const float A0 = 0.9f + 0.35f * FMath::Sin(F * 1.71f);
		const FVector D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
		const FVector Side0(-D0.Y, D0.X, 0.f);
		ClothWindDir[F] = D0;
		for (int32 J = 0; J <= ClothNY; ++J)
		{
			for (int32 I = 0; I <= ClothNX; ++I)
			{
				const int32 K = F * ClothVertsPerFlag + J * (ClothNX + 1) + I;
				const float S = static_cast<float>(I) / ClothNX;
				ClothPos[K] = Top + D0 * (S * W * 0.94f) + Side0 * (FMath::Sin(S * 6.0f + F * 1.3f) * 5.0f * S) + FVector(0.f, 0.f, -J * SegH);
				ClothPrev[K] = ClothPos[K];
				ClothUVs[K] = FVector2D(S, static_cast<float>(J) / ClothNY);
			}
		}
		const int32 B0 = F * ClothVertsPerFlag;
		for (int32 J = 0; J < ClothNY; ++J)
		{
			for (int32 I = 0; I < ClothNX; ++I)
			{
				const int32 A = B0 + J * (ClothNX + 1) + I, B = A + 1, C = A + (ClothNX + 1), Dd = C + 1;
				Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd);
			}
		}
	}
	// ── 写出初始网格段，并套用 M_FlagCloth 材质实例（Tint 暖白；缺失则告警使用默认材质）──
	ClothMesh->CreateMeshSection_LinearColor(0, ClothPos, Tris, ClothNormals, ClothUVs, ClothColors, ClothTangents, false, false);
	// ── 旗布母材质 M_FlagCloth（静默加载，缺失时告警）──
	if (UMaterialInterface* FlagMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FlagCloth.M_FlagCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FlagMat, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 0.97f, 0.93f, 1.f));
		ClothMesh->SetMaterial(0, MID);
		MapMIDs.Add(MID);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] M_FlagCloth missing — cloth flags use the default material"));
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-CLOTH] flags=%d grid=%dx%d poleH=%.0f (P3: aero-elastic, 6-iter bend/shear constraints)"), MaxFlags, ClothNX, ClothNY, PoleH);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateClothFlags
// 作用：每帧推进所有布料旗帜（P2/P3 Verlet 气动弹性布料），完整算法见文件头注释。关键步骤：
//   1) 计算风源 WindBase 与风速 WSpd（有真实风场用风场，否则用 430cm/s×阵风包络的沙漠微风）与固定子步长 H；
//   2) 对每面旗：平滑平均风向；对每个子步：初始化 AccBuf = 重力；逐四边形算面法线、质点平均速度、相对风速、阵风噪声 G1/G2，
//      面积力 = 法向压差 + 切向摩擦，钳制后累加到四个顶点的 AccBuf；Verlet 积分（悬挂列 I=0 跳过）；6 轮约束松弛
//      （结构/剪切/弯曲 + 悬挂列强制 + 旗杆圆柱碰撞），同步 ClothPrev 与固定列；
//   3) 全部子步结束后：中心差分求法线与切线，一次 UpdateMeshSection 写回整张布料网格。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateClothFlags(float Dt)
{
	if (!ClothMesh || ClothFlagCount <= 0 || Dt <= 0.f) return;
	const float T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	ClothSimTime += Dt;
	// ── 风源：优先使用天气风场（仅取水平分量）；风速 ≤80cm/s 时改用带阵风包络的沙漠环境微风 ──
	FVector Wind = Host ? Host->GetWindVectorCm() : FVector::ZeroVector;
	Wind.Z = 0.f;
	float WSpd = Wind.Size();
	// ambient desert breeze with travelling gusts when no storm front is active
	// ── 环境阵风包络：两个不同频率正弦叠加，无风暴时让旗帜也有自然起伏 ──
	const float Gust = 1.f + 0.35f * FMath::Sin(T * 0.63f) + 0.22f * FMath::Sin(T * 1.71f + 1.7f);
	const float BreezeAng = 0.9f + 0.22f * FMath::Sin(T * 0.13f);
	const FVector BreezeDir(FMath::Cos(BreezeAng), FMath::Sin(BreezeAng), 0.f);
	// ── 选择风源：真实风场（>0.8m/s）或 430cm/s×阵风的微风方向 ──
	const FVector WindBase = WSpd > 80.f ? FVector(Wind.X, Wind.Y, 0.f) : BreezeDir * (430.f * Gust);
	WSpd = WindBase.Size();
	const float W = 150.f, Hf = 92.f;
	const float SegW = W / ClothNX, SegH = Hf / ClothNY;
	const float Diag = FMath::Sqrt(SegW * SegW + SegH * SegH);
	// P3 cloth: fixed ~1/120 s substeps (max 4) so the explicit integrator is stable at any frame rate
	// ── 固定约 1/120s 子步（每帧最多 4 步）：显式积分器在任何帧率下保持稳定；H = 帧间隔/子步数 ──
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.0085f), 1, 4);
	const float H = FMath::Min(Dt, 0.034f) / static_cast<float>(Sub);
	const float H2 = H * H;
	const float Damp = FMath::Clamp(1.f - 0.30f * H, 0.93f, 0.999f);
	// quadratic face-normal drag (0.5*rho*Cd folded in) + tangential skin friction; a 5 m/s gust gives ~550 cm/s^2.
	// ── 气动系数：KA 法向压差（二次方，约含 0.5ρCd），KT 切向蒙皮摩擦（5m/s 阵风约产生 550cm/s² 加速度）；AMax 加速度上限 ──
	const float KA = 2.2e-3f;
	const float KT = 0.0045f;
	const float Gravity = 980.f;
	const float PoleR = 6.0f;
	const float AMax = 3200.f;
	const FVector Up(0.f, 0.f, 1.f);
	const int32 RowV = ClothNX + 1;

	for (int32 F = 0; F < ClothFlagCount; ++F)
	{
		const int32 B0 = F * ClothVertsPerFlag;
		const float Ph = ClothPhase[F];
		const FVector PinTop = ClothPinTop[F];
		const FVector2D Pole = ClothPoleXY[F];
		// smoothed per-flag mean wind direction: flags swing toward a shift in wind instead of snapping
		ClothWindDir[F] = FMath::Lerp(ClothWindDir[F], WindBase.GetSafeNormal(), FMath::Clamp(Dt * 1.8f, 0.f, 1.f)).GetSafeNormal();
		const float PoleZLo = PinTop.Z - Hf - 8.f, PoleZHi = PinTop.Z + 8.f;

		for (int32 S = 0; S < Sub; ++S)
		{
			const float Ts = T - Dt + (S + 1) * H;
			// NOTE: AccBuf is indexed per-flag (0..ClothVertsPerFlag-1); ClothPos/ClothPrev use the global offset K = B0 + local.
			// ── 每旗局部加速度缓冲（下标 0..116，与全局顶点 K = B0 + 局部号对应），初始化为重力 ──
			FVector AccBuf[ClothVertsPerFlag];
			for (int32 K = 0; K < ClothVertsPerFlag; ++K) AccBuf[K] = FVector(0.f, 0.f, -Gravity);
			// ---- per-quad aerodynamic force from the face normal and the local relative wind ----
			for (int32 J = 0; J < ClothNY; ++J)
			{
				for (int32 I = 0; I < ClothNX; ++I)
				{
					const int32 A = B0 + J * RowV + I, B = A + 1, Cc = A + RowV, Dd = Cc + 1;
					const FVector& PA = ClothPos[A]; const FVector& PB = ClothPos[B];
					const FVector& PC = ClothPos[Cc]; const FVector& PD = ClothPos[Dd];
					FVector Nrm = FVector::CrossProduct(PC - PA, PB - PA);
					const float A2 = Nrm.Size();
					if (A2 < 1e-3f) continue;
					Nrm /= A2;
					const FVector Cen = (PA + PB + PC + PD) * 0.25f;
					const FVector Vel = ((PA - ClothPrev[A]) + (PB - ClothPrev[B]) + (PC - ClothPrev[Cc]) + (PD - ClothPrev[Dd])) * (0.25f / H);
					// spatial gust noise + vertical turbulence (seeds travelling folds on an otherwise flat sheet)
					// ── 空间阵风扰动：G1 水平阵风噪声、G2 垂直湍流，随时间和相位变化，在平展布面上催生行进褶皱 ──
					const float G1 = 0.24f * FMath::Sin(Cen.X * 0.0021f + Cen.Y * 0.0017f + Ts * 2.3f + Ph) + 0.13f * FMath::Sin(Cen.Y * 0.0057f - Cen.X * 0.0043f - Ts * 5.1f + Ph * 2.3f);
					const float G2 = 0.11f * FMath::Sin(Cen.X * 0.0037f + Cen.Z * 0.0049f + Ts * 3.9f + Ph * 1.7f);
					const FVector WLocal = WindBase * (1.f + G1) + Up * (WSpd * G2);
					const FVector VRel = WLocal - Vel;
					const float Vn = FVector::DotProduct(VRel, Nrm);
					// ── 气动加速度 = 法向压差阻力（∝|Vn|·Vn） + 切向摩擦；超过 AMax 则钳制方向后累加到四边形四顶点 ──
					FVector Aero = Nrm * (KA * FMath::Abs(Vn) * Vn) + (VRel - Nrm * Vn) * KT;
					if (Aero.SizeSquared() > AMax * AMax) Aero = Aero.GetSafeNormal() * AMax;
					AccBuf[A - B0] += Aero; AccBuf[B - B0] += Aero; AccBuf[Cc - B0] += Aero; AccBuf[Dd - B0] += Aero;
				}
			}
			// ---- Verlet integration (hoist column stays pinned) ----
			for (int32 J = 0; J <= ClothNY; ++J)
			{
				for (int32 I = 0; I <= ClothNX; ++I)
				{
					const int32 K = B0 + J * RowV + I;
					if (I == 0) continue;
					FVector& P = ClothPos[K];
					// ── Verlet 积分：速度 = (P-Prev)×Damp，P += 速度×H + 加速度×H²；I=0 的悬挂列保持固定 ──
					const FVector Vel = (P - ClothPrev[K]) * Damp;
					const FVector NewP = P + Vel + AccBuf[K - B0] * H2;
					ClothPrev[K] = P;
					P = NewP;
				}
			}
			// ---- constraint relaxation: structural + shear (both diagonals) + bend (2-step), pinned hoist, pole cylinder ----
			// ── 约束松弛 6 轮：结构 + 剪切（两对角线） + 弯曲（隔点） + 悬挂列拉直 + 旗杆圆柱碰撞 ──
			for (int32 It = 0; It < 6; ++It)
			{
				// ── 距离约束满足：把两点间距离沿连线方向拉回 Rest（刚度 Stiff）；任一端点属于悬挂列则只移动另一端，两端都固定则跳过 ──
				auto Satisfy = [&](int32 A, int32 B, float Rest, float Stiff)
				{
					const bool PA0 = ((A - B0) % RowV) == 0;
					const bool PB0 = ((B - B0) % RowV) == 0;
					if (PA0 && PB0) return;
					FVector& Va = ClothPos[A]; FVector& Vb = ClothPos[B];
					const FVector D = Vb - Va;
					const float L = D.Size();
					if (L < 1e-4f) return;
					const FVector Corr = D * ((L - Rest) / L * Stiff);
					if (PA0) { Vb -= Corr; }
					else if (PB0) { Va += Corr; }
					else { Vb -= Corr * 0.5f; Va += Corr * 0.5f; }
				};
				for (int32 J = 0; J <= ClothNY; ++J)
				{
					for (int32 I = 0; I <= ClothNX; ++I)
					{
						const int32 A = B0 + J * RowV + I;
						if (I < ClothNX) Satisfy(A, A + 1, SegW, 1.0f);
						if (J < ClothNY) Satisfy(A, A + RowV, SegH, 1.0f);
						if (I < ClothNX && J < ClothNY) { Satisfy(A, A + RowV + 1, Diag, 0.85f); Satisfy(A + 1, A + RowV, Diag, 0.85f); }
						if (I + 2 <= ClothNX) Satisfy(A, A + 2, SegW * 2.f, 0.22f);
						if (J + 2 <= ClothNY) Satisfy(A, A + 2 * RowV, SegH * 2.f, 0.22f);
					}
				}
				// pinned hoist column (straight vertical line on the pole) + pole cylinder collision for the rest
				for (int32 J = 0; J <= ClothNY; ++J)
				{
					const int32 K = B0 + J * RowV;
					ClothPos[K] = PinTop + FVector(0.f, 0.f, -J * SegH);
				}
				for (int32 K = B0; K < B0 + ClothVertsPerFlag; ++K)
				{
					if (((K - B0) % RowV) == 0) continue;
					FVector& P = ClothPos[K];
					if (P.Z < PoleZLo || P.Z > PoleZHi) continue;
					const float DX = P.X - Pole.X, DY = P.Y - Pole.Y;
					const float D2 = DX * DX + DY * DY;
					// ── 旗杆圆柱碰撞（半径 6cm）：布料顶点进入圆柱范围时沿径向推出 ──
					if (D2 < PoleR * PoleR)
					{
						const float DL = FMath::Sqrt(FMath::Max(D2, 0.01f));
						const float Push = (PoleR - DL) / DL;
						P.X += DX * Push; P.Y += DY * Push;
					}
				}
			}
			for (int32 J = 0; J <= ClothNY; ++J)
			{
				const int32 K = B0 + J * RowV;
				ClothPrev[K] = ClothPos[K];
			}
		}
	}
	// ---- per-vertex normals / tangents + single mesh upload ----
	for (int32 F = 0; F < ClothFlagCount; ++F)
	{
		const int32 B0 = F * ClothVertsPerFlag;
		for (int32 J = 0; J <= ClothNY; ++J)
		{
			for (int32 I = 0; I <= ClothNX; ++I)
			{
				const int32 K = B0 + J * RowV + I;
				const int32 Ir = B0 + J * RowV + FMath::Min(I + 1, ClothNX);
				const int32 Il = B0 + J * RowV + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, ClothNY) * RowV + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * RowV + I;
				// ── 每顶点法线（∂P/∂v × ∂P/∂u 归一化）与切线（沿 U 方向），最后一次性写回整张布料网格 ──
				const FVector Tx = ClothPos[Ir] - ClothPos[Il];
				const FVector Ty = ClothPos[Ju] - ClothPos[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector::UpVector;
				ClothNormals[K] = N;
				ClothTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}
	// ── 全部旗帜位置/法线/切线一次上传更新 ──
	ClothMesh->UpdateMeshSection_LinearColor(0, ClothPos, ClothNormals, ClothUVs, ClothColors, ClothTangents, false);
}
