#include "WDTerrain.h"
#include "WDRegion.h"
#include "WDDistribution.h"
#include "WDCluster.h"
#include "WDPlacement.h"
#include "WDUtilities.h"
#include "../../Terrain/IslandTerrainData.h"
#include "../../Terrain/Ocean/IslandOceanActor.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"

static UPCGComponent* SourceFor(UWorld* World, const FString& Name, UPCGComponent* Exec)
{
	if (!World) return nullptr;
	if (Name.IsEmpty()) return Exec && Exec->GetWorld() == World ? Exec : nullptr;
	UPCGComponent* Found = nullptr;
	for (TActorIterator<APCGVolume> It(World); It; ++It)
	{
		if (It->ActorHasTag("IslandToolkitDraft")) continue;
		if (It->GetFName() != FName(*Name) && It->GetActorNameOrLabel() != Name &&
			!(World->IsGameWorld() && Name=="PCGVolume1" && It->GetFName()=="PCGVolume_1")) continue;
		if (Found) return nullptr;
		Found = It->PCGComponent.Get();
	}
	return Found;
}

TSharedPtr<const FIslandTerrainDataProvider> WDTerrain::Resolve(UWorld* World, const FString& Name, UPCGComponent* Exec)
{
	UPCGComponent* Source = SourceFor(World, Name, Exec);
	return Source ? FIslandTerrainRegistry::Get().Find(Source) : nullptr;
}

bool WDTerrain::Sample(const FIslandTerrainDataProvider& Provider, const FVector& World, float SlopeRadiusCm, FWDTerrainSample& Out, TOptional<double> WaterZ)
{
	Out = FWDTerrainSample();
	Out.bInsideGrid = Provider.IsInsideGrid(World);
	if (!Out.bInsideGrid)
	{
		return false;
	}
	Out.Grid = Provider.WorldToGrid(World);
	Out.HeightCm = Provider.GetHeightAtLocation(World);
	Out.bLand = Provider.IsLand(Out.Grid.X, Out.Grid.Y) && Out.HeightCm > 0.0f;
	Out.SlopeRatio = WDPlacement::MacroSlope(Provider, World, SlopeRadiusCm);
	Out.CoastCells = static_cast<float>(Provider.GetDistanceToCoast(Out.Grid.X, Out.Grid.Y));
	Out.SeaLevelWorldZ = Provider.GetSeaLevelWorldZ();
	Out.TerrainVersion = Provider.GetVersion();
	Out.bValid = FMath::IsFinite(Out.SurfaceWorldZ());
	if (WaterZ.IsSet() && FMath::IsFinite(WaterZ.GetValue()))
	{
		Out.bWaterValid = true;
		Out.WaterLevelWorldZ = WaterZ.GetValue();
		Out.WaterDepthCm = Out.WaterLevelWorldZ - Out.SurfaceWorldZ();
		Out.bSurfaceSubmerged = Out.WaterDepthCm > 0;
	}
	return Out.bValid;
}

float WDTerrain::SupportSpread(const FIslandTerrainDataProvider& Provider, const FVector& Center, float RadiusCm)
{
	float MinH = Provider.GetHeightAtLocation(Center);
	float MaxH = MinH;
	const FVector Offsets[4] = {
		FVector(RadiusCm, 0, 0), FVector(-RadiusCm, 0, 0), FVector(0, RadiusCm, 0), FVector(0, -RadiusCm, 0)
	};
	for (const FVector& O : Offsets)
	{
		const float H = Provider.GetHeightAtLocation(FVector(Center.X + O.X, Center.Y + O.Y, 0.0f));
		MinH = FMath::Min(MinH, H);
		MaxH = FMath::Max(MaxH, H);
	}
	return MaxH - MinH;
}

AIslandOceanActor* WDTerrain::ResolveOcean(UWorld* World, const FString& TerrainVolumeName, UPCGComponent* ExecutionComponent, double& OutWaterZ)
{
	if (!World)
	{
		return nullptr;
	}

	UPCGComponent* TerrainComponent = SourceFor(World, TerrainVolumeName, ExecutionComponent);
	if (!TerrainComponent) return nullptr;

	AIslandOceanActor* Found=nullptr;
	for (TActorIterator<AIslandOceanActor> It(World); It; ++It)
	{
		if (It->ActorHasTag("IslandToolkitDraft")) continue;
		AIslandOceanActor* Ocean = *It;
		if (!Ocean || Ocean->GetWorld() != World)
		{
			continue;
		}
		double WaterZ = 0.0;
		if (!Ocean->GetWaterLevelWorldZ(WaterZ) || !FMath::IsFinite(WaterZ))
		{
			continue;
		}
		if (TerrainComponent && Ocean->GetTerrainSourceComponent() != TerrainComponent)
		{
			continue;
		}
		if (Found) return nullptr;
		OutWaterZ = WaterZ;
		Found=Ocean;
	}
	return Found;
}

