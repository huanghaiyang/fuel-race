// ============================================================================
// 文件：FuelSinaiRouteMarkers.cpp
// 所属模块：西奈地图（P28/P29 路边枯枝红丝带路线标记 + 强化布料模拟）
// 文件职责：
//   P28 需求“沿途可以每隔一段距离，用枯树枝加红色丝带进行标记放到路边，需要强化实现布料模拟”的实现：
//   1. BuildRouteMarkers(EvIdx)：为指定西奈赛事沿路线布置枯枝 + 红丝带标记：
//      - 每个赛段约每 92..132m（平均约 110m）放置一根，左右交替，位于路面边缘外 1.6..3.4m（随机前后 ±14m 抖动）；
//        最少距赛段两端 26m；枯枝使用 PolyForge 枯树网格 SM_FH_DeadQuiverTrunk，保持原始 FBX 尺寸不再放大 5 倍，
//        仅缩放 0.84..1.71 倍（P29：标记杆属于有意的路标，不参与散布物 5 倍封顶），随机三轴倾斜 ±13° 与随机偏航，
//        底部下沉 9cm×缩放 防浮空；全部枯枝用一个共享的 HISM（MarkerStickISM，由 CreateFHScatterComponent 创建、
//        视距 80 万 cm、投影、每个赛事重建）；丝带打结点取网格包围盒顶部 90% 高度处（PinLocal），随实例变换得到世界坐标 Pins；
//      - 丝带为 13×88cm 的布条（3×13 顶点，RibNX=2、RibNY=12），全部丝带共用一张 ProceduralMesh：仅在顶行中点一个顶点打结固定
//        （PinLi = RibNX/2）→ 自由飘带，随时间阵风飘动/卷曲；初始姿态向下悬挂并被确定性的初始风推向一侧，结扣处宽度收窄
//        35%→100% 展开（WidthT），带 2.4cm×Ty 的蛇形偏移与 D0 方向 30% 的预弯；材质 M_RibbonCloth（缺失回退 M_FlagCloth），
//        Tint 信号红 (0.72,0.035,0.025)；写网格段并打印 [FR-RIBBON] 日志。
//   2. UpdateRouteMarkers(Dt)：每帧推进红丝带布料——复用 P3 布料模型（四边形法向二次阻力 + 表面摩擦、约 120Hz 子步、
//      约束松弛）但调得更轻更飘：KA 5.2e-3（2.3 倍）、KT 0.0060、气动上限 5200cm/s²、阻尼 0.22、空间阵风噪声更强更快
//      （G1 频率 5.3/9.7、G2 频率 7.9）、弯曲刚度仅 0.06（丝滑波纹）；只模拟距相机 180m 内（RibPinRadiusCm）的丝带，
//      最多 48 条（RibMaxActive），每 0.3s 重新筛选一次（RibbonActiveTimer）；远处丝带保持最后姿态；
//      约束松弛 5 轮（结构横向 0.95、纵向 1.0、剪切 0.75、弯曲纵向 0.06、横向 0.30），每轮后把打结顶点钉回枝尖 Pin；
//      子步结束后由中心差分求每条丝带的法线与切线，最后一次性 UpdateMeshSection 写回整张网格。
// ============================================================================

// P28 (user: "沿途可以每隔一段距离，用枯树枝加红色丝带进行标记放到路边，需要强化实现布料模拟"):
// dead-branch roadside route markers with a Verlet-simulated red cloth ribbon tied to the tip of every branch.
//   * every Sinai stage gets a marker roughly every 110 m, alternating sides, 1.6-3.4 m outside the carriageway edge
//   * the branch is the PolyForge dead-trunk mesh (SM_FH_DeadQuiverTrunk, authored FBX size, never scaled > 1)
//   * the ribbon is a 13 x 88 cm strip (3 x 13 grid) pinned at ONE top-centre vertex -> a free streamer that
//     flutters / coils with travelling gusts.  It reuses the P3 cloth model (quadratic face-normal drag + surface
//     friction, Verlet substeps ~120 Hz, 5 relaxation passes) but is tuned LIGHTER than the rally flags:
//     stronger drag, higher bend compliance and a pinched single-point hoist, so it snaps and ripples like silk.
//   * only ribbons within 130 m of the camera are simulated (max 48); the rest keep their last pose.
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"

