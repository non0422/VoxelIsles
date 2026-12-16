// PIE duplicates the ISMs but not their native spatial indices. Copy only
// verified publications, and resolve all UObject dependencies in the play world.
struct FIslandPIEBridge
{
	template<class T>
	static T* Original(T* Actor, UWorld* Editor)
	{
		for (TActorIterator<T> It(Editor); It; ++It)
			if (It->GetFName()==Actor->GetFName() && It->GetActorGuid()==Actor->GetActorGuid())
				return *It;
		return nullptr;
	}

	static bool SameInstances(AActor* From, AActor* To)
	{
		TInlineComponentArray<UInstancedStaticMeshComponent*> A(From), B(To);
		if (A.Num()!=B.Num()) return false;
		for (auto* Part:A)
		{
			auto** Match=B.FindByPredicate([Part](auto* Other){ return Part->GetFName()==Other->GetFName(); });
			if (!Match || Part->GetStaticMesh()!=(*Match)->GetStaticMesh() ||
				Part->GetInstanceCount()!=(*Match)->GetInstanceCount()) return false;
			for (int32 I=0; I<Part->GetInstanceCount(); ++I)
			{
				FTransform X,Y;
				if (!Part->GetInstanceTransform(I,X,true) || !(*Match)->GetInstanceTransform(I,Y,true) ||
					!X.Equals(Y,.001)) return false;
			}
		}
		return true;
	}

	template<class T>
	static void Bind(UWorld* World,UWorld* Editor,
		const TMap<const FIslandTerrainDataProvider*,TSharedPtr<const FIslandTerrainDataProvider>>& Copies)
	{
		for (TActorIterator<T> It(World); It; ++It)
		{
			T* Source=Original(*It,Editor);
			if (!Source || !Source->bPublished || !Source->SourceCurrent() || !SameInstances(Source,*It)) continue;
			auto P=Copies.FindRef(Source->Snapshot.Pin().Get());
			if (!P) continue;
			It->Snapshot=P;
			It->SourceVersion=P->GetVersion();
			It->LevelZ=Source->LevelZ;
			double Z=0;
			It->Water=WDTerrain::ResolveOcean(World,It->TerrainVolumeActorName,nullptr,Z);
			if (!It->SourceCurrent()) continue;
			It->Published=Source->Published;
			It->Revision=Source->Revision;
			It->bPublished=true;
		}
	}

	static void Initialize(const FActorsInitializedParams& Params)
	{
		UWorld* World=Params.World;
		if (!World || World->WorldType!=EWorldType::PIE || !GEditor) return;
		UWorld* Editor=GEditor->GetEditorWorldContext().World();
		if (!Editor || World==Editor) return;
		auto& Registry=FIslandTerrainRegistry::Get();
		TMap<const FIslandTerrainDataProvider*,TSharedPtr<const FIslandTerrainDataProvider>> Copies;
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			auto* From=Original(*It,Editor);
			if (!From || !From->GetActorTransform().Equals(It->GetActorTransform())) continue;
			auto* Target=It->FindComponentByClass<UPCGComponent>();
			auto P=Registry.Find(From->FindComponentByClass<UPCGComponent>());
			if (!Target || !P || Registry.Find(Target) || Target->IsGenerating()) continue;
			Registry.Stage(Target,P->GetSharedHeightfield(),P->GetSettings());
			Registry.Generated(Target);
			Copies.Add(P.Get(),Registry.Find(Target));
		}
		for (TActorIterator<AIslandOceanActor> It(World); It; ++It) It->SyncOceanToTerrain();
		Bind<AWDForestGenerator>(World,Editor,Copies);
		Bind<AWDRockGenerator>(World,Editor,Copies);
		for (TActorIterator<AWDGroundCoverGenerator> It(World); It; ++It)
		{
			auto* Source=Original(*It,Editor);
			if (!Source || !Source->IsCoverCurrent() || !SameInstances(Source,*It) || !It->Sources(true)) continue;
			if (Copies.FindRef(Source->Terrain.Pin().Get())!=It->Terrain.Pin() ||
				It->ForestVersion!=Source->ForestVersion || It->RockVersion!=Source->RockVersion ||
				!FMath::IsNearlyEqual(Source->Water,It->Water,.01)) continue;
			It->Records=Source->Records;
			It->Index=Source->Index;
			It->GenerationVersion=Source->GenerationVersion;
			It->bReady=true;
			UE_LOG(LogTemp,Display,TEXT("PIE ecosystem %s: %d records, terrain %lld"),*World->GetName(),It->Records.Num(),It->TerrainVersion);
		}
	}
};
