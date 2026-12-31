// ============================================================================
// 文件：FuelDevMode.cpp
// 所属模块：开发者模式（自由视角漫游 / 问题标记 / 数据落盘 / 控制台命令）
// 文件职责：
//   - 自由视角相机：F9 进入/退出，独立 ACameraActor 作为 ViewTarget（不改车辆相机与 HUD 常规逻辑）；
//     WASD 平移、鼠标环视、Space/E 上升、Ctrl/Q/C 下降、Shift 加速（×8）、滚轮调速（默认 100 m/s，5..3000 m/s）；
//     退出时恢复玩家车为 ViewTarget。
//   - 问题标记：M 在准星方向做地形解析射线步进（命中地面则落在岩面/沙面，未命中取前方 50m 视线点），
//     记录分类、备注、QA 网格单元、海拔、离赛道距离、相机机位与时间；同时自动把当前画面截屏到
//     数据文件同级 Shots/ 目录并记录路径到标记的 shot 字段；N 轮换分类，Delete 删除选中/最近，
//     [ / ] 轮换选中并把相机跳回保存机位，G 显隐标记，F2 仍保留画质循环。
//   - 持久化：JSON 落盘到 Saved/DevMode/sinai_issues.json（可用 -DevDataFile=<路径> 覆盖），写临时文件后原子替换；
//     新增/删除/清空/分类切换立即保存，漫游中每 2 秒与 EndPlay 时保存相机位姿；加载损坏文件时改名备份不丢原数据。
//     JSON version=2（旧版 v1 的默认 12 m/s 速度自动升级为新默认 100 m/s）。
//   - 控制台命令：FuelDev [0|1]、FuelDevSpeed <m/s>、FuelDevMark <备注>、FuelDevGoto <id>、FuelDevClear、FuelDevList。
//   - 合成输入接口 DevSetSyntheticInput：供 AutoMode=36（dev）自动化 QA 驱动自由相机漫游。
// 说明：所有功能仅在非 Shipping 构建生效（Shipping 下为空实现）。
// ============================================================================

#include "FuelDevMode.h"
#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING

namespace
{
	// ── 自由相机速度档位：40km 地图漫游默认 100 m/s（约 360 km/h），Shift ×8，滚轮 1.25× 连续调节 ──
	constexpr float FuelDevSpeedDefault = 100.f;
	constexpr float FuelDevSpeedMin = 5.f;
	constexpr float FuelDevSpeedMax = 3000.f;
	constexpr float FuelDevShiftBoost = 8.f;
	constexpr float FuelDevWheelFactor = 1.25f;

	// ── 标记自动截图目录：与数据文件同级的 Shots/（默认 Saved/DevMode/Shots）──
	FString FuelDevResolveShotsDir(const FString& DataFile)
	{
		FString Dir = FPaths::GetPath(DataFile);
		if (Dir.IsEmpty()) Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("DevMode"));
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(Dir, TEXT("Shots")));
	}

	// ── 数据文件默认路径 / 命令行覆盖（-DevDataFile=<绝对或相对路径>）──
	void FuelDevResolveDataFile(FString& OutFile)
	{
		if (OutFile.IsEmpty())
		{
			FString Cli;
			if (FParse::Value(FCommandLine::Get(), TEXT("DevDataFile="), Cli) && !Cli.IsEmpty())
			{
				if (FPaths::IsRelative(Cli)) Cli = FPaths::Combine(FPaths::ProjectDir(), Cli);
				OutFile = FPaths::ConvertRelativePathToFull(Cli);
			}
			else
			{
				OutFile = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("DevMode"), TEXT("sinai_issues.json")));
			}
		}
	}

	// ── 地形解析射线步进：从相机沿视线逐步前进，找到第一处低于/等于地表的位置后二分细化 ──
	bool FuelDevRaycastGround(const FVector& Origin, const FVector& Dir, float MaxDist, FVector& OutPos)
	{
		if (Dir.Z > -0.015f) return false; // 平视/仰视不命中地面
		float T = 20.f;
		float PrevT = 0.f;
		float Step = 220.f;
		for (int32 I = 0; I < 160 && T < MaxDist; ++I)
		{
			const FVector P = Origin + Dir * T;
			const float G = FFuelTerrain::HeightCm(P.X, P.Y);
			if (P.Z <= G + 2.f)
			{
				float Lo = PrevT, Hi = T;
				for (int32 K = 0; K < 14; ++K)
				{
					const float Mid = (Lo + Hi) * 0.5f;
					const FVector Q = Origin + Dir * Mid;
					const float GQ = FFuelTerrain::HeightCm(Q.X, Q.Y);
					if (Q.Z <= GQ + 2.f) Hi = Mid; else Lo = Mid;
				}
				OutPos = Origin + Dir * Hi;
				OutPos.Z = FFuelTerrain::HeightCm(OutPos.X, OutPos.Y);
				return true;
			}
			PrevT = T;
			Step = FMath::Min(Step * 1.12f, 3200.f);
			T += Step;
		}
		return false;
	}
}

