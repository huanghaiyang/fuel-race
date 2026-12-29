// ============================================================================
// 文件：FuelGameModeMenu.cpp
// 所属模块：GameMode（菜单输入状态机、暂停/复位、选项开关、辅助快捷键）
// 文件职责：
//   实现菜单页面的全部键盘/手柄导航逻辑与相关动作：
//   - MenuInput(DX, DY, bConfirm, bBack)：统一菜单输入。加载中(Loading)或比赛中(Countdown/Racing/FreeRide)时忽略；
//     按当前 Page 分支处理：
//     * Root：上下循环 5 项并播放移动音；确认时：0=EVENTS 进入地点选择页(Locations)并按已选赛事对齐地区；1=FREE RIDE 若世界已载入
//       直接 StartFreeRide，否则 BeginLoading(FreeRide)；2=GARAGE 同理（未载入则 BeginLoading(Garage)）；3=选项 OpenOptions(false)；
//       4=控制台 quit 退出桌面。
//     * Locations：上下在两张地区卡切换（联动该地区首场赛事与路线预览）；确认进入 Events（保留同地区原选赛事）；返回回 Root。
//     * Events：上下在所选地区赛事槽位循环、左右切换地区（回该地区首场）；确认不直接开赛而是进入赛前环境设置页 EventEnv
//       （P26：确保开赛前一定看到环境菜单）；返回回 Locations。
//     * Garage：上下切换车辆并重置涂装、左右切换颜色（均实时刷新展厅）；确认/返回都把选车/色写入存档并回 Root。
//     * Tune（P16 调校工坊）：上下选滑杆、左右 ±0.05 调节；确认/返回保存并回 Garage 刷新展车。
//     * Parts（P16 零件箱）：上下选槽位、左右切换选项、确认购买/切换；返回保存并回 Garage。
//     * EventEnv（P16 赛前环境设置）：上下选行、左右调节、确认循环/重置/开始；返回（仅在菜单流程中）保存并回 Events。
//     * Pause：上下 4 项；确认执行：恢复、重开赛事、打开选项(来自暂停)、放弃回赛事页；返回直接恢复。
//     * Options：上下移动并自动修正滚动窗口（首/末项特判）；左右调用 FFuelGraphics::AdjustRow，确认按 RowReset/RowPreset/RowConfirmToggles
//       处理；有变化则 ApplyGraphicsFromOptions + 保存；返回按来源回暂停页或主菜单（选中项 3）。
//     * Results：确认/返回回赛事选择页。
//   - OpenOptions：记录是否来自暂停、切到 Options 页并归零选中与滚动。
//   - ApplyGraphicsFromOptions：应用图形（分辨率/窗口模式行且非自动巡游时才真正应用显示设置）并弹画质横幅。
//   - CycleQualityPreset：F2 全局循环画质预设、应用、保存、弹横幅并记日志。
//   - TogglePause：Racing↔Paused 切换：暂停时冻结并锁定玩家与 AI 控制；恢复时解锁。
//   - ResetPlayerToTrack：比赛中将玩家车复位到赛道（+1 重置次数）；自由驾驶复位到最近路线点；均弹横幅与音效。
//   - GetRootLabel / GetPauseLabel：主菜单 5 项与暂停菜单 4 项的本地化标签。
//   - MenuAuxKey：页面辅助快捷键：0=T（Garage→调校工坊 / Events→环境设置）、1=P（Garage→零件箱）、2=Tab（Tune 循环预设 / Parts 切换选项）、
//     3=R（Tune 恢复原厂 / EventEnv 清除自定义环境覆盖并渐变回赛事签名）。仅在菜单流程(Menu)生效。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelAudio.h"
#include "FuelLoc.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/HUD.h"
// P5 loading pipeline
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetCompilingManager.h"
#include "StaticMeshCompiler.h"
#include "TextureCompiler.h"
#include "ShaderCompiler.h"
// P7 strict entry gate
#include "ContentStreaming.h"
#include "ShaderPipelineCache.h"
#include "FuelGameModeLocal.h"

