#include "IslandOceanActor.h"

#include "../IslandTerrainData.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "UObject/ConstructorHelpers.h"
#include <limits>

AIslandOceanActor::AIslandOceanActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OceanSurface"));
	SetRootComponent(Surface);
	Surface->SetMobility(EComponentMobility::Movable);
	Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Surface->SetGenerateOverlapEvents(false);
	Surface->SetCanEverAffectNavigation(false);
	Surface->SetCastShadow(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	Surface->SetStaticMesh(Plane.Object);
	// WaterMaterial is intentionally not hard-coded. Assign a project-owned water
	// material in the actor Details panel (or a Blueprint subclass). The public
	// repository does not distribute the third-party material used for the
	// original local validation captures.
}

UPCGComponent* AIslandOceanActor::GetTerrainSourceComponent() const
{
	UPCGComponent* Source = IsValid(TerrainSource) ? TerrainSource->PCGComponent.Get() : ExplicitComponent.Get();
	return IsValid(Source) && GetWorld() && Source->GetWorld() == GetWorld() ? Source : nullptr;
}

void AIslandOceanActor::SetTerrainSourceComponent(UPCGComponent* Component)
{
	TerrainSource = nullptr;
	ExplicitComponent = Component;
	SyncOceanToTerrain();
}

void AIslandOceanActor::SetOceanParameters(const FOceanParameters& NewParameters)
{
	Parameters = NewParameters;
	SyncOceanToTerrain();
}

bool AIslandOceanActor::GetWaterLevelWorldZ(double& Out) const
{
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	if (!Terrain || !Terrain->IsValid())
	{
		Out = std::numeric_limits<double>::quiet_NaN();
		return false;
	}
	Out = Terrain->GetSeaLevelWorldZ() + Parameters.WaterLevelOffsetCm;
	return true;
}

bool AIslandOceanActor::SetWaterLevelWorldZ(double NewWaterLevelWorldZ)
{
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	if (!Terrain || !Terrain->IsValid() || !FMath::IsFinite(NewWaterLevelWorldZ))
	{
		return false;
	}
	Parameters.WaterLevelOffsetCm = NewWaterLevelWorldZ - Terrain->GetSeaLevelWorldZ();
	SyncOceanToTerrain();
	return true;
}

bool AIslandOceanActor::GetWaterDepthAtXY(FVector Location, double& WaterDepthCm) const
{
	double TerrainZ, Depth;
	bool bSubmerged;
	if (!QueryWater(Location, TerrainZ, Depth, bSubmerged))
	{
		WaterDepthCm = std::numeric_limits<double>::quiet_NaN();
		return false;
	}
	WaterDepthCm = Depth;
	return true;
}

bool AIslandOceanActor::IsWorldPositionSubmerged(FVector Location) const
{
	double TerrainZ, Depth;
	bool bSubmerged = false;
	return QueryWater(Location, TerrainZ, Depth, bSubmerged) && bSubmerged;
}

bool AIslandOceanActor::IsTerrainSurfaceSubmergedAtXY(FVector Location) const
{
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	if (!Terrain || !Terrain->IsValid() || !Terrain->IsInsideGrid(Location))
	{
		return false;
	}
	const double TerrainZ = Terrain->GetSeaLevelWorldZ() + Terrain->GetHeightAtLocation(Location);
	return TerrainZ < Terrain->GetSeaLevelWorldZ() + Parameters.WaterLevelOffsetCm;
}

bool AIslandOceanActor::GetOceanBounds(FVector& BoundsMin, FVector& BoundsMax) const
{
	BoundsMin = BoundsMax = FVector::ZeroVector;
	if (!IsOceanValid()) return false;
	const FVector Center = GetActorLocation();
	const double Half = FMath::Max(1.f, Parameters.PlaneExtentCm) * 0.5;
	BoundsMin = FVector(Center.X - Half, Center.Y - Half, Center.Z);
	BoundsMax = FVector(Center.X + Half, Center.Y + Half, Center.Z);
	return true;
}