// ----------------------------------------------------------------------------
// 函数：LoadDevData —— 从 JSON 读取标记、设置与上次相机位姿；文件不存在则保持默认；解析失败把原文件改名备份后告警 ──
// ----------------------------------------------------------------------------
void AFuelPlayerController::LoadDevData()
{
	if (bDevDataLoaded) return;
	bDevDataLoaded = true;
	FuelDevResolveDataFile(DevDataFile);
	DevMarkers.Reset();
	DevNextMarkerId = 1;

	const bool bExists = IFileManager::Get().FileExists(*DevDataFile);
	if (!bExists)
	{
		UE_LOG(LogTemp, Display, TEXT("[FuelDev] data file not found yet, will create on first save: %s"), *DevDataFile);
		return;
	}
	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *DevDataFile))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelDev] failed to read %s"), *DevDataFile);
		return;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		const FString Backup = DevDataFile + TEXT(".corrupt");
		IFileManager::Get().Move(*Backup, *DevDataFile, true, true);
		UE_LOG(LogTemp, Warning, TEXT("[FuelDev] JSON parse failed, backed up to %s"), *Backup);
		return;
	}

	// ── 设置与上次相机 ──
	double Num = 0.0;
	if (Root->TryGetNumberField(TEXT("nextId"), Num)) DevNextMarkerId = FMath::Max(1, (int32)Num);
	// v1 的默认速度只有 12 m/s，40km 地图漫游过慢；读取旧文件时升级为新默认速度，v2 起按玩家滚轮/命令设置的值恢复
	int32 FileVersion = 1;
	Root->TryGetNumberField(TEXT("version"), Num);
	FileVersion = FMath::Max(1, (int32)Num);
	if (FileVersion < 2) DevSpeedMps = FuelDevSpeedDefault;
	const TSharedPtr<FJsonObject>* Settings = nullptr;
	if (Root->TryGetObjectField(TEXT("settings"), Settings) && Settings && Settings->IsValid())
	{
		if (FileVersion >= 2 && (*Settings)->TryGetNumberField(TEXT("speedMps"), Num))
		{
			DevSpeedMps = FMath::Clamp((float)Num, FuelDevSpeedMin, FuelDevSpeedMax);
		}
		int32 CatIdx = 0;
		if ((*Settings)->TryGetNumberField(TEXT("categoryIndex"), Num)) CatIdx = FMath::Clamp((int32)Num, 0, FuelDevCategoryCount() - 1);
		DevCategoryIndex = CatIdx;
		bool bShow = true;
		if ((*Settings)->TryGetBoolField(TEXT("showMarkers"), bShow)) bDevShowMarkers = bShow;
	}
	const TSharedPtr<FJsonObject>* LastCam = nullptr;
	if (Root->TryGetObjectField(TEXT("lastCamera"), LastCam) && LastCam && LastCam->IsValid())
	{
		double X = 0, Y = 0, Z = 0, Yaw = 0, Pitch = 0;
		(*LastCam)->TryGetNumberField(TEXT("camX"), X);
		(*LastCam)->TryGetNumberField(TEXT("camY"), Y);
		(*LastCam)->TryGetNumberField(TEXT("camZ"), Z);
		(*LastCam)->TryGetNumberField(TEXT("camYaw"), Yaw);
		(*LastCam)->TryGetNumberField(TEXT("camPitch"), Pitch);
		DevLastCamLoc = FVector(X, Y, Z);
		DevLastCamRot = FRotator(Pitch, Yaw, 0.0);
		DevCamLoc = DevLastCamLoc;
		DevCamRot = DevLastCamRot;
	}

	// ── 标记数组 ──
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (Root->TryGetArrayField(TEXT("markers"), Arr) && Arr)
	{
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			const TSharedPtr<FJsonObject>* ObjPtr = nullptr;
			if (!V.IsValid() || !V->TryGetObject(ObjPtr) || !ObjPtr || !ObjPtr->IsValid()) continue;
			const TSharedPtr<FJsonObject>& O = *ObjPtr;
			FFuelDevMarker M;
			double D = 0.0;
			if (O->TryGetNumberField(TEXT("id"), D)) M.Id = (int32)D;
			if (M.Id <= 0) M.Id = DevNextMarkerId;
			O->TryGetStringField(TEXT("category"), M.Category);
			if (M.Category.IsEmpty()) M.Category = FuelDevCategoryName(FuelDevCategoryCount() - 1);
			O->TryGetStringField(TEXT("note"), M.Note);
			O->TryGetStringField(TEXT("cell"), M.Cell);
			O->TryGetStringField(TEXT("createdAt"), M.CreatedAt);
			O->TryGetStringField(TEXT("shot"), M.Shot);
			if (O->TryGetNumberField(TEXT("stage"), D)) M.StageIdx = (int32)D;
			if (O->TryGetNumberField(TEXT("offRouteM"), D)) M.OffRouteM = (float)D;
			O->TryGetBoolField(TEXT("grounded"), M.bGrounded);
			double X = 0, Y = 0, Z = 0, Alt = 0, Yaw = 0, Pitch = 0;
			O->TryGetNumberField(TEXT("x"), X);
			O->TryGetNumberField(TEXT("y"), Y);
			O->TryGetNumberField(TEXT("z"), Z);
			if (O->TryGetNumberField(TEXT("altM"), Alt)) M.AltM = (float)Alt; else M.AltM = (float)(Z * 0.01);
			M.Pos = FVector(X, Y, Z);
			double CX = 0, CY = 0, CZ = 0;
			O->TryGetNumberField(TEXT("camX"), CX);
			O->TryGetNumberField(TEXT("camY"), CY);
			O->TryGetNumberField(TEXT("camZ"), CZ);
			O->TryGetNumberField(TEXT("camYaw"), Yaw);
			O->TryGetNumberField(TEXT("camPitch"), Pitch);
			M.CamPos = FVector(CX, CY, CZ);
			M.CamYaw = (float)Yaw;
			M.CamPitch = (float)Pitch;
			DevNextMarkerId = FMath::Max(DevNextMarkerId, M.Id + 1);
			DevMarkers.Add(M);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] loaded %d marker(s) from %s (nextId=%d, speed=%.1f m/s)"), DevMarkers.Num(), *DevDataFile, DevNextMarkerId, DevSpeedMps);
}

