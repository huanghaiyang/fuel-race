// ============================================================================
// 文件：FuelPaceVoice.cpp
// 所属模块：路书语音播报（P94 实现）
// 文件职责：
//   实现 FuelPaceVoice：用 FFuelCopilot::Update/Query 的 P93 路书结果驱动领航员人声。
//   播报节流（每类只播关键节点，避免刷屏）：
//     弯道（主卡片 = 弯道，Q.CurIndex）：
//       - 首次成为目标：念「方向强度 + 短弯/长弯 + 收紧/放开 + 主要地形特征 + 距离档」；距入口 <42m 或已在弯中则念「… + 进弯」；
//       - 同一弯：首次档位 ≥200m → 距入口 ≤100m 提醒「方向强度 + 一百米」；首次档位 100~200m → ≤55m 提醒「… + 五十米」；
//       - 入弯（bInCorner 或距入口 <12m 且尚未念过进弯）→「方向强度 + 进弯」（距上一句 <0.9s 时跳过，避免连弯抢话）。
//     直道（主卡片 = 直道，Q.CurIndex 是直道分段；以“下一弯项下标”为键，跨分段不重复首播）：
//       - 新目标：≥450m 时念「直道 + 距离档 + 下一弯方向强度」，无下一弯念「直道 + 全油门」；≤450m 不念（等弯道预告接管）；
//       - 同一目标：距上次播报剩余距离缩短 ≥400m 且距离档变化 → 补报「直道 + 距离档」。
//   所有播报经 FuelVoice::AnnounceSequence（PrioLow，多段连播），赛事播报（Normal/High）会立即打断路书。
// ============================================================================

#include "FuelPaceVoice.h"
#include "FuelCopilot.h"
#include "FuelVoice.h"
#include "Engine/World.h"

namespace
{
	// ── 节流阈值（与 FuelCopilot.cpp P93 的 CornerPreviewM=400 / NowHoldM=15 对齐）──
	const float CornerEntryM = 12.f;       // 距弯入口 ≤12m 视为进弯
	const float CornerNearCallM = 42.f;    // 新目标弯距入口 <42m：直接念「…进弯」（不念距离档）
	const float ReminderFarAtM = 100.f;    // 首次档位 ≥200m：100m 提醒
	const float ReminderFarMinM = 45.f;    // 100m 提醒窗口下界（再近就只等进弯）
	const float ReminderNearAtM = 55.f;    // 首次档位 100~200m：50m 提醒
	const float StraightMinCallM = 450.f;  // 直道新目标剩余距离 ≤450m 时不首播（等弯道预告接管）
	const float StraightRepeatDropM = 400.f; // 长直道剩余距离每缩短该值补报一次
	const float OffRouteM = 90.f;          // 横向偏离 >90m 视为离开路线（与 HUD 一致），不播报
	const float ProgressJumpBackM = 60.f;  // 进度倒退超过该值视为重开 / 传送 / 圈道回绕，清节流状态
	const double MinGapBetweenPhrases = 0.9; // 同状态机两次播报的最小间隔（秒）

	// 距离档（米）：把连续距离量化到有限词表（VO_P_D50 … VO_P_D5000），按“最近档位”收档
	struct FDistStop { float MaxD; int32 Bucket; };
	const FDistStop GDistStops[] = {
		{70.f, 50}, {130.f, 100}, {180.f, 150}, {230.f, 200}, {280.f, 250}, {330.f, 300}, {380.f, 350}, {450.f, 400},
		{550.f, 500}, {650.f, 600}, {750.f, 700}, {850.f, 800}, {950.f, 900}, {1200.f, 1000}, {1700.f, 1500},
		{2400.f, 2000}, {3400.f, 3000}, {4400.f, 4000}, {1.0e9f, 5000},
	};

