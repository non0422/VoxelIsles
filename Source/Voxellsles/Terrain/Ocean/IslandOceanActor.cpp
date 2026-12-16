#include "IslandOceanActor.h"

#include "../IslandTerrainData.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#if WITH_EDITOR
#include "Editor.h"
#include "LevelEditorViewport.h"
#endif
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "UObject/ConstructorHelpers.h"
#include <limits>

AIslandOceanActor::AIslandOceanActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OceanSurface"));
	SetRootComponent(Surface);
	UnderwaterPost = CreateDefaultSubobject<UPostProcessComponent>(TEXT("UnderwaterPost"));
	UnderwaterPost->SetupAttachment(Surface);
	UnderwaterPost->bUnbound = true;
	UnderwaterPost->Priority = 20.0f;
	UnderwaterPost->BlendWeight = 0.0f;
	UnderwaterPost->bEnabled = true;
	Surface->SetMobility(EComponentMobility::Movable);
	Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Surface->SetGenerateOverlapEvents(false);
	Surface->SetCanEverAffectNavigation(false);
	Surface->SetCastShadow(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Water(TEXT("/Game/VoxelIsles/Ocean/Materials/MI_HaiDao_Water.MI_HaiDao_Water"));
	Surface->SetStaticMesh(Plane.Object);
	WaterMaterial = Water.Object;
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
	const double Half = FMath::Max(1.f, EffectivePlaneExtentCm()) * 0.5;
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

float AIslandOceanActor::EffectivePlaneExtentCm() const
{
	if (!Parameters.bAutoRange) return FMath::Max(1.f, Parameters.PlaneExtentCm);
	const auto Terrain = FIslandTerrainRegistry::Get().Find(GetTerrainSourceComponent());
	if (!Terrain || !Terrain->IsValid()) return FMath::Max(1.f, Parameters.PlaneExtentCm);
	const FVector Size = Terrain->GetTerrainBounds().GetSize();
	const float Span = float(FMath::Max(Size.X, Size.Y));
	// Reserve a horizon beyond the overview camera. Water queries still require a terrain column.
	const float HorizonSpan = FMath::Max(200000.f, 4.f * Span);
	return HorizonSpan * (1.f + FMath::Clamp(Parameters.RangeMarginPercent, 0.f, 300.f) * .01f);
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
		const double Scale = FMath::Max(1.f, EffectivePlaneExtentCm()) / 100.;
		SetActorTransform(FTransform(FRotator::ZeroRotator, Center, FVector(Scale, Scale, 1)));
		if (!MID && WaterMaterial)
		{
			MID = UMaterialInstanceDynamic::Create(WaterMaterial, this);
		}
		if (MID)
		{
			Surface->SetMaterial(0, MID);
			ApplyMaterialParameters();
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
	UpdateUnderwaterPost();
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

void AIslandOceanActor::ApplyMaterialParameters()
{
	// Writes Parameters into the existing MID. Never creates an MID and never
	// touches terrain data, so this is safe to call on every property edit.
	if (!MID && Surface)
	{
		// A duplicated (PIE) actor keeps the material instance on the component but
		// not the transient pointer; recover it instead of creating a new instance.
		MID = Cast<UMaterialInstanceDynamic>(Surface->GetMaterial(0));
	}
	if (!MID) return;
	MID->SetVectorParameterValue(TEXT("WaterColor"), Parameters.WaterColor);
	MID->SetVectorParameterValue(TEXT("ShallowColor"), Parameters.ShallowColor);
	MID->SetVectorParameterValue(TEXT("FoamColor"), Parameters.FoamColor);
	float WaveMul = 1.0f, FlowMul = 1.0f;
	switch (Parameters.SeaState)
	{
	case EWOceanSeaState::Calm: WaveMul = 0.45f; FlowMul = 0.55f; break;
	case EWOceanSeaState::Windy: WaveMul = 1.55f; FlowMul = 1.45f; break;
	default: break;
	}
	MID->SetScalarParameterValue(TEXT("WaveStrength"), Parameters.WaveStrength * WaveMul);
	MID->SetScalarParameterValue(TEXT("WaveSize"), Parameters.WaveSize);
	MID->SetScalarParameterValue(TEXT("FlowSpeed"), Parameters.FlowSpeed * FlowMul);
	MID->SetScalarParameterValue(TEXT("WindDirection"), FMath::DegreesToRadians(Parameters.WindDirection));
	MID->SetScalarParameterValue(TEXT("MaxDepth (cm)"), Parameters.MaxDepthCm);
	MID->SetScalarParameterValue(TEXT("CausticIntensity"), Parameters.CausticIntensity);
	MID->SetScalarParameterValue(TEXT("CausticSize"), Parameters.CausticSize);
	MID->SetScalarParameterValue(TEXT("Turbidity"), Parameters.Turbidity);
	MID->SetScalarParameterValue(TEXT("WaterClarity"), Parameters.WaterClarity);
	MID->SetScalarParameterValue(TEXT("ShoreFoamWidth"), Parameters.ShoreFoamWidth);
	MID->SetScalarParameterValue(TEXT("SurfaceOpacity"), Parameters.SurfaceOpacity);
	const FName RoughnessName(TEXT("Roughness"));
	if (WaterMaterial)
	{
		float MaterialRoughness = 0.10f;
		WaterMaterial->GetScalarParameterValue(FMaterialParameterInfo(RoughnessName), MaterialRoughness);
		MID->SetScalarParameterValue(RoughnessName, Parameters.bOverrideRoughness ? Parameters.Roughness : MaterialRoughness);
	}
}

void AIslandOceanActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateUnderwaterPost();
}

void AIslandOceanActor::UpdateUnderwaterPost()
{
	if (!UnderwaterPost) return;
	bool bUnderwater = false;
	FVector Camera = FVector::ZeroVector;
	bool bHaveCamera = false;
	if (GetWorld() && GetWorld()->IsGameWorld())
	{
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				Camera = PC->PlayerCameraManager->GetCameraLocation();
				bHaveCamera = true;
			}
		}
	}
#if WITH_EDITOR
	else if (GEditor && GCurrentLevelEditingViewportClient && !IsTemplate() &&
		GCurrentLevelEditingViewportClient->GetWorld() == GetWorld() && !IsHiddenEd())
	{
		Camera = GCurrentLevelEditingViewportClient->GetViewLocation();
		bHaveCamera = true;
	}
#endif
	if (bHaveCamera && (!GetWorld()->IsGameWorld() || !IsHidden()) &&
		Parameters.bEnableUnderwater && Surface && Surface->IsVisible())
	{
		double TerrainZ = 0, Depth = 0;
		bool bSubmerged = false;
		const FVector Center = GetActorLocation();
		const double Half = GetActorScale3D().X * 50.;
		bUnderwater = Camera.Z < Center.Z - Parameters.RenderOffsetCm &&
			FMath::Abs(Camera.X-Center.X) <= Half && FMath::Abs(Camera.Y-Center.Y) <= Half &&
			QueryWater(Camera, TerrainZ, Depth, bSubmerged) && bSubmerged;
	}
	if (!bUnderwater && !bLastUnderwater && UnderwaterPost->BlendWeight == 0.f) return;
	const float Vis = FMath::Clamp(Parameters.UnderwaterVisibility, 0.f, 1.f);
	const float Murky = FMath::Clamp(1.15f - Vis * 0.85f, 0.25f, 1.f);
	const float Weight = bUnderwater ? 1.0f : 0.0f;
	if (bUnderwater || bLastUnderwater || !FMath::IsNearlyEqual(LastUnderwaterWeight, Weight))
	{
		FPostProcessSettings& S = UnderwaterPost->Settings;
		const FLinearColor Tint = Parameters.UnderwaterColor;
		S.bOverride_ColorGain = bUnderwater;
		S.ColorGain = FVector4(FMath::Lerp(1.0, Tint.R * 2.4, Murky), FMath::Lerp(1.0, Tint.G * 1.9, Murky), FMath::Lerp(1.0, Tint.B * 1.75, Murky), 1.0);
		S.bOverride_ColorSaturation = bUnderwater;
		S.ColorSaturation = FVector4(0.70, 0.94, 1.0, 1.0);
		S.bOverride_ColorContrast = bUnderwater;
		S.ColorContrast = FVector4(1.08, 1.06, 1.04, 1.0);
		S.bOverride_VignetteIntensity = bUnderwater;
		S.VignetteIntensity = 0.35f;
		S.bOverride_BloomIntensity = bUnderwater;
		S.BloomIntensity = 0.12f;
		UnderwaterPost->BlendWeight = Weight;
		LastUnderwaterWeight = Weight;
		bLastUnderwater = bUnderwater;
	}
}