// ----------------------------------------------------------------------------
// 函数：SaveDevData —— 把标记/设置/相机位姿序列化为 JSON 写入临时文件后原子替换目标文件；bLog 控制是否输出保存日志 ──
// ----------------------------------------------------------------------------
void AFuelPlayerController::SaveDevData(bool bLog)
{
	if (!bDevDataLoaded) LoadDevData();
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), 2);
	Root->SetStringField(TEXT("map"), TEXT("Sinai"));
	Root->SetStringField(TEXT("savedAt"), FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")));
	Root->SetNumberField(TEXT("nextId"), DevNextMarkerId);

	TSharedRef<FJsonObject> Settings = MakeShared<FJsonObject>();
	Settings->SetNumberField(TEXT("speedMps"), DevSpeedMps);
	Settings->SetNumberField(TEXT("categoryIndex"), DevCategoryIndex);
	Settings->SetStringField(TEXT("category"), FuelDevCategoryName(DevCategoryIndex));
	Settings->SetBoolField(TEXT("showMarkers"), bDevShowMarkers);
	Root->SetObjectField(TEXT("settings"), Settings);

	const FVector& CamLoc = bDevMode ? DevCamLoc : DevLastCamLoc;
	const FRotator& CamRot = bDevMode ? DevCamRot : DevLastCamRot;
	TSharedRef<FJsonObject> LastCamera = MakeShared<FJsonObject>();
	LastCamera->SetNumberField(TEXT("camX"), CamLoc.X);
	LastCamera->SetNumberField(TEXT("camY"), CamLoc.Y);
	LastCamera->SetNumberField(TEXT("camZ"), CamLoc.Z);
	LastCamera->SetNumberField(TEXT("camYaw"), CamRot.Yaw);
	LastCamera->SetNumberField(TEXT("camPitch"), CamRot.Pitch);
	Root->SetObjectField(TEXT("lastCamera"), LastCamera);

	TArray<TSharedPtr<FJsonValue>> Arr;
	Arr.Reserve(DevMarkers.Num());
	for (const FFuelDevMarker& M : DevMarkers)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("id"), M.Id);
		O->SetStringField(TEXT("category"), M.Category);
		O->SetStringField(TEXT("note"), M.Note);
		O->SetStringField(TEXT("cell"), M.Cell);
		O->SetNumberField(TEXT("stage"), M.StageIdx);
		O->SetNumberField(TEXT("offRouteM"), M.OffRouteM);
		O->SetStringField(TEXT("createdAt"), M.CreatedAt);
		O->SetStringField(TEXT("shot"), M.Shot);
		O->SetBoolField(TEXT("grounded"), M.bGrounded);
		O->SetNumberField(TEXT("x"), M.Pos.X);
		O->SetNumberField(TEXT("y"), M.Pos.Y);
		O->SetNumberField(TEXT("z"), M.Pos.Z);
		O->SetNumberField(TEXT("altM"), M.AltM);
		O->SetNumberField(TEXT("camX"), M.CamPos.X);
		O->SetNumberField(TEXT("camY"), M.CamPos.Y);
		O->SetNumberField(TEXT("camZ"), M.CamPos.Z);
		O->SetNumberField(TEXT("camYaw"), M.CamYaw);
		O->SetNumberField(TEXT("camPitch"), M.CamPitch);
		Arr.Add(MakeShared<FJsonValueObject>(O));
	}
	Root->SetArrayField(TEXT("markers"), Arr);

	FString Out;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);

	const FString Dir = FPaths::GetPath(DevDataFile);
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString TmpFile = DevDataFile + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Out, *TmpFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelDev] failed to write temp file %s"), *TmpFile);
		if (bLog) DevToast(FText::FromString(TEXT("标记保存失败：无法写入数据文件")).ToString(), 3.f);
		return;
	}
	if (!IFileManager::Get().Move(*DevDataFile, *TmpFile, true, true))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelDev] failed to replace %s"), *DevDataFile);
		if (bLog) DevToast(FText::FromString(TEXT("标记保存失败：无法替换数据文件")).ToString(), 3.f);
		return;
	}
	if (bLog)
	{
		UE_LOG(LogTemp, Display, TEXT("[FuelDev] saved %d marker(s) -> %s"), DevMarkers.Num(), *DevDataFile);
	}
}

