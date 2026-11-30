#if WITH_EDITOR
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "Engine/GameViewportClient.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "DynamicRHI.h"
#include "RHIStats.h"
#include "RenderTimer.h"
#include "ImageUtils.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace IslandViewBench
{
// Query the local segment on the rendering adapter (includes other editor content).
static int64 LocalUsage()
{
	if (RHIGetInterfaceType() != ERHIInterfaceType::D3D12) return -1;
	auto* Device = static_cast<ID3D12Device*>(GDynamicRHI->RHIGetNativeDevice());
	static void* Library = FPlatformProcess::GetDllHandle(TEXT("dxgi.dll"));
	static auto CreateFactory = reinterpret_cast<decltype(&CreateDXGIFactory1)>(
		Library ? FPlatformProcess::GetDllExport(Library, TEXT("CreateDXGIFactory1")) : nullptr);
	if (!Device || !CreateFactory) return -1;
	TRefCountPtr<IDXGIFactory4> Factory;
	TRefCountPtr<IDXGIAdapter3> Adapter;
	DXGI_QUERY_VIDEO_MEMORY_INFO Info{};
	if (FAILED(CreateFactory(IID_PPV_ARGS(Factory.GetInitReference()))) ||
		FAILED(Factory->EnumAdapterByLuid(Device->GetAdapterLuid(), IID_PPV_ARGS(Adapter.GetInitReference()))) ||
		FAILED(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info))) return -1;
	return Info.CurrentUsage;
}

static constexpr int Warm = 120, Count = 240;
static const TCHAR* Names[] = {TEXT("far"), TEXT("mid"), TEXT("near"), TEXT("top"), TEXT("moving")};
static bool Running = false;
struct FRun
{
	bool Pie = false;
	int View = 0, Frame = -1;
	FIntPoint Size;
	TWeakObjectPtr<ACameraActor> Camera;
	TWeakObjectPtr<APlayerController> Player;
	TWeakObjectPtr<AActor> PreviousTarget;
	FVector SavedPos;
	FRotator SavedRot;
	float SavedFov = 90;
	FLevelEditorViewportClient* EditorView = nullptr;
	double Last = 0, Total = 0;
	int64 Vram = -1, Resident = 0;
	FString Rows = TEXT("view,index,frame_ms,game_ms,render_ms,gpu_ms,rhi_draws_gpu0,rhi_primitives_gpu0,process_working_set_bytes_last_snapshot,dxgi_local_bytes_last_snapshot\n");
	FString File;
	FString Dir;
	FGuid Id;
	bool Evidence = false;
	bool SavedPreview = false;
	int SavedPercentage = 100;
	bool SizeLocked = false;

	void Pose()
	{
		const double Heights[] = {50000,18000,7000,70000,12000};
		const double Pitch[] = {-60,-45,-25,-90,-30};
		FVector Pos(25600,25600,Heights[View]);
		if (View == 4) Pos.X = 12000 + 24000.0 * (Evidence && Frame < 64 ? 120 : FMath::Clamp(Frame-Warm,0,Count-1))/(Count-1);
		const FRotator Rot(Pitch[View],View == 3 ? 0 : 45,0);
		if (Pie) Camera->SetActorLocationAndRotation(Pos,Rot);
		else { EditorView->SetViewLocation(Pos); EditorView->SetViewRotation(Rot); EditorView->ViewFOV = 90; }
	}

