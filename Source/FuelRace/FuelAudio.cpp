// ============================================================================
// 文件：FuelAudio.cpp
// 所属模块：音频（P62 全局音频工具实现）
// 文件职责：
//   实现 FuelAudio 命名空间的全部接口：全局音量混音状态、音效资产弱引用缓存、2D/3D 一次性播放、
//   循环 UAudioComponent 驱动，以及按半径创建的线性衰减 USoundAttenuation。
// 说明：所有播放接口都会跳过空资产（资产缺失只静音不崩溃）；3D 衰减对象每次播放临时创建（短生命周期，由 GC 回收）。
// ============================================================================

#include "FuelAudio.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"

namespace
{
	// ── 全局混音（0..1）：Master × Sfx 为最终音效增益 ──
	float GMasterVolume = 0.85f;
	float GSfxVolume = 0.85f;
	// ── 资产弱引用缓存：名称 → SoundBase（GC 后自动失效并重载）──
	TMap<FString, TWeakObjectPtr<USoundBase>> GSoundCache;
}

void FuelAudio::SetMix(float InMaster, float InSfx)
{
	GMasterVolume = FMath::Clamp(InMaster, 0.f, 1.f);
	GSfxVolume = FMath::Clamp(InSfx, 0.f, 1.f);
}

float FuelAudio::GetMasterVolume() { return GMasterVolume; }
float FuelAudio::GetSfxVolume() { return GSfxVolume; }
float FuelAudio::SfxGain() { return GMasterVolume * GSfxVolume; }

USoundBase* FuelAudio::Get(const TCHAR* Name)
{
	if (!Name || !*Name) return nullptr;
	const FString Key(Name);
	if (TWeakObjectPtr<USoundBase>* Found = GSoundCache.Find(Key))
	{
		if (USoundBase* S = Found->Get()) return S;
	}
	USoundBase* S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Audio/%s.%s"), Name, Name));
	if (S) GSoundCache.Add(Key, S);
	return S;
}

void FuelAudio::Play2D(UWorld* World, const TCHAR* Name, float Volume, float Pitch, float PitchJitter)
{
	if (!World) return;
	const float G = SfxGain();
	if (G <= 0.0005f) return;
	USoundBase* S = Get(Name);
	if (!S) return;
	const float P = FMath::Clamp(Pitch + (PitchJitter > 0.f ? FMath::FRandRange(-PitchJitter, PitchJitter) : 0.f), 0.25f, 3.f);
	UGameplayStatics::PlaySound2D(World, S, FMath::Max(0.f, Volume * G), P);
}

void FuelAudio::PlayAt(UWorld* World, const TCHAR* Name, const FVector& LocationCm, float Volume, float Pitch, float RadiusCm, float PitchJitter)
{
	if (!World) return;
	const float G = SfxGain();
	if (G <= 0.0005f) return;
	USoundBase* S = Get(Name);
	if (!S) return;
	// 每次播放创建临时线性衰减：内圈 3m 满音量，RadiusCm 处衰减为 0
	USoundAttenuation* Att = NewObject<USoundAttenuation>(World);
	if (Att)
	{
		Att->Attenuation.bAttenuate = true;
		Att->Attenuation.bSpatialize = true;
		Att->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
		Att->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
		Att->Attenuation.AttenuationShapeExtents = FVector(300.f, 0.f, 0.f);
		Att->Attenuation.FalloffDistance = FMath::Max(500.f, RadiusCm);
	}
	const float P = FMath::Clamp(Pitch + (PitchJitter > 0.f ? FMath::FRandRange(-PitchJitter, PitchJitter) : 0.f), 0.25f, 3.f);
	UGameplayStatics::PlaySoundAtLocation(World, S, LocationCm, FRotator::ZeroRotator, FMath::Max(0.f, Volume * G), P, 0.f, Att);
}

void FuelAudio::DriveLoop(UAudioComponent* Comp, const TCHAR* Name, float Volume, float Pitch, float Gain)
{
	if (!Comp) return;
	USoundBase* S = Get(Name);
	if (!S) return;
	if (Comp->Sound != S)
	{
		Comp->SetSound(S);
	}
	const float G = Gain >= 0.f ? Gain : SfxGain();
	if (Volume > 0.003f && G > 0.0005f)
	{
		if (!Comp->IsPlaying()) Comp->Play();
		Comp->SetVolumeMultiplier(FMath::Max(0.f, Volume * G));
		Comp->SetPitchMultiplier(FMath::Clamp(Pitch, 0.25f, 3.f));
	}
	else if (Comp->IsPlaying())
	{
		Comp->SetVolumeMultiplier(0.f);
	}
}