// ----------------------------------------------------------------------------
// 函数：ResolveDevDataFile —— 返回当前使用的数据文件绝对路径（首次调用会解析 -DevDataFile=）──
// ----------------------------------------------------------------------------
const FString& AFuelPlayerController::ResolveDevDataFile()
{
	FuelDevResolveDataFile(DevDataFile);
	return DevDataFile;
}

// ----------------------------------------------------------------------------
// 函数：DevToast —— 在屏幕底部弹出约数秒的提示（HUD 叠加层读取 DevToastText/DevToastUntil）──
// ----------------------------------------------------------------------------
void AFuelPlayerController::DevToast(const FString& Text, float Seconds)
{
	DevToastText = Text;
	const UWorld* W = GetWorld();
	const double Now = W ? W->GetRealTimeSeconds() : 0.0;
	DevToastUntil = Now + FMath::Max(0.5f, Seconds);
}

// ----------------------------------------------------------------------------
// 函数：EnterDevMode —— 生成自由相机并切为 ViewTarget，冻结车辆输入并停止震动；仅在已建世界且处于驾驶流程时允许 ──
// ----------------------------------------------------------------------------
bool AFuelPlayerController::EnterDevMode()
{
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !GM->World || !GM->World->IsWorldBuilt() || !GM->Player) return false;
	const bool bAllowedFlow = (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide || GM->Flow == EFuelFlow::Countdown);
	if (!bAllowedFlow) return false;
	if (bDevMode) return true;
	if (!bDevDataLoaded) LoadDevData();

	// ── 以当前玩家视角作为自由相机初始位姿 ──
	FVector ViewLoc = FVector::ZeroVector;
	FRotator ViewRot = FRotator::ZeroRotator;
	GetPlayerViewPoint(ViewLoc, ViewRot);
	ViewRot.Roll = 0.f;
	ViewRot.Normalize();
	ViewRot.Pitch = FMath::Clamp(ViewRot.Pitch, -85.f, 85.f);
	DevCamLoc = ViewLoc;
	DevCamRot = ViewRot;
	DevCamVel = FVector::ZeroVector;
	DevQAForward = DevQARight = DevQAUp = 0.f;
	DevQAYawRate = DevQAPitchRate = 0.f;
	DevSaveAccum = 0.0;

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* Cam = W->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), DevCamLoc, DevCamRot, SP);
	if (!Cam) return false;
	if (UCameraComponent* CC = Cam->GetCameraComponent())
	{
		CC->SetFieldOfView(82.f);
		CC->bConstrainAspectRatio = false;
	}
	Cam->SetActorTickEnabled(false);
	DevCamActor = Cam;
	SetViewTarget(Cam);

	// ── 车辆输入清零、停止震动 ──
	GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
	GM->Player->SetPadLook(0.f);
	Pad.StopRumble();
	RumbleLow = RumbleHigh = RumbleImpulseLow = RumbleImpulseHigh = 0.f;

	bDevMode = true;
	DevToast(FString::Printf(TEXT("开发者模式已开启 · WASD 漫游 %.0f m/s（Shift 加速） · M 标记并截屏 · F9 退出（已有标记 %d 个）"), DevSpeedMps, DevMarkers.Num()), 3.4f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] enter dev mode at (%.0f,%.0f,%.0f) yaw=%.1f pitch=%.1f speed=%.0f flow=%d file=%s"),
		DevCamLoc.X, DevCamLoc.Y, DevCamLoc.Z, DevCamRot.Yaw, DevCamRot.Pitch, DevSpeedMps, (int32)GM->Flow, *DevDataFile);
	return true;
}

// ----------------------------------------------------------------------------
// 函数：ExitDevMode —— 把 ViewTarget 恢复为玩家车并销毁自由相机，清零合成输入并立即保存数据 ──
// ----------------------------------------------------------------------------
void AFuelPlayerController::ExitDevMode()
{
	if (!bDevMode) return;
	const UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (GM && GM->Player && GM->World && GM->World->IsWorldBuilt())
	{
		SetViewTarget(GM->Player);
	}
	if (DevCamActor.IsValid())
	{
		DevCamActor->Destroy();
	}
	DevCamActor = nullptr;
	DevCamVel = FVector::ZeroVector;
	DevQAForward = DevQARight = DevQAUp = 0.f;
	DevQAYawRate = DevQAPitchRate = 0.f;
	bDevMode = false;
	if (!DevCamLoc.IsNearlyZero()) { DevLastCamLoc = DevCamLoc; DevLastCamRot = DevCamRot; }
	SaveDevData(true);
	DevToast(FText::FromString(TEXT("开发者模式已退出 · 已保存标记与视角")).ToString(), 2.2f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] exit dev mode, markers=%d saved=%s"), DevMarkers.Num(), *DevDataFile);
}