	bool Finish(const TCHAR* Reason)
	{
		if (Player.IsValid()) Player->SetViewTarget(PreviousTarget.Get());
		if (Camera.IsValid()) Camera->Destroy();
		if (!Pie && GEditor->GetLevelViewportClients().Contains(EditorView))
		{
			EditorView->SetViewLocation(SavedPos);
			EditorView->SetViewRotation(SavedRot);
			EditorView->ViewFOV = SavedFov;
			if (Evidence)
			{
				EditorView->SetPreviewScreenPercentage(SavedPercentage);
				EditorView->SetPreviewingScreenPercentage(SavedPreview);
			}
		}
		const FString Path = File + (Reason ? TEXT(".rejected.csv") : TEXT(".csv"));
		const bool Written = FFileHelper::SaveStringToFile(Rows,*Path);
		UE_LOG(LogTemp,Display,TEXT("IslandViewBench %s %s file=%s write=%d"),Pie?TEXT("PIE"):TEXT("editor"),
			Reason ? Reason : TEXT("complete"),*Path,Written);
		Running = false;
		return false;
	}

	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds(), Ms = (Now-Last)*1000;
		Last = Now;
		FViewport* VP = GEditor->GetActiveViewport();
		if (Pie)
		{
			if (!Camera.IsValid() || !Player.IsValid() || Player->GetViewTarget()!=Camera.Get() ||
				!GEngine->GameViewport || Player->GetWorld()->IsPaused()) return Finish(TEXT("PIE camera/session lost"));
			VP = GEngine->GameViewport->Viewport;
		}
		else if (!GEditor->GetLevelViewportClients().Contains(EditorView) || VP!=EditorView->Viewport ||
			!EditorView->IsRealtime() || !EditorView->IsPerspective() || GEditor->PlayWorld)
			return Finish(TEXT("editor viewport changed/non-realtime"));
		if (!VP) return Finish(TEXT("no viewport"));
		// NOTE: foreground is intentionally not required here. A background/occluded
		// editor window still runs its game thread but stops presenting, which the
		// GPU/Render timing guards below (timing unavailable / suspected idle throttle)
		// reject on the first sampled frame. External launchers keep the window
		// foreground; the in-process re-promote races the frame tick, so enforcing it
		// here only produces spurious "window not foreground" rejections.
		// The drawable size settles over the first frames after the game-view toggle /
		// PIE window creation (the value captured in Start can be stale). Track it during
		// early warmup, then lock it and recompute the output path so the filename and the
		// PNG/size checks all match the real drawable.
		// Track the drawable size only during the very first view's warmup, then lock
		// it for the whole run. Re-tracking per view (the old code re-read Size every
		// view because Frame resets) let a mid-run viewport resize silently change the
		// output filename and mix resolutions across views.
		if (!SizeLocked)
		{
			Size = VP->GetSizeXY();
			if (Frame == 29)
			{
				SizeLocked = true;
				File = Dir / FString::Printf(TEXT("%s_%dx%d_%s"), Pie?TEXT("pie"):TEXT("editor"),
					Size.X, Size.Y, *Id.ToString());
				if (Evidence && (Size.X < 800 || Size.Y < 600))
				{
					UE_LOG(LogTemp,Display,TEXT("IslandViewBench drawable %s below 800x600"),*Size.ToString());
					return Finish(TEXT("undersized drawable"));
				}
			}
		}
		else if (VP->GetSizeXY() != Size)
		{
			UE_LOG(LogTemp,Display,TEXT("IslandViewBench actual viewport pixels %s"),*VP->GetSizeXY().ToString());
			return Finish(TEXT("viewport size mismatch"));
		}
		if (Evidence && !Pie)
		{
			for (auto* Other : GEditor->GetLevelViewportClients())
				if (Other != EditorView && Other->IsVisible()) return Finish(TEXT("multiple visible level viewports"));
			if (!EditorView->IsPreviewingScreenPercentage() || EditorView->GetPreviewScreenPercentage()!=100 ||
				EditorView->IsLowDPIPreview() || !EditorView->IsInGameView() || EditorView->GetViewMode()!=VMI_Lit)
				return Finish(TEXT("editor preview is not native Lit Game View"));
		}
		static auto& Cvars = IConsoleManager::Get();
		static auto* Cap = Cvars.FindConsoleVariable(TEXT("t.MaxFPS"));
		static auto* Sync = Cvars.FindConsoleVariable(TEXT("r.VSync"));
		static auto* EditorSync = Cvars.FindConsoleVariable(TEXT("r.VSyncEditor"));
		static auto* Screen = Cvars.FindConsoleVariable(TEXT("r.ScreenPercentage"));
		static auto* Dynamic = Cvars.FindConsoleVariable(TEXT("r.DynamicRes.OperationMode"));
		if (Cap->GetFloat()>0 || Sync->GetInt() || (EditorSync && EditorSync->GetInt()) ||
			Screen->GetFloat()!=100 || Dynamic->GetInt() || FApp::UseFixedTimeStep() || GEngine->bUseFixedFrameRate ||
			GEngine->bSmoothFrameRate) return Finish(TEXT("frame cap/sync/resolution conditions invalid"));
		if (Evidence && Frame==60)
		{
			TArray<FColor> Pixels;
			TArray64<uint8> Png;
			if (!VP->ReadPixels(Pixels) || Pixels.Num()!=Size.X*Size.Y) return Finish(TEXT("viewport readback failed"));
			for (auto& Color : Pixels) Color.A=255;
			if (!Pixels.ContainsByPredicate([First=Pixels[0]](FColor Color) { return First!=Color; }))
				return Finish(TEXT("blank viewport readback"));
			FImageUtils::PNGCompressImageArray(Size.X,Size.Y,Pixels,Png);
			if (Png.IsEmpty() || !FFileHelper::SaveArrayToFile(Png,*(File+TEXT("_")+Names[View]+TEXT(".png"))))
				return Finish(TEXT("PNG write failed"));
		}
		if (Frame >= Warm)
		{
			const double GPU = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
			const double Render = FPlatformTime::ToMilliseconds(GRenderThreadTime);
			const double Game = FPlatformTime::ToMilliseconds(GGameThreadTime);
			if (GPU<=0 || Render<=0 || Game<=0) return Finish(TEXT("timing unavailable"));
			if (Ms >= 250 && Ms > 4*FMath::Max3(Game,Render,GPU)) return Finish(TEXT("suspected idle throttle"));
			if ((Frame-Warm)%60==0)
			{
				Vram = LocalUsage();
				Resident = FPlatformMemory::GetStats().UsedPhysical;
			}
			Rows += FString::Printf(TEXT("%s,%d,%.5f,%.5f,%.5f,%.5f,%lld,%lld,%lld,%lld\n"),Names[View],Frame-Warm,
				Ms,Game,Render,GPU,int64(GNumDrawCallsRHI[0]),int64(GNumPrimitivesDrawnRHI[0]),Resident,Vram);
			Total += Ms;
		}
		if (++Frame == Warm+Count)
		{
			UE_LOG(LogTemp,Display,TEXT("IslandViewBench %s %.2f wall FPS"),Names[View],Count*1000/Total);
			Total = 0; Frame = 0;
			if (++View == UE_ARRAY_COUNT(Names)) return Finish(nullptr);
		}
		Pose();
		return true;
	}
};