// ----------------------------------------------------------------------------
// 函数：MenuInput —— 菜单输入状态机（详见文件头）：DX/DY 为方向输入（-1/0/+1），bConfirm 为确认键，bBack 为返回键。
//   加载期间输入被锁定；倒计时/比赛/自由驾驶中不处理菜单输入（由驾驶逻辑处理暂停键）。按 Page 分派到各页的导航与动作。
// ----------------------------------------------------------------------------
void AFuelGameMode::MenuInput(int32 DX, int32 DY, bool bConfirm, bool bBack)
{
	if (Flow == EFuelFlow::Loading) return; // P5: input locked while resources load / the world builds
	if (Flow == EFuelFlow::Countdown || Flow == EFuelFlow::Racing || Flow == EFuelFlow::FreeRide) return;

	switch (Page)
	{
	// ── 主菜单页：上下循环 5 项(RootIndex)；确认分发：0 赛事(先进地点页)、1 自由驾驶、2 车库、3 选项、4 退出桌面 ──
	case EFuelPage::Root:
	{
		if (DY != 0)
		{
			RootIndex = (RootIndex + DY + 5) % 5;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			if (RootIndex == 0)
			{
				// P2: race entry now opens the location picker first (location -> track). Both pages are pure 2D,
				// so this works on the world-less title screen; the world only loads once a track is confirmed.
				// ── P2：赛事入口先打开地点选择页（地点→赛道两步走），两页均为纯 2D，无世界标题界面也能用；确认赛道后才走加载管线 ──
				Page = EFuelPage::Locations;
				LocationIndex = LocationOfEvent(FMath::Clamp(SelectedEvent, 0, FFuelEvents::Count() - 1));
				EventIndex = LocationEventAt(LocationIndex, 0);
				if (World) World->ShowRoute(EventIndex);
				ConfigureShowroom(false);
			}
			else if (RootIndex == 1)
			{
				// P5: free ride triggers the loading pipeline; StartFreeRide() runs when everything is ready.
				if (World && Player) StartFreeRide();
				else BeginLoading(EFuelLoadTarget::FreeRide);
			}
			else if (RootIndex == 2)
			{
				if (World && Player)
				{
					Page = EFuelPage::Garage;
					GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
					GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
					if (World) World->ShowRoute(-1);
					ConfigureShowroom(true);
				}
				else
				{
					// Showroom needs the world: open the garage page through the loading pipeline.
					GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
					GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
					BeginLoading(EFuelLoadTarget::Garage);
				}
			}
			else if (RootIndex == 3)
			{
				OpenOptions(false);
			}
			else
			{
				if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) PC->ConsoleCommand(TEXT("quit"));
			}
		}
		break;
	}
	// ── 地点选择页：上下在 2 个地区间循环并联动该地区首场赛事与路线预览；确认进入赛事页（同地区保留原选赛事，否则取首场）；返回回主菜单 ──
	case EFuelPage::Locations:
	{
		if (DY != 0)
		{
			LocationIndex = (LocationIndex + DY + 2) % 2;
			EventIndex = LocationEventAt(LocationIndex, 0);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			const int32 Loc = LocationIndex;
			const int32 Prev = EventIndex;
			Page = EFuelPage::Events;
			EventIndex = (LocationOfEvent(Prev) == Loc) ? Prev : LocationEventAt(Loc, 0);
			if (World) World->ShowRoute(EventIndex);
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
		}
		break;
	}
	case EFuelPage::Events:
	{
		// P2: events are filtered by the chosen location; left/right switches region, up/down picks the track.
		// ── 赛事选择页（P2 按地区过滤）：上下在地区内赛事槽位循环、左右切换地区；确认进入赛前环境设置页（P26：环境菜单必先出现）；返回回地点页 ──
		const int32 Loc = LocationOfEvent(EventIndex);
		const int32 Count = LocationEventCount(Loc);
		if (DY != 0)
		{
			int32 Slot = 0;
			for (int32 I = 0; I < Count; ++I) if (LocationEventAt(Loc, I) == EventIndex) Slot = I;
			Slot = (Slot + DY + Count) % Count;
			EventIndex = LocationEventAt(Loc, Slot);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		else if (DX != 0)
		{
			LocationIndex = (Loc + 1) % 2;
			EventIndex = LocationEventAt(LocationIndex, 0);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			// P26: confirming a track opens the pre-race setup page (time / weather / clouds / wind / tornado + START RACE)
			// instead of dropping straight into the event, so the environment menu is always seen before a race starts.
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			EnvRow = 0;
			Page = EFuelPage::EventEnv;
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			LocationIndex = LocationOfEvent(EventIndex);
			ReturnToMenu(EFuelPage::Locations);
		}
		break;
	}
	case EFuelPage::Garage:
	{
		if (DY != 0)
		{
			// ── 车库页：上下切换车辆（涂装索引夹回合法范围）、左右切换颜色，均立刻 ConfigureShowroom(true) 旋转展示；确认或返回都写回存档 SelectedVehicle/SelectedColor 并回主菜单 ──
			const int32 VC = FFuelVehicles::Count();
			GarageVehicle = (GarageVehicle + DY + VC) % VC;
			GarageColor = FMath::Clamp(GarageColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
			ConfigureShowroom(true);
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
		}
		if (DX != 0)
		{
			const int32 CC = FMath::Max(1, FFuelVehicles::Get(GarageVehicle).Colors.Num());
			GarageColor = (GarageColor + DX + CC) % CC;
			ConfigureShowroom(true);
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
		}
		if (bConfirm || bBack)
		{
			if (Save)
			{
				Save->SelectedVehicle = GarageVehicle;
				Save->SelectedColor = GarageColor;
				Save->SelectedFinish = FuelPaint::ClampFinish(Save->SelectedFinish);
			}
			SaveProfile();
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
		}
		break;
	}
	case EFuelPage::Tune:
	{
		// P16 Tuning Workshop: W/S select slider, A/D adjust, Tab preset, R stock reset, Enter/Esc back to garage.
		if (DY != 0)
		{
			// ── P16 调校工坊：上下选滑杆(TuneSlider)、左右 Adjustment ±0.05、确认/返回保存并回车库页并刷新展车调校预览 ──
			TuneSlider = ((TuneSlider + DY) % FuelTune::NumSliders + FuelTune::NumSliders) % FuelTune::NumSliders;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (DX != 0) AdjustTuneSlider(DX * 0.05f);
		if (bConfirm || bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			Page = EFuelPage::Garage;
			ApplyGarageSetupToShowroom();
		}
		break;
	}
	case EFuelPage::Parts:
	{
		// P16 Parts bin: W/S select slot, A/D cycle option, Enter buy upgrade / toggle pack, Esc back.
		if (DY != 0)
		{
			// ── P16 零件箱：上下选槽位(PartsSlot)、左右 CyclePartOption、确认 ConfirmPartSlot（购买升级或切换选项）；返回保存并回车库页 ──
			PartsSlot = ((PartsSlot + DY) % FuelParts::Count + FuelParts::Count) % FuelParts::Count;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (DX != 0) CyclePartOption(PartsSlot, DX);
		if (bConfirm) ConfirmPartSlot(PartsSlot);
		if (bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			Page = EFuelPage::Garage;
		}
		break;
	}
	case EFuelPage::EventEnv:
	{
		// P16 Event Setup: W/S select row, A/D adjust the value, Enter cycle / reset / start, Esc back to events.
		// ── P16 赛前环境设置：上下选 8 行之一(EnvRow)、左右 AdjustEnvRow、确认 ConfirmEnvRow（循环值/重置/开始）；返回（菜单流程中）保存并回赛事页 ──
		const int32 Rows = EnvRowCount();
		if (DY != 0)
		{
			EnvRow = ((EnvRow + DY) % Rows + Rows) % Rows;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (DX != 0) AdjustEnvRow(EnvRow, DX);
		if (bConfirm) ConfirmEnvRow(EnvRow);
		if (bBack && Flow == EFuelFlow::Menu)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			Page = EFuelPage::Events;
		}
		break;
	}
	// ── 暂停页：上下 4 项循环；确认：0 恢复(TogglePause)、1 重开当前赛事、2 打开选项(来自暂停)、3 放弃回赛事选择页；返回直接恢复 ──
	case EFuelPage::Pause:
	{
		if (DY != 0)
		{
			PauseIndex = (PauseIndex + DY + 4) % 4;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			if (PauseIndex == 0)
			{
				TogglePause();
			}
			else if (PauseIndex == 1)
			{
				StartEvent(SelectedEvent);
			}
			else if (PauseIndex == 2)
			{
				OpenOptions(true);
			}
			else
			{
				RootIndex = 0;
				// P71-2：放弃赛事回赛事页——先销毁整套比赛场景（世界/车辆/AI/沙盒/粒子/音频），再回菜单 ──
				ExitEventToMenu(EFuelPage::Events);
			}
		}
		else if (bBack)
		{
			TogglePause();
		}
		break;
	}
	// ── 选项页：上下移动行(OptionsIndex)并保持在 12 行滚动窗口内；左右调节；确认执行重置/切换预设/翻转开关；有变化即应用并保存 ──
	case EFuelPage::Options:
	{
		const int32 Rows = FFuelGraphics::RowCount;
		if (DY != 0)
		{
			// ── 滚动窗口修正：首项向上时滚动归零、末项向下时滚到底，越过窗口上下缘则同步滚动 OptionsScroll 并夹取合法范围 ──
			OptionsIndex = (OptionsIndex + DY + Rows) % Rows;
			// Keep the selected row inside the scrolling window (12 rows visible at once).
			const int32 Visible = FFuelGraphics::VisibleRows;
			const int32 MaxScroll = FMath::Max(0, Rows - Visible);
			if (OptionsIndex == 0 && DY < 0) OptionsScroll = 0;
			else if (OptionsIndex == Rows - 1 && DY > 0) OptionsScroll = MaxScroll;
			else if (OptionsIndex < OptionsScroll) OptionsScroll = OptionsIndex;
			else if (OptionsIndex >= OptionsScroll + Visible) OptionsScroll = OptionsIndex - Visible + 1;
			OptionsScroll = FMath::Clamp(OptionsScroll, 0, MaxScroll);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		bool bChanged = false;
		bool bDisplayRow = false;
		bool bAudioRow = false;
		if (DX != 0)
		{
			// ── 左右调节：调用 AdjustRow 修改存档值；仅当行值改变时标记 bChanged，若为分辨率或窗口模式行则同时应用显示设置（bDisplayRow）──
			if (FFuelGraphics::AdjustRow(Save, OptionsIndex, DX))
			{
				bChanged = true;
				bDisplayRow = (OptionsIndex == FFuelGraphics::RowResolution || OptionsIndex == FFuelGraphics::RowWindowMode);
				// P62：音量行（主音量/音效音量）只用专用滑杆 tick 与实时混音，不重建图形也不弹画质横幅
				bAudioRow = (OptionsIndex == FFuelGraphics::RowMasterVolume || OptionsIndex == FFuelGraphics::RowSfxVolume);
				if (bAudioRow)
				{
					FuelAudio::SetMix(Save->MasterVolume, Save->SfxVolume);
					PlayUISound(TEXT("SFX_UISlider"), 0.8f);
				}
				else
				{
					PlayUISound(TEXT("SFX_UIMove"), 0.6f);
				}
			}
			else
			{
				PlayUISound(TEXT("SFX_UIBump"), 0.5f);
			}
		}
		// ── 确认键：重置行调用 ResetDefaults（并应用显示）；预设行 CyclePreset；可翻转行（清晰度/动态模糊/垂直同步/语言/高级渲染/驾驶辅助/显示 FPS）调用 AdjustRow(+1) ──
		if (bConfirm && FFuelGraphics::RowConfirmable(OptionsIndex))
		{
			if (OptionsIndex == FFuelGraphics::RowReset)
			{
				FFuelGraphics::ResetDefaults(Save);
				bChanged = true;
				bDisplayRow = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			}
			else if (OptionsIndex == FFuelGraphics::RowPreset)
			{
				FFuelGraphics::CyclePreset(Save, 1);
				bChanged = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.65f);
			}
			else if (FFuelGraphics::RowConfirmToggles(OptionsIndex))
			{
				FFuelGraphics::AdjustRow(Save, OptionsIndex, 1);
				bChanged = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.65f);
			}
		}
		// ── 有变化：ApplyGraphicsFromOptions（必要时改窗口/分辨率）+ 立即保存存档 ──
		if (bChanged)
		{
			if (!bAudioRow) ApplyGraphicsFromOptions(bDisplayRow);
			SaveProfile();
		}
		if (bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			if (bOptionsFromPause)
			{
				Page = EFuelPage::Pause;
				PauseIndex = 2;
			}
			else
			{
				Page = EFuelPage::Root;
				RootIndex = 3;
			}
		}
		break;
	}
	// ── 结算页：确认或返回都回到赛事选择页 ──
	case EFuelPage::Results:
	{
		if (bConfirm || bBack)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			RootIndex = bBack ? 0 : 0;
			// P71-2：结算页确认/返回同样销毁场景后回赛事页 ──
			ExitEventToMenu(EFuelPage::Events);
		}
		break;
	}
	default:
		break;
	}
}

// 函数：OpenOptions —— 打开选项页：记录是否来自暂停（影响背景与返回去向）、切到 Options、选中与滚动归零、播放确认音 ──
void AFuelGameMode::OpenOptions(bool bFromPause)
{
	bOptionsFromPause = bFromPause;
	Page = EFuelPage::Options;
	OptionsIndex = 0;
	OptionsScroll = 0;
	// P62：打开选项页用页面切换音（空气感展开声），不再是普通确认音
	PlayUISound(TEXT("SFX_UIOpen"), 0.65f);
}

// ----------------------------------------------------------------------------
// 函数：ApplyGraphicsFromOptions —— 从选项页应用图形：仅当该行是显示相关行（分辨率/窗口模式/重置）且不是自动巡游（AutoMode 5 除外）
//   时才让 FFuelGraphics::Apply 真正应用显示分辨率与窗口模式（自动截图巡游保持命令行尺寸）；随后弹青色画质预设横幅 1.5 秒。
// ----------------------------------------------------------------------------
void AFuelGameMode::ApplyGraphicsFromOptions(bool bDisplayRow)
{
	if (!Save) return;
	// Resolution / window-mode / reset rows may resize the window; capture tours keep their command-line size.
	const bool bDisplay = bDisplayRow && (!bAutoDemo || AutoMode == 5);
	FFuelGraphics::Apply(Save, bDisplay);
	ShowBanner(FFuelLoc::Tf(TEXT("QUALITY  //  %s"), *FFuelGraphics::PresetName(Save->QualityPreset)), FFuelGraphics::PresetDesc(Save->QualityPreset), 1.5f, FLinearColor(0.22f, 0.86f, 1.f));
}

// ----------------------------------------------------------------------------
// 函数：CycleQualityPreset —— F2 全局循环画质预设：CyclePreset → Apply(不应用显示) → 保存 → 弹 1.6 秒横幅 → 播放确认音 →
//   记录阴影/视距/特效/后处理/缩放/动态模糊日志。
// ----------------------------------------------------------------------------
void AFuelGameMode::CycleQualityPreset(int32 Dir)
{
	if (!Save) return;
	FFuelGraphics::CyclePreset(Save, Dir);
	FFuelGraphics::Apply(Save, false);
	SaveProfile();
	ShowBanner(FFuelLoc::Tf(TEXT("QUALITY  //  %s"), *FFuelGraphics::PresetName(Save->QualityPreset)), FFuelGraphics::PresetDesc(Save->QualityPreset), 1.6f, FLinearColor(0.22f, 0.86f, 1.f));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Quality preset cycled -> %s (shadow=%d view=%d fx=%d post=%d scale=%d%% mb=%d)"),
		*FFuelGraphics::PresetName(Save->QualityPreset), Save->ShadowQuality, Save->ViewDistanceQuality, Save->EffectsQuality, Save->PostProcessQuality, Save->ResolutionScale, Save->MotionBlur);
}