// ----------------------------------------------------------------------------
// 函数：DevSetSyntheticInput —— 供自动化 QA 注入自由相机的移动/转向输入（正向/右向/上升 -1..1，偏航/俯仰角速度 度/秒）──
// ----------------------------------------------------------------------------
void AFuelPlayerController::DevSetSyntheticInput(float Fwd, float Right, float Up, float YawRate, float PitchRate)
{
	DevQAForward = FMath::Clamp(Fwd, -1.f, 1.f);
	DevQARight = FMath::Clamp(Right, -1.f, 1.f);
	DevQAUp = FMath::Clamp(Up, -1.f, 1.f);
	DevQAYawRate = YawRate;
	DevQAPitchRate = PitchRate;
}

// ----------------------------------------------------------------------------
// 函数：AddDevMarkerAtView —— 从给定相机位姿做地形射线步进并在命中点（或前方 50m 视线点）创建标记，立即保存 ──
// ----------------------------------------------------------------------------
int32 AFuelPlayerController::AddDevMarkerAtView(const FVector& ViewLoc, const FRotator& ViewRot, const FString& Note)
{
	if (!bDevDataLoaded) LoadDevData();
	const FRotator Rot(ViewRot.Pitch, ViewRot.Yaw, 0.f);
	const FVector Dir = Rot.Vector();
	FVector Pos = ViewLoc + Dir * 5000.f;
	bool bGrounded = FuelDevRaycastGround(ViewLoc, Dir, 200000.f, Pos);

	FFuelDevMarker M;
	M.Id = DevNextMarkerId++;
	M.Category = FuelDevCategoryName(DevCategoryIndex);
	M.Note = Note;
	M.Pos = Pos;
	M.AltM = Pos.Z * 0.01f;
	M.bGrounded = bGrounded;
	M.Cell = FFuelTerrain::SinaiGridNameCm(Pos.X, Pos.Y);
	M.CamPos = ViewLoc;
	M.CamYaw = Rot.Yaw;
	M.CamPitch = Rot.Pitch;
	const FDateTime Now = FDateTime::Now();
	M.CreatedAt = Now.ToString(TEXT("%Y-%m-%d %H:%M:%S"));
	int32 NearStage = 0;
	float NearDist = 0.f;
	FFuelTerrain::SinaiNearest(Pos.X, Pos.Y, NearStage, NearDist);
	M.StageIdx = NearStage;
	M.OffRouteM = NearDist * 0.01f;

	// ── 标记即截屏：把当前画面（含开发者标记/坐标 HUD，便于定位）异步写入数据文件同级 Shots/ 目录 ──
	const FString ShotsDir = FuelDevResolveShotsDir(DevDataFile);
	IFileManager::Get().MakeDirectory(*ShotsDir, true);
	const FString ShotName = FString::Printf(TEXT("issue_%04d_%s.png"), M.Id, *Now.ToString(TEXT("%Y%m%d_%H%M%S")));
	M.Shot = FPaths::ConvertRelativePathToFull(FPaths::Combine(ShotsDir, ShotName));
	FScreenshotRequest::RequestScreenshot(M.Shot, true, false);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] marker #%d screenshot requested: %s"), M.Id, *M.Shot);

	DevMarkers.Add(M);
	DevSelectedMarker = M.Id;
	SaveDevData(true);
	DevToast(FString::Printf(TEXT("已标记问题 #%d · %s · %s · 海拔 %.0f m · 已截屏%s"),
		M.Id, *M.Category, *M.Cell, M.AltM, M.bGrounded ? TEXT("") : TEXT("（视线点）")), 3.2f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] marker #%d added cat=%s cell=%s pos=(%.0f,%.0f,%.0f) alt=%.1fm grounded=%d offRoute=%.1fm shot=%s note=%s"),
		M.Id, *M.Category, *M.Cell, M.Pos.X, M.Pos.Y, M.Pos.Z, M.AltM, M.bGrounded ? 1 : 0, M.OffRouteM, *M.Shot, *M.Note);
	return M.Id;
}

// ----------------------------------------------------------------------------
// 函数：AddDevMarker —— 自由相机准星处打点（M 键 / 控制台命令）──
// ----------------------------------------------------------------------------
int32 AFuelPlayerController::AddDevMarker(const FString& Note)
{
	if (bDevMode && DevCamActor.IsValid())
	{
		return AddDevMarkerAtView(DevCamLoc, DevCamRot, Note);
	}
	FVector Loc = FVector::ZeroVector;
	FRotator Rot = FRotator::ZeroRotator;
	GetPlayerViewPoint(Loc, Rot);
	return AddDevMarkerAtView(Loc, Rot, Note);
}

