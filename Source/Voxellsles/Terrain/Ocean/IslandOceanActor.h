#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IslandOceanActor.generated.h"

class APCGVolume;
class UPCGComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;
class UPostProcessComponent;

UENUM(BlueprintType)
enum class EWOceanSeaState : uint8
{
	Calm	UMETA(DisplayName="Calm"),
	Normal	UMETA(DisplayName="Normal (V9)"),
	Windy	UMETA(DisplayName="Windy")
};

USTRUCT(BlueprintType)
struct VOXELLSLES_API FOceanParameters
{
	GENERATED_BODY()

	/** Logical water height above terrain sea level, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Water Level", meta=(Units="cm"))
	double WaterLevelOffsetCm = 48;
	/** Visual displacement from logical water level, in cm. Does not affect queries. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(Units="cm"))
	double RenderOffsetCm = 0;
	/** Full edge length of the square plane when automatic range is disabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(ClampMin="1", Units="cm", EditCondition="!bAutoRange"))
	float PlaneExtentCm = 1000000;
	/** Fit the ocean surface to the current terrain footprint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|General")
	bool bAutoRange = true;
	/** Extra visual margin above the horizon span (four terrain widths, minimum 2 km). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(ClampMin="0", ClampMax="300", Units="%", EditCondition="bAutoRange"))
	float RangeMarginPercent = 35.0f;
	/** Show the surface when a terrain snapshot is available. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|General")
	bool bVisible = true;
	/** Visual sea condition preset. Does not change logical water level or ecology. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|General")
	EWOceanSeaState SeaState = EWOceanSeaState::Normal;
	/** Base tint of deep water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface")
	FLinearColor WaterColor = FLinearColor(0.018f, 0.17f, 0.29f, 1);
	/** Tint of shallow transparent water near the coast. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface")
	FLinearColor ShallowColor = FLinearColor(0.08f, 0.43f, 0.48f, 1.0f);
	/** Color of stylized breaking foam at the shoreline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Caustics & Shoreline")
	FLinearColor FoamColor = FLinearColor(0.95f, 0.99f, 1.0f, 1);
	/** Shallow-water clarity (lower is murkier, higher lets more bottom detail through). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface", meta=(ClampMin="0.1", ClampMax="2.0"))
	float WaterClarity = 1.0f;
	/** Strength of animated wave normals. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface", meta=(ClampMin="0.0", ClampMax="3.0"))
	float WaveStrength = 1.0f;
	/** Spatial scale of the wave pattern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface", meta=(ClampMin="50", ClampMax="3000", Units="cm"))
	float WaveSize = 600;
	/** Animation speed of the flowing water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface", meta=(ClampMin="0.0", ClampMax="3.0"))
	float FlowSpeed = 0.4f;
	/** Wind / wave travel direction in degrees around +Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Surface", meta=(ClampMin="0", ClampMax="360", Units="deg"))
	float WindDirection = 0.0f;
	/** Material depth range in cm; does not affect logical depth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(ClampMin="10", ClampMax="2000"))
	float MaxDepthCm = 160;
	/** Brightness of underwater caustics. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Caustics & Shoreline", meta=(ClampMin="0", ClampMax="10"))
	float CausticIntensity = 3;
	/** Spatial scale of the caustic pattern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Caustics & Shoreline", meta=(ClampMin="5", ClampMax="500"))
	float CausticSize = 50;
	/** Material turbidity parameter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(ClampMin="0", ClampMax="2"))
	float Turbidity = 0.25f;
	/** Horizontal foam band measured in cm of visible water depth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Caustics & Shoreline", meta=(ClampMin="0", ClampMax="1200", Units="cm"))
	float ShoreFoamWidth = 220.0f;
	/** Surface reflection weight (Single Layer Water opacity input). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(ClampMin="0.05", ClampMax="1.0"))
	float SurfaceOpacity = 0.68f;
	/** Enable a per-ocean override of the source material's roughness. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced")
	bool bOverrideRoughness = false;
	/** Surface roughness when override is enabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Advanced", meta=(EditCondition="bOverrideRoughness", ClampMin="0", ClampMax="1"))
	float Roughness = 0.10f;
	/** Enable underwater post process while the camera is inside water volume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Underwater")
	bool bEnableUnderwater = true;
	/** Underwater visibility (lower values tint and darken more strongly). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Underwater", meta=(ClampMin="0.0", ClampMax="1.0", EditCondition="bEnableUnderwater"))
	float UnderwaterVisibility = 0.75f;
	/** Color multiply tint used underwater. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean|Underwater", meta=(EditCondition="bEnableUnderwater"))
	FLinearColor UnderwaterColor = FLinearColor(0.06f, 0.42f, 0.55f, 1.0f);
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FIslandOceanChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FIslandOceanVersionEvent, int64, Version);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FIslandOceanLevelEvent, double, WaterLevelWorldZ);

UENUM(BlueprintType)
enum class EIslandOceanTerrainState : uint8 { Unknown, Clean, Dirty };

UCLASS(BlueprintType, Blueprintable)
class VOXELLSLES_API AIslandOceanActor : public AActor
{
	GENERATED_BODY()
public:
	AIslandOceanActor();
	/** PCG volume whose last successful terrain publication drives this surface. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Island Ocean|Terrain")
	TObjectPtr<APCGVolume> TerrainSource;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Island Ocean|Surface", meta=(ShowOnlyInnerProperties))
	FOceanParameters Parameters;
#if WITH_EDITORONLY_DATA
	// Per-island authoring metadata. Effective values stay on the graph/generators.
	UPROPERTY()
	TMap<FString,FString> IslandDisabledValues;
	UPROPERTY()
	TSet<FString> IslandExplicitOverrides;
#endif
	UPROPERTY(BlueprintAssignable, Category="Island Ocean")
	FIslandOceanChanged OnOceanChanged;
	/** Fired when a first terrain snapshot is published for this actor's source. */
	UPROPERTY(BlueprintAssignable, Category="Island Ocean|Events")
	FIslandOceanVersionEvent OnTerrainDataPublished;
	/** Fired when an existing snapshot is replaced by a newer publication. */
	UPROPERTY(BlueprintAssignable, Category="Island Ocean|Events")
	FIslandOceanVersionEvent OnTerrainDataChanged;
	/** Fired when the source terrain is cleaned up or removed. */
	UPROPERTY(BlueprintAssignable, Category="Island Ocean|Events")
	FIslandOceanVersionEvent OnTerrainDataInvalidated;
	/** Fired when the logical water level differs from the previous sync. */
	UPROPERTY(BlueprintAssignable, Category="Island Ocean|Events")
	FIslandOceanLevelEvent OnWaterLevelChanged;
	UFUNCTION(BlueprintPure, Category="Island Ocean|Terrain")
	UPCGComponent* GetTerrainSourceComponent() const;
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Terrain")
	void SetTerrainSourceComponent(UPCGComponent* Component);
	UFUNCTION(BlueprintCallable, Category="Island Ocean")
	void SetOceanParameters(const FOceanParameters& NewParameters);

