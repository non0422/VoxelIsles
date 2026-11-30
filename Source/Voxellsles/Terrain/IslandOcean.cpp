#if WITH_EDITOR
#include "IslandOcean.h"

#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PCGComponent.h"
#include "PCGVolume.h"

namespace
{
	const FName ManagedTag(TEXT("IslandOcean.ConsoleManaged"));

	AIslandOceanActor* FindManaged(UPCGComponent* Source)
	{
		if (IsValid(Source) && Source->GetWorld())
		{
			for (TActorIterator<AIslandOceanActor> It(Source->GetWorld()); It; ++It)
			{
				if (It->ActorHasTag(ManagedTag) && It->GetTerrainSourceComponent() == Source)
				{
					return *It;
				}
			}
		}
		return nullptr;
	}

	AActor* SelectedActor()
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		AActor* Actor = Selection && Selection->Num() == 1 ? Cast<AActor>(Selection->GetSelectedObject(0)) : nullptr;
		return Actor && Actor->GetWorld() == GEditor->GetEditorWorldContext().World() ? Actor : nullptr;
	}

	AIslandOceanActor* SelectedOcean()
	{
		AActor* Actor = SelectedActor();
		if (auto* Volume = Cast<APCGVolume>(Actor))
		{
			return FindManaged(Volume->PCGComponent);
		}
		return Cast<AIslandOceanActor>(Actor);
	}

	void Spawn()
	{
		auto* Volume = Cast<APCGVolume>(SelectedActor());
		if (!Volume || !IslandOcean::SpawnOcean(Volume->PCGComponent, FOceanParameters()))
		{
			UE_LOG(LogTemp, Warning, TEXT("SpawnOcean: select one PCG volume with a published island."));
		}
	}

	void Sync() { if (auto* Ocean = SelectedOcean()) Ocean->SyncOceanToTerrain(); }
	void Cleanup() { if (auto* Ocean = SelectedOcean()) Ocean->Destroy(); }
	void Report()
	{
		if (auto* Ocean = SelectedOcean())
		{
			double Level;
			const bool bValid = Ocean->GetWaterLevelWorldZ(Level);
			UE_LOG(LogTemp, Display, TEXT("Ocean %s: valid=%d waterZ=%.2f surface=%s"), *Ocean->GetName(), bValid, Level, *Ocean->GetActorLocation().ToString());
		}
	}

	void SetScalar(const TArray<FString>& Args)
	{
		auto* Ocean = SelectedOcean();
		float Value;
		if (!Ocean || Args.Num() != 2 || !LexTryParseString(Value, *Args[1])) return;
		FOceanParameters Params = Ocean->Parameters;
		const FName Name(*Args[0]);
		if (Name == TEXT("MaxDepth") || Name == TEXT("MaxDepth (cm)")) Params.MaxDepthCm = Value;
		else if (Name == TEXT("WaveStrength")) Params.WaveStrength = Value;
		else if (Name == TEXT("WaveSize")) Params.WaveSize = Value;
		else if (Name == TEXT("FlowSpeed")) Params.FlowSpeed = Value;
		else if (Name == TEXT("CausticIntensity")) Params.CausticIntensity = Value;
		else if (Name == TEXT("CausticSize")) Params.CausticSize = Value;
		else if (Name == TEXT("Turbidity")) Params.Turbidity = Value;
		else if (Name == TEXT("Roughness") || Name == TEXT("\u7C97\u7CD9\u5EA6")) { Params.bOverrideRoughness = true; Params.Roughness = Value; }
		else return;
		Ocean->SetOceanParameters(Params);
	}

	void SetVector(const TArray<FString>& Args)
	{
		auto* Ocean = SelectedOcean();
		if (!Ocean || Args.Num() < 4 || Args.Num() > 5 || FName(*Args[0]) != TEXT("WaterColor")) return;
		FLinearColor Color = FLinearColor::White;
		for (int32 Index = 1; Index < Args.Num(); ++Index)
		{
			if (!LexTryParseString(Color.Component(Index - 1), *Args[Index])) return;
		}
		FOceanParameters Params = Ocean->Parameters;
		Params.WaterColor = Color;
		Ocean->SetOceanParameters(Params);
	}

	FAutoConsoleCommand SpawnCmd(TEXT("VoxelIsles.SpawnOcean"), TEXT("Spawn over selected PCG volume."), FConsoleCommandDelegate::CreateStatic(&Spawn));
	FAutoConsoleCommand SyncCmd(TEXT("VoxelIsles.SyncOcean"), TEXT("Refresh selected ocean."), FConsoleCommandDelegate::CreateStatic(&Sync));
	FAutoConsoleCommand CleanupCmd(TEXT("VoxelIsles.CleanupOcean"), TEXT("Remove selected ocean."), FConsoleCommandDelegate::CreateStatic(&Cleanup));
	FAutoConsoleCommand ReportCmd(TEXT("VoxelIsles.ReportOcean"), TEXT("Report selected ocean."), FConsoleCommandDelegate::CreateStatic(&Report));
	FAutoConsoleCommand ScalarCmd(TEXT("VoxelIsles.SetOceanScalar"), TEXT("Set selected ocean scalar: Name Value"), FConsoleCommandWithArgsDelegate::CreateStatic(&SetScalar));
	FAutoConsoleCommand VectorCmd(TEXT("VoxelIsles.SetOceanVector"), TEXT("Set selected ocean color: WaterColor R G B [A]"), FConsoleCommandWithArgsDelegate::CreateStatic(&SetVector));
}

AIslandOceanActor* IslandOcean::SpawnOcean(UPCGComponent* Source, const FOceanParameters& Parameters)
{
	if (!IsValid(Source) || !Source->GetWorld()) return nullptr;
	auto* Ocean = FindManaged(Source);
	const bool bCreating = !Ocean;
	if (bCreating)
	{
		Ocean = Source->GetWorld()->SpawnActor<AIslandOceanActor>();
		if (!Ocean) return nullptr;
		Ocean->Tags.Add(ManagedTag);
	}
	Ocean->Parameters = Parameters;
	Ocean->SetTerrainSourceComponent(Source);
	double Level;
	if (!Ocean->GetWaterLevelWorldZ(Level))
	{
		if (bCreating) Ocean->Destroy();
		return nullptr;
	}
	return Ocean;
}
#endif // WITH_EDITOR