namespace
{
	// ── 丝带尺寸常量：宽 13cm、长 88cm（段宽/段高由 RibNX/RibNY 均分）；只模拟距相机 180m 内、最多 48 条丝带 ──
	constexpr float RibW = 13.f;            // ribbon width (cm)
	constexpr float RibL = 88.f;            // ribbon length (cm)
	constexpr float RibSegW = RibW / AFuelSinaiMap::RibNX;
	constexpr float RibSegH = RibL / AFuelSinaiMap::RibNY;
	constexpr float RibPinRadiusCm = 18000.f; // simulate ribbons within 180 m of the camera
	constexpr int32 RibMaxActive = 48;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildRouteMarkers
// 作用：为西奈赛事 EvIdx 重建路边枯枝红丝带标记（切换赛事/显示路线时由 BuildRoadForEvent 调用），实现细节见文件头注释。
// 流程：清空网格与全部丝带数组 → 加载枯树网格 SM_FH_DeadQuiverTrunk 并计算打结点本地坐标 PinLocal（包围盒顶 90% 高度）→
//   懒创建 MarkerStickISM（CreateFHScatterComponent：1 套贴图、非植被、视距 800m、投影）→ 用采样器沿每个赛段从 26m 起
//   以随机 92..132m 间隔布点（左右交替、路缘外 1.6..3.4m、段内位置 ±14m 抖动、缩放 0.84..1.71、随机三轴倾斜 ±13°
//   与随机偏航、底部下沉 9cm×缩放）→ 写入 HISM 实例并记录打结点世界坐标 Pins → 初始化 3×13 网格的丝带布料数据与三角形
//   （三角形 (A,B,C)(B,D,C)）→ 写入网格段并套 M_RibbonCloth（回退 M_FlagCloth）信号红 MID → 打印 [FR-RIBBON] 日志。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildRouteMarkers(int32 EvIdx)
{
	if (!RibbonMesh) return;
	RibbonMesh->ClearAllMeshSections();
	RibbonCount = 0;
	RibbonPos.Reset(); RibbonPrev.Reset(); RibbonPin.Reset(); RibbonPhase.Reset(); RibbonWindDir.Reset();
	RibbonNormals.Reset(); RibbonUVs.Reset(); RibbonColors.Reset(); RibbonTangents.Reset(); RibbonActive.Reset();
	// ── 重置丝带状态与激活计时（强制下一帧重新筛选近处丝带）──
	RibbonActiveTimer = -1.f;

	// dead-trunk marker sticks (one pooled HISM, shared by all stages; rebuilt per event like the ruts)
	// ── 枯树枝网格 SM_FH_DeadQuiverTrunk；PinLocal = 包围盒原点 + 0.90×Z 半高（枝尖附近作为丝带打结点）──
	UStaticMesh* StickMesh = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(TEXT("SM_FH_DeadQuiverTrunk")));
	if (!StickMesh) return;
	FVector PinLocal(0.f, 0.f, 170.f);
	{
		const FBoxSphereBounds B = StickMesh->GetBounds();
		PinLocal = FVector(B.Origin.X, B.Origin.Y, B.Origin.Z + B.BoxExtent.Z * 0.90f);
	}
	if (!MarkerStickISM)
	{
		// ── 懒创建共享枯枝 HISM（CreateFHScatterComponent：1 套贴图、非植被、视距 800m、投影）──
		MarkerStickISM = CreateFHScatterComponent(TEXT("SM_FH_DeadQuiverTrunk"), 1, false, 80000.f, true);
	}
	if (!MarkerStickISM) return;
	MarkerStickISM->ClearInstances();

