// Copyright VoxelIsles. All Rights Reserved.
//
// VOX-007 test harness. Two jobs:
//  1. AuthorProbe  - builds /Game/VoxelIsles/Tests/VOX007/BP_VOX007Probe, a plain AActor
//     Blueprint whose BeginPlay calls the ocean/terrain query functions and feeds every
//     returned value into UVOX007Log nodes. The values therefore have to travel through
//     the Blueprint VM to be printed.
//  2. Run           - runs inside a real PIE session: regenerates the map's PCG volume in
//     the PIE world, waits for the terrain registry to publish, prints C++ reference
//     results at the same coordinates, then spawns the probe Blueprint bound to the ocean.
//     The probe's BeginPlay output is the Blueprint-side evidence.
//
// Nothing here changes production logic; the file is test-only.

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "../IslandTerrainData.h"
#include "../Ocean/IslandOceanActor.h"
#include "VOX007Log.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "K2Node_VariableGet.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/PackageName.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogVOX007Harness, Log, All);

namespace VOX007
{
	static const TCHAR* ProbePackage = TEXT("/Game/VoxelIsles/Tests/VOX007/BP_VOX007Probe");

	// Test coordinates. Same cells the VOX-006 PCG test used, inside the HaiDao terrain.
	static const FVector PointBelowWater(-25550.0, -25550.0, 47.0);
	static const FVector PointAboveWater(-25550.0, -25550.0, 49.0);
	static const FVector PointOutOfBounds(-25700.0, -25550.0, 47.0);

	static bool Wire(UEdGraphPin* A, UEdGraphPin* B)
	{
		if (!A || !B) return false;
		return A->GetOwningNode()->GetGraph()->GetSchema()->TryCreateConnection(A, B);
	}

	static UK2Node_CallFunction* AddCall(UEdGraph* Graph, UFunction* Function)
	{
		if (!Function) return nullptr;
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
		UK2Node_CallFunction* Node = Creator.CreateNode();
		Node->SetFromFunction(Function);
		Creator.Finalize();
		return Node;
	}

	static UEdGraphPin* Pin(UK2Node_CallFunction* Node, const TCHAR* Name)
	{
		return Node ? Node->FindPin(FName(Name)) : nullptr;
	}

	static void SetVectorPin(UK2Node_CallFunction* Node, const TCHAR* Name, const FVector& Value)
	{
		if (UEdGraphPin* P = Pin(Node, Name))
		{
			P->DefaultValue = FString::Printf(TEXT("(X=%.6f,Y=%.6f,Z=%.6f)"), Value.X, Value.Y, Value.Z);
		}
	}

	static void SetStringPin(UK2Node_CallFunction* Node, const TCHAR* Name, const FString& Value)
	{
		if (UEdGraphPin* P = Pin(Node, Name))
		{
			P->DefaultValue = Value;
		}
	}

	/** Feeds one returned value (or a whole query result) into a log node, chained after InExec. */
	static UEdGraphPin* AddLog(UEdGraph* Graph, const TCHAR* FunctionName, UEdGraphPin* InExec,
		TFunctionRef<void(UK2Node_CallFunction*)> Fill)
	{
		UFunction* Fn = UVOX007Log::StaticClass()->FindFunctionByName(FName(FunctionName));
		UK2Node_CallFunction* Log = AddCall(Graph, Fn);
		if (!Log) return InExec;
		Fill(Log);
		Wire(InExec, Log->FindPin(UEdGraphSchema_K2::PN_Execute));
		return Log->FindPin(UEdGraphSchema_K2::PN_Then);
	}

	static UClass* LoadProbeClass()
	{
		const FString Path = FString(ProbePackage) + TEXT(".BP_VOX007Probe_C");
		return StaticLoadClass(AActor::StaticClass(), nullptr, *Path);
	}

