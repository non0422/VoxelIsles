#include "Voxellsles.h"
#if WITH_EDITOR
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "EngineUtils.h"
#include "PCGGraph.h"
#include "PCGComponent.h"
#include "Terrain/Ocean/IslandOceanActor.h"
#include "WorldDecoration/WDForestGeneratorActor.h"
#include "WorldDecoration/WDRockGeneratorActor.h"
#include "WorldDecoration/WDGroundCover.h"
#include "ToolMenus.h"
#include "PropertyEditorModule.h"
#include "IDetailsView.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "PropertyHandle.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Text/STextBlock.h"
#include "ScopedTransaction.h"
#include "Brushes/SlateColorBrush.h"
#include "IslandFrame.h"
#include "LevelEditorViewport.h"
#include "Slate/SceneViewport.h"
#include "SEditorViewport.h"
#include "Widgets/SLeafWidget.h"
#include "Rendering/DrawElements.h"
#include "Terrain/IslandTerrainData.h"
#include "Terrain/IslandHeightfield.h"
#include "Terrain/IslandChunkMesh.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WorldDecoration/Common/WDTerrain.h"
#include "IslandPIEBridge.inl"

namespace IslandToolkit
{
enum { Terrain, Ocean, Forest, Rock, Cover, Num };
static const TCHAR* Names[]={TEXT("Terrain"),TEXT("Ocean"),TEXT("Forest"),TEXT("Rock"),TEXT("GroundCover")};
static FText Text(const FString& S) { return FText::FromString(S); }

// Local to this Details view: the level editor keeps its full native layout.
struct FNoActorLayout final : IDetailCustomization
{
	void CustomizeDetails(IDetailLayoutBuilder&) override {}
};

struct FLayerLayout final : IDetailCustomization
{
 int Layer;
 TFunction<TSharedRef<SWidget>(FName,TSharedRef<SWidget>)> Wrap;
 explicit FLayerLayout(int I,decltype(Wrap) In):Layer(I),Wrap(MoveTemp(In)) {}
 template<class T> static void Groups(int Layer,T Add)
 {
  constexpr int Core=0,Mix=1,Fine=2;
  if(Layer==Ocean)
  {
   Add(Core,{TEXT("WaterLevelOffsetCm"),TEXT("SeaState"),TEXT("WaveStrength")});
   Add(Mix,{TEXT("WaterColor"),TEXT("ShallowColor"),TEXT("WaterClarity"),TEXT("FlowSpeed"),TEXT("WindDirection"),TEXT("CausticIntensity")});
   Add(Fine,{TEXT("WaveSize"),TEXT("CausticSize"),TEXT("ShoreFoamWidth"),TEXT("FoamColor"),TEXT("bEnableUnderwater"),TEXT("UnderwaterVisibility"),TEXT("UnderwaterColor")});
  }
  else if(Layer==Cover)
  {
   Add(Core,{TEXT("Density"),TEXT("Size")});
   Add(Mix,{TEXT("bDecoration"),TEXT("bFlower"),TEXT("bGrass")});
   Add(Fine,{TEXT("Seed"),TEXT("Variation"),TEXT("Yaw"),TEXT("Avoidance"),TEXT("Environment"),TEXT("Cull"),TEXT("bShadows")});
  }
  else
  {
   Add(Core,{TEXT("GlobalDensity"),TEXT("ScaleMultiplier")});
   if(Layer==Forest) Add(Mix,{TEXT("ClusterCount"),TEXT("TreeSpacing")});
   else Add(Mix,{TEXT("LargeRockCount"),TEXT("GiantRockCount")});
   Add(Mix,{TEXT("ClusterSizeMultiplier"),TEXT("ClusterDensity"),TEXT("ScatteredDensity")});
   Add(Fine,{Layer==Forest?TEXT("ForestSeed"):TEXT("RockSeed"),TEXT("ScatteredMinSpacing"),TEXT("MinHeightCm"),TEXT("MaxHeightCm"),TEXT("MaxSlopeRatio"),TEXT("MinCoastCells"),TEXT("CullDistanceCm")});
  }
 }
 void CustomizeDetails(IDetailLayoutBuilder& Builder) override
 {
  TArray<FName> Old;
  Builder.GetCategoryNames(Old);
  for(FName K:Old) Builder.HideCategory(K);
  auto& Core=Builder.EditCategory("VI_Core",Text(TEXT("01   CORE"))).RestoreExpansionState(false).InitiallyCollapsed(false);
  auto& Mix=Builder.EditCategory("VI_Mix",Text(TEXT("02   COMPOSITION"))).RestoreExpansionState(false).InitiallyCollapsed(false);
  auto& Fine=Builder.EditCategory("VI_Fine",Text(TEXT("03   DETAILS"))).RestoreExpansionState(false).InitiallyCollapsed(true);
  auto Add=[&](IDetailCategoryBuilder& Group,std::initializer_list<const TCHAR*> Keys)
  {
   for(const TCHAR* K:Keys)
   {
    TSharedPtr<IPropertyHandle> H;
    if(Layer==Ocean) H=Builder.GetProperty("Parameters")->GetChildHandle(FName(K));
    else H=Builder.GetProperty(FName(K));
    if(!H || !H->IsValidHandle()) continue;
    auto Row=[&](TSharedPtr<IPropertyHandle> Handle){
     if(!Handle || !Handle->IsValidHandle()) return;
     const FName Key=Handle->GetProperty()->GetFName();
     Group.AddCustomRow(Handle->GetPropertyDisplayName()).WholeRowContent()
     [Wrap(Key,Handle->CreatePropertyValueWidget())];
    };
    if(H->GetProperty()->GetFName()=="Environment")
    {
     uint32 Count=0; H->GetNumChildren(Count);
     for(uint32 J=0;J<Count;++J) Row(H->GetChildHandle(J));
    }
    else Row(H);
   }
  };
  Groups(Layer,[&](int I,std::initializer_list<const TCHAR*> Keys){Add(I==0?Core:I==1?Mix:Fine,Keys);});
 }
};

template<class T> T* Unique(UWorld* World)
{
	T* Found=nullptr;
	for(TActorIterator<T> It(World);It;++It)
	{
		if(It->ActorHasTag("IslandToolkitDraft")) continue;
		if(Found) return nullptr;
		Found=*It;
	}
	return Found;
}

#include "IslandStyle.inl"
#include "IslandPerformance.inl"
struct FSession
{
	FIslandMonitor Monitor;
	double Algorithm[Num]={};
	double NextIdle=0;
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<AActor> Actors[Num];
	TWeakObjectPtr<UPCGComponent> Source;
	TWeakObjectPtr<UPCGGraph> Graph;
	TWeakPtr<SWindow> Window;
	TSharedPtr<SBox> Body;
	TSharedPtr<IDetailsView> Details;
	bool Enabled[Num]={true,true,true,true,true};
	bool Clean[Num]={};
	int64 Published[Num]={};
	double Times[Num]={};
	int32 Counts[Num]={};
	int32 Page=-1, Step=-1, Mask=0;
	int64 Before=0;
	double Started=0;
	bool Waiting=false;
	bool EditedWhileRunning=false;
	double WaterZ=0;
	FString Submitted;
	EIslandOceanTerrainState SubmittedState=EIslandOceanTerrainState::Unknown;
	FString Message;
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle EditHandle;
	bool Failed[Num]={};
	int Expected[Num]={};
	int ExpectedSections=0;
	FString PublishedSettings[Num];
	FDelegateHandle UndoHandle;
	bool UndoPending=false;
	bool SimulateLowMemory=false;
	int ReuseBefore=0;
	FString HeightStatus=TEXT("Heightfield: N/A");
	bool MemoryReady()
	{
		const uint64 MB=FPlatformMemory::GetStats().AvailablePhysical/(1024ull*1024ull);
		if(MB>=512 && !SimulateLowMemory && !(FParse::Param(FCommandLine::Get(),TEXT("WD008Test")) &&
			FParse::Param(FCommandLine::Get(),TEXT("IslandLowMemory")))) return true;
		Tell(TEXT("Blocked: low RAM (<512 MiB). Free memory and retry. No new job submitted."));
		return false;
	}
	bool SceneReady(int Mode=0)
	{
		if(!Bound() || GEditor->PlayWorld || Step>=0 || Due>0 || DeferredDisplay || Busy()) return false;
		Refresh();
		for(int i=0;i<Num;++i)
		{
			const bool Hidden=i>=Forest && (Mode==1 || Mode==i);
			if(!Clean[i] || Failed[i] || !Published[i] || Actors[i]->IsHiddenEd()!=Hidden) return false;
			if(i>=Forest && (!Counts[i] || Counts[i]!=Expected[i])) return false;
			TInlineComponentArray<UMeshComponent*> Parts(Actors[i].Get());
			int Found=0,Sections=0;
			for(auto* P:Parts)
			{
				if(i==Terrain && !Cast<UProceduralMeshComponent>(P)) continue;
				if(i>=Forest && !Cast<UInstancedStaticMeshComponent>(P)) continue;
				if(!P->IsRegistered() || !P->IsVisible()) return false;
				if(auto* Mesh=Cast<UStaticMeshComponent>(P); Mesh && !Mesh->GetStaticMesh()) return false;
				if(auto* Mesh=Cast<UProceduralMeshComponent>(P))
				{
					const int BeforeMesh=Sections;
					for(int j=0;j<Mesh->GetNumSections();++j)
					{
						auto* Section=Mesh->GetProcMeshSection(j);
						// Sand-only chunks leave an unused slot at material index zero.
						if(Section && Section->ProcIndexBuffer.IsEmpty() && Section->ProcVertexBuffer.IsEmpty()) continue;
						if(!Section || !Section->bSectionVisible || Section->ProcIndexBuffer.Num()<3 ||
							Section->ProcVertexBuffer.Num()<3) return false;
						++Sections;
					}
					if(Sections==BeforeMesh) return false;
				}
				++Found;
			}
			if(!Found || (i==Terrain && (Found!=Expected[i] || Sections!=ExpectedSections))) return false;
		}
		return true;
	}
	void CompleteJob()
	{
		Record(Operation,JobStart);
		Stop(FString::Printf(TEXT("Complete | %.2f ms | %s"),Duration[Operation],*HeightStatus));
	}
	TWeakObjectPtr<AActor> Draft;
	int Editing=-1;
	bool Automatic=true,Syncing=false;
	double Due=0;
	TMap<FName,FString> Defaults;
	double JobStart=0;
	enum EOperation { FullRun, Incremental, DraftPreview, DraftApply, SingleLayer, PartialBatch, OperationCount };
	EOperation Operation=FullRun;
	double Duration[OperationCount]={};
	void Record(EOperation Kind,double Start)
	{
		Duration[Kind]=(FPlatformTime::Seconds()-Start)*1000.;
		UE_LOG(LogTemp,Display,TEXT("Island operation %d: %.2f ms"),int(Kind),Duration[Kind]);
	}
	#include "IslandOverrides.inl"
	#include "IslandDraft.inl"

