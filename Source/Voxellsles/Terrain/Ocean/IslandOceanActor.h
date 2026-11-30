#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IslandOceanActor.generated.h"

class APCGVolume;
class UPCGComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct VOXELLSLES_API FOceanParameters
{
	GENERATED_BODY()

	/** Logical water height above terrain sea level, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Water Level")
	double WaterLevelOffsetCm = 48;
	/** Visual displacement from logical water level, in cm. Does not affect queries. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Water Level")
	double RenderOffsetCm = 0;
	/** Full edge length of the square plane, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Surface", meta=(ClampMin="1"))
	float PlaneExtentCm = 1000000;
	/** Show the surface when a terrain snapshot is available. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Surface")
	bool bVisible = true;
	/** Base tint of the water material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	FLinearColor WaterColor = FLinearColor(0.018f, 0.17f, 0.29f, 1);
	/** Strength of the animated waves. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float WaveStrength = 0.55f;
	/** Spatial scale of the wave pattern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float WaveSize = 300;
	/** Animation speed of the flowing water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float FlowSpeed = 0.1f;
	/** Material depth range in cm; does not affect logical depth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float MaxDepthCm = 160;
	/** Brightness of the water caustics. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float CausticIntensity = 3;
	/** Spatial scale of the caustic pattern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float CausticSize = 50;
	/** Material turbidity parameter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	float Turbidity = 0.25f;
	/** Enable a per-ocean override of the source material's roughness. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance")
	bool bOverrideRoughness = false;
	/** Surface roughness when override is enabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Appearance", meta=(EditCondition="bOverrideRoughness", ClampMin="0", ClampMax="1"))
	float Roughness = 0;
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
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Island Ocean|Surface")
	FOceanParameters Parameters;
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
	virtual void PostRegisterAllComponents() override;
	virtual void PostUnregisterAllComponents() override;
private:
	UPROPERTY()
	TObjectPtr<UPCGComponent> ExplicitComponent;
	UPROPERTY(VisibleAnywhere, Category="Island Ocean")
	TObjectPtr<UStaticMeshComponent> Surface;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Island Ocean", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UMaterialInterface> WaterMaterial;
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UMaterialInstanceDynamic> MID;
	FDelegateHandle TerrainSubscription;
	TWeakObjectPtr<UPCGComponent> SubscribedSource;
	double LastWaterLevelWorldZ = 0;
	bool bHasLastWaterLevel = false;
	void UpdateSubscription();
	void RemoveSubscription();
};
