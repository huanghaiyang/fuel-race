// ============================================================================
// 文件：FuelSinaiRuts.cpp
// 所属模块：西奈地图（P22/P26 程序化路线印痕）
// 文件职责：
//   BuildRouteRuts(EvIdx)：为指定西奈赛事生成“程序化印痕（ruts）”——横跨每个赛段、交错弯曲的轮胎疤痕，用以在视觉上引导赛车线。
//   - 每个赛事 12 条印痕（P26 由 10 条增至 12 条），全部由确定性随机种子（9100 + EvIdx×37）程序化生成，不依赖手工资产；
//   - 每条印痕在归一化路面坐标中，横向偏移 = CenterN + 3 个不可通约波长的正弦叠加（AmpN 带正负号），因此相邻印痕会互相交错（交错弯曲），
//     没有任何一条是笔直的；
//   - 跨段覆盖不同：偶数号是贯穿路线大部分的长“赛车线”疤痕（首尾随机裁切），奇数号是占全程 16..36% 的随机局部窗口；
//   - 宽度与深浅不一：半宽 0.70..1.50m（全宽 1.4..3.0m，P26 由 0.40..0.90m 加宽）、强度 0.42..0.92（长疤痕 +0.12）、
//     压实后基础色变暗系数 Dark 0.40..0.60；
//   - 顶点贴合渲染地形：max(SinaiMeshHeightCm, SinaiCoarseMeshZCm + 0.4cm) + 0.9cm（P26：由旧的 +2.8..3.6cm 抬高改为仅 +0.9cm，
//     让疤痕读起来是“压进沙里”而不是悬浮的平面）；
//   - 横断面 4 列（P26 由 3 列增加，行距 4.5m，顶点预算不变）：顶点色烘焙横截面明暗——两条轮沟（T=0.28/0.72）最暗、
//     被挤起的沙唇（T=0.06/0.94 及中部 0.50）略亮，边缘按 (1-0.65·(2T-1)^4) 羽化；两端 26m 内 SmoothStep 淡入淡出，并叠加缓慢的强度呼吸；
//   - UV.x = 横断面 T，UV.y = 沿疤痕弧长 / 600cm；切线沿路线方向；三角形绕序与道路带一致（朝上）；
//   - 每条印痕写为一个网格分段并套用 M_RouteRuts 材质（缺失时回退 M_TireTrack），印痕随路线视图显隐、切换赛事时重建。
// ============================================================================

// P22: procedural route ruts (印痕) — wheel scars that weave across every Sinai stage to guide the racing line.
// Roughly 10 ruts per event, all generated procedurally (deterministic seed, no hand-placed assets):
//   * every rut weaves laterally with 3 incommensurate sine octaves in normalised road coordinates, so neighbouring
//     ruts cross each other (交错弯曲) and none of them is ever a straight rule
//   * spans differ (long "racing line" scars vs random partial windows), widths 0.8-1.8 m, strengths 0.26-0.68 (深浅不一)
//   * vertices ride the rendered terrain: max(analytic height, coarse base-mesh plane, ridge-guard stencil) + 3 cm
//   * translucent material M_RouteRuts: twin wheel grooves + compacted bed, soft feathered edges, noise along the scar
// The ruts belong to the route view of the active event (hidden together with the road ribbon, rebuilt on ShowRoute).
#include "FuelSinaiMap.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"

namespace
{
	// ============================================================================
	// 单条印痕的参数定义（归一化路面坐标 + 全程里程）
	//   CenterN 横向基准偏移（-0.5..0.5）; AmpN 摆动幅度（带符号，-0.95..0.95）;
	//   Lam[3]/Ph[3] 三层正弦的波长（900..1700m / 330..640m / 140..260m）与初相;
	//   HalfWCm 疤痕半宽（70..150cm）; Strength 不透明度强度（深浅）;
	//   T0/T1 在全路线上的归一化起止位置; Dark 压实沙地基础色变暗系数（0.40..0.60）
	// ============================================================================
	struct FRutDef
	{
		float CenterN = 0.f;         // normalised lateral offset across the carriageway (-1..1)
		float AmpN = 0.5f;           // normalised weave amplitude (signed)
		float Lam[3] = { 1200.f, 520.f, 190.f }; // weave wavelengths (m)
		float Ph[3] = { 0.f, 0.f, 0.f };
		float HalfWCm = 55.f;        // half width of the scar (cm)
		float Strength = 0.40f;      // opacity scale (深浅)
		float T0 = 0.f, T1 = 1.f;    // normalised start / end along the whole route
		float Dark = 0.72f;          // base-colour darkening of the compacted sand
	};

