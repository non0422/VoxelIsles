#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PCGVolume.h"
#include "Containers/Ticker.h"
#include "Common/WDEcosystem.h"
#include "WDGroundCover.generated.h"

UENUM(BlueprintType)
enum class EWDCoverMode : uint8 { Add, Reduce, Replace, Exclude };

USTRUCT(BlueprintType)
struct FWDCoverZone
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Region",meta=(ToolTip="Actor with a closed spline, world XY.")) TObjectPtr<AActor> Spline;
	UPROPERTY(EditAnywhere, Category="Region",meta=(ToolTip="Blend operation on local density.")) EWDCoverMode Mode = EWDCoverMode::Exclude;
	UPROPERTY(EditAnywhere, Category="Region",meta=(ToolTip="Higher values apply last.")) int32 Priority = 0;
	UPROPERTY(EditAnywhere, Category="Region",meta=(ClampMin="0",Units="cm",ToolTip="Fade inside the boundary.")) float Falloff = 150;
	UPROPERTY(EditAnywhere, Category="Region",meta=(ClampMin="0",ClampMax="4",ToolTip="Density to add, subtract or replace.")) float Amount = 1;
};

USTRUCT(BlueprintType)
struct FWDCoverBranch
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ToolTip="Independent random stream.")) int32 Seed=17;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="0",ClampMax="5",ToolTip="Probability multiplier.")) float Density=1;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="0",ClampMax="500",Units="cm",ToolTip="Minimum spacing within this layer.")) float Spacing=55;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="0.1",ClampMax="3",ToolTip="Uniform size multiplier.")) float Size=1;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="0",ClampMax="1",ToolTip="Fraction sampled in elliptical patches.")) float Clusters=.55f;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="1",ClampMax="3000",Units="cm",ToolTip="Patch major radius.")) float Radius=380;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="0",ClampMax="500000",ToolTip="Maximum candidate count.")) int32 Samples=140000;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ClampMin="0",ClampMax="200000",ToolTip="Maximum accepted instances.")) int32 Budget=40000;
	UPROPERTY(EditAnywhere,Category="Distribution",meta=(ToolTip="Relative probability in resource catalog order. Zero disables.")) TArray<float> Weights;
	UPROPERTY(EditAnywhere,Category="Sand",meta=(ClampMin="0",ClampMax="5",ToolTip="Independent sand density multiplier for this layer.")) float SandDensity=1;
	UPROPERTY(EditAnywhere,Category="Sand",meta=(ToolTip="Sand probability in resource catalog order. Zero disables that mesh on sand. Empty falls back to the low short grass whitelist.")) TArray<float> SandWeights;
};

UCLASS(BlueprintType)
class UWDCoverResources : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere,Category="Resources") TArray<TObjectPtr<UStaticMesh>> Decoration;
	UPROPERTY(EditAnywhere,Category="Resources") TArray<TObjectPtr<UStaticMesh>> Flower;
	UPROPERTY(EditAnywhere,Category="Resources") TArray<TObjectPtr<UStaticMesh>> Grass;
	UPROPERTY(EditAnywhere,Category="Resources",meta=(ToolTip="Optional ISM material by source palette name.")) TMap<FName,TObjectPtr<UMaterialInterface>> Palettes;
};

USTRUCT(BlueprintType)
struct FWDCoverEnvironment
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="5",ToolTip="Sand probability multiplier.")) float Beach=.035f;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="5",ToolTip="Multiplier at shoreline, fades over eight cells.")) float Coast=.35f;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="5",ToolTip="Forest region multiplier.")) float Forest=1.2f;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="5",ToolTip="Multiplier within 250 cm of rock edges.")) float RockEdge=1.8f;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="5",ToolTip="Open land multiplier.")) float Plains=1;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="2",ToolTip="Multiplier at 3000 cm above sea.")) float Elevation=.1f;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="2",ToolTip="Multiplier at 60 percent grade.")) float Slope=.06f;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="1",ClampMax="32",ToolTip="Cells over which the shoreline density fades.")) float CoastDistance=8;
	UPROPERTY(EditAnywhere,Category="Weights",meta=(ClampMin="0",ClampMax="16",ToolTip="Neighborhood radius in cells used to blend sand density toward grass at the sand boundary.")) float SandEdgeCells=2;
};

