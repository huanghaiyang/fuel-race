// ============================================================================
// 文件：FuelWorldCollision.cpp
// 所属模块：世界（World 解析式场景碰撞、可撞飞道具与可碾压散布批次）
// 文件职责：
//   一、解析式碰撞注册（坐标系全部为世界厘米）：
//     - AddBoxCollider / AddRoundCollider：向 Colliders 数组追加有向盒（OBB，YawRad 绕 Z）或竖直圆柱碰撞体；
//     - AcquireDynamicRoundCollider / ReleaseDynamicColliders：P24 流式散布 cell 的动态碰撞体槽位申请/回收（空闲槽复用）；
//     - RegisterPropCollider / RegisterPropRoundCollider / RegisterXXX：由道具/ISM 网格包围盒自动注册静态实心碰撞体；
//     - RegisterRockISM：大型岩板按“地形裁剪顶点足迹圆形”注册贴合碰撞体（见 FuelWorldInternal.h RockFootprintCircles）；
//     - NudgeRocksClearOfRoute：把侵入 Event 0 车道的岩板实例沿远离赛道方向迭代推开；
//     - RegisterGantryLegs / RegisterBillboardPosts：门架立柱 / 广告牌立柱的局部碰撞体；
//     - RawRegisterKnockable / RegisterPropKnockable / RegisterISMKnockables：登记可被撞飞的小道具（路障、路标、旗杆、广告牌等）。
//   二、可撞飞道具物理：
//     - KnockProp：按法向撞击速度/车速/质量给道具设置初速度、翻滚轴与角速度，并生成尘土；
//     - UpdateKnockables：每帧推进飞行道具（重力、空气阻力、翻滚、地面高度检测、落地反弹、摩擦、静止判定）；
//     - ApplyKnockableTransform / ResetKnockables：把姿态写回 ISM 实例或组件；复位全部道具到静息姿态并重新启用碰撞。
//   三、P24 可碾压散布批次（草/碎石/低矮灌木/小石头）：
//     - RegisterISMCrushableBatch / UnregisterCrushableBatch：批次注册/注销，写入 12m 均匀哈希网格（O(1) 查询）；
//     - ResolveCrushables：车体前/中/后三个圆查询网格内实例：片状岩板（bAffectsSuspension）不改网格只报告悬挂冲击；
//       砾石/碎石（bFlingable）在转弯侧滑时被侧向踢飞（FlingCrushableRock）；其余被压扁并沉入沙面并冒尘。
//   四、车辆碰撞求解与 QA 日志：
//     - ResolveVehicleCollisions：三圆车体 vs 圆柱/OBB 碰撞求解（最小穿透、推出、反射速度、角冲量、尘土；可撞飞道具击飞、
//       可撞断树触发 TryKnockTree、实心体反弹）；
//     - LogCollidersNear / LogRouteClearance / CountKnockedProps / GetNearestKnockableInfo：QA 诊断与自动化脚本查询。
// ============================================================================

#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelPrimeMap.h"
#include "FuelSandstorm.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Sound/SoundBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "FuelWorldInternal.h"


// =================================================================================================
// Scene collision: analytic colliders + knockable small props
// =================================================================================================

// ----------------------------------------------------------------------------
// P100 collision LOD: spatial hash helpers (cell 25 m; key 0 = unindexed, 1 = huge-body list)
// ----------------------------------------------------------------------------
namespace
{
	FORCEINLINE int64 FuelColliderCellKey(int32 CX, int32 CY)
	{
		return ((int64)(CX + 4096) << 32) | (int64)(uint32)(CY + 4096);
	}
}

void AFuelWorld::IndexCollider(int32 Idx)
{
	if (!Colliders.IsValidIndex(Idx)) return;
	FFuelCollider& C = Colliders[Idx];
	if (C.GridKey != 0) return; // already indexed
	if (C.BoundRadius > ColliderGridCellCm)
	{
		C.GridKey = 1;
		HugeColliderIdx.AddUnique(Idx);
		return;
	}
	const int32 CX = FMath::FloorToInt((float)C.Center.X / ColliderGridCellCm);
	const int32 CY = FMath::FloorToInt((float)C.Center.Y / ColliderGridCellCm);
	const int64 K = FuelColliderCellKey(CX, CY);
	C.GridKey = K;
	ColliderGrid.FindOrAdd(K).Add(Idx);
}

void AFuelWorld::UnindexCollider(int32 Idx)
{
	if (!Colliders.IsValidIndex(Idx)) return;
	FFuelCollider& C = Colliders[Idx];
	const int64 K = C.GridKey;
	if (K == 0) return;
	if (K == 1)
	{
		HugeColliderIdx.RemoveSingle(Idx);
	}
	else if (TArray<int32>* Bucket = ColliderGrid.Find(K))
	{
		Bucket->RemoveSingle(Idx);
		if (Bucket->Num() == 0) ColliderGrid.Remove(K);
	}
	C.GridKey = 0;
}

void AFuelWorld::QueryColliderGrid(float XCm, float YCm, float RadiusCm, TArray<int32, TInlineAllocator<64>>& Out) const
{
	// colliders are keyed by centre cell; any collider that can overlap the query circle has its centre within Radius + cell
	const float Rq = RadiusCm + ColliderGridCellCm;
	const int32 X0 = FMath::FloorToInt((XCm - Rq) / ColliderGridCellCm);
	const int32 X1 = FMath::FloorToInt((XCm + Rq) / ColliderGridCellCm);
	const int32 Y0 = FMath::FloorToInt((YCm - Rq) / ColliderGridCellCm);
	const int32 Y1 = FMath::FloorToInt((YCm + Rq) / ColliderGridCellCm);
	for (int32 CX = X0; CX <= X1; ++CX)
	{
		for (int32 CY = Y0; CY <= Y1; ++CY)
		{
			if (const TArray<int32>* Bucket = ColliderGrid.Find(FuelColliderCellKey(CX, CY)))
			{
				Out.Append(*Bucket);
			}
		}
	}
	Out.Append(HugeColliderIdx);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::AddBoxCollider
// 作用：注册一个有向盒（OBB）实心碰撞体并返回其下标。
// 参数：CenterCm 中心（世界 cm）；HalfExtCm 本地半尺寸（X/Y/Z 至少 6cm）；YawRad 绕 Z 的偏航角（弧度）；
//   ZMinCm/ZMaxCm 竖直范围；KnockIdx 关联的可撞飞道具下标（-1 无）；bEnabled 是否立即启用。
// 说明：ZMin/ZMax 由调用方给出，便于把碰撞限定在车体高度带内（树冠等高处不参与碰撞）；BoundRadius 用于粗筛。
// ----------------------------------------------------------------------------
int32 AFuelWorld::AddBoxCollider(const FVector& CenterCm, const FVector& HalfExtCm, float YawRad, float ZMinCm, float ZMaxCm, int32 KnockIdx, bool bEnabled)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(HalfExtCm.X, 6.f), FMath::Max(HalfExtCm.Y, 6.f), FMath::Max(HalfExtCm.Z, 6.f));
	C.YawRad = YawRad;
	C.bRound = false;
	C.ZMin = ZMinCm;
	C.ZMax = ZMaxCm;
	C.BoundRadius = FMath::Sqrt(C.HalfExt.X * C.HalfExt.X + C.HalfExt.Y * C.HalfExt.Y);
	C.KnockIdx = KnockIdx;
	C.bEnabled = bEnabled;
	const int32 Idx = Colliders.Add(C);
	IndexCollider(Idx);
	return Idx;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::AddRoundCollider
// 作用：注册一个竖直圆柱实心碰撞体（HalfExt.X 即半径，ZMin/ZMax = 中心 Z ± 半高）并返回下标。
// 参数：CenterCm 中心；RadiusCm 半径（至少 6cm）；HalfHeightCm 半高；KnockIdx 关联可撞飞道具；bEnabled 是否启用。
// ----------------------------------------------------------------------------
int32 AFuelWorld::AddRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 KnockIdx, bool bEnabled)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(RadiusCm, 6.f), FMath::Max(RadiusCm, 6.f), FMath::Max(HalfHeightCm, 6.f));
	C.YawRad = 0.f;
	C.bRound = true;
	C.ZMin = CenterCm.Z - C.HalfExt.Z;
	C.ZMax = CenterCm.Z + C.HalfExt.Z;
	C.BoundRadius = C.HalfExt.X;
	C.KnockIdx = KnockIdx;
	C.bEnabled = bEnabled;
	const int32 Idx = Colliders.Add(C);
	IndexCollider(Idx);
	return Idx;
}

