// ============================================================================
// 文件：FuelWorldMaterials.cpp
// 所属模块：世界（World 材质工厂与道具生成）
// 文件职责：
//   - GetPaletteMID：按材质槽名关键字（neon/light/rock/foliage/trunk/rust/metal/concrete/plaster/terracotta/palm/glass/fabric/tire...）
//     从 M_FuelParam 母材质创建/缓存调色板 MID（每个唯一“键+颜色+雪盖”组合只建一次）；bld 开头的建筑槽位改走 PBR 材质；
//   - GetBuildingPBRMID：城市建筑墙体的 Poly Haven PBR 材质（M_BuildingPBR）：每组墙体材质（plaster/terracotta/sandstone/
//     white/concrete）加载 Base/Normal/Rough/AO/Height 五张贴图，配 Tint（提亮日晒褪色墙色）、UVMul（3m 盒式 UV→真实世界覆盖）、
//     粗糙度倍率、AO 强度与 P20 墙体视差深度，每组只建一个共享 MID；
//   - GetSignMID：路牌/横幅/广告牌/人群/终点旗/护栏/旗帜贴图材质（M_Sign），按槽名与 Variant 选贴图；
//   - ApplyPalette：遍历静态网格组件的全部材质槽，sign* 槽走 GetSignMID，其余走 GetPaletteMID（无槽位时退化为单 Rock 材质）；
//   - SpawnPropAt / SpawnProp：生成独立静态网格道具组件（Movable、不投影碰撞、挂场景根、套调色板、登记到 PropComponents）；
//     SpawnProp 额外自动贴合地形高度（西奈区域用西奈渲染高度，否则用主世界高度）。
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

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::GetPaletteMID
// 作用：获取（或创建并缓存）指定材质槽的调色板材质实例。槽名先转小写，缓存键包含键名、岩色 RGBA、霓虹色 RGB 与雪盖开关，
//   相同组合复用同一 MID，避免材质实例爆炸。bld* 槽位（建筑墙体）优先转交 GetBuildingPBRMID 使用带贴图的 PBR 材质。
// 参数：InKey 材质槽名；RockColor 岩石/通用主色；NeonColor 霓虹/自发光色；bSnowCap 雪盖开关（影响 rockcap/snow/foliage 配色）。
// 返回：MID；ParamMaster 缺失时返回 nullptr。
// ----------------------------------------------------------------------------
UMaterialInstanceDynamic* AFuelWorld::GetPaletteMID(const FString& InKey, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap)
{
	const FString Key = InKey.ToLower();
	// ── 缓存键：键名 + 岩色 RGBA + 霓虹色 RGB + 雪盖标志（两位小数精度）──
	const FString CacheKey = FString::Printf(TEXT("%s|%.2f%.2f%.2f%.2f|%.2f%.2f%.2f|%d"), *Key, RockColor.R, RockColor.G, RockColor.B, RockColor.A, NeonColor.R, NeonColor.G, NeonColor.B, bSnowCap ? 1 : 0);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	// City building wall slots ('BldPlaster', 'BldTerracotta', 'BldWhite', 'BldSandstone', 'BldConcrete') get the
	// textured Poly Haven PBR material instead of the flat palette colour.
	// ── 建筑墙体槽位（BldPlaster/BldTerracotta/BldWhite/BldSandstone/BldConcrete）走带贴图的 Poly Haven PBR 材质 ──
	if (Key.StartsWith(TEXT("bld")))
	{
		if (UMaterialInstanceDynamic* BldMID = GetBuildingPBRMID(Key))
		{
			MIDCache.Add(CacheKey, BldMID);
			return BldMID;
		}
	}
	if (!ParamMaster) ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	if (!ParamMaster) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ParamMaster, this);
	FLinearColor C(0.3f, 0.28f, 0.24f, 1.f);
	float Metallic = 0.f, Rough = 0.82f, Emissive = 0.f;

	// ── 按槽名关键字决定基础色/金属度/粗糙度/自发光强度（霓虹、灯、岩顶、岩石、植被、仙人掌/灌木、树干、锈铁、金属、混凝土、
	// 灰泥、赤陶、遮阳布、棕榈、白漆、玻璃/太阳能板、黄色漆、帆布、轮胎/橡胶、缆线……）──
	if (Key.Contains(TEXT("neon")) || Key.Contains(TEXT("glow")) || Key.Contains(TEXT("emissive")))
	{
		C = NeonColor; Metallic = 0.1f; Rough = 0.25f; Emissive = 18.f;
	}
	else if (Key.Contains(TEXT("light")))
	{
		C = FLinearColor(1.f, 0.9f, 0.72f); Metallic = 0.f; Rough = 0.22f; Emissive = 11.f;
	}
	else if (Key.Contains(TEXT("rockcap")) || Key.Contains(TEXT("snow")))
	{
		C = bSnowCap ? FLinearColor(0.80f, 0.86f, 0.95f) : RockColor; Metallic = 0.f; Rough = bSnowCap ? 0.72f : 0.88f;
	}
	else if (Key.Contains(TEXT("rock")))
	{
		C = RockColor; Metallic = 0.f; Rough = 0.88f;
	}
	else if (Key.Contains(TEXT("foliage")) || Key.Contains(TEXT("leaf")) || Key.Contains(TEXT("pine")))
	{
		C = bSnowCap ? FLinearColor(0.28f, 0.4f, 0.43f) : FLinearColor(0.028f, 0.125f, 0.04f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("cactus")) || Key.Contains(TEXT("scrub")) || Key.Contains(TEXT("plant")))
	{
		C = FLinearColor(0.075f, 0.22f, 0.065f); Metallic = 0.f; Rough = 0.78f;
	}
	else if (Key.Contains(TEXT("trunk")) || Key.Contains(TEXT("wood")))
	{
		C = FLinearColor(0.115f, 0.058f, 0.025f); Metallic = 0.f; Rough = 0.86f;
	}
	else if (Key.Contains(TEXT("rust")))
	{
		C = FLinearColor(0.275f, 0.068f, 0.018f); Metallic = 0.55f; Rough = 0.68f;
	}
	else if (Key.Contains(TEXT("metal")) || Key.Contains(TEXT("steel")) || Key.Contains(TEXT("iron")))
	{
		C = FLinearColor(0.065f, 0.075f, 0.085f); Metallic = 0.9f; Rough = 0.38f;
	}
	else if (Key.Contains(TEXT("concrete")) || Key.Contains(TEXT("cement")))
	{
		C = FLinearColor(0.33f, 0.31f, 0.27f); Metallic = 0.f; Rough = 0.9f;
	}
	else if (Key.Contains(TEXT("plaster")))
	{
		C = FLinearColor(0.78f, 0.64f, 0.44f); Metallic = 0.f; Rough = 0.86f;
	}
	else if (Key.Contains(TEXT("terracotta")))
	{
		C = FLinearColor(0.56f, 0.25f, 0.12f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("awn")) || Key.Contains(TEXT("canvas")))
	{
		C = FLinearColor(0.82f, 0.78f, 0.68f); Metallic = 0.f; Rough = 0.85f;
	}
	else if (Key.Contains(TEXT("palm")))
	{
		C = FLinearColor(0.12f, 0.30f, 0.09f); Metallic = 0.f; Rough = 0.78f;
	}
	else if (Key.Contains(TEXT("white")))
	{
		C = FLinearColor(0.82f, 0.82f, 0.78f); Metallic = 0.1f; Rough = 0.42f;
	}
	else if (Key.Contains(TEXT("glass")) || Key.Contains(TEXT("solar")))
	{
		C = FLinearColor(0.015f, 0.035f, 0.07f); Metallic = 0.85f; Rough = 0.12f;
	}
	else if (Key.Contains(TEXT("yellow")))
	{
		C = FLinearColor(0.86f, 0.56f, 0.02f); Metallic = 0.25f; Rough = 0.42f;
	}
	else if (Key.Contains(TEXT("fabric")) || Key.Contains(TEXT("tarp")))
	{
		C = FLinearColor(NeonColor.R * 0.55f + 0.12f, NeonColor.G * 0.45f + 0.02f, NeonColor.B * 0.4f + 0.01f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("tire")) || Key.Contains(TEXT("rubber")))
	{
		C = FLinearColor(0.015f, 0.015f, 0.017f); Metallic = 0.f; Rough = 0.9f;
	}
	else if (Key.Contains(TEXT("cable")))
	{
		C = FLinearColor(0.03f, 0.03f, 0.035f); Metallic = 0.4f; Rough = 0.6f;
	}

	// ── 把颜色/金属度/粗糙度/自发光写入 MID（M_FuelParam 的 EmissiveColor 与 BaseColor 共用 C，强度由 EmissiveStrength 控制）──
	MID->SetVectorParameterValue(TEXT("BaseColor"), C);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
	MID->SetVectorParameterValue(TEXT("EmissiveColor"), C);
	// ── 写入自发光强度并加入 MID 缓存与调色板实例列表 ──
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), Emissive);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	return MID;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::GetBuildingPBRMID
// 作用：获取（或创建并缓存）城市建筑墙体的 PBR 材质实例。每种墙体材质组一个共享 MID（缓存键 bpbr|<SetName>）：
//   plaster 灰泥 / terracotta 赤陶 / sandstone 砂岩 / white 白色涂料 / concrete 混凝土；
//   每组配置 Tint（>1 提亮风化 PBR 反照率到沙姆沙伊赫日晒褪色立面值，同时保留纹理颗粒与法线细节）、UVMul（把建筑网格烘焙的
//   3m 盒式 UV 换算到 Poly Haven 贴图的真实世界覆盖）、RoughMul、Specular、Metallic 与 P20 视差深度 ParallaxDepth。
// 参数：InKey 小写材质槽名；无法识别的键返回 nullptr（调用方回退到普通调色板）。
// ----------------------------------------------------------------------------
UMaterialInstanceDynamic* AFuelWorld::GetBuildingPBRMID(const FString& InKey)
{
	// One shared MID per wall set: UVMul converts the 3 m box-UV grid baked into the building meshes to the real
	// world coverage of each Poly Haven texture (3.0 / 2.0 / 2.0 / 3.0 / 2.1 m per tile).
	const FString Key = InKey.ToLower();
	FString SetName, TexPrefix;
	FLinearColor Tint(1.f, 1.f, 1.f, 1.f);
	float UVMul = 1.f, RoughMul = 1.f, Spec = 0.35f, Metallic = 0.f, ParallaxDepth = 0.02f;
	// Tints > 1 lift the weathered Poly Haven albedos (linear mean measured from the 2K diffuse maps: plaster 0.23/0.16/0.09,
	// terracotta 0.31/0.14/0.08, white render 0.44/0.40/0.34, sandstone 0.10/0.10/0.08, concrete 0.18/0.17/0.13) to sun-bleached
	// Sharm El-Sheikh facade values while keeping their grain and normal detail.
	if (Key.Contains(TEXT("plaster")))
	{
		// ── 五种墙体材质组的参数表（组名、贴图前缀 T_Sinai_Wall*、Tint、UVMul、粗糙度倍率、高光、视差深度）──
		SetName = TEXT("plaster"); TexPrefix = TEXT("T_Sinai_WallPlaster"); Tint = FLinearColor(1.45f, 1.40f, 1.32f); UVMul = 1.0f; Spec = 0.32f; ParallaxDepth = 0.012f;
	}
	else if (Key.Contains(TEXT("terracotta")))
	{
		SetName = TEXT("terracotta"); TexPrefix = TEXT("T_Sinai_WallTerracotta"); Tint = FLinearColor(0.99f, 0.94f, 0.90f); UVMul = 1.5f; Spec = 0.32f; ParallaxDepth = 0.020f;
	}
	else if (Key.Contains(TEXT("sandstone")) || Key.Contains(TEXT("stone")))
	{
		SetName = TEXT("sandstone"); TexPrefix = TEXT("T_Sinai_WallSandstone"); Tint = FLinearColor(2.20f, 2.00f, 1.62f); UVMul = 1.0f; Spec = 0.34f; ParallaxDepth = 0.055f;
	}
	else if (Key.Contains(TEXT("white")))
	{
		SetName = TEXT("white"); TexPrefix = TEXT("T_Sinai_WallWhite"); Tint = FLinearColor(1.0f, 0.99f, 0.96f); UVMul = 1.5f; RoughMul = 1.05f; Spec = 0.38f; ParallaxDepth = 0.010f;
	}
	else if (Key.Contains(TEXT("concrete")) || Key.Contains(TEXT("cement")))
	{
		SetName = TEXT("concrete"); TexPrefix = TEXT("T_Sinai_WallConcrete"); Tint = FLinearColor(1.70f, 1.65f, 1.55f); UVMul = 1.5f; Spec = 0.30f; ParallaxDepth = 0.018f;
	}
	else
	{
		return nullptr;
	}

	const FString CacheKey = FString::Printf(TEXT("bpbr|%s"), *SetName);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	// ── 加载 PBR 墙体母材质 M_BuildingPBR（缺失则告警并返回 nullptr）──
	if (!BuildingPBRMaster) BuildingPBRMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_BuildingPBR.M_BuildingPBR"));
	if (!BuildingPBRMaster)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing M_BuildingPBR master material"));
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BuildingPBRMaster, this);
	// ── 按后缀加载 5 张贴图并绑定：BaseTex 反照率、NormalTex 法线(_N)、RoughTex 粗糙度(_R)、AOTex 环境光遮蔽(_AO)、HeightTex 高度(_H) ──
	auto SetTex = [MID, &TexPrefix](const TCHAR* Param, const FString& Suffix)
	{
		const FString TexName = TexPrefix + Suffix;
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName)))
		{
			MID->SetTextureParameterValue(Param, Tex);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing building wall texture: %s"), *TexName);
		}
	};
	SetTex(TEXT("BaseTex"), TEXT(""));
	SetTex(TEXT("NormalTex"), TEXT("_N"));
	SetTex(TEXT("RoughTex"), TEXT("_R"));
	SetTex(TEXT("AOTex"), TEXT("_AO"));
		SetTex(TEXT("HeightTex"), TEXT("_H")); // P20 wall parallax: Poly Haven displacement map (import_height_maps.py)
	MID->SetVectorParameterValue(TEXT("Tint"), Tint);
	MID->SetScalarParameterValue(TEXT("UVMul"), UVMul);
	MID->SetScalarParameterValue(TEXT("RoughMul"), RoughMul);
	// ── 写入 Tint/UVMul/RoughMul/AO 强度/视差深度（Parallax=1 开启）以及高光/金属度 ──
	MID->SetScalarParameterValue(TEXT("AOStrength"), 0.78f);
		MID->SetScalarParameterValue(TEXT("ParallaxDepth"), ParallaxDepth);
		MID->SetScalarParameterValue(TEXT("Parallax"), 1.f);
	MID->SetScalarParameterValue(TEXT("Specular"), Spec);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Building PBR MID: set=%s uvMul=%.2f tint=(%.2f,%.2f,%.2f)"), *SetName, UVMul, Tint.R, Tint.G, Tint.B);
	return MID;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::GetSignMID