	AIslandOceanActor* Sea() const { return Cast<AIslandOceanActor>(Actors[Ocean].Get()); }
	AWDForestGenerator* Trees() const { return Cast<AWDForestGenerator>(Actors[Forest].Get()); }
	AWDRockGenerator* Rocks() const { return Cast<AWDRockGenerator>(Actors[Rock].Get()); }
	AWDGroundCoverGenerator* Grass() const { return Cast<AWDGroundCoverGenerator>(Actors[Cover].Get()); }
	bool Bound() const
	{
		if(!GEditor || !World.IsValid() || GEditor->GetEditorWorldContext().World()!=World.Get() ||
			!Graph.IsValid() || !Source.IsValid() || Source->GetGraph()!=Graph.Get()) return false;
		for(auto& A:Actors) if(!A.IsValid() || A->GetWorld()!=World.Get()) return false;
		return Sea()->GetTerrainSourceComponent()==Source.Get();
	}
	bool Bind()
	{
		if(Step>=0) return Bound(); // Never replace the source of an in-flight job.
		UWorld* W=GEditor ? GEditor->GetEditorWorldContext().World():nullptr;
		if(!W) return false;
		auto* O=Unique<AIslandOceanActor>(W);
		auto* C=O ? O->GetTerrainSourceComponent():nullptr;
		if(!C || !C->GetGraph() || C->GetWorld()!=W || !C->GetOwner()) return false;
		auto* Island=C->GetGraph();
		for(FName Key : {FName("IslandSeed"),FName("HeightCap"),FName("BeachHeightThreshold"),FName("ChunkSizeBlocks")})
			if(!Island->GetGraphParameter<int32>(Key).HasValue()) return false;
		for(FName Key : {FName("HeightScale"),FName("NoiseScale"),FName("MountainStrength"),FName("HillStrength"),
			FName("LowlandHeight"),FName("CoastRoughness"),FName("IslandFalloff"),FName("TerrainSmoothness"),FName("SeaLevel")})
			if(!Island->GetGraphParameter<float>(Key).HasValue()) return false;
		AActor* List[]={C->GetOwner(),O,Unique<AWDForestGenerator>(W),Unique<AWDRockGenerator>(W),Unique<AWDGroundCoverGenerator>(W)};
		for(int i=0;i<Num;i++) if(!List[i] || (Bound() && Actors[i].Get()!=List[i])) return false;
		if(!Bound())
		{
			Due=0; DeferredDisplay=0; World=W; Source=C; Graph=C->GetGraph();
			for(int i=0;i<Num;i++) { Actors[i]=List[i]; Clean[i]=false; Times[i]=Algorithm[i]=0; }
		}
		return Bound();
	}
	void Tell(FString S)
	{
		Message=MoveTemp(S);
		UE_LOG(LogTemp,Display,TEXT("WD008: %s"),*Message);
	}
	void Dirty(int From)
	{
		for(int i=From;i<Num;i++) Clean[i]=false;
	}
	void Changed(UObject* Object,FPropertyChangedEvent& Event)
	{
		if(!World.IsValid() || !Object) return;
		if(Object==Draft.Get())
		{
			if(!Syncing && !RefreshProxy && Bound() && Editing>Terrain && !UndoPending && !GEditor->PlayWorld)
				CommitFields(true);
			return;
		}
		int First=Num;
		if(Object==Graph.Get() || Object->IsIn(Graph.Get()) || Object==Actors[Terrain].Get()) First=Terrain;
		for(int i=Ocean;i<Num;i++)
			if(Object==Actors[i].Get() && (!Event.MemberProperty || Event.MemberProperty->HasAnyPropertyFlags(CPF_Edit))) First=i;
		if(First<Num)
		{
			if(First==Editing && First>Terrain) RefreshProxy=true;
			// Appearance is applied by the actor; only physical water changes affect placement.
			if(First==Ocean && Clean[Ocean] && Bound() && (!Event.MemberProperty ||
				Event.MemberProperty->GetFName()==GET_MEMBER_NAME_CHECKED(AIslandOceanActor,Parameters)))
			{
				double Z=0;
				if(Sea()->GetWaterLevelWorldZ(Z) && FMath::IsNearlyEqual(Z,WaterZ)) return;
			}
			Dirty(First);
			if(Waiting && First<=Step) EditedWhileRunning=true;
		}
	}
	FString Inputs() const
	{
		FString S;
		const auto* Bag=Graph->GetUserParametersStruct();
		if(Bag && Bag->IsValid())
		{
			auto View=Bag->GetValue();
			View.GetScriptStruct()->ExportText(S,View.GetMemory(),nullptr,nullptr,PPF_None,nullptr);
		}
		return S;
	}
	int64 Version(int i) const
	{
		int64 V=0;
		EIslandOceanTerrainState State;
		if(!Sea()->GetTerrainState(V,State) || State==EIslandOceanTerrainState::Unknown || V<=0) return 0;
		if(Clean[Terrain] && State!=SubmittedState) return 0;
		if(i==Terrain) return V;
		if(!Sea()->IsOceanValid() || Sea()->IsHiddenEd()) return 0;
		if(i==Ocean) return V;
		if(i==Forest)
		{
			FWDInfluenceQuery Q;
			return Trees()->QueryForest(FVector2D::ZeroVector,0,0,Q) && Q.GeneratorID==Trees()->GetPathName() &&
				Q.TerrainVersion==V ? Q.GenerationVersion:0;
		}
		if(i==Rock)
		{
			FWDRockQuery Q;
			return Rocks()->QueryRock(FVector2D::ZeroVector,0,0,Q) && Q.GeneratorID==Rocks()->GetPathName() &&
				Q.TerrainVersion==V ? Q.GenerationVersion:0;
		}
		return Grass()->IsCoverCurrent() ? Grass()->GenerationVersion:0;
	}
	bool Busy() const
	{
		if(Source->IsGenerating() || Source->IsCleaningUp()) return true;
		for(auto& A:Actors)
		{
			TInlineComponentArray<UPCGComponent*> Components(A.Get());
			for(auto* C:Components)
				if(C->IsGenerating() || C->IsCleaningUp()) return true;
		}
		return Grass()->Status==TEXT("Generating");
	}
	void Refresh()
	{
		if(Clean[Terrain] && Submitted!=Inputs()) Dirty(Terrain);
		double Z;
		if(Clean[Ocean] && (!Sea()->GetWaterLevelWorldZ(Z) || !FMath::IsNearlyEqual(Z,WaterZ))) Dirty(Ocean);
		for(int i=0;i<Num;i++)
		{
			if(Clean[i] && Published[i]!=Version(i)) Dirty(i);
			Counts[i]=0;
			TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(Actors[i].Get());
			for(auto* P:Parts) Counts[i]+=P->GetInstanceCount();
		}
	}
	void Stop(const FString& S)
	{
		if(Step>=0 && Step<Num) Failed[Step]=true;
		Step=-1; Waiting=false; Tell(S);
	}
	bool Tick(float)
	{
		if(RefreshProxy && Bound() && !GEditor->PlayWorld)
		{
			RefreshProxy=false;
			if(Editing>Terrain && Draft.IsValid()) ParametersOf(Actors[Editing].Get(),Draft.Get(),Editing);
		}
		if(UndoPending && Bound() && !GEditor->PlayWorld)
		{
			UndoPending=false;
			if(Step>=0) Cancel(TEXT("Interrupted by undo/redo"));
			const bool HadPending=Due>0;
			bool WasClean[Num];
			for(int I=0;I<Num;++I) WasClean[I]=Clean[I];
			for(int I=Ocean;I<Num;++I) Display(I);
			for(int I=Forest;I<Num;++I)
				if(Clean[I] && PublishedSettings[I]!=ParametersOf(Actors[I].Get(),nullptr,I)) Dirty(I);
			Refresh();
			if(Editing>=0 && Body) Show(Page);
			bool NeedsRefresh=HadPending;
			for(int I=0;I<Num;++I) NeedsRefresh|=WasClean[I] && !Clean[I];
			if(Automatic && NeedsRefresh && Window.IsValid()) Due=FPlatformTime::Seconds()+.35;
		}
		if(Editing>=0 && (!Bound() || GEditor->PlayWorld || !Draft.IsValid())) Discard();
		if(Editing<0 && Page>=0 && Page<Num && Body && Step<0 && Bound() && !GEditor->PlayWorld) Show(Page);
		if(Due>0 && Step<0 && Bound() && !GEditor->PlayWorld && !Monitor.Running() && !Busy() && FPlatformTime::Seconds()>=Due)
		{
			Due=0;
			Action("Update",-1);
		}
		if(Step<0 && !Window.IsValid()) return true;
		if(Step<0)
		{
			const double Now=FPlatformTime::Seconds();
			if(Now<NextIdle) return true;
			NextIdle=Now+.5; // Actions still validate synchronously.
		}
		if(!Bound() || GEditor->PlayWorld)
		{
			if(Step>=0) Stop(TEXT("Stopped: world changed or PIE active"));
			return true;
		}
		if(Step>=0 && (Unique<AIslandOceanActor>(World.Get())!=Sea() ||
			Unique<AWDForestGenerator>(World.Get())!=Trees() ||
			Unique<AWDRockGenerator>(World.Get())!=Rocks() ||
			Unique<AWDGroundCoverGenerator>(World.Get())!=Grass()))
		{
			Stop(TEXT("Stopped: ambiguous generator binding"));
			return true;
		}
		if(EditedWhileRunning && Waiting)
		{
			// A superseded PCG request can still own resources. Drain it under
			// the normal deadline, never accepting its publication as current.
			if(Busy())
			{
				if(FPlatformTime::Seconds()-Started>90) Cancel(TEXT("Failed | superseded generation timed out"));
				return true;
			}
			const int Stale=Step;
			Stop(TEXT("Pending | superseded job"));
			Failed[Stale]=false;
			return true;
		}
		const double T0=FPlatformTime::Seconds();
		Refresh();
		if(Step<0)
		{
			IdleUs+=(FPlatformTime::Seconds()-T0)*1e6;
			++IdleChecks;
			return true;
		}
		if(Waiting && Submitted!=Inputs()) { Dirty(Terrain); Stop(TEXT("Terrain inputs changed during generation")); return true; }
		while(Step<Num && !(Mask & (1<<Step))) ++Step;
		if(Step>=Num) { CompleteJob(); return true; }
		for(int j=0;j<Step;j++)
			if(!Clean[j]) { Stop(FString(TEXT("Needs update: "))+Names[j]); return true; }
		if(Waiting)
		{
			double Elapsed=FPlatformTime::Seconds()-Started;
			int64 V=Version(Step);
			if(V && (Step==Ocean || V!=Before) && !Busy())
			{
				if(Step==Terrain)
				{
					int64 Current;
					Sea()->GetTerrainState(Current,SubmittedState);
					double Level; FVector Min,Max; int32 Seed,N; float Size;
					if(!Sea()->GetTerrainFrame(Level,Min,Max,Seed,N,Size) || Seed!=Read<int32>("IslandSeed"))
					{ Stop(TEXT("Published seed differs from graph")); return true; }
					TInlineComponentArray<UProceduralMeshComponent*> Meshes(Actors[Terrain].Get());
					Expected[Terrain]=Meshes.Num();
					ExpectedSections=0;
					for(auto* Mesh:Meshes)
						for(int j=0;j<Mesh->GetNumSections();++j)
							if(!Mesh->GetProcMeshSection(j)->ProcIndexBuffer.IsEmpty()) ++ExpectedSections;
					HeightStatus=FIslandTerrainRegistry::Get().GetReuseCount()>ReuseBefore ?
						TEXT("Heightfield hit | mesh rebuilt"):TEXT("Heightfield rebuilt");
				}
				if(Step==Ocean && !Sea()->GetWaterLevelWorldZ(WaterZ)) { Stop(TEXT("Water level unavailable")); return true; }
				Times[Step]=Elapsed*1000;
				if(Step>=Forest)
				{
					Expected[Step]=Counts[Step];
					PublishedSettings[Step]=ParametersOf(Actors[Step].Get(),nullptr,Step);
				}
				Published[Step]=V; Clean[Step]=true; Failed[Step]=false;
				Tell(FString::Printf(TEXT("%s ready v%lld (%d instances, %.1f ms)"),Names[Step],V,Counts[Step],Times[Step]));
				Waiting=false; ++Step;
				// Dispatch after publication, without an idle frame between layers.
				while(Step<Num && !(Mask & (1<<Step))) ++Step;
				if(Step==Num) { CompleteJob(); return true; }
				for(int j=0;j<Step;j++)
					if(!Clean[j]) { Stop(FString(TEXT("Needs update: "))+Names[j]); return true; }
			}
			else
			{
				if(Elapsed>90 || (!Busy() && Elapsed>4)) Cancel(FString(TEXT("No new publication: "))+Names[Step]);
				return true;
			}
		}
		if(Busy()) { Stop(TEXT("Another generation is active")); return true; }
		if(!MemoryReady()) { Stop(Message); return true; }
		Dirty(Step);
		EditedWhileRunning=false;
		Submitted=Inputs();
		Before=Version(Step); Started=FPlatformTime::Seconds(); Waiting=true;
		Tell(FString(TEXT("Generating "))+Names[Step]);
		switch(Step)
		{
		case Terrain:
			ReuseBefore=FIslandTerrainRegistry::Get().GetReuseCount();
			Source->Generate(true); break;
		case Ocean:
			Sea()->SetIsTemporarilyHiddenInEditor(false);
			if(!Sea()->SyncOceanToTerrain()) Stop(TEXT("Ocean sync failed"));
			else Algorithm[Ocean]=(FPlatformTime::Seconds()-Started)*1000;
			break;
		case Forest:
			Trees()->GenerateForest();
			if(Trees()->ForestStatus.StartsWith(TEXT("Invalid"))) Stop(Trees()->ForestStatus);
			break;
		case Rock:
			Rocks()->GenerateRock();
			if(Rocks()->RockStatus.StartsWith(TEXT("Invalid"))) Stop(Rocks()->RockStatus);
			break;
		case Cover:
			Grass()->GenerateCover();
			if(Grass()->Status.StartsWith(TEXT("Invalid closed spline"))) Stop(Grass()->Status);
			break;
		}
		return true;
	}
	template<class T> T Read(FName Key) const
	{
		if(Graph.IsValid())
		{
			auto Result=Graph->GetGraphParameter<T>(Key);
			if(Result.HasValue()) return Result.GetValue();
		}
		return T();
	}
	template<class T> void Set(FName Key,T Value)
	{
		if(!Bound() || GEditor->PlayWorld || Read<T>(Key)==Value) return;
		FScopedTransaction Tx(Text(TEXT("Edit island parameter")));
		TGuardValue<bool> Guard(Source->bRegenerateInEditor,false);
		Graph->Modify();
		Graph->SetGraphParameter<T>(Key,Value);
		Dirty(Terrain);
	}
	void Action(FString Op,int Target)
	{
		const double RequestTime=FPlatformTime::Seconds();
		
		if(Op=="Cancel") { Cancel(TEXT("Cancelled")); return; }
		if(Op!="Cleanup" && !MemoryReady())
		{
			for(int I=0;I<Num;++I) if(!Clean[I]) Failed[I]=true;
			return;
		}
		if(Monitor.Running() || Step>=0 || !Bound() || !Bind() || GEditor->PlayWorld || Busy()) { Tell(TEXT("Blocked: busy, PIE or invalid bindings")); return; }
		Refresh();
		if(Op=="Generate" && Target==Ocean && Clean[Ocean] && !(DeferredDisplay&(1<<Ocean)))
		{
			Display(Ocean);
			Tell(TEXT("Ocean ready | surface synced"));
			return;
		}
		Due=0;
		if(Op!="Cleanup")
		{
			for(int I=Ocean;I<Num;++I) if(DeferredDisplay&(1<<I))
			{
				Display(I);
				if(Clean[I]) PublishedSettings[I]=ParametersOf(Actors[I].Get(),nullptr,I);
			}
			if(Target>=0 && (DeferredDisplay&(1<<Target))) { Op="Update"; Target=-1; }
			DeferredDisplay=0;
		}
		if(Op=="Generate" && Target>=0)
		{
			Dirty(Target);
			Op="Update"; Target=-1;
		}
		Tell(Op+TEXT(" / ")+(Target<0?TEXT("Overview"):Names[Target]));
		Mask=0;
		for(int i=0;i<Num;i++)
			if((Target<0 ? Enabled[i]:(Op=="Update"?i>=Target:Target==i)) && (Op!=TEXT("Update") || !Clean[i])) Mask|=1<<i;
		if(Op==TEXT("Cleanup"))
		{
			for(int i=Num-1;i>=0;i--) if(Mask&(1<<i))
			{
				Dirty(i); Times[i]=Algorithm[i]=0;
				switch(i)
				{
				case Cover: Grass()->CleanupCover(); break;
				case Rock: Rocks()->CleanupRock(); break;
				case Forest: Trees()->CleanupForest(); break;
				case Ocean: Sea()->SetIsTemporarilyHiddenInEditor(true); break;
				case Terrain: Source->CleanupLocalImmediate(true,true); break;
				}
			}
			Refresh(); return;
		}
		if(!Mask)
		{
			Tell(TEXT("Ready | no rebuild needed")); return;
		}
		for(int i=0;i<Num;i++) if(Mask&(1<<i))
			for(int j=0;j<i;j++) if(!(Mask&(1<<j)) && (!Clean[j] || (Mask&((1<<j)-1))))
			{ Tell(FString(TEXT("Enable or generate first: "))+Names[j]); return; }
		JobStart=RequestTime;
		HeightStatus=TEXT("Heightfield: not requested");
		for(int i=0;i<Num;++i) if(Mask&(1<<i)) Times[i]=Algorithm[i]=0;
		Operation=Op=="Update"?Incremental:Mask==(1<<Num)-1?FullRun:
			(Mask & (Mask-1)) ? PartialBatch : SingleLayer;
		Step=0;
	}
	double IdleUs=0;
	int IdleChecks=0;
	void Show(int Index);
	void Open();
	template<class T> TSharedRef<SWidget> Field(FName Key,FString Caption)
	{
		return OverrideRow(Key,SNew(SNumericEntryBox<T>).AllowSpin(Key!="IslandSeed" && Key!="SeaLevel")
			.Delta(T(std::is_integral_v<T>?1.:.01))
			.MinSliderValue(T(Key=="NoiseScale"?.25:Key=="HeightScale"?.01:Key=="ChunkSizeBlocks"?1.:0.))
			.MaxSliderValue(T(Key=="ChunkSizeBlocks"?128:std::is_integral_v<T>?512:Key=="TerrainSmoothness"?8:4))
			.OnValueChanged_Lambda([this,Key](T V){if(Editing==Terrain && Key!="IslandSeed" && Key!="SeaLevel") EditValue(Key,V);})
			.Value_Lambda([this,Key]()->TOptional<T>{return Value<T>(Key);})
			.OnValueCommitted_Lambda([this,Key](T V,ETextCommit::Type){EditValue(Key,V);}),Caption);
	}
	FString StatusText(int i) const
	{
		if(DeferredDisplay&(1<<i)) return TEXT("Pending");
		if(!Enabled[i]) return TEXT("Disabled");
		if(Step==i) return TEXT("Generating");
		if(Failed[i]) return TEXT("Failed / retry");
		if(i>0 && !Clean[i-1]) return TEXT("Pending");
		if(Step>=0 && i>Step && (Mask&(1<<i))) return TEXT("Pending");
		if(Clean[i]) return Published[i]>0?TEXT("Ready"):TEXT("Empty");
		return TEXT("Pending");
	}
	FLinearColor StatusColor(int i) const
	{
		if(Failed[i]) return FLinearColor(.95f,.3f,.2f);
		if(!Enabled[i]) return FLinearColor(.45f,.45f,.45f);
		if(Step==i) return FLinearColor(.92f,.68f,.10f);
		if(Step>=0 && i>Step && (Mask&(1<<i))) return FLinearColor(.35f,.60f,.95f);
		if(Clean[i]) return Published[i]>0?FLinearColor(.30f,.72f,.32f):FLinearColor(.55f,.55f,.55f);
		return FLinearColor(.95f,.55f,.12f);
	}
	FLinearColor MessageColor() const
	{
		if(Message.StartsWith(TEXT("Invalid"))||Message.Contains(TEXT("No new publication"))||Message.Contains(TEXT("Blocked"))||Message.Contains(TEXT("Source unavailable"))||Message.Contains(TEXT("interrupted")))
			return FLinearColor(.95f,.40f,.35f);
		if(Message.Contains(TEXT("ready"))||Message.Contains(TEXT("Published")))
			return FLinearColor(.30f,.72f,.32f);
		return FLinearColor(.80f,.80f,.80f);
	}
};

void FSession::Show(int Index)
{
	if(!Body) return;
	TGuardValue<bool> Guard(Syncing,true);
	Monitor.Close();
	Discard();
	Page=Index;
	Details.Reset();
	auto Panel=SNew(SVerticalBox);
	Body->SetContent(Panel);
	Panel->AddSlot().AutoHeight().Padding(5,2)[SNew(SBox).HeightOverride(4)[SNew(SBorder)
		.BorderImage(FIslandStyle::Tile()).BorderBackgroundColor(FIslandStyle::Accent(Index))]];
	if(!Bound())
	{
		Panel->AddSlot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Text(Text(TEXT("Bind one ocean to an island graph and use one generator per layer. Reopen Toolkit.")))];
		return;
	}