// P24: streamed scatter solid colliders — grab a recycled slot (or grow the array) / give it back to the free list.
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::AcquireDynamicRoundCollider（P24 流式散布碰撞）
// 作用：为流式生成的散布物申请一个动态圆柱碰撞体槽位：优先从 DynColliderFreeList 复用已回收槽位，否则追加新元素；
//   若 TreeKnockIdx >= 0 则把该槽位回填到对应可撞断树记录（TreeKnocks[...].ColliderIdx），供撞车时反查。
// 返回：Colliders 中的槽位下标。
// ----------------------------------------------------------------------------
int32 AFuelWorld::AcquireDynamicRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 TreeKnockIdx)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(RadiusCm, 6.f), FMath::Max(RadiusCm, 6.f), FMath::Max(HalfHeightCm, 6.f));
	C.YawRad = 0.f;
	C.bRound = true;
	C.ZMin = CenterCm.Z - C.HalfExt.Z;
	C.ZMax = CenterCm.Z + C.HalfExt.Z;
	C.BoundRadius = C.HalfExt.X;
	C.KnockIdx = -1;
	C.TreeIdx = TreeKnockIdx; // P26
	C.bEnabled = true;
	int32 Idx = -1;
	// ── 优先复用空闲槽位；否则追加新碰撞体 ──
	if (DynColliderFreeList.Num() > 0)
	{
		Idx = DynColliderFreeList.Pop(EAllowShrinking::No);
		UnindexCollider(Idx);
		Colliders[Idx] = C;
	}
	else
	{
		Idx = Colliders.Add(C);
	}
	IndexCollider(Idx);
	if (TreeKnockIdx >= 0 && TreeKnocks.IsValidIndex(TreeKnockIdx)) TreeKnocks[TreeKnockIdx].ColliderIdx = Idx;
	return Idx;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ReleaseDynamicColliders（P24）
