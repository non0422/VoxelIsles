// Copyright Epic Games, Inc. All Rights Reserved.

#include "Voxellsles.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "PCGSettings.h"
#include "UObject/ObjectSaveContext.h"
namespace IslandToolkit { void Startup(); void Shutdown(); }
class FVoxellslesModule : public FDefaultGameModuleImpl
{
	FDelegateHandle CookHandle;
	static void FilterCookedOverrides(UObject* Object, FObjectPreSaveContext Context)
	{
		if (!Context.IsCooking()) return;
		auto* Settings = Cast<UPCGSettings>(Object);
		if (!Settings || !Settings->GetOutermost()->GetName().StartsWith(TEXT("/Game/"))) return;
		// UE 5.8 PostLoad skips stripped root fields, but asserts for stripped children.
		auto* Cache = FindFProperty<FArrayProperty>(UPCGSettings::StaticClass(), TEXT("CachedOverridableParams"));
		if (!Cache) return;
		auto& Params = *Cache->ContainerPtrToValuePtr<TArray<FPCGSettingsOverridableParam>>(Settings);
		Params.RemoveAll([Settings](const FPCGSettingsOverridableParam& Param)
		{
			if (Param.PropertiesNames.Num() < 2) return false;
			for (const FProperty* Field : Param.Properties)
			{
				if (Field && Field->HasAnyPropertyFlags(CPF_EditorOnly))
				{
					UE_LOG(LogTemp, Display, TEXT("Cook PCG editor-only override: %s %s"), *Settings->GetPathName(), *Field->GetPathName());
					return true;
				}
			}
			return false;
		});
	}
public:
	void StartupModule() override
	{
		if (!IsRunningCommandlet()) IslandToolkit::Startup();
		else if (IsRunningCookCommandlet())
		{
			CookHandle = FCoreUObjectDelegates::OnObjectPreSave.AddStatic(&FilterCookedOverrides);
		}
	}
	void ShutdownModule() override
	{
		if (CookHandle.IsValid()) FCoreUObjectDelegates::OnObjectPreSave.Remove(CookHandle);
		if (!IsRunningCommandlet()) IslandToolkit::Shutdown();
	}
};
IMPLEMENT_PRIMARY_GAME_MODULE(FVoxellslesModule, Voxellsles, "Voxellsles");
#else
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, Voxellsles, "Voxellsles");
#endif