// ----------------------------------------------------------------------------
// 函数：TogglePause —— 暂停/恢复切换：Racing→Paused 时切页 Pause、暂停索引归零，冻结并关闭玩家与 AI 控制；Paused→Racing 时解冻并恢复控制
//   （注意：不重置车速，修复“打开菜单车速归零”问题）。PlayUISound 播对应音效。
// ----------------------------------------------------------------------------
void AFuelGameMode::TogglePause()
{
	if (Flow == EFuelFlow::Racing)
	{
		Flow = EFuelFlow::Paused;
		Page = EFuelPage::Pause;
		PauseIndex = 0;
		if (Player) { Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		for (AFuelVehicle* AI : AIVehicles) { if (AI) { AI->SetControlsEnabled(false); AI->SetFrozen(true); } }
		if (World) World->SetSimulationPaused(true); // P75：暂停期间冻结世界模拟（昼夜/自动天气/沙暴/粒子/音频），恢复不再跳变或越等越卡
		PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	}
	else if (Flow == EFuelFlow::Paused)
	{
		Flow = EFuelFlow::Racing;
		Page = EFuelPage::Events;
		PauseIndex = 0;
		if (Player) { Player->SetFrozen(false); Player->SetControlsEnabled(true); }
		for (AFuelVehicle* AI : AIVehicles) { if (AI) { AI->SetFrozen(false); AI->SetControlsEnabled(true); } }
		if (World) World->SetSimulationPaused(false);
		PlayUISound(TEXT("SFX_UIBack"), 0.6f);
	}
}

// 函数：ResetPlayerToTrack —— 赛车中：RecoverToTrack(true) 复位并计一次重置、清逆行计时、弹 VEHICLE RECOVERED 横幅；自由驾驶中：复位到最近路线点 ──
void AFuelGameMode::ResetPlayerToTrack()
{
	if (Player && Flow == EFuelFlow::Racing)
	{
		Player->RecoverToTrack(true);
		WrongWayTime = 0.f;
		ShowBanner(FFuelLoc::T(TEXT("VEHICLE RECOVERED")), FFuelLoc::T(TEXT("RESET TO ROUTE  //  +1 RESET")), 1.3f, FLinearColor(0.85f, 0.85f, 0.85f));
		PlayUISound(TEXT("SFX_UIBack"), 0.55f);
	}
	else if (Player && Flow == EFuelFlow::FreeRide)
	{
		Player->RecoverToTrack(false);
		ShowBanner(FFuelLoc::T(TEXT("VEHICLE RECOVERED")), FFuelLoc::T(TEXT("RESET TO NEAREST ROUTE POINT")), 1.5f, FLinearColor(0.85f, 0.85f, 0.85f));
		PlayUISound(TEXT("SFX_UIBack"), 0.55f);
	}
}

// 函数：GetRootLabel / GetPauseLabel —— 主菜单 5 项（赛事/自由驾驶/车库/选项/退出）与暂停菜单 4 项（恢复/重开/图形显示/放弃）的本地化标签 ──
FString AFuelGameMode::GetRootLabel(int32 Index) const
{
	switch (Index)
	{
	case 0: return FFuelLoc::T(TEXT("EVENTS  //  CAREER"));
	case 1: return FFuelLoc::T(TEXT("FREE RIDE  //  OPEN WORLD"));
	case 2: return FFuelLoc::T(TEXT("GARAGE  //  VEHICLES & PAINT"));
	case 3: return FFuelLoc::T(TEXT("OPTIONS  //  GRAPHICS & DISPLAY"));
	case 4: return FFuelLoc::T(TEXT("QUIT TO DESKTOP"));
	default: return TEXT("");
	}
}

FString AFuelGameMode::GetPauseLabel(int32 Index) const
{
	switch (Index)
	{
	case 0: return FFuelLoc::T(TEXT("RESUME EVENT"));
	case 1: return FFuelLoc::T(TEXT("RESTART EVENT"));
	case 2: return FFuelLoc::T(TEXT("GRAPHICS & DISPLAY"));
	case 3: return FFuelLoc::T(TEXT("ABANDON TO EVENTS"));
	default: return TEXT("");
	}
}

// ----------------------------------------------------------------------------
// 函数：MenuAuxKey —— 页面辅助快捷键（仅菜单流程生效）：0=T（Garage→Tune 调校工坊，Events→EventEnv 环境设置）；1=P（Garage→Parts 零件箱）；
//   2=Tab（Tune 循环应用预设 / Parts 切换当前槽选项）；3=R（Tune 恢复原厂调校 / EventEnv 清除自定义环境覆盖并把云量/风力/龙卷风/时间流速
//   恢复默认，渐变回赛事签名）。
// ----------------------------------------------------------------------------
void AFuelGameMode::MenuAuxKey(int32 Key)
{
	if (Flow != EFuelFlow::Menu) return;
	// Key: 0 = T (Garage -> Tuning Workshop, Events -> Event Setup), 1 = P (Garage -> Parts bin),
	//      2 = Tab (cycle preset / part option), 3 = R (reset tuning / reset environment).
	switch (Page)
	{
	case EFuelPage::Garage:
		if (Key == 0)
		{
			TuneSlider = 0;
			Page = EFuelPage::Tune;
			ApplyGarageSetupToShowroom();
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		}
		else if (Key == 1)
		{
			PartsSlot = 0;
			Page = EFuelPage::Parts;
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		}
		// ── P72：Tab(Key 2) 循环车漆质感（金属/哑光/清漆/珠光/霓虹/缎面），实时刷新展厅并保存 ──
		else if (Key == 2 && Save)
		{
			const int32 FC = FuelPaint::FinishCount();
			Save->SelectedFinish = FuelPaint::ClampFinish((Save->SelectedFinish + 1) % FC);
			ConfigureShowroom(true);
			SaveProfile();
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
			UE_LOG(LogTemp, Display, TEXT("[FR-P72] Garage finish=%d %s"), Save->SelectedFinish, *FuelPaint::FinishName(Save->SelectedFinish));
		}
		break;
	case EFuelPage::Tune:
		// ── Tune 页：Tab 循环切换预设；R 恢复原厂调校 ──
		if (Key == 2) ApplyTunePreset(0, true);
		else if (Key == 3) ResetGarageTuning();
		break;
	case EFuelPage::Parts:
		// ── Parts 页：Tab 切换当前槽的下一选项 ──
		if (Key == 2) CyclePartOption(PartsSlot, 1);
		break;
	case EFuelPage::Events:
		if (Key == 0)
		{
			EnvRow = 0;
			Page = EFuelPage::EventEnv;
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		}
		break;
	case EFuelPage::EventEnv:
		if (Key == 3)
		{
			Save->bEnvCustom = false;
			Save->EnvCloudBias = 0.f;
			Save->EnvWindScale = 1.f;
			Save->EnvTornado = 1;
			Save->EnvTimeScale = 1.f;
			// ── EventEnv 页：R 键重置自定义环境（bEnvCustom=false、云量 0、风力 1、龙卷风标准、时间流速 1）并渐变式应用到世界 ──
			ApplyEventEnvPreview(false); // P28: fade back gradually
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
		}
		break;
	default:
		break;
	}
}
