// ============================================================================
// 文件：FuelSinaiRutDeform.cpp
// 所属模块：西奈地图（P68-6 真实地形修改车辙 — 可变形地表高度场 + 局部高分辨率地表网格）
// 文件职责：
//   实现“车轮压过 → 地形真的被压出轮沟/挤出沙唇”的几何级车辙（不是贴图，也不是屏幕/材质假象）：
//   1) 高度偏移场 RutDeltaCm：世界空间稀疏网格（0.5m 单元），键 = (ix<<32)|iy，值 = 相对原地表的高度偏移（cm，负=沟底 / 正=沙唇）；
//      UpdateRutDeform 每帧取玩家四轮接地点，沿“上一帧 → 当前帧”线段在横断面方向写入轮沟（余弦槽，-D）+ 两侧沙唇（高斯脊，+0.42D），
//      D 由赛段地表软硬（软沙 1.0 / 泥 0.9 / 砾石 0.45 / 盐壳 0.12 / 沥青 0）与打滑量决定；反复碾压逐渐加深并饱和（最大 -2.2cm 谷 / +2.2cm 唇）；
//   2) 局部地表网格 RutDeformMesh（ProceduralMesh，0.5m 格 × 113×113 顶点 ≈ 56m×56m 窗口，跟随车辆前方偏置并栅格对齐）：
//      RebuildRutPatch 按 地形真实高度 + 高度偏移场（双线性插值）重建每个顶点 —— 沟底顶点真实下沉、沙唇顶点真实隆起，
//      法线由高度场中心差分重算（真实光照阴影）；顶点 Alpha = |偏移| 羽化（M_SinaiGroundBlend 半透明逐像素光照），
//      只在有车辙的地方显示变形地表，其余像素完全透明露出原地形；材质贴图用 P68-4 新沙地 T_PH_DuneSand 混合贴图，
//      Tint 按当前位置 FFuelTerrain::ColorAt 与贴图线性均值反算，使压实沙面颜色贴近周围地表。
//   3) 性能：只在车辆移动产生新车辙或窗口重定位时重建（节流 14Hz）；113×113 顶点重建约 1–2ms，不产生每帧 GC 分配。
// ============================================================================

#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"
#include "Async/ParallelFor.h"

namespace
{
	// 0.5 m 高度场单元 / 113×113 顶点局部地表网格（56 m × 56 m）
	constexpr float RD_CellCm = 50.f;
	constexpr int32 RD_N = 113;
	constexpr int32 RD_HalfIdx = RD_N / 2;
	constexpr float RD_HalfExtentCm = RD_HalfIdx * RD_CellCm;
	// 沙面基准抬高（cm）：保证沟底顶点仍高于原地形网格，避免被地形挡住；相对隆起总落差 4.4cm 足以在日照下读出凹陷
	constexpr float RD_DatumCm = 2.6f;
	constexpr float RD_MaxGrooveCm = 2.2f;
	constexpr float RD_MaxLipCm = 2.2f;
	constexpr int32 RD_MaxCells = 24000; // ≈ 600m 车辙（1m 车辙约占 40 个单元）

	FORCEINLINE uint64 RdKey(int32 IX, int32 IY)
	{
		return (static_cast<uint64>(static_cast<uint32>(IX)) << 32) | static_cast<uint32>(IY);
	}

	// 读取高度偏移（cm）：对 4 个相邻单元中心做双线性插值
	float RdSample(const TMap<uint64, float>& F, float XCm, float YCm)
	{
		const float FX = XCm / RD_CellCm - 0.5f;
		const float FY = YCm / RD_CellCm - 0.5f;
		const int32 IX0 = FMath::FloorToInt(FX), IY0 = FMath::FloorToInt(FY);
		const float TX = FX - IX0, TY = FY - IY0;
		const float* V00 = F.Find(RdKey(IX0, IY0));
		const float* V10 = F.Find(RdKey(IX0 + 1, IY0));
		const float* V01 = F.Find(RdKey(IX0, IY0 + 1));
		const float* V11 = F.Find(RdKey(IX0 + 1, IY0 + 1));
		if (!V00 && !V10 && !V01 && !V11) return 0.f;
		const float A = V00 ? *V00 : 0.f, B = V10 ? *V10 : 0.f, C = V01 ? *V01 : 0.f, D = V11 ? *V11 : 0.f;
		return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
	}

