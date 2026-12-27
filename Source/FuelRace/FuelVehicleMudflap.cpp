// ============================================================================
// 文件：FuelVehicleMudflap.cpp
// 所属模块：载具表现（P49 后轮软体挡泥板：程序化网格 + 局部系 Verlet 质点-约束软体物理）
// 文件职责：
//   不改原车建模，直接在两个后轮（索引 2 左后 / 3 右后）后方的后翼子板下缘“挂”一对挡泥板：
//   1. BuildMudflaps()（ApplyAppearance 末尾调用）：按车型规格推导挂点与尺寸（轮宽由车轮资产名推断：
//      Dune 36 / Ridge 38.5 / Viper 40cm），挡泥板宽 = 胎宽 + 8cm，高 ≈ 0.75×轮半径（下缘离地 ~8cm）；
//      顶部固定行贴在 BodyRoot 局部的 (RearAxle - K×R, ±TrackHalf, MountZ)（嵌入后翼子板弧形厚壳下沿），
//      网格 5×8 段（6 列 × 9 行 = 54 顶点/片，两片共 108 顶点，共用 1 个 ProceduralMesh 段，材质 M_MudflapRubber
//      缺失时回退 M_FuelParam 黑橡胶）；顶点色 R 存“上净下脏”的泥沙脏污渐变（材质按它混入沙尘色）。
//      Ridge 原车自带静态挡泥板：动态挡泥板挂在其正后方（挂点 RA-76cm、顶部 +2cm）把它完全遮住，无需改原建模。
//   2. UpdateMudflaps(Dt)：每帧推进两片挡泥板的软体模拟，**全部在组件（=BodyRoot）局部系中积分**——
//      挂点行局部坐标恒定，随车身做刚性运动；车体线加速度/角速度由挂点中心与组件姿态逐帧差分得到
//      （40ms 低通、上限 9000cm/s²），在局部系里以惯性力 -a 与刚体速度 ω×r 参与运算：所以加速后甩、
//      刹车前甩、落地/颠簸下压、转弯侧摆都是自然结果，也不会因为世界系里挂点每帧瞬移而数值发散。
//      - 力：有效重力（局部重力 - 车体局部加速度）+ 逐四边形气动力（顺流压差阻力 KD·|Vrel|²·(0.32+0.68|cos|)，
//        恒逆相对气流，被吹平后受力自动衰减 → 与重力形成稳定的“下垂-吹平”抖动；切向蒙皮摩擦 KT；叠加随空间/
//        时间变化的阵风与湍流噪声；入流 = 天气风场，无风时用从车尾吹来的 1.7m/s 沙漠微风阵风包络）；
//      - 约束（6 轮松弛）：结构（横/纵 1.0）、剪切（两对角线 0.8）、弯曲（横向隔点 0.5 保持幅面、纵向隔点 0.14
//        让挡泥板沿悬挂方向柔顺弯曲）；顶部固定行每轮拉回挂点；后轮圆柱碰撞（半径 = 轮半径 + 1.5cm，中心随
//        悬挂压缩 WheelSusp 相对车身移动）防止挡泥板甩进轮胎里；
//      - 每帧末尾一次地形碰撞（局部→世界查 FFuelTerrain::HeightCm + 1.2cm，抬回地表并削减速度），随后中心差分
//        重算法线与切线，一次 UpdateMeshSection_LinearColor 写回整段网格；
//      - QA：环境变量 FR_MUDFLAP_LOG=1 时每 0.5s 输出 [FR-MUDFLAP] 车速与两片下摆角度（度，0°=垂直下垂，90°=水平后飘）。
// ============================================================================