	// ---------------------------------------------------------------------------------
	// Blueprint authoring
	// ---------------------------------------------------------------------------------
	static UBlueprint* CreateOrResetProbe()
	{
		const FString PackageName(ProbePackage);
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *(PackageName + TEXT(".BP_VOX007Probe")));
		if (BP && BP->UbergraphPages.Num() == 0)
		{
			BP = nullptr;
		}
		if (!BP)
		{
			UPackage* Package = CreatePackage(*PackageName);
			BP = FKismetEditorUtilities::CreateBlueprint(
				AActor::StaticClass(), Package, TEXT("BP_VOX007Probe"), BPTYPE_Normal,
				UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), FName(TEXT("VOX007")));
		}
		if (!BP) return nullptr;

		// Persistent binding variable, filled by the C++ harness before FinishSpawning.
		bool bHasOcean = false;
		for (const FBPVariableDescription& Var : BP->NewVariables)
		{
			if (Var.VarName == TEXT("Ocean")) { bHasOcean = true; break; }
		}
		if (!bHasOcean)
		{
			FEdGraphPinType Type;
			Type.PinCategory = UEdGraphSchema_K2::PC_Object;
			Type.PinSubCategoryObject = AIslandOceanActor::StaticClass();
			FBlueprintEditorUtils::AddMemberVariable(BP, TEXT("Ocean"), Type,
				TEXT("Ocean actor queried by this probe; bound explicitly by the VOX007 harness."));
		}

		if (BP->UbergraphPages.Num() == 0)
		{
			FKismetEditorUtilities::CreateDefaultEventGraphs(BP);
		}
		UEdGraph* Graph = BP->UbergraphPages[0];
		if (!Graph) return nullptr;

		// Rebuild from scratch so re-running the command always yields the same graph.
		TArray<UEdGraphNode*> OldNodes = Graph->Nodes;
		for (UEdGraphNode* Node : OldNodes)
		{
			if (Node) FBlueprintEditorUtils::RemoveNode(BP, Node, true);
		}

		FGraphNodeCreator<UK2Node_Event> EventCreator(*Graph);
		UK2Node_Event* Begin = EventCreator.CreateNode();
		Begin->EventReference.SetExternalMember(FName(TEXT("ReceiveBeginPlay")), AActor::StaticClass());
		Begin->bOverrideFunction = true;
		EventCreator.Finalize();
		UEdGraphPin* Exec = Begin->FindPin(UEdGraphSchema_K2::PN_Then);

		FGraphNodeCreator<UK2Node_VariableGet> GetCreator(*Graph);
		UK2Node_VariableGet* OceanGet = GetCreator.CreateNode();
		OceanGet->VariableReference.SetSelfMember(TEXT("Ocean"));
		GetCreator.Finalize();
		UEdGraphPin* OceanPin = OceanGet->GetValuePin();

		UClass* OceanClass = AIslandOceanActor::StaticClass();

		// Helper: create a pure ocean call node and bind its target to the Ocean variable.
		auto MakeOceanCall = [&](const TCHAR* FunctionName) -> UK2Node_CallFunction*
		{
			UFunction* Fn = OceanClass->FindFunctionByName(FName(FunctionName));
			if (!Fn)
			{
				UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 AuthorProbe: missing function %s"), FunctionName);
				return nullptr;
			}
			UK2Node_CallFunction* Node = AddCall(Graph, Fn);
			if (Node && OceanPin)
			{
				Wire(OceanPin, Node->FindPin(UEdGraphSchema_K2::PN_Self));
			}
			return Node;
		};

		// --- 1. QueryTerrain: in bounds ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("QueryTerrain"));
			SetVectorPin(Q, TEXT("Location"), PointBelowWater);
			Exec = AddLog(Graph, TEXT("LogQueryTerrain"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("QueryTerrain A=(-25550,-25550,47) inside"));
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("bOk")));
				Wire(Pin(Q, TEXT("HeightWorldZ")), Pin(L, TEXT("HeightWorldZ")));
				Wire(Pin(Q, TEXT("Normal")), Pin(L, TEXT("Normal")));
				Wire(Pin(Q, TEXT("Slope")), Pin(L, TEXT("Slope")));
				Wire(Pin(Q, TEXT("bLand")), Pin(L, TEXT("bLand")));
				Wire(Pin(Q, TEXT("CoastDistanceCells")), Pin(L, TEXT("CoastDistanceCells")));
			});
		}

		// --- 2. QueryTerrain: out of bounds ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("QueryTerrain"));
			SetVectorPin(Q, TEXT("Location"), PointOutOfBounds);
			Exec = AddLog(Graph, TEXT("LogQueryTerrain"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("QueryTerrain C=(-25700,-25550,47) out-of-bounds"));
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("bOk")));
				Wire(Pin(Q, TEXT("HeightWorldZ")), Pin(L, TEXT("HeightWorldZ")));
				Wire(Pin(Q, TEXT("Normal")), Pin(L, TEXT("Normal")));
				Wire(Pin(Q, TEXT("Slope")), Pin(L, TEXT("Slope")));
				Wire(Pin(Q, TEXT("bLand")), Pin(L, TEXT("bLand")));
				Wire(Pin(Q, TEXT("CoastDistanceCells")), Pin(L, TEXT("CoastDistanceCells")));
			});
		}

		// --- 3. QueryWater: below / above / out of bounds ---
		auto AddQueryWater = [&](const FVector& Point, const TCHAR* Label)
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("QueryWater"));
			SetVectorPin(Q, TEXT("Location"), Point);
			Exec = AddLog(Graph, TEXT("LogQueryWater"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), Label);
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("bOk")));
				Wire(Pin(Q, TEXT("TerrainWorldZ")), Pin(L, TEXT("TerrainWorldZ")));
				Wire(Pin(Q, TEXT("WaterDepthCm")), Pin(L, TEXT("WaterDepthCm")));
				Wire(Pin(Q, TEXT("bSubmerged")), Pin(L, TEXT("bSubmerged")));
			});
		};
		AddQueryWater(PointBelowWater, TEXT("QueryWater A=(-25550,-25550,47) below"));
		AddQueryWater(PointAboveWater, TEXT("QueryWater B=(-25550,-25550,49) above"));
		AddQueryWater(PointOutOfBounds, TEXT("QueryWater C out-of-bounds"));

		// --- 4. Water level ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("GetWaterLevelWorldZ"));
			Exec = AddLog(Graph, TEXT("LogWaterLevel"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("GetWaterLevelWorldZ"));
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("bOk")));
				Wire(Pin(Q, TEXT("Out")), Pin(L, TEXT("WaterLevelWorldZ")));
			});
		}

		// --- 5. Terrain state (version + dirty) ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("GetTerrainState"));
			Exec = AddLog(Graph, TEXT("LogTerrainState"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("GetTerrainState"));
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("bOk")));
				Wire(Pin(Q, TEXT("Version")), Pin(L, TEXT("Version")));
				Wire(Pin(Q, TEXT("DirtyState")), Pin(L, TEXT("DirtyState")));
			});
		}

		// --- 6. Terrain frame ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("GetTerrainFrame"));
			Exec = AddLog(Graph, TEXT("LogTerrainFrame"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("GetTerrainFrame"));
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("bOk")));
				Wire(Pin(Q, TEXT("SeaLevelWorldZ")), Pin(L, TEXT("SeaLevelWorldZ")));
				Wire(Pin(Q, TEXT("BoundsMin")), Pin(L, TEXT("BoundsMin")));
				Wire(Pin(Q, TEXT("BoundsMax")), Pin(L, TEXT("BoundsMax")));
				Wire(Pin(Q, TEXT("Seed")), Pin(L, TEXT("Seed")));
				Wire(Pin(Q, TEXT("GridSize")), Pin(L, TEXT("GridSize")));
				Wire(Pin(Q, TEXT("BlockSizeCm")), Pin(L, TEXT("BlockSizeCm")));
			});
		}

		// --- 7. Water depth at XY ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("GetWaterDepthAtXY"));
			SetVectorPin(Q, TEXT("Location"), PointBelowWater);
			Exec = AddLog(Graph, TEXT("LogDouble"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("GetWaterDepthAtXY A"));
				Wire(Pin(Q, TEXT("WaterDepthCm")), Pin(L, TEXT("Value")));
			});
		}

		// --- 8. Submersion predicates ---
		auto AddSubmerged = [&](const TCHAR* FunctionName, const FVector& Point, const TCHAR* Label)
		{
			UK2Node_CallFunction* Q = MakeOceanCall(FunctionName);
			SetVectorPin(Q, TEXT("Location"), Point);
			Exec = AddLog(Graph, TEXT("LogBool"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), Label);
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("Value")));
			});
		};
		AddSubmerged(TEXT("IsWorldPositionSubmerged"), PointBelowWater, TEXT("IsWorldPositionSubmerged A (z47)"));
		AddSubmerged(TEXT("IsWorldPositionSubmerged"), PointAboveWater, TEXT("IsWorldPositionSubmerged B (z49)"));
		AddSubmerged(TEXT("IsTerrainSurfaceSubmergedAtXY"), PointBelowWater, TEXT("IsTerrainSurfaceSubmergedAtXY A"));
		AddSubmerged(TEXT("IsTerrainSurfaceSubmergedAtXY"), PointOutOfBounds, TEXT("IsTerrainSurfaceSubmergedAtXY C out-of-bounds"));

		// --- 9. Ocean valid + bounds ---
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("IsOceanValid"));
			Exec = AddLog(Graph, TEXT("LogBool"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("IsOceanValid"));
				Wire(Q->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Pin(L, TEXT("Value")));
			});
		}
		{
			UK2Node_CallFunction* Q = MakeOceanCall(TEXT("GetOceanBounds"));
			Exec = AddLog(Graph, TEXT("LogVector"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("GetOceanBounds Min"));
				Wire(Pin(Q, TEXT("BoundsMin")), Pin(L, TEXT("Value")));
			});
			Exec = AddLog(Graph, TEXT("LogVector"), Exec, [&](UK2Node_CallFunction* L)
			{
				SetStringPin(L, TEXT("Label"), TEXT("GetOceanBounds Max"));
				Wire(Pin(Q, TEXT("BoundsMax")), Pin(L, TEXT("Value")));
			});
		}

		FKismetEditorUtilities::CompileBlueprint(BP);
		BP->Modify();

		UPackage* Package = BP->GetOutermost();
		Package->MarkPackageDirty();
		const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, BP, *FileName, SaveArgs);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 AuthorProbe: bp=%s nodes=%d save=%d status=%s"),
			*BP->GetName(), Graph->Nodes.Num(), bSaved ? 1 : 0,
			BP->Status == BS_UpToDate ? TEXT("UpToDate") : TEXT("NotUpToDate"));
		return BP;
	}

	static FAutoConsoleCommand CmdAuthorProbe(
		TEXT("VoxelIsles.VOX007.AuthorProbe"),
		TEXT("VOX007: (re)build the BP_VOX007Probe test Blueprint that logs query return values."),
		FConsoleCommandDelegate::CreateStatic([]()
		{
			CreateOrResetProbe();
		}));

	// ---------------------------------------------------------------------------------
	// PIE run
	// ---------------------------------------------------------------------------------
	struct FRunState
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AIslandOceanActor> Ocean;
		TWeakObjectPtr<UPCGComponent> Component;
		double StartTime = 0.0;
		bool bGenerated = false;
		bool bSpawned = false;
		bool bCppLogged = false;
	};

	static void LogCppReference(AIslandOceanActor* Ocean)
	{
		auto LogTerrain = [Ocean](const TCHAR* Label, const FVector& P)
		{
			double H = 0; FVector N = FVector::ZeroVector; float S = 0; bool bLand = false; float Coast = 0;
			const bool bOk = Ocean->QueryTerrain(P, H, N, S, bLand, Coast);
			UE_LOG(LogVOX007Harness, Display,
				TEXT("VOX007 CPP %s: ok=%d heightWorldZ=%.2f normal=(%.3f,%.3f,%.3f) slope=%.3f land=%d coastCells=%.2f"),
				Label, bOk ? 1 : 0, H, N.X, N.Y, N.Z, S, bLand ? 1 : 0, Coast);
		};
		auto LogWater = [Ocean](const TCHAR* Label, const FVector& P)
		{
			double TZ = 0, Depth = 0; bool bSub = false;
			const bool bOk = Ocean->QueryWater(P, TZ, Depth, bSub);
			UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP %s: ok=%d terrainWorldZ=%.2f depth=%.2f submerged=%d"),
				Label, bOk ? 1 : 0, TZ, Depth, bSub ? 1 : 0);
		};

		LogTerrain(TEXT("QueryTerrain A=(-25550,-25550,47) inside"), PointBelowWater);
		LogTerrain(TEXT("QueryTerrain C=(-25700,-25550,47) out-of-bounds"), PointOutOfBounds);
		LogWater(TEXT("QueryWater A=(-25550,-25550,47) below"), PointBelowWater);
		LogWater(TEXT("QueryWater B=(-25550,-25550,49) above"), PointAboveWater);
		LogWater(TEXT("QueryWater C out-of-bounds"), PointOutOfBounds);

		double Level = 0;
		const bool bLevel = Ocean->GetWaterLevelWorldZ(Level);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP GetWaterLevelWorldZ: ok=%d level=%.2f"), bLevel ? 1 : 0, Level);

		int64 Version = 0; EIslandOceanTerrainState Dirty = EIslandOceanTerrainState::Unknown;
		const bool bState = Ocean->GetTerrainState(Version, Dirty);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP GetTerrainState: ok=%d version=%lld dirty=%d"),
			bState ? 1 : 0, Version, static_cast<int32>(Dirty));

		double Depth = 0;
		const bool bDepth = Ocean->GetWaterDepthAtXY(PointBelowWater, Depth);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP GetWaterDepthAtXY A: ok=%d depth=%.2f"), bDepth ? 1 : 0, Depth);

		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP IsWorldPositionSubmerged A: %d"),
			Ocean->IsWorldPositionSubmerged(PointBelowWater) ? 1 : 0);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP IsWorldPositionSubmerged B: %d"),
			Ocean->IsWorldPositionSubmerged(PointAboveWater) ? 1 : 0);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP IsTerrainSurfaceSubmergedAtXY A: %d"),
			Ocean->IsTerrainSurfaceSubmergedAtXY(PointBelowWater) ? 1 : 0);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 CPP IsOceanValid: %d"), Ocean->IsOceanValid() ? 1 : 0);
	}

	static bool SpawnProbe(FRunState& S)
	{
		UClass* Class = LoadProbeClass();
		if (!Class)
		{
			UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: probe Blueprint missing; run VoxelIsles.VOX007.AuthorProbe first."));
			return false;
		}
		UWorld* World = S.World.Get();
		AIslandOceanActor* Ocean = S.Ocean.Get();
		const FTransform T = FTransform(FRotator::ZeroRotator, FVector(0, 0, 0));
		AActor* Probe = World->SpawnActorDeferred<AActor>(Class, T, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Probe)
		{
			UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: failed to spawn probe."));
			return false;
		}
		if (FObjectProperty* Prop = FindFProperty<FObjectProperty>(Class, TEXT("Ocean")))
		{
			Prop->SetObjectPropertyValue_InContainer(Probe, Ocean);
		}
		else
		{
			UE_LOG(LogVOX007Harness, Warning, TEXT("VOX007 Run: probe class has no Ocean property."));
		}
		UGameplayStatics::FinishSpawningActor(Probe, T);
		UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 Run: probe %s spawned in PIE world %s, ocean=%s"),
			*Probe->GetName(), *World->GetName(), *GetNameSafe(Ocean));
		return true;
	}

	static bool RunTick(TSharedPtr<FRunState> S)
	{
		UWorld* World = S->World.Get();
		if (!World) return false;
		const double Elapsed = FPlatformTime::Seconds() - S->StartTime;

		auto Terrain = FIslandTerrainRegistry::Get().Find(S->Component.Get());
		if (Terrain && Terrain->IsValid())
		{
			if (!S->bCppLogged)
			{
				S->bCppLogged = true;
				if (AIslandOceanActor* Ocean = S->Ocean.Get())
				{
					LogCppReference(Ocean);
				}
			}
			if (!S->bSpawned)
			{
				S->bSpawned = true;
				UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 Run: PIE terrain published version=%lld after %.1fs (ocean valid=%d)"),
					Terrain->GetVersion(), Elapsed, S->Ocean.IsValid() ? 1 : 0);
				SpawnProbe(*S);
			}
			return false;
		}

		if (!S->bGenerated)
		{
			S->bGenerated = true;
			if (!S->Component.IsValid())
			{
				UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: no PCG component in PIE world."));
				return false;
			}
			UE_LOG(LogVOX007Harness, Display, TEXT("VOX007 Run: generating %s in PIE world ..."),
				*S->Component->GetOwner()->GetName());
			S->Component->GenerateLocalGetTaskId(true);
		}

		if (Elapsed > 180.0)
		{
			UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: timed out waiting for PIE terrain publish."));
			return false;
		}
		return true;
	}

	static void RunInPIE()
	{
		UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
		if (!World)
		{
			UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: no PIE world (start PIE first)."));
			return;
		}

		auto State = MakeShared<FRunState>();
		State->World = World;
		State->StartTime = FPlatformTime::Seconds();

		for (TActorIterator<AIslandOceanActor> It(World); It; ++It)
		{
			State->Ocean = *It;
			break;
		}
		APCGVolume* Volume = nullptr;
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			if (!Volume || It->GetActorNameOrLabel() == TEXT("PCGVolume_1")) Volume = *It;
			if (It->GetActorNameOrLabel() == TEXT("PCGVolume_1")) break;
		}
		if (Volume)
		{
			State->Component = Volume->FindComponentByClass<UPCGComponent>();
			// PIE duplication keeps the TerrainSource pointer; restore it defensively if the
			// duplication dropped it, so the probe queries the same volume we generate.
			if (AIslandOceanActor* Ocean = State->Ocean.Get())
			{
				if (!Ocean->GetTerrainSourceComponent() && State->Component.IsValid())
				{
					Ocean->TerrainSource = Volume;
					UE_LOG(LogVOX007Harness, Warning, TEXT("VOX007 Run: ocean TerrainSource was empty in PIE; rebound to %s."),
						*Volume->GetName());
				}
			}
		}

		UE_LOG(LogVOX007Harness, Display,
			TEXT("VOX007 Run: world=%s ocean=%s oceanSource=%s volume=%s component=%s"),
			*World->GetName(),
			State->Ocean.IsValid() ? *State->Ocean->GetName() : TEXT("none"),
			State->Ocean.IsValid() ? *GetNameSafe(State->Ocean->GetTerrainSourceComponent()) : TEXT("none"),
			Volume ? *Volume->GetName() : TEXT("none"),
			*GetNameSafe(State->Component.Get()));

		if (!State->Ocean.IsValid())
		{
			UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: no AIslandOceanActor in PIE world."));
			return;
		}
		if (!State->Component.IsValid())
		{
			UE_LOG(LogVOX007Harness, Error, TEXT("VOX007 Run: no PCG component in PIE world."));
			return;
		}

		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([State](float) { return RunTick(State); }));
	}

	static FAutoConsoleCommand CmdRun(
		TEXT("VoxelIsles.VOX007.Run"),
		TEXT("VOX007: in PIE, generate the terrain, print C++ reference queries, then run the probe Blueprint."),
		FConsoleCommandDelegate::CreateStatic(&RunInPIE));
}

#endif // WITH_EDITOR