static void Start(const TArray<FString>& Args)
{
	if (Running || (Args.Num()!=2 && Args.Num()!=3) || !GEditor) return;
	auto Run = MakeShared<FRun>();
	Run->Size = FIntPoint(FCString::Atoi(*Args[0]),FCString::Atoi(*Args[1]));
	Run->Pie = GEditor->PlayWorld!=nullptr;
	Run->Evidence = Args.Num()==3;
	if (Run->Evidence)
	{
		for (TCHAR Ch : Args[2])
			if (!FChar::IsAlnum(Ch) && Ch!='-' && Ch!='_') return;
	}
	if (Run->Pie)
	{
		Run->Player = GEditor->PlayWorld->GetFirstPlayerController();
		if (!Run->Player.IsValid()) return;
		Run->PreviousTarget = Run->Player->GetViewTarget();
		Run->Camera = GEditor->PlayWorld->SpawnActor<ACameraActor>();
		if (!Run->Camera.IsValid()) return;
		Run->Camera->GetCameraComponent()->bConstrainAspectRatio=false;
		Run->Camera->GetCameraComponent()->SetFieldOfView(90);
		Run->Player->SetViewTarget(Run->Camera.Get());
	}
	else
	{
		for (auto* VP : GEditor->GetLevelViewportClients())
			if (VP->Viewport == GEditor->GetActiveViewport()) Run->EditorView = VP;
		if (!Run->EditorView) return;
		Run->SavedPos=Run->EditorView->GetViewLocation(); Run->SavedRot=Run->EditorView->GetViewRotation();
		Run->SavedFov=Run->EditorView->ViewFOV;
		if (Run->Evidence)
		{
			Run->SavedPercentage=Run->EditorView->GetPreviewScreenPercentage();
			Run->SavedPreview=Run->EditorView->IsPreviewingScreenPercentage();
			Run->EditorView->SetPreviewScreenPercentage(100);
			Run->EditorView->SetPreviewingScreenPercentage(true);
			if (Run->Size==FIntPoint::ZeroValue) Run->Size=Run->EditorView->Viewport->GetSizeXY();
		}
	}
	FString Dir = FPaths::ProjectSavedDir()/TEXT("IslandViewBench");
	if (Run->Evidence) Dir /= Args[2];
	IFileManager::Get().MakeDirectory(*Dir,true);
	Run->Dir = Dir;
	Run->Id = FGuid::NewGuid();
	Run->File = Dir/FString::Printf(TEXT("%s_%dx%d_%s"),Run->Pie?TEXT("pie"):TEXT("editor"),
		Run->Size.X,Run->Size.Y,*Run->Id.ToString());
	Running=true;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt){return Run->Tick(Dt);}));
}
static FAutoConsoleCommand Cmd(TEXT("VoxelIsles.ViewBench"),TEXT("ViewBench <expected viewport width> <height>"),
	FConsoleCommandWithArgsDelegate::CreateStatic(&Start));
}
#endif