	// 赛段地表软硬系数：越软压痕越深（沥青/城市铺装不产生沙地压实车辙，仅保留表面轮胎印）
	float RdSoftnessForStage(int32 Stage)
	{
		static const float S[FuelConst::SinaiStageCount] = { 0.85f, 1.00f, 0.40f, 0.48f, 0.90f, 0.12f, 0.42f, 1.00f, 0.55f, 0.00f };
		return S[FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)];
	}

	// P72-B 冷暖收敛（与车轮沙尘同一规则）：车辙 Tint / FarColor 蓝通道不超过红通道、绿通道不超过红通道×1.06，
	// 避免盐碱/冷色地表叠加 T_PH_DuneSand 贴图后偏蓝偏绿；暖中性变化与整体亮度保留。
	constexpr float kRutDefGreenCap = 1.06f;
	inline FLinearColor RutDeformNeutralWarm(const FLinearColor& In)
	{
		FLinearColor Out = In;
		Out.B = FMath::Min(Out.B, Out.R);
		Out.G = FMath::Min(Out.G, Out.R * kRutDefGreenCap);
		Out.A = 1.f;
		return Out;
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::InitRutDeform
// 作用：创建/重置可变形地表车辙网格（单一网格段），加载 M_SinaiGroundBlend 母材质并按新沙地贴图建 MID。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::InitRutDeform()
{
	// P70-A 恢复真实地形修改车辙：近景可见面已是 9.77m 细网格（NearTerrainMesh，与 SinaiGridCmImpl 同对角），
	// 叠加网格采样 SinaiMeshHeightCm（补丁内圈返回细高度）+ 2.6cm datum 即精确贴合可见细面，P69 的马赛克亮片根因消除。
	if (!RutDeformMesh) return;
	RutDeltaCm.Reset();
	RutPatchCenter = FVector2D(1e9f, 1e9f);
	bRutDeformDirty = false;
	bRutDeformReady = false;
	RutDeformLastRebuild = -100.0;
	for (int32 W = 0; W < 4; ++W) bRutPrevValid[W] = false;

	// P80：优先使用专用 M_RutDeform（BLEND_Modulate + Unlit，顶点色调制 SceneColor）——不再用半透明受光的
// M_SinaiGroundBlend + T_PH_DuneSand（异色/独立受光/高光=车后亮片根因）；缺失时回退旧材质保证不崩。
	UMaterialInterface* RutMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RutDeform.M_RutDeform"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RutMat) RutMat = GroundBlendMaster;
	if (!GroundBlendMaster) GroundBlendMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGroundBlend.M_SinaiGroundBlend"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RutMat && !GroundBlendMaster) GroundBlendMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	if (!RutMat) RutMat = GroundBlendMaster;
	if (!RutMat) return;

	// 初始空网格（所有顶点重合在原点、透明）——首次 UpdateRutDeform 会自动重定位重建
	TArray<FVector> V; V.SetNumZeroed(RD_N * RD_N);
	TArray<FVector> N; N.Init(FVector::UpVector, RD_N * RD_N);
	TArray<FVector2D> UV; UV.SetNumZeroed(RD_N * RD_N);
	TArray<FLinearColor> C; C.Init(FLinearColor(1, 1, 1, 0), RD_N * RD_N);
	TArray<FProcMeshTangent> T; T.Init(FProcMeshTangent(1, 0, 0), RD_N * RD_N);
	TArray<int32> Tris; Tris.Reserve((RD_N - 1) * (RD_N - 1) * 6);
	for (int32 IY = 0; IY < RD_N - 1; ++IY)
	{
		for (int32 IX = 0; IX < RD_N - 1; ++IX)
		{
			const int32 A = IY * RD_N + IX, B = A + 1, Cc = A + RD_N, Dd = Cc + 1;
			Tris.Add(A); Tris.Add(Cc); Tris.Add(B);
			Tris.Add(B); Tris.Add(Cc); Tris.Add(Dd);
		}
	}
	RutDeformMesh->ClearAllMeshSections();
	RutDeformMesh->CreateMeshSection_LinearColor(0, V, Tris, N, UV, C, T, false, false);
	if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RutMat, this))
	{
		if (RutMat == GroundBlendMaster)
		{
			// 兼容旧回退路径（M_SinaiGroundBlend）：旧参数仅在旧材质上设置
			MID->SetTextureParameterValue(TEXT("Tex"), LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand.T_PH_DuneSand"), nullptr, LOAD_NoWarn | LOAD_Quiet));
			MID->SetScalarParameterValue(TEXT("AlphaStartCm"), 100000.f);
			MID->SetScalarParameterValue(TEXT("AlphaSpanCm"), 1000.f);
			MID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
			MID->SetScalarParameterValue(TEXT("RoughMul"), 1.9f);
			MID->SetScalarParameterValue(TEXT("Specular"), 0.0f);
			MID->SetScalarParameterValue(TEXT("MetalMul"), 0.0f);
		}
		RutDeformMesh->SetMaterial(0, MID);
		RutDeformMID = MID;
	}
	RutDeformMesh->SetVisibility(false);
	bRutDeformReady = true;
	UE_LOG(LogTemp, Display, TEXT("[FR-RUTDEF] init: grid %dx%d cell=%.0fcm span=%.0fm mat=%d"), RD_N, RD_N, RD_CellCm, RD_HalfExtentCm * 2.f * 0.01f, RutDeformMID ? 1 : 0);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::ResetRutDeform
// 作用：清空已写入的车辙高度场（切换赛事 / 重新开始时调用）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::ResetRutDeform()
{
	RutDeltaCm.Reset();
	bRutDeformDirty = true;
	bRutDeformReady = false;
	for (int32 W = 0; W < 4; ++W) bRutPrevValid[W] = false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateRutDeform
// 作用：每帧入口（AFuelSinaiMap::Tick 调用）：写入玩家四轮车辙 → 按需节流重建局部变形地表网格。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateRutDeform(float Dt)
{
	// P70-A：叠加变形网格已随近景细面恢复（见 InitRutDeform 说明）；14Hz 节流不变。
	if (!RutDeformMesh || !Host) return;
	if (!bRutDeformReady || RutPatchCenter.X > 1e8f)
	{
		// 首次初始化 / 重置后：重置高度场（保留已写入数据由 Init 清空）并立即建网格
		InitRutDeform();
		if (!bRutDeformReady) return;
	}
	UWorld* Wld = GetWorld();
	if (!Wld) return;

	AFuelVehicle* Veh = nullptr;
	if (APawn* P = UGameplayStatics::GetPlayerPawn(Wld, 0)) Veh = Cast<AFuelVehicle>(P);
	if (!Veh || Veh->IsAIDriven()) return;
	const FVector CarLoc = Veh->GetActorLocation();
	const double Now = FPlatformTime::Seconds();

	// ── 1) 四轮接地点 → 沿上一帧到当前帧线段写入轮沟与沙唇 ──
	const float SlipK = 1.f + 0.5f * FMath::Clamp(FMath::Abs(Veh->SlipAmount) / 4.f, 0.f, 1.f);
	int32 Sg = 0; float Dcm = 0.f;
	FFuelTerrain::SinaiNearest(CarLoc.X, CarLoc.Y, Sg, Dcm);
	Sg = FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1);
	const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(Sg);
	float Soft = RdSoftnessForStage(Sg);
	if (Dcm > Hw + 100.f) Soft = FMath::Max(Soft, 0.70f); // 路外沙漠软沙也能压出车辙
	for (int32 W = 0; W < 4; ++W)
	{
		const FVector Cur = Veh->GetWheelContactWorld(W);
		if (!bRutPrevValid[W]) { RutPrevWheel[W] = Cur; bRutPrevValid[W] = true; continue; }
		FVector Seg = Cur - RutPrevWheel[W];
		Seg.Z = 0.f;
		const float Len = Seg.Size();
		if (Len < 10.f) continue;
		if (Len > 400.f) { RutPrevWheel[W] = Cur; continue; } // 传送/重置：断开
		const FVector A = RutPrevWheel[W];
		RutPrevWheel[W] = Cur;
		if (Soft < 0.05f) continue;
		// 沟深（cm）：软沙约 3.4×软度×打滑，夹到 0.4..5.0；饱和上限 RD_MaxGrooveCm
		const float GrooveCm = FMath::Clamp(3.4f * Soft * SlipK, 0.4f, 5.0f);
		const float HalfTire = 11.f;   // 轮胎半宽 cm（22cm 胎面）
		const float LipCenter = HalfTire + 5.f;
		const float LipSigma = 7.5f;
		const FVector Dir = Seg / Len;
		const FVector Perp(-Dir.Y, Dir.X, 0.f);
		// 线段包围盒 + 外扩 75cm 的单元范围
		const float MinX = FMath::Min(A.X, Cur.X) - 80.f, MaxX = FMath::Max(A.X, Cur.X) + 80.f;
		const float MinY = FMath::Min(A.Y, Cur.Y) - 80.f, MaxY = FMath::Max(A.Y, Cur.Y) + 80.f;
		const int32 IX0 = FMath::FloorToInt(MinX / RD_CellCm), IX1 = FMath::FloorToInt(MaxX / RD_CellCm);
		const int32 IY0 = FMath::FloorToInt(MinY / RD_CellCm), IY1 = FMath::FloorToInt(MaxY / RD_CellCm);
		const float AB2 = FMath::Max(1.f, Len * Len);
		for (int32 IY = IY0; IY <= IY1; ++IY)
		{
			for (int32 IX = IX0; IX <= IX1; ++IX)
			{
				const float PX = (IX + 0.5f) * RD_CellCm, PY = (IY + 0.5f) * RD_CellCm;
				const float T = FMath::Clamp(((PX - A.X) * Seg.X + (PY - A.Y) * Seg.Y) / AB2, 0.f, 1.f);
				const float QX = A.X + Seg.X * T, QY = A.Y + Seg.Y * T;
				const float DX = PX - QX, DY = PY - QY;
				const float D = FMath::Abs(DX * Perp.X + DY * Perp.Y);
				if (D > LipCenter + 3.f * LipSigma) continue;
				float Add = 0.f;
				if (D < HalfTire)
				{
					// 余弦轮沟：中心最深，胎肩处回零
					Add -= GrooveCm * 0.5f * (1.f + FMath::Cos(3.1415926f * D / HalfTire));
				}
				// 两侧挤起的沙唇（高斯脊）
				const float L = (D - LipCenter) / LipSigma;
				Add += GrooveCm * 0.42f * FMath::Exp(-L * L);
				if (FMath::Abs(Add) < 0.02f) continue;
				const uint64 Key = RdKey(IX, IY);
				float* Old = RutDeltaCm.Find(Key);
				if (!Old)
				{
					if (RutDeltaCm.Num() >= RD_MaxCells) RutDeltaCm.Reset(); // 上限保护：旧车辙整体回收
					RutDeltaCm.Add(Key, FMath::Clamp(Add, -RD_MaxGrooveCm, RD_MaxLipCm));
				}
				else
				{
					*Old = FMath::Clamp(*Old + Add * (1.f - FMath::Clamp(FMath::Abs(*Old) / RD_MaxGrooveCm, 0.f, 0.85f)), -RD_MaxGrooveCm, RD_MaxLipCm);
				}
			}
		}
		bRutDeformDirty = true;
	}

	// ── 2) 窗口跟随：以车前方 8m 为焦点，偏离 > 10m 才重定位（栅格对齐 0.5m 单元）；有新车辙时段节流重建 ──
	const FVector Fwd = Veh->GetActorForwardVector();
	const FVector2D Focus(CarLoc.X + Fwd.X * 800.f, CarLoc.Y + Fwd.Y * 800.f);
	const bool bNeedRecenter = RutPatchCenter.X > 1e8f || FVector2D::DistSquared(Focus, RutPatchCenter) > FMath::Square(1000.f);
	if (bNeedRecenter)
	{
		RutPatchCenter = FVector2D(FMath::GridSnap(Focus.X, RD_CellCm), FMath::GridSnap(Focus.Y, RD_CellCm));
		bRutDeformDirty = true;
	}
	if (bRutDeformDirty && (bNeedRecenter || Now - RutDeformLastRebuild > 0.14))
	{
		RutDeformLastRebuild = Now;
		bRutDeformDirty = false;
		RebuildRutPatch(Dt);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::RebuildRutPatch
// 作用：按 地形高度 + 车辙高度偏移场 重建 113×113 顶点（位置/法线/UV/顶点色 Alpha），并刷新贴合色 Tint。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::RebuildRutPatch(float Dt)
{
	if (!RutDeformMesh || !bRutDeformReady) return;
	const int32 NV = RD_N * RD_N;
	const float OX = RutPatchCenter.X - RD_HalfExtentCm;
	const float OY = RutPatchCenter.Y - RD_HalfExtentCm;
	// P76-5：复用 scratch 缓冲（保留已有容量，不再每 70ms 分配/释放 7 个 12769 元素数组）
	RutBaseZCm.SetNumUninitialized(NV);
	RutScratchV.SetNumUninitialized(NV);
	RutScratchN.SetNumUninitialized(NV);
	RutScratchUV.SetNumUninitialized(NV);
	RutScratchC.SetNumUninitialized(NV);
	RutScratchT.Init(FProcMeshTangent(1, 0, 0), NV);
	RutScratchZ.SetNumUninitialized(NV);
	TArray<float>& DBase = RutBaseZCm;
	TArray<FVector>& V = RutScratchV;
	TArray<FVector>& N = RutScratchN;
	TArray<FVector2D>& UV = RutScratchUV;
	TArray<FLinearColor>& C = RutScratchC;
	TArray<FProcMeshTangent>& T = RutScratchT;
	TArray<float>& Z = RutScratchZ;
	// ── P96b：把 RutDeltaCm 哈希表按窗口一次性拷入局部稠密网格（(RD_N+1)²，格心对齐 0.5m），
	//    顶点恒在 4 个格心的正中间（TX=TY=0.5），直接用 0.25*(四邻) 取代每顶点 4 次 TMap 查找（原 12769×4=5.1 万次）──
	constexpr int32 DW = RD_N + 1;
	TArray<float>& DeltaDense = RutScratchDelta;
	DeltaDense.SetNumZeroed(DW * DW);
	const int32 CellX0 = FMath::FloorToInt(OX / RD_CellCm - 0.5f);
	const int32 CellY0 = FMath::FloorToInt(OY / RD_CellCm - 0.5f);
	for (const auto& KV : RutDeltaCm)
	{
		const int32 CXc = static_cast<int32>(KV.Key >> 32);
		const int32 CYc = static_cast<int32>(KV.Key & 0xffffffffu);
		const int32 LX = CXc - CellX0, LY = CYc - CellY0;
		if (static_cast<uint32>(LX) < static_cast<uint32>(DW) && static_cast<uint32>(LY) < static_cast<uint32>(DW))
		{
			DeltaDense[LY * DW + LX] = KV.Value;
		}
	}
	// 主线程预热高度场懒加载单例，之后行并行只读采样（与 BuildTerrain / FuelSandboxWind 同一约定）
	FFuelTerrain::SinaiMeshHeightCm(OX, OY);
	// 第一遍（行并行）：每顶点采样一次地形基高 + 局部车辙偏移 → 高度网格 Z
	ParallelFor(RD_N, [&](int32 IY)
	{
		const float Y = OY + IY * RD_CellCm;
		const float* DR0 = &DeltaDense[IY * DW];
		const float* DR1 = &DeltaDense[(IY + 1) * DW];
		for (int32 IX = 0; IX < RD_N; ++IX)
		{
			const int32 I = IY * RD_N + IX;
			const float X = OX + IX * RD_CellCm;
			DBase[I] = FMath::Max(FFuelTerrain::SinaiMeshHeightCm(X, Y), SinaiCoarseMeshZCm(X, Y) + 0.4f);
			const float D = 0.25f * (DR0[IX] + DR0[IX + 1] + DR1[IX] + DR1[IX + 1]);
			Z[I] = DBase[I] + RD_DatumCm + D;
		}
	});
	// 第二遍（行并行）：顶点/法线/UV/顶点色。
	// P96b：基底法线改由已采样的 0.5m 基高网格 ±3 格（±1.5m，≈原 NormalAt 的 ±1.4m 跨度）中心差分求斜率，
	//   省掉每顶点 4 次额外高度场采样（原每重建 12769×6≈7.7 万次高度查询 → 现 1.3 万次，且 16 线程并行）
	ParallelFor(RD_N, [&](int32 IY)
	{
		const int32 IYm = FMath::Max(IY - 3, 0), IYp = FMath::Min(IY + 3, RD_N - 1);
		const float SpanY = FMath::Max(1, IYp - IYm) * RD_CellCm;
		for (int32 IX = 0; IX < RD_N; ++IX)
		{
			const int32 IXm = FMath::Max(IX - 3, 0), IXp = FMath::Min(IX + 3, RD_N - 1);
			const float SpanX = FMath::Max(1, IXp - IXm) * RD_CellCm;
			const int32 I = IY * RD_N + IX;
			const float X = OX + IX * RD_CellCm, Y = OY + IY * RD_CellCm;
			V[I] = FVector(X, Y, Z[I]);
			const float BaseSlopeX = -(DBase[IY * RD_N + IXp] - DBase[IY * RD_N + IXm]) / SpanX;
			const float BaseSlopeY = -(DBase[IYp * RD_N + IX] - DBase[IYm * RD_N + IX]) / SpanY;
			const float DL = Z[IY * RD_N + IXm] - DBase[IY * RD_N + IXm];
			const float DR = Z[IY * RD_N + IXp] - DBase[IY * RD_N + IXp];
			const float DD = Z[IYm * RD_N + IX] - DBase[IYm * RD_N + IX];
			const float DU = Z[IYp * RD_N + IX] - DBase[IYp * RD_N + IX];
			const float DDeltaDx = (DR - DL) / SpanX;
			const float DDeltaDy = (DU - DD) / SpanY;
			N[I] = FVector(BaseSlopeX - DDeltaDx, BaseSlopeY - DDeltaDy, 1.f).GetSafeNormal();
			UV[I] = FVector2D(X / 800.f, Y / 800.f); // 8m 一铺（T_PH_DuneSand 4K 混合沙）
			const float Delta = Z[I] - (DBase[I] + RD_DatumCm);
			const float Mag = FMath::Abs(Delta);
			// P80：M_RutDeform（Modulate+Unlit）使用顶点色调制其背后的真实地面 SceneColor：
			//   Delta<0（轮沟）→ 压暗并略偏暖（压实沙），最深约 ×0.72；Delta>0（沙唇）→ 轻微提亮 ×1.055；
			//   Alpha = |偏移| 0.06..0.5cm 羽化覆盖。颜色 = 地面自身颜色 × 系数 → 不再出现异色亮块/高光闪片。
			// P86：加深压实沟槽的乘性阴影（最深 ×0.60）并增强沙唇亮缘（×1.08），让实时车辙在追尾视角下读得出凹陷深度
			const float GrooveN = FMath::Clamp(-Delta / 2.4f, 0.f, 1.f);
			const float LipN = FMath::Clamp(Delta / 1.6f, 0.f, 1.f);
			const float ModM = 1.f - 0.40f * GrooveN + 0.075f * LipN;
			const float Warm = FMath::Clamp(GrooveN, 0.f, 1.f);
			const FLinearColor ModCol(ModM * (1.f + 0.02f * Warm), ModM * 0.975f, ModM * (0.94f - 0.015f * Warm), 1.f);
			const float A = FMath::Clamp((Mag - 0.04f) / 0.32f, 0.f, 1.f);
			const float AS = A * A * (3.f - 2.f * A);
			C[I] = FLinearColor(ModCol.R, ModCol.G, ModCol.B, AS);
		}
	});
	RutDeformMesh->UpdateMeshSection_LinearColor(0, V, N, UV, C, T, false);

	// 贴合色：按窗口中心的地表色 / 新 T_PH_DuneSand 线性均值（≈0.58,0.46,0.29）反算 Tint，让压实沙面贴近周围地面颜色
	if (RutDeformMID)
	{
		// P72-B：地面反照率先过冷暖收敛（盐碱地 B≥G≥R 的微冷白相剔除），再反算 Tint / FarColor
		const FLinearColor Cc = RutDeformNeutralWarm(FFuelTerrain::ColorAt(RutPatchCenter.X, RutPatchCenter.Y));
		FLinearColor Tint(
			FMath::Clamp(Cc.R / 0.58f, 0.55f, 1.85f),
			FMath::Clamp(Cc.G / 0.46f, 0.55f, 1.85f),
			FMath::Clamp(Cc.B / 0.29f, 0.55f, 1.85f), 1.f);
		// Tint 反算按固定贴图均值（0.58,0.46,0.29），B 通道除数最小易被放大 → 再过一次冷暖收敛压回冷通道
		Tint = RutDeformNeutralWarm(Tint);
		RutDeformMID->SetVectorParameterValue(TEXT("Tint"), Tint);
		RutDeformMID->SetVectorParameterValue(TEXT("FarColor"), FLinearColor(Cc.R, Cc.G, Cc.B, 1.f));
		// P72-B QA 遥测：P76-2 起 5s 节流打印贴合色与 Tint，核对不同地表/时刻下车辙不偏蓝绿
		static float DefColorLogTimer = 0.f;
		DefColorLogTimer += Dt;
		if (DefColorLogTimer >= 5.f)
		{
			DefColorLogTimer = 0.f;
			UE_LOG(LogTemp, Display, TEXT("[FR-RUTCOLOR] rutdef ground=(%.3f,%.3f,%.3f) tint=(%.3f,%.3f,%.3f) far=(%.3f,%.3f,%.3f)"),
				Cc.R, Cc.G, Cc.B, Tint.R, Tint.G, Tint.B, Cc.R, Cc.G, Cc.B);
		}
	}
	RutDeformMesh->SetVisibility(true);
}