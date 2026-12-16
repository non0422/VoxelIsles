// Included inside IslandToolkit. Live values are editor-wide, not per viewport.
class SIslandPlot : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIslandPlot) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) {}
	TArray<FVector3f> Lines;
	FVector2D ComputeDesiredSize(float) const override { return {400,64}; }
	int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
		int32 Layer,const FWidgetStyle&,bool) const override
	{
		const FLinearColor Colors[]={{.1f,.65f,1},{.25f,1,.45f},{1,.6f,.12f}};
		if(Lines.Num()<2) return Layer;
		for(int J=0;J<3;++J)
		{
			TArray<FVector2D> Points;
			auto Flush=[&]()
			{
				if(Points.Num()>1)
					FSlateDrawElement::MakeLines(Out,Layer+J,G.ToPaintGeometry(),Points,ESlateDrawEffect::None,Colors[J],true,1.6f);
				Points.Reset();
			};
			for(int I=0;I<Lines.Num();++I)
			{
				if(Lines[I][J]<=0.01f) { Flush(); continue; }
				Points.Emplace(G.GetLocalSize().X*(60-Lines.Num()+I)/59.,
					G.GetLocalSize().Y*(1-FMath::Clamp(Lines[I][J]/40.f,0.f,1.f)));
			}
			Flush();
		}
		return Layer+2;
	}
};