bool WDTerrain::IsDryRoot(const FIslandTerrainDataProvider& Provider, double WaterZ, const FVector& XY, float RadiusCm)
{
	if (!FMath::IsFinite(WaterZ))
	{
		return false;
	}

	const FVector Offsets[5] = {
		FVector::ZeroVector,
		FVector(RadiusCm, 0, 0),
		FVector(-RadiusCm, 0, 0),
		FVector(0, RadiusCm, 0),
		FVector(0, -RadiusCm, 0)
	};
	for (const FVector& Offset : Offsets)
	{
		const FIntPoint Grid = Provider.WorldToGrid(FVector(XY.X + Offset.X, XY.Y + Offset.Y, 0.0f));
		if (!Provider.IsInsideGrid(Grid) || !Provider.IsLand(Grid.X, Grid.Y))
		{
			return false;
		}
		const float H = Provider.GetHeightAtLocation(FVector(XY.X + Offset.X, XY.Y + Offset.Y, 0.0f));
		const double SurfaceZ = Provider.GetSeaLevelWorldZ() + H;
		if (!FMath::IsFinite(SurfaceZ) || SurfaceZ < WaterZ + 2.0)
		{
			return false;
		}
	}
	return true;
}

bool WDRegion::EllipseInsidePolygon(const TArray<FVector2D>& Polygon, const FVector2D& Center, float RX, float RY, float YawDeg, int32 Samples)
{
	if (Polygon.Num() < 3 || Samples < 3) return false;
	if (!WDRegion::Contains(Polygon, Center)) return false;
	const float Rad = FMath::DegreesToRadians(YawDeg);
	const float C = FMath::Cos(Rad), S = FMath::Sin(Rad);
	for (int32 i = 0; i < Samples; ++i)
	{
		const float A = 2.0f * PI * i / Samples;
		const float LX = RX * FMath::Cos(A), LY = RY * FMath::Sin(A);
		const FVector2D Q(Center.X + LX * C - LY * S, Center.Y + LX * S + LY * C);
		if (!WDRegion::Contains(Polygon, Q)) return false;
	}
	return true;
}

float WDDistribution::Noise01(const FVector2D& P, float Scale)
{
	const float S = FMath::Max(0.00001f, Scale);
	const float A = FMath::Sin(P.X * 0.00023f * S + 1.1f) * FMath::Cos(P.Y * 0.00019f * S - 0.4f);
	const float B = FMath::Sin(P.X * 0.000071f * S - 0.7f) * FMath::Cos(P.Y * 0.000083f * S + 0.9f);
	return FMath::Clamp(0.5f + 0.32f * A + 0.18f * B, 0.0f, 1.0f);
}


FVector2D WDCluster::SampleEllipse(const FVector2D& Center, float RX, float RY, float YawDeg, FRandomStream& Stream)
{
	const float R = FMath::Sqrt(Stream.FRand());
	const float Theta = Stream.FRand() * 2.0f * PI;
	const float LX = FMath::Cos(Theta) * R * RX;
	const float LY = FMath::Sin(Theta) * R * RY;
	const float Rad = FMath::DegreesToRadians(YawDeg);
	return FVector2D(Center.X + LX * FMath::Cos(Rad) - LY * FMath::Sin(Rad),
		Center.Y + LX * FMath::Sin(Rad) + LY * FMath::Cos(Rad));
}

FRandomStream WDCluster::MakeStream(int32 GlobalSeed, int32 ClusterId, int32 Salt)
{
	return FRandomStream(WDUtilities::StableHash(GlobalSeed, ClusterId, Salt));
}

int32 WDCluster::TargetCount(float AreaM2, float BaseDensity, float ClusterDensity, float GlobalMultiplier, int32 MinCount, int32 MaxCount)
{
	const int32 Count = FMath::RoundToInt(AreaM2 * BaseDensity * ClusterDensity * 12.0f * GlobalMultiplier);
	return FMath::Clamp(Count, MinCount, FMath::Max(MinCount, MaxCount));
}