void AIslandOceanActor::SetWaveStrength(float Value)
{
	Parameters.WaveStrength = Value;
	ApplyMaterialParameters();
}

void AIslandOceanActor::SetWaveSize(float Value)
{
	Parameters.WaveSize = Value;
	ApplyMaterialParameters();
}

void AIslandOceanActor::SetFlowSpeed(float Value)
{
	Parameters.FlowSpeed = Value;
	ApplyMaterialParameters();
}

void AIslandOceanActor::SetWaterColor(FLinearColor Value)
{
	Parameters.WaterColor = Value;
	ApplyMaterialParameters();
}

void AIslandOceanActor::SetRoughness(float Value)
{
	Parameters.Roughness = FMath::Clamp(Value, 0.f, 1.f);
	Parameters.bOverrideRoughness = true;
	ApplyMaterialParameters();
}

void AIslandOceanActor::SetMaxDepthCm(float Value)
{
	Parameters.MaxDepthCm = Value;
	ApplyMaterialParameters();
}

void AIslandOceanActor::SetCausticIntensity(float Value)
{
	Parameters.CausticIntensity = Value;
	ApplyMaterialParameters();
}

#if WITH_EDITOR
void AIslandOceanActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	// Details-panel edits apply immediately: this reuses the existing actor, mesh
	// and MID and never triggers terrain generation.
	if (IsTemplate() || IsActorBeingDestroyed()) return;
	SyncOceanToTerrain();
}
#endif

void AIslandOceanActor::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (!IsTemplate() && Surface) SyncOceanToTerrain();
#if WITH_EDITOR
	// Paused level viewports can move without ticking the editor world.
	if (!IsTemplate() && GetWorld() && GetWorld()->WorldType == EWorldType::Editor && !ViewportTicker.IsValid())
	{
		ViewportTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateWeakLambda(this, [this](float)
			{
				UpdateUnderwaterPost();
				return true;
			}), 0.033f);
	}
#endif
}

void AIslandOceanActor::PostUnregisterAllComponents()
{
#if WITH_EDITOR
	FTSTicker::RemoveTicker(ViewportTicker);
	ViewportTicker.Reset();
#endif
	RemoveSubscription();
	Super::PostUnregisterAllComponents();
}
