// WDRockConfig.h - Rock DataAssets (WD-006)
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WDRockTypes.h"
#include "WDRockConfig.generated.h"

struct FWDRockArtRegionInfo;

// Catalog of rock mesh profiles (single source of rock mesh truth).
UCLASS(BlueprintType)
class VOXELLSLES_API UWDCRockProfiles : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rock")
	TArray<FWDRockProfile> RockProfiles;

	const FWDRockProfile* Find(const FString& Name) const;

#if WITH_EDITOR
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Rock")
	void InitializeCatalog();
#endif
};

// Catalog of rock cluster compositions (single source of composition truth).
UCLASS(BlueprintType)
class VOXELLSLES_API UWDCRockCompositions : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rock")
	TArray<FWDRockComposition> Compositions;

	// Selects a composition Id allowed at XY for rock name, honouring local
	// Replace/Exclude regions (mirrors UWDForestCompositions::Allows).
	bool Allows(const TArray<FWDRockArtRegionInfo>& Regions, const FVector2D& XY, const FString& Name, int32& Id) const;

#if WITH_EDITOR
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Rock")
	void InitializeCatalog();
#endif
};