struct FIslandMonitor
{
	struct FResult
	{
		double FPS=0,Low=0,P95=0,Mean=0;
		static FResult From(TArray<double> Values)
		{
			if(Values.IsEmpty()) return {};
			Values.Sort();
			const int N=Values.Num(), Tail=(N+99)/100;
			double Sum=0,Slow=0;
			for(int I=0;I<N;++I)
			{
				Sum+=Values[I];
				if(I>=N-Tail) Slow+=Values[I];
			}
			return {1000*N/Sum,1000*Tail/Slow,Values[FMath::CeilToInt(.95*N)-1],Sum/N};
		}
	};
	static constexpr const TCHAR* Modes[]={TEXT("Full World"),TEXT("Terrain+Ocean"),TEXT("Forest Off"),TEXT("Rock Off"),TEXT("GroundCover Off")};
	FResult Before[5],After[5];
	int Mode=-1,Selected=0;
	double Last=0,Next=0,Start=0;
	TArray<double> Frames,History;
	uint32 HistoryCursor=0;
	TMap<TWeakObjectPtr<AActor>,bool> Saved;
	TSharedPtr<SIslandPlot> Plot;
	FString Live,Modules,Status,Comparison;
	FDelegateHandle Hook;
	FLevelEditorViewportClient* Target=nullptr;
	bool Running() const { return Mode>=0; }
	void Restore()
	{
		if(Target && GEditor && GEditor->GetLevelViewportClients().Contains(Target))
			Target->RemoveRealtimeOverride(Text(TEXT("Island Benchmark")),false);
		Target=nullptr;
		for(auto& Pair:Saved)
			if(auto* A=Pair.Key.Get()) A->SetIsTemporarilyHiddenInEditor(Pair.Value);
		Saved.Reset(); Mode=-1; Frames.Reset();
	}
	void Close()
	{
		if(Running()) { Restore(); Status=TEXT("Cancelled - visibility restored"); }
		FCoreDelegates::OnEndFrame.Remove(Hook); Hook.Reset();
		Plot.Reset(); History.Reset(); HistoryCursor=0; Last=Next=0;
	}
	void Compare()
	{
		const FResult& A=Before[Selected];
		const FResult& B=After[Selected];
		Comparison=FString::Printf(TEXT("%s   |   FPS   /   1%% low   /   P95 ms   /   frame ms"),Modes[Selected]);
		auto Row=[this](const TCHAR* Name,const FResult& R){
			Comparison+=FString::Printf(TEXT("\n%s    "),Name);
			Comparison+=R.FPS?FString::Printf(TEXT("%.1f     /     %.1f     /     %.2f     /     %.2f"),R.FPS,R.Low,R.P95,R.Mean):TEXT("N/A");
		};
		Row(TEXT("Before"),A); Row(TEXT("After   "),B);
		if(A.FPS && B.FPS) Comparison+=FString::Printf(TEXT("    FPS %+.1f%%   P95 %+.1f%%"),100*(B.FPS/A.FPS-1),100*(1-B.P95/A.P95));
	}
	void Export()
	{
		FString Csv=TEXT("mode,run,fps,low1,p95_ms,frame_ms,fps_gain_pct,p95_gain_pct\n");
		for(int I=0;I<5;++I)
			for(int J=0;J<2;++J)
			{
				const auto& R=J?After[I]:Before[I];
				if(!R.FPS) continue;
				Csv+=FString::Printf(TEXT("%s,%s,%.4f,%.4f,%.4f,%.4f,"),Modes[I],J?TEXT("after"):TEXT("before"),R.FPS,R.Low,R.P95,R.Mean);
				Csv+=J && Before[I].FPS?FString::Printf(TEXT("%.3f,%.3f\n"),100*(R.FPS/Before[I].FPS-1),100*(1-R.P95/Before[I].P95)):TEXT("N/A,N/A\n");
			}
		const FString File=FPaths::ProjectSavedDir()/TEXT("WD-009_Evidence")/FString::Printf(TEXT("Benchmark-%lld.csv"),FDateTime::Now().GetTicks());
		Status=FFileHelper::SaveStringToFile(Csv,*File)?TEXT("Saved/WD-009_Evidence/")+FPaths::GetCleanFilename(File):TEXT("CSV write failed");
	}
	template<typename T> void Begin(T& S,int Index)
	{
		if(Running() || Index<0 || Index>4 || !Plot || !S.Bound() || !S.Bind() || S.Step>=0 || S.Busy() || GEditor->PlayWorld) return;
		if(!S.SceneReady()) { Status=TEXT("Invalid scene: restore visibility and Generate All"); return; }
		Target=GCurrentLevelEditingViewportClient;
		if(!Target) { Status=TEXT("Activate a level viewport first"); return; }
		Target->AddRealtimeOverride(true,Text(TEXT("Island Benchmark")));
		Selected=Mode=Index;
		for(int I=Forest;I<=Cover;++I)
		{
			auto* A=S.Actors[I].Get();
			Saved.Add(A,A->IsTemporarilyHiddenInEditor());
			A->SetIsTemporarilyHiddenInEditor(Index==1 || Index==I);
		}
		Frames.Reset(); Frames.Reserve(4096);
		Start=FPlatformTime::Seconds(); Status=TEXT("Warm-up 2 s, then 6 s sampling. Keep the camera fixed.");
		Compare();
	}
	template<typename T> void Sample(T& S)
	{
		const double Now=FPlatformTime::Seconds(),Ms=(Now-Last)*1000;
		if(!Last) { Last=Now; return; }
		Last=Now;
		if(!S.Bound() || GEditor->PlayWorld || S.Step>=0 || !S.Window.IsValid())
		{
			if(Running()) { Restore(); Status=TEXT("Cancelled: editor context changed"); }
			return;
		}
		if(Ms<=0) return;
		if(Running())
		{
			if(!FSlateApplication::Get().IsActive() || Ms>1000 || Target!=GCurrentLevelEditingViewportClient ||
				!Target->IsRealtime() || ((Now>=Next || Now-Start>=8) && !S.SceneReady(Mode)))
			{ Restore(); Status=TEXT("Cancelled: invalid scene, focus lost, stall or generation"); return; }
			if(Now-Start>=2 && Frames.Num()<16384) Frames.Add(Ms);
			if(Now-Start>=8)
			{
				Before[Mode]=After[Mode]; After[Mode]=FResult::From(Frames);
				Restore(); Compare(); Status=TEXT("Complete - visibility restored. Repeat same mode for comparison.");
			}
		}
		if(History.Num()<512) History.Add(Ms);
		else History[HistoryCursor++ % 512]=Ms;
		if(Now<Next) return;
		Next=Now+.5;
		const auto F=FIslandFrame::Read(Ms);
		const auto R=FResult::From(History);
		const auto Mem=FPlatformMemory::GetStats();
		auto Metric=[](double X){return X>0.01?FString::Printf(TEXT("%.2f"),X):FString(TEXT("N/A"));};
		const double GpuMs=F.GPU>0.01 && F.GPU<1000 ? F.GPU : 0.;
		Live=FString::Printf(TEXT("%.1f FPS   |   1%% low %.1f   |   P95 %.2f ms   |   60 FPS budget: %+.2f ms\nFrame %.2f ms   /   Game %s   /   Render %s   /   RHI %s   /   GPU %s\nDraws %d   /   Primitives %d   /   RAM %.2f GiB   /   VRAM N/A"),
			R.FPS,R.Low,R.P95,16.667-R.Mean,R.Mean,*Metric(F.Game),TEXT("N/A"),*Metric(F.RHI),*Metric(GpuMs),F.Draws,F.Primitives,Mem.UsedPhysical/1073741824.);
		if(Plot->Lines.Num()==60) Plot->Lines.RemoveAt(0,1,EAllowShrinking::No);
		if(!GCurrentLevelEditingViewportClient || !GCurrentLevelEditingViewportClient->IsRealtime())
			Live+=TEXT("\nViewport paused | editor UI timing only. Benchmark enables realtime.");
		Plot->Lines.Emplace(F.Game,GpuMs,R.Mean);
		Plot->Invalidate(EInvalidateWidgetReason::Paint);
		Modules=TEXT("Module                 Instances    /    meshes    /    collision    /    algorithm    /    total ms");
		for(int I=0;I<Num;++I)
		{
			int Instances=0,Collision=0;
			int64 Triangles=0;
			TInlineComponentArray<UMeshComponent*> Parts(S.Actors[I].Get());
			for(auto* Part:Parts)
			{
				if(auto* ISM=Cast<UInstancedStaticMeshComponent>(Part)) Instances+=ISM->GetInstanceCount();
				if(auto* Mesh=Cast<UProceduralMeshComponent>(Part))
					for(int Section=0;Section<Mesh->GetNumSections();++Section)
						if(auto* Data=Mesh->GetProcMeshSection(Section)) Triangles+=Data->ProcIndexBuffer.Num()/3;
				Collision+=Part->GetCollisionEnabled()!=ECollisionEnabled::NoCollision;
			}
			double Algorithm=S.Algorithm[I];
			if(I==Cover && S.Grass()->Status.StartsWith(TEXT("Published ")))
			{
				// WD007 publishes its internal elapsed milliseconds as the last field.
				FString Prefix,Elapsed;
				if(S.Grass()->Status.Split(TEXT("; "),&Prefix,&Elapsed,ESearchCase::CaseSensitive,ESearchDir::FromEnd)
					&& Elapsed.RemoveFromEnd(TEXT(" ms")) && Elapsed.IsNumeric())
					Algorithm=FCString::Atod(*Elapsed);
			}
			Modules+=FString::Printf(TEXT("\n%-20s     %d      /      %d      /      %d      /      %s      /      %s"),Names[I],Instances,Parts.Num(),Collision,*Metric(Algorithm),*Metric(S.Times[I]));
			if(Triangles) Modules+=FString::Printf(TEXT("  | %lld tris"),Triangles);
		}
		Modules+=FString::Printf(TEXT("\nLast success (ms)   All %s   Incremental %s   Layer %s   Batch %s"),
			*Metric(S.Duration[0]),*Metric(S.Duration[1]),*Metric(S.Duration[4]),*Metric(S.Duration[5]));
		Modules+=TEXT("\n")+S.HeightStatus;
	}
	template<typename T> void Open(T& S,TSharedRef<SVerticalBox> Panel)
	{
		Compare();
		auto List=SNew(SScrollBox);
		Panel->AddSlot()[List];
		auto Title=[&](const TCHAR* Label){ List->AddSlot().Padding(4,5)[SNew(SBorder).Padding(5)
			[SNew(STextBlock).Font(FAppStyle::GetFontStyle("NormalFontBold")).Text(Text(Label))]]; };
		auto Line=[&](FString& Value){ List->AddSlot().Padding(8,1)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([&Value]{return Text(Value);})]; };
		Title(TEXT("Live Monitor   |   Editor    -    Game (blue)   GPU (green)   Frame (amber)    0-40 ms"));
		Line(Live);
		List->AddSlot().Padding(8,3)[SAssignNew(Plot,SIslandPlot)];
		Title(TEXT("Module Statistics")); Line(Modules);
		Title(TEXT("Benchmark   |   Temporary visibility only"));
		auto Bar=SNew(SHorizontalBox);
		List->AddSlot()[Bar];
		for(int I=0;I<5;++I)
			Bar->AddSlot().AutoWidth().Padding(2)[SNew(SButton).ButtonStyle(FIslandStyle::Button()).ButtonColorAndOpacity(FLinearColor(.10f,.19f,.23f)).Text(Text(Modes[I])).IsEnabled_Lambda([this]{return !Running();})
				.OnClicked_Lambda([this,&S,I]{Begin(S,I);return FReply::Handled();})];
		Bar->AddSlot().AutoWidth().Padding(2)[SNew(SButton).ButtonStyle(FIslandStyle::Button()).ButtonColorAndOpacity(FLinearColor(.10f,.19f,.23f)).Text(Text(TEXT("Cancel"))).IsEnabled_Lambda([this]{return Running();})
			.OnClicked_Lambda([this]{Restore();Status=TEXT("Cancelled - visibility restored");return FReply::Handled();})];
		Line(Status);
		Title(TEXT("Before / After   |   Last two runs per mode")); Line(Comparison);
		List->AddSlot().HAlign(HAlign_Left).Padding(6,4)[SNew(SButton).ButtonStyle(FIslandStyle::Button()).ButtonColorAndOpacity(FLinearColor(.10f,.19f,.23f)).Text(Text(TEXT("Export CSV"))).IsEnabled_Lambda([this]{return !Running();})
			.OnClicked_Lambda([this]{Export();return FReply::Handled();})];
		Hook=FCoreDelegates::OnEndFrame.AddLambda([this,&S]{Sample(S);});
	}
};