bool AIslandOceanActor::IsOceanValid() const
{
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	return Terrain && Terrain->IsValid() && MID && Surface && Surface->GetStaticMesh();
}

bool AIslandOceanActor::QueryWater(FVector Location, double& TerrainWorldZ, double& WaterDepthCm, bool& bSubmerged) const
{
	TerrainWorldZ = WaterDepthCm = 0;
	bSubmerged = false;
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	if (!Terrain || !Terrain->IsValid() || !Terrain->IsInsideGrid(Location))
	{
		return false;
	}
	const double WaterZ = Terrain->GetSeaLevelWorldZ() + Parameters.WaterLevelOffsetCm;
	TerrainWorldZ = Terrain->GetSeaLevelWorldZ() + Terrain->GetHeightAtLocation(Location);
	WaterDepthCm = FMath::Max(0.0, WaterZ - TerrainWorldZ);
	bSubmerged = WaterDepthCm > 0 && Location.Z >= TerrainWorldZ && Location.Z < WaterZ;
	return true;
}

bool AIslandOceanActor::SyncOceanToTerrain()
{
	UpdateSubscription();
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	const bool bValid = Terrain && Terrain->IsValid();
	if (bValid)
	{
		FVector Center = Terrain->GetTerrainBounds().GetCenter();
		Center.Z = Terrain->GetSeaLevelWorldZ() + Parameters.WaterLevelOffsetCm + Parameters.RenderOffsetCm;
		const double Scale = FMath::Max(1.f, Parameters.PlaneExtentCm) / 100.;
		SetActorTransform(FTransform(FRotator::ZeroRotator, Center, FVector(Scale, Scale, 1)));
		if (!MID && WaterMaterial)
		{
			MID = UMaterialInstanceDynamic::Create(WaterMaterial, this);
		}
		if (MID)
		{
			Surface->SetMaterial(0, MID);
			MID->SetVectorParameterValue(TEXT("WaterColor"), Parameters.WaterColor);
			MID->SetScalarParameterValue(TEXT("WaveStrength"), Parameters.WaveStrength);
			MID->SetScalarParameterValue(TEXT("WaveSize"), Parameters.WaveSize);
			MID->SetScalarParameterValue(TEXT("FlowSpeed"), Parameters.FlowSpeed);
			MID->SetScalarParameterValue(TEXT("MaxDepth (cm)"), Parameters.MaxDepthCm);
			MID->SetScalarParameterValue(TEXT("CausticIntensity"), Parameters.CausticIntensity);
			MID->SetScalarParameterValue(TEXT("CausticSize"), Parameters.CausticSize);
			MID->SetScalarParameterValue(TEXT("Turbidity"), Parameters.Turbidity);
			const FName RoughnessName(TEXT("\u7C97\u7CD9\u5EA6"));
			float MaterialRoughness;
			if (WaterMaterial->GetScalarParameterValue(FMaterialParameterInfo(RoughnessName), MaterialRoughness))
			{
				MID->SetScalarParameterValue(RoughnessName, Parameters.bOverrideRoughness ? Parameters.Roughness : MaterialRoughness);
			}
		}
	}
	const bool bReady = bValid && MID && Surface->GetStaticMesh();
	Surface->SetVisibility(bReady && Parameters.bVisible);
	double Level = 0;
	if (bValid && GetWaterLevelWorldZ(Level)
		&& (!bHasLastWaterLevel || !FMath::IsNearlyEqual(LastWaterLevelWorldZ, Level, 0.01)))
	{
		LastWaterLevelWorldZ = Level;
		bHasLastWaterLevel = true;
		OnWaterLevelChanged.Broadcast(Level);
	}
	OnOceanChanged.Broadcast();
	return bReady;
}

void AIslandOceanActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncOceanToTerrain();
}