	TArray<FTransform> Sticks;
	TArray<FVector> Pins;
	// ── 确定性种子 6180+EvIdx×131；非西奈赛事回退 Event 0 ──
	FRandomStream Rng(6180 + EvIdx * 131);
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	{
		FFuelSinaiRouteSampler RS;
		RS.Init(EvIdx);
		for (int32 Stage = 0; Stage < RS.NumStages; ++Stage)
		{
			const float Len = RS.StageLen(Stage);
			if (Len < 80.f) continue;
			const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)) * 0.01f;
			float At = 26.f;
			int32 Idx = 0;
			while (At < Len - 26.f)
			{
				// ── 左右交替；横向位置 = 路面半宽 + 1.6..3.4m（路缘外）；段内里程 ±14m 抖动 ──
				const float Side = (Idx & 1) ? 1.f : -1.f;
				FVector Dir;
				// ── 标记距路面的横向距离 = 路半宽 + 1.6..3.4m ──
				const float LatM = Hwm + Rng.FRandRange(1.6f, 3.4f);
				const FVector P = RS.PosAt(Stage, At + Rng.FRandRange(-14.f, 14.f), &Dir, Side * LatM);
				// P29: route-marker poles are deliberate roadside signs — they keep a modest 0.84..1.71 scale (do NOT get
				// the 5x scatter-object cap; a 10 m pole with a 0.88 m ribbon would be absurd); the pin rides the transform.
				// ── P29 缩放 0.84..1.71（不参与散布物 5 倍放大：10m 长的杆配 0.88m 丝带会很荒谬）；随机倾斜 ±13° 与随机偏航，底部下沉 9cm×缩放 ──
				const float Sc = Rng.FRandRange(0.84f, 1.7099759f);
				const FRotator Rot(Rng.FRandRange(-13.f, 13.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-13.f, 13.f));
				const FTransform T(Rot, FVector(P.X, P.Y, P.Z - 9.f * Sc), FVector(Sc));
				Sticks.Add(T);
				Pins.Add(T.TransformPosition(PinLocal));
				// ── 间距 92..132m（平均约 110m）──
				At += Rng.FRandRange(92.f, 132.f);
				++Idx;
			}
		}
	}
	if (Sticks.Num() == 0) return;
	MarkerStickISM->AddInstances(Sticks, false, true, false);

	// ---- ribbon grid -----------------------------------------------------------------------------------------
	const int32 RowV = RibNX + 1;
	RibbonCount = Sticks.Num();
	const int32 Total = RibbonCount * RibVerts;
	RibbonPos.SetNumZeroed(Total);
	RibbonPrev.SetNumZeroed(Total);
	RibbonPin.SetNumZeroed(RibbonCount);
	RibbonPhase.SetNumZeroed(RibbonCount);
	RibbonWindDir.Init(FVector(0.85f, 0.53f, 0.f), RibbonCount);
	RibbonNormals.Init(FVector::UpVector, Total);
	RibbonUVs.SetNumZeroed(Total);
	RibbonColors.Init(FLinearColor::White, Total);
	RibbonTangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), Total);
	RibbonActive.SetNumZeroed(RibbonCount);
	for (int32 F = 0; F < RibbonCount; ++F)
	{
		const FVector Pin = Pins[F];
		RibbonPin[F] = Pin;
		RibbonPhase[F] = FMath::Frac(F * 0.6180339f) * 6.28f;
		// initial pose: hanging down, pushed sideways by a deterministic breeze so the first frame already has flow
		const float A0 = 0.9f + 0.5f * FMath::Sin(F * 1.37f);
		const FVector D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
		const FVector Side0(-D0.Y, D0.X, 0.f);
		RibbonWindDir[F] = D0;
		for (int32 J = 0; J <= RibNY; ++J)
		{
			const float Ty = (float)J / (float)RibNY;
			for (int32 I = 0; I <= RibNX; ++I)
			{
				const int32 K = F * RibVerts + J * RowV + I;
				const float Sx = (float)I / (float)RibNX - 0.5f;
				// pinched scale: the strip is narrow at the knot (t=0) and fans out to full width below
				// ── 结扣收窄：丝带在打结处 (Ty=0) 宽 35%，往下 1/3.5 长度内展开到 100% 宽度 ──
				const float WidthT = 0.35f + 0.65f * FMath::Min(1.f, Ty * 3.5f);
				const FVector P = Pin + Side0 * (Sx * RibW * WidthT) + FVector(0.f, 0.f, -Ty * RibL)
					+ D0 * (Ty * Ty * RibL * 0.30f) + Side0 * (FMath::Sin(Ty * 5.2f + F * 0.9f) * 2.4f * Ty);
				RibbonPos[K] = P;
				RibbonPrev[K] = P;
				RibbonUVs[K] = FVector2D((float)I / (float)RibNX, Ty);
			}
		}
	}
	// ── P96c：全部丝带（~534 条 × 39 顶点 ≈ 2.1 万顶点）原来同在一个 Section 0，只要近处有任一激活丝带就整段 UpdateMeshSection，
	//    渲染线程每帧重建 2 万顶点（FProcMeshSectionUpdate 的另一半开销）。改为每 32 条丝带一个 Section（1248 顶点），
	//    每帧只上传含激活丝带的 Section（近处 ≤48 条 → 通常 1~3 个 Section）──
	const int32 GroupRib = 32;
	RibbonSections = FMath::Max(1, (RibbonCount + GroupRib - 1) / GroupRib);
	for (int32 Sect = 0; Sect < RibbonSections; ++Sect)
	{
		const int32 F0 = Sect * GroupRib;
		const int32 CountR = FMath::Min(GroupRib, RibbonCount - F0);
		const int32 Base0 = F0 * RibVerts;
		const int32 SecVerts = CountR * RibVerts;
		TArray<int32> Tris; Tris.Reserve(CountR * RibNX * RibNY * 6);
		for (int32 Fr = 0; Fr < CountR; ++Fr)
		{
			const int32 B0 = Fr * RibVerts;
			for (int32 J = 0; J < RibNY; ++J)
			{
				for (int32 I = 0; I < RibNX; ++I)
				{
					const int32 A = B0 + J * RowV + I, B = A + 1, C = A + RowV, Dd = C + 1;
					Tris.Add(A); Tris.Add(B); Tris.Add(C); Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
				}
			}
		}
		TArray<FVector> SP(RibbonPos.GetData() + Base0, SecVerts);
		TArray<FVector> SN(RibbonNormals.GetData() + Base0, SecVerts);
		TArray<FVector2D> SUV(RibbonUVs.GetData() + Base0, SecVerts);
		TArray<FLinearColor> SC(RibbonColors.GetData() + Base0, SecVerts);
		TArray<FProcMeshTangent> ST(RibbonTangents.GetData() + Base0, SecVerts);
		RibbonMesh->CreateMeshSection_LinearColor(Sect, SP, Tris, SN, SUV, SC, ST, false, false);
	}
	// ── 丝带母材质 M_RibbonCloth，缺失回退 M_FlagCloth；每个 Section 共用同一 MID ──
	UMaterialInterface* RibMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RibbonCloth.M_RibbonCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RibMat) RibMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FlagCloth.M_FlagCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (RibMat)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RibMat, this);
		// ── 信号红 Tint，记录到 MapMIDs 防止被 GC ──
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.72f, 0.035f, 0.025f, 1.f)); // signal red
		for (int32 Sect = 0; Sect < RibbonSections; ++Sect) RibbonMesh->SetMaterial(Sect, MID);
		MapMIDs.Add(MID);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-RIBBON] route markers=%d (ribbons %dx%d, pinned single-point silk, sections=%d)"), RibbonCount, RibNX + 1, RibNY + 1, RibbonSections);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateRouteMarkers
// 作用：每帧推进路边红丝带布料（P28/P29 强化布料模拟，完整参数见文件头注释）。
// 流程：1) 每 0.30s 重新筛选距相机 180m 内的丝带（RibbonActive，无相机时全部激活）；
//   2) 风源同布料旗帜（真实风场 >80cm/s，否则 430cm/s×阵风的微风）；
//   3) 轻质丝带参数：KA=5.2e-3、KT=0.0060、重力 980、气动上限 5200、子步约 1/120s（最多 4）、阻尼 0.22；
//   4) 对每条激活丝带（上限 48 条）：平滑平均风向；每个子步：AccBuf 初始化为重力 → 对 2×12 个四边形计算面法线、
//      质点平均速度、相对风速、强阵风噪声 G1（含 0.34 与 0.20 两组不同频率）与垂直湍流 G2 → 法向压差 + 切向摩擦累加到
//      四顶点 → Verlet 积分（仅打结顶点 PinLi 固定）→ 5 轮约束松弛（横向 0.95 / 纵向 1.0 / 两条对角线剪切 0.75 /
//      纵向隔点弯曲 0.06（很弱 → 丝滑飘动）/ 横向隔点 0.30），每轮后把打结顶点钉回枝尖 Pin；同步打结顶点 Prev；
//   5) 子步结束后中心差分求每条丝带的法线与切线；有激活丝带时一次性 UpdateMeshSection 写回整张网格。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateRouteMarkers(float Dt)
{
	if (!RibbonMesh || RibbonCount <= 0 || Dt <= 0.f) return;
	const int32 RowV = RibNX + 1;
	// ── 打结顶点：顶行中点（唯一固定点，其余全自由 → 像丝巾一样抽动卷曲）──
	const int32 PinLi = RibNX / 2; // top row centre vertex = the knot on the branch tip
	const float T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	// ---- pick the ribbons near the camera (re-evaluated 3x per second) -----------------------------------------
	RibbonActiveTimer -= Dt;
	// ── 每 0.30s 重新筛选一次：距相机水平 180m 内（或没有相机时全部）的丝带才参与模拟 ──
	if (RibbonActiveTimer <= 0.f)
	{
		RibbonActiveTimer = 0.30f;
		FVector Cam = FVector::ZeroVector;
		bool bHaveCam = false;
		if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			Cam = PCM->GetCameraLocation(); bHaveCam = true;
		}
		for (int32 F = 0; F < RibbonCount; ++F)
		{
			const FVector D = RibbonPin[F] - Cam;
			const float D2 = (float)(D.X * D.X + D.Y * D.Y);
			// ── 激活判定：无相机全部激活，否则水平距离² < 180m² ──
			RibbonActive[F] = (!bHaveCam || D2 < RibPinRadiusCm * RibPinRadiusCm) ? 1 : 0;
		}
	}

	// ---- wind (same source as the cloth flags: storm wind if present, otherwise the ambient desert breeze) ----
	FVector Wind = Host ? Host->GetWindVectorCm() : FVector::ZeroVector;
	Wind.Z = 0.f;
	float WSpd = Wind.Size();
	const float Gust = 1.f + 0.35f * FMath::Sin(T * 0.63f) + 0.22f * FMath::Sin(T * 1.71f + 1.7f);
	const float BreezeAng = 0.9f + 0.22f * FMath::Sin(T * 0.13f);
	const FVector BreezeDir(FMath::Cos(BreezeAng), FMath::Sin(BreezeAng), 0.f);
	const FVector WindBase = WSpd > 80.f ? FVector(Wind.X, Wind.Y, 0.f) : BreezeDir * (430.f * Gust);
	WSpd = WindBase.Size();

	// lighter cloth: 2.3x higher quadratic drag, higher surface friction, lower bend stiffness, stronger gusts
	// ── 轻质丝带气动参数：KA 5.2e-3（布料旗帜的 2.3 倍）、KT 0.0060、气动上限 5200cm/s²、阻尼 0.22/s ──
	const float KA = 5.2e-3f;
	const float KT = 0.0060f;
	const float Gravity = 980.f;
	const float AMax = 5200.f;
	// travelling gust field over the route: ribbons 40-60 m apart get different instantaneous wind -> wave-like motion
	const float Diag = FMath::Sqrt(RibSegW * RibSegW + RibSegH * RibSegH);
	// ── 固定约 1/120s 子步（每帧最多 4 步）──
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.0085f), 1, 4);
	const float H = FMath::Min(Dt, 0.034f) / static_cast<float>(Sub);
	const float H2 = H * H;
	const float Damp = FMath::Clamp(1.f - 0.22f * H, 0.955f, 0.999f);
	const FVector Up(0.f, 0.f, 1.f);

	int32 ActiveTotal = 0;
	uint32 RibbonDirtyMask = 0;   // P96c：本帧被模拟的丝带所属 Section 位掩码
	for (int32 F = 0; F < RibbonCount; ++F)
	{
		// ── 跳过远处丝带（保持最后姿态）；激活数超过 48 条时停止 ──
		if (!RibbonActive[F]) continue;
		if (ActiveTotal >= RibMaxActive) break;
		++ActiveTotal;
		if (F / 32 < 32) RibbonDirtyMask |= (1u << (F / 32));
		const int32 B0 = F * RibVerts;
		const float Ph = RibbonPhase[F];
		const FVector Pin = RibbonPin[F];
		RibbonWindDir[F] = FMath::Lerp(RibbonWindDir[F], WindBase.GetSafeNormal(), FMath::Clamp(Dt * 2.4f, 0.f, 1.f)).GetSafeNormal();

		for (int32 S = 0; S < Sub; ++S)
		{
			const float Ts = T - Dt + (S + 1) * H;
			FVector AccBuf[RibVerts];
			for (int32 K = 0; K < RibVerts; ++K) AccBuf[K] = FVector(0.f, 0.f, -Gravity);
			// ---- aerodynamic force per quad (ribbon = 2 x 12 quads) ----
			for (int32 J = 0; J < RibNY; ++J)
			{
				for (int32 I = 0; I < RibNX; ++I)
				{
					const int32 A = B0 + J * RowV + I, B = A + 1, Cc = A + RowV, Dd = Cc + 1;
					const FVector& PA = RibbonPos[A]; const FVector& PB = RibbonPos[B];
					const FVector& PC = RibbonPos[Cc]; const FVector& PD = RibbonPos[Dd];
					FVector Nrm = FVector::CrossProduct(PC - PA, PB - PA);
					const float A2 = Nrm.Size();
					if (A2 < 1e-4f) continue;
					Nrm /= A2;
					const FVector Cen = (PA + PB + PC + PD) * 0.25f;
					const FVector Vel = ((PA - RibbonPrev[A]) + (PB - RibbonPrev[B]) + (PC - RibbonPrev[Cc]) + (PD - RibbonPrev[Dd])) * (0.25f / H);
					// ── 更强的阵风场：丝带间隔 40-60m 感受到不同瞬时风 → 整条路线呈波浪式摆动；G1 水平阵风噪声、G2 垂直湍流 ──
					const float G1 = 0.34f * FMath::Sin(Cen.X * 0.0047f + Cen.Y * 0.0039f + Ts * 5.3f + Ph)
						+ 0.20f * FMath::Sin(Cen.Y * 0.0121f - Cen.X * 0.0107f - Ts * 9.7f + Ph * 2.3f);
					const float G2 = 0.18f * FMath::Sin(Cen.X * 0.0083f + Cen.Z * 0.0113f + Ts * 7.9f + Ph * 1.7f);
					const FVector WLocal = WindBase * (1.f + G1) + Up * (WSpd * G2);
					const FVector VRel = WLocal - Vel;
					const float Vn = FVector::DotProduct(VRel, Nrm);
					FVector Aero = Nrm * (KA * FMath::Abs(Vn) * Vn) + (VRel - Nrm * Vn) * KT;
					if (Aero.SizeSquared() > AMax * AMax) Aero = Aero.GetSafeNormal() * AMax;
					AccBuf[A - B0] += Aero; AccBuf[B - B0] += Aero; AccBuf[Cc - B0] += Aero; AccBuf[Dd - B0] += Aero;
				}
			}
			// ---- Verlet integration (single knotted vertex stays pinned) ----
			for (int32 K = 0; K < RibVerts; ++K)
			{
				// ── Verlet 积分：仅打结顶点 PinLi 保持固定，其余顶点 P += Vel×Damp + Acc×H² ──
				if (K == PinLi) continue;
				FVector& P = RibbonPos[B0 + K];
				const FVector Vel = (P - RibbonPrev[B0 + K]) * Damp;
				const FVector NewP = P + Vel + AccBuf[K] * H2;
				RibbonPrev[B0 + K] = P;
				P = NewP;
			}
			// ---- relaxation: structural + shear + bend (pinched hoist: only the knot is fixed) ----
			// ── 约束松弛 5 轮（打结收束：只有打结顶点被固定）──
			for (int32 It = 0; It < 5; ++It)
			{
				auto Satisfy = [&](int32 La, int32 Lb, float Rest, float Stiff)
				{
					const bool Pa = (La == PinLi), Pb = (Lb == PinLi);
					if (Pa && Pb) return;
					FVector& Va = RibbonPos[B0 + La]; FVector& Vb = RibbonPos[B0 + Lb];
					const FVector D = Vb - Va;
					const float L = D.Size();
					if (L < 1e-4f) return;
					const FVector Corr = D * ((L - Rest) / L * Stiff);
					if (Pa) { Vb -= Corr; }
					else if (Pb) { Va += Corr; }
					else { Vb -= Corr * 0.5f; Va += Corr * 0.5f; }
				};
				for (int32 J = 0; J <= RibNY; ++J)
				{
					for (int32 I = 0; I <= RibNX; ++I)
					{
						const int32 A = J * RowV + I;
						if (I < RibNX) Satisfy(A, A + 1, RibSegW, 0.95f);
						if (J < RibNY) Satisfy(A, A + RowV, RibSegH, 1.0f);
						if (I < RibNX && J < RibNY)
						{
							Satisfy(A, A + RowV + 1, Diag, 0.75f);
							Satisfy(A + 1, A + RowV, Diag, 0.75f);
						}
						// ── 纵向隔点弯曲刚度仅 0.06（很弱）→ 丝滑飘动的波纹；横向隔点 0.30 ──
						if (J + 2 <= RibNY) Satisfy(A, A + 2 * RowV, RibSegH * 2.f, 0.06f); // weak bend -> silky ripple
						if (I + 2 <= RibNX) Satisfy(A, A + 2, RibSegW * 2.f, 0.30f);
					}
				}
				// ── 每轮松弛后把打结顶点钉回枯枝枝尖 ──
				RibbonPos[B0 + PinLi] = Pin; // knot on the branch tip
			}
			RibbonPrev[B0 + PinLi] = RibbonPos[B0 + PinLi];
		}

		// ---- normals / tangents for this ribbon ----
		for (int32 J = 0; J <= RibNY; ++J)
		{
			for (int32 I = 0; I <= RibNX; ++I)
			{
				const int32 K = B0 + J * RowV + I;
				const int32 Ir = B0 + J * RowV + FMath::Min(I + 1, RibNX);
				const int32 Il = B0 + J * RowV + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, RibNY) * RowV + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * RowV + I;
				const FVector Tx = RibbonPos[Ir] - RibbonPos[Il];
				const FVector Ty = RibbonPos[Ju] - RibbonPos[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector::UpVector;
				RibbonNormals[K] = N;
				RibbonTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}
	// ── P96c：只把本帧有丝带被模拟的 Section 写回网格（通常 1~3 个 Section，每个 ≤1248 顶点；旧版每帧整段 2 万顶点）──
	if (RibbonDirtyMask)
	{
		const int32 GroupRib = 32;
		for (int32 Sect = 0; Sect < RibbonSections; ++Sect)
		{
			if ((RibbonDirtyMask & (1u << Sect)) == 0) continue;
			const int32 F0 = Sect * GroupRib;
			const int32 CountR = FMath::Min(GroupRib, RibbonCount - F0);
			if (CountR <= 0) continue;
			const int32 Base0 = F0 * RibVerts;
			const int32 SecVerts = CountR * RibVerts;
			TArray<FVector> SP(RibbonPos.GetData() + Base0, SecVerts);
			TArray<FVector> SN(RibbonNormals.GetData() + Base0, SecVerts);
			TArray<FVector2D> SUV(RibbonUVs.GetData() + Base0, SecVerts);
			TArray<FLinearColor> SC(RibbonColors.GetData() + Base0, SecVerts);
			TArray<FProcMeshTangent> ST(RibbonTangents.GetData() + Base0, SecVerts);
			RibbonMesh->UpdateMeshSection_LinearColor(Sect, SP, SN, SUV, SC, ST, false);
		}
	}
}