#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WDForestTypes.h"
#include "WDForestConfig.generated.h"

struct FWDArtRegionInfo;

UCLASS(BlueprintType)
class VOXELLSLES_API UWDTreeProfiles : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Forest")
	TArray<FWDTreeProfile> TreeProfiles;
#if WITH_EDITOR
	UFUNCTION(CallInEditor, BlueprintCallable, Category="Forest")
	void InitializeCatalog();
#endif
};

UCLASS(BlueprintType)
class VOXELLSLES_API UWDForestCompositions : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Forest")
	TArray<FWDForestComposition> Compositions;
#if WITH_EDITOR
	UFUNCTION(CallInEditor, BlueprintCallable, Category="Forest")
	void InitializeCatalog();
#endif
	bool Allows(const TArray<FWDArtRegionInfo>& Regions, const FVector2D& XY, const FString& Name, int32& Id) const;
};
