// ============================================================================
// 文件：FuelPrimeMap.h
// 所属模块：Prime Ridge 地图（自由漫游节庆中心 + Storm / Whiteout 赛道赛事）
// 文件职责：声明 AFuelPrimeMap Actor —— 只拥有“Prime Ridge”地图专属的资产：程序化地形网格 TerrainMesh、
//   3 条赛道路面带 RouteMeshes/RouteMIDs（Event 1..3；Event 0 属西奈地图）、节庆中心与地标道具、检查点信号柱
//   GatePylonL/R 及其球形碰撞体索引、燃料缓存 CacheComponents/CachePositions/CacheCollected 与群系散布 ISM。
//   共享服务（道具工厂 SpawnPropAt/SpawnProp、碰撞注册表、光照/天气/沙暴/粒子）仍由 AFuelWorld 提供。
//   AFuelWorld 为友元：P5 分帧构建时由 AFuelWorld::RunBuildStep 逐步驱动子构建函数。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "FuelPrimeMap.generated.h"

class AFuelWorld;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Prime Ridge world — the procedural "PR" maps (free-roam festival hub + the Storm / Whiteout circuit events 1..3
 * on the FFuelTerrain heightfield). Owns every asset that belongs to THOSE maps only: procedural terrain mesh,
 * circuit ribbons, festival props & landmarks, checkpoint flare pylons, fuel caches and biome scatter batches.
 * The Sinai desert rally (Event 0) lives in AFuelSinaiMap; AFuelWorld only provides shared services.
 */
UCLASS()
// ── AFuelPrimeMap：Prime Ridge 程序化世界 Actor（Event 1..3 赛道 + 节庆中心枢纽）；西奈沙漠拉力赛（Event 0）在 AFuelSinaiMap 中 ──
class FUELRACE_API AFuelPrimeMap : public AActor
{
	GENERATED_BODY()

public:
	AFuelPrimeMap();

	/** Builds the whole PR world. Host must be the AFuelWorld that owns this map (prop factory / collider registry). */
	// 函数：Build —— 构建整个 PR 世界；InHost 必须是拥有本地图的 AFuelWorld（提供道具工厂与碰撞注册表）──
	void Build(AFuelWorld* InHost);

	/** Route view visibility: Event -1 shows only ribbon 0 (menu backdrop), Event >= 0 shows the matching ribbon. */
	// 函数：ShowRoute —— 路线视图可见性：Event=-1 仅显示 0 号路线带（菜单背景），Event>=0 显示对应路线带 ──
	void ShowRoute(int32 EventIdx);

	/** Places the two checkpoint flare pylons on the active control point and arms/disarms their round colliders. */
	// 函数：UpdateCheckpointPylons —— 把两根检查点信号柱摆到当前控制点两侧并启用/禁用其碰撞体 ──
	void UpdateCheckpointPylons(int32 EventIdx, int32 ControlIdx, bool bVisible);

	// ---- Fuel caches (Prime Ridge hub collectibles; AFuelWorld forwards its public cache API here) ----
	// 函数：SetCachesVisible —— 按总开关 + 未收集状态刷新所有燃料缓存可见性 ──
	void SetCachesVisible(bool bVisible);
	// 函数：CollectCache —— 标记第 Index 个燃料缓存为已收集并隐藏其组件 ──
	void CollectCache(int32 Index);
	// 函数：SetCacheCollectedMask —— 从存档位掩码恢复各缓存收集状态（第 I 位对应第 I 个缓存）──
	void SetCacheCollectedMask(int32 Mask);
	// 缓存查询接口：全部缓存位置 / 指定序号缓存位置（越界返回零向量）/ 数量 / 散布 ISM 数量 ──
	const TArray<FVector>& GetCachePositions() const { return CachePositions; }
	// 返回第 Index 个燃料缓存的世界坐标（无效序号返回 FVector::ZeroVector）──
	FVector GetCachePosition(int32 Index) const;
	// 已成功创建的燃料缓存组件数量 ──
	int32 NumCaches() const { return CacheComponents.Num(); }
	// 群系散布 ISM 组件总数（调试/统计用）──
	int32 NumScatterComponents() const { return ScatterISMs.Num(); }

protected:
	// ── 友元：P5 分帧构建——AFuelWorld::RunBuildStep 每帧驱动一个子构建函数（BuildTerrain/BuildRouteRibbon/BuildProps/...）──
	friend class AFuelWorld; // P5 staged build: AFuelWorld::RunBuildStep drives the sub-builders one step per frame
	// ── 场景组件成员（UPROPERTY 保持引用防 GC）：根节点、地形网格、3 条路线带及其 MID、检查点信号柱、燃料缓存组件/位置/收集标记、散布 ISM、宿主 ──
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TerrainMesh;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> RouteMeshes;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RouteMIDs;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePylonL;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePylonR;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CacheComponents;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> ScatterISMs;
	UPROPERTY() TArray<FVector> CachePositions;
	UPROPERTY() TArray<bool> CacheCollected;
	UPROPERTY() TObjectPtr<AFuelWorld> Host;

	// ── 左右检查点信号柱在 Host->Colliders 中的索引（-1 表示尚未注册）──
	int32 PylonColliderL = -1;
	int32 PylonColliderR = -1;

	// ── 子构建函数：地形网格 / 指定赛事的路线带 / 节庆中心与地标道具及碰撞 / 燃料缓存 / 群系散布 ──
	void BuildTerrain();
	void BuildRouteRibbon(int32 EventIdx);
	void BuildProps();
	void BuildCaches();
	void BuildScatter();
	// 创建一个群系散布 ISM（加载网格、注册组件、按 MatKey 上色：Rock 走岩石 MID，否则 Host->ApplyPalette）──
	UInstancedStaticMeshComponent* MakeScatterISM(const FString& MeshPath, const FString& MatKey, const FLinearColor& RockColor, bool bSnowCap, const FLinearColor& FoliageColor = FLinearColor(0.05f, 0.14f, 0.035f));
	// 在 Prime Ridge 中心周围环形区域内按群系掩码随机撒 Count 个实例（避开赛道 MinTrackDistance 与中心 190m 空地，不浮空），
	// ColliderKind：0=无碰撞，1=巨石圆柱碰撞（0.75×包围半径），2=树干细圆柱碰撞（0.16×半径）──
	void ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance = 3000.f, int32 ColliderKind = 0);
};