// 作用：获取（或创建并缓存）路牌类贴图材质（母材质 M_Sign，参数 Tex 为贴图，EmissiveStrength=0.35 轻微自发光让标志在夜里可读）。
// 贴图选择规则：signbanner -> T_Sinai_Banner_SS<1..10>（赛段横幅）；signboard -> Variant>=100 时 T_Sinai_Sponsor_<0..5>，
//   否则 T_Sinai_Board_SS<2..9>（赛段广告牌）；signsponsor<数字> -> T_Sinai_Sponsor_<数字>；signcrowd -> 人群贴图；
//   signcheck -> 终点检查旗；signstripe -> 护栏条纹；signflag -> 旗帜。无法识别的槽名返回 nullptr。
// ----------------------------------------------------------------------------
UMaterialInstanceDynamic* AFuelWorld::GetSignMID(const FString& InSlotKey, int32 Variant)
{
	FString TexName;
	// ── 按槽名前缀与 Variant 选择路牌/横幅/赞助商/旗帜贴图名 ──
	if (InSlotKey.StartsWith(TEXT("signbanner")))
	{
		const int32 K = FMath::Clamp(Variant, 0, FuelConst::SinaiStageCount - 1);
		TexName = FString::Printf(TEXT("T_Sinai_Banner_SS%d"), K + 1);
	}
	else if (InSlotKey.StartsWith(TEXT("signboard")))
	{
		if (Variant >= 100)
		{
			TexName = FString::Printf(TEXT("T_Sinai_Sponsor_%d"), FMath::Clamp(Variant - 100, 0, 5));
		}
		else
		{
			const int32 K = FMath::Clamp(Variant < 0 ? 1 : Variant, 1, 8); // boards exist for SS2..SS9
			TexName = FString::Printf(TEXT("T_Sinai_Board_SS%d"), K + 1);
		}
	}
	else if (InSlotKey.StartsWith(TEXT("signsponsor")))
	{
		int32 Sp = 0;
		for (int32 I = 0; I < InSlotKey.Len(); ++I)
		{
			if (InSlotKey[I] >= TEXT('0') && InSlotKey[I] <= TEXT('9')) Sp = InSlotKey[I] - TEXT('0');
		}
		TexName = FString::Printf(TEXT("T_Sinai_Sponsor_%d"), FMath::Clamp(Sp, 0, 5));
	}
	else if (InSlotKey.StartsWith(TEXT("signcrowd"))) TexName = TEXT("T_Sinai_Crowd");
	else if (InSlotKey.StartsWith(TEXT("signcheck"))) TexName = TEXT("T_Sinai_CheckFlag");
	else if (InSlotKey.StartsWith(TEXT("signstripe"))) TexName = TEXT("T_Sinai_Barrier");
	else if (InSlotKey.StartsWith(TEXT("signflag"))) TexName = TEXT("T_Sinai_Flag");
	else return nullptr;

	const FString CacheKey = FString::Printf(TEXT("sign|%s"), *TexName);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	// ── 加载路牌母材质 M_Sign（缓存键 sign|<贴图名>）──
	if (!SignMaster) SignMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Sign.M_Sign"));
	if (!SignMaster) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SignMaster, this);
	if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName)))
	{
		MID->SetTextureParameterValue(TEXT("Tex"), Tex);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing sign texture: %s"), *TexName);
	}
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), 0.35f);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	return MID;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ApplyPalette
// 作用：给静态网格组件的每个材质槽套用调色板材质：sign* 槽走 GetSignMID（贴图材质），其余槽走 GetPaletteMID；
//   若组件没有任何材质槽，则给 0 号槽套用 Rock 调色板材质兜底。
// 参数：Comp 目标组件；RockColor / NeonColor / bSnowCap 同 GetPaletteMID；SignVariant 路牌贴图变体号。
// ----------------------------------------------------------------------------
void AFuelWorld::ApplyPalette(UStaticMeshComponent* Comp, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant)
{
	if (!Comp) return;
	TArray<FName> Slots = Comp->GetMaterialSlotNames();
	if (Slots.Num() == 0)
	{
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(TEXT("Rock"), RockColor, NeonColor, bSnowCap)) Comp->SetMaterial(0, MID);
		return;
	}
	for (int32 I = 0; I < Slots.Num(); ++I)
	{
		const FString Key = FuelWorldLocal::SlotKey(Slots[I]);
		// ── sign 开头的材质槽走路牌贴图材质 ──
		if (Key.StartsWith(TEXT("sign")))
		{
			if (UMaterialInstanceDynamic* SMID = GetSignMID(Key, SignVariant)) Comp->SetMaterial(I, SMID);
			continue;
		}
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(Key, RockColor, NeonColor, bSnowCap))
		{
			Comp->SetMaterial(I, MID);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SpawnPropAt
// 作用：按资源路径生成一个独立静态网格道具组件：加载网格（缺失告警返回 nullptr）→ NewObject 并 AddInstanceComponent、
//   挂到 SceneRoot、注册组件 → 设置世界位置/旋转/统一缩放 → 套用调色板材质 → 加入 PropComponents 列表（供碰撞注册与 QA）。
// 说明：组件设为 Movable、关闭引擎碰撞（碰撞完全由 AFuelWorld 的解析式碰撞注册表负责）、不产生重叠事件、投射阴影。
// ----------------------------------------------------------------------------
UStaticMeshComponent* AFuelWorld::SpawnPropAt(const FString& AssetPath, const FVector& PosCm, const FRotator& Rot, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant)
{
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *AssetPath);
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing prop mesh: %s"), *AssetPath);
		return nullptr;
	}
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None);
	C->SetStaticMesh(SM);
	C->SetMobility(EComponentMobility::Movable);
	// ── 关闭组件自身碰撞（由解析式碰撞注册表处理），不生成重叠事件，保留阴影投射 ──
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCastShadow(true);
	AddInstanceComponent(C);
	C->SetupAttachment(SceneRoot);
	C->RegisterComponent();
	C->SetWorldLocationAndRotation(PosCm, Rot);
	C->SetWorldScale3D(FVector(Scale));
	ApplyPalette(C, RockColor, NeonColor, bSnowCap, SignVariant);
	PropComponents.Add(C);
	return C;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SpawnProp
// 作用：SpawnPropAt 的便捷版本：在 (PosCm.X, PosCm.Y) 处查询地形高度（西奈区域用西奈渲染高度 SinaiMeshHeightCm，否则用
//   主世界高度 HeightCm），bOnGround=true 时把组件放在地形高度 + PosCm.Z 之上（保证不浮空/不陷地），朝向为 YawDeg+ExtraYaw。
// ----------------------------------------------------------------------------
UStaticMeshComponent* AFuelWorld::SpawnProp(const FString& AssetPath, const FVector& PosCm, float YawDeg, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bOnGround, float ExtraYaw, bool bSnowCap, int32 SignVariant)
{
	const float GZ = FFuelTerrain::IsSinaiX(PosCm.X) ? FFuelTerrain::SinaiMeshHeightCm(PosCm.X, PosCm.Y) : FFuelTerrain::HeightCm(PosCm.X, PosCm.Y);
	const FVector P(PosCm.X, PosCm.Y, bOnGround ? GZ + PosCm.Z : PosCm.Z);
	return SpawnPropAt(AssetPath, P, FRotator(0.f, YawDeg + ExtraYaw, 0.f), Scale, RockColor, NeonColor, bSnowCap, SignVariant);
}