UCLASS(BlueprintType)
class UWDCoverClimate : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere,Category="Climate") FWDCoverEnvironment Defaults;
};

struct FWDCoverRecord
{
	FWDEcoObstacle Object;
	float Density;
	FName Mesh;
};

struct FWDCoverVersions
{
	FString GeneratorID;
	int64 Generation=0, Terrain=0, Forest=0, Rock=0;
};

UCLASS(Blueprintable)
class VOXELLSLES_API AWDGroundCoverGenerator : public APCGVolume
{
	GENERATED_BODY()
public:
	AWDGroundCoverGenerator(const FObjectInitializer& Init);
	virtual void PostRegisterAllComponents() override;
	virtual void BeginPlay() override;
	UPROPERTY(EditAnywhere,Category="General",meta=(ToolTip="Terrain PCG volume name or editor label shared by the ecosystem.")) FString TerrainVolumeActorName=TEXT("PCGVolume1");
	UFUNCTION(CallInEditor,BlueprintCallable,Category="General",meta=(DisplayName="Generate")) void GenerateCover();
	UFUNCTION(CallInEditor,BlueprintCallable,Category="General",meta=(DisplayName="Cleanup")) void CleanupCover();
	UFUNCTION(CallInEditor,BlueprintCallable,Category="General",meta=(DisplayName="Reset")) void ResetCover();
	UFUNCTION(BlueprintPure,Category="General") bool IsCoverCurrent() const;
	UFUNCTION(BlueprintCallable,Category="General") void CancelCover();
	bool ExportEcosystem(FWDCoverVersions& Versions,TArray<FWDEcoObstacle>& Out) const;
	bool QueryEcosystemBatch(TConstArrayView<FVector2D> XY,float Radius,FWDCoverVersions& Versions,TArray<FWDEcoQuery>& Out) const;
	UPROPERTY(EditAnywhere,Category="General",meta=(ToolTip="Shared seed mixed into each layer.")) int32 Seed=7417;
	UPROPERTY(EditAnywhere,Category="General",meta=(ClampMin="0",ClampMax="5",ToolTip="All layer density multiplier.")) float Density=1;
	UPROPERTY(EditAnywhere,Category="General",meta=(ClampMin="0.1",ClampMax="3",ToolTip="All layer scale multiplier.")) float Size=1;
	UPROPERTY(EditAnywhere,Category="General",meta=(ToolTip="Generate decorations first.")) bool bDecoration=true;
	UPROPERTY(EditAnywhere,Category="General",meta=(ToolTip="Generate flowers second.")) bool bFlower=true;
	UPROPERTY(EditAnywhere,Category="General",meta=(ToolTip="Generate grass last.")) bool bGrass=true;
	UPROPERTY(EditAnywhere,Category="General",meta=(ToolTip="Ordered mesh catalog.")) TObjectPtr<UWDCoverResources> Resources;
	UPROPERTY(EditAnywhere,Category="Decoration",meta=(ToolTip="Decoration sampling and resources.")) FWDCoverBranch Decoration;
	UPROPERTY(EditAnywhere,Category="Flower",meta=(ToolTip="Flower sampling and resources.")) FWDCoverBranch Flower;
	UPROPERTY(EditAnywhere,Category="Grass",meta=(ToolTip="Grass sampling and resources.")) FWDCoverBranch Grass;
	UPROPERTY(EditAnywhere,Category="Environment",meta=(ToolTip="Climate preset copied by Reset.")) TObjectPtr<UWDCoverClimate> Climate;
	UPROPERTY(EditAnywhere,Category="Environment",meta=(ToolTip="Instance-specific habitat weights.")) FWDCoverEnvironment Environment;
	UPROPERTY(EditInstanceOnly,Category="Region",meta=(ToolTip="Optional closed spline actor restricting generation.")) TObjectPtr<AActor> MainSpline;
	UPROPERTY(EditInstanceOnly,Category="Region",meta=(ToolTip="Local spline overrides in priority order.")) TArray<FWDCoverZone> Zones;
	UPROPERTY(EditAnywhere,Category="Placement",meta=(ClampMin="0",ClampMax="3",Units="cm",ToolTip="Root embed, limited to 10 percent of height.")) float Sink=1;
	UPROPERTY(EditAnywhere,Category="Placement",meta=(ClampMin="0",ClampMax="360",Units="deg",ToolTip="Random yaw range from zero.")) float Yaw=360;
	UPROPERTY(EditAnywhere,Category="Placement",meta=(ClampMin="0",ClampMax="0.8",ToolTip="Symmetric relative scale variation.")) float Variation=.25f;
	UPROPERTY(EditAnywhere,Category="Placement",meta=(ClampMin="0",ClampMax="4",Units="cm",ToolTip="Maximum height spread. Below 4 cm, also probe 4 minus this value farther out for voxel edge clearance.")) float Support=4;
	UPROPERTY(EditAnywhere,Category="Placement",meta=(ClampMin="0",ClampMax="200",Units="cm",ToolTip="Extra trunk and rock clearance.")) float Avoidance=8;
	UPROPERTY(EditAnywhere,Category="Placement",meta=(ClampMin="0",ClampMax="1",ToolTip="Blend toward voxel centers.")) float Grid=.35f;
	UPROPERTY(EditAnywhere,Category="Performance",meta=(ClampMin="0",ClampMax="200000",ToolTip="Shared hard cap in priority order.")) int32 Limit=50000;
	UPROPERTY(EditAnywhere,Category="Performance",meta=(ClampMin="0",ClampMax="8",ToolTip="0 automatic, 1 first LOD.")) int32 ForcedLOD=0;
	UPROPERTY(EditAnywhere,Category="Performance",meta=(ClampMin="500",ClampMax="100000",Units="cm",ToolTip="End of instance visibility.")) int32 Cull=12000;
	UPROPERTY(EditAnywhere,Category="Performance",meta=(ToolTip="Cast shadows from all cover.")) bool bShadows=false;
	UPROPERTY(EditAnywhere,Category="Performance",meta=(ToolTip="Query collision on decoration meshes only.")) bool bDecorationCollision=false;
	UPROPERTY(EditAnywhere,Category="Debug",meta=(ToolTip="Show forest and rock edge samples.")) bool bRegions=false;
	UPROPERTY(EditAnywhere,Category="Debug",meta=(ToolTip="Visualize acceptance probability.")) bool bShowDensity=false;
	UPROPERTY(EditAnywhere,Category="Debug",meta=(ToolTip="Draw occupied radii.")) bool bOccupancy=false;
	UPROPERTY(EditAnywhere,Category="Debug",meta=(ToolTip="Log rejection counts by gate.")) bool bRejections=false;
	UPROPERTY(VisibleInstanceOnly,Transient,Category="General") FString Status;
	UPROPERTY(VisibleInstanceOnly,Transient,Category="General") int64 GenerationVersion=0;
	UPROPERTY(VisibleInstanceOnly,Transient,Category="General") int64 ForestVersion=0;
	UPROPERTY(VisibleInstanceOnly,Transient,Category="General") int64 RockVersion=0;
	UPROPERTY(VisibleInstanceOnly,Transient,Category="General") int64 TerrainVersion=0;
	bool QueryCoverBatch(TConstArrayView<FVector2D> XY,float Radius,TArray<TArray<FWDCoverRecord>>& Out) const;
	bool ExportCover(TArray<FWDCoverRecord>& Out) const;
	void ExecuteCover();
private:
	friend struct FIslandPIEBridge;
	void ClearInstances(UPCGComponent*);
	bool Sources(bool Capture);
	bool bReady=false;
	bool bRequested=false;
	FWDEcoIndex Index;
	TMap<uint64,FWDCoverRecord> Records;
	TWeakObjectPtr<class AWDForestGenerator> Trees;
	TWeakObjectPtr<class AWDRockGenerator> Rocks;
	TWeakPtr<const class FIslandTerrainDataProvider> Terrain;
	double Water=0;
	bool UpstreamReady();
	void ArmAutoRestore();
	bool bAutoRestore=false;
	FTSTicker::FDelegateHandle AutoRestoreHandle;
};