	struct FState
	{
		int32 EventIdx = -1;             // 当前状态所属赛事
		FFuelCopilotState Copilot;       // 本模块独立的领航定位状态（不依赖 HUD 绘制）
		float LastProgressM = 0.f;       // 上一帧进度（检测重开/回绕）
		bool bHasLastProgress = false;
		int32 CornerKey = -1;            // 当前节流对应的弯道项下标（-1 = 无）
		int32 StraightKey = -2;          // 当前节流对应的直道目标（下一弯项下标；-1 = 无下一弯/终点；-2 = 未激活）
		int32 StraightCallBucketM = 0;   // 直道上次播报的距离档
		float StraightCallDistM = 0.f;   // 直道上次播报时到目标的剩余距离
		float CornerInitBucketM = 0.f;   // 弯道首次预告时播报的距离档（0 = 未播距离）
		bool bCornerReminderSpoken = false; // 该弯的距离提醒（100m/50m）是否已播
		bool bCornerEntrySpoken = false;    // 该弯的「进弯」是否已播
		double LastSpeakTime = 0.0;      // 上一次路书播报时刻（FPlatformTime::Seconds 基准）
	};

	FState GPace;

	int32 BucketForDist(float D)
	{
		for (const FDistStop& S : GDistStops)
		{
			if (D <= S.MaxD)
			{
				return S.Bucket;
			}
		}
		return 5000;
	}

	const TCHAR* DistLine(int32 BucketM)
	{
		switch (BucketM)
		{
		case 50: return TEXT("VO_P_D50");
		case 100: return TEXT("VO_P_D100");
		case 150: return TEXT("VO_P_D150");
		case 200: return TEXT("VO_P_D200");
		case 250: return TEXT("VO_P_D250");
		case 300: return TEXT("VO_P_D300");
		case 350: return TEXT("VO_P_D350");
		case 400: return TEXT("VO_P_D400");
		case 500: return TEXT("VO_P_D500");
		case 600: return TEXT("VO_P_D600");
		case 700: return TEXT("VO_P_D700");
		case 800: return TEXT("VO_P_D800");
		case 900: return TEXT("VO_P_D900");
		case 1000: return TEXT("VO_P_D1000");
		case 1500: return TEXT("VO_P_D1500");
		case 2000: return TEXT("VO_P_D2000");
		case 3000: return TEXT("VO_P_D3000");
		case 4000: return TEXT("VO_P_D4000");
		case 5000: return TEXT("VO_P_D5000");
		default: return TEXT("VO_P_D400");
		}
	}

	// 方向 + 强度：VO_P_R1..R6 / VO_P_L1..L6（AngleDeg 正 = 右弯）
	const TCHAR* DirLine(const FFuelPaceNote& N)
	{
		static const TCHAR* GRight[6] = { TEXT("VO_P_R1"), TEXT("VO_P_R2"), TEXT("VO_P_R3"), TEXT("VO_P_R4"), TEXT("VO_P_R5"), TEXT("VO_P_R6") };
		static const TCHAR* GLeft[6] = { TEXT("VO_P_L1"), TEXT("VO_P_L2"), TEXT("VO_P_L3"), TEXT("VO_P_L4"), TEXT("VO_P_L5"), TEXT("VO_P_L6") };
		const int32 Idx = FMath::Clamp(N.Severity, 1, 6) - 1;
		return (N.AngleDeg > 0.f) ? GRight[Idx] : GLeft[Idx];
	}

	// 弯形修饰 + 主要地形特征（与 HUD 同优先级：跳坡 > 坡顶 > 凹谷 > 颠簸 > 陡上坡 > 陡下坡）
	void AddCornerModifiers(TArray<FString>& Lines, const FFuelPaceNote& N)
	{
		if (N.bShort) Lines.Add(TEXT("VO_P_SHORT"));
		else if (N.bLong) Lines.Add(TEXT("VO_P_LONG"));
		if (N.Modifier == 1) Lines.Add(TEXT("VO_P_TIGHT"));
		else if (N.Modifier == 2) Lines.Add(TEXT("VO_P_OPEN"));
		if (N.Flags & EFuelPaceFlag::Jump) Lines.Add(TEXT("VO_P_JUMP"));
		else if (N.Flags & EFuelPaceFlag::Crest) Lines.Add(TEXT("VO_P_CREST"));
		else if (N.Flags & EFuelPaceFlag::Dip) Lines.Add(TEXT("VO_P_DIP"));
		else if (N.Flags & EFuelPaceFlag::Bumps) Lines.Add(TEXT("VO_P_BUMPS"));
		else if (N.Flags & EFuelPaceFlag::SteepUp) Lines.Add(TEXT("VO_P_STEEPUP"));
		else if (N.Flags & EFuelPaceFlag::SteepDown) Lines.Add(TEXT("VO_P_STEEPDN"));
	}