	if(Index>=0 && Index<Num)
	{
		if(!GEditor->PlayWorld) BeginDraft(Index);
		if(Draft.IsValid()) BuildDefaults();
		if(!Draft.IsValid()) { Tell(TEXT("Draft unavailable | exit PIE and reopen layer")); return; }
	}
	Tell(FString(TEXT("Page: "))+(Index==Num?TEXT("Performance"):Index<0?TEXT("Overview"):Names[Index]));
	Panel->AddSlot().AutoHeight().Padding(6,10)[SNew(SHorizontalBox)
		+SHorizontalBox::Slot()[SNew(STextBlock).Font(FAppStyle::GetFontStyle("HeadingExtraSmall"))
			.Text(Text(Index==Num?TEXT("Performance"):Index<0?TEXT("Overview"):Names[Index]))]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock)
			.ColorAndOpacity(FIslandStyle::Accent(Index))
			.Text(Text(Index>=0 && Index<Num?TEXT("Left box: Override    /    Unchecked: Default"):TEXT("")))]];
	if(Index==Num) { Monitor.Open(*this,Panel); return; }
	auto Bar=SNew(SHorizontalBox);
	if(Index<0)
	{
		Panel->AddSlot().AutoHeight().Padding(6,10)[SNew(STextBlock).Text_Lambda([this]{return Text(FString::Printf(TEXT("Map seed   %d"),Read<int32>("IslandSeed")));})];
		Panel->AddSlot().AutoHeight().Padding(6,0,6,10)[SNew(STextBlock).AutoWrapText(true)
			.Font(FAppStyle::GetFontStyle("SmallFont")).ColorAndOpacity(FLinearColor(.72f,.72f,.72f))
			.Text(Text(TEXT("Generate All rebuilds the island. Edit the seed in Terrain.")))];
	}
	Panel->AddSlot().AutoHeight().Padding(2,8)[Bar];
	Bar->AddSlot().Padding(4)[SNew(SButton).ButtonStyle(FIslandStyle::Button()).ContentPadding(6)
		.ButtonColorAndOpacity(FLinearColor(.08f,.32f,.14f)).HAlign(HAlign_Center)
		.IsEnabled_Lambda([this]{return Step<0;}).Text(Text(Index<0?TEXT("Generate All"):TEXT("Generate")))
		.OnClicked_Lambda([this,Index]{Action("Generate",Index);return FReply::Handled();})];
	Bar->AddSlot().Padding(8)[SNew(SCheckBox).IsChecked_Lambda([this]{return Automatic?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
		.OnCheckStateChanged_Lambda([this](ECheckBoxState State){
			Automatic=State==ECheckBoxState::Checked;
			Due=Automatic?FPlatformTime::Seconds()+.35:0;
		})[SNew(STextBlock).Text(Text(TEXT("Auto Update"))) ]];
	Bar->AddSlot().VAlign(VAlign_Center)[SNew(STextBlock)
		.ColorAndOpacity_Lambda([this,Index]{return StatusColor(Index<0?0:Index);})
		.Text_Lambda([this,Index]{return Text(Index<0?(Step>=0?FString(TEXT("Generating")):FString(TEXT("Island"))):StatusText(Index));})];
	Panel->AddSlot().AutoHeight().Padding(6,2)[SNew(SExpandableArea).InitiallyCollapsed(true)
		.HeaderContent()[SNew(STextBlock).Text(Text(TEXT("Advanced management")))]
		.BodyContent()[SNew(SButton).Text(Text(TEXT("Clear Generated"))).IsEnabled_Lambda([this]{return Step<0;})
			.OnClicked_Lambda([this,Index]{Action("Cleanup",Index);return FReply::Handled();})]];
	if(Index<0)
	{
		auto List=SNew(SScrollBox);
		Panel->AddSlot().AutoHeight().Padding(6,4)[SNew(STextBlock).Text_Lambda([this]{
			return Text(FString::Printf(TEXT("Last Generate All: %s   |   Last job: %s"),
				Duration[FullRun]>0?*FString::Printf(TEXT("%.2f ms"),Duration[FullRun]):TEXT("N/A"),*HeightStatus));
		})];
		Panel->AddSlot()[List];
		for(int i=0;i<Num;i++)
		{
			List->AddSlot().Padding(6,4)[SNew(SBorder).BorderImage(FIslandStyle::Tile()).BorderBackgroundColor(FLinearColor(.041f,.058f,.07f)).Padding(10)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1.3f)[SNew(STextBlock).ColorAndOpacity(FIslandStyle::Accent(i)).Text(Text(Names[i]))]
				+SHorizontalBox::Slot().VAlign(VAlign_Center)[SNew(STextBlock)
					.ColorAndOpacity_Lambda([this,i]{return StatusColor(i);})
					.Text_Lambda([this,i]{return Text(StatusText(i));})]
				+SHorizontalBox::Slot().VAlign(VAlign_Center)[SNew(STextBlock).Text_Lambda([this,i]{
					return Text(i<Forest?FString(TEXT("—")):FString::Printf(TEXT("%d instances"),Counts[i]));})]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text_Lambda([this,i]{
					return Text(FString::Printf(TEXT("%.1f ms"),Times[i]));})]]];
		}
	}
	else if(Index==Terrain)
	{
		auto Items=SNew(SVerticalBox);
		auto Section=[&](const TCHAR* Name){Items->AddSlot().AutoHeight().Padding(6,8)[SNew(STextBlock).Font(FAppStyle::GetFontStyle("NormalFontBold")).Text(Text(Name))];};
		Section(TEXT("01   CORE"));
		Items->AddSlot().AutoHeight().Padding(6)[Field<int32>("IslandSeed",TEXT("Island Seed"))];
		Items->AddSlot().AutoHeight().Padding(6)[Field<float>("HeightScale",TEXT("Height Scale"))];
		Items->AddSlot().AutoHeight().Padding(6)[Field<float>("NoiseScale",TEXT("Noise Scale"))];
		Section(TEXT("02   COMPOSITION"));
		for(FName Key:{FName("CoastRoughness"),FName("IslandFalloff"),FName("MountainStrength"),FName("HillStrength")})
			Items->AddSlot().AutoHeight().Padding(6)[Field<float>(Key,FName::NameToDisplayString(Key.ToString(),false))];
		auto Fine=SNew(SVerticalBox);
		Items->AddSlot().AutoHeight().Padding(6)[SNew(SExpandableArea).InitiallyCollapsed(true)
			.HeaderContent()[SNew(STextBlock).Font(FAppStyle::GetFontStyle("NormalFontBold")).Text(Text(TEXT("03   DETAILS")))]
			.BodyContent()[Fine]];
		Fine->AddSlot().AutoHeight().Padding(6)[Field<int32>("BeachHeightThreshold",TEXT("Beach Height Threshold (blocks)"))];
		Fine->AddSlot().AutoHeight().Padding(6)[Field<int32>("HeightCap",TEXT("Height Cap (blocks)"))];
		for(FName Key:{FName("LowlandHeight"),FName("TerrainSmoothness")})
			Fine->AddSlot().AutoHeight().Padding(6)[Field<float>(Key,FName::NameToDisplayString(Key.ToString(),false))];
		Panel->AddSlot()[SNew(SScrollBox)+SScrollBox::Slot()[Items]];
	}
	else
	{
		if(Index==Ocean)
			Panel->AddSlot().AutoHeight().Padding(6,4,6,10)[SNew(STextBlock).AutoWrapText(true)
				.Font(FAppStyle::GetFontStyle("SmallFont")).ColorAndOpacity(FLinearColor(.72f,.72f,.72f))
				.Text(Text(TEXT("Water level affects ecology. Surface settings affect appearance only.")))];
		FDetailsViewArgs Args;
		Args.bUpdatesFromSelection=false;
		Args.bShowOptions=false;
		Args.bAllowSearch=false;
		Args.NameAreaSettings=FDetailsViewArgs::HideNameArea;
		Details=FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
		Details->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([Type=LayerClass(Index)](const FPropertyAndParent& P){
			const FProperty& Root=P.ParentProperties.Num()?*P.ParentProperties.Last():P.Property;
			return Root.GetOwnerClass()==Type && Root.HasAnyPropertyFlags(CPF_Edit) && !Root.HasAnyPropertyFlags(CPF_EditConst) &&
				(Type!=AIslandOceanActor::StaticClass() || Root.GetFName()=="Parameters");
		}));
		// Base customizations inject CallInEditor, mobility and material rows
		// outside the property filter. Suppress them only on this draft view.
		for(UClass* Base:{UObject::StaticClass(),AActor::StaticClass(),UActorComponent::StaticClass(),
			USceneComponent::StaticClass(),UPrimitiveComponent::StaticClass(),UMeshComponent::StaticClass(),UStaticMeshComponent::StaticClass()})
			Details->RegisterInstancedCustomPropertyLayout(Base,FOnGetDetailCustomizationInstance::CreateLambda([]() -> TSharedRef<IDetailCustomization>{return MakeShared<FNoActorLayout>();}));
		Details->RegisterInstancedCustomPropertyLayout(LayerClass(Index),FOnGetDetailCustomizationInstance::CreateLambda([this,Index]() -> TSharedRef<IDetailCustomization>{return MakeShared<FLayerLayout>(Index,[this](FName K,TSharedRef<SWidget> W){return OverrideRow(K,W);});}));
		Details->SetObject(Draft.Get());
		Panel->AddSlot()[Details.ToSharedRef()];
	}
}

