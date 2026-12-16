// FSession: only one editor-only scratch layer is live. Never copy PCG resources.
UClass* LayerClass(int I) const
{
	if(I==Forest) return AWDForestGenerator::StaticClass();
	if(I==Rock) return AWDRockGenerator::StaticClass();
	if(I==Cover) return AWDGroundCoverGenerator::StaticClass();
	if(I==Ocean) return AIslandOceanActor::StaticClass();
	return AActor::StaticClass();
}
FString ParametersOf(AActor* From,AActor* To=nullptr,int Layer=INDEX_NONE)
{
	if(Layer==INDEX_NONE) Layer=Editing;
	FString Result;
	for(TFieldIterator<FProperty> It(LayerClass(Layer),EFieldIteratorFlags::ExcludeSuper);It;++It)
	{
		if(!It->HasAnyPropertyFlags(CPF_Edit) || It->HasAnyPropertyFlags(CPF_EditConst) ||
			(Layer==Ocean && It->GetFName()!="Parameters")) continue;
		Result+=It->GetName()+TEXT("=");
		It->ExportText_InContainer(0,Result,From,nullptr,From,PPF_Delimited);
		if(To) It->CopyCompleteValue_InContainer(To,From);
	}
	return Result;
}
void Discard()
{
	if(AActor* A=Draft.Get())
	{
		if(auto* C=A->FindComponentByClass<UPCGComponent>(); C && C->IsGenerating()) C->CancelGeneration();
		A->Destroy(false,false);
	}
	Draft.Reset(); Editing=-1; Defaults.Reset();
}
void Cancel(FString Reason)
{
	if(Step>=0 && Step<Num && Waiting && Actors[Step].IsValid())
	{
		auto* C=Step==Terrain?Source.Get():Actors[Step]->FindComponentByClass<UPCGComponent>();
		if(C && C->IsGenerating()) C->CancelGeneration();
		Dirty(Step);
	}
	Stop(Reason);
	Due=0;
	Tell(Reason);
}
void BeginDraft(int I)
{
	FActorSpawnParameters Params;
	Params.ObjectFlags=RF_Transient;
	Params.bTemporaryEditorActor=true;
	Params.bHideFromSceneOutliner=true;
	Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* A=World->SpawnActor<AActor>(LayerClass(I),Actors[I]->GetActorTransform(),Params);
	if(!A) return;
	A->Tags.Add("IslandToolkitDraft");
	A->bIsEditorOnlyActor=true;
	A->SetActorHiddenInGame(true);
	A->SetActorEnableCollision(false);
	A->SetIsTemporarilyHiddenInEditor(true);
	Draft=A; Editing=I;
	if(I!=Terrain) ParametersOf(Actors[I].Get(),A,I);
	if(I==Ocean) CastChecked<AIslandOceanActor>(A)->SetTerrainSourceComponent(Source.Get());
}
template<class T> T Value(FName K) const { return Read<T>(K); }
void EditValue(FName K,double V)
{
	if(!FMath::IsFinite(V) || Editing!=Terrain || !Bound()) return;
	if(K=="ChunkSizeBlocks") V=FMath::Clamp(V,1.,128.);
	else if(K=="HeightCap" || K=="BeachHeightThreshold") V=FMath::Clamp(V,0.,512.);
	else if(K=="NoiseScale") V=FMath::Clamp(V,.25,4.);
	else if(K=="HeightScale") V=FMath::Clamp(V,.01,4.);
	else if(K=="TerrainSmoothness") V=FMath::Clamp(V,0.,8.);
	else if(K!="IslandSeed" && K!="SeaLevel") V=FMath::Clamp(V,0.,4.);
	const bool Integer=K=="IslandSeed" || K=="HeightCap" || K=="BeachHeightThreshold";
	if(Integer ? Read<int32>(K)==int32(V) : Read<float>(K)==float(V)) return;
	if(Integer) Set<int32>(K,int32(V)); else Set<float>(K,float(V));
	Schedule(Terrain);
}
void BuildDefaults()
{
	if(Editing==Terrain)
	{
		for(FName K:{FName("NoiseScale"),FName("MountainStrength"),FName("HillStrength"),FName("LowlandHeight"),FName("CoastRoughness"),FName("IslandFalloff")}) Defaults.Add(K,TEXT("1"));
		Defaults.Add("IslandSeed",TEXT("24680")); Defaults.Add("HeightScale",TEXT("1.89"));
		Defaults.Add("TerrainSmoothness",TEXT("1.5")); Defaults.Add("HeightCap",TEXT("96")); Defaults.Add("BeachHeightThreshold",TEXT("3"));
		return;
	}
	{
		TArray<FName> Keys;
		FLayerLayout::Groups(Editing,[&](int,std::initializer_list<const TCHAR*> NamesToReset){
			for(const TCHAR* Name:NamesToReset) Keys.Add(FName(Name));
		});
		if(Editing==Ocean)
		{
			FOceanParameters P,Current=CastChecked<AIslandOceanActor>(Draft.Get())->Parameters;
			P.WaterLevelOffsetCm=135.830635;
			P.CausticIntensity=8.590014f;
			for(FName K:Keys) if(auto* Field=FOceanParameters::StaticStruct()->FindPropertyByName(K))
				Field->CopyCompleteValue_InContainer(&Current,&P);
			CastChecked<AIslandOceanActor>(Draft.Get())->SetOceanParameters(Current);
		}
		else
		{
			if(Editing==Forest) CastChecked<AWDForestGenerator>(Draft.Get())->ResetForestParameters();
			if(Editing==Rock) CastChecked<AWDRockGenerator>(Draft.Get())->ResetRockParameters();
			if(Editing==Cover) CastChecked<AWDGroundCoverGenerator>(Draft.Get())->ResetCover();
			for(TFieldIterator<FProperty> It(LayerClass(Editing),EFieldIteratorFlags::ExcludeSuper);It;++It)
				if(It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(CPF_EditConst) && !Keys.Contains(It->GetFName()))
					It->CopyCompleteValue_InContainer(Draft.Get(),Actors[Editing].Get());
		}
	
		for(FName K:Keys)
		{
			if(K=="Environment")
			{
				for(TFieldIterator<FProperty> It(FWDCoverEnvironment::StaticStruct());It;++It)
					Defaults.Add(It->GetFName(),Export(Draft.Get(),It->GetFName()));
			}
			else Defaults.Add(K,Export(Draft.Get(),K));
		}
		ParametersOf(Actors[Editing].Get(),Draft.Get(),Editing);
	}
}
void Display(int I)
{
	if(I==Ocean) { Sea()->SyncOceanToTerrain(); return; }
	TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(Actors[I].Get());
	for(auto* Part:Parts)
	{
		
		if(I==Cover)
		{
			Part->SetCastShadow(Grass()->bShadows);
			if(UStaticMesh* Mesh=Part->GetStaticMesh())
				Part->SetForcedLodModel(FMath::Clamp(Grass()->ForcedLOD,0,Mesh->GetNumLODs()));
			Part->SetCullDistances(Grass()->Cull*8/10,Grass()->Cull);
		}
		else
		{
			const float End=I==Forest?Trees()->CullDistanceCm:Rocks()->CullDistanceCm;
			Part->SetCullDistances(End*.85f,End);
		}
	}
}