// ----------------------------------------------------------------------------
// 函数：DevDeleteSelectedMarker —— 删除当前选中标记；未选中时删除最近添加的一条，并保存 ──
// ----------------------------------------------------------------------------
bool AFuelPlayerController::DevDeleteSelectedMarker()
{
	int32 Index = INDEX_NONE;
	if (DevSelectedMarker != 0)
	{
		for (int32 I = 0; I < DevMarkers.Num(); ++I)
		{
			if (DevMarkers[I].Id == DevSelectedMarker) { Index = I; break; }
		}
	}
	if (Index == INDEX_NONE && DevMarkers.Num() > 0) Index = DevMarkers.Num() - 1;
	if (Index == INDEX_NONE)
	{
		DevToast(FText::FromString(TEXT("没有可删除的标记")).ToString(), 1.8f);
		return false;
	}
	const int32 RemovedId = DevMarkers[Index].Id;
	DevMarkers.RemoveAt(Index);
	if (DevSelectedMarker == RemovedId) DevSelectedMarker = DevMarkers.Num() > 0 ? DevMarkers[FMath::Min(Index, DevMarkers.Num() - 1)].Id : 0;
	SaveDevData(true);
	DevToast(FString::Printf(TEXT("已删除标记 #%d（剩余 %d 个）"), RemovedId, DevMarkers.Num()), 2.2f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] marker #%d deleted, remaining=%d"), RemovedId, DevMarkers.Num());
	return true;
}

// ----------------------------------------------------------------------------
// 函数：DevFocusMarker —— 选中指定标记并把自由相机跳回它保存的机位；未进入开发者模式时返回 false ──
// ----------------------------------------------------------------------------
bool AFuelPlayerController::DevFocusMarker(FFuelDevMarker& Marker)
{
	if (!bDevMode || !DevCamActor.IsValid()) return false;
	DevSelectedMarker = Marker.Id;
	if (!Marker.CamPos.IsNearlyZero())
	{
		DevCamLoc = Marker.CamPos;
		DevCamRot = FRotator(FMath::Clamp(Marker.CamPitch, -85.f, 85.f), Marker.CamYaw, 0.f);
	}
	else
	{
		DevCamLoc = Marker.Pos + FVector(-600.f, 0.f, 350.f);
		DevCamRot = FRotator(-18.f, 0.f, 0.f);
	}
	DevCamRot.Normalize();
	DevCamVel = FVector::ZeroVector;
	DevCamActor->SetActorLocationAndRotation(DevCamLoc, DevCamRot);
	DevToast(FString::Printf(TEXT("跳转至标记 #%d · %s · %s"), Marker.Id, *Marker.Category, *Marker.Cell), 2.2f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] goto marker #%d cell=%s cam=(%.0f,%.0f,%.0f) yaw=%.1f pitch=%.1f"),
		Marker.Id, *Marker.Cell, DevCamLoc.X, DevCamLoc.Y, DevCamLoc.Z, DevCamRot.Yaw, DevCamRot.Pitch);
	return true;
}

// ----------------------------------------------------------------------------
// 函数：DevCycleMarker —— 按列表顺序轮换选中的标记并跳转机位；Dir=+1 下一个 / -1 上一个 ──
// ----------------------------------------------------------------------------
void AFuelPlayerController::DevCycleMarker(int32 Dir)
{
	if (DevMarkers.Num() == 0)
	{
		DevToast(FText::FromString(TEXT("还没有问题标记（按 M 添加）")).ToString(), 2.0f);
		return;
	}
	int32 Index = INDEX_NONE;
	for (int32 I = 0; I < DevMarkers.Num(); ++I)
	{
		if (DevMarkers[I].Id == DevSelectedMarker) { Index = I; break; }
	}
	if (Index == INDEX_NONE) Index = Dir >= 0 ? 0 : DevMarkers.Num() - 1;
	else Index = (Index + (Dir >= 0 ? 1 : -1) + DevMarkers.Num()) % DevMarkers.Num();
	DevFocusMarker(DevMarkers[Index]);
}