	// ----------------------------------------------------------------------------
	// 函数：RutWeaveN
	// 作用：计算某条印痕在全程里程 GlobalM（米）处的归一化横向摆动量：
	//   AmpN × (0.62·sin(2π·M/Lam0 + Ph0) + 0.26·sin(2π·M/Lam1 + Ph1) + 0.12·sin(2π·M/Lam2 + Ph2))
	//   三层不可通约波长叠加，保证轨迹自然交错、永不笔直。
	// ----------------------------------------------------------------------------
	FORCEINLINE float RutWeaveN(const FRutDef& D, float GlobalM)
	{
		return D.AmpN * (0.62f * FMath::Sin(6.2831853f * GlobalM / D.Lam[0] + D.Ph[0])
			+ 0.26f * FMath::Sin(6.2831853f * GlobalM / D.Lam[1] + D.Ph[1])
			+ 0.12f * FMath::Sin(6.2831853f * GlobalM / D.Lam[2] + D.Ph[2]));
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildRouteRuts
// 作用：为西奈赛事 EvIdx 生成程序化路线印痕（RutsMesh，每条印痕一个网格分段），实现细节见文件头注释。
// 流程概要：清空旧分段并加载母材质 M_RouteRuts（回退 M_TireTrack）→ 非西奈赛事回退 Event 0 → 用采样器统计各赛段起点/长度/总长
//   （总长 <100m 直接返回）→ 随机种子 9100+EvIdx×37 生成 12 条 FRutDef（偶数为长疤痕、奇数为局部窗口）→ 逐条印痕：
//   对每个与 [S0,S1] 相交 ≥12m 的赛段生成行（4.5m 行距、4 列横断面）：求中心线点/切向/右向、归一化横向位置（含摆动，夹到 ±0.95）、
//   按路面半宽算可摆动余量 MarginM、累计弧长 U、两端 26m 羽化与强度呼吸、4 列顶点（贴地高度、法线、UV、顶点色含轮沟暗化与边缘羽化、
//   切线）→ 三角形 → 写入网格分段并设材质 → 最后打印 [FR-RUTS] 统计日志（赛事/印痕数/分段数/顶点数/三角形数/路线长/材质是否就绪）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildRouteRuts(int32 EvIdx)
{
	// ── 清空旧的印痕分段；加载 M_RouteRuts 母材质（缺失退回 M_TireTrack）；非西奈赛事回退 Event 0 ──
	if (!RutsMesh) return;
	RutsMesh->ClearAllMeshSections();
	if (!RouteRutsMaster)
	{
		RouteRutsMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RouteRuts.M_RouteRuts"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!RouteRutsMaster) RouteRutsMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_TireTrack.M_TireTrack"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	FFuelSinaiRouteSampler RS;
	RS.Init(EvIdx);
	const int32 NumStages = RS.NumStages;
	float StageStart[FuelConst::SinaiStageCount];
	float StageLen[FuelConst::SinaiStageCount];
	float Total = 0.f;
	for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
	{
		StageStart[K] = Total;
		StageLen[K] = K < NumStages ? RS.StageLen(K) : 0.f;
		Total += StageLen[K];
	}
	if (Total < 100.f) return;

	// P26 ("车辙感觉过浅、且悬浮于地面之上、增加车辙数量、加宽路线痕迹"):
	//   * 10 -> 12 ruts per event, half-width 0.40-0.90 m -> 0.70-1.50 m (scar = 1.4-3.0 m wide), darker + more opaque;
	//   * 4 columns across the scar at 4.5 m rows (same vertex budget as the old 3 cols x 3.5 m x 10 ruts) hugging the
	//     exact rendered mesh height (+0.9 cm), so the scar reads as pressed INTO the sand instead of a plane hovering
	//     above it (the old +2.8..3.6 cm analytic-sheet lift is gone).
	// ── 确定性随机种子：同一赛事每次生成完全相同的印痕布局；P26 参数：12 条印痕、4 列横断面 ──
	FRandomStream Rng(9100 + EvIdx * 37);
	const int32 NumRuts = 12;
	const int32 RutCols = 4;
	TArray<FRutDef> Ruts;
	Ruts.SetNum(NumRuts);
	for (int32 R = 0; R < NumRuts; ++R)
	{
		FRutDef& D = Ruts[R];
		D.CenterN = Rng.FRandRange(-0.50f, 0.50f);
		D.AmpN = Rng.FRandRange(0.24f, 0.95f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
		D.Lam[0] = Rng.FRandRange(900.f, 1700.f);
		D.Lam[1] = Rng.FRandRange(330.f, 640.f);
		D.Lam[2] = Rng.FRandRange(140.f, 260.f);
		D.Ph[0] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[1] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[2] = Rng.FRandRange(0.f, 6.2832f);
		// ── P26 参数范围：半宽 0.70..1.50m、强度 0.42..0.78、Dark 0.40..0.60（压实沙色更暗）──
		D.HalfWCm = Rng.FRandRange(70.f, 150.f);
		D.Strength = Rng.FRandRange(0.42f, 0.78f);
		D.Dark = Rng.FRandRange(0.40f, 0.60f);
		// ── 偶数号：长疤痕（覆盖路线大部分，首尾随机裁切，强度 +0.12）；奇数号：占全程 16..36% 的随机局部窗口 ──
		if ((R & 1) == 0)
		{
			// long scar: runs most of the route with a random head / tail trim
			D.T0 = Rng.FRandRange(0.0f, 0.22f);
			D.T1 = Rng.FRandRange(0.80f, 1.0f);
			D.Strength = FMath::Min(0.92f, D.Strength + 0.12f);
		}
		else
		{
			// partial scar: roughly 16-36 % of the route inside a random window
			const float Span = Rng.FRandRange(0.16f, 0.36f);
			D.T0 = Rng.FRandRange(0.0f, 1.f - Span);
			D.T1 = D.T0 + Span;
		}
	}

	int32 Section = 0, TotalVerts = 0, TotalTris = 0;
	for (int32 R = 0; R < NumRuts; ++R)
	{
		const FRutDef& D = Ruts[R];
		const float S0 = D.T0 * Total, S1 = D.T1 * Total;
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris;
		TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		float UAccum = 0.f;
		FVector PrevMid = FVector::ZeroVector;
		bool bHavePrev = false;
		for (int32 Stage = 0; Stage < NumStages; ++Stage)
		{
			const float GS = StageStart[Stage], GL = StageLen[Stage];
			if (GL < 1.f) continue;
			const float A0 = FMath::Max(0.f, S0 - GS), A1 = FMath::Min(GL, S1 - GS);
			if (A1 - A0 < 12.f) continue;
			// ── 行距 4.5m；MarginM = 路面半宽 - 疤痕半宽 - 0.35m（至少 0.2m）：保证摆动的疤痕不超出路面 ──
			const int32 Rows = FMath::Max(2, FMath::CeilToInt((A1 - A0) / 4.5f) + 1);
			const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)) * 0.01f;
			// ── 可摆动横向余量（米）：路面半宽 - 疤痕半宽 - 0.35m 安全边，最小 0.2m ──
			const float MarginM = FMath::Max(0.2f, Hwm - D.HalfWCm * 0.01f - 0.35f);
			const int32 BaseRow = Verts.Num();
			for (int32 I = 0; I < Rows; ++I)
			{
				const float At = FMath::Lerp(A0, A1, static_cast<float>(I) / static_cast<float>(Rows - 1));
				const float GM = GS + At;
				FVector Dir;
				const FVector P = RS.PosAt(Stage, At, &Dir, 0.f);
				Dir = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
				const FVector Rt(-Dir.Y, Dir.X, 0.f);
				// ── 归一化横向位置 = 基准偏移 + 摆动量（夹在 ±0.95），换算为横向厘米偏移 ──
				const float FN = FMath::Clamp(D.CenterN + RutWeaveN(D, GM), -0.95f, 0.95f);
				const float LatCm = FN * MarginM * 100.f;
				if (bHavePrev) UAccum += static_cast<float>(FVector::Dist2D(P, PrevMid));
				PrevMid = P; bHavePrev = true;
				// feather the two ends over 26 m + slow strength breathing so the scar never reads as a uniform stripe
				// ── 两端 26m 羽化淡入淡出，叠加 0.78..1.0 的缓慢强度呼吸，避免读成均匀条纹 ──
				float Fade = FMath::SmoothStep(0.f, 26.f, GM - S0) * FMath::SmoothStep(0.f, 26.f, S1 - GM);
				Fade *= 0.78f + 0.22f * FMath::Sin(GM * 0.031f + D.Ph[1] * 1.7f);
				const float Wa = FMath::Clamp(Fade, 0.f, 1.f) * D.Strength;
				for (int32 J = 0; J < RutCols; ++J)
				{
					const float T = static_cast<float>(J) / static_cast<float>(RutCols - 1); // 0..1 across the scar
					const float Off = LatCm + (T * 2.f - 1.f) * D.HalfWCm;
					const float QX = P.X + Rt.X * Off, QY = P.Y + Rt.Y * Off;
					// P26: hug the rendered terrain mesh (+0.9 cm only) -> the scar reads as pressed into the sand.
					// ── P26 贴地：取渲染网格高度与粗网格高度+0.4cm 的较大值，仅再抬高 0.9cm，让印痕读起来像压进沙里 ──
					const float ZMesh = FFuelTerrain::SinaiMeshHeightCm(QX, QY);
					const float ZCoarse = SinaiCoarseMeshZCm(QX, QY) + 0.4f;
					Verts.Add(FVector(QX, QY, FMath::Max(ZMesh, ZCoarse) + 0.9f));
					Normals.Add(FFuelTerrain::NormalAt(QX, QY));
					UVs.Add(FVector2D(T, UAccum / 600.f));
					// cross-section darkening baked into the vertex colour: darkest in the two wheel grooves, lighter on
					// the pushed-up lips -> sells depth even before the material's own profile is applied.
					// ── 横截面顶色：两条轮沟（T=0.28/0.72）最暗，三个沙唇（T=0.06/0.94/0.50）略亮，D.Dark 控制整体压暗；边缘羽化系数写入 Alpha ──
					const float Groove = FMath::Exp(-FMath::Square((T - 0.28f) / 0.10f)) + FMath::Exp(-FMath::Square((T - 0.72f) / 0.10f));
					const float Lip = FMath::Exp(-FMath::Square((T - 0.06f) / 0.07f)) + FMath::Exp(-FMath::Square((T - 0.94f) / 0.07f))
						+ 0.5f * (FMath::Exp(-FMath::Square((T - 0.50f) / 0.06f)));
					const float Shade = FMath::Clamp(D.Dark * (1.f - 0.45f * FMath::Min(Groove, 1.f)) + 0.14f * Lip, 0.12f, 1.05f);
					const FLinearColor C = FFuelTerrain::ColorAt(QX, QY);
					const float EdgeFade = 1.f - 0.65f * FMath::Square(T * 2.f - 1.f) * FMath::Square(T * 2.f - 1.f);
					Colors.Add(FLinearColor(C.R * Shade, C.G * Shade, C.B * Shade, Wa * EdgeFade));
					Tangents.Add(FProcMeshTangent(Dir.X, Dir.Y, Dir.Z));
				}
			}
			for (int32 I = 0; I < Rows - 1; ++I)
			{
				for (int32 J = 0; J < RutCols - 1; ++J)
				{
					const int32 A = BaseRow + I * RutCols + J, B = A + 1, C = BaseRow + (I + 1) * RutCols + J, Dd = C + 1;
					// same up-facing winding as the road ribbon (R x D = -Z -> A,B,C is the front face)
					// ── 与道路带相同的朝上绕序（R×D=-Z，故 A,B,C 为正面）──
					Tris.Add(A); Tris.Add(B); Tris.Add(C);
					Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
				}
			}
		}
		if (Tris.Num() == 0) continue;
		// ── 写入该印痕的网格分段并套用印痕材质 ──
		RutsMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		// ── 套用 M_RouteRuts（缺失时为 nullptr 保持默认材质）──
		if (RouteRutsMaster) RutsMesh->SetMaterial(Section, RouteRutsMaster);
		TotalVerts += Verts.Num();
		TotalTris += Tris.Num() / 3;
		++Section;
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-RUTS] event=%d ruts=%d sections=%d verts=%d tris=%d routeLen=%.0fm mat=%d"),
		EvIdx, NumRuts, Section, TotalVerts, TotalTris, Total, RouteRutsMaster != nullptr);
}