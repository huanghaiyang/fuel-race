// ============================================================================
// 文件：FuelSandboxDebris.cpp
// 所属模块：沙暴引擎 / 龙卷风卷起物（P52）
// 文件职责：
//   - InitTwisterDebris()：为 6 种外部散布网格（草丛 ×2、灌木 ×1、枯枝 ×1、树皮碎块 ×1、碎石 ×1）各建一个运行时 ISM，
//     每类 DebrisPerKind=80 个实例（共 480 个真实网格物件）。材质通道与西奈动态散布流完全一致：
//       植被槽走 M_SinaiFoliage（Tex/NormalTex/AlphaTex/RoughTex + AlbedoGain 标定、AOStrength 0.45、AOCavity 0.08）；
//       枯木/岩石槽走 M_SinaiGround（Tex/NormalTex/RoughTex(ARM) + AlbedoGain、AOStrength 0.45、AOCavity 0.06）。
//     全部无碰撞、投阴影、不接收贴花，BoundsScale 放大防止整批被剔除；按 [MeshIdx][i] 布局分配 TwDebrisXf / TwDebrisInit。
//     每个卷起物记录：轨道半径系数 RadFactor（相对当前壁半径）、高度占比 Tp 与上限 MaxTp、上升速率 Rise（满高占比/秒）、
//     角速度系数 AngK（相对壁面 Ω）、自转轴/角速度、贴地弹跳（石子）。
//   - StepTwisterDebris(Dt)：每帧推进绕漏斗的运动，位置/姿态/缩放写入 TwDebrisXf：
//       Kind0 轻质草丛/灌木：随壁面角速度 Ω 绕行（半径 = Rw(Tp)×1.1..1.95），从地面一路螺旋上升到漏斗顶（Tp→1）后被抛散、回到基部重生；
//       Kind1 枯枝/树皮碎块：中低层（Tp→0.55..0.78）上升，半径更外偏（Rw×1.25..2.3），绕行稍慢；
//       Kind2 石子/碎块：贴地低位（Tp→0.10..0.22）绕基部环转（Rw×1.3..2.9），带弹跳，角速度更快。
//     Rw(T)、Ω 与 StepTwister 完全同源（同一漏斗剖面/环量），所以草/石子始终贴着“当前粗细”的漏斗壁旋转；
//     TornadoWindK（P52 成形风力系数）使龙卷风刚成形时卷起物几乎不动、长大过程中逐渐加速并被卷得越来越高；
//     卷起物整体还乘一个可见度系数 Act = Smooth01((WK-0.03)/0.25)：成形初期（细尘柱）不出现，风力够强后淡入，龙卷风结束/关闭即隐藏。
// ============================================================================

#include "FuelSandbox.h"
#include "FuelTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "FuelSandboxInternal.h"

// P21 反照率标定表：与 FuelSinaiScatter.cpp 中 FuelFHCalib 相同的查表逻辑（本地命名空间，避免跨 TU 依赖）
namespace FuelDebrisCalib
{
#include "FuelFHAlbedoGain.inl"