// ----------------------------------------------------------------------------
// 函数：TickDevMode —— 自由相机每帧更新：键鼠/合成输入、速度与平滑移动、地形下限/地图边界约束、功能热键、周期自动保存 ──
// ----------------------------------------------------------------------------
void AFuelPlayerController::TickDevMode(float Dt)
{
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !GM->World || !GM->World->IsWorldBuilt() || !GM->Player
		|| GM->Flow == EFuelFlow::Menu || GM->Flow == EFuelFlow::Loading || GM->Flow == EFuelFlow::Results || GM->Flow == EFuelFlow::Paused)
	{
		ExitDevMode();
		return;
	}
	if (!DevCamActor.IsValid())
	{
		ExitDevMode();
		return;
	}

	// ── 输入：键鼠 + QA 合成输入合并 ──
	float Fwd = 0.f, Rgt = 0.f, Up = 0.f;
	if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) Fwd += 1.f;
	if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) Fwd -= 1.f;
	if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) Rgt += 1.f;
	if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) Rgt -= 1.f;
	if (IsInputKeyDown(EKeys::SpaceBar) || IsInputKeyDown(EKeys::E)) Up += 1.f;
	if (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl) || IsInputKeyDown(EKeys::Q) || IsInputKeyDown(EKeys::C)) Up -= 1.f;
	Fwd += DevQAForward;
	Rgt += DevQARight;
	Up += DevQAUp;

	float MouseDX = 0.f, MouseDY = 0.f;
	GetInputMouseDelta(MouseDX, MouseDY);
	// UE 视口对鼠标 Y 做了取反（SceneViewport: MouseDelta.Y -= CursorDelta.Y），
	// 因此 GetInputMouseDelta 的 MouseDY 向上为正；Pitch 正值为抬头，直接相加即为“鼠标上移→视角上抬”。
	const float LookYaw = MouseDX * 0.16f + DevQAYawRate * Dt;
	const float LookPitch = MouseDY * 0.16f + DevQAPitchRate * Dt;
	DevCamRot.Yaw += LookYaw;
	DevCamRot.Pitch = FMath::Clamp(DevCamRot.Pitch + LookPitch, -85.f, 85.f);
	DevCamRot.Roll = 0.f;
	DevCamRot.Normalize();

	// ── 滚轮调速（QA 无操作时忽略）──
	if (WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		DevSpeedMps = FMath::Clamp(DevSpeedMps * FuelDevWheelFactor, FuelDevSpeedMin, FuelDevSpeedMax);
		DevToast(FString::Printf(TEXT("漫游速度 %.0f m/s"), DevSpeedMps), 1.6f);
	}
	else if (WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		DevSpeedMps = FMath::Clamp(DevSpeedMps / FuelDevWheelFactor, FuelDevSpeedMin, FuelDevSpeedMax);
		DevToast(FString::Printf(TEXT("漫游速度 %.0f m/s"), DevSpeedMps), 1.6f);
	}
	const bool bBoost = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	const float SpeedCm = DevSpeedMps * 100.f * (bBoost ? FuelDevShiftBoost : 1.f);

	FVector MoveLocal(Fwd, Rgt, Up);
	if (MoveLocal.SizeSquared() > 1.f) MoveLocal.Normalize();
	const FVector FwdDir = DevCamRot.Vector();
	const FRotator YawOnly(0.f, DevCamRot.Yaw, 0.f);
	const FVector RightDir = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y);
	const FVector UpDir = FVector::UpVector;
	const FVector TargetVel = (FwdDir * MoveLocal.X + RightDir * MoveLocal.Y + UpDir * MoveLocal.Z) * SpeedCm;
	DevCamVel = FMath::VInterpTo(DevCamVel, TargetVel, Dt, 10.f);
	DevCamLoc += DevCamVel * Dt;

	// ── 地图边界与地形下限约束 ──
	const float MinX = FuelConst::SinaiOriginXCm - 2010000.f, MaxX = FuelConst::SinaiOriginXCm + 2010000.f;
	DevCamLoc.X = FMath::Clamp(DevCamLoc.X, MinX, MaxX);
	DevCamLoc.Y = FMath::Clamp(DevCamLoc.Y, -2010000.f, 2010000.f);
	const float GroundZ = FFuelTerrain::HeightCm(DevCamLoc.X, DevCamLoc.Y);
	DevCamLoc.Z = FMath::Clamp(DevCamLoc.Z, GroundZ + 70.f, 250000.f);

	DevCamActor->SetActorLocationAndRotation(DevCamLoc, DevCamRot, false, nullptr, ETeleportType::TeleportPhysics);
	if (GetViewTarget() != DevCamActor.Get()) SetViewTarget(DevCamActor.Get());

	// ── 车辆保持静默：清零手柄/视角输入 ──
	GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
	GM->Player->SetPadLook(0.f);

	// ── 功能热键（非自动模式下才响应真实键盘按键）──
	if (!GM->bAutoDemo)
	{
		if (WasInputKeyJustPressed(EKeys::Escape))
		{
			ExitDevMode();
			return;
		}
		if (WasInputKeyJustPressed(EKeys::F2)) GM->CycleQualityPreset(1);
		if (WasInputKeyJustPressed(EKeys::M))
		{
			AddDevMarkerAtView(DevCamLoc, DevCamRot, FString());
		}
		if (WasInputKeyJustPressed(EKeys::N))
		{
			DevCategoryIndex = (DevCategoryIndex + 1) % FuelDevCategoryCount();
			SaveDevData(true);
			DevToast(FString::Printf(TEXT("标记分类 → %s"), FuelDevCategoryName(DevCategoryIndex)), 1.8f);
		}
		if (WasInputKeyJustPressed(EKeys::G))
		{
			bDevShowMarkers = !bDevShowMarkers;
			SaveDevData(false);
			DevToast(FString::Printf(TEXT("标记显示：%s"), bDevShowMarkers ? TEXT("开") : TEXT("关")), 1.6f);
		}
		if (WasInputKeyJustPressed(EKeys::Delete)) DevDeleteSelectedMarker();
		if (WasInputKeyJustPressed(EKeys::RightBracket)) DevCycleMarker(1);
		if (WasInputKeyJustPressed(EKeys::LeftBracket)) DevCycleMarker(-1);
	}

	// ── 周期自动保存（相机位姿约 2 秒一次，不刷日志）──
	DevSaveAccum += Dt;
	if (DevSaveAccum >= 2.0)
	{
		DevSaveAccum = 0.0;
		DevLastCamLoc = DevCamLoc;
		DevLastCamRot = DevCamRot;
		SaveDevData(false);
	}
}