// 作用：回收一批动态碰撞体槽位（散布 cell 卸载时调用）：若槽位关联了 P26 可撞断树，则退休那条树记录（清空 ISM、
//   解除碰撞体关联、取消激活/已躺稳标志）；随后清空 TreeIdx、禁用碰撞体并把槽位放回空闲列表（AddUnique 防重复）。
// ----------------------------------------------------------------------------
void AFuelWorld::ReleaseDynamicColliders(const TArray<int32>& Slots)
{
	for (const int32 Idx : Slots)
	{
		if (!Colliders.IsValidIndex(Idx)) continue;
		// ── P43：已回收的槽位（碰撞体已禁用且不再关联树）直接跳过——动态碰撞体涨到 8000+ 后，重复走 AddUnique 的线性查重会退化为 O(N²) ──
		if (!Colliders[Idx].bEnabled && Colliders[Idx].TreeIdx < 0) continue;
		// P26: an uprooted tree that still references this slot loses its instance with the cell -> retire the record.
		const int32 TreeIdx = Colliders[Idx].TreeIdx;
		if (TreeIdx >= 0 && TreeKnocks.IsValidIndex(TreeIdx))
		{
			TreeKnocks[TreeIdx].ISM = nullptr;
			TreeKnocks[TreeIdx].ColliderIdx = -1;
			TreeKnocks[TreeIdx].bActive = false;
			TreeKnocks[TreeIdx].bSettled = false;
		}
		UnindexCollider(Idx);
		Colliders[Idx].TreeIdx = -1;
		Colliders[Idx].bEnabled = false;
		DynColliderFreeList.Add(Idx);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterPropCollider
// 作用：按静态网格组件（网格包围盒 × 组件缩放与旋转）自动注册一个实心 OBB 碰撞体：中心 = 变换后的包围盒中心，
//   半尺寸 = 包围盒半尺寸 × 缩放绝对值，Yaw 取组件偏航；ZMin/ZMax 即中心 ± 半高。
// ----------------------------------------------------------------------------
void AFuelWorld::RegisterPropCollider(UStaticMeshComponent* Comp)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const FVector Center = Xf.TransformPosition(LB.Origin);
	const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
	const float Yaw = FMath::DegreesToRadians(Xf.Rotator().Yaw);
	AddBoxCollider(Center, Half, Yaw, Center.Z - Half.Z, Center.Z + Half.Z);
}

// 按组件注册一个实心圆柱碰撞体：中心取包围盒中心（变换后），半径由调用方指定，半高 = 包围盒 Z 半尺寸 × 缩放 Z
void AFuelWorld::RegisterPropRoundCollider(UStaticMeshComponent* Comp, float RadiusCm)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const FVector Center = Xf.TransformPosition(LB.Origin);
	AddRoundCollider(Center, RadiusCm, LB.BoxExtent.Z * S.Z);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RawRegisterKnockable
// 作用：可撞飞小道具的底层登记：由网格包围盒 × 世界变换缩放算出车体坐标系半尺寸、本地中心、静息中心/朝向与当前姿态，
//   追加到 Knockables，并同步注册一个指向该道具的静态 OBB 碰撞体（KnockIdx 回指道具下标，ColliderIdx 回填碰撞体下标）。
// 参数：ISM/InstanceIdx（ISM 实例来源）或 Comp（独立组件来源，二选一）；WorldXf 实例世界变换；MassKg 质量。
// ----------------------------------------------------------------------------
void AFuelWorld::RawRegisterKnockable(UInstancedStaticMeshComponent* ISM, UStaticMeshComponent* Comp, int32 InstanceIdx, const FTransform& WorldXf, float MassKg)
{
	UStaticMesh* SM = ISM ? ISM->GetStaticMesh() : (Comp ? Comp->GetStaticMesh() : nullptr);
	if (!SM) return;
	const FBoxSphereBounds LB = SM->GetBounds();
	const FVector S = WorldXf.GetScale3D().GetAbs();
	const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
	FFuelKnockable K;
	K.ISM = ISM;
	K.Comp = Comp;
	K.InstanceIdx = InstanceIdx;
	K.RestXf = WorldXf;
	K.Scale = WorldXf.GetScale3D();
	K.LocalCenterCm = LB.Origin;
	K.HalfExtCm = Half;
	K.RestCenter = WorldXf.TransformPosition(LB.Origin);
	K.RestQ = WorldXf.GetRotation();
	K.CurCenter = K.RestCenter;
	K.CurQ = K.RestQ;
	K.MassKg = MassKg;
	const int32 KnockIdx = Knockables.Add(K);
	const float YawRad = FMath::DegreesToRadians(WorldXf.Rotator().Yaw);
	const int32 ColIdx = AddBoxCollider(K.RestCenter, Half, YawRad, K.RestCenter.Z - Half.Z, K.RestCenter.Z + Half.Z, KnockIdx);
	Knockables[KnockIdx].ColliderIdx = ColIdx;
}

// 把独立组件登记为可撞飞道具（以组件当前世界变换为静息变换）
void AFuelWorld::RegisterPropKnockable(UStaticMeshComponent* Comp, float MassKg)
{
	if (!Comp) return;
	RawRegisterKnockable(nullptr, Comp, -1, Comp->GetComponentTransform(), MassKg);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterISMColliders
// 作用：为一组 ISM 实例批量注册静态实心碰撞体：bRound=true 时用圆柱（半径 = RoundRadiusCm×缩放XY，或 RoundRadiusCm<=0 时用
//   RoundFactor×包围盒 XY 半尺寸×缩放），否则用 OBB（半尺寸 × 缩放，Yaw 取实例偏航）。
// ----------------------------------------------------------------------------
void AFuelWorld::RegisterISMColliders(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, bool bRound, float RoundRadiusCm, float RoundFactor)
{
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return;
	const FBoxSphereBounds LB = ISM->GetStaticMesh()->GetBounds();
	for (const FTransform& T : Xf)
	{
		const FVector S = T.GetScale3D().GetAbs();
		const FVector C = T.TransformPosition(LB.Origin);
		if (bRound)
		{
			const float R = RoundRadiusCm > 0.f ? RoundRadiusCm * FMath::Max(S.X, S.Y) : RoundFactor * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
			AddRoundCollider(C, R, LB.BoxExtent.Z * S.Z);
		}
		else
		{
			const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
			const float Yaw = FMath::DegreesToRadians(T.Rotator().Yaw);
			AddBoxCollider(C, Half, Yaw, C.Z - Half.Z, C.Z + Half.Z);
		}
	}
}

// 把 ISM 的每个实例都登记为可撞飞道具（实例下标 = 数组下标，静息变换取传入的 Xf）
void AFuelWorld::RegisterISMKnockables(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float MassKg)
{
	if (!ISM) return;
	for (int32 I = 0; I < Xf.Num(); ++I) RawRegisterKnockable(ISM, nullptr, I, Xf[I], MassKg);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterRockISM
// 作用：大型岩板专用碰撞注册：取网格 LOD0 的顶点位置缓冲，对每个实例调用 RockFootprintCircles 得到最多 MaxCirclesPerInstance 个
//   俯视圆形足迹，再为每个圆添加一个圆柱碰撞体（圆心变换到世界、半径 × XY 缩放、半高 = 网格 Z 半尺寸 × Z 缩放）。
// 说明：Cooked/Shipping 构建若网格未开 AllowCPUAccess，顶点数据会被剥离（NumVertices>0 但 GetVertexData() 为空），
//   此时跳过足迹生成并告警，绝不空指针解引用；同时累计诊断计数（网格数/实例数/顶点数/无 CPU 数据数/圆形数）。
//   完全埋在地形下的实例（Foot 为空）不产生任何碰撞。
// ----------------------------------------------------------------------------
void AFuelWorld::RegisterRockISM(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, int32 MaxCirclesPerInstance)
{
	using namespace FuelWorldLocal;
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return;
	UStaticMesh* SM = ISM->GetStaticMesh();
	const FBoxSphereBounds LB = SM->GetBounds();
	const FStaticMeshRenderData* RD = SM->GetRenderData();
	const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
	// Cooked (Shipping) builds strip CPU vertex data unless the static mesh asset has AllowCPUAccess=true: the buffer
	// then still reports NumVertices > 0 while GetVertexData() is null -> VertexPosition() would fault. Require both.
	// ── 取网格 LOD0 的顶点位置缓冲（用于俯视足迹计算）──
	++DiagRockMeshes;
	DiagRockInstances += Xf.Num();
	DiagRockVerts += PB ? (int32)PB->GetNumVertices() : 0;
	if (PB && !PB->GetVertexData())
	{
		// ── 防呆：Cooked 构建剥离 CPU 顶点数据时，缓冲仍报告顶点数但数据为空指针，必须同时判空后再用，跳过该网格足迹 ──
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] RockISM %s: CPU vertex data stripped in this build (enable AllowCPUAccess on the mesh asset) - footprint colliders skipped"), *SM->GetName());
		DiagRockNoCpuData += Xf.Num();
		PB = nullptr;
	}
	const float HalfZ = FMath::Max(LB.BoxExtent.Z, 50.f);
	TArray<FFootCircle> Foot;
	int32 Emitted = 0, TotalCircles = 0;
	// P100 collision LOD: never emit more than 3 footprint circles per rock instance (callers may pass 4..6).
	MaxCirclesPerInstance = FMath::Clamp(MaxCirclesPerInstance, 1, 3);
	for (const FTransform& T : Xf)
	{
		RockFootprintCircles(T, LB, PB, MaxCirclesPerInstance, Foot);
		// ── 每个实例推导俯视足迹圆（只统计地形上方 30..420cm 的顶点）；完全埋在地下时 Foot 为空直接跳过 ──
		if (Foot.Num() == 0) continue; // fully buried under the carved terrain -> nothing to collide with
		const FVector S = T.GetScale3D().GetAbs();
		const float ScaleXY = FMath::Max(S.X, S.Y);
		++Emitted;
		TotalCircles += Foot.Num();
		for (const FFootCircle& F : Foot)
		{
			AddRoundCollider(T.TransformPosition(FVector(F.X, F.Y, LB.Origin.Z)), F.R * ScaleXY, HalfZ * S.Z);
		}
	}
	DiagRockCircles += TotalCircles;
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RockISM %s: instances=%d emitted=%d totalCircles=%d (mesh half %.0f x %.0f, verts=%u)"),
		*SM->GetName(), Xf.Num(), Emitted, TotalCircles, LB.BoxExtent.X, LB.BoxExtent.Y, PB ? PB->GetNumVertices() : 0u);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::NudgeRocksClearOfRoute
// 作用：把摆放后侵入 Event 0（西奈拉力）车道的岩板实例水平推开，直到其足迹圆与赛道中心线采样点的最小间距 ≥ LaneClearCm。
// 算法：对每个实例最多迭代 14 次：计算足迹圆到赛道采样段（每段 5 个插值点，跳过 90m 外的路段）的最小间隙 MinGap；
//   已满足则停止；否则沿“实例原点 - 最近赛道点”方向（退化时取赛道切向法线）平移 Clamp(LaneClearCm-MinGap+45cm, 45..700cm)。
// 说明：Cooked 构建 CPU 顶点数据被剥离时 PB 置空；结束打印移动实例数/最大推移距离日志。
// ----------------------------------------------------------------------------
void AFuelWorld::NudgeRocksClearOfRoute(TArray<FTransform>& Xf, const TCHAR* MeshName, int32 MaxCirclesPerInstance, float LaneClearCm)
{
	using namespace FuelWorldLocal;
	if (Xf.Num() == 0) return;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, MeshPath(MeshName));
	if (!SM) return;
	const FBoxSphereBounds LB = SM->GetBounds();
	const FStaticMeshRenderData* RD = SM->GetRenderData();
	const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
	if (PB && !PB->GetVertexData()) PB = nullptr; // stripped CPU vertex data in cooked builds -> skip nudging (and never dereference)
	const auto& T0 = FFuelTracks::Get(0);
	const int32 NS = T0.Samples.Num();
	if (NS < 2) return;
	TArray<FFootCircle> Foot;
	int32 Moved = 0;
	float MaxPush = 0.f;
	MaxCirclesPerInstance = FMath::Clamp(MaxCirclesPerInstance, 1, 3); // P100: match the collider LOD cap
	for (FTransform& T : Xf)
	{
		float PushTotal = 0.f;
		// ── 迭代推开：每轮重算足迹与赛道最小间隙，达标即停 ──
		for (int32 Iter = 0; Iter < 14; ++Iter)
		{
			RockFootprintCircles(T, LB, PB, MaxCirclesPerInstance, Foot);
			if (Foot.Num() == 0) break;
			const FVector S = T.GetScale3D().GetAbs();
			const float ScaleXY = FMath::Max(S.X, S.Y);
			const FVector O = T.GetLocation();
			float MinGap = 1e9f;
			FVector NearP = T0.Samples[0];
			for (int32 Sg = 0; Sg < NS - 1; ++Sg)
			{
				const FVector& A = T0.Samples[Sg];
				const FVector& B = T0.Samples[Sg + 1];
				const FVector Mid = (A + B) * 0.5f;
				if (FVector::Dist2D(Mid, O) > 9000.f) continue; // route segment too far away to touch this slab
				for (int32 K = 0; K <= 4; ++K)
				{
					const FVector P = FMath::Lerp(A, B, K * 0.25f);
					for (const FFootCircle& F : Foot)
					{
						const FVector C = T.TransformPosition(FVector(F.X, F.Y, LB.Origin.Z));
						const float Gap = FVector::Dist2D(P, C) - F.R * ScaleXY;
						if (Gap < MinGap) { MinGap = Gap; NearP = P; }
					}
				}
			}
			// ── 间隙已达标：无需继续推移 ──
			if (MinGap >= LaneClearCm) break;
			FVector Dir(O.X - NearP.X, O.Y - NearP.Y, 0.f);
			if (!Dir.Normalize())
			{
				const int32 NearIdx = FFuelTracks::NearestSampleIndex(0, FVector(NearP.X, NearP.Y, 0.f));
				const int32 J0 = FMath::Max(NearIdx - 1, 0), J1 = FMath::Min(NearIdx + 1, NS - 1);
				const FVector Tan = (T0.Samples[J1] - T0.Samples[J0]).GetSafeNormal2D();
				Dir = FVector(-Tan.Y, Tan.X, 0.f);
			}
			// ── 单步推移量：补足差值 + 45cm 余量，限制在 45..700cm ──
			const float Step = FMath::Clamp(LaneClearCm - MinGap + 45.f, 45.f, 700.f);
			T.AddToTranslation(Dir * Step);
			PushTotal += Step;
		}
		if (PushTotal > 0.f)
		{
			++Moved;
			MaxPush = FMath::Max(MaxPush, PushTotal);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RockNudge %s: moved=%d/%d maxPush=%.1fm laneClear=%.0fcm"), MeshName, Moved, Xf.Num(), MaxPush * 0.01f, LaneClearCm);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterGantryLegs
// 作用：为门架（起终点拱门）左右两根立柱注册 OBB 碰撞体：沿组件本地 Y 轴 ±HalfSpanM 放置，立柱半尺寸与高度按组件缩放均值缩放；
//   这样车辆可以从门架中间穿过，只有撞到立柱才会被挡住。
// ----------------------------------------------------------------------------
void AFuelWorld::RegisterGantryLegs(UStaticMeshComponent* Comp, float HalfSpanM, float LegHalfXM, float LegHalfYM, float LegHeightM)
{
	if (!Comp) return;
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const float K = (S.X + S.Y + S.Z) / 3.f;
	const float Yaw = FMath::DegreesToRadians(Xf.Rotator().Yaw);
	const float HalfZ = LegHeightM * 50.f * K;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const FVector Local(0.f, Side * HalfSpanM * 100.f * K, HalfZ);
		const FVector W = Xf.TransformPosition(Local);
		AddBoxCollider(W, FVector(LegHalfXM * 100.f * K, LegHalfYM * 100.f * K, HalfZ), Yaw, W.Z - HalfZ, W.Z + HalfZ);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterBillboardPosts
// 作用：为路边广告牌的四根立柱（每侧两排，位于包围盒 Y 方向的 0.55 / 0.72 处）注册细圆柱碰撞体（半径 44cm×缩放均值）。
// ----------------------------------------------------------------------------
void AFuelWorld::RegisterBillboardPosts(UStaticMeshComponent* Comp)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const float K = (S.X + S.Y + S.Z) / 3.f;
	const float HalfZ = LB.BoxExtent.Z * S.Z;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		for (int32 Row = 0; Row < 2; ++Row)
		{
			const float F = Row == 0 ? 0.55f : 0.72f;
			const FVector Local(LB.Origin.X, LB.Origin.Y + Side * LB.BoxExtent.Y * F, 0.f);
			const FVector W = Xf.TransformPosition(Local);
			const float BaseZ = Comp->GetComponentLocation().Z;
			AddRoundCollider(FVector(W.X, W.Y, BaseZ + HalfZ), 44.f * K, HalfZ);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ApplyKnockableTransform
// 作用：把道具的物理姿态（几何中心 CenterCm + 朝向 Q）写回渲染：刚体绕几何中心旋转，网格轴心位于中心 -LocalCenter 处，
//   故枢轴 = CenterCm - Q·(LocalCenter × Scale)；ISM 走 UpdateInstanceTransform，独立组件走 SetWorldTransform。
// ----------------------------------------------------------------------------
void AFuelWorld::ApplyKnockableTransform(FFuelKnockable& K, const FVector& CenterCm, const FQuat& Q)
{
	// The body rotates around its geometric centre; the mesh pivot sits at -LocalCenter from it.
	const FVector Pivot = CenterCm - Q.RotateVector(K.LocalCenterCm * K.Scale);
	const FTransform Xf(Q, Pivot, K.Scale);
	if (K.ISM && K.ISM->IsValidInstance(K.InstanceIdx))
	{
		K.ISM->UpdateInstanceTransform(K.InstanceIdx, Xf, true, true, true);
	}
	else if (K.Comp)
	{
		K.Comp->SetWorldTransform(Xf, false, nullptr, ETeleportType::None);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ResetKnockables
// 作用：把全部可撞飞道具复位到静息状态（清速度/角速度、当前中心与朝向回到静息值、重新启用关联碰撞体、还原渲染变换），
//   用于赛前重置/环境切换时恢复场景。
// ----------------------------------------------------------------------------
void AFuelWorld::ResetKnockables()
{
	for (FFuelKnockable& K : Knockables)
	{
		K.bActive = false;
		K.bSettled = false;
		K.CurCenter = K.RestCenter;
		K.CurQ = K.RestQ;
		K.LinVel = FVector::ZeroVector;
		K.AngVel = FVector::ZeroVector;
		if (Colliders.IsValidIndex(K.ColliderIdx)) Colliders[K.ColliderIdx].bEnabled = true;
		if (K.ISM && K.ISM->IsValidInstance(K.InstanceIdx)) K.ISM->UpdateInstanceTransform(K.InstanceIdx, K.RestXf, true, true, true);
		else if (K.Comp) K.Comp->SetWorldTransform(K.RestXf, false, nullptr, ETeleportType::None);
	}
}

// =================================================================================================
// P24: crushable scatter batches — grass / gravel / low scrub / small rocks get flattened by the car.
// The scatter is streamed in cells, so each cell's HISM batch registers here and unregisters cleanly when
// the cell is released; a hashed 12 m grid (one TMap bucket per grid cell) keeps the per-step query O(1).
// =================================================================================================

namespace
{
	constexpr float GCrushCellCm = 1200.f;        // uniform grid cell (12 m)
	constexpr int64 GCrushKeyOff = 100000;        // keeps cell coords positive in the packed key
	constexpr int64 GCrushKeyStride = 1 << 20;

	// ----------------------------------------------------------------------------
	// 函数：CrushCellKey（匿名命名空间）
	// 作用：把世界 XY（cm）映射到 12m 均匀网格的 64 位整数键（坐标加偏移 GCrushKeyOff 保持为正，X 乘步长 GCrushKeyStride 拼接 Y）。
	// ----------------------------------------------------------------------------
	inline int64 CrushCellKey(float Xcm, float Ycm)
	{
		const int64 CX = (int64)FMath::FloorToDouble((double)Xcm / GCrushCellCm) + GCrushKeyOff;
		const int64 CY = (int64)FMath::FloorToDouble((double)Ycm / GCrushCellCm) + GCrushKeyOff;
		return CX * GCrushKeyStride + CY;
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterISMCrushableBatch
// 作用：把 HISM 中从 InstanceBase 开始的一批实例登记为“可碾压物”：记录静息变换、压扁后 Z 缩放、是否可踢飞、是否影响悬挂；
//   逐项按网格包围盒 × 缩放求触碰半径（夹在 14..380cm，并更新全局最大半径）与半高，写入 12m 网格哈希（值为
//   (BatchId<<32)|项号），并对该批占用的网格键排序去重后保存（注销时用）。
// 返回：批次 ID（0 表示未注册）。
// ----------------------------------------------------------------------------
int32 AFuelWorld::RegisterISMCrushableBatch(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float RadiusFactor, float FlattenZScale, bool bFlingable, int32 InstanceBase, bool bAffectsSuspension, const TArray<int32>* SubIdx)
{
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return 0;
	const FBoxSphereBounds LB = ISM->GetStaticMesh()->GetBounds();
	const int32 BatchId = NextCrushBatchId++;
	FFuelCrushableBatch& B = CrushBatches.Add(BatchId);
	B.ISM = ISM;
	B.FlattenZ = FlattenZScale;
	B.bFlingable = bFlingable;
	B.InstanceBase = FMath::Max(0, InstanceBase);
	B.bAffectsSuspension = bAffectsSuspension;
	// ── P43：SubIdx 非空时只登记这些 Xf 下标（植物拆分：大株走实体碰撞，小株才留在碾压批次）；项下标 k 对应 HISM 实例 InstanceBase + (*SubIdx)[k] ──
	const int32 N = SubIdx ? SubIdx->Num() : Xf.Num();
	if (!SubIdx) { B.RestXf = Xf; } // item index inside the batch -> HISM instance B.InstanceBase + item
	else
	{
		B.RestXf.SetNumUninitialized(N);
		B.InstIdx.SetNumUninitialized(N);
		for (int32 K = 0; K < N; ++K)
		{
			const int32 Src = (*SubIdx)[K];
			B.RestXf[K] = Xf.IsValidIndex(Src) ? Xf[Src] : FTransform::Identity;
			B.InstIdx[K] = B.InstanceBase + Src;
		}
	}
	if (N <= 0) { CrushBatches.Remove(BatchId); return 0; }
	B.RadiusCm.SetNumUninitialized(N);
	B.HalfHeightCm.SetNumUninitialized(N);
	B.bCrushed.Init(0, N);
	B.GridKeys.Reserve(N);
	for (int32 I = 0; I < N; ++I)
	{
		const FTransform& T = B.RestXf[I];
		const FVector S = T.GetScale3D().GetAbs();
		// ── 每项触碰半径（夹在 14..380cm）、半高，写入网格哈希并累计最大半径 ──
		const float R = FMath::Clamp(RadiusFactor * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y), 14.f, 380.f);
		B.RadiusCm[I] = R;
		B.HalfHeightCm[I] = LB.BoxExtent.Z * S.Z;
		CrushMaxRadiusCm = FMath::Max(CrushMaxRadiusCm, R);
		const int64 Key = CrushCellKey(T.GetLocation().X, T.GetLocation().Y);
		CrushGrid.FindOrAdd(Key).Add(((uint64)(uint32)BatchId << 32) | (uint32)I);
		B.GridKeys.Add(Key);
	}
	// ── 网格键排序去重（一个 cell 只涉及几十个网格）──
	B.GridKeys.Sort();
	// in-place unique (a small cell touches a few dozen 12 m grid cells)
	{
		int32 NumUniq = 0;
		for (int32 I = 0; I < B.GridKeys.Num(); ++I)
		{
			if (NumUniq == 0 || B.GridKeys[I] != B.GridKeys[NumUniq - 1]) B.GridKeys[NumUniq++] = B.GridKeys[I];
		}
		B.GridKeys.SetNum(NumUniq);
	}
	CrushableItemCount += N;
	return BatchId;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UnregisterCrushableBatch
// 作用：注销可碾压批次：从每个占用的 12m 网格桶中删除属于该批次的条目（桶空则删桶），从批次表移除并扣减项数；
//   若已无任何批次则清空最大半径与网格。流式散布 cell 卸载时调用。
// ----------------------------------------------------------------------------
void AFuelWorld::UnregisterCrushableBatch(int32 BatchId)
{
	FFuelCrushableBatch* B = CrushBatches.Find(BatchId);
	if (!B) return;
	CrushableItemCount -= B->RestXf.Num();
	for (const int64 Key : B->GridKeys)
	{
		if (TArray<uint64>* Bucket = CrushGrid.Find(Key))
		{
			Bucket->RemoveAll([BatchId](const uint64 P) { return (int32)(P >> 32) == BatchId; });
			if (Bucket->Num() == 0) CrushGrid.Remove(Key);
		}
	}
	CrushBatches.Remove(BatchId);
	if (CrushBatches.Num() == 0)
	{
		CrushMaxRadiusCm = 0.f;
		CrushGrid.Empty();
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ResolveCrushables
// 作用：每个物理步把车体碰到且尚未处理的植被/碎石实例压扁或踢飞，返回本步处理数量。
// 参数：PosM 车辆位置(m)；Fwd2D 车辆前向（水平单位向量）；HalfWidthM 半宽；FrontM/RearM 前/后圆距质心(m)；
//   LateralSlipMps 横向滑移速度；YawRateRad 偏航角速度；OutSlabHits 非空时把碰到的片状岩板位置追加进去（供悬挂冲击）。
// 流程：车体简化为前/中/后 3 个圆（前/后圆只取 0.62 距离），对每个圆遍历覆盖的 12m 网格桶 → 对桶内每项做圆-圆相交测试 →
//   1) 片状岩板（bAffectsSuspension）：不压不飞，标记已处理并把位置加入 OutSlabHits；
//   2) 可踢飞砾石且 CornerKick（|侧滑|×85 与 |偏航率|×420 的较大值）>130 时：沿侧向 + 前方 + 上抛随机速度弹出，
//      随机翻滚轴与 6..15rad/s 角速度（FlingCrushableRock）；
//   3) 其余：标记已处理，高度缩放 ×FlattenZ、下沉 (1-FlattenZ)×半高×0.8 + 2cm 使其“陷进沙里”，保留 XY 与偏航，写回实例；
//      前 6 个被压扁的附带一次尘土（基于地形高度）。
// ----------------------------------------------------------------------------
int32 AFuelWorld::ResolveCrushables(const FVector& PosM, const FVector& Fwd2D, float HalfWidthM, float FrontM, float RearM, float LateralSlipMps, float YawRateRad, TArray<FVector>* OutSlabHits)
{
	if (CrushableItemCount == 0 || CrushMaxRadiusCm <= 0.f) return 0;
	const FVector PosCm = PosM * 100.f;
	const float CarR = FMath::Clamp(HalfWidthM, 0.55f, 1.35f) * 100.f * 0.95f;
	// ── 搜索半径 = 车体圆半径 + 全局最大可碾压物半径；覆盖率网格范围 ──
	const float Reach = CarR + CrushMaxRadiusCm;
	const float Offsets[3] = { FrontM * 100.f * 0.62f, 0.f, RearM * 100.f * 0.62f };
	int32 Crushed = 0;
	int32 LastBatchId = -1;
	FFuelCrushableBatch* LastB = nullptr;
	for (int32 W = 0; W < 3; ++W)
	{
		const float CX = PosCm.X + Fwd2D.X * Offsets[W];
		const float CY = PosCm.Y + Fwd2D.Y * Offsets[W];
		const int64 X0 = (int64)FMath::FloorToDouble((double)(CX - Reach) / GCrushCellCm) + GCrushKeyOff;
		const int64 X1 = (int64)FMath::FloorToDouble((double)(CX + Reach) / GCrushCellCm) + GCrushKeyOff;
		const int64 Y0 = (int64)FMath::FloorToDouble((double)(CY - Reach) / GCrushCellCm) + GCrushKeyOff;
		const int64 Y1 = (int64)FMath::FloorToDouble((double)(CY + Reach) / GCrushCellCm) + GCrushKeyOff;
		for (int64 GX = X0; GX <= X1; ++GX)
		{
			for (int64 GY = Y0; GY <= Y1; ++GY)
			{
				const TArray<uint64>* Bucket = CrushGrid.Find(GX * GCrushKeyStride + GY);
				if (!Bucket) continue;
				for (int32 E = 0; E < Bucket->Num(); ++E)
				{
					const uint64 P = (*Bucket)[E];
					const int32 BatchId = (int32)(P >> 32);
					const int32 Item = (int32)(P & 0xffffffffu);
					if (BatchId != LastBatchId) { LastBatchId = BatchId; LastB = CrushBatches.Find(BatchId); }
					if (!LastB || !LastB->bCrushed.IsValidIndex(Item)) continue;
					if (LastB->bCrushed[Item]) continue;
					FFuelCrushableBatch& B = *LastB;
					const FTransform& Rest = B.RestXf[Item];
					const float DX = CX - Rest.GetLocation().X, DY = CY - Rest.GetLocation().Y;
					const float RSum = CarR + B.RadiusCm[Item];
					if (DX * DX + DY * DY > RSum * RSum) continue;
					// P28: flat slab rocks (bAffectsSuspension) are never flattened nor flung: the slab stays where it is
					// and the chassis / suspension takes the jolt (reported through OutSlabHits -> AFuelVehicle::SlabBump).
					// ── P28 片状岩板：既不压扁也不踢飞，只把位置报告给悬挂（OutSlabHits → AFuelVehicle::SlabBump）──
					if (B.bAffectsSuspension)
					{
						B.bCrushed[Item] = 1;
						if (OutSlabHits) OutSlabHits->Add(Rest.GetLocation());
						continue;
					}
					// P26: pebble / gravel batches are not flattened while cornering: the sliding tyre flicks them sideways.
					// ── P26 转弯踢飞判定：侧滑或偏航率越大，踢飞越强；>130 才踢飞，否则按普通碾压压扁 ──
					const float CornerKick = FMath::Max(FMath::Abs(LateralSlipMps) * 85.f, FMath::Abs(YawRateRad) * 420.f);
					if (B.bFlingable && CornerKick > 130.f)
					{
						B.bCrushed[Item] = 1;
						const int32 InstIdx = (B.InstIdx.Num() == B.RestXf.Num()) ? B.InstIdx[Item] : (B.InstanceBase + Item);
						const float Side = FMath::Abs(LateralSlipMps) > 0.25f ? FMath::Sign(LateralSlipMps) : FMath::Sign(YawRateRad);
						const FVector R2(-Fwd2D.Y, Fwd2D.X, 0.f);
						const float Kick = FMath::Clamp(CornerKick, 160.f, 680.f) * FMath::FRandRange(0.7f, 1.25f);
						const float Up = FMath::Clamp(CornerKick * FMath::FRandRange(0.75f, 1.35f), 140.f, 620.f);
						const FVector V = Fwd2D * FMath::FRandRange(120.f, 380.f) + R2 * (Side * Kick)
							+ FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), Up);
						const FVector Axis = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.5f, 0.5f)).GetSafeNormal();
						// ── 把碎石实例弹出（加入 FlyingRocks 抛体运动，带随机自转）──
						FlingCrushableRock(B.ISM, InstIdx, Rest, B.RadiusCm[Item], B.HalfHeightCm[Item], V, Axis, FMath::FRandRange(6.f, 15.f));
						++Crushed;
						continue;
					}
					// flatten: squeeze the instance height, sink the remains into the sand, keep its XY / yaw
					B.bCrushed[Item] = 1;
					const int32 FlatInstIdx = (B.InstIdx.Num() == B.RestXf.Num()) ? B.InstIdx[Item] : (B.InstanceBase + Item);
					FTransform Flat = Rest;
					FVector S = Flat.GetScale3D();
					S.Z *= B.FlattenZ;
					Flat.SetScale3D(S);
					FVector L = Flat.GetLocation();
					L.Z = Rest.GetLocation().Z - B.HalfHeightCm[Item] * (1.f - B.FlattenZ) * 0.80f - 2.f;
					Flat.SetLocation(L);
					// ── 压扁写回：保留 XY 与偏航，仅压缩 Z 并下沉，使残骸看起来陷进沙面 ──
					if (B.ISM) B.ISM->UpdateInstanceTransform(FlatInstIdx, Flat, true, true, true);
					++Crushed;
					if (Crushed <= 6)
					{
						const FVector RP = Rest.GetLocation();
						const float GZ = FFuelTerrain::IsSinaiX(RP.X) ? FFuelTerrain::SinaiMeshHeightCm(RP.X, RP.Y) : FFuelTerrain::HeightCm(RP.X, RP.Y);
						SpawnDustPuff(FVector(RP.X, RP.Y, GZ + 16.f),
							FVector(FMath::FRandRange(-90.f, 90.f) - Fwd2D.X * 120.f, FMath::FRandRange(-90.f, 90.f) - Fwd2D.Y * 120.f, FMath::FRandRange(70.f, 150.f)),
							0.55f, 18.f, FMath::FRandRange(70.f, 120.f));
					}
				}
			}
		}
	}
	return Crushed;
}

// QA 诊断：打印距 FromCm 半径 RadiusCm（水平距离）内最多 36 个碰撞体的中心/半尺寸/偏航/圆柱标志/可撞飞关联/启用状态/距离
void AFuelWorld::LogCollidersNear(const FVector& FromCm, float RadiusCm) const
{
	int32 N = 0;
	for (int32 I = 0; I < Colliders.Num(); ++I)
	{
		const FFuelCollider& C = Colliders[I];
		const float D = FVector::Dist2D(FromCm, C.Center);
		if (D > RadiusCm) continue;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace]   col#%d center=(%.0f,%.0f,%.0f) half=(%.0f,%.0f,%.0f) yaw=%.0f round=%d knock=%d en=%d dist=%.0f"),
			I, C.Center.X, C.Center.Y, C.Center.Z, C.HalfExt.X, C.HalfExt.Y, C.HalfExt.Z, FMath::RadiansToDegrees(C.YawRad), C.bRound ? 1 : 0, C.KnockIdx, C.bEnabled ? 1 : 0, D);
		++N;
		if (N >= 36) break;
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace]   ... %d colliders within %.0f cm of (%.0f,%.0f)"), N, RadiusCm, FromCm.X, FromCm.Y);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::LogRouteClearance
// 作用：QA 扫描：以当前激活赛事（默认 Event 0）的路线采样为基准，检查所有启用的碰撞体是否侵入可行驶车道：
//   BLOCK = 碰撞体足迹与路面本身重叠（间隙 < 路面半宽）；EDGE = 刚出路面边缘但仍在贴边行驶车辆的碰撞范围内（< 路面半宽+车半宽）。
//   打印每个侵入物的网格名/中心/尺寸/阶段号与段内里程 atM/间隙，并在末尾输出汇总计数。
// ----------------------------------------------------------------------------
void AFuelWorld::LogRouteClearance(float RoadHalfWidthM, float VehicleHalfWidthM) const
{
	using namespace FuelWorldLocal;
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const auto& T = FFuelTracks::Get(RS.EventIdx);
	const int32 NS = T.Samples.Num();
	if (NS < 2) return;
	const float RoadCm = RoadHalfWidthM * 100.f;
	const float LaneCm = (RoadHalfWidthM + VehicleHalfWidthM) * 100.f;
	// 2D gap between a world point and the collider footprint (0 = point inside the footprint).
	// ── 点到碰撞体足迹的 2D 间隙（圆柱：距离-半径；OBB：转到本地后求到盒外的欧氏距离；点在内部为 0）──
	auto GapToCollider = [](const FFuelCollider& C, const FVector& P) -> float
	{
		if (C.bRound) return FMath::Max(0.f, FVector::Dist2D(P, C.Center) - C.HalfExt.X);
		const float Sn = FMath::Sin(C.YawRad), Cs = FMath::Cos(C.YawRad);
		const FVector D = P - C.Center;
		const float LX = D.X * Cs + D.Y * Sn;
		const float LY = -D.X * Sn + D.Y * Cs;
		const float DX = FMath::Max(FMath::Abs(LX) - C.HalfExt.X, 0.f);
		const float DY = FMath::Max(FMath::Abs(LY) - C.HalfExt.Y, 0.f);
		return FMath::Sqrt(DX * DX + DY * DY);
	};
	int32 Blocked = 0, Tight = 0, Checked = 0;
	for (int32 I = 0; I < Colliders.Num(); ++I)
	{
		const FFuelCollider& C = Colliders[I];
		if (!C.bEnabled) continue;
		++Checked;
		float BestD = 1e9f;
		int32 BestS = -1;
		for (int32 S = 0; S < NS - 1; ++S)
		{
			const FVector& A = T.Samples[S];
			const FVector& B = T.Samples[S + 1];
			const FVector Mid = (A + B) * 0.5f;
			const float SegHalf = FVector::Dist2D(A, B) * 0.5f;
			if (FVector::Dist2D(Mid, C.Center) > SegHalf + C.BoundRadius + LaneCm + 200.f) continue;
			for (int32 K = 0; K <= 4; ++K)
			{
				const FVector P = FMath::Lerp(A, B, K * 0.25f);
				const float D = GapToCollider(C, P);
				if (D < BestD) { BestD = D; BestS = S; }
			}
		}
		if (BestS < 0 || BestD >= LaneCm) continue;
		int32 Stage = 0;
		for (int32 K = 0; K < RS.NumStages; ++K)
		{
			if (BestS >= RS.GateSample[K]) Stage = K;
		}
		const float AtM = T.SampleDistances[BestS] - RS.StageStartDist(Stage);
		// BLOCK = footprint overlaps the road surface itself (gap < road half width); EDGE = just off the road edge but
		// still within reach of a car hugging the edge (gap < road half + vehicle half).
		// ── 分类：压在路面上记 BLOCK，仅在路缘可及范围记 EDGE ──
		const bool bBlock = BestD < RoadCm;
		if (bBlock) ++Blocked; else ++Tight;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] RouteClear: %s col#%d cell=%s c=(%.0f,%.0f,%.0f) half=(%.0f,%.0f,%.0f) yaw=%.0f round=%d knock=%d sample=%d stage=%d atM=%.1f gap=%.0fcm"),
			bBlock ? TEXT("BLOCK") : TEXT("EDGE"), I, *FFuelTerrain::SinaiGridNameCm(C.Center.X, C.Center.Y), C.Center.X, C.Center.Y, C.Center.Z, C.HalfExt.X, C.HalfExt.Y, C.HalfExt.Z,
			FMath::RadiansToDegrees(C.YawRad), C.bRound ? 1 : 0, C.KnockIdx, BestS, Stage + 1, AtM, BestD);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RouteClear summary: checked=%d blocked=%d edge=%d road=%.0fcm lane=%.0fcm"), Checked, Blocked, Tight, RoadCm, LaneCm);
}

// 统计已被撞飞或已落地静止的道具数量（QA 用）
int32 AFuelWorld::CountKnockedProps() const
{
	int32 N = 0;
	for (const FFuelKnockable& K : Knockables)
	{
		if (K.bActive || K.bSettled) ++N;
	}
	return N;
}

// 取距 FromCm（水平距离 MaxDistCm 内）最近的可撞飞道具的当前中心与朝向；无则返回 false（QA 脚本用）
bool AFuelWorld::GetNearestKnockableInfo(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, FQuat& OutRot) const
{
	float Best = MaxDistCm * MaxDistCm;
	int32 BestI = -1;
	for (int32 I = 0; I < Knockables.Num(); ++I)
	{
		const float D2 = FVector::DistSquared2D(FromCm, Knockables[I].CurCenter);
		if (D2 < Best) { Best = D2; BestI = I; }
	}
	if (BestI < 0) return false;
	OutCenterCm = Knockables[BestI].CurCenter;
	OutRot = Knockables[BestI].CurQ;
	return true;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::KnockProp
// 作用：击飞一个可撞飞道具：标记激活并禁用其静态碰撞体；按“越轻飞得越远”的质量系数计算初速度（继承车速 78% +
//   法向撞击速度的 50% 并夹在 160..900cm/s，Z 分量 120+0.3×撞击速度 夹在 160..720cm/s）；翻滚轴取“上方向 × 行进方向”
//   并加随机扰动，角速度随撞击增大（2..10 rad/s × 轻量系数）；在触点处生成 4 团随机尘土。
// ----------------------------------------------------------------------------
void AFuelWorld::KnockProp(int32 KnockIdx, const FVector& Normal, float ImpactCmS, const FVector& ContactCm, const FVector& VehicleVelCmS)
{
	if (!Knockables.IsValidIndex(KnockIdx)) return;
	FFuelKnockable& K = Knockables[KnockIdx];
	if (K.bActive || K.bSettled) return;
	K.bActive = true;
	if (Colliders.IsValidIndex(K.ColliderIdx)) Colliders[K.ColliderIdx].bEnabled = false;
	// Lighter props fly further; the car keeps most of its momentum.
	// ── 轻量系数：基准质量 45kg，越轻飞得越远（0.45..1.35），车辆保留大部分动量 ──
	const float Lightness = FMath::Clamp(45.f / FMath::Max(K.MassKg, 8.f), 0.45f, 1.35f);
	FVector V = VehicleVelCmS * 0.78f + Normal * FMath::Clamp(ImpactCmS * 0.5f, 160.f, 900.f) * Lightness;
	V.Z = FMath::Clamp(120.f + ImpactCmS * 0.30f, 160.f, 720.f) * Lightness;
	K.LinVel = V;
	const FVector Travel = VehicleVelCmS.GetSafeNormal2D();
	// ── 翻滚轴：上方向 × 行进方向（几乎无车速时用 -法向），加 ±0.25~0.30 随机扰动 ──
	FVector SpinAxis = FVector::CrossProduct(FVector::UpVector, Travel.IsNearlyZero() ? -Normal : Travel).GetSafeNormal();
	SpinAxis = (SpinAxis + FVector(FMath::FRandRange(-0.25f, 0.25f), FMath::FRandRange(-0.25f, 0.25f), FMath::FRandRange(-0.30f, 0.30f))).GetSafeNormal();
	if (SpinAxis.IsNearlyZero()) SpinAxis = FVector::RightVector;
	const float Spin = FMath::Clamp(1.4f + ImpactCmS * 0.05f, 2.0f, 10.f) * Lightness;
	K.AngVel = SpinAxis * Spin;
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector Off(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(10.f, 60.f));
		const FVector PV = K.LinVel * 0.18f + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(40.f, 130.f));
		SpawnDustPuff(ContactCm + Off, PV, FMath::FRandRange(0.6f, 1.1f), 26.f, FMath::FRandRange(130.f, 210.f));
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateKnockables
// 作用：每帧推进所有被击飞道具的刚体运动：重力 980cm/s²、空气阻力（线速度 exp(-0.10Dt)、角速度 exp(-0.45Dt)）；
//   积分位置与四元数姿态（由角速度构造增量旋转）；按有向盒在世界 Z 轴上的投影半高 EZ 求最低角点，与地面高度
//   （西奈用 SinaiMeshHeightCm，否则 HeightCm）比较：触地则钳位、竖直反弹 26%、水平速度与角速度衰减，落地冲击 >180cm/s
//   时冒尘；接触地面期间持续摩擦（线速度 exp(-2.4Dt)、角速度 exp(-1.9Dt)）；线速度 2D <30cm/s、|Vz|<55、角速度²<0.16
//   时判定静止（bActive=false, bSettled=true）；最后写回渲染变换。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateKnockables(float Dt)
{
	if (Dt <= 0.f || Knockables.Num() == 0) return;
	for (FFuelKnockable& K : Knockables)
	{
		if (!K.bActive) continue;
		// ── 重力与空气阻力；角速度阻尼 ──
		K.LinVel.Z -= 980.f * Dt;
		K.LinVel *= FMath::Exp(-0.10f * Dt);
		K.AngVel *= FMath::Exp(-0.45f * Dt);
		FVector C = K.CurCenter + K.LinVel * Dt;
		const float W = K.AngVel.Size();
		if (W > 1e-4f)
		{
			const FQuat DQ(K.AngVel / W, W * Dt);
			K.CurQ = (DQ * K.CurQ).GetNormalized();
		}
		// Half height of the oriented box along world Z: gives the lowest corner so tumbling props rest on the ground.
		const FVector QX = K.CurQ.RotateVector(FVector::ForwardVector);
		const FVector QY = K.CurQ.RotateVector(FVector::RightVector);
		const FVector QZ = K.CurQ.RotateVector(FVector::UpVector);
		// ── 有向包围盒沿世界 Z 的半高（三轴投影投影之和）：决定翻滚时最低角点的落地高度 ──
		const float EZ = FMath::Abs(QX.Z) * K.HalfExtCm.X + FMath::Abs(QY.Z) * K.HalfExtCm.Y + FMath::Abs(QZ.Z) * K.HalfExtCm.Z;
		const bool bSinai = FFuelTerrain::IsSinaiX(C.X);
		const float GZ = bSinai ? FFuelTerrain::SinaiMeshHeightCm(C.X, C.Y) : FFuelTerrain::HeightCm(C.X, C.Y);
		const float RestZ = GZ + EZ;
		// ── 触地：钳位高度，向下速度反弹 26%，水平/角速度衰减，并对超过 180cm/s 的落地冲击在西奈地图冒尘 ──
		if (C.Z <= RestZ)
		{
			C.Z = RestZ;
			if (K.LinVel.Z < 0.f)
			{
				const float Impact = -K.LinVel.Z;
				K.LinVel.Z = Impact * 0.26f;
				K.LinVel.X *= 0.70f;
				K.LinVel.Y *= 0.70f;
				K.AngVel *= 0.62f;
				if (Impact > 180.f && bSinai)
				{
					SpawnDustPuff(FVector(C.X, C.Y, GZ + 14.f), FVector(K.LinVel.X * 0.2f, K.LinVel.Y * 0.2f, 70.f), 0.8f, 38.f, 170.f);
				}
			}
			const float Fr = FMath::Exp(-2.4f * Dt);
			K.LinVel.X *= Fr;
			K.LinVel.Y *= Fr;
			K.AngVel *= FMath::Exp(-1.9f * Dt);
			// ── 静止判定：水平 <30cm/s、竖直 <55cm/s、角速度 <0.4rad/s 时停止模拟 ──
			if (K.LinVel.SizeSquared2D() < 900.f && FMath::Abs(K.LinVel.Z) < 55.f && K.AngVel.SizeSquared() < 0.16f)
			{
				K.bActive = false;
				K.bSettled = true;
				K.LinVel = FVector::ZeroVector;
				K.AngVel = FVector::ZeroVector;
			}
		}
		K.CurCenter = C;
		ApplyKnockableTransform(K, K.CurCenter, K.CurQ);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ResolveVehicleCollisions
// 作用：车辆 vs 全部启用碰撞体的解析碰撞求解（每物理步调用一次，AI 车与玩家车都会调用）。
// 流程：1) 车体简化为沿底盘前向排列的 3 个圆（半径 = 钳制后的半宽×100×0.90cm；前/后圆距质心 0.62×FrontM/RearM）；
//   2) 粗筛：碰撞体竖直范围与车体高度带 [Z-85, Z+105]cm 相交，且水平距离 < 包围半径+车圆半径+前后悬距；
//   3) 精测：圆柱（圆心距 vs 半径和）或有向盒（把圆转到盒本地，求到盒的最近点；圆心在盒内时按最近面推出），
//      取三个圆中穿透最深的一次作为本次碰撞；
//   4) 推出车身（PosM += N×穿透），计算接触点相对速度、法向速度 Vn 与撞击速度 ImpactMps；
//   5) Vn>=0（正在分离）则无冲量返回；
//   6) 分支 A——可撞飞小道具（KnockIdx>=0）：KnockProp 击飞，车辆按质量比减速（1..30%），并附加少量偏航角速度，冒尘；
//      分支 B——可撞断树（TreeIdx>=0）：TryKnockTree 成功则树被撞断（车速仅损失 10%，不反弹），按实心碰撞处理；
//      分支 C——实心碰撞体：法向反射（弹性 0.22）、切向速度摩擦 12%、按偏心力矩施加角冲量（钳制 2.4rad/s）、
//      撞击 >3m/s 时按强度生成 3..7 团尘土。结果填入 FFuelVehicleHit 返回（玩家车命中日志由 AFuelVehicle 侧负责）。
// ----------------------------------------------------------------------------
AFuelWorld::FFuelVehicleHit AFuelWorld::ResolveVehicleCollisions(FVector& PosM, FVector& VelM, FVector& OmegaW, const FQuat& RotQ,
	float HalfWidthM, float FrontM, float RearM, float MassKg, const TArray<FVector2D>* HullLocalCm)
{
	FFuelVehicleHit Hit;
	if (Colliders.Num() == 0) return Hit;
	const float CarRadiusCm = FMath::Clamp(HalfWidthM, 0.55f, 1.35f) * 100.f * 0.90f;
	const FVector PosCm = PosM * 100.f;
	const FVector VelCm = VelM * 100.f;
	FVector Fwd = RotQ.GetForwardVector();
	Fwd.Z = 0.f;
	if (!Fwd.Normalize()) Fwd = FVector::ForwardVector;
	const float Offsets[3] = { FrontM * 100.f * 0.62f, 0.f, RearM * 100.f * 0.62f };
	// ── 车体高度带 [Z-85cm, Z+105cm]：碰撞体竖直范围不相交直接跳过（树冠/高架上方不参与）──
	const float CarZLow = PosCm.Z - 85.f;
	const float CarZHigh = PosCm.Z + 105.f;
	const float ReachExtra = FMath::Max(FMath::Abs(FrontM), FMath::Abs(RearM)) * 100.f;

	// P75：优先用由车身网格轮廓生成的低多边形凸包（本地 XY → 世界 XY，cm）做精确碰撞；无凸包时回退旧的 3 圆近似。
	FuelCollision2D::FPoly HullWorld;
	bool bUseHull = HullLocalCm && HullLocalCm->Num() >= 3;
	float HullBoundCm = CarRadiusCm + ReachExtra;
	if (bUseHull)
	{
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
		float R2 = 0.f;
		HullWorld.Reserve(HullLocalCm->Num());
		for (const FVector2D& L : *HullLocalCm)
		{
			HullWorld.Add(FVector2D(PosCm.X + Fwd.X * L.X + Right.X * L.Y, PosCm.Y + Fwd.Y * L.X + Right.Y * L.Y));
			R2 = FMath::Max(R2, (float)L.SizeSquared());
		}
		HullBoundCm = FMath::Sqrt(R2);
		if (HullBoundCm < 40.f) bUseHull = false;
	}

	float BestPen = 0.f;
	FVector BestNormal = FVector::ZeroVector;
	int32 BestCol = -1;
	FVector BestContact = FVector::ZeroVector;

	// P100 collision LOD: only test colliders whose cell overlaps the car hull reach (+ cell size), plus huge bodies.
	TArray<int32, TInlineAllocator<64>> Cand;
	QueryColliderGrid((float)PosCm.X, (float)PosCm.Y, bUseHull ? HullBoundCm : (CarRadiusCm + ReachExtra), Cand);
	for (int32 CandI = 0; CandI < Cand.Num(); ++CandI)
	{
		const int32 CI = Cand[CandI];
		if (!Colliders.IsValidIndex(CI)) continue;
		const FFuelCollider& C = Colliders[CI];
		if (!C.bEnabled) continue;
		if (C.ZMax < CarZLow || C.ZMin > CarZHigh) continue;
		const float DX = PosCm.X - C.Center.X;
		const float DY = PosCm.Y - C.Center.Y;
		const float Reach = C.BoundRadius + (bUseHull ? HullBoundCm : (CarRadiusCm + ReachExtra));
		if (DX * DX + DY * DY > Reach * Reach) continue;
		if (bUseHull)
		{
			// ── P75 低多边形轮廓碰撞：圆柱 → 凸多边形 vs 圆；有向盒 → 凸多边形 vs 凸多边形 SAT ──
			float Pen = 0.f;
			FVector2D N2(0.f, 0.f);
			FVector2D Contact2(0.f, 0.f);
			bool bHit;
			if (C.bRound)
			{
				bHit = FuelCollision2D::PolyVsCircle(HullWorld, FVector2D(C.Center.X, C.Center.Y), C.HalfExt.X, N2, Pen, Contact2);
			}
			else
			{
				FuelCollision2D::FPoly Box;
				FuelCollision2D::MakeBoxPoly(FVector2D(C.Center.X, C.Center.Y), C.HalfExt.X, C.HalfExt.Y, C.YawRad, Box);
				bHit = FuelCollision2D::ConvexOverlap(HullWorld, Box, N2, Pen, Contact2);
			}
			if (bHit && Pen > BestPen)
			{
				BestPen = Pen;
				BestNormal = FVector(N2.X, N2.Y, 0.f);
				BestCol = CI;
				BestContact = FVector(Contact2.X, Contact2.Y, 0.f);
			}
			continue;
		}
		for (int32 W = 0; W < 3; ++W)
		{
			const FVector Circle = PosCm + Fwd * Offsets[W];
			float Pen = 0.f;
			FVector N = FVector::ZeroVector;
			FVector Contact = FVector::ZeroVector;
			if (C.bRound)
			{
				const float R = C.HalfExt.X;
				const float EX = Circle.X - C.Center.X;
				const float EY = Circle.Y - C.Center.Y;
				const float D2 = EX * EX + EY * EY;
				const float Sum = R + CarRadiusCm;
				if (D2 >= Sum * Sum) continue;
				const float D = FMath::Sqrt(D2);
				if (D > 1.f)
				{
					N = FVector(EX / D, EY / D, 0.f);
					Pen = Sum - D;
					Contact = FVector(C.Center.X + N.X * R, C.Center.Y + N.Y * R, 0.f);
				}
				else
				{
					N = Fwd;
					Pen = Sum;
					Contact = FVector(C.Center.X, C.Center.Y, 0.f);
				}
			}
			else
			{
				const float cs = FMath::Cos(C.YawRad);
				const float sn = FMath::Sin(C.YawRad);
				const float RX = Circle.X - C.Center.X;
				const float RY = Circle.Y - C.Center.Y;
				// world -> collider local (inverse yaw)
				const float LX = RX * cs + RY * sn;
				const float LY = -RX * sn + RY * cs;
				const float HX = C.HalfExt.X;
				const float HY = C.HalfExt.Y;
				const float QX = FMath::Clamp(LX, -HX, HX);
				const float QY = FMath::Clamp(LY, -HY, HY);
				const float DiffX = LX - QX;
				const float DiffY = LY - QY;
				const float D2 = DiffX * DiffX + DiffY * DiffY;
				float NLX = 0.f, NLY = 0.f;
				if (D2 > 1.f)
				{
					if (D2 >= CarRadiusCm * CarRadiusCm) continue;
					const float D = FMath::Sqrt(D2);
					NLX = DiffX / D;
					NLY = DiffY / D;
					Pen = CarRadiusCm - D;
				}
				else
				{
					// Circle centre is inside the box: leave through the nearest face.
					// ── 圆心落在盒内：比较到 X/Y 两对面距离，选最近面作为推出法向；穿透 = 该面距离 + 车圆半径 ──
					const float PX = HX - FMath::Abs(LX);
					const float PY = HY - FMath::Abs(LY);
					if (PX < PY) { NLX = LX >= 0.f ? 1.f : -1.f; Pen = PX + CarRadiusCm; }
					else { NLY = LY >= 0.f ? 1.f : -1.f; Pen = PY + CarRadiusCm; }
				}
				// local -> world (forward yaw)
				N = FVector(NLX * cs - NLY * sn, NLX * sn + NLY * cs, 0.f);
				Contact = FVector(C.Center.X + QX * cs - QY * sn, C.Center.Y + QX * sn + QY * cs, 0.f);
			}
			if (Pen > BestPen)
			{
				BestPen = Pen;
				BestNormal = N;
				BestCol = CI;
				BestContact = Contact;
			}
		}
	}
	if (BestCol < 0 || BestPen <= 0.f || BestNormal.IsNearlyZero()) return Hit;

	FFuelCollider& C = Colliders[BestCol];
	BestContact.Z = FMath::Clamp(PosCm.Z - 5.f, C.ZMin, C.ZMax);

	// Push the chassis out of the collider.
	// ── 把车身沿法向推出穿透量（cm→m）；接触点 Z 夹在碰撞体竖直范围内 ──
	PosM += BestNormal * (BestPen * 0.01f);
	const FVector ContactM = BestContact * 0.01f;
	const FVector R = ContactM - PosM;
	const FVector Vc = VelM + FVector::CrossProduct(OmegaW, R);
	const float Vn = FVector::DotProduct(Vc, BestNormal);
	const float ImpactMps = FMath::Max(0.f, -Vn);
	Hit.ImpactMps = ImpactMps;
	// ── 法向相对速度非负（正在分离）：本步不施加冲量，仅保留推出与撞击速度统计 ──
	if (Vn >= 0.f) return Hit;

	// ── 分支 A：可撞飞小道具——击飞道具并按质量比轻微减速，附加少量偏航角速度，撞击 >2m/s 冒尘 ──
	if (C.KnockIdx >= 0 && Knockables.IsValidIndex(C.KnockIdx))
	{
		// Small knockable prop: launch it and let the car carry on with a small speed penalty.
		const float PropMass = Knockables[C.KnockIdx].MassKg;
		KnockProp(C.KnockIdx, BestNormal, ImpactMps * 100.f, BestContact, VelCm);
		const float Slow = FMath::Clamp(PropMass / (PropMass + MassKg) * 0.55f, 0.01f, 0.30f);
		VelM *= (1.f - Slow);
		OmegaW.Z += FMath::Clamp(FVector::CrossProduct(R, BestNormal).Z, -1.f, 1.f) * ImpactMps * 0.02f;
		Hit.bPropKnocked = true;
		if (ImpactMps > 2.f)
		{
			for (int32 I = 0; I < 2; ++I)
			{
				SpawnDustPuff(BestContact + FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-25.f, 25.f), 20.f),
					VelCm * 0.15f + FVector(FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(50.f, 140.f)), 0.8f, 26.f, 150.f);
			}
		}
	}
	else
	{
		// P26: a hard hit on a scatter tree uproots it (topples about the trunk base + flies with the car's momentum)
		// instead of bouncing the car off an immovable wall; only a light tap still bounces.
		// ── 分支 B：P26 可撞断的流式树——硬撞直接连根撞断，车辆损失 10% 速度并继续前进，不当作不可移动的墙反弹 ──
		if (C.TreeIdx >= 0 && TryKnockTree(C.TreeIdx, BestNormal, ImpactMps, VelCm, BestContact))
		{
			Hit.bStaticHit = true;
			VelM *= 0.90f;
			return Hit;
		}
		// Solid collider: bounce, scrub speed and (for off-centre hits) spin the car.
		Hit.HitCol = BestCol;
		Hit.HitCenterCm = C.Center;
		Hit.HitRadiusCm = C.bRound ? C.HalfExt.X : FMath::Max(C.HalfExt.X, C.HalfExt.Y);
		Hit.HitZMinCm = C.ZMin;
		Hit.HitZMaxCm = C.ZMax;
		// ── 分支 C：实心碰撞体——法向反射（弹性 0.22）、切向摩擦 12%、按偏心力矩施加角冲量（钳制 2.4rad/s）；记录命中信息 ──
		const float Restitution = 0.22f;
		const FVector Vt = Vc - BestNormal * Vn;
		VelM -= BestNormal * ((1.f + Restitution) * Vn);
		VelM -= Vt * 0.12f;
		const FVector TorqueImp = FVector::CrossProduct(R, BestNormal) * (ImpactMps * MassKg * 0.20f);
		const FVector TorqueLocal = RotQ.UnrotateVector(TorqueImp);
		const float InertiaScalar = FMath::Max(MassKg * 1.5f, 100.f);
		FVector DL = RotQ.RotateVector(TorqueLocal / InertiaScalar);
		const float DLMax = 2.4f;
		if (DL.SizeSquared() > DLMax * DLMax) DL = DL.GetSafeNormal() * DLMax;
		OmegaW += DL;
		Hit.bStaticHit = true;
		if (ImpactMps > 3.f)
		{
			const int32 Puffs = 3 + FMath::Clamp((int32)(ImpactMps * 0.25f), 0, 4);
			for (int32 I = 0; I < Puffs; ++I)
			{
				const FVector PV = BestNormal * FMath::FRandRange(60.f, 220.f) + VelCm * 0.12f + FVector(0.f, 0.f, FMath::FRandRange(60.f, 200.f));
				SpawnDustPuff(BestContact + FVector(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(5.f, 40.f)),
					PV, FMath::FRandRange(0.6f, 1.1f), 34.f, FMath::FRandRange(170.f, 280.f));
			}
		}
	}
	// (P25 QA hit logging now lives in AFuelVehicle::UpdatePhysics so it only reports the PLAYER's own hits:
	//  AI cars call this function too and their boulder hits were being mistaken for the player's.)
	return Hit;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::GatherNearbyObstacles（P97 AI 自主避障）
// 作用：把水平 MaxDistCm、竖直 [ZMinCm, ZMaxCm] 范围内的已启用实心碰撞体收集为轻量障碍描述，供 AI 车前瞻绕行/刹车。
//       可碾压的小草/碎石不在此列（车可压过，无需避让）；树、巨石、崖壁、建筑、门架立柱等实心碰撞体都会返回。
// ----------------------------------------------------------------------------
int32 AFuelWorld::GatherNearbyObstacles(const FVector& CenterCm, float MaxDistCm, float ZMinCm, float ZMaxCm, TArray<FFuelObstacleInfo>& Out) const
{
	const float MaxDistSq = MaxDistCm * MaxDistCm;
	TArray<int32, TInlineAllocator<64>> Cand;
	QueryColliderGrid((float)CenterCm.X, (float)CenterCm.Y, MaxDistCm + 400.f, Cand);
	for (int32 CandI = 0; CandI < Cand.Num(); ++CandI)
	{
		const int32 CI = Cand[CandI];
		if (!Colliders.IsValidIndex(CI)) continue;
		const FFuelCollider& C = Colliders[CI];
		if (!C.bEnabled) continue;
		if (C.ZMax < ZMinCm || C.ZMin > ZMaxCm) continue;
		const float DX = (float)C.Center.X - (float)CenterCm.X;
		const float DY = (float)C.Center.Y - (float)CenterCm.Y;
		const float Reach = MaxDistCm + C.BoundRadius;
		if (DX * DX + DY * DY > Reach * Reach) continue;
		if (DX * DX + DY * DY > MaxDistSq && C.BoundRadius <= 1.f) continue;
		FFuelObstacleInfo O;
		O.Center = FVector2D(C.Center.X, C.Center.Y);
		O.bRound = C.bRound;
		O.HalfX = C.bRound ? FMath::Max(C.HalfExt.X, 5.f) : FMath::Max(C.HalfExt.X, 5.f);
		O.HalfY = C.bRound ? O.HalfX : FMath::Max(C.HalfExt.Y, 5.f);
		O.YawRad = C.YawRad;
		Out.Add(O);
	}
	return Out.Num();
}
