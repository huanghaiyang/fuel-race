#include "FuelSandstorm.h"
#include "FuelSandbox.h"
#include "FuelWorld.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Scalability.h"

UFuelSandstormComponent::UFuelSandstormComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UFuelSandstormComponent::Build(AFuelWorld* InOwnerActor)
{
	if (bBuilt) return;
	OwnerWorld = InOwnerActor;
	bBuilt = true;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm engine ready (hybrid layered: wind+sand bed / 3D fluid volume / rotating funnel / streaks+stones)"));
}

int32 UFuelSandstormComponent::GetActiveTornadoCount() const
{
	return (EngineActor && EngineActor->IsProduction()) ? 1 : 0;
}

void UFuelSandstormComponent::UpdateEngine(float Dt, const FVector& CamPosCm, const FVector& CamFwdW, const FVector& WindCmS, bool bStormActive)
{
	if (!bBuilt) return;
	Dt = FMath::Clamp(Dt, 0.f, 0.05f);
	LastCamPos = CamPosCm;

	// Storm density follows the engine's Effects quality tier (0..4); -StormFx= overrides.
	QualityCheckAccum -= Dt;
	if (QualityCheckAccum <= 0.f)
	{
		QualityCheckAccum = 1.f;
		float CmdFx = -1.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("StormFx="), CmdFx))
		{
			DensityScale = FMath::Clamp(CmdFx, 0.1f, 1.f);
		}
		else
		{
			const int32 Q = FMath::Clamp(Scalability::GetQualityLevels().EffectsQuality, 0, 4);
			static const float Map[5] = { 0.45f, 0.60f, 0.80f, 1.0f, 1.0f };
			DensityScale = Map[Q];
		}
	}

	const float Target = bStormActive ? 1.f : 0.f;
	// P28: slower ramp (~4 s in, ~6 s out) so the dust storm builds / clears gradually
	StormAlpha = FMath::FInterpTo(StormAlpha, Target, Dt, bStormActive ? 0.75f : 0.55f);
	if (StormAlpha < 0.002f && Target <= 0.f) StormAlpha = 0.f;
	const float Fade = StormAlpha * FMath::Clamp(DensityScale + 0.15f, 0.f, 1.f);

	if (bStormActive)
	{
		if (!EngineActor && OwnerWorld && OwnerWorld->GetWorld())
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			EngineActor = OwnerWorld->GetWorld()->SpawnActor<AFuelSandboxActor>(AFuelSandboxActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SP);
			if (EngineActor)
			{
				EngineActor->InitProduction(CamPosCm, CamFwdW, WindCmS);
				EngineActor->SetTornadoMode(TornadoMode);
				EngineActor->UpdateProduction(CamPosCm, CamFwdW, WindCmS, Fade);
			}
			bStormLatched = true;
		}
		if (EngineActor)
		{
			EngineActor->UpdateProduction(CamPosCm, CamFwdW, WindCmS, Fade);
		}
	}
	else
	{
		bStormLatched = false;
		if (EngineActor)
		{
			EngineActor->UpdateProduction(CamPosCm, CamFwdW, WindCmS, Fade);
			if (StormAlpha <= 0.01f)
			{
				EngineActor->Destroy();
				EngineActor = nullptr;
			}
		}
	}
}

void UFuelSandstormComponent::SetTornadoMode(int32 Mode)
{
	TornadoMode = FMath::Clamp(Mode, 0, 2);
	if (EngineActor) EngineActor->SetTornadoMode(TornadoMode);
}

FVector UFuelSandstormComponent::GetVehicleWindAccelM(const FVector& PosCm) const
{
	if (EngineActor && EngineActor->IsProduction()) return EngineActor->GetWindAccelAt(PosCm);
	return FVector::ZeroVector;
}

FString UFuelSandstormComponent::GetMetricsLine() const
{
	if (EngineActor) return EngineActor->GetMetricsLine();
	return FString::Printf(TEXT("alpha=%.2f tornados=0 fx=%.2f engine=idle"), StormAlpha, DensityScale);
}

void UFuelSandstormComponent::LogMetrics(const TCHAR* Tag) const
{
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm %s: %s cam=(%.0f,%.0f,%.0f)"), Tag, *GetMetricsLine(), LastCamPos.X, LastCamPos.Y, LastCamPos.Z);
}