// ============================================================================
// 控制台命令（Exec）
// ============================================================================

// 函数：FuelDev（Exec）—— 开关开发者模式：`FuelDev 1` 开启、`FuelDev 0` 退出、`FuelDev` 切换 ──
void AFuelPlayerController::FuelDev(int32 Enable)
{
	if (Enable < 0) Enable = bDevMode ? 0 : 1;
	if (Enable != 0)
	{
		if (!EnterDevMode())
		{
			UE_LOG(LogTemp, Warning, TEXT("[FuelDev] cannot enter dev mode (need built world and Racing/FreeRide/Countdown flow)"));
			DevToast(FText::FromString(TEXT("开发者模式仅在比赛或自由驾驶中可用")).ToString(), 2.4f);
		}
	}
	else
	{
		ExitDevMode();
	}
}

// 函数：FuelDevSpeed（Exec）—— 设置自由相机移动速度（米/秒，5..3000）──
void AFuelPlayerController::FuelDevSpeed(float MetersPerSec)
{
	DevSpeedMps = FMath::Clamp(MetersPerSec, FuelDevSpeedMin, FuelDevSpeedMax);
	SaveDevData(true);
	DevToast(FString::Printf(TEXT("漫游速度 %.0f m/s"), DevSpeedMps), 1.8f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] speed set %.0f m/s"), DevSpeedMps);
}

// 函数：FuelDevMark（Exec）—— 在当前视角准星处添加问题标记（备注文本作为参数）──
void AFuelPlayerController::FuelDevMark(const FString& Note)
{
	AddDevMarker(Note);
}

// 函数：FuelDevGoto（Exec）—— 选中并跳转到指定编号的标记机位（需先开启开发者模式）──
void AFuelPlayerController::FuelDevGoto(int32 MarkerId)
{
	for (int32 I = 0; I < DevMarkers.Num(); ++I)
	{
		if (DevMarkers[I].Id == MarkerId)
		{
			if (!DevFocusMarker(DevMarkers[I]))
			{
				UE_LOG(LogTemp, Warning, TEXT("[FuelDev] goto #%d ignored: dev mode not active"), MarkerId);
			}
			return;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("[FuelDev] goto: marker #%d not found"), MarkerId);
}

// 函数：FuelDevClear（Exec）—— 清空全部问题标记并保存（编号计数不回退）──
void AFuelPlayerController::FuelDevClear()
{
	const int32 N = DevMarkers.Num();
	DevMarkers.Reset();
	DevSelectedMarker = 0;
	if (!bDevDataLoaded) LoadDevData();
	SaveDevData(true);
	DevToast(FString::Printf(TEXT("已清空 %d 个问题标记"), N), 2.2f);
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] cleared %d marker(s)"), N);
}

// 函数：FuelDevList（Exec）—— 在日志中列出全部标记（编号/分类/网格/坐标/备注）──
void AFuelPlayerController::FuelDevList()
{
	UE_LOG(LogTemp, Display, TEXT("[FuelDev] markers=%d file=%s"), DevMarkers.Num(), *DevDataFile);
	for (const FFuelDevMarker& M : DevMarkers)
	{
		UE_LOG(LogTemp, Display, TEXT("[FuelDev] #%d [%s] cell=%s alt=%.0fm offRoute=%.0fm pos=(%.0f,%.0f,%.0f) note=%s"),
			M.Id, *M.Category, *M.Cell, M.AltM, M.OffRouteM, M.Pos.X, M.Pos.Y, M.Pos.Z, *M.Note);
	}
}

#else // UE_BUILD_SHIPPING

// Shipping 构建：开发者模式为空实现（不提供自由相机/落盘/标记功能）
void AFuelPlayerController::LoadDevData() {}
void AFuelPlayerController::SaveDevData(bool) {}
const FString& AFuelPlayerController::ResolveDevDataFile() { return DevDataFile; }
void AFuelPlayerController::DevToast(const FString&, float) {}
bool AFuelPlayerController::EnterDevMode() { return false; }
void AFuelPlayerController::ExitDevMode() {}
void AFuelPlayerController::DevSetSyntheticInput(float, float, float, float, float) {}
int32 AFuelPlayerController::AddDevMarkerAtView(const FVector&, const FRotator&, const FString&) { return 0; }
int32 AFuelPlayerController::AddDevMarker(const FString&) { return 0; }
bool AFuelPlayerController::DevDeleteSelectedMarker() { return false; }
bool AFuelPlayerController::DevFocusMarker(FFuelDevMarker&) { return false; }
void AFuelPlayerController::DevCycleMarker(int32) {}
void AFuelPlayerController::TickDevMode(float) {}
void AFuelPlayerController::FuelDev(int32) {}
void AFuelPlayerController::FuelDevSpeed(float) {}
void AFuelPlayerController::FuelDevMark(const FString&) {}
void AFuelPlayerController::FuelDevGoto(int32) {}
void AFuelPlayerController::FuelDevClear() {}
void AFuelPlayerController::FuelDevList() {}

#endif // !UE_BUILD_SHIPPING