bool AIslandOceanActor::GetTerrainState(int64& Version, EIslandOceanTerrainState& DirtyState) const
{
	auto& Registry = FIslandTerrainRegistry::Get();
	auto* Source = GetTerrainSourceComponent();
	const auto Terrain = Registry.Find(Source);
	Version = Terrain ? Terrain->GetVersion() : 0;
	DirtyState = EIslandOceanTerrainState::Unknown;
	switch (Registry.GetDirtyState(Source))
	{
	case EIslandTerrainDirty::Clean: DirtyState = EIslandOceanTerrainState::Clean; break;
	case EIslandTerrainDirty::Dirty: DirtyState = EIslandOceanTerrainState::Dirty; break;
	default: break;
	}
	return Terrain && Terrain->IsValid();
}

bool AIslandOceanActor::GetTerrainFrame(double& SeaLevelWorldZ, FVector& BoundsMin, FVector& BoundsMax,
	int32& Seed, int32& GridSize, float& BlockSizeCm) const
{
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	SeaLevelWorldZ = BlockSizeCm = 0;
	Seed = GridSize = 0;
	BoundsMin = BoundsMax = FVector::ZeroVector;
	if (!Terrain || !Terrain->IsValid()) return false;
	const FBox Bounds = Terrain->GetTerrainBounds();
	BoundsMin = Bounds.Min;
	BoundsMax = Bounds.Max;
	SeaLevelWorldZ = Terrain->GetSeaLevelWorldZ();
	Seed = Terrain->GetIslandSeed();
	GridSize = Terrain->GetGridSize();
	BlockSizeCm = Terrain->GetBlockSizeCm();
	return true;
}

bool AIslandOceanActor::QueryTerrain(FVector Location, double& HeightWorldZ, FVector& Normal, float& Slope,
	bool& bLand, float& CoastDistanceCells) const
{
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	HeightWorldZ = Slope = CoastDistanceCells = 0;
	Normal = FVector::ZeroVector;
	bLand = false;
	if (!Terrain || !Terrain->IsValid() || !Terrain->IsInsideGrid(Location)) return false;
	const FIntPoint Cell = Terrain->WorldToGrid(Location);
	HeightWorldZ = Terrain->GetSeaLevelWorldZ() + Terrain->GetHeightAtLocation(Location);
	Normal = Terrain->GetNormalAtLocation(Location);
	Slope = Terrain->GetSlopeAtLocation(Location);
	bLand = Terrain->IsLand(Cell.X, Cell.Y);
	CoastDistanceCells = Terrain->GetDistanceToCoast(Cell.X, Cell.Y);
	return true;
}

void AIslandOceanActor::RemoveSubscription()
{
	if (TerrainSubscription.IsValid() && SubscribedSource.IsValid())
	{
		FIslandTerrainRegistry::Get().Unsubscribe(SubscribedSource.Get(), TerrainSubscription);
	}
	TerrainSubscription.Reset();
	SubscribedSource.Reset();
}

void AIslandOceanActor::UpdateSubscription()
{
	UPCGComponent* Source = GetTerrainSourceComponent();
	if (Source && SubscribedSource.Get() == Source && TerrainSubscription.IsValid()) return;
	RemoveSubscription();
	if (Source && !IsTemplate() && !IsActorBeingDestroyed())
	{
		SubscribedSource = Source;
		TerrainSubscription = FIslandTerrainRegistry::Get().Subscribe(Source, FIslandTerrainEvent::FDelegate::CreateWeakLambda(
			this, [this](const UPCGComponent* ChangedSource, EIslandTerrainEvent Event, int64 Version)
			{
				if (ChangedSource != SubscribedSource.Get()) return;
				switch (Event)
				{
				case EIslandTerrainEvent::Published: OnTerrainDataPublished.Broadcast(Version); break;
				case EIslandTerrainEvent::Changed: OnTerrainDataChanged.Broadcast(Version); break;
				case EIslandTerrainEvent::Invalidated: OnTerrainDataInvalidated.Broadcast(Version); break;
				}
				SyncOceanToTerrain();
			}));
	}
}

void AIslandOceanActor::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (!IsTemplate() && Surface) SyncOceanToTerrain();
}

void AIslandOceanActor::PostUnregisterAllComponents()
{
	RemoveSubscription();
	Super::PostUnregisterAllComponents();
}