void FSession::Open()
{
	if(auto Existing=Window.Pin()) { Existing->BringToFront(); return; }
	Bind();
	auto Nav=SNew(SVerticalBox);
	Nav->AddSlot().AutoHeight().Padding(6,8,0,14)[SNew(STextBlock).Text(Text(TEXT("VOXEL ISLES")))
		.Font(FCoreStyle::GetDefaultFontStyle("Bold",15)).ColorAndOpacity(FIslandStyle::Accent(-1))];
	for(int i=-1;i<=Num;i++)
		Nav->AddSlot().AutoHeight().Padding(2,3)[SNew(SButton).ButtonStyle(FIslandStyle::Button()).ContentPadding(FMargin(8,7))
			.ButtonColorAndOpacity_Lambda([this,i]{return Page==i?FLinearColor(.065f,.19f,.22f):FLinearColor(.055f,.075f,.095f);})
			.OnClicked_Lambda([this,i]{Show(i);return FReply::Handled();})
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SIslandGlyph).Page(i)]
				+SHorizontalBox::Slot().Padding(10,0).VAlign(VAlign_Center)[SNew(STextBlock)
					.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					.ColorAndOpacity_Lambda([this,i]{return Page==i?FIslandStyle::Accent(i):FLinearColor(.84f,.88f,.91f);})
					.Text(Text(i<0?TEXT("Overview"):i==Num?TEXT("Performance"):Names[i]))]]];
	Nav->AddSlot().AutoHeight().Padding(2,12)[SNew(SButton).ButtonStyle(FIslandStyle::Button()).ButtonColorAndOpacity(FLinearColor(.35f,.09f,.06f)).Text(Text(TEXT("Cancel")))
		.IsEnabled_Lambda([this]{return Step>=0;})
		.OnClicked_Lambda([this]{Cancel(TEXT("Cancelled"));return FReply::Handled();})];
	auto Win=SNew(SWindow).Title(Text(TEXT("VoxelIsles Toolkit"))).ClientSize(FVector2D(900,650))
		.SizingRule(ESizingRule::UserSized).MinWidth(780).MinHeight(520)
		[SNew(SBorder).BorderImage(FIslandStyle::Tile()).BorderBackgroundColor(FLinearColor(.018f,.026f,.033f)).Padding(10)[SNew(SVerticalBox)
			+SVerticalBox::Slot()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(166)[Nav]]
				+SHorizontalBox::Slot().Padding(12,0)[SAssignNew(Body,SBox).IsEnabled_Lambda([this]{return Bound() && !GEditor->PlayWorld;})]]
			+SVerticalBox::Slot().AutoHeight().Padding(8,2)[SNew(SBox).HeightOverride(6)
				.Visibility_Lambda([this]{return Step>=0?EVisibility::Visible:EVisibility::Collapsed;})
				[SNew(SProgressBar).FillColorAndOpacity_Lambda([this]{return FIslandStyle::Accent(Page);})
					.Percent_Lambda([this]()->TOptional<float>{
						if(Step<0) return {};
						int Total=0,Done=0;
						for(int I=0;I<Num;++I) if(Mask&(1<<I)) { ++Total; Done+=I<Step; }
						return float(Done)/FMath::Max(1,Total);
					})]]
			+SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(STextBlock).AutoWrapText(true)
				.ColorAndOpacity_Lambda([this]{return MessageColor();})
				.Text_Lambda([this]{return Text(Message);})]]];
	Window=Win;
	Win->SetOnWindowClosed(FOnWindowClosed::CreateLambda([this](const TSharedRef<SWindow>&){Monitor.Close(); Discard(); Body.Reset(); Details.Reset(); Window.Reset();}));
	Show(-1);
	FSlateApplication::Get().AddWindow(Win);
}