	// Live material setters: each updates the existing MID immediately (no Actor/Mesh/MID
	// recreation, no terrain work) so Blueprint and Details edits are visible right away.
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetWaveStrength(float NewWaveStrength);
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetWaveSize(float NewWaveSize);
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetFlowSpeed(float NewFlowSpeed);
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetWaterColor(FLinearColor NewWaterColor);
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetRoughness(float NewRoughness);
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetMaxDepthCm(float NewMaxDepthCm);
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Live Material")
	void SetCausticIntensity(float NewCausticIntensity);
	UFUNCTION(BlueprintCallable, Category="Island Ocean")
	bool SyncOceanToTerrain();
	UFUNCTION(BlueprintPure, Category="Island Ocean|Water")
	bool GetWaterLevelWorldZ(double& Out) const;
	/** Sets the logical level and moves the surface; never regenerates terrain. Fails without a valid snapshot. */
	UFUNCTION(BlueprintCallable, Category="Island Ocean|Water")
	bool SetWaterLevelWorldZ(double NewWaterLevelWorldZ);
	/** Nonnegative logical water depth (cm) over the containing column. Fails out of grid or without a snapshot. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Water")
	bool GetWaterDepthAtXY(FVector Location, double& WaterDepthCm) const;
	/** True when the point lies between the terrain surface and the logical water level. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Water")
	bool IsWorldPositionSubmerged(FVector Location) const;
	/** True when the terrain column top lies below the logical water level. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Water")
	bool IsTerrainSurfaceSubmergedAtXY(FVector Location) const;
	/** World-space bounds of the visible surface quad; false when the module is not initialized. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Surface")
	bool GetOceanBounds(FVector& BoundsMin, FVector& BoundsMax) const;
	/** True when a terrain snapshot, material instance and plane mesh are all present. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Surface")
	bool IsOceanValid() const;
	/** Queries the containing column. Depth is the nonnegative water column above terrain; submerged compares the point Z to water level. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Water")
	bool QueryWater(FVector Location, double& TerrainWorldZ, double& WaterDepthCm, bool& bSubmerged) const;
	UFUNCTION(BlueprintPure, Category="Island Ocean|Terrain")
	bool GetTerrainState(int64& Version, EIslandOceanTerrainState& DirtyState) const;
	/** Last successful terrain's frame; bounds and distances are in world cm. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Terrain")
	bool GetTerrainFrame(double& SeaLevelWorldZ, FVector& BoundsMin, FVector& BoundsMax, int32& Seed, int32& GridSize, float& BlockSizeCm) const;
	/** Sample terrain within the source footprint. Coast distance is measured in grid cells. */
	UFUNCTION(BlueprintPure, Category="Island Ocean|Terrain")
	bool QueryTerrain(FVector Location, double& HeightWorldZ, FVector& Normal, float& Slope, bool& bLand, float& CoastDistanceCells) const;
protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
#endif
	virtual void PostRegisterAllComponents() override;
	virtual void PostUnregisterAllComponents() override;
#if WITH_EDITOR
	/** Applies Details-panel edits immediately (no Generate, no Tick). */
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
private:
	UPROPERTY()
	TObjectPtr<UPCGComponent> ExplicitComponent;
	UPROPERTY(VisibleAnywhere, Category="Island Ocean")
	TObjectPtr<UStaticMeshComponent> Surface;
	UPROPERTY(VisibleAnywhere, Category="Island Ocean|Underwater")
	TObjectPtr<UPostProcessComponent> UnderwaterPost;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> WaterMaterial;
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UMaterialInstanceDynamic> MID;
	FDelegateHandle TerrainSubscription;
#if WITH_EDITOR
	FTSTicker::FDelegateHandle ViewportTicker;
#endif
	TWeakObjectPtr<UPCGComponent> SubscribedSource;
	double LastWaterLevelWorldZ = 0;
	bool bHasLastWaterLevel = false;
	bool bLastUnderwater = false;
	float LastUnderwaterWeight = -1.f;
	/** Writes Parameters into the existing MID. Never creates a MID. */
	void ApplyMaterialParameters();
	void UpdateSubscription();
	void RemoveSubscription();
	void UpdateUnderwaterPost();
	float EffectivePlaneExtentCm() const;
};