	// 函数：FuelDebrisCalib::GainFor —— 按贴图资源名查线性反照率增益（忽略大小写），未收录返回 1.0（与散布流一致，避免暗扫描贴图发黑）
	static float GainFor(const FString& TexName)
	{
		for (const FFHAlbedoGainRow& R : GFHAlbedoGain)
		{
			if (TexName.Equals(R.Tex, ESearchCase::IgnoreCase)) return R.Gain;
		}
		return 1.f;
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitTwisterDebris
// 作用：创建 6 组卷起物 ISM 与材质 MID，并初始化 480 个卷起物的轨道/自转参数（详见文件头）。
// 参数：无（使用当前 TornadoXY / TornadoBaseZ 作为初始位置参考）
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitTwisterDebris()
{
	TwDebrisISM.Reset(); TwDebrisISM.SetNum(DebrisMeshCount);
	TwDebrisXf.Reset(); TwDebrisXf.SetNum(DebrisMeshCount);
	TwDebrisInit.Reset(); TwDebrisInit.SetNum(DebrisMeshCount);
	TwDebris.SetNum(DebrisCount);

	// 6 种网格：Mesh 网格名 / Tex 图集基名（变体 V<k> 复用父模型图集）/ bFoliage 是否走植被镂空母材质 / Kind 运动类型 /
	//   RadMin..RadMax 相对壁半径的轨道系数 / SizeMin..SizeMax 目标世界包围球半径（cm，换算成相对网格原始尺寸的缩放）
	struct FDef { const TCHAR* Mesh; const TCHAR* Tex; bool bFoliage; int32 Kind; float RadMin; float RadMax; float SizeMin; float SizeMax; };
	static const FDef Defs[DebrisMeshCount] = {
		{ TEXT("SM_FH_GrassMedium01V5"),      TEXT("T_FH_GrassMedium01_diff"),      true,  0, 1.15f, 1.95f,  80.f, 150.f },
		{ TEXT("SM_FH_GrassMedium02V3"),      TEXT("T_FH_GrassMedium02_diff"),      true,  0, 1.15f, 1.95f,  80.f, 150.f },
		{ TEXT("SM_FH_Shrub02V2"),            TEXT("T_FH_Shrub02_diff"),            true,  0, 1.10f, 1.80f, 120.f, 220.f },
		{ TEXT("SM_FH_DryBranchesMedium01V1"), TEXT("T_FH_DryBranchesMedium01_diff"), false, 1, 1.25f, 2.30f, 100.f, 190.f },
		{ TEXT("SM_FH_BarkDebris01V1"),       TEXT("T_FH_BarkDebris01_diff"),       false, 1, 1.25f, 2.30f,  55.f, 110.f },
		{ TEXT("SM_FH_NamaqualandRocks01V2"), TEXT("T_FH_NamaqualandRocks01_diff"), false, 2, 1.30f, 2.90f,  30.f,  70.f },
	};

	UMaterialInterface* FoliageMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiFoliage.M_SinaiFoliage"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// ── 贴图懒加载 lambda：/Game/FuelRace/Textures/<N>.<N>，缺失返回 nullptr（材质用默认值，不报警）──
	auto LoadTex = [](const FString& N) -> UTexture*
	{
		return LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
	};

	DebRng.Initialize(5220701);
	int32 BuiltMeshes = 0, BuiltPieces = 0;
	for (int32 M = 0; M < DebrisMeshCount; ++M)
	{
		const FDef& D = Defs[M];
		TwDebrisXf[M].Init(FTransform(FQuat::Identity, FVector(TornadoXY.X, TornadoXY.Y, TornadoBaseZ), FVector::ZeroVector), DebrisPerKind);
		TwDebrisInit[M] = TwDebrisXf[M];
		UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), D.Mesh, D.Mesh), nullptr, LOAD_NoWarn | LOAD_Quiet);
		// ── 网格缺失：告警并跳过（该组 ISM 保持空指针，StepTwisterDebris 会跳过对应实例）──
		if (!SM)
		{
			UE_LOG(LogTemp, Warning, TEXT("[FR-SANDBOX] P52 debris mesh missing: %s"), D.Mesh);
			continue;
		}
		// ── 目标世界尺寸换算：网格包围球半径（cm，≥1）→ Size = 目标半径 / 网格半径 ──
		float MeshRadius = static_cast<float>(SM->GetBounds().SphereRadius);
		if (MeshRadius < 1.f) MeshRadius = 50.f;

		// ── 运行时 ISM：挂根/注册/设网格/Movable/无碰撞/不重叠/投影/不接收贴花/关距离场，稍后 AddInstances ──
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(RootComponent);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(SM);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(true);
		ISM->SetReceivesDecals(false);
		ISM->bAffectDistanceFieldLighting = false;

		// ── 材质 MID：植被走 M_SinaiFoliage（Tex/NormalTex/AlphaTex/RoughTex + AlbedoGain/AO），其余走 M_SinaiGround（Tex/NormalTex/RoughTex + AlbedoGain/AO）──
		const FString TexName(D.Tex);
		UMaterialInstanceDynamic* MID = nullptr;
		if (FoliageMaster && D.bFoliage)
		{
			MID = UMaterialInstanceDynamic::Create(FoliageMaster, this);
			if (UTexture* T = LoadTex(TexName)) MID->SetTextureParameterValue(TEXT("Tex"), T);
			if (UTexture* N = LoadTex(TexName + TEXT("_N"))) MID->SetTextureParameterValue(TEXT("NormalTex"), N);
			if (UTexture* A = LoadTex(TexName + TEXT("_alpha"))) MID->SetTextureParameterValue(TEXT("AlphaTex"), A);
			if (UTexture* RT = LoadTex(TexName + TEXT("_arm"))) MID->SetTextureParameterValue(TEXT("RoughTex"), RT);
			MID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
			MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
			MID->SetScalarParameterValue(TEXT("AlbedoGain"), FuelDebrisCalib::GainFor(TexName));
			MID->SetScalarParameterValue(TEXT("AOStrength"), 0.45f);
			MID->SetScalarParameterValue(TEXT("AOCavity"), 0.08f);
		}
		else if (GroundMaster)
		{
			MID = UMaterialInstanceDynamic::Create(GroundMaster, this);
			if (UTexture* T = LoadTex(TexName)) MID->SetTextureParameterValue(TEXT("Tex"), T);
			if (UTexture* N = LoadTex(TexName + TEXT("_N"))) MID->SetTextureParameterValue(TEXT("NormalTex"), N);
			if (UTexture* R = LoadTex(TexName + TEXT("_arm"))) MID->SetTextureParameterValue(TEXT("RoughTex"), R);
			MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
			MID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
			MID->SetScalarParameterValue(TEXT("AlbedoGain"), FuelDebrisCalib::GainFor(TexName));
			MID->SetScalarParameterValue(TEXT("AOStrength"), 0.45f);
			MID->SetScalarParameterValue(TEXT("AOCavity"), 0.06f);
		}
		if (MID)
		{
			// ── 每个材质槽都用同一 MID（这些外部网格单槽或同图集多槽）──
			const int32 NumSlots = FMath::Max(1, static_cast<int32>(SM->GetStaticMaterials().Num()));
			for (int32 Slot = 0; Slot < NumSlots; ++Slot) ISM->SetMaterial(Slot, MID);
		}