static FSession Session;
static FAutoConsoleCommand OpenCommand(TEXT("VoxelIsles.Toolkit"),TEXT("Open VoxelIsles Toolkit"),
	FConsoleCommandDelegate::CreateLambda([]{Session.Open();}));
static TUniquePtr<FAutoConsoleCommand> TestCommand;
#if WITH_DEV_AUTOMATION_TESTS
#include "IslandRoute.inl"
#endif
static FDelegateHandle PIEHandle;
void Startup()
{
	PIEHandle=FWorldDelegates::OnWorldInitializedActors.AddStatic(&FIslandPIEBridge::Initialize);
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]{
		FToolMenuOwnerScoped Owner(&Session);
		UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools")->FindOrAddSection("VoxelIsles")
			.AddMenuEntry("VoxelIslesToolkit",Text(TEXT("VoxelIsles Toolkit")),Text(TEXT("Manage island generation")),FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]{Session.Open();})));
	}));
	Session.TickHandle=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float D){return Session.Tick(D);}));
	Session.EditHandle=FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(&Session,&FSession::Changed);
	Session.UndoHandle=FEditorDelegates::PostUndoRedo.AddLambda([]{Session.UndoPending=true;});
#if WITH_DEV_AUTOMATION_TESTS
	if(FParse::Param(FCommandLine::Get(),TEXT("WD008Test")))
	{
		StartRouteProbe();
		TestCommand=MakeUnique<FAutoConsoleCommand>(TEXT("WD008.Test"),TEXT("Exercise toolkit callbacks"),
			FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args){
				if(!Session.Body || Args.IsEmpty()) return;
				if(Args[0]=="lowRAM" && Args.Num()==2) { Session.SimulateLowMemory=Args[1]=="1"; return; }
				if(Args[0]=="routeSize" && Args.Num()==3 && GCurrentLevelEditingViewportClient)
				{
					const int X=FCString::Atoi(*Args[1]),Y=FCString::Atoi(*Args[2]);
					if(auto Widget=GCurrentLevelEditingViewportClient->GetEditorViewportWidget())
						if(auto V=Widget->GetSceneViewport(); V && ((X==0 && Y==0) || (X>=320 && X<=4096 && Y>=240 && Y<=4096)))
							V->SetFixedViewportSize(X,Y);
					return;
				}
				if(Args[0]=="shape" && Args.Num()==2 && Session.Editing==Terrain)
				{
					const FName Key(*Args[1]);
					if(Key=="IslandSeed" || Key=="HeightScale" || Key=="NoiseScale") Session.EditValue(Key,Key=="IslandSeed"?24681.:.8);
					return;
				}
				if(Args[0]=="variant" && Args.Num()==2)
				{
					const FName Key(*Args[1]);
					if(Key=="ChunkSizeBlocks") Session.Set<int32>(Key,64);
					else if(Key=="BeachHeightThreshold") Session.Set<int32>(Key,5);
					else if(Key=="HeightCap") Session.Set<int32>(Key,32);
					else if(Key=="bGenerateCollision") Session.Set<bool>(Key,false);
					else if(Key=="SeaLevel") Session.Set<float>(Key,2.f);
					else if(Key=="TerrainSmoothness") Session.Set<float>(Key,2.f);
					else if(Key=="HeightScale" || Key=="NoiseScale" || Key=="CoastRoughness" ||
						Key=="IslandFalloff" || Key=="MountainStrength" || Key=="HillStrength" || Key=="LowlandHeight")
						Session.Set<float>(Key,0.8f);
					return;
				}
				int i=Args.Num()>1?FCString::Atoi(*Args[1]):-1;
				if(i<-1 || i>=Num) return;
				if(Args[0]=="performance") Session.Show(Num);
				else if(Args[0]=="bench") Session.Monitor.Begin(Session,i);
				else if(Args[0].Equals("cancel",ESearchCase::CaseSensitive)) Session.Monitor.Restore();
				else if(Args[0]=="export") Session.Monitor.Export();
				else if(Args[0]=="close") Session.Window.Pin()->RequestDestroyWindow();
				else if(Args[0]=="page") Session.Show(i);
				else if(Args[0]=="toggle" && i>=0) Session.Enabled[i]=!Session.Enabled[i];
				else if(Args[0]=="seed") Session.Set<int32>("IslandSeed",24680+i);
				else if(Args[0]=="state" && Session.Bound())
				{
					for(int j=0;j<Num;j++) UE_LOG(LogTemp,Display,TEXT("R1 %s %s v%lld"),Names[j],*Session.StatusText(j),Session.Version(j));
				}
				else if(Args[0]=="Cancel" || Args[0]=="all" || Args[0]=="Generate" || Args[0]=="Cleanup" || Args[0]=="Update")
					Session.Action(Args[0]=="all"?FString("Generate"):Args[0],i);
			}));
	}
#endif
}
void Shutdown()
{
	FWorldDelegates::OnWorldInitializedActors.Remove(PIEHandle);
	Session.Monitor.Close();
#if WITH_DEV_AUTOMATION_TESTS
	RouteCommand.Reset();
#endif
	TestCommand.Reset();
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(Session.EditHandle);
	FEditorDelegates::PostUndoRedo.Remove(Session.UndoHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(Session.TickHandle);
	if(UToolMenus::IsToolMenuUIEnabled()) UToolMenus::UnregisterOwner(&Session);
	if(auto W=Session.Window.Pin(); W && FSlateApplication::IsInitialized()) W->RequestDestroyWindow();
	Session.Details.Reset(); Session.Body.Reset();
}
}
#endif
