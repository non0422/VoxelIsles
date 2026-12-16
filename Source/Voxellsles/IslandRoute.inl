// WD008Test processes only. Identical sampling path for both builds.
static TUniquePtr<FAutoConsoleCommand> RouteCommand;
static void StartRouteProbe()
{
	RouteCommand=MakeUnique<FAutoConsoleCommand>(TEXT("WD009.Route"),TEXT("Fixed camera audit"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args){
		if(!GCurrentLevelEditingViewportClient || !Session.Bound() || Args.Num()!=1) return;
		if(!Session.SceneReady()) { Session.Tell(TEXT("Blocked: invalid route scene")); return; }
		const int View=FCString::Atoi(*Args[0]);
		if(View<0 || View>4) return;
		auto* C=GCurrentLevelEditingViewportClient;
		const auto Pos=C->GetViewLocation();
		const auto Rot=C->GetViewRotation();
		auto Move=[C,View](double A){
			const FVector P[]={FVector(2300,-13600,4700),FVector(-1922,-6389,7572),FVector(0,-36000,44000)};
			int V=FMath::Min(View,2);
			FVector Location=View==3?FVector(0,-23500,27500):P[V];
			if(View==4) Location=FMath::Lerp(P[2],P[1],.5-.5*FMath::Cos(A*2*PI));
			C->SetViewLocation(Location);
			C->SetViewRotation(FRotator(V==0?-22:V==1?-31.6:-50,V==1?65:90,0));
			C->Invalidate();
		};
		Move(0);
		C->AddRealtimeOverride(true,Text(TEXT("Island audit")));
		TArray<FIslandFrame> Samples;
		Samples.Reserve(900);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[C,Pos,Rot,View,Move,Samples=MoveTemp(Samples),Prev=FPlatformTime::Seconds(),Warm=0,Focus=true](float) mutable {
			if(C!=GCurrentLevelEditingViewportClient) return false;
			if(Warm%90==0 && !Session.SceneReady())
			{
				C->SetViewLocation(Pos); C->SetViewRotation(Rot);
				C->RemoveRealtimeOverride(Text(TEXT("Island audit")));
				Session.Tell(TEXT("Blocked: route scene changed"));
				return false;
			}
			const double Now=FPlatformTime::Seconds();
			const double Ms=(Now-Prev)*1000; Prev=Now;
			if(++Warm<=180)
			{
				if(Warm==180) { Session.IdleUs=0; Session.IdleChecks=0; }
				return true;
			}
			Focus &= FSlateApplication::Get().IsActive();
			Samples.Add(FIslandFrame::Read(Ms));
			Move((Samples.Num()%300)/300.);
			if(Samples.Num()<900) return true;
			const auto Size=C->Viewport->GetSizeXY();
			FString Csv=TEXT("round,frame,game,render,rhi,gpu,draws,primitives\n");
			int N=0;
			for(const auto& F:Samples)
				Csv+=FString::Printf(TEXT("%d,%.5f,%.5f,%.5f,%.5f,%.5f,%d,%d\n"),1+N++/300,F.Frame,F.Game,F.Render,F.RHI,F.GPU,F.Draws,F.Primitives);
			const FString Path=FPaths::ProjectSavedDir()/FString::Printf(TEXT("WD-009_Evidence/%u/view%d"),FPlatformProcess::GetCurrentProcessId(),View);
			FFileHelper::SaveStringToFile(Csv,*(Path+TEXT(".csv")));
			FFileHelper::SaveStringToFile(FString::Printf(TEXT("%dx%d fov %.2f focus %d RAM %llu idle_us %.2f checks %d realtime %d"),Size.X,Size.Y,C->ViewFOV,Focus,FPlatformMemory::GetStats().UsedPhysical,Session.IdleUs,Session.IdleChecks,C->IsRealtime()),*(Path+TEXT(".txt")));
			TArray<FColor> Pixels;
			if(C->Viewport->ReadPixels(Pixels))
				FFileHelper::CreateBitmap(*(Path+TEXT(".bmp")),Size.X,Size.Y,Pixels.GetData());
			C->SetViewLocation(Pos); C->SetViewRotation(Rot);
			C->RemoveRealtimeOverride(Text(TEXT("Island audit")));
			return false;
		}));
	}));
}