		// ── 初始化该组 80 个卷起物的轨道参数：Kind0 草丛/灌木（全高上升、中速自转翻滚）、Kind1 枯枝/树皮（中低层）、Kind2 石子（贴地弹跳）──
		for (int32 i = 0; i < DebrisPerKind; ++i)
		{
			FTwDebris& P = TwDebris[M * DebrisPerKind + i];
			P.MeshIdx = M;
			P.Kind = D.Kind;
			P.Seed = DebRng.FRand();
			P.Phase = DebRng.FRand() * 2.f * PI;
			P.RadFactor = DebRng.FRandRange(D.RadMin, D.RadMax);
			P.Size = DebRng.FRandRange(D.SizeMin, D.SizeMax) / MeshRadius;
			if (D.Kind == 0)
			{
				P.MaxTp = (M == 2) ? 0.88f : 1.0f; // 灌木略矮一些即被甩出
				P.Rise = DebRng.FRandRange(0.045f, 0.085f);
				P.AngK = DebRng.FRandRange(0.85f, 1.25f);
				P.SpinRate = DebRng.FRandRange(1.6f, 4.2f);
				P.Tp = DebRng.FRand() * 0.22f; // 出生时先在基部到 22% 高度之间
			}
			else if (D.Kind == 1)
			{
				P.MaxTp = DebRng.FRandRange(0.55f, 0.78f);
				P.Rise = DebRng.FRandRange(0.032f, 0.058f);
				P.AngK = DebRng.FRandRange(0.70f, 1.05f);
				P.SpinRate = DebRng.FRandRange(2.0f, 5.0f);
				P.Tp = DebRng.FRand() * 0.12f;
			}
			else
			{
				P.MaxTp = DebRng.FRandRange(0.10f, 0.22f);
				P.Rise = DebRng.FRandRange(0.006f, 0.016f);
				P.AngK = DebRng.FRandRange(1.0f, 1.5f);
				P.SpinRate = DebRng.FRandRange(1.5f, 5.0f);
				P.Tp = 0.f; // 石子全部从地面环开始
				P.HopAmp = DebRng.FRandRange(25.f, 95.f);
				P.Hop = DebRng.FRand() * 2.f * PI;
			}
			P.SpinAxis = FVector(DebRng.FRandRange(-1.f, 1.f), DebRng.FRandRange(-1.f, 1.f), DebRng.FRandRange(-0.5f, 0.5f)).GetSafeNormal();
			if (P.SpinAxis.IsNearlyZero()) P.SpinAxis = FVector::UpVector;
			P.Spin = FQuat(P.SpinAxis, DebRng.FRand() * 6.28f);
			++BuiltPieces;
		}

		// ── 初始实例变换（零缩放=未激活，待 StepTwisterDebris 写入真实变换）→ 更新包围盒并放大 1500 倍防剔除 ──
		ISM->AddInstances(TwDebrisInit[M], false, true, false);
		ISM->UpdateBounds();
		ISM->SetBoundsScale(1500.f);
		TwDebrisISM[M] = ISM;
		++BuiltMeshes;
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] P52 tornado debris: meshes=%d/%d pieces=%d perKind=%d (grass/shrub x3, branches/bark x2, stones x1)"),
		BuiltMeshes, DebrisMeshCount, BuiltPieces, DebrisPerKind);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepTwisterDebris
// 作用：推进全部卷起物绕漏斗的螺旋上升/环绕运动并生成实例变换（详见文件头）。
// 参数：Dt —— 累计推进时长（秒，与 StepTwister 同一节奏）
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepTwisterDebris(float Dt)
{
	if (TwDebris.Num() != DebrisCount) return;
	const bool bActive = TornadoState < 3;
	const float WK = TornadoWindK;
	// 可见度系数：成形初期（WK<0.03）不出现，WK 到 0.28 时完全出现；龙卷风结束/关闭 → 0（缩为 0 隐藏）
	const float Act = bActive ? Smooth01((WK - 0.03f) / 0.25f) : 0.f;
	const float R0 = TornadoR0Cm, Rc = TornadoCoreCm, H = TornadoHeightCm, T = SimTime;
	const float SpinK = 0.35f + 0.65f * WK;   // 环绕/翻滚速度随风力由 35% 渐强到 100%
	const float RiseK = 0.30f + 0.70f * WK;   // 上升速度同理

	for (int32 I = 0; I < DebrisCount; ++I)
	{
		FTwDebris& P = TwDebris[I];
		const int32 M = P.MeshIdx;
		// ── 对应 ISM 不存在（网格缺失）：跳过 ──
		if (!TwDebrisISM.IsValidIndex(M) || !TwDebrisISM[M] || !TwDebrisXf.IsValidIndex(M) || TwDebrisXf[M].Num() != DebrisPerKind) continue;

		if (Act > 0.f)
		{
			const float Tp = FMath::Clamp(P.Tp, 0.f, 1.f);
			// ── 与 StepTwister 同源的壁半径剖面与 Rankine 角速度：Rw=R0×(0.34+0.90Tp^0.58+0.8Tp^6)、Ω=clamp(Γ/(Rw²+Rc²),5.2,9.5)×半速 ──
			const float Rw = R0 * (0.34f + 0.90f * FMath::Pow(Tp, 0.58f) + 0.8f * FMath::Pow(Tp, 6.f));
			const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f) * TornadoSpinScale;
			P.Phase += Omega * P.AngK * SpinK * Dt;
			P.Tp += P.Rise * RiseK * Dt;
			P.Spin = (FQuat(P.SpinAxis, P.SpinRate * SpinK * Dt) * P.Spin).GetNormalized();
			P.Hop += (3.0f + 4.0f * P.Seed) * SpinK * Dt;
			// ── 到达该类型的高度上限：被甩出，换一个新物件在基部重新被卷起（随机方位/轨道半径/自转轴）──
			if (P.Tp >= P.MaxTp)
			{
				P.Tp = 0.f;
				P.Phase = DebRng.FRand() * 2.f * PI;
				P.RadFactor = P.Kind == 0 ? DebRng.FRandRange(1.10f, 1.95f) : (P.Kind == 1 ? DebRng.FRandRange(1.25f, 2.30f) : DebRng.FRandRange(1.30f, 2.90f));
				P.SpinAxis = FVector(DebRng.FRandRange(-1.f, 1.f), DebRng.FRandRange(-1.f, 1.f), DebRng.FRandRange(-0.5f, 0.5f)).GetSafeNormal();
				if (P.SpinAxis.IsNearlyZero()) P.SpinAxis = FVector::UpVector;
			}
		}

		// ── 实例变换：半径 = Rw(Tp)×RadFactor×轻微呼吸；高度 = 基高 + Tp×H + 附加偏移（草丛上下浮动 / 石子贴地弹跳）；
		//    世界轴弯 TornadoAxisAt(Tp) 与漏斗共用，所以卷起物与漏斗同轴倾斜 ──
		const float Tc = FMath::Clamp(P.Tp, 0.f, 1.f);
		const float Rw = R0 * (0.34f + 0.90f * FMath::Pow(Tc, 0.58f) + 0.8f * FMath::Pow(Tc, 6.f));
		const float Rad = Rw * P.RadFactor * (1.f + 0.055f * FMath::Sin(T * 1.7f + P.Seed * 37.f));
		float Lean, Sway; TornadoAxisAt(Tc, Lean, Sway);
		float ZOff = P.Tp * H;
		if (P.Kind == 2)
		{
			// 石子：贴地弹跳（|sin| 抛物线近似），风力越大跳得越高越急
			ZOff += FMath::Max(8.f, 0.35f * P.HopAmp) + FMath::Abs(FMath::Sin(P.Hop)) * P.HopAmp * (0.35f + 0.65f * WK);
		}
		else
		{
			// 草丛/枯枝：随相位上下飘摆，越高摆幅越大
			ZOff += (60.f + 110.f * P.Seed) * FMath::Sin(P.Phase * 1.7f + P.Seed * 29.f + Tc * 9.f) * (0.4f + 0.8f * Tc) * (0.5f + 0.5f * WK);
		}
		const FVector Pos(TornadoXY.X + Lean + FMath::Cos(P.Phase) * Rad, TornadoXY.Y + Sway + FMath::Sin(P.Phase) * Rad, TornadoBaseZ + ZOff);
		const float S = P.Size * Act;
		TwDebrisXf[M][I - M * DebrisPerKind] = FTransform(P.Spin, Pos, FVector(S));
	}
}