#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Logging/LogMacros.h"
#include "HAL/PlatformMisc.h"

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::BuildMudflaps（P49）
// 作用：按当前车型规格计算挡泥板挂点/尺寸，创建（或复用）ProceduralMeshComponent 并重建一个 108 顶点的网格段，
//   把两片挡泥板粒子初始化为（组件局部系）垂直下垂；套 M_MudflapRubber 材质实例（缺失回退参数黑橡胶）；
//   清零车体运动学差分状态；打印 [FR-MUDFLAP] 构建日志。
// ----------------------------------------------------------------------------
void AFuelVehicle::BuildMudflaps()
{
	const FVehicleSpec& Spec = GetSpec();
	// ── 车型几何：胎宽（cm）、挂点距后轴中心的水平系数 K（×轮半径）、挂点 Z、挡泥板高度系数（×轮半径）──
	float TireW = 36.f;
	float MountOffK = 1.30f;
	float MountZ = -4.f;
	float HeightK = 0.75f;
	if (Spec.WheelAsset.Contains(TEXT("Ridge")))
	{
		// Ridge 自带静态挡泥板（x=RA-72cm、z=-37..+5cm）：动态挡泥板挂在其正后方完全遮住它
		TireW = 38.5f; MountOffK = 1.52f; MountZ = 2.f; HeightK = 0.79f;
	}
	else if (Spec.WheelAsset.Contains(TEXT("Viper")))
	{
		TireW = 40.f;
	}
	const float Rcm = Spec.WheelRadius * 100.f;
	MudWidthCm = TireW + 8.f;
	MudHeightCm = Rcm * HeightK;
	MudMountX = Spec.RearAxle * 100.f - MountOffK * Rcm;
	MudMountZ = MountZ;
	MudCenterY = Spec.TrackHalf * 100.f;

	// ── 懒创建挂到 BodyRoot 的程序化网格组件（与车身同升降；无碰撞、可移动、投影）──
	if (!MudflapMesh)
	{
		MudflapMesh = NewObject<UProceduralMeshComponent>(this, TEXT("MudflapMesh"));
		MudflapMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MudflapMesh->SetGenerateOverlapEvents(false);
		MudflapMesh->SetMobility(EComponentMobility::Movable);
		MudflapMesh->SetCastShadow(true);
		MudflapMesh->bUseAsyncCooking = false;
		MudflapMesh->AttachToComponent(BodyRoot, FAttachmentTransformRules::KeepRelativeTransform);
		MudflapMesh->RegisterComponent();
		MudflapMesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		// 软体大幅摆动时包围盒按 3 倍放大，避免被视锥剔除
		MudflapMesh->SetBoundsScale(3.0f);
	}

	// ── 分配粒子/渲染数组并初始化：两片挡泥板在组件（BodyRoot）局部系中垂直下垂 ──
	MudPos.SetNumZeroed(MudTotal);
	MudPrev.SetNumZeroed(MudTotal);
	MudVerts.SetNumZeroed(MudTotal);
	MudNormals.Init(FVector(1.f, 0.f, 0.f), MudTotal);
	MudUVs.SetNumZeroed(MudTotal);
	MudColors.SetNumZeroed(MudTotal);
	MudTangents.Init(FProcMeshTangent(0.f, 1.f, 0.f), MudTotal);
	MudTris.Reset();
	MudTris.Reserve(MudNX * MudNY * 12);
	MudSimTime = 0.f;
	MudLogTimer = 0.f;
	// 车体运动学差分状态清零（新挂上的挡泥板从静止开始）
	MudBodyVel = FVector::ZeroVector;
	MudBodyAcc = FVector::ZeroVector;
	MudOmegaL = FVector::ZeroVector;
	MudLastQ = MudflapMesh->GetComponentTransform().GetRotation();
	bMudHasLastPin = false;

	for (int32 F = 0; F < 2; ++F)
	{
		const float Cy = (F == 0 ? -1.f : 1.f) * MudCenterY;
		const int32 B0 = F * MudPerFlap;
		for (int32 J = 0; J <= MudNY; ++J)
		{
			for (int32 I = 0; I <= MudNX; ++I)
			{
				const int32 K = B0 + J * MudRow + I;
				const float S = static_cast<float>(I) / MudNX;
				const float V = static_cast<float>(J) / MudNY;
				const FVector Local(MudMountX, Cy + (S - 0.5f) * MudWidthCm, MudMountZ - V * MudHeightCm);
				MudPos[K] = Local;
				MudPrev[K] = Local;
				MudVerts[K] = Local;
				MudUVs[K] = FVector2D(S, V);
				// ── 顶点色 R = 泥沙脏污量：上缘 18% 干净橡胶，向下按幂曲线积沙并叠竖向条纹噪声 ──
				const float Streak = 0.5f + 0.5f * FMath::Sin(S * 9.0f + F * 2.1f + 0.7f * FMath::Sin(V * 5.0f));
				float Dust = FMath::Clamp((V - 0.18f) / 0.72f, 0.f, 1.f);
				Dust = FMath::Pow(Dust, 1.35f) * (0.62f + 0.38f * Streak);
				MudColors[K] = FLinearColor(Dust, 0.f, 0.f, 1.f);
			}
		}
		for (int32 J = 0; J < MudNY; ++J)
		{
			for (int32 I = 0; I < MudNX; ++I)
			{
				const int32 A = B0 + J * MudRow + I, B = A + 1, C = A + MudRow, D = C + 1;
				MudTris.Add(A); MudTris.Add(C); MudTris.Add(B);
				MudTris.Add(B); MudTris.Add(C); MudTris.Add(D);
			}
		}
	}

	// ── 初始法线（平面：朝 -X 后向；与每帧重算的 Cross(Ty,Tx) 一致）──
	for (int32 F = 0; F < 2; ++F)
	{
		const int32 B0 = F * MudPerFlap;
		for (int32 J = 0; J <= MudNY; ++J)
		{
			for (int32 I = 0; I <= MudNX; ++I)
			{
				const int32 K = B0 + J * MudRow + I;
				const int32 Ir = B0 + J * MudRow + FMath::Min(I + 1, MudNX);
				const int32 Il = B0 + J * MudRow + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, MudNY) * MudRow + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * MudRow + I;
				const FVector Tx = MudVerts[Ir] - MudVerts[Il];
				const FVector Ty = MudVerts[Ju] - MudVerts[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector(1.f, 0.f, 0.f);
				MudNormals[K] = N;
				MudTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}

	// ── 材质：M_MudflapRubber（双面橡胶 + 顶点色混沙 + MPC_FuelWet 湿润）；缺失时回退 M_FuelParam 黑橡胶 ──
	if (UMaterialInterface* MudMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_MudflapRubber.M_MudflapRubber"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		if (!MudflapMID || MudflapMID->Parent != MudMat)
		{
			MudflapMID = UMaterialInstanceDynamic::Create(MudMat, this);
		}
	}
	if (!MudflapMID)
	{
		MudflapMID = MakeParamMaterial(FLinearColor(0.016f, 0.017f, 0.018f), 0.f, 0.90f, 0.f);
	}
	if (MudflapMID) { MudflapMesh->SetMaterial(0, MudflapMID); }

	MudflapMesh->CreateMeshSection_LinearColor(0, MudVerts, MudTris, MudNormals, MudUVs, MudColors, MudTangents, false, false);
	bMudflapsBuilt = true;
	UE_LOG(LogTemp, Display, TEXT("[FR-MUDFLAP] built veh=%d width=%.1f height=%.1f mountX=%.1f mountZ=%.1f centerY=%.1f verts=%d mat=%s"),
		VehicleType, MudWidthCm, MudHeightCm, MudMountX, MudMountZ, MudCenterY, MudTotal, MudflapMID ? TEXT("ok") : TEXT("none"));
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateMudflaps（P49）
// 作用：每帧推进两片后轮挡泥板的 Verlet 软体模拟（详见文件头 2）：差分车体运动学 → 局部系子步积分（有效重力 +
//   惯性力 + 顺流气动力 + Verlet + 6 轮约束/固定行/后轮圆柱）→ 地形碰撞 → 重算法线切线 → 一次写回网格。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateMudflaps(float Dt)
{
	if (!bMudflapsBuilt || !MudflapMesh || MudPos.Num() != MudTotal) return;
	if (Dt <= 0.f) return;

	const FVehicleSpec& Spec = GetSpec();
	UWorld* Wld = GetWorld();
	const float T = Wld ? Wld->GetTimeSeconds() : 0.f;
	MudSimTime += Dt;

	const FTransform Xf = MudflapMesh->GetComponentTransform();
	const FTransform InvXf = Xf.Inverse();
	const FQuat Q = Xf.GetRotation();
	const FQuat InvQ = Q.Inverse();
	const FVector AxR = Q.GetRightVector();     // 车体右（轮轴方向，世界）
	const FVector AxF = Q.GetForwardVector();   // 车头方向（世界）
	const float SegW = MudWidthCm / MudNX;
	const float SegH = MudHeightCm / MudNY;
	const float Diag = FMath::Sqrt(SegW * SegW + SegH * SegH);

	// ── 顶部固定行（组件局部坐标，恒定不动）──
	FVector PinL[2 * MudRow];
	for (int32 F = 0; F < 2; ++F)
	{
		const float Cy = (F == 0 ? -1.f : 1.f) * MudCenterY;
		for (int32 I = 0; I <= MudNX; ++I)
		{
			const float S = static_cast<float>(I) / MudNX;
			PinL[F * MudRow + I] = FVector(MudMountX, Cy + (S - 0.5f) * MudWidthCm, MudMountZ);
		}
	}

	// ── 车体运动学：挂点中心世界位移逐帧差分出线速度/加速度（40ms 低通、限幅 9000cm/s²），姿态差分出局部角速度 ──
	const FVector PinCenterW = Xf.TransformPosition(FVector(MudMountX, 0.f, MudMountZ));
	FVector BodyAccW = FVector::ZeroVector;
	if (bMudHasLastPin && Dt > 1e-4f)
	{
		const float KSm = FMath::Clamp(Dt / 0.04f, 0.08f, 1.f);
		const FVector Vw = (PinCenterW - MudLastPinCenter) / Dt;
		const FVector Aw = (Vw - MudBodyVel) / Dt;
		MudBodyVel = Vw;
		MudBodyAcc = FMath::Lerp(MudBodyAcc, Aw.GetClampedToMaxSize(9000.f), KSm);
		BodyAccW = MudBodyAcc;

		FQuat dQ = Q * MudLastQ.Inverse();
		dQ.Normalize();
		FVector Axis; float Angle = 0.f;
		dQ.ToAxisAndAngle(Axis, Angle);
		if (Angle > PI) Angle -= 2.f * PI;   // 取最短弧
		const FVector RotW = Axis * (Angle / Dt);
		MudOmegaL = FMath::Lerp(MudOmegaL, InvQ.RotateVector(RotW.GetClampedToMaxSize(6.f)), KSm);
	}
	MudLastPinCenter = PinCenterW;
	MudLastQ = Q;
	bMudHasLastPin = true;

	// ── 作用在每单位质量粒子上的局部系体积力：局部重力 - 车体局部加速度（刹车 → +X 前甩；加速 → -X 后甩）──
	const FVector GravityLocal = InvQ.RotateVector(FVector(0.f, 0.f, -980.f));
	const FVector BaseAcc = GravityLocal - InvQ.RotateVector(BodyAccW);

	// ── 气动入流（局部系 cm/s）：天气风场；风速 ≤0.8m/s 时用从车尾吹向车头的 1.7m/s 沙漠微风（带阵风包络与缓慢侧摆）──
	FVector Wind = FVector::ZeroVector;
	if (AFuelGameMode* GM = Wld ? Wld->GetAuthGameMode<AFuelGameMode>() : nullptr)
	{
		if (AFuelWorld* W = GM->World) Wind = W->GetWindVectorCm();
	}
	Wind.Z = 0.f;
	const float Gust = 1.f + 0.35f * FMath::Sin(T * 0.63f + 0.4f) + 0.22f * FMath::Sin(T * 1.71f + 1.7f);
	const FVector BackDir = -AxF;   // 世界：车尾方向
	const float BreezeSway = 0.30f * FMath::Sin(T * 0.13f) + 0.16f * FMath::Sin(T * 0.57f + 1.1f);
	const FVector Breeze = (BackDir * FMath::Cos(BreezeSway) + AxR * FMath::Sin(BreezeSway));
	const FVector AirBaseW = Wind.Size() > 80.f ? Wind : Breeze * (170.f * Gust);
	const FVector WindL = InvQ.RotateVector(AirBaseW);
	const float AirSpd = AirBaseW.Size();

	// ── 后轮碰撞圆柱（局部系）：中心 = (后轴 X, ±半轮距 Y, 有效自由长 - 悬挂压缩)，轴沿局部 Y ──
	FVector WheelC[2];
	const float WheelR = Spec.WheelRadius * 100.f + 1.5f;
	const float RestLenCm = EffRestLength() * 100.f;
	for (int32 F = 0; F < 2; ++F)
	{
		const float Susp = WheelSusp[F == 0 ? 2 : 3] * 100.f;
		WheelC[F] = FVector(Spec.RearAxle * 100.f, (F == 0 ? -1.f : 1.f) * MudCenterY, RestLenCm - Susp);
	}

	// ── 软体参数 ──
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.0085f), 1, 4);
	const float H = FMath::Min(Dt, 0.034f) / static_cast<float>(Sub);
	const float H2 = H * H;
	const float Damp = FMath::Clamp(1.f - 2.2f * H, 0.90f, 0.995f);   // 橡胶内阻尼
	constexpr float KD = 1.25e-3f;   // 顺流压差阻力系数（∝|Vrel|²）
	constexpr float KT = 2.0e-3f;    // 切向蒙皮摩擦系数
	constexpr float AMax = 6500.f;   // 气动加速度上限（约 6.6g → 高速时几乎水平后飘）
	constexpr float MaxStep = 14.f;  // 每子步位移上限 cm（阻尼/稳定性保险）

	for (int32 S = 0; S < Sub; ++S)
	{
		const float Ts = T - Dt + (S + 1) * H;

		// 1) 加速度缓冲（局部系）：体积力（重力-车体加速度）+ 逐四边形气动力（顺流阻力 + 切向摩擦，叠阵风/湍流噪声）
		FVector Acc[MudTotal];
		for (int32 K = 0; K < MudTotal; ++K) Acc[K] = BaseAcc;
		for (int32 F = 0; F < 2; ++F)
		{
			const int32 B0 = F * MudPerFlap;
			const float Ph = F * 2.3f + 0.6f;
			for (int32 J = 0; J < MudNY; ++J)
			{
				for (int32 I = 0; I < MudNX; ++I)
				{
					const int32 A = B0 + J * MudRow + I, B = A + 1, C = A + MudRow, D = C + 1;
					const FVector& PA = MudPos[A]; const FVector& PB = MudPos[B];
					const FVector& PC = MudPos[C]; const FVector& PD = MudPos[D];
					FVector Nrm = FVector::CrossProduct(PC - PA, PB - PA);
					const float A2 = Nrm.Size();
					if (A2 < 1e-4f) continue;
					Nrm /= A2;
					const FVector Cen = (PA + PB + PC + PD) * 0.25f;
					const FVector Vel = ((PA - MudPrev[A]) + (PB - MudPrev[B]) + (PC - MudPrev[C]) + (PD - MudPrev[D])) * (0.25f / H);
					const FVector VL = Vel + FVector::CrossProduct(MudOmegaL, Cen);   // 叠加车体转动带来的刚体速度
					// 空间阵风 + 垂直湍流（随世界位置/时间推进的行进波 → 高速时产生持续甩动与褶皱）
					const FVector CenW = Xf.TransformPosition(Cen);
					const float G1 = 0.30f * FMath::Sin(CenW.X * 0.0019f + CenW.Y * 0.0013f + Ts * 2.7f + Ph)
						+ 0.18f * FMath::Sin(CenW.Z * 0.0071f - CenW.X * 0.0043f - Ts * 6.3f + Ph * 2.1f);
					const float G2 = 0.16f * FMath::Sin(CenW.X * 0.0033f + CenW.Z * 0.0052f + Ts * 4.1f + Ph * 1.7f);
					const FVector WLocal = WindL * (1.f + G1) + FVector(0.f, 0.f, AirSpd * G2);
					const FVector VRel = WLocal - VL;
					const float Sp = VRel.Size();
					if (Sp > 1.f)
					{
						const FVector Dir = VRel / Sp;
						const float CosN = FMath::Abs(FVector::DotProduct(Dir, Nrm));
						const float Vn = FVector::DotProduct(VRel, Nrm);
						// 顺流压差阻力：沿相对气流方向（∝|Vrel|²·(0.32+0.68|cos|)）。被吹到与气流平行时受力自动衰减，
						// 重力把它拉回下垂→再被吹平，形成真实的“下垂-吹平”自激抖动；不会像纯法向压力模型那样翻过顶。
						// 另加切向蒙皮摩擦（沿板面拖拽）。
						FVector Aero = Dir * (KD * Sp * Sp * (0.32f + 0.68f * CosN)) + (VRel - Nrm * Vn) * KT;
						if (Aero.SizeSquared() > AMax * AMax) Aero = Aero.GetSafeNormal() * AMax;
						Acc[A - B0] += Aero; Acc[B - B0] += Aero; Acc[C - B0] += Aero; Acc[D - B0] += Aero;
					}
				}
			}
		}

		// 2) Verlet 积分：固定行（J==0）钉死在挂点，其余 P += (P-Prev)×Damp + Acc×H²
		for (int32 F = 0; F < 2; ++F)
		{
			const int32 B0 = F * MudPerFlap;
			for (int32 I = 0; I <= MudNX; ++I)
			{
				const int32 K = B0 + I;
				MudPos[K] = PinL[F * MudRow + I];
				MudPrev[K] = PinL[F * MudRow + I];
			}
			for (int32 K = B0 + MudRow; K < B0 + MudPerFlap; ++K)
			{
				FVector& P = MudPos[K];
				FVector Vel = (P - MudPrev[K]) * Damp;
				const float V2 = Vel.SizeSquared();
				if (V2 > MaxStep * MaxStep) Vel *= (MaxStep / FMath::Sqrt(V2));
				const FVector NewP = P + Vel + Acc[K - B0] * H2;
				MudPrev[K] = P;
				P = NewP;
			}
		}

		// 3) 约束松弛 6 轮：结构 + 剪切 + 弯曲 + 固定行 + 后轮圆柱碰撞
		for (int32 It = 0; It < 6; ++It)
		{
			for (int32 F = 0; F < 2; ++F)
			{
				const int32 B0 = F * MudPerFlap;
				auto Satisfy = [&](int32 La, int32 Lb, float Rest, float Stiff)
				{
					const bool PinA = La < MudRow;
					const bool PinB = Lb < MudRow;
					if (PinA && PinB) return;
					FVector& Va = MudPos[B0 + La];
					FVector& Vb = MudPos[B0 + Lb];
					const FVector D = Vb - Va;
					const float L = D.Size();
					if (L < 1e-4f) return;
					const FVector Corr = D * ((L - Rest) / L * Stiff);
					if (PinA) { Vb -= Corr; }
					else if (PinB) { Va += Corr; }
					else { Vb -= Corr * 0.5f; Va += Corr * 0.5f; }
				};
				for (int32 J = 0; J <= MudNY; ++J)
				{
					for (int32 I = 0; I <= MudNX; ++I)
					{
						const int32 A = J * MudRow + I;
						if (I < MudNX) Satisfy(A, A + 1, SegW, 1.0f);
						if (J < MudNY) Satisfy(A, A + MudRow, SegH, 1.0f);
						if (I < MudNX && J < MudNY) { Satisfy(A, A + MudRow + 1, Diag, 0.8f); Satisfy(A + 1, A + MudRow, Diag, 0.8f); }
						if (I + 2 <= MudNX) Satisfy(A, A + 2, SegW * 2.f, 0.5f);
						if (J + 2 <= MudNY) Satisfy(A, A + 2 * MudRow, SegH * 2.f, 0.14f);
					}
				}
				// 固定行保持在挂点
				for (int32 I = 0; I <= MudNX; ++I) MudPos[B0 + I] = PinL[F * MudRow + I];
				// 后轮圆柱碰撞：径向推出到 轮半径+1.5cm（轮轴沿局部 Y）
				const FVector Cw = WheelC[F];
				for (int32 K = B0 + MudRow; K < B0 + MudPerFlap; ++K)
				{
					FVector& P = MudPos[K];
					const FVector Dp = P - Cw;
					const FVector Radial(Dp.X, 0.f, Dp.Z);
					const float RR = Radial.Size();
					if (RR < WheelR)
					{
						// 退化（正好在轮心轴线上）时往车尾方向（-X）推出
						P = Cw + FVector(0.f, Dp.Y, 0.f) + (RR > 1e-3f ? Radial * (WheelR / RR) : FVector(-WheelR, 0.f, 0.f));
					}
				}
			}
		}
	}

	// 4) 地形碰撞 + 摩擦（每帧一次，世界系查询）：粒子沉到地表以下时抬回地表并削减速度
	if (Wld)
	{
		for (int32 F = 0; F < 2; ++F)
		{
			const int32 B0 = F * MudPerFlap;
			for (int32 K = B0 + MudRow; K < B0 + MudPerFlap; ++K)
			{
				FVector& P = MudPos[K];
				const FVector Wp = Xf.TransformPosition(P);
				const float GZ = FFuelTerrain::HeightCm(Wp.X, Wp.Y) + 1.2f;
				if (Wp.Z < GZ)
				{
					FVector Wc = Wp; Wc.Z = GZ;
					const FVector Pc = InvXf.TransformPosition(Wc);
					const FVector Vel = P - MudPrev[K];
					MudPrev[K] = Pc - FVector(Vel.X * 0.55f, Vel.Y * 0.55f, FMath::Min(Vel.Z, 0.f));
					P = Pc;
				}
			}
		}
	}

	// 5) 局部坐标即网格顶点；中心差分重算法线（Cross(Ty,Tx)）与切线（沿 U=+Y）；一次写回整段网格
	for (int32 K = 0; K < MudTotal; ++K) MudVerts[K] = MudPos[K];
	for (int32 F = 0; F < 2; ++F)
	{
		const int32 B0 = F * MudPerFlap;
		for (int32 J = 0; J <= MudNY; ++J)
		{
			for (int32 I = 0; I <= MudNX; ++I)
			{
				const int32 K = B0 + J * MudRow + I;
				const int32 Ir = B0 + J * MudRow + FMath::Min(I + 1, MudNX);
				const int32 Il = B0 + J * MudRow + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, MudNY) * MudRow + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * MudRow + I;
				const FVector Tx = MudVerts[Ir] - MudVerts[Il];
				const FVector Ty = MudVerts[Ju] - MudVerts[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector(1.f, 0.f, 0.f);
				MudNormals[K] = N;
				MudTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}
	MudflapMesh->UpdateMeshSection_LinearColor(0, MudVerts, MudNormals, MudUVs, MudColors, MudTangents, false);

	// 6) QA 遥测：FR_MUDFLAP_LOG=1 时每 0.5s 打印车速与两片挡泥板下摆角（0°=垂直下垂，90°=水平后飘）
	if (FPlatformMisc::GetEnvironmentVariable(TEXT("FR_MUDFLAP_LOG")) == TEXT("1"))
	{
		MudLogTimer += Dt;
		if (MudLogTimer >= 0.5f)
		{
			MudLogTimer = 0.f;
			float BackDeg[2] = { 0.f, 0.f };
			float LatCm[2] = { 0.f, 0.f };
			float DvX[2] = { 0.f, 0.f };
			float DvZ[2] = { 0.f, 0.f };
			float TipGap = 0.f;
			for (int32 F = 0; F < 2; ++F)
			{
				const int32 B0 = F * MudPerFlap;
				const FVector Tip = MudPos[B0 + MudNY * MudRow + (MudNX / 2)];
				const FVector Top = PinL[F * MudRow + (MudNX / 2)];
				const FVector Dv = Tip - Top;
				BackDeg[F] = FMath::RadiansToDegrees(FMath::Atan2(-Dv.X, FMath::Max(-Dv.Z, 1e-3f)));
				LatCm[F] = Dv.Y;
				DvX[F] = Dv.X; DvZ[F] = Dv.Z;
				if (F == 0)
				{
					const FVector TipW = Xf.TransformPosition(Tip);
					TipGap = TipW.Z - FFuelTerrain::HeightCm(TipW.X, TipW.Y);
				}
			}
			UE_LOG(LogTemp, Display, TEXT("[FR-MUDFLAP] v%d t=%.2f spd=%.0fkm/h backL=%.0f backR=%.0f latL=%.1f latR=%.1f | dvx=%.1f dvz=%.1f bx=%.0f bz=%.0f w=%.0f gap=%.1f"),
				VehicleType, MudSimTime, VelM.Size() * 3.6f, BackDeg[0], BackDeg[1], LatCm[0], LatCm[1], DvX[0], DvZ[0], BaseAcc.X, BaseAcc.Z, AirSpd, TipGap);
		}
	}
}