	void Speak(UWorld* World, const TArray<FString>& Lines, const FString& Ctx)
	{
		if (Lines.Num() == 0)
		{
			return;
		}
		FString Joined;
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			if (i > 0) Joined += TEXT("+");
			Joined += Lines[i];
		}
		UE_LOG(LogTemp, Display, TEXT("[FR-PACEVOICE] say=%s segs=%d (%s)"), *Joined, Lines.Num(), *Ctx);
		FuelVoice::AnnounceSequence(World, Lines, 0.90f, FuelVoice::PrioLow);
	}

	void ClearCadence()
	{
		GPace.CornerKey = -1;
		GPace.StraightKey = -2;
		GPace.StraightCallBucketM = 0;
		GPace.StraightCallDistM = 0.f;
		GPace.CornerInitBucketM = 0.f;
		GPace.bCornerReminderSpoken = false;
		GPace.bCornerEntrySpoken = false;
	}
}

namespace FuelPaceVoice
{
	void Reset()
	{
		GPace = FState();
	}

	void Tick(UWorld* World, int32 EventIdx, const FVector& PlayerPosCm)
	{
		if (!World)
		{
			return;
		}
		const FFuelPaceRoute* Rt = FFuelCopilot::GetRoute(EventIdx);
		if (!Rt || Rt->PtsM.Num() < 2 || Rt->Notes.Num() == 0)
		{
			if (GPace.EventIdx != -1)
			{
				Reset();
			}
			return;
		}
		if (GPace.EventIdx != EventIdx)
		{
			Reset();
			GPace.EventIdx = EventIdx;
		}
		FFuelCopilot::Update(EventIdx, PlayerPosCm, GPace.Copilot);
		if (!GPace.Copilot.bValid)
		{
			return;
		}
		const float P = GPace.Copilot.ProgressM;
		if (GPace.bHasLastProgress && P < GPace.LastProgressM - ProgressJumpBackM)
		{
			// 重开 / 传送 / 圈道回绕：清节流键（保留赛事索引与定位游标）
			ClearCadence();
		}
		GPace.LastProgressM = P;
		GPace.bHasLastProgress = true;
		if (FMath::Abs(GPace.Copilot.LateralM) > OffRouteM)
		{
			return; // 离开路线（自由驾驶）不播报
		}

		FFuelPaceQuery Q;
		FFuelCopilot::Query(*Rt, P, Q);
		if (Q.CurIndex < 0 || !Rt->Notes.IsValidIndex(Q.CurIndex))
		{
			return;
		}
		const FFuelPaceNote& Nt = Rt->Notes[Q.CurIndex];
		const double Now = FPlatformTime::Seconds();

		if (!Nt.bStraight)
		{
			// ================= 弯道播报 =================
			if (GPace.CornerKey != Q.CurIndex)
			{
				// 新目标弯道：首播完整路书
				GPace.CornerKey = Q.CurIndex;
				GPace.CornerInitBucketM = 0.f;
				GPace.bCornerReminderSpoken = false;
				GPace.bCornerEntrySpoken = false;
				TArray<FString> Lines;
				Lines.Add(FString(DirLine(Nt)));
				AddCornerModifiers(Lines, Nt);
				if (Q.bInCorner || Q.CurDistM < CornerNearCallM)
				{
					Lines.Add(TEXT("VO_P_ENTRY"));
					GPace.bCornerEntrySpoken = true;
				}
				else
				{
					const int32 Bucket = BucketForDist(Q.CurDistM);
					Lines.Add(FString(DistLine(Bucket)));
					GPace.CornerInitBucketM = (float)Bucket;
				}
				Speak(World, Lines, FString::Printf(TEXT("corner#%d sev=%d dist=%.0fm%s"), Q.CurIndex, Nt.Severity, Q.CurDistM, Q.bInCorner ? TEXT(" in") : TEXT("")));
				GPace.LastSpeakTime = Now;
			}
			else
			{
				const TCHAR* Dir = DirLine(Nt);
				if (!GPace.bCornerEntrySpoken && (Q.bInCorner || Q.CurDistM < CornerEntryM))
				{
					// 入弯提示：仅在距上一句 ≥0.9s 时播（极近连弯时避免抢话）
					GPace.bCornerEntrySpoken = true;
					if (Now - GPace.LastSpeakTime >= MinGapBetweenPhrases)
					{
						TArray<FString> Lines;
						Lines.Add(FString(Dir));
						Lines.Add(TEXT("VO_P_ENTRY"));
						Speak(World, Lines, FString::Printf(TEXT("corner#%d ENTRY dist=%.0fm"), Q.CurIndex, Q.CurDistM));
						GPace.LastSpeakTime = Now;
					}
				}
				else if (!GPace.bCornerReminderSpoken && GPace.CornerInitBucketM >= 200.f && Q.CurDistM <= ReminderFarAtM && Q.CurDistM > ReminderFarMinM)
				{
					GPace.bCornerReminderSpoken = true;
					if (Now - GPace.LastSpeakTime >= MinGapBetweenPhrases)
					{
						TArray<FString> Lines;
						Lines.Add(FString(Dir));
						Lines.Add(TEXT("VO_P_D100"));
						Speak(World, Lines, FString::Printf(TEXT("corner#%d reminder dist=%.0fm"), Q.CurIndex, Q.CurDistM));
						GPace.LastSpeakTime = Now;
					}
				}
				else if (!GPace.bCornerReminderSpoken && GPace.CornerInitBucketM > 100.f && GPace.CornerInitBucketM < 200.f && Q.CurDistM <= ReminderNearAtM)
				{
					GPace.bCornerReminderSpoken = true;
					if (Now - GPace.LastSpeakTime >= MinGapBetweenPhrases)
					{
						TArray<FString> Lines;
						Lines.Add(FString(Dir));
						Lines.Add(TEXT("VO_P_D50"));
						Speak(World, Lines, FString::Printf(TEXT("corner#%d reminder dist=%.0fm"), Q.CurIndex, Q.CurDistM));
						GPace.LastSpeakTime = Now;
					}
				}
			}
		}
		else
		{
			// ================= 直道播报 =================
			int32 NextCorner = -1;
			if (Q.Count > 0 && Q.UpIndex[0] >= 0 && Rt->Notes.IsValidIndex(Q.UpIndex[0]))
			{
				NextCorner = Q.UpIndex[0];
			}
			const int32 Key = (NextCorner >= 0) ? NextCorner : -1;
			const float D = FMath::Max(0.f, Q.CurDistM);
			if (GPace.StraightKey != Key)
			{
				// 新直道目标（以“下一弯”为键：跨直道分段不重复首播）
				GPace.StraightKey = Key;
				GPace.StraightCallDistM = D;
				GPace.StraightCallBucketM = BucketForDist(D);
				if (D > StraightMinCallM)
				{
					TArray<FString> Lines;
					Lines.Add(TEXT("VO_P_STRAIGHT"));
					if (NextCorner >= 0)
					{
						Lines.Add(FString(DistLine(GPace.StraightCallBucketM)));
						Lines.Add(FString(DirLine(Rt->Notes[NextCorner])));
					}
					else
					{
						Lines.Add(TEXT("VO_P_FLATOUT"));
					}
					Speak(World, Lines, FString::Printf(TEXT("straight key=%d dist=%.0fm nextCorner=%d"), Key, D, NextCorner));
					GPace.LastSpeakTime = Now;
				}
			}
			else if (D > 430.f && (GPace.StraightCallDistM - D) >= StraightRepeatDropM && (Now - GPace.LastSpeakTime) >= 1.5)
			{
				// 长直道：剩余距离每降一档补报「直道 + 距离」
				const int32 Bucket = BucketForDist(D);
				GPace.StraightCallDistM = D;
				if (Bucket != GPace.StraightCallBucketM)
				{
					GPace.StraightCallBucketM = Bucket;
					TArray<FString> Lines;
					Lines.Add(TEXT("VO_P_STRAIGHT"));
					Lines.Add(FString(DistLine(Bucket)));
					Speak(World, Lines, FString::Printf(TEXT("straight repeat dist=%.0fm bucket=%d"), D, Bucket));
					GPace.LastSpeakTime = Now;
				}
			}
		}
	}
}