float WDPlacement::GroundZ(const FIslandTerrainDataProvider& Provider, const FVector& Center, float SupportRadiusCm,
	float PivotOffsetCm, float SinkCm)
{
	float MinH = Provider.GetHeightAtLocation(Center);
	const FVector Offsets[4] = {
		FVector(SupportRadiusCm, 0, 0), FVector(-SupportRadiusCm, 0, 0),
		FVector(0, SupportRadiusCm, 0), FVector(0, -SupportRadiusCm, 0)
	};
	for (const FVector& O : Offsets)
	{
		MinH = FMath::Min(MinH, Provider.GetHeightAtLocation(FVector(Center.X + O.X, Center.Y + O.Y, 0.0f)));
	}
	return Provider.GetSeaLevelWorldZ() + MinH + PivotOffsetCm - SinkCm;
}

bool WDRegion::Contains(const TArray<FVector2D>& Polygon, const FVector2D& P)
{
	bool bInside = false;
	for (int32 i = 0, j = Polygon.Num() - 1; i < Polygon.Num(); j = i++)
	{
		const FVector2D& A = Polygon[i];
		const FVector2D& B = Polygon[j];
		if (((A.Y > P.Y) != (B.Y > P.Y)) &&
			(P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y + SMALL_NUMBER) + A.X))
		{
			bInside = !bInside;
		}
	}
	return bInside;
}

float WDRegion::DistanceToEdge(const TArray<FVector2D>& Polygon, const FVector2D& P)
{
	float Best = TNumericLimits<float>::Max();
	for (int32 i = 0, j = Polygon.Num() - 1; i < Polygon.Num(); j = i++)
	{
		const FVector2D& A = Polygon[j];
		const FVector2D& B = Polygon[i];
		const FVector2D AB = B - A;
		const float Denom = AB.SizeSquared();
		const float T = Denom > SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Denom, 0.0f, 1.0f) : 0.0f;
		Best = FMath::Min(Best, FVector2D::Distance(P, A + AB * T));
	}
	return Best;
}

float WDRegion::EdgeWeight(const TArray<FVector2D>& Polygon, float FalloffCm, const FVector2D& P)
{
	if (!Contains(Polygon, P))
	{
		return 0.0f;
	}
	const float Dist = DistanceToEdge(Polygon, P);
	const float Falloff = FMath::Max(1.0f, FalloffCm);
	return FMath::Clamp(Dist / Falloff, 0.0f, 1.0f);
}

float WDPlacement::MacroSlope(const FIslandTerrainDataProvider& Provider, const FVector& World, float RadiusCm)
{
	const float C = Provider.GetHeightAtLocation(FVector(World.X, World.Y, 0.0f));
	const float HXp = Provider.GetHeightAtLocation(FVector(World.X + RadiusCm, World.Y, 0.0f));
	const float HXm = Provider.GetHeightAtLocation(FVector(World.X - RadiusCm, World.Y, 0.0f));
	const float HYp = Provider.GetHeightAtLocation(FVector(World.X, World.Y + RadiusCm, 0.0f));
	const float HYm = Provider.GetHeightAtLocation(FVector(World.X, World.Y - RadiusCm, 0.0f));
	const float MinH = FMath::Min3(C, FMath::Min(HXp, HXm), FMath::Min(HYp, HYm));
	const float MaxH = FMath::Max3(C, FMath::Max(HXp, HXm), FMath::Max(HYp, HYm));
	return (MaxH - MinH) / FMath::Max(1.0f, 2.0f * RadiusCm);
}

float WDDistribution::CoastDensity(float CoastMeters, float HeightCm, float Noise01)
{
	const float CoastT = FMath::Clamp((CoastMeters - 15.0f) / 75.0f, 0.0f, 1.0f);
	const float Coast = CoastT * CoastT * (3.0f - 2.0f * CoastT);
	const float Alt = FMath::Lerp(1.0f, 0.25f, FMath::Clamp((HeightCm - 800.0f) / 2800.0f, 0.0f, 1.0f));
	const float Noise = FMath::Lerp(0.65f, 1.0f, FMath::Clamp(Noise01, 0.0f, 1.0f));
	return (0.02f + 0.24f * Coast) * Alt * Noise;
}

FVector WDPlacement::SnapCenter(const FVector& In, float BlockSizeCm)
{
	const float B = FMath::Max(1.0f, BlockSizeCm);
	return FVector(FMath::FloorToFloat(In.X / B) * B + B * 0.5f,
		FMath::FloorToFloat(In.Y / B) * B + B * 0.5f, In.Z);
}

FVector WDPlacement::SnapCorner(const FVector& In, float BlockSizeCm)
{
	const float B = FMath::Max(1.0f, BlockSizeCm);
	return FVector(FMath::FloorToFloat(In.X / B) * B, FMath::FloorToFloat(In.Y / B) * B, In.Z);
}
