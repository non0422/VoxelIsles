// The proxy supplies PropertyEditor widgets only. Only the map owns effective values.
int DeferredDisplay=0;
bool RefreshProxy=false;
FProperty* FieldAddress(AActor* A,FName K,void*& Address) const
{
	UStruct* Type=LayerClass(Editing);
	void* Container=A;
	if(Editing==Ocean)
	{
		Type=FOceanParameters::StaticStruct();
		Container=&CastChecked<AIslandOceanActor>(A)->Parameters;
	}
	else if(Editing==Cover && !Type->FindPropertyByName(K))
	{
		Type=FWDCoverEnvironment::StaticStruct();
		Container=&CastChecked<AWDGroundCoverGenerator>(A)->Environment;
	}
	auto* P=Type->FindPropertyByName(K);
	Address=P?P->ContainerPtrToValuePtr<void>(Container):nullptr;
	return P;
}
FString Export(AActor* A,FName K) const
{
	if(Editing==Terrain)
	{
		if(K=="IslandSeed" || K=="HeightCap" || K=="BeachHeightThreshold") return FString::FromInt(Read<int32>(K));
		return FString::Printf(TEXT("%.9g"),Read<float>(K));
	}
	FString V;
	void* Ptr;
	if(auto* P=FieldAddress(A,K,Ptr)) P->ExportTextItem_Direct(V,Ptr,nullptr,A,PPF_None);
	return V;
}
FString OverrideKey(FName K) const { return FString(Names[Editing])+TEXT(".")+K.ToString(); }
bool Overridden(FName K) const
{
	if(!Bound() || !Defaults.Contains(K) || Editing<0) return false;
	const FString Id=OverrideKey(K);
	if(Sea()->IslandExplicitOverrides.Contains(Id)) return true;
	const FString Current=Export(Actors[Editing].Get(),K);
	const FString& Default=Defaults.FindChecked(K);
	return Editing==Terrain ? FCString::Atof(*Current)!=FCString::Atof(*Default) : Current!=Default;
}
void Schedule(int I)
{
	Dirty(I);
	if(Waiting && I<=Step) EditedWhileRunning=true;
	Failed[I]=false;
	Due=Automatic?FPlatformTime::Seconds()+.4:0;
	Message=Automatic?TEXT("Pending | waiting for edits"):TEXT("Pending | Generate to rebuild");
}
void CommitFields(bool FromWidget=false)
{
	const int I=Editing;
	bool ChangedPlacement=false,ChangedDisplay=false;
	FScopedTransaction Tx(Text(TEXT("Edit island settings")),!GEditor->IsTransactionActive());
	for(const auto& Pair:Defaults)
	{
		FName K=Pair.Key;
		void *Src,*Dst;
		auto* P=FieldAddress(Draft.Get(),K,Src);
		if(!P || !FieldAddress(Actors[I].Get(),K,Dst) || P->Identical(Src,Dst)) continue;
		Actors[I]->Modify();
		if(FromWidget && !Sea()->IslandExplicitOverrides.Contains(OverrideKey(K)))
		{
			Sea()->Modify();
			Sea()->IslandExplicitOverrides.Add(OverrideKey(K));
		}
		P->CopyCompleteValue(Dst,Src);
		if(I==Ocean ? K!="WaterLevelOffsetCm" : K=="CullDistanceCm" || K=="Cull" || K=="bShadows")
			ChangedDisplay=true;
		else ChangedPlacement=true;
	}
	if(ChangedPlacement) Schedule(I);
	if(ChangedDisplay)
	{
		if(Automatic)
		{
			Display(I);
			if(Clean[I]) PublishedSettings[I]=ParametersOf(Actors[I].Get(),nullptr,I);
		}
		else DeferredDisplay|=1<<I;
	}
}
void ToggleOverride(FName K,bool On)
{
	if(!Bound() || !Draft.IsValid() || !Defaults.Contains(K) || GEditor->PlayWorld) return;
	FScopedTransaction Tx(Text(TEXT("Toggle island override")));
	Sea()->Modify();
	const FString Id=OverrideKey(K);
	auto& Saved=Sea()->IslandDisabledValues;
	FString ValueText=Defaults.FindChecked(K);
	if(On)
	{
		Sea()->IslandExplicitOverrides.Add(Id);
		if(const FString* Previous=Saved.Find(Id)) ValueText=*Previous;
	}
	else
	{
		Saved.Add(Id,Export(Actors[Editing].Get(),K));
		Sea()->IslandExplicitOverrides.Remove(Id);
	}
	if(Editing==Terrain) EditValue(K,FCString::Atod(*ValueText));
	else
	{
		void* Ptr;
		if(auto* P=FieldAddress(Draft.Get(),K,Ptr))
		{
			P->ImportText_Direct(*ValueText,Ptr,Draft.Get(),PPF_None);
			CommitFields();
		}
	}
	if(FParse::Param(FCommandLine::Get(),TEXT("WD008Test")))
		UE_LOG(LogTemp,Display,TEXT("Island override %s requested=%d effective=%d value=%s"),*Id,On,Overridden(K),*Export(Actors[Editing].Get(),K));
}
TSharedRef<SWidget> OverrideRow(FName K,TSharedRef<SWidget> Widget,FString Label=FString())
{
	const int I=Editing;
	FText Tip=Text(Label);
	if(I!=Terrain)
	{
		void* Ptr;
		if(auto* P=FieldAddress(Draft.Get(),K,Ptr))
		{
			Label=P->GetDisplayNameText().ToString();
			Tip=P->GetToolTipText();
			if(P->IsA<FBoolProperty>()) Label+=TEXT(" (on/off)");
		}
	}
	return SNew(SHorizontalBox)
	+SHorizontalBox::Slot().AutoWidth().Padding(4,2,10,2)
	[SNew(SCheckBox).ToolTipText(Text(TEXT("Override | Default: ")+Defaults.FindRef(K)))
		.IsChecked_Lambda([this,I,K]{return I==Editing && Overridden(K)?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
		.OnCheckStateChanged_Lambda([this,I,K](ECheckBoxState State){if(I==Editing) ToggleOverride(K,State==ECheckBoxState::Checked);})]
	+SHorizontalBox::Slot().VAlign(VAlign_Center)[SNew(STextBlock).Text(Text(Label)).ToolTipText(Tip)]
	+SHorizontalBox::Slot().Padding(3,2)[SNew(SBox).IsEnabled_Lambda([this,I,K]{return Editing==I && Overridden(K);})[Widget]];
}
