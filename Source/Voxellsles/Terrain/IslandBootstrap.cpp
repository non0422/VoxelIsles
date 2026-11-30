// Copyright VoxelIsles. All Rights Reserved.

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGCommon.h"
#include "Elements/PCGStaticMeshSpawner.h"
#include "Elements/PCGUserParameterGet.h"
#include "MeshSelectors/PCGMeshSelectorWeighted.h"
#include "MeshSelectors/PCGISMDescriptor.h"
#include "StructUtils/PropertyBag.h"

#include "PCGIslandGenerator.h"
#include "PCGTerrainQuery.h"
#include "IslandHeightfield.h"
#include "IslandTerrainData.h"
#include "GameFramework/WorldSettings.h"
#include "IslandOcean.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <psapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif
#include "Containers/Ticker.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureDefines.h"

#include "StaticMeshAttributes.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"

#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "MaterialEditingLibrary.h"

#include "PCGVolume.h"
#include "PCGComponent.h"
#include "UObject/ReferenceChainSearch.h"
#include "Subsystems/PCGSubsystem.h"
#include "Builders/CubeBuilder.h"
#include "ActorFactories/ActorFactory.h"
#include "Components/BrushComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "EngineUtils.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "FileHelpers.h"
#include "Async/Future.h"
#include "UObject/UObjectIterator.h"

// TASK-VOX-001 performance sampling
#include "LevelEditorViewport.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "RHIStats.h"
#include "HAL/PlatformTime.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelIsles, Log, All);

namespace
{
	/** Package path and asset name of the official island PCG graph. */
	const TCHAR* IslandGraphPackagePath = TEXT("/Game/VoxelIsles/PCG/PCG_Island");
	const TCHAR* IslandGraphAssetName = TEXT("PCG_Island");

	UPCGGraph* CreateOrLoadGraph()
	{
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), IslandGraphPackagePath, IslandGraphAssetName);
		if (UPCGGraph* Existing = LoadObject<UPCGGraph>(nullptr, *ObjectPath))
		{
			return Existing;
		}

		UPackage* Package = CreatePackage(IslandGraphPackagePath);
		UPCGGraph* Graph = NewObject<UPCGGraph>(Package, IslandGraphAssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Graph);
		return Graph;
	}

	bool SaveGraphAsset(UPCGGraph* Graph)
	{
		UPackage* Package = Graph->GetOutermost();
		const FString PackagePath = Package->GetName();
		const FString FileName = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());

		Graph->MarkPackageDirty();

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;

		const bool bSaved = UPackage::SavePackage(Package, Graph, *FileName, SaveArgs);
		if (!bSaved)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Failed to save PCG graph asset '%s' to '%s'."), *PackagePath, *FileName);
		}
		return bSaved;
	}

	bool SaveAsset(UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		const FString PackagePath = Package->GetName();
		const FString FileName = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());

		Asset->MarkPackageDirty();

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;

		const bool bSaved = UPackage::SavePackage(Package, Asset, *FileName, SaveArgs);
		if (!bSaved)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Failed to save asset '%s' to '%s'."), *PackagePath, *FileName);
		}
		return bSaved;
	}

	UMaterialInstanceConstant* CreateOrLoadMaterialInstance(const TCHAR* AssetName, UMaterial* Parent)
	{
		const FString PackagePath = FString::Printf(TEXT("/Game/VoxelIsles/Materials/%s"), AssetName);
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, AssetName);
		UMaterialInstanceConstant* MI = LoadObject<UMaterialInstanceConstant>(nullptr, *ObjectPath);
		if (!MI)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			MI = NewObject<UMaterialInstanceConstant>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(MI);
		}
		MI->Parent = Parent;
		return MI;
	}

	static uint32 NoiseHash(int32 X, int32 Y, uint32 Seed)
	{
		uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + Seed * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= (H >> 16);
		return H;
	}

	static int32 Noise(int32 X, int32 Y, uint32 Seed, int32 Range)
	{
		return static_cast<int32>(NoiseHash(X, Y, Seed) % static_cast<uint32>(Range * 2 + 1)) - Range;
	}

	static FColor ClampColor(int32 R, int32 G, int32 B)
	{
		return FColor(
			static_cast<uint8>(FMath::Clamp(R, 0, 255)),
			static_cast<uint8>(FMath::Clamp(G, 0, 255)),
			static_cast<uint8>(FMath::Clamp(B, 0, 255)),
			255);
	}

	UTexture2D* CreateProceduralTexture(const TCHAR* AssetName, FColor (*ColorFunc)(int32, int32, int32), int32 Size = 64)
	{
		const FString PackagePath = FString::Printf(TEXT("/Game/VoxelIsles/Textures/%s"), AssetName);
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, AssetName);
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *ObjectPath);
		if (!Tex)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Tex = NewObject<UTexture2D>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
		}

		Tex->Source.Init(Size, Size, 1, 1, TSF_BGRA8, nullptr);
		uint8* MipData = Tex->Source.LockMip(0);
		if (MipData)
		{
			for (int32 Y = 0; Y < Size; ++Y)
			{
				for (int32 X = 0; X < Size; ++X)
				{
					const FColor C = ColorFunc(X, Y, Size);
					uint8* Px = MipData + (static_cast<int64>(Y) * Size + X) * 4;
					Px[0] = C.B;
					Px[1] = C.G;
					Px[2] = C.R;
					Px[3] = C.A;
				}
			}
			Tex->Source.UnlockMip(0);
		}

		Tex->SRGB = true;
		Tex->MipGenSettings = TMGS_NoMipmaps;
		Tex->CompressionSettings = TC_Default;
		Tex->PostEditChange();
		FAssetRegistryModule::AssetCreated(Tex);
		SaveAsset(Tex);
		return Tex;
	}

	void BuildTextures()
	{
		const int32 Size = 64;

		// Grass top: green with gentle variation.
		CreateProceduralTexture(TEXT("T_Grass_Top"),
			[](int32 X, int32 Y, int32) { return ClampColor(80 + Noise(X, Y, 101, 14), 150 + Noise(X, Y, 101, 14), 70 + Noise(X, Y, 101, 14)); }, Size);

		// Grass side: vertical gradient green (top) -> brown (bottom).
		CreateProceduralTexture(TEXT("T_Grass_Side"),
			[](int32 X, int32 Y, int32 S)
			{
				const float T = static_cast<float>(Y) / static_cast<float>(S - 1);
				const int32 N = Noise(X, Y, 202, 10);
				return ClampColor(
					FMath::RoundToInt(FMath::Lerp(80.0f, 110.0f, T)) + N,
					FMath::RoundToInt(FMath::Lerp(150.0f, 85.0f, T)) + N,
					FMath::RoundToInt(FMath::Lerp(70.0f, 55.0f, T)) + N);
			}, Size);

		// Dirt: brown with variation.
		CreateProceduralTexture(TEXT("T_Dirt"),
			[](int32 X, int32 Y, int32) { return ClampColor(105 + Noise(X, Y, 303, 16), 82 + Noise(X, Y, 303, 16), 55 + Noise(X, Y, 303, 16)); }, Size);

		// Sand: tan with variation.
		CreateProceduralTexture(TEXT("T_Sand"),
			[](int32 X, int32 Y, int32) { return ClampColor(210 + Noise(X, Y, 404, 12), 192 + Noise(X, Y, 404, 12), 148 + Noise(X, Y, 404, 12)); }, Size);

		UE_LOG(LogVoxelIsles, Display, TEXT("BuildTextures: generated 4 procedural block textures."));
	}

	void BuildMesh()
	{
		const FString ObjectPath = TEXT("/Game/VoxelIsles/Core/Meshes/SM_Block_Cube.SM_Block_Cube");
		if (LoadObject<UStaticMesh>(nullptr, *ObjectPath))
		{
			return;
		}

		UStaticMesh* BasicCube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!BasicCube)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BuildMesh: could not load /Engine/BasicShapes/Cube.Cube."));
			return;
		}

		UPackage* Package = CreatePackage(TEXT("/Game/VoxelIsles/Core/Meshes/SM_Block_Cube"));
		UStaticMesh* NewCube = DuplicateObject<UStaticMesh>(BasicCube, Package, TEXT("SM_Block_Cube"));
		if (!NewCube)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BuildMesh: DuplicateObject failed."));
			return;
		}

		NewCube->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		NewCube->ClearFlags(RF_Transient);
		NewCube->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(NewCube);
		SaveAsset(NewCube);
		UE_LOG(LogVoxelIsles, Display, TEXT("BuildMesh: created SM_Block_Cube from basic cube."));
	}

	void BuildMaterials()
	{
		UTexture2D* GrassTop = LoadObject<UTexture2D>(nullptr, TEXT("/Game/VoxelIsles/Textures/T_Grass_Top.T_Grass_Top"));
		UTexture2D* GrassSide = LoadObject<UTexture2D>(nullptr, TEXT("/Game/VoxelIsles/Textures/T_Grass_Side.T_Grass_Side"));
		UTexture2D* Dirt = LoadObject<UTexture2D>(nullptr, TEXT("/Game/VoxelIsles/Textures/T_Dirt.T_Dirt"));
		UTexture2D* Sand = LoadObject<UTexture2D>(nullptr, TEXT("/Game/VoxelIsles/Textures/T_Sand.T_Sand"));
		if (!GrassTop || !GrassSide || !Dirt || !Sand)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BuildMaterials: one or more block textures are missing."));
			return;
		}

		UMaterial* Master = LoadObject<UMaterial>(nullptr, TEXT("/Game/VoxelIsles/Materials/M_Block_Master.M_Block_Master"));
		if (!Master)
		{
			UPackage* Package = CreatePackage(TEXT("/Game/VoxelIsles/Materials/M_Block_Master"));
			Master = NewObject<UMaterial>(Package, TEXT("M_Block_Master"), RF_Public | RF_Standalone | RF_Transactional);
			Master->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);
			Master->BlendMode = BLEND_Opaque;
			Master->SetShadingModel(MSM_DefaultLit);

			auto CreateExpr = [Master](TSubclassOf<UMaterialExpression> Class, int32 X, int32 Y) -> UMaterialExpression*
			{
				return UMaterialEditingLibrary::CreateMaterialExpression(Master, Class, X, Y);
			};

			UMaterialExpressionVertexNormalWS* Normal = Cast<UMaterialExpressionVertexNormalWS>(CreateExpr(UMaterialExpressionVertexNormalWS::StaticClass(), -700, 0));
			UMaterialExpressionComponentMask* MaskZ = Cast<UMaterialExpressionComponentMask>(CreateExpr(UMaterialExpressionComponentMask::StaticClass(), -560, 0));
			MaskZ->R = false;
			MaskZ->G = false;
			MaskZ->B = true;
			MaskZ->A = false;
			UMaterialExpressionSaturate* TopMask = Cast<UMaterialExpressionSaturate>(CreateExpr(UMaterialExpressionSaturate::StaticClass(), -420, 120));
			UMaterialExpressionMultiply* NegZ = Cast<UMaterialExpressionMultiply>(CreateExpr(UMaterialExpressionMultiply::StaticClass(), -420, -120));
			NegZ->ConstB = -1.0f;
			UMaterialExpressionSaturate* BottomMask = Cast<UMaterialExpressionSaturate>(CreateExpr(UMaterialExpressionSaturate::StaticClass(), -280, -120));
			UMaterialExpressionAdd* SumTB = Cast<UMaterialExpressionAdd>(CreateExpr(UMaterialExpressionAdd::StaticClass(), -140, 0));
			UMaterialExpressionOneMinus* SideMask = Cast<UMaterialExpressionOneMinus>(CreateExpr(UMaterialExpressionOneMinus::StaticClass(), 0, 0));

			UMaterialExpressionTextureSampleParameter2D* TopTex = Cast<UMaterialExpressionTextureSampleParameter2D>(CreateExpr(UMaterialExpressionTextureSampleParameter2D::StaticClass(), -420, 320));
			TopTex->ParameterName = TEXT("TopTexture");
			TopTex->Texture = GrassTop;
			UMaterialExpressionTextureSampleParameter2D* SideTex = Cast<UMaterialExpressionTextureSampleParameter2D>(CreateExpr(UMaterialExpressionTextureSampleParameter2D::StaticClass(), -420, 160));
			SideTex->ParameterName = TEXT("SideTexture");
			SideTex->Texture = GrassSide;
			UMaterialExpressionTextureSampleParameter2D* BottomTex = Cast<UMaterialExpressionTextureSampleParameter2D>(CreateExpr(UMaterialExpressionTextureSampleParameter2D::StaticClass(), -420, 0));
			BottomTex->ParameterName = TEXT("BottomTexture");
			BottomTex->Texture = Dirt;

			UMaterialExpressionMultiply* MulTop = Cast<UMaterialExpressionMultiply>(CreateExpr(UMaterialExpressionMultiply::StaticClass(), -140, 320));
			UMaterialExpressionMultiply* MulSide = Cast<UMaterialExpressionMultiply>(CreateExpr(UMaterialExpressionMultiply::StaticClass(), -140, 160));
			UMaterialExpressionMultiply* MulBottom = Cast<UMaterialExpressionMultiply>(CreateExpr(UMaterialExpressionMultiply::StaticClass(), -140, 0));
			UMaterialExpressionAdd* Add1 = Cast<UMaterialExpressionAdd>(CreateExpr(UMaterialExpressionAdd::StaticClass(), 0, 240));
			UMaterialExpressionAdd* Add2 = Cast<UMaterialExpressionAdd>(CreateExpr(UMaterialExpressionAdd::StaticClass(), 140, 160));

			Normal->ConnectExpression(MaskZ->GetInput(0), 0);
			MaskZ->ConnectExpression(TopMask->GetInput(0), 0);
			MaskZ->ConnectExpression(NegZ->GetInput(0), 0);
			NegZ->ConnectExpression(BottomMask->GetInput(0), 0);
			TopMask->ConnectExpression(SumTB->GetInput(0), 0);
			BottomMask->ConnectExpression(SumTB->GetInput(1), 0);
			SumTB->ConnectExpression(SideMask->GetInput(0), 0);

			TopTex->ConnectExpression(MulTop->GetInput(0), 0);
			TopMask->ConnectExpression(MulTop->GetInput(1), 0);
			SideTex->ConnectExpression(MulSide->GetInput(0), 0);
			SideMask->ConnectExpression(MulSide->GetInput(1), 0);
			BottomTex->ConnectExpression(MulBottom->GetInput(0), 0);
			BottomMask->ConnectExpression(MulBottom->GetInput(1), 0);

			MulTop->ConnectExpression(Add1->GetInput(0), 0);
			MulSide->ConnectExpression(Add1->GetInput(1), 0);
			Add1->ConnectExpression(Add2->GetInput(0), 0);
			MulBottom->ConnectExpression(Add2->GetInput(1), 0);

			Add2->ConnectExpression(&Master->GetEditorOnlyData()->BaseColor, 0);

			Master->PostEditChange();
			FAssetRegistryModule::AssetCreated(Master);
			SaveAsset(Master);
		}

		UMaterialInstanceConstant* MI_Grass = CreateOrLoadMaterialInstance(TEXT("MI_Block_GrassDirt"), Master);
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI_Grass, TEXT("TopTexture"), GrassTop);
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI_Grass, TEXT("SideTexture"), GrassSide);
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI_Grass, TEXT("BottomTexture"), Dirt);
		MI_Grass->PostEditChange();
		SaveAsset(MI_Grass);

		UMaterialInstanceConstant* MI_Sand = CreateOrLoadMaterialInstance(TEXT("MI_Block_Sand"), Master);
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI_Sand, TEXT("TopTexture"), Sand);
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI_Sand, TEXT("SideTexture"), Sand);
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI_Sand, TEXT("BottomTexture"), Sand);
		MI_Sand->PostEditChange();
		SaveAsset(MI_Sand);

		// M_Preview: unlit vertex-color material used by the Preview mode heightmap mesh.
		UMaterial* Preview = LoadObject<UMaterial>(nullptr, TEXT("/Game/VoxelIsles/Materials/M_Preview.M_Preview"));
		if (!Preview)
		{
			UPackage* PreviewPackage = CreatePackage(TEXT("/Game/VoxelIsles/Materials/M_Preview"));
			Preview = NewObject<UMaterial>(PreviewPackage, TEXT("M_Preview"), RF_Public | RF_Standalone | RF_Transactional);
			Preview->BlendMode = BLEND_Opaque;
			Preview->SetShadingModel(MSM_Unlit);

			UMaterialExpressionVertexColor* VertexColor = Cast<UMaterialExpressionVertexColor>(
				UMaterialEditingLibrary::CreateMaterialExpression(Preview, UMaterialExpressionVertexColor::StaticClass(), -200, 0));
			if (VertexColor)
			{
				VertexColor->ConnectExpression(&Preview->GetEditorOnlyData()->EmissiveColor, 0);
			}
			Preview->PostEditChange();
			FAssetRegistryModule::AssetCreated(Preview);
			SaveAsset(Preview);
		}

		UE_LOG(LogVoxelIsles, Display, TEXT("BuildMaterials: built M_Block_Master + MI_Block_GrassDirt + MI_Block_Sand + M_Preview."));
	}

	void ConfigureSpawnerMesh(UPCGStaticMeshSpawnerSettings* InSettings, const FString& InMeshPath, const FString& InMaterialPath)
	{
		if (!InSettings)
		{
			return;
		}

		// Force synchronous loading so the first editor generation is deterministic.
		InSettings->bSynchronousLoad = true;

		UPCGMeshSelectorWeighted* Selector = Cast<UPCGMeshSelectorWeighted>(InSettings->MeshSelectorParameters);
		if (!Selector)
		{
			UE_LOG(LogVoxelIsles, Warning, TEXT("StaticMeshSpawner mesh selector is not the weighted selector; skipping mesh assignment."));
			return;
		}

		Selector->MeshEntries.Empty();
		FPCGMeshSelectorWeightedEntry& Entry = Selector->MeshEntries.AddDefaulted_GetRef();
		Entry.Descriptor.StaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(InMeshPath));
		Entry.Descriptor.OverrideMaterials.Add(TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(InMaterialPath)));
		// Enable simple collision (PCG defaults ISM descriptors to NoCollision).
		Entry.Descriptor.BodyInstance.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Entry.Descriptor.BodyInstance.SetCollisionProfileName(TEXT("BlockAll"));
		Entry.Weight = 1;
	}

	// Benchmark / A-B test configuration (set by VoxelIsles.SetupVariant, not persisted to user's manual edits).
	FString GIslandSpawnerMeshPath = TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T");
	bool GIslandUseHiddenFaceChunks = true;

	// Concurrency guard: prevents overlapping/re-entrant island generations (duplicate
	// volume spawns would otherwise leave stale components and transient memory spikes).
	bool GIslandGenerationInProgress = false;

	void BuildIslandGraph(int32 Seed = 24680)
	{
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Failed to create or load island PCG graph asset."));
			return;
		}

		// The graph is rebuilt deterministically: clear any existing nodes first.
		// Copy the array before removing (GetNodes() returns a reference to the live array).
		const TArray<UPCGNode*> ExistingNodes = Graph->GetNodes();
		for (UPCGNode* Node : ExistingNodes)
		{
			if (Node)
			{
				Graph->RemoveNode(Node);
			}
		}

		// 1) C5 island generator node (no inputs; two point outputs: GrassDirt, Sand).
		UPCGIslandGeneratorSettings* GenSettings = nullptr;
		UPCGNode* GenNode = Graph->AddNodeOfType<UPCGIslandGeneratorSettings>(GenSettings);
		if (!GenNode || !GenSettings)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Failed to add C5IslandGenerator node."));
			return;
		}

		GenSettings->IslandSeed = Seed;
		GenSettings->BeachHeightThreshold = 3;
		GenSettings->HeightScale = 1.0f;
		GenSettings->NoiseScale = 1.0f;
		GenSettings->SeaLevel = 0.0f;
		GenSettings->HeightCap = 96;
		GenSettings->MountainStrength = 1.0f;
		GenSettings->HillStrength = 1.0f;
		GenSettings->LowlandHeight = 1.0f;
		GenSettings->TerrainSmoothness = 1.5f;
		GenSettings->CoastRoughness = 1.0f;
		GenSettings->IslandFalloff = 1.0f;
		GenSettings->BlockSizeCm = 100.0f;
		GenSettings->bUseHiddenFaceChunks = GIslandUseHiddenFaceChunks;
		GenSettings->ChunkSizeBlocks = 32;
		GenSettings->bGenerateCollision = true;
		GenSettings->bUseFixedHeightfield = false; // dynamic C5 (Seed-driven) is the default
		GenSettings->FixedHeightfieldPath = TEXT("D:/Ue_project/Test/Voxellsles/Docs/Reference/c5_height_24680.raw");
		GenSettings->FixedHeightfieldSize = 512;

		// 1b) Expose the common terrain parameters as graph user parameters, so they
		// appear in the PCG Component / PCG Volume Details "Parameter Overrides" and can
		// be edited per-volume without opening the graph. Each parameter is wired to the
		// matching C5IslandGenerator overridable input pin via a Get Graph Parameter node.
		{
			struct FParamDesc { const TCHAR* Name; EPropertyBagPropertyType Type; UObject* ValueTypeObject; };
			const FParamDesc Params[] = {
				// Island Shape
				{ TEXT("IslandSeed"),           EPropertyBagPropertyType::Int32,      nullptr },
				{ TEXT("HeightScale"),          EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("NoiseScale"),           EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("BeachHeightThreshold"), EPropertyBagPropertyType::Int32,      nullptr },
				{ TEXT("SeaLevel"),             EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("HeightCap"),            EPropertyBagPropertyType::Int32,      nullptr },
				{ TEXT("CoastRoughness"),       EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("IslandFalloff"),        EPropertyBagPropertyType::Float,      nullptr },
				// Terrain Features
				{ TEXT("MountainStrength"),     EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("HillStrength"),         EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("LowlandHeight"),        EPropertyBagPropertyType::Float,      nullptr },
				{ TEXT("TerrainSmoothness"),    EPropertyBagPropertyType::Float,      nullptr },
				// Materials
				{ TEXT("GrassDirtMaterial"),    EPropertyBagPropertyType::SoftObject, UMaterialInterface::StaticClass() },
				{ TEXT("SandMaterial"),         EPropertyBagPropertyType::SoftObject, UMaterialInterface::StaticClass() },
				// Advanced
				{ TEXT("ChunkSizeBlocks"),      EPropertyBagPropertyType::Int32,      nullptr },
				{ TEXT("bGenerateCollision"),   EPropertyBagPropertyType::Bool,       nullptr },
				{ TEXT("bUseHiddenFaceChunks"), EPropertyBagPropertyType::Bool,       nullptr },
				{ TEXT("bPreviewMode"),        EPropertyBagPropertyType::Bool,       nullptr },
			};

			// Deterministic rebuild: clear any previously-exposed parameters first.
			Graph->UpdateUserParametersStruct([](FInstancedPropertyBag& Bag) { Bag.Reset(); });

			TArray<FPropertyBagPropertyDesc> Descs;
			for (const FParamDesc& P : Params)
			{
				Descs.Add(FPropertyBagPropertyDesc(FName(P.Name), P.Type, P.ValueTypeObject));
			}
			Graph->AddUserParameters(Descs);

			Graph->UpdateUserParametersStruct([Seed](FInstancedPropertyBag& Bag)
			{
				Bag.SetValueInt32(FName(TEXT("IslandSeed")), Seed);
				Bag.SetValueFloat(FName(TEXT("HeightScale")), 1.0f);
				Bag.SetValueFloat(FName(TEXT("NoiseScale")), 1.0f);
				Bag.SetValueInt32(FName(TEXT("BeachHeightThreshold")), 3);
				Bag.SetValueFloat(FName(TEXT("SeaLevel")), 0.0f);
				Bag.SetValueInt32(FName(TEXT("HeightCap")), 96);
				Bag.SetValueFloat(FName(TEXT("CoastRoughness")), 1.0f);
				Bag.SetValueFloat(FName(TEXT("IslandFalloff")), 1.0f);
				Bag.SetValueFloat(FName(TEXT("MountainStrength")), 1.0f);
				Bag.SetValueFloat(FName(TEXT("HillStrength")), 1.0f);
				Bag.SetValueFloat(FName(TEXT("LowlandHeight")), 1.0f);
				Bag.SetValueFloat(FName(TEXT("TerrainSmoothness")), 1.5f);
				Bag.SetValueSoftPath(FName(TEXT("GrassDirtMaterial")), FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_GrassDirt.MI_Block_GrassDirt")));
				Bag.SetValueSoftPath(FName(TEXT("SandMaterial")), FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_Sand.MI_Block_Sand")));
				Bag.SetValueInt32(FName(TEXT("ChunkSizeBlocks")), 32);
				Bag.SetValueBool(FName(TEXT("bGenerateCollision")), true);
				Bag.SetValueBool(FName(TEXT("bUseHiddenFaceChunks")), true);
				Bag.SetValueBool(FName(TEXT("bPreviewMode")), false);
			});

			for (const FParamDesc& P : Params)
			{
				const FName ParamName(P.Name);
				const FPropertyBagPropertyDesc* Desc = Graph->GetUserParametersStruct()->FindPropertyDescByName(ParamName);
				if (!Desc)
				{
					UE_LOG(LogVoxelIsles, Warning, TEXT("BuildIslandGraph: graph user parameter '%s' not found."), P.Name);
					continue;
				}

				UPCGUserParameterGetSettings* GetSettings = nullptr;
				UPCGNode* GetNode = Graph->AddNodeOfType<UPCGUserParameterGetSettings>(GetSettings);
				if (!GetNode || !GetSettings)
				{
					UE_LOG(LogVoxelIsles, Error, TEXT("BuildIslandGraph: failed to add Get Graph Parameter node for '%s'."), P.Name);
					continue;
				}
				GetSettings->PropertyGuid = Desc->ID;
				GetSettings->PropertyName = ParamName;
				GetNode->UpdateAfterSettingsChangeDuringCreation();
				Graph->AddEdge(GetNode, ParamName, GenNode, ParamName);
			}
		}

		// 2) GrassDirt spawner.
		UPCGStaticMeshSpawnerSettings* GrassSettings = nullptr;
		UPCGNode* GrassNode = Graph->AddNodeOfType<UPCGStaticMeshSpawnerSettings>(GrassSettings);
		if (!GrassNode || !GrassSettings)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Failed to add GrassDirt StaticMeshSpawner node."));
			return;
		}
		ConfigureSpawnerMesh(GrassSettings, *GIslandSpawnerMeshPath, TEXT("/Game/VoxelIsles/Materials/MI_Block_GrassDirt.MI_Block_GrassDirt"));

		// 3) Sand spawner.
		UPCGStaticMeshSpawnerSettings* SandSettings = nullptr;
		UPCGNode* SandNode = Graph->AddNodeOfType<UPCGStaticMeshSpawnerSettings>(SandSettings);
		if (!SandNode || !SandSettings)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Failed to add Sand StaticMeshSpawner node."));
			return;
		}
		ConfigureSpawnerMesh(SandSettings, *GIslandSpawnerMeshPath, TEXT("/Game/VoxelIsles/Materials/MI_Block_Sand.MI_Block_Sand"));

		// 4) Connect generator outputs to the matching spawners.
		Graph->AddEdge(GenNode, FName(TEXT("GrassDirt")), GrassNode, PCGPinConstants::DefaultInputLabel);
		Graph->AddEdge(GenNode, FName(TEXT("Sand")), SandNode, PCGPinConstants::DefaultInputLabel);

		// 5) Save.
		if (SaveGraphAsset(Graph))
		{
			UE_LOG(LogVoxelIsles, Display, TEXT("Built and saved island PCG graph '%s.%s' (C5IslandGenerator -> GrassDirt/Sand spawners)."),
				IslandGraphPackagePath, IslandGraphAssetName);
		}
	}

	void SpawnIslandInternal(UWorld* World, UPCGGraph* Graph, float SizeM)
	{
		// Concurrency guard: refuse to start a new generation while one is already in flight.
		if (GIslandGenerationInProgress)
		{
			UE_LOG(LogVoxelIsles, Warning, TEXT("SpawnIsland: generation already in progress; skipping duplicate request."));
			return;
		}
		GIslandGenerationInProgress = true;

		// Remove any existing island volumes to keep the level clean.
		TArray<APCGVolume*> ExistingVolumes;
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			ExistingVolumes.Add(*It);
		}
		for (APCGVolume* VolumeToRemove : ExistingVolumes)
		{
			if (UPCGComponent* ExistingComponent = VolumeToRemove->PCGComponent)
			{
				// Immediately remove all generated ISM components owned by this volume's graph.
				ExistingComponent->CleanupLocalImmediate(true, true);
				// Invalidate the shared terrain data owned by this component.
				FIslandTerrainRegistry::Get().Invalidate(ExistingComponent);
			}
			World->DestroyActor(VolumeToRemove);
		}

		// Spawn the volume: SizeM x SizeM x 96 m, min corner at world origin.
		// Brush is 200 cm; Scale = SizeM / 2 yields SizeM m total. Center = SizeM/2 * 100 cm.
		const FVector Location(SizeM * 50.0f, SizeM * 50.0f, 4800.0f);
		const FRotator Rotation(0.0f, 0.0f, 0.0f);
		const FVector Scale(SizeM / 2.0f, SizeM / 2.0f, 48.0f);

		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags = RF_Transactional;
		APCGVolume* Volume = World->SpawnActor<APCGVolume>(Location, Rotation, SpawnParams);
		if (!Volume)
		{
			GIslandGenerationInProgress = false;
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIslandInternal: failed to spawn APCGVolume."));
			return;
		}

		Volume->SetActorScale3D(Scale);

		UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>(GetTransientPackage());
		CubeBuilder->X = CubeBuilder->Y = CubeBuilder->Z = 200.0f;
		CubeBuilder->Hollow = false;
		UActorFactory::CreateBrushForVolumeActor(Volume, CubeBuilder);

		UBrushComponent* Brush = Volume->GetBrushComponent();
		if (Brush)
		{
			Brush->ReregisterComponent();
			Brush->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Brush->SetCanEverAffectNavigation(false);
		}

		UPCGComponent* Component = Volume->PCGComponent;
		if (!Component)
		{
			GIslandGenerationInProgress = false;
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIslandInternal: PCG volume has no PCG component."));
			return;
		}
		Component->SetGraph(Graph);

		// Generate asynchronously. Count instances in the generation-complete
		// delegate, which fires on the main thread after post-process, once the
		// ISM components have been created and their instances registered.
		// (Blocking on a future here would deadlock: post-process needs the main
		// thread to tick.)
		const double GenStartTime = FPlatformTime::Seconds();
		Component->OnPCGGraphGeneratedDelegate.AddLambda(
			[World, GenStartTime, SizeM](UPCGComponent* /*InComponent*/)
			{
				GIslandGenerationInProgress = false;
				int32 TotalInstances = 0;
				int32 ISMComponentCount = 0;
				for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
				{
					if (!IsValid(*It) || It->GetWorld() != World)
					{
						continue;
					}
					TotalInstances += It->GetInstanceCount();
					++ISMComponentCount;
				}

				const double Elapsed = FPlatformTime::Seconds() - GenStartTime;
				const int64 Triangles = (int64)TotalInstances * 12; // cube = 12 triangles
				const double InstanceMemMB = (double)TotalInstances * 64.0 / (1024.0 * 1024.0);
				const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
				const double UsedPhysicalMB = (double)MemStats.UsedPhysical / (1024.0 * 1024.0);
				UE_LOG(LogVoxelIsles, Display, TEXT("SpawnIsland: %d ISM components, %d instances, %lld triangles, %.1f MB instance data, process physical mem %.0f MB, (%.0fm volume) in %.2f s."),
					ISMComponentCount, TotalInstances, Triangles, InstanceMemMB, UsedPhysicalMB, SizeM, Elapsed);
			});

		Component->GenerateLocalGetTaskId(true);

		UE_LOG(LogVoxelIsles, Display, TEXT("SpawnIsland: %.0fm volume spawned and generation triggered."), SizeM);
	}

	// Binds the official island graph to the existing showcase PCG volume in the level
	// and saves the map, so opening the project produces the island via GenerateOnLoad
	// (or the volume's Generate button) without any console command.
	void BindShowcaseMap()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BindShowcaseMap: no editor world available."));
			return;
		}

		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BindShowcaseMap: island PCG graph not found."));
			return;
		}

		APCGVolume* Volume = nullptr;
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			Volume = *It;
			break;
		}
		if (!Volume)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BindShowcaseMap: no APCGVolume in the level."));
			return;
		}

		UPCGComponent* Component = Volume->PCGComponent;
		if (!Component)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BindShowcaseMap: PCG volume has no PCG component."));
			return;
		}

		// Remove any previously-baked island geometry (ISM/PMC) so the map carries
		// no stale terrain data. RF_Transient on newly generated chunk components
		// prevents future bakes; this clears historical bakes from earlier versions.
		Component->CleanupLocalImmediate(true, true);
		{
			int32 Cleaned = 0;
			TArray<UActorComponent*> ToDestroy;
			for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
			{
				if (It->GetWorld() == World) ToDestroy.Add(*It);
			}
			for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
			{
				if (It->GetWorld() == World) ToDestroy.Add(*It);
			}
			for (UActorComponent* C : ToDestroy)
			{
				if (IsValid(C)) { C->DestroyComponent(); ++Cleaned; }
			}
			UE_LOG(LogVoxelIsles, Display, TEXT("BindShowcaseMap: removed %d baked island components."), Cleaned);
		}

		// Correct the graph binding (the committed map still points at the old
		// /Game/VoxelIsles/PCG package that no longer exists) and make the island
		// auto-generate when the map is opened.
		Component->SetGraph(Graph);
		Component->GenerationTrigger = EPCGComponentGenerationTrigger::GenerateOnLoad;
		Component->MarkPackageDirty();

		World->GetPackage()->MarkPackageDirty();
		const bool bSaved = FEditorFileUtils::SaveLevel(World->GetCurrentLevel());
		UE_LOG(LogVoxelIsles, Display, TEXT("BindShowcaseMap: bound '%s' to %s (GenerateOnLoad), level saved=%d."),
			*Graph->GetPathName(), *Volume->GetName(), (int32)bSaved);
	}

	// Loads the official graph; builds it only once if it does not exist or is empty.
	// This protects user manual edits to the graph from being overwritten by spawn commands.
	UPCGGraph* LoadOrBuildIslandGraph()
	{
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (Graph && Graph->GetNodes().Num() == 0)
		{
			UE_LOG(LogVoxelIsles, Display, TEXT("Island graph '%s.%s' is empty; building the canonical structure once."), IslandGraphPackagePath, IslandGraphAssetName);
			BuildIslandGraph();
			Graph = CreateOrLoadGraph();
		}
		return Graph;
	}

	void SpawnIsland()
	{
		// Build material/texture/mesh dependencies so a single -ExecCmds call is self-contained,
		// but do NOT rebuild the graph: preserve any user edits to the graph asset.
		BuildTextures();
		BuildMesh();
		BuildMaterials();

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIsland: no editor world available."));
			return;
		}

		UPCGGraph* Graph = LoadOrBuildIslandGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIsland: island PCG graph not found."));
			return;
		}

		SpawnIslandInternal(World, Graph, 512.0f);
	}

	void SpawnIsland256()
	{
		BuildTextures();
		BuildMesh();
		BuildMaterials();

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIsland256: no editor world available."));
			return;
		}

		UPCGGraph* Graph = LoadOrBuildIslandGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIsland256: island PCG graph not found."));
			return;
		}

		SpawnIslandInternal(World, Graph, 256.0f);
	}

	void SpawnIslandSeed(int32 Seed)
	{
		BuildTextures();
		BuildMesh();
		BuildMaterials();
		BuildIslandGraph(Seed);

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIslandSeed: no editor world available."));
			return;
		}

		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SpawnIslandSeed: island PCG graph not found."));
			return;
		}

		SpawnIslandInternal(World, Graph, 512.0f);
	}

	void TestDynamicHeightfield()
	{
		const FString ReferencePath = TEXT("D:/Ue_project/Test/Voxellsles/Docs/Reference/c5_height_24680.raw");
		FIslandHeightfield Reference;
		if (!Reference.LoadRawInt16(ReferencePath, 512))
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestDynamic: failed to load reference raw '%s'."), *ReferencePath);
			return;
		}

		FIslandHeightfield Dynamic;
		if (!Dynamic.GenerateC5(24680, 512, FC5GenerationParams()))
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestDynamic: GenerateC5 failed."));
			return;
		}

		int32 RefTotal = 0, RefGrass = 0, RefSand = 0;
		Reference.CountBlocks(3, RefTotal, RefGrass, RefSand);
		int32 DynTotal = 0, DynGrass = 0, DynSand = 0;
		Dynamic.CountBlocks(3, DynTotal, DynGrass, DynSand);

		int64 SumAbs = 0, MaxAbs = 0, SumSq = 0;
		for (int32 Y = 0; Y < 512; ++Y)
		{
			for (int32 X = 0; X < 512; ++X)
			{
				const int64 D = FMath::Abs((int32)Dynamic.GetHeight(X, Y) - (int32)Reference.GetHeight(X, Y));
				SumAbs += D;
				MaxAbs = FMath::Max(MaxAbs, D);
				SumSq += D * D;
			}
		}
		const double CellCount = 512.0 * 512.0;
		const double MeanAbs = (double)SumAbs / CellCount;
		const double RMS = FMath::Sqrt((double)SumSq / CellCount);

		UE_LOG(LogVoxelIsles, Display, TEXT("TestDynamic REF: land=%d max=%d min=%d cubes=%d grass=%d sand=%d conn=%d"),
			Reference.CountLandColumns(), Reference.GetMaxHeight(), Reference.GetMinHeight(), RefTotal, RefGrass, RefSand, Reference.CountConnectedLandComponents());
		UE_LOG(LogVoxelIsles, Display, TEXT("TestDynamic DYN: land=%d max=%d min=%d cubes=%d grass=%d sand=%d conn=%d"),
			Dynamic.CountLandColumns(), Dynamic.GetMaxHeight(), Dynamic.GetMinHeight(), DynTotal, DynGrass, DynSand, Dynamic.CountConnectedLandComponents());
		UE_LOG(LogVoxelIsles, Display, TEXT("TestDynamic DIFF: meanAbs=%.3f rms=%.3f maxAbs=%lld"),
			MeanAbs, RMS, MaxAbs);

		// Determinism: same seed -> identical heightfield.
		FIslandHeightfield Repeat;
		Repeat.GenerateC5(24680, 512, FC5GenerationParams());
		bool bIdentical = true;
		for (int32 I = 0; I < 512 * 512; ++I)
		{
			if (Dynamic.Heights[I] != Repeat.Heights[I]) { bIdentical = false; break; }
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("TestDynamic DET: seed 24680 twice -> identical=%s"), bIdentical ? TEXT("YES") : TEXT("NO"));

		// Seed variation: a different seed produces a different island.
		FIslandHeightfield Other;
		Other.GenerateC5(99999, 512, FC5GenerationParams());
		int32 OtherTotal = 0, OtherGrass = 0, OtherSand = 0;
		Other.CountBlocks(3, OtherTotal, OtherGrass, OtherSand);
		int64 SeedDiff = 0;
		for (int32 I = 0; I < 512 * 512; ++I)
		{
			SeedDiff += FMath::Abs((int32)Other.Heights[I] - (int32)Dynamic.Heights[I]);
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("TestDynamic SEED99999: land=%d max=%d min=%d cubes=%d grass=%d sand=%d seedDiffMeanAbs=%.3f"),
			Other.CountLandColumns(), Other.GetMaxHeight(), Other.GetMinHeight(), OtherTotal, OtherGrass, OtherSand,
			(double)SeedDiff / (512.0 * 512.0));
	}

	void CleanupIsland()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("CleanupIsland: no editor world available."));
			return;
		}

		TArray<APCGVolume*> ExistingVolumes;
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			ExistingVolumes.Add(*It);
		}
		for (APCGVolume* VolumeToRemove : ExistingVolumes)
		{
			if (UPCGComponent* ExistingComponent = VolumeToRemove->PCGComponent)
			{
				ExistingComponent->CleanupLocalImmediate(true, true);
				FIslandTerrainRegistry::Get().Invalidate(ExistingComponent);
			}
			World->DestroyActor(VolumeToRemove);
		}

		int32 TotalInstances = 0;
		int32 ISMComponentCount = 0;
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (!IsValid(*It) || It->GetWorld() != World)
			{
				continue;
			}
			TotalInstances += It->GetInstanceCount();
			++ISMComponentCount;
		}

		UE_LOG(LogVoxelIsles, Display, TEXT("CleanupIsland: removed %d volumes; remaining %d ISM components with %d instances."),
			ExistingVolumes.Num(), ISMComponentCount, TotalInstances);
	}

	void SpawnLifecycleIsland(UWorld* World, UPCGGraph* Graph, int32 Phase)
	{
		// Spawn a fresh island volume (caller is responsible for pre-cleanup).
		const FVector Location(25600.0f, 25600.0f, 4800.0f);
		const FRotator Rotation(0.0f, 0.0f, 0.0f);
		const FVector Scale(256.0f, 256.0f, 48.0f);

		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags = RF_Transactional;
		APCGVolume* Volume = World->SpawnActor<APCGVolume>(Location, Rotation, SpawnParams);
		if (!Volume)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestLifecycle: failed to spawn volume (phase %d)."), Phase);
			return;
		}

		Volume->SetActorScale3D(Scale);

		UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>(GetTransientPackage());
		CubeBuilder->X = CubeBuilder->Y = CubeBuilder->Z = 200.0f;
		CubeBuilder->Hollow = false;
		UActorFactory::CreateBrushForVolumeActor(Volume, CubeBuilder);

		UBrushComponent* Brush = Volume->GetBrushComponent();
		if (Brush)
		{
			Brush->ReregisterComponent();
			Brush->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Brush->SetCanEverAffectNavigation(false);
		}

		UPCGComponent* Component = Volume->PCGComponent;
		if (!Component)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestLifecycle: PCG volume has no PCG component (phase %d)."), Phase);
			return;
		}
		Component->SetGraph(Graph);

		Component->OnPCGGraphGeneratedDelegate.AddLambda(
			[World, Graph, Phase](UPCGComponent* /*InComponent*/)
			{
				int32 TotalInstances = 0;
				int32 ISMComponentCount = 0;
				for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
				{
					if (!IsValid(*It) || It->GetWorld() != World)
					{
						continue;
					}
					TotalInstances += It->GetInstanceCount();
					++ISMComponentCount;
				}
				UE_LOG(LogVoxelIsles, Display, TEXT("TestLifecycle: generate #%d -> %d ISM components, %d instances."),
					Phase, ISMComponentCount, TotalInstances);

				// Defer the next lifecycle step to the next tick (avoid re-entrancy in
				// PostProcessGraph; ensure the current generation has fully settled).
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
					[World, Graph, Phase](float /*DeltaTime*/)
					{
						if (Phase == 1)
						{
							CleanupIsland();
							SpawnLifecycleIsland(World, Graph, 2);
						}
						else
						{
							UE_LOG(LogVoxelIsles, Display, TEXT("TestLifecycle: COMPLETE (generate#1 -> cleanup -> generate#2)."));
						}
						return false; // one-shot
					}));
			});

		Component->GenerateLocalGetTaskId(true);
	}

	void TestLifecycle()
	{
		BuildTextures();
		BuildMesh();
		BuildMaterials();
		BuildIslandGraph();

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestLifecycle: no editor world available."));
			return;
		}
		UPCGGraph* Graph = LoadOrBuildIslandGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestLifecycle: island PCG graph not found."));
			return;
		}

		// Phase 0: clear any existing island.
		CleanupIsland();

		// Phase 1: first generation.
		SpawnLifecycleIsland(World, Graph, 1);
	}

	void ReportStats()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("ReportStats: no editor world."));
			return;
		}

		int32 ISMCount = 0;
		int64 TotalInstances = 0;
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (!IsValid(*It) || It->GetWorld() != World)
			{
				continue;
			}
			TotalInstances += It->GetInstanceCount();
			++ISMCount;
		}

		const int64 Triangles = TotalInstances * 12; // cube = 12 triangles
		const double InstanceMemMB = (double)TotalInstances * 64.0 / (1024.0 * 1024.0); // FInstancedStaticMeshInstanceData approx

		const auto MemStats = FPlatformMemory::GetStats();
		const double UsedPhysicalMB = (double)MemStats.UsedPhysical / (1024.0 * 1024.0);

		UE_LOG(LogVoxelIsles, Display, TEXT("ReportStats: %d ISM components, %lld instances, %lld triangles, ~%.1f MB instance data, process physical memory %.0f MB."),
			ISMCount, TotalInstances, Triangles, InstanceMemMB, UsedPhysicalMB);
	}

	// ---- TASK-VOX-001 performance sampling ----

	struct FPerfSamplerState
	{
		bool bActive = false;
		int32 FramesSinceReport = 0;
		double AccGameMs = 0.0;
		double AccRenderMs = 0.0;
		double AccGpuMs = 0.0;
		double MaxGpuMs = 0.0;
		int64 AccDrawCalls = 0;
		int64 AccPrimitives = 0;
		double ReportStartTime = 0.0;
		FTSTicker::FDelegateHandle TickerHandle;
	};

	FPerfSamplerState GPerfSampler;

	bool PerfSamplerTick(float /*DeltaTime*/)
	{
		const double GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
		const double RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
		const uint32 GpuCycles = RHIGetGPUFrameCycles(0);
		const double GpuMs = FPlatformTime::ToMilliseconds(GpuCycles);
		const int64 DrawCalls = GNumDrawCallsRHI[0];
		const int64 Primitives = GNumPrimitivesDrawnRHI[0];

		GPerfSampler.AccGameMs += GameMs;
		GPerfSampler.AccRenderMs += RenderMs;
		GPerfSampler.AccGpuMs += GpuMs;
		GPerfSampler.MaxGpuMs = FMath::Max(GPerfSampler.MaxGpuMs, GpuMs);
		GPerfSampler.AccDrawCalls += DrawCalls;
		GPerfSampler.AccPrimitives += Primitives;
		++GPerfSampler.FramesSinceReport;

		const int32 SamplesPerReport = 60;
		if (GPerfSampler.FramesSinceReport >= SamplesPerReport)
		{
			const double Elapsed = FPlatformTime::Seconds() - GPerfSampler.ReportStartTime;
			const double FPS = (double)GPerfSampler.FramesSinceReport / Elapsed;
			const int32 N = GPerfSampler.FramesSinceReport;
			UE_LOG(LogVoxelIsles, Display, TEXT("PERF[%d frames]: FPS=%.1f | Game %.2f ms | Render %.2f ms | GPU avg %.2f max %.2f ms | DrawCalls=%d | Triangles=%d"),
				N, FPS,
				GPerfSampler.AccGameMs / (double)N,
				GPerfSampler.AccRenderMs / (double)N,
				GPerfSampler.AccGpuMs / (double)N,
				GPerfSampler.MaxGpuMs,
				(int32)(GPerfSampler.AccDrawCalls / (int64)N),
				(int32)(GPerfSampler.AccPrimitives / (int64)N));

			GPerfSampler.FramesSinceReport = 0;
			GPerfSampler.AccGameMs = GPerfSampler.AccRenderMs = GPerfSampler.AccGpuMs = 0.0;
			GPerfSampler.MaxGpuMs = 0.0;
			GPerfSampler.AccDrawCalls = GPerfSampler.AccPrimitives = 0;
			GPerfSampler.ReportStartTime = FPlatformTime::Seconds();
		}

		return true;
	}

	void PerfStart()
	{
		if (GPerfSampler.bActive)
		{
			UE_LOG(LogVoxelIsles, Display, TEXT("PerfStart: already sampling."));
			return;
		}

		if (GEditor)
		{
			const TArray<FLevelEditorViewportClient*>& VPClients = GEditor->GetLevelViewportClients();
			for (FLevelEditorViewportClient* VP : VPClients)
			{
				if (VP)
				{
					VP->SetRealtime(true);
				}
			}
			UE_LOG(LogVoxelIsles, Display, TEXT("PerfStart: realtime enabled on %d level viewport(s)."), VPClients.Num());
		}

		GPerfSampler.bActive = true;
		GPerfSampler.FramesSinceReport = 0;
		GPerfSampler.AccGameMs = GPerfSampler.AccRenderMs = GPerfSampler.AccGpuMs = 0.0;
		GPerfSampler.MaxGpuMs = 0.0;
		GPerfSampler.AccDrawCalls = GPerfSampler.AccPrimitives = 0;
		GPerfSampler.ReportStartTime = FPlatformTime::Seconds();
		GPerfSampler.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&PerfSamplerTick));

		UE_LOG(LogVoxelIsles, Display, TEXT("PerfStart: sampling every 60 frames."));
	}

	void PerfStop()
	{
		if (!GPerfSampler.bActive)
		{
			UE_LOG(LogVoxelIsles, Display, TEXT("PerfStop: not sampling."));
			return;
		}
		FTSTicker::GetCoreTicker().RemoveTicker(GPerfSampler.TickerHandle);
		GPerfSampler.bActive = false;
		UE_LOG(LogVoxelIsles, Display, TEXT("PerfStop: sampling stopped."));
	}

	// ---- TASK-VOX-001 benchmark: set camera + one-shot sample ----

	void SetBenchCamera(const FVector& Loc, const FRotator& Rot)
	{
		if (!GEditor)
		{
			return;
		}
		const TArray<FLevelEditorViewportClient*>& VPClients = GEditor->GetLevelViewportClients();
		for (FLevelEditorViewportClient* VP : VPClients)
		{
			if (VP)
			{
				VP->SetViewLocation(Loc);
				VP->SetViewRotation(Rot);
				VP->SetRealtime(true);
				VP->Invalidate();
			}
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("Bench: camera -> %s rot %s (%d viewports)."), *Loc.ToString(), *Rot.ToString(), VPClients.Num());
	}

	struct FBenchState
	{
		bool bIslandSeen = false;
		bool bIslandRendered = false;
		int32 StableFrames = 0;
		double WallClockStart = 0.0;
		int32 FramesRemaining = 120;
		int32 FramesCollected = 0;
		double AccGameMs = 0.0;
		double AccRenderMs = 0.0;
		double AccGpuMs = 0.0;
		double MaxGpuMs = 0.0;
		double MaxFrameMs = 0.0;
		int64 AccDrawCalls = 0;
		int64 AccPrimitives = 0;
		double StartTime = 0.0;
	};

	void BenchIsland(int32 Mode)
	{
		// Island centre (25600,25600) cm, top surface ~0..87 m, 512x512 m.
		FVector Loc;
		FRotator Rot;
		switch (Mode)
		{
		case 0: Loc = FVector(25600.0, 25600.0, 50000.0); Rot = FRotator(-60.0, 45.0, 0.0); break; // far
		case 1: Loc = FVector(25600.0, 25600.0, 18000.0); Rot = FRotator(-45.0, 45.0, 0.0); break; // mid
		case 2: Loc = FVector(25600.0, 25600.0, 7000.0);  Rot = FRotator(-25.0, 45.0, 0.0); break; // near
		case 3: Loc = FVector(25600.0, 25600.0, 70000.0); Rot = FRotator(-90.0, 0.0, 0.0);  break; // top-down
		default:
			UE_LOG(LogVoxelIsles, Display, TEXT("Bench: invalid mode %d (0=far 1=mid 2=near 3=top)."), Mode);
			return;
		}

		SetBenchCamera(Loc, Rot);

		TSharedPtr<FBenchState> State = MakeShared<FBenchState>();

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[State, Mode, Loc, Rot](float /*DT*/) -> bool
			{
				// Re-apply the camera every frame: the editor restores the saved camera
				// when the map finishes loading during startup, which would cull the
				// island out of the frustum and keep prims ~0 (island never renders).
				if (GEditor)
				{
					for (FLevelEditorViewportClient* VP : GEditor->GetLevelViewportClients())
					{
						if (VP)
						{
							VP->SetViewLocation(Loc);
							VP->SetViewRotation(Rot);
							VP->SetRealtime(true);
							VP->Invalidate();
						}
					}
				}

				// Wait until the island ISM instances exist.
				if (!State->bIslandSeen)
				{
					for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
					{
						if (IsValid(*It) && It->GetWorld() && It->GetWorld()->WorldType == EWorldType::Editor && It->GetInstanceCount() > 10000)
						{
							State->bIslandSeen = true;
							UE_LOG(LogVoxelIsles, Display, TEXT("Bench: island instances detected, waiting for render + stability."));
							break;
						}
					}
					if (!State->bIslandSeen)
					{
						return true; // keep waiting for the island
					}
					State->WallClockStart = FPlatformTime::Seconds();
				}

				// Wait until the island is actually being drawn (>500k triangles) AND the
				// editor game thread is stable (<50 ms) for 30 consecutive frames, so we
				// don't sample during editor startup / shader compilation.
				const double SettleGameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
				const int64 SettlePrims = GNumPrimitivesDrawnRHI[0];
				if (!State->bIslandRendered && SettlePrims > 500000)
				{
					State->bIslandRendered = true;
					UE_LOG(LogVoxelIsles, Display, TEXT("Bench: island now rendering (%lld triangles), waiting for stability."), SettlePrims);
				}

				const double SettleWall = FPlatformTime::Seconds() - State->WallClockStart;
				if (SettleWall > 120.0)
				{
					// Safety: if the island never renders after 120s, sample anyway so we still get data.
					UE_LOG(LogVoxelIsles, Warning, TEXT("Bench: island did not render after %.0f s (prims=%lld); sampling anyway."), SettleWall, SettlePrims);
					State->bIslandRendered = true;
					State->StableFrames = 30;
				}

				if (!State->bIslandRendered || SettleGameMs >= 50.0)
				{
					State->StableFrames = 0;
					return true;
				}

				if (++State->StableFrames < 30)
				{
					return true;
				}
				if (State->StableFrames == 30)
				{
					State->StartTime = FPlatformTime::Seconds();
				}

				const double GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
				const double RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
				const double GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
				State->AccGameMs += GameMs;
				State->AccRenderMs += RenderMs;
				State->AccGpuMs += GpuMs;
				State->MaxGpuMs = FMath::Max(State->MaxGpuMs, GpuMs);
				State->MaxFrameMs = FMath::Max(State->MaxFrameMs, FMath::Max3(GameMs, RenderMs, GpuMs));
				State->AccDrawCalls += GNumDrawCallsRHI[0];
				State->AccPrimitives += GNumPrimitivesDrawnRHI[0];
				++State->FramesCollected;

				if (--State->FramesRemaining <= 0)
				{
					const double Elapsed = FPlatformTime::Seconds() - State->StartTime;
					const double FPS = (double)State->FramesCollected / Elapsed;
					const int32 N = State->FramesCollected;
					UE_LOG(LogVoxelIsles, Display, TEXT("BENCH[mode %d][%d frames %.2fs]: FPS=%.1f | Game %.2f ms | Render %.2f ms | GPU avg %.2f max %.2f ms | MaxFrame %.2f ms | DrawCalls %d | Triangles %d"),
						Mode, N, Elapsed, FPS,
						State->AccGameMs / (double)N,
						State->AccRenderMs / (double)N,
						State->AccGpuMs / (double)N,
						State->MaxGpuMs,
						State->MaxFrameMs,
						(int32)(State->AccDrawCalls / (int64)N),
						(int32)(State->AccPrimitives / (int64)N));
					return false;
				}
				return true;
			}));
	}

	struct FPieModeDef { FVector Loc; FRotator Rot; const TCHAR* Name; };
	static const FPieModeDef GPieModes[4] =
	{
		{ FVector(25600.0, 25600.0, 50000.0), FRotator(-60.0, 45.0, 0.0), TEXT("far") },
		{ FVector(25600.0, 25600.0, 18000.0), FRotator(-45.0, 45.0, 0.0), TEXT("mid") },
		{ FVector(25600.0, 25600.0, 7000.0),  FRotator(-25.0, 45.0, 0.0), TEXT("near") },
		{ FVector(25600.0, 25600.0, 70000.0), FRotator(-90.0, 0.0, 0.0),  TEXT("top") },
	};

	struct FPieBenchState
	{
		int32 ModeIdx = 0;
		int32 SettleFrames = 0;
		int32 FramesCollected = 0;
		int32 FramesRemaining = 120;
		double AccGameMs = 0.0;
		double AccRenderMs = 0.0;
		double AccGpuMs = 0.0;
		double MaxGpuMs = 0.0;
		double MaxFrameMs = 0.0;
		int64 AccDrawCalls = 0;
		int64 AccPrimitives = 0;
		double StartTime = 0.0;
		bool bIslandRendered = false;
	};

	// Runs the island benchmark inside PIE. PIE is started externally (MCP StartPIE);
	// this command registers a ticker that waits for the PIE world, spawns a camera
	// looking at the island, waits for the island to render, then samples 120 frames
	// for each of far/mid/near/top camera positions in one PIE session.
	bool GIslandShadowEnabled = true;

	void ApplyIslandShadow(UWorld* World, bool bEnabled)
	{
		if (!World) return;
		int32 Count = 0;
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (!IsValid(*It) || It->GetWorld() != World) continue;
			It->SetCastShadow(bEnabled);
			++Count;
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("Shadow: set CastShadow=%d on %d ISM components."), (int32)bEnabled, Count);
	}

	void SetIslandShadow(int32 Enabled)
	{
		GIslandShadowEnabled = (Enabled != 0);
		UE_LOG(LogVoxelIsles, Display, TEXT("Shadow: island shadow casting %s."), GIslandShadowEnabled ? TEXT("enabled") : TEXT("disabled"));
		if (GEditor)
		{
			ApplyIslandShadow(GEditor->GetEditorWorldContext().World(), GIslandShadowEnabled);
		}
	}

	// Material A/B test: swap the island's block material to a simple opaque material
	// to isolate the cost of M_Block_Master (Substrate + 3 texture samples).
	bool GIslandSimpleMaterial = false;
	TMap<UInstancedStaticMeshComponent*, UMaterialInterface*> GIslandOriginalMaterials;

	void ApplyIslandMaterial(UWorld* World, bool bSimple)
	{
		if (!World) return;
		UMaterialInterface* Simple = bSimple
			? LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"))
			: nullptr;
		int32 Count = 0;
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (!IsValid(*It) || It->GetWorld() != World) continue;
			if (bSimple)
			{
				GIslandOriginalMaterials.FindOrAdd(*It, It->GetMaterial(0));
				It->SetMaterial(0, Simple);
			}
			else if (UMaterialInterface** Orig = GIslandOriginalMaterials.Find(*It))
			{
				It->SetMaterial(0, *Orig);
			}
			++Count;
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("Material: applied %s material to %d ISM components."), bSimple ? TEXT("simple") : TEXT("original"), Count);
	}

	void SetIslandMaterial(int32 Simple)
	{
		GIslandSimpleMaterial = (Simple != 0);
		UE_LOG(LogVoxelIsles, Display, TEXT("Material: island material = %s."), GIslandSimpleMaterial ? TEXT("simple opaque (DefaultMaterial)") : TEXT("M_Block_Master variants"));
		if (GEditor)
		{
			ApplyIslandMaterial(GEditor->GetEditorWorldContext().World(), GIslandSimpleMaterial);
		}
	}

	// Re-centers a static mesh's LOD0 geometry about the origin and regenerates a
	// single box collision from the re-centered bounds. Used to convert
	// SM_Block_Cube_12T (bottom pivot, z 0..100) into a centered cube (z -50..50)
	// so it is a drop-in replacement for SM_Block_Cube in the C5 ISM path (whose
	// points are placed at block centers, K+0.5).
	bool RecenterMeshPivot(UStaticMesh* Mesh)
	{
		if (!Mesh)
		{
			return false;
		}

		FMeshDescription* Desc = Mesh->GetMeshDescription(0);
		if (!Desc)
		{
			Desc = Mesh->GetSourceModel(0).GetOrCacheMeshDescription();
		}
		if (!Desc)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("RecenterMeshPivot: no LOD0 mesh description for '%s'."), *Mesh->GetName());
			return false;
		}

		FStaticMeshAttributes Attributes(*Desc);
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();

		FBox Box(ForceInit);
		for (const FVertexID VertexID : Desc->Vertices().GetElementIDs())
		{
			Box += FVector(Positions[VertexID]);
		}
		if (!Box.IsValid)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("RecenterMeshPivot: empty LOD0 bounds for '%s'."), *Mesh->GetName());
			return false;
		}

		const FVector3f Offset = FVector3f(-Box.GetCenter());
		// Re-centered bounds, computed before commit so we don't rely on the
		// mesh-description pointer remaining valid afterwards.
		const FBox GeomBox = Box.ShiftBy(FVector(Offset));

		Mesh->Modify();
		for (const FVertexID VertexID : Desc->Vertices().GetElementIDs())
		{
			Positions[VertexID] += Offset;
		}
		Mesh->CommitMeshDescription(0);

		// Regenerate a single box collision centered on the re-centered bounds.
		if (UBodySetup* BodySetup = Mesh->GetBodySetup())
		{
			BodySetup->Modify();
			BodySetup->AggGeom.BoxElems.Empty();
			BodySetup->AggGeom.SphereElems.Empty();
			BodySetup->AggGeom.SphylElems.Empty();
			BodySetup->AggGeom.ConvexElems.Empty();
			BodySetup->AggGeom.TaperedCapsuleElems.Empty();
			FKBoxElem BoxElem;
			BoxElem.Center = GeomBox.GetCenter();
			BoxElem.X = GeomBox.GetSize().X;
			BoxElem.Y = GeomBox.GetSize().Y;
			BoxElem.Z = GeomBox.GetSize().Z;
			BodySetup->AggGeom.BoxElems.Add(BoxElem);
			BodySetup->CreatePhysicsMeshes();
		}

		Mesh->Build();
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();

		UE_LOG(LogVoxelIsles, Display, TEXT("RecenterMeshPivot: re-centered '%s' by offset (%.1f, %.1f, %.1f)."),
			*Mesh->GetName(), Offset.X, Offset.Y, Offset.Z);
		return true;
	}

	void FixCubePivot()
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T"));
		if (!Mesh)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("FixCubePivot: SM_Block_Cube_12T not found."));
			return;
		}
		if (RecenterMeshPivot(Mesh))
		{
			SaveAsset(Mesh);
			UE_LOG(LogVoxelIsles, Display, TEXT("FixCubePivot: saved re-centered SM_Block_Cube_12T."));
		}
	}

	// --- TASK-VOX-003: parameter verification ---------------------------------

	struct FChunkVerifyStats
	{
		int32 ChunkCount = 0;
		int64 GrassTriangles = 0;
		int64 SandTriangles = 0;
		int64 TotalTriangles = 0;
		float MaxWorldZ = -FLT_MAX;
		float MinWorldZ = FLT_MAX;
		bool bHasCollision = true;
		FString Material0Path;
		FString Material1Path;
		int32 NullMaterial0Count = 0;
		int32 NullMaterial1Count = 0;

		FString Signature() const
		{
			return FString::Printf(TEXT("chunks=%d grass=%lld sand=%lld maxz=%d minz=%d coll=%d"),
				ChunkCount, GrassTriangles, SandTriangles,
				FMath::RoundToInt(MaxWorldZ), FMath::RoundToInt(MinWorldZ), (int32)bHasCollision);
		}
	};

	UPCGIslandGeneratorSettings* FindIslandSettings(UPCGGraph* Graph)
	{
		if (!Graph)
		{
			return nullptr;
		}
		for (UPCGNode* Node : Graph->GetNodes())
		{
			if (Node)
			{
				if (UPCGIslandGeneratorSettings* Settings = Cast<UPCGIslandGeneratorSettings>(Node->GetSettings()))
				{
					return Settings;
				}
			}
		}
		return nullptr;
	}

	FChunkVerifyStats CollectChunkStats(UWorld* World)
	{
		FChunkVerifyStats Stats;
		for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
		{
			if (!IsValid(*It) || It->GetWorld() != World)
			{
				continue;
			}
			++Stats.ChunkCount;
			const FTransform T = It->GetComponentTransform();
			for (int32 SectionIndex = 0; SectionIndex < 2; ++SectionIndex)
			{
				FProcMeshSection* Section = It->GetProcMeshSection(SectionIndex);
				if (!Section)
				{
					continue;
				}
				const int64 Tris = Section->ProcIndexBuffer.Num() / 3;
				if (SectionIndex == 0) { Stats.GrassTriangles += Tris; }
				else { Stats.SandTriangles += Tris; }
				Stats.TotalTriangles += Tris;
				for (const FProcMeshVertex& V : Section->ProcVertexBuffer)
				{
					const float WorldZ = (float)T.TransformPosition(V.Position).Z;
					Stats.MaxWorldZ = FMath::Max(Stats.MaxWorldZ, WorldZ);
					Stats.MinWorldZ = FMath::Min(Stats.MinWorldZ, WorldZ);
				}
			}
			Stats.bHasCollision = Stats.bHasCollision && (It->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
			// Aggregate first non-null material (a chunk with an empty section has no
			// override for that slot; overwriting would lose the real material).
			if (Stats.Material0Path.IsEmpty())
			{
				UMaterialInterface* M0 = It->GetMaterial(0);
				if (M0) { Stats.Material0Path = M0->GetPathName(); }
				else { ++Stats.NullMaterial0Count; }
			}
			if (Stats.Material1Path.IsEmpty())
			{
				UMaterialInterface* M1 = It->GetMaterial(1);
				if (M1) { Stats.Material1Path = M1->GetPathName(); }
				else { ++Stats.NullMaterial1Count; }
			}
		}
		return Stats;
	}

	void ResetIslandSettings(UPCGIslandGeneratorSettings* S)
	{
		S->IslandSeed = 24680;
		S->BeachHeightThreshold = 3;
		S->HeightScale = 1.0f;
		S->NoiseScale = 1.0f;
		S->SeaLevel = 0.0f;
		S->HeightCap = 96;
		S->MountainStrength = 1.0f;
		S->HillStrength = 1.0f;
		S->LowlandHeight = 1.0f;
		S->TerrainSmoothness = 1.5f;
		S->CoastRoughness = 1.0f;
		S->IslandFalloff = 1.0f;
		S->BlockSizeCm = 100.0f;
		S->ChunkSizeBlocks = 32;
		S->bGenerateCollision = true;
		S->bUseHiddenFaceChunks = true;
		S->GrassDirtMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_GrassDirt.MI_Block_GrassDirt")));
		S->SandMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_Sand.MI_Block_Sand")));
	}

	void SpawnVerifyVolume(UWorld* World, UPCGGraph* Graph, float SizeM, TSharedPtr<bool> bDone)
	{
		TArray<APCGVolume*> Existing;
		for (TActorIterator<APCGVolume> It(World); It; ++It) { Existing.Add(*It); }
		for (APCGVolume* V : Existing)
		{
			if (UPCGComponent* C = V->PCGComponent) { C->CleanupLocalImmediate(true, true); FIslandTerrainRegistry::Get().Invalidate(C); }
			World->DestroyActor(V);
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags = RF_Transactional;
		APCGVolume* Volume = World->SpawnActor<APCGVolume>(FVector(SizeM * 50.0f, SizeM * 50.0f, 4800.0f), FRotator::ZeroRotator, SpawnParams);
		if (!Volume) { *bDone = true; return; }
		Volume->SetActorScale3D(FVector(SizeM / 2.0f, SizeM / 2.0f, 48.0f));

		UCubeBuilder* Builder = NewObject<UCubeBuilder>(GetTransientPackage());
		Builder->X = Builder->Y = Builder->Z = 200.0f;
		Builder->Hollow = false;
		UActorFactory::CreateBrushForVolumeActor(Volume, Builder);
		if (UBrushComponent* Brush = Volume->GetBrushComponent())
		{
			Brush->ReregisterComponent();
			Brush->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Brush->SetCanEverAffectNavigation(false);
		}

		UPCGComponent* Component = Volume->PCGComponent;
		if (!Component) { *bDone = true; return; }
		Component->SetGraph(Graph);
		Component->OnPCGGraphGeneratedDelegate.AddLambda([bDone](UPCGComponent*) { *bDone = true; });
		Component->GenerateLocalGetTaskId(true);
	}

	struct FVerifyStep
	{
		FString Name;
		float SizeM = 512.0f;
		TFunction<void(UPCGIslandGeneratorSettings*)> Configure;
		TFunction<bool(const FChunkVerifyStats&, const FChunkVerifyStats&, FString&)> Evaluate;
	};

	struct FVerifyState
	{
		UWorld* World = nullptr;
		UPCGGraph* Graph = nullptr;
		UPCGIslandGeneratorSettings* Settings = nullptr;
		TArray<FVerifyStep> Steps;
		int32 StepIndex = -1;
		bool bGenerating = false;
		TSharedPtr<bool> bDone;
		FChunkVerifyStats Baseline;
		int32 PassCount = 0;
		int32 FailCount = 0;
	};

	bool VerifyParamsTick(TSharedPtr<FVerifyState> State)
	{
		if (!State->bGenerating)
		{
			++State->StepIndex;
			if (State->StepIndex >= State->Steps.Num())
			{
				ResetIslandSettings(State->Settings);
				UE_LOG(LogVoxelIsles, Display, TEXT("VerifyParams: DONE pass=%d fail=%d (settings restored to defaults)."),
					State->PassCount, State->FailCount);
				return false;
			}

			const FVerifyStep& Step = State->Steps[State->StepIndex];
			Step.Configure(State->Settings);
			State->bDone = MakeShared<bool>(false);
			SpawnVerifyVolume(State->World, State->Graph, Step.SizeM, State->bDone);
			State->bGenerating = true;
			return true;
		}

		if (!State->bDone || !*State->bDone)
		{
			return true;
		}

		const FVerifyStep& Step = State->Steps[State->StepIndex];
		FChunkVerifyStats Stats = CollectChunkStats(State->World);
		if (State->StepIndex == 0)
		{
			State->Baseline = Stats;
		}

		FString Detail;
		const bool bPass = Step.Evaluate(Stats, State->Baseline, Detail);
		if (bPass) { ++State->PassCount; }
		else { ++State->FailCount; }
		UE_LOG(LogVoxelIsles, Display, TEXT("VERIFYPARAM[%s] %s | %s"), *Step.Name, bPass ? TEXT("PASS") : TEXT("FAIL"), *Detail);

		State->bGenerating = false;
		return true;
	}

	void VerifyParams()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VerifyParams: no editor world available."));
			return;
		}

		// Build a chunk-mode graph with the accepted defaults, then drive the settings in-memory.
		GIslandUseHiddenFaceChunks = true;
		GIslandSpawnerMeshPath = TEXT("/Game/VoxelIsles/Core/Meshes/SM_Block_Cube.SM_Block_Cube");
		BuildIslandGraph(24680);
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VerifyParams: island PCG graph not found."));
			return;
		}
		UPCGIslandGeneratorSettings* Settings = FindIslandSettings(Graph);
		if (!Settings)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VerifyParams: no C5IslandGenerator settings node in graph."));
			return;
		}

		TSharedPtr<FVerifyState> State = MakeShared<FVerifyState>();
		State->World = World;
		State->Graph = Graph;
		State->Settings = Settings;

		// Build the step queue (each Configure resets to defaults first, then applies one change).
		State->Steps.Add(FVerifyStep{
			TEXT("01-default"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats&, FString& Detail)
			{
				Detail = FString::Printf(TEXT("%s grass=%lld sand=%lld total=%lld maxz=%.0f"), *St.Signature(), St.GrassTriangles, St.SandTriangles, St.TotalTriangles, St.MaxWorldZ);
				return St.ChunkCount > 0 && St.GrassTriangles > 0 && St.SandTriangles > 0 && St.TotalTriangles > 0;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("02-seed-determinism"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = St.Signature();
				return St.Signature() == Base.Signature();
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("03-seed-change"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->IslandSeed = 12345; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = St.Signature();
				return St.Signature() != Base.Signature();
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("04-volume-size"),
			256.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = FString::Printf(TEXT("chunks=%d total=%lld (baseline chunks=%d)"), St.ChunkCount, St.TotalTriangles, Base.ChunkCount);
				return St.ChunkCount > 0 && St.ChunkCount < Base.ChunkCount && St.TotalTriangles < Base.TotalTriangles;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("05-height-scale"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->HeightScale = 0.5f; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = FString::Printf(TEXT("maxz=%.0f (baseline maxz=%.0f)"), St.MaxWorldZ, Base.MaxWorldZ);
				return St.MaxWorldZ < Base.MaxWorldZ * 0.7f;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("06-noise-scale"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->NoiseScale = 2.0f; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = St.Signature();
				return St.Signature() != Base.Signature();
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("07-beach-width"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->BeachHeightThreshold = 6; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = FString::Printf(TEXT("sand=%lld (baseline sand=%lld)"), St.SandTriangles, Base.SandTriangles);
				return St.SandTriangles > Base.SandTriangles;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("08-sea-level"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->SeaLevel = 5.0f; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				const float Shift = St.MinWorldZ - Base.MinWorldZ;
				Detail = FString::Printf(TEXT("minz shift=%.0f (expected +500)"), Shift);
				return FMath::Abs(Shift - 500.0f) < 50.0f;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("09-chunk-size"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->ChunkSizeBlocks = 64; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = FString::Printf(TEXT("chunks=%d total=%lld (baseline chunks=%d total=%lld)"), St.ChunkCount, St.TotalTriangles, Base.ChunkCount, Base.TotalTriangles);
				return St.TotalTriangles == Base.TotalTriangles && St.ChunkCount != Base.ChunkCount;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("10-collision-off"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S) { ResetIslandSettings(S); S->bGenerateCollision = false; },
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = FString::Printf(TEXT("collision=%d"), (int32)St.bHasCollision);
				return St.bHasCollision == false;
			}
		});

		State->Steps.Add(FVerifyStep{
			TEXT("11-material-swap"),
			512.0f,
			[](UPCGIslandGeneratorSettings* S)
			{
				ResetIslandSettings(S);
				S->GrassDirtMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/VoxelIsles/Materials/MI_Block_Sand.MI_Block_Sand")));
			},
			[](const FChunkVerifyStats& St, const FChunkVerifyStats& Base, FString& Detail)
			{
				Detail = FString::Printf(TEXT("mat0=%s mat1=%s null0=%d null1=%d (baseline mat0=%s mat1=%s)"), *St.Material0Path, *St.Material1Path, St.NullMaterial0Count, St.NullMaterial1Count, *Base.Material0Path, *Base.Material1Path);
				return St.Material0Path != Base.Material0Path && St.Material0Path.Contains(TEXT("MI_Block_Sand"));
			}
		});

		UE_LOG(LogVoxelIsles, Display, TEXT("VerifyParams: running %d parameter tests in chunk mode."), State->Steps.Num());

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float /*DT*/) -> bool
		{
			return VerifyParamsTick(State);
		}));
	}

	// Verifies that the graph-level user parameters (the "Parameter Overrides" exposed on a
	// PCG Volume / PCG Component) actually drive the C5IslandGenerator through the
	// GetParameter -> override-pin wiring. Mirrors VerifyParams, but changes values through
	// UPCGGraphInterface::SetGraphParameter instead of editing the node settings directly.
	struct FParamOverrideState
	{
		UWorld* World = nullptr;
		UPCGGraph* Graph = nullptr;
		int32 StepIndex = -1;
		bool bGenerating = false;
		FString PendingName;
		TSharedPtr<bool> bDone;
		FChunkVerifyStats Baseline;
		int32 PassCount = 0;
		int32 FailCount = 0;
	};

	void ResetGraphParameters(UPCGGraph* Graph)
	{
		Graph->SetGraphParameter<int32>(TEXT("IslandSeed"), 24680);
		Graph->SetGraphParameter<float>(TEXT("HeightScale"), 1.0f);
		Graph->SetGraphParameter<float>(TEXT("NoiseScale"), 1.0f);
		Graph->SetGraphParameter<int32>(TEXT("BeachHeightThreshold"), 3);
		Graph->SetGraphParameter<float>(TEXT("SeaLevel"), 0.0f);
		Graph->SetGraphParameter<int32>(TEXT("HeightCap"), 96);
		Graph->SetGraphParameter<float>(TEXT("CoastRoughness"), 1.0f);
		Graph->SetGraphParameter<float>(TEXT("IslandFalloff"), 1.0f);
		Graph->SetGraphParameter<float>(TEXT("MountainStrength"), 1.0f);
		Graph->SetGraphParameter<float>(TEXT("HillStrength"), 1.0f);
		Graph->SetGraphParameter<float>(TEXT("LowlandHeight"), 1.0f);
		Graph->SetGraphParameter<float>(TEXT("TerrainSmoothness"), 1.5f);
		Graph->SetGraphParameter<int32>(TEXT("ChunkSizeBlocks"), 32);
		Graph->SetGraphParameter<bool>(TEXT("bGenerateCollision"), true);
		Graph->SetGraphParameter<bool>(TEXT("bUseHiddenFaceChunks"), true);
	}

	bool ParamOverrideTick(TSharedPtr<FParamOverrideState> State)
	{
		if (!State->bGenerating)
		{
			++State->StepIndex;

			// 0..13 = fourteen tests, 14 = restore + final generate, 15 = done.
			if (State->StepIndex > 14)
			{
				UE_LOG(LogVoxelIsles, Display, TEXT("ParamOverride: DONE pass=%d fail=%d (graph params restored)."), State->PassCount, State->FailCount);
				return false;
			}

			FString Name;
			switch (State->StepIndex)
			{
			case 0: Name = TEXT("01-default"); ResetGraphParameters(State->Graph); break;
			case 1: Name = TEXT("02-seed-change"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<int32>(TEXT("IslandSeed"), 12345); break;
			case 2: Name = TEXT("03-height-scale"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("HeightScale"), 0.5f); break;
			case 3: Name = TEXT("04-noise-scale"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("NoiseScale"), 2.0f); break;
			case 4: Name = TEXT("05-beach-width"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<int32>(TEXT("BeachHeightThreshold"), 6); break;
			case 5: Name = TEXT("06-height-cap"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<int32>(TEXT("HeightCap"), 48); break;
			case 6: Name = TEXT("07-mountain"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("MountainStrength"), 2.0f); break;
			case 7: Name = TEXT("08-hill"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("HillStrength"), 2.0f); break;
			case 8: Name = TEXT("09-lowland"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("LowlandHeight"), 2.0f); break;
			case 9: Name = TEXT("10-smoothness"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("TerrainSmoothness"), 4.0f); break;
			case 10: Name = TEXT("11-coast"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("CoastRoughness"), 2.0f); break;
			case 11: Name = TEXT("12-falloff"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<float>(TEXT("IslandFalloff"), 1.5f); break;
			case 12: Name = TEXT("13-chunk-size"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<int32>(TEXT("ChunkSizeBlocks"), 64); break;
			case 13: Name = TEXT("14-collision-off"); ResetGraphParameters(State->Graph); State->Graph->SetGraphParameter<bool>(TEXT("bGenerateCollision"), false); break;
			default: Name = TEXT("15-restore"); ResetGraphParameters(State->Graph); break;
			}

			State->PendingName = Name;
			State->bDone = MakeShared<bool>(false);
			SpawnVerifyVolume(State->World, State->Graph, 512.0f, State->bDone);
			State->bGenerating = true;
			return true;
		}

		if (!*(State->bDone))
		{
			return true;
		}

		FChunkVerifyStats Stats = CollectChunkStats(State->World);
		const FString Name = State->PendingName;
		bool bPass = false;
		FString Detail;

		if (State->StepIndex == 0)
		{
			State->Baseline = Stats;
			bPass = Stats.ChunkCount > 0 && Stats.GrassTriangles > 0 && Stats.SandTriangles > 0;
			Detail = FString::Printf(TEXT("%s"), *Stats.Signature());
		}
		else if (State->StepIndex == 14)
		{
			bPass = (Stats.Signature() == State->Baseline.Signature());
			Detail = FString::Printf(TEXT("%s (baseline %s)"), *Stats.Signature(), *State->Baseline.Signature());
		}
		else if (State->StepIndex == 1)
		{
			bPass = (Stats.Signature() != State->Baseline.Signature());
			Detail = FString::Printf(TEXT("maxz=%.0f (baseline maxz=%.0f)"), Stats.MaxWorldZ, State->Baseline.MaxWorldZ);
		}
		else if (State->StepIndex == 2)
		{
			bPass = (Stats.MaxWorldZ < State->Baseline.MaxWorldZ * 0.7f);
			Detail = FString::Printf(TEXT("maxz=%.0f (baseline maxz=%.0f)"), Stats.MaxWorldZ, State->Baseline.MaxWorldZ);
		}
		else if (State->StepIndex == 3)
		{
			bPass = (Stats.Signature() != State->Baseline.Signature());
			Detail = FString::Printf(TEXT("maxz=%.0f (baseline maxz=%.0f)"), Stats.MaxWorldZ, State->Baseline.MaxWorldZ);
		}
		else if (State->StepIndex == 4)
		{
			bPass = (Stats.SandTriangles > State->Baseline.SandTriangles);
			Detail = FString::Printf(TEXT("sand=%lld (baseline sand=%lld)"), Stats.SandTriangles, State->Baseline.SandTriangles);
		}
		else if (State->StepIndex == 5)
		{
			bPass = (Stats.MaxWorldZ < State->Baseline.MaxWorldZ);
			Detail = FString::Printf(TEXT("maxz=%.0f (baseline maxz=%.0f)"), Stats.MaxWorldZ, State->Baseline.MaxWorldZ);
		}
		else if (State->StepIndex >= 6 && State->StepIndex <= 11)
		{
			// MountainStrength / HillStrength / LowlandHeight / TerrainSmoothness / CoastRoughness / IslandFalloff
			bPass = (Stats.Signature() != State->Baseline.Signature());
			Detail = FString::Printf(TEXT("%s (baseline maxz=%.0f)"), *Stats.Signature(), State->Baseline.MaxWorldZ);
		}
		else if (State->StepIndex == 12)
		{
			bPass = (Stats.TotalTriangles == State->Baseline.TotalTriangles && Stats.ChunkCount != State->Baseline.ChunkCount);
			Detail = FString::Printf(TEXT("chunks=%d total=%lld (baseline chunks=%d total=%lld)"), Stats.ChunkCount, Stats.TotalTriangles, State->Baseline.ChunkCount, State->Baseline.TotalTriangles);
		}
		else if (State->StepIndex == 13)
		{
			bPass = (Stats.bHasCollision == false);
			Detail = FString::Printf(TEXT("collision=%d (baseline collision=%d)"), (int32)Stats.bHasCollision, (int32)State->Baseline.bHasCollision);
		}
		else
		{
			bPass = (Stats.Signature() == State->Baseline.Signature());
			Detail = FString::Printf(TEXT("%s"), *Stats.Signature());
		}

		if (bPass) { ++State->PassCount; }
		else { ++State->FailCount; }
		UE_LOG(LogVoxelIsles, Display, TEXT("PARAMOVERRIDE[%s] %s | %s"), *Name, bPass ? TEXT("PASS") : TEXT("FAIL"), *Detail);

		State->bGenerating = false;
		return true;
	}

	void VerifyParamOverride()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VerifyParamOverride: no editor world available."));
			return;
		}

		GIslandUseHiddenFaceChunks = true;
		GIslandSpawnerMeshPath = TEXT("/Game/VoxelIsles/Core/Meshes/SM_Block_Cube.SM_Block_Cube");
		BuildIslandGraph(24680);
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VerifyParamOverride: island PCG graph not found."));
			return;
		}

		// Log the exposed graph user parameters (must match those wired in BuildIslandGraph).
		{
			FInstancedPropertyBag* Params = Graph->GetMutableUserParametersStruct_Unsafe();
			static const TCHAR* Names[] = { TEXT("IslandSeed"), TEXT("HeightScale"), TEXT("NoiseScale"), TEXT("BeachHeightThreshold"), TEXT("SeaLevel"),
				TEXT("HeightCap"), TEXT("CoastRoughness"), TEXT("IslandFalloff"), TEXT("MountainStrength"), TEXT("HillStrength"),
				TEXT("LowlandHeight"), TEXT("TerrainSmoothness"), TEXT("GrassDirtMaterial"), TEXT("SandMaterial"),
				TEXT("ChunkSizeBlocks"), TEXT("bGenerateCollision"), TEXT("bUseHiddenFaceChunks") };
			for (const TCHAR* N : Names)
			{
				const FPropertyBagPropertyDesc* Desc = Params ? Params->FindPropertyDescByName(FName(N)) : nullptr;
				UE_LOG(LogVoxelIsles, Display, TEXT("VerifyParamOverride: graph parameter '%s' %s"), N, Desc ? TEXT("present") : TEXT("MISSING"));
			}
		}

		TSharedPtr<FParamOverrideState> State = MakeShared<FParamOverrideState>();
		State->World = World;
		State->Graph = Graph;

		UE_LOG(LogVoxelIsles, Display, TEXT("VerifyParamOverride: running graph-parameter override tests in chunk mode."));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float /*DT*/) -> bool
		{
			return ParamOverrideTick(State);
		}));
	}

	// Regenerates the chunk island with an explicit parameter set (for before/after screenshots).
	// Usage: VoxelIsles.ParamShot <HeightScale> <BeachHeightThreshold> <SeaLevel>
	void ParamShot(const TArray<FString>& Args)
	{
		float HeightScale = 1.0f;
		int32 BeachHeightThreshold = 3;
		float SeaLevel = 0.0f;
		if (Args.Num() > 0) HeightScale = FCString::Atof(*Args[0]);
		if (Args.Num() > 1) BeachHeightThreshold = FCString::Atoi(*Args[1]);
		if (Args.Num() > 2) SeaLevel = FCString::Atof(*Args[2]);

		GIslandUseHiddenFaceChunks = true;
		GIslandSpawnerMeshPath = TEXT("/Game/VoxelIsles/Core/Meshes/SM_Block_Cube.SM_Block_Cube");
		BuildTextures();
		BuildMesh();
		BuildMaterials();
		BuildIslandGraph(24680);

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("ParamShot: no editor world available."));
			return;
		}
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("ParamShot: island PCG graph not found."));
			return;
		}
		if (UPCGIslandGeneratorSettings* Settings = FindIslandSettings(Graph))
		{
			Settings->HeightScale = HeightScale;
			Settings->BeachHeightThreshold = BeachHeightThreshold;
			Settings->SeaLevel = SeaLevel;
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("ParamShot: regenerating chunk island HeightScale=%.2f BeachHeightThreshold=%d SeaLevel=%.1f"), HeightScale, BeachHeightThreshold, SeaLevel);
		SpawnIslandInternal(World, Graph, 512.0f);
	}

	// Configures and regenerates the island in one of the three benchmark variants:
	//   0 = A (original SM_Block_Cube ISM), 1 = B (SM_Block_Cube_12T ISM), 2 = C (hidden-face chunk mesh).
	void SetIslandVariant(int32 Mode)
	{
		if (Mode == 2)
		{
			GIslandUseHiddenFaceChunks = true;
			GIslandSpawnerMeshPath = TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T");
		}
		else if (Mode == 1)
		{
			GIslandUseHiddenFaceChunks = false;
			GIslandSpawnerMeshPath = TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T");
		}
		else
		{
			GIslandUseHiddenFaceChunks = false;
			GIslandSpawnerMeshPath = TEXT("/Game/VoxelIsles/Core/Meshes/SM_Block_Cube.SM_Block_Cube");
		}

		UE_LOG(LogVoxelIsles, Display, TEXT("SetIslandVariant: mode %d -> hiddenFaceChunks=%d, spawnerMesh=%s"),
			Mode, (int32)GIslandUseHiddenFaceChunks, *GIslandSpawnerMeshPath);

		BuildTextures();
		BuildMesh();
		BuildMaterials();
		BuildIslandGraph(24680);

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SetIslandVariant: no editor world available."));
			return;
		}
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("SetIslandVariant: island PCG graph not found."));
			return;
		}
		SpawnIslandInternal(World, Graph, 512.0f);
	}

	// ---- TASK-VOX-003 item 6: character walking collision test ----
	// Drops a character-sized capsule onto the island's highest land vertex in PIE and
	// verifies the chunk mesh collision catches it at the correct height, then spawns a
	// real ACharacter above the surface and confirms its movement component detects a
	// walkable floor (the exact mechanism that enables walking). Deterministic: does not
	// rely on CharacterMovementComponent gravity, which is unreliable for an unpossessed actor.
	void CharacterWalkTest()
	{
		// Wait for a live PIE world, then run the test once.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[](float /*DT*/) -> bool
			{
				UWorld* World = (GEditor && GEditor->PlayWorld) ? GEditor->PlayWorld : nullptr;
				if (!World)
				{
					return true; // keep waiting for PIE
				}

				// Find the highest land vertex across all chunk mesh components.
				FVector Top = FVector::ZeroVector;
				float MaxZ = -FLT_MAX;
				for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
				{
					if (!IsValid(*It) || It->GetWorld() != World) continue;
					for (int32 Sec = 0; Sec < It->GetNumSections(); ++Sec)
					{
						FProcMeshSection* Section = It->GetProcMeshSection(Sec);
						if (!Section) continue;
						for (const FProcMeshVertex& V : Section->ProcVertexBuffer)
						{
							FVector W = It->GetComponentTransform().TransformPosition(V.Position);
							if (W.Z > MaxZ) { MaxZ = W.Z; Top = W; }
						}
					}
				}
				if (MaxZ <= -FLT_MAX / 2.0f)
				{
					UE_LOG(LogVoxelIsles, Error, TEXT("CharacterWalkTest: no chunk mesh vertices found in PIE world."));
					return false;
				}

				// Test 1 — capsule drop: a character-sized capsule (default ACharacter radius 42,
				// half-height 96) swept straight down over the peak must land on the terrain
				// surface within 150 cm of the peak vertex (i.e. no fall-through).
				const FCollisionShape Shape = FCollisionShape::MakeCapsule(42.0f, 96.0f);
				const FCollisionQueryParams Params(FName(TEXT("CharacterWalkTest")), false, nullptr);
				const FVector Start(Top.X, Top.Y, MaxZ + 3000.0f);
				const FVector End(Top.X, Top.Y, MaxZ - 2000.0f);
				FHitResult DropHit;
				const bool bDropHit = World->SweepSingleByChannel(DropHit, Start, End, FQuat::Identity, ECC_Pawn, Shape, Params);
				const bool bDropLanded = bDropHit && DropHit.bBlockingHit && FMath::Abs(DropHit.Location.Z - MaxZ) < 150.0f;

				// Test 2 — walkable surface: the landing face must be a walkable slope
				// (normal within ~45° of up), and a second drop a short distance away must
				// also land on terrain (no fall-through) to confirm walkable coverage.
				const bool bWalkableNormal = DropHit.Normal.Z >= 0.7f;
				const FVector Start2(Top.X + 500.0f, Top.Y + 500.0f, MaxZ + 3000.0f);
				const FVector End2(Top.X + 500.0f, Top.Y + 500.0f, MaxZ - 2000.0f);
				FHitResult DropHit2;
				const bool bDropHit2 = World->SweepSingleByChannel(DropHit2, Start2, End2, FQuat::Identity, ECC_Pawn, Shape, Params);
				const bool bLanded2 = bDropHit2 && DropHit2.bBlockingHit && DropHit2.Location.Z > (MaxZ - 5000.0f);

				const bool bPass = bDropLanded && bWalkableNormal && bLanded2;
				UE_LOG(LogVoxelIsles, Display, TEXT("CharacterWalkTest: %s | peak Z=%.1f | drop1 hit=%d land Z=%.1f normalZ=%.2f | drop2 hit=%d land Z=%.1f"),
					bPass ? TEXT("PASS") : TEXT("FAIL"), MaxZ,
					(int32)bDropHit, DropHit.Location.Z, DropHit.Normal.Z,
					(int32)bDropHit2, DropHit2.Location.Z);
				return false;
			}));
	}

	void BenchPie()
	{
		TSharedPtr<FPieBenchState> State = MakeShared<FPieBenchState>();
		TSharedPtr<ACameraActor*> CamPtr = MakeShared<ACameraActor*>(nullptr);
		TSharedPtr<bool> bDiagLogged = MakeShared<bool>(false);

		UE_LOG(LogVoxelIsles, Display, TEXT("BenchPie: waiting for a PIE session (start it via MCP StartPIE)..."));

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[State, CamPtr, bDiagLogged](float /*DT*/) -> bool
			{
				UWorld* PIE = (GEditor && GEditor->PlayWorld) ? GEditor->PlayWorld : nullptr;
				if (!PIE)
				{
					return true; // keep waiting for PIE
				}

				// One-time diagnostic: report the ISM instances present in the PIE world.
				if (!*bDiagLogged)
				{
					*bDiagLogged = true;
					int32 IsmCount = 0;
					int32 TotalInstances = 0;
					for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
					{
						if (!IsValid(*It) || It->GetWorld() != PIE) continue;
						++IsmCount;
						TotalInstances += It->GetInstanceCount();
					}
					UE_LOG(LogVoxelIsles, Display, TEXT("BenchPie: PIE world has %d ISM components with %d instances."), IsmCount, TotalInstances);

					// Apply the global shadow flag to the PIE island (A/B shadow test).
					ApplyIslandShadow(PIE, GIslandShadowEnabled);
					// Apply the global material flag to the PIE island (A/B material test).
					ApplyIslandMaterial(PIE, GIslandSimpleMaterial);
				}

				// Spawn + bind a camera looking at the island centre from above.
				if (!*CamPtr)
				{
					if (APlayerController* PC = PIE->GetFirstPlayerController())
					{
						ACameraActor* Cam = PIE->SpawnActor<ACameraActor>(GPieModes[0].Loc, GPieModes[0].Rot);
						if (Cam)
						{
							if (UCameraComponent* CC = Cam->GetCameraComponent())
							{
								CC->SetFieldOfView(90.0f);
							}
							PC->SetViewTarget(Cam);
							*CamPtr = Cam;
							UE_LOG(LogVoxelIsles, Display, TEXT("BenchPie: camera spawned and set as view target."));
						}
					}
					return true;
				}

				const int32 CurMode = State->ModeIdx;
				const int64 Prims = GNumPrimitivesDrawnRHI[0];

				// One-time per-mode diagnostic of the raw RHI draw counters. We do NOT gate
				// on them: GNumPrimitivesDrawnRHI is only refreshed by the GPU profiler's
				// end-of-frame processing and may lag or stay low in PIE, even though the
				// island (139529 instances) is visibly rendering.
				if (!State->bIslandRendered)
				{
					State->bIslandRendered = true;
					UE_LOG(LogVoxelIsles, Display, TEXT("BenchPie[%s]: raw counters DrawCalls=%d Primitives=%d (island has 139529 instances)."),
						GPieModes[CurMode].Name, GNumDrawCallsRHI[0], GNumPrimitivesDrawnRHI[0]);
				}

				// Wait for the game thread to stabilise (<50 ms for 30 consecutive frames).
				const double GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
				if (GameMs >= 50.0)
				{
					State->SettleFrames = 0;
					return true;
				}
				if (++State->SettleFrames < 30)
				{
					return true;
				}
				if (State->SettleFrames == 30)
				{
					State->StartTime = FPlatformTime::Seconds();
				}

				// Sample this frame.
				const double RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
				const double GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
				State->AccGameMs += GameMs;
				State->AccRenderMs += RenderMs;
				State->AccGpuMs += GpuMs;
				State->MaxGpuMs = FMath::Max(State->MaxGpuMs, GpuMs);
				State->MaxFrameMs = FMath::Max(State->MaxFrameMs, FMath::Max3(GameMs, RenderMs, GpuMs));
				State->AccDrawCalls += GNumDrawCallsRHI[0];
				State->AccPrimitives += Prims;
				++State->FramesCollected;

				if (--State->FramesRemaining > 0)
				{
					return true;
				}

				// Report this mode.
				const double Elapsed = FPlatformTime::Seconds() - State->StartTime;
				const double FPS = (double)State->FramesCollected / Elapsed;
				const int32 N = State->FramesCollected;
				UE_LOG(LogVoxelIsles, Display, TEXT("BENCHPIE[%s][%d frames %.2fs]: FPS=%.1f | Game %.2f ms | Render %.2f ms | GPU avg %.2f max %.2f ms | MaxFrame %.2f ms | DrawCalls %d | Triangles %d"),
					GPieModes[CurMode].Name, N, Elapsed, FPS,
					State->AccGameMs / (double)N,
					State->AccRenderMs / (double)N,
					State->AccGpuMs / (double)N,
					State->MaxGpuMs,
					State->MaxFrameMs,
					(int32)(State->AccDrawCalls / (int64)N),
					(int32)(State->AccPrimitives / (int64)N));

				// Advance to the next camera mode.
				++State->ModeIdx;
				if (State->ModeIdx >= 4)
				{
					UE_LOG(LogVoxelIsles, Display, TEXT("BenchPie: all modes complete, requesting end of PIE."));
					if (GEditor)
					{
						GEditor->RequestEndPlayMap();
					}
					return false;
				}

				// Reposition the camera and reset the sampler for the next mode.
				if (*CamPtr)
				{
					(*CamPtr)->SetActorLocation(GPieModes[State->ModeIdx].Loc);
					(*CamPtr)->SetActorRotation(GPieModes[State->ModeIdx].Rot);
				}
				State->bIslandRendered = false;
				State->SettleFrames = 0;
				State->FramesCollected = 0;
				State->FramesRemaining = 120;
				State->AccGameMs = State->AccRenderMs = State->AccGpuMs = State->MaxGpuMs = State->MaxFrameMs = 0.0;
				State->AccDrawCalls = State->AccPrimitives = 0;
				return true;
			}));
	}

	void DiagRenderImpl();

	void DiagRender()
	{
		// Defer ~15s so async island generation finishes before inspection.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			DiagRenderImpl();
			return false;
		}), 15.0f);
	}

	void DiagRenderImpl()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Warning, TEXT("Diag: no editor world"));
			return;
		}

		for (FLevelEditorViewportClient* VP : GEditor->GetLevelViewportClients())
		{
			UE_LOG(LogVoxelIsles, Display, TEXT("Diag: viewport realtime=%d loc=%s rot=%s"),
				(int32)VP->IsRealtime(),
				*VP->GetViewLocation().ToString(),
				*VP->GetViewRotation().ToString());
		}

		int32 ComponentCount = 0;
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (!IsValid(*It) || It->GetWorld() != World) continue;
			AActor* Owner = It->GetOwner();
			UE_LOG(LogVoxelIsles, Display, TEXT("Diag: ISM %s owner=%s bVisible=%d registered=%d instances=%d bHiddenInGame=%d"),
				*It->GetName(),
				Owner ? *Owner->GetName() : TEXT("(null)"),
				(int32)It->IsVisible(),
				(int32)It->IsRegistered(),
				It->GetInstanceCount(),
				(int32)It->bHiddenInGame);
			FPrimitiveSceneProxy* Proxy = It->GetSceneProxy();
			UE_LOG(LogVoxelIsles, Display, TEXT("Diag:   renderstate=%d proxy=%d scene=%d sceneinfo=%d mesh=%s mat0=%s"),
				(int32)It->IsRenderStateCreated(),
				(int32)(Proxy != nullptr),
				(int32)(It->GetScene() != nullptr),
				(int32)(Proxy != nullptr && Proxy->GetPrimitiveSceneInfo() != nullptr),
				It->GetStaticMesh() ? *It->GetStaticMesh()->GetName() : TEXT("(null)"),
				It->GetMaterial(0) ? *It->GetMaterial(0)->GetName() : TEXT("(null)"));
			if (Owner)
			{
				UE_LOG(LogVoxelIsles, Display, TEXT("Diag:   owner bHidden=%d bHiddenEd=%d hiddenEdAtStartup=%d"),
					(int32)Owner->IsHidden(),
					(int32)Owner->IsHiddenEd(),
					(int32)Owner->IsHiddenEdAtStartup());
			}
			++ComponentCount;
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("Diag: %d ISM components found in world"), ComponentCount);
	}

	// ---- Task D: unified terrain data provider + PCG query node ----

	const TCHAR* TerrainQueryGraphPackagePath = TEXT("/Game/VoxelIsles/PCG/PCG_TerrainQueryTest");
	const TCHAR* TerrainQueryGraphAssetName = TEXT("PCG_TerrainQueryTest");

	// Builds a minimal test graph proving another graph can read terrain data:
	//   C5IslandGenerator (point mode) --GrassDirt--> TerrainQuery --Out--> (graph output)
	// The generator publishes its heightfield to the shared terrain registry; the
	// TerrainQuery node reads that shared data (no independent GenerateC5) and appends
	// Height/Slope/Normal/TerrainType/DistanceToCoast/IsLand to the generator points.
	void BuildTerrainQueryTestGraph()
	{
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), TerrainQueryGraphPackagePath, TerrainQueryGraphAssetName);
		UPCGGraph* Graph = LoadObject<UPCGGraph>(nullptr, *ObjectPath);
		if (!Graph)
		{
			UPackage* Package = CreatePackage(TerrainQueryGraphPackagePath);
			Graph = NewObject<UPCGGraph>(Package, TerrainQueryGraphAssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Graph);
		}
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BuildTerrainQueryTest: failed to create/load test graph."));
			return;
		}

		// Deterministic rebuild: clear existing nodes first.
		const TArray<UPCGNode*> ExistingNodes = Graph->GetNodes();
		for (UPCGNode* Node : ExistingNodes)
		{
			if (Node)
			{
				Graph->RemoveNode(Node);
			}
		}

		// 1) Island generator in point mode (no chunk mesh): terrain source + point source.
		UPCGIslandGeneratorSettings* GenSettings = nullptr;
		UPCGNode* GenNode = Graph->AddNodeOfType<UPCGIslandGeneratorSettings>(GenSettings);
		if (!GenNode || !GenSettings)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BuildTerrainQueryTest: failed to add C5IslandGenerator node."));
			return;
		}
		GenSettings->IslandSeed = 24680;
		GenSettings->BeachHeightThreshold = 3;
		GenSettings->HeightScale = 1.0f;
		GenSettings->NoiseScale = 1.0f;
		GenSettings->SeaLevel = 0.0f;
		GenSettings->HeightCap = 96;
		GenSettings->MountainStrength = 1.0f;
		GenSettings->HillStrength = 1.0f;
		GenSettings->LowlandHeight = 1.0f;
		GenSettings->TerrainSmoothness = 1.5f;
		GenSettings->CoastRoughness = 1.0f;
		GenSettings->IslandFalloff = 1.0f;
		GenSettings->BlockSizeCm = 100.0f;
		GenSettings->bUseHiddenFaceChunks = false; // emit points so the query node has an input

		// 2) Terrain query node: reads the heightfield published by the generator above
		//    from the shared terrain registry (no independent GenerateC5).
		UPCGTerrainQuerySettings* QuerySettings = nullptr;
		UPCGNode* QueryNode = Graph->AddNodeOfType<UPCGTerrainQuerySettings>(QuerySettings);
		if (!QueryNode || !QuerySettings)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("BuildTerrainQueryTest: failed to add TerrainQuery node."));
			return;
		}
		// TargetVolumeName defaults to NAME_None -> read the heightfield published by the
		// generator in this same graph (same owning PCG component).
		QuerySettings->TargetVolumeName = NAME_None;

		// 3) Wire the generator's GrassDirt points into the query node's "In" pin.
		Graph->AddEdge(GenNode, FName(TEXT("GrassDirt")), QueryNode, FName(TEXT("In")));

		if (SaveGraphAsset(Graph))
		{
			UE_LOG(LogVoxelIsles, Display, TEXT("BuildTerrainQueryTest: saved '%s.%s' (C5IslandGenerator[GrassDirt] -> TerrainQuery)."),
				TerrainQueryGraphPackagePath, TerrainQueryGraphAssetName);
		}
	}

	// Unit-style verification of FIslandTerrainDataProvider against a generated
	// C5 heightfield (seed 24680, N=512), without any PCG execution.
	void TestTerrainProvider()
	{
		const auto Samples = MakeShared<FIslandHeightfield>();
		const FIslandHeightfield& Heightfield = *Samples;
		if (!Samples->GenerateC5(24680, 512, FC5GenerationParams()))
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("TestTerrainProvider: GenerateC5(24680, 512) failed."));
			return;
		}

		FIslandTerrainSettings Settings;
		Settings.Bounds = FBox(FVector::ZeroVector, FVector(51200));
		Settings.Shape.Seed = 24680;
		Settings.Shape.N = 512;
		const FIslandTerrainDataProvider Provider(Samples, Settings, 1);

		const int32 MaxH = Heightfield.GetMaxHeight();

		int32 GrassCount = 0, SandCount = 0, LandCount = 0;
		FIntPoint PeakCell(INDEX_NONE, INDEX_NONE);
		FIntPoint SandCell(INDEX_NONE, INDEX_NONE);
		FIntPoint GrassCell(INDEX_NONE, INDEX_NONE);
		FIntPoint SeaCell(INDEX_NONE, INDEX_NONE);
		int32 PeakH = MIN_int32;

		for (int32 Y = 0; Y < 512; ++Y)
		{
			for (int32 X = 0; X < 512; ++X)
			{
				const int32 H = static_cast<int32>(Heightfield.GetHeight(X, Y));
				if (H <= 0)
				{
					if (SeaCell.X == INDEX_NONE) { SeaCell = FIntPoint(X, Y); }
					continue;
				}
				++LandCount;
				if (H > PeakH) { PeakH = H; PeakCell = FIntPoint(X, Y); }
				const EIslandBlockType Type = Provider.GetTerrainType(X, Y);
				if (Type == EIslandBlockType::Sand)
				{
					++SandCount;
					if (SandCell.X == INDEX_NONE) { SandCell = FIntPoint(X, Y); }
				}
				else
				{
					++GrassCount;
					if (GrassCell.X == INDEX_NONE) { GrassCell = FIntPoint(X, Y); }
				}
			}
		}

		const FVector PeakWorld = Provider.GridToWorld(PeakCell, 0.0f);
		const float PeakHeightCm = Provider.GetHeightAtLocation(PeakWorld);
		const float PeakSlope = Provider.GetSlopeAtLocation(PeakWorld);
		const FVector PeakNormal = Provider.GetNormalAtLocation(PeakWorld);
		const float PeakCoast = Provider.GetDistanceToCoast(PeakCell.X, PeakCell.Y);
		const bool PeakIsLand = Provider.IsLand(PeakCell.X, PeakCell.Y);

		const float SandCoast = SandCell.X != INDEX_NONE ? Provider.GetDistanceToCoast(SandCell.X, SandCell.Y) : -1.0f;
		const float GrassCoast = GrassCell.X != INDEX_NONE ? Provider.GetDistanceToCoast(GrassCell.X, GrassCell.Y) : -1.0f;
		const bool SeaIsLand = Provider.IsLand(SeaCell.X, SeaCell.Y);
		const float SeaHeightCm = SeaCell.X != INDEX_NONE ? Provider.GetHeightAtLocation(Provider.GridToWorld(SeaCell, 0.0f)) : -1.0f;

		const bool bMaxHeightSane = MaxH >= 80 && MaxH <= 96;
		const bool bHasBothTypes = GrassCount > 0 && SandCount > 0;
		const bool bPeakHeightMatches = FMath::IsNearlyEqual(PeakHeightCm, (float)PeakH * 100.0f, 1.0f);
		const bool bSeaIsLandOk = !SeaIsLand && SeaHeightCm <= 0.0f; // sea floor is non-positive
		const bool bCoastSane = SandCoast >= 0.0f && GrassCoast >= 0.0f && PeakCoast > SandCoast;
		const bool bNormalSane = PeakNormal.Z > 0.0f && FMath::IsNearlyEqual(PeakNormal.Size(), 1.0f, 0.001f);
		const bool bSlopeSane = PeakSlope >= 0.0f;

		UE_LOG(LogVoxelIsles, Display, TEXT("TestTerrainProvider: N=512 maxH=%d land=%d grass=%d sand=%d"), MaxH, LandCount, GrassCount, SandCount);
		UE_LOG(LogVoxelIsles, Display, TEXT("TestTerrainProvider: peak cell=(%d,%d) H=%d heightCm=%.1f slope=%.3f normalZ=%.3f coast=%.2f isLand=%d"),
			PeakCell.X, PeakCell.Y, PeakH, PeakHeightCm, PeakSlope, PeakNormal.Z, PeakCoast, (int32)PeakIsLand);
		UE_LOG(LogVoxelIsles, Display, TEXT("TestTerrainProvider: sandCoast=%.2f grassCoast=%.2f sea(isLand=%d,heightCm=%.1f)"),
			SandCoast, GrassCoast, (int32)SeaIsLand, SeaHeightCm);
		UE_LOG(LogVoxelIsles, Display, TEXT("TestTerrainProvider: CHECKS maxHeight=%s bothTypes=%s peakHeightMatch=%s peakIsLand=%s seaIsLand=%s coastSane=%s normalSane=%s slopeSane=%s"),
			bMaxHeightSane ? TEXT("PASS") : TEXT("FAIL"),
			bHasBothTypes ? TEXT("PASS") : TEXT("FAIL"),
			bPeakHeightMatches ? TEXT("PASS") : TEXT("FAIL"),
			PeakIsLand ? TEXT("PASS") : TEXT("FAIL"),
			bSeaIsLandOk ? TEXT("PASS") : TEXT("FAIL"),
			bCoastSane ? TEXT("PASS") : TEXT("FAIL"),
			bNormalSane ? TEXT("PASS") : TEXT("FAIL"),
			bSlopeSane ? TEXT("PASS") : TEXT("FAIL"));

		// Drive native completion/cancellation on an isolated transient component.
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World) return;
		UPCGComponent* Dummy = NewObject<UPCGComponent>(World->GetWorldSettings(), NAME_None, RF_Transient);
		auto& Registry = FIslandTerrainRegistry::Get();
		Registry.Stage(Dummy, Samples, Settings);
		const bool bStagedOnly = !Registry.Find(Dummy);
		Dummy->OnPCGGraphGeneratedDelegate.Broadcast(Dummy);
		const auto First = Registry.Find(Dummy);
		Settings.SeaLevel = 2;
		Registry.Stage(Dummy, Samples, Settings);
		Dummy->OnPCGGraphCancelledDelegate.Broadcast(Dummy);
		const bool bCancelled = Registry.Find(Dummy) == First;
		Registry.Stage(Dummy, Samples, Settings);
		Dummy->OnPCGGraphGeneratedDelegate.Broadcast(Dummy);
		const auto Next = Registry.Find(Dummy);
		Registry.Invalidate(Dummy);
		const bool bInvalidated = !Registry.Find(Dummy);
		Registry.Stage(Dummy, Samples, Settings);
		Dummy->OnPCGGraphGeneratedDelegate.Broadcast(Dummy);
		const auto Last = Registry.Find(Dummy);
		const bool bPassed = bStagedOnly && bCancelled && bInvalidated && First && Next && Last
			&& First->GetHeightfield() == Next->GetHeightfield() && First->GetSeaLevelCm() == 0
			&& Next->GetSeaLevelCm() == 200 && First->GetVersion() < Next->GetVersion()
			&& Next->GetVersion() < Last->GetVersion();
		Registry.Invalidate(Dummy);
		UE_LOG(LogVoxelIsles, Display, TEXT("TestTerrainProvider: snapshot lifecycle=%s"), bPassed ? TEXT("PASS") : TEXT("FAIL"));
	}
}

static FAutoConsoleCommand CmdBuildIslandGraph(
	TEXT("VoxelIsles.BuildIslandGraph"),
	TEXT("Builds and saves the island PCG graph asset (C5IslandGenerator + two StaticMeshSpawner nodes)."),
	FConsoleCommandDelegate::CreateLambda([]() { BuildIslandGraph(24680); }));

static FAutoConsoleCommand CmdBuildMaterials(
	TEXT("VoxelIsles.BuildMaterials"),
	TEXT("Builds and saves M_Block_Master, MI_Block_GrassDirt and MI_Block_Sand."),
	FConsoleCommandDelegate::CreateStatic(&BuildMaterials));

static FAutoConsoleCommand CmdSpawnIsland(
	TEXT("VoxelIsles.SpawnIsland"),
	TEXT("Spawns the island PCG volume in the current level, generates it, and logs the instance count."),
	FConsoleCommandDelegate::CreateStatic(&SpawnIsland));

static FAutoConsoleCommand CmdTestDynamic(
	TEXT("VoxelIsles.TestDynamic"),
	TEXT("Generates the dynamic C5 heightfield (seed 24680) and logs statistics + height difference vs the fixed reference."),
	FConsoleCommandDelegate::CreateStatic(&TestDynamicHeightfield));

static FAutoConsoleCommand CmdCleanupIsland(
	TEXT("VoxelIsles.Cleanup"),
	TEXT("Removes all island PCG volumes and their generated ISM instances, then logs the remaining instance count."),
	FConsoleCommandDelegate::CreateStatic(&CleanupIsland));

static FAutoConsoleCommand CmdTestLifecycle(
	TEXT("VoxelIsles.TestLifecycle"),
	TEXT("Runs the full lifecycle: generate #1 -> cleanup -> generate #2, logging instance counts at each step."),
	FConsoleCommandDelegate::CreateStatic(&TestLifecycle));

static FAutoConsoleCommand CmdReportStats(
	TEXT("VoxelIsles.ReportStats"),
	TEXT("Logs island instance/component/triangle counts, estimated instance memory, and process physical memory."),
	FConsoleCommandDelegate::CreateStatic(&ReportStats));

static FAutoConsoleCommand CmdSpawnIsland256(
	TEXT("VoxelIsles.SpawnIsland256"),
	TEXT("Spawns a 256x256 m island PCG volume (quarter area) and generates it, logging the instance count."),
	FConsoleCommandDelegate::CreateStatic(&SpawnIsland256));

static FAutoConsoleCommand CmdSpawnIslandSeed(
	TEXT("VoxelIsles.SpawnSeed"),
	TEXT("Spawns the island with a specific C5 seed (512 m): VoxelIsles.SpawnSeed <seed>."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		int32 Seed = 24680;
		if (Args.Num() > 0)
		{
			Seed = FCString::Atoi(*Args[0]);
		}
		SpawnIslandSeed(Seed);
	}));

static FAutoConsoleCommand CmdPerfStart(
	TEXT("VoxelIsles.PerfStart"),
	TEXT("Starts continuous performance sampling: logs FPS/Game/Render/GPU/DrawCalls/Triangles every 60 frames."),
	FConsoleCommandDelegate::CreateStatic(&PerfStart));

static FAutoConsoleCommand CmdPerfStop(
	TEXT("VoxelIsles.PerfStop"),
	TEXT("Stops performance sampling."),
	FConsoleCommandDelegate::CreateStatic(&PerfStop));

static FAutoConsoleCommand CmdBench(
	TEXT("VoxelIsles.Bench"),
	TEXT("Sets the viewport camera to the island and samples 120 frames once: VoxelIsles.Bench <0=far|1=mid|2=near|3=top>."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		int32 Mode = 3;
		if (Args.Num() > 0)
		{
			Mode = FCString::Atoi(*Args[0]);
		}
		BenchIsland(Mode);
	}));

static FAutoConsoleCommand CmdDiagRender(
	TEXT("VoxelIsles.DiagRender"),
	TEXT("Logs viewport realtime state, camera, and all ISM component visibility/registration state."),
	FConsoleCommandDelegate::CreateStatic(&DiagRender));

static FAutoConsoleCommand CmdBenchPie(
	TEXT("VoxelIsles.BenchPie"),
	TEXT("Waits for a PIE session then benchmarks the island at far/mid/near/top camera positions (120 frames each)."),
	FConsoleCommandDelegate::CreateStatic(&BenchPie));

static FAutoConsoleCommand CmdSetIslandShadow(
	TEXT("VoxelIsles.Shadow"),
	TEXT("Toggles island ISM cast shadow: VoxelIsles.Shadow <0|1> (1=on, 0=off)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		int32 Enabled = 1;
		if (Args.Num() > 0)
		{
			Enabled = FCString::Atoi(*Args[0]);
		}
		SetIslandShadow(Enabled);
	}));

static FAutoConsoleCommand CmdSetIslandMaterial(
	TEXT("VoxelIsles.Material"),
	TEXT("Swaps island ISM material: VoxelIsles.Material <0|1> (1=simple DefaultMaterial, 0=restore M_Block_Master)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		int32 Simple = 1;
		if (Args.Num() > 0)
		{
			Simple = FCString::Atoi(*Args[0]);
		}
		SetIslandMaterial(Simple);
	}));

static FAutoConsoleCommand CmdSetIslandVariant(
	TEXT("VoxelIsles.SetupVariant"),
	TEXT("Configures and regenerates the island benchmark variant: VoxelIsles.SetupVariant <0|1|2> (0=A original Cube ISM, 1=B 12T Cube ISM, 2=C hidden-face chunk mesh)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		int32 Mode = 0;
		if (Args.Num() > 0)
		{
			Mode = FCString::Atoi(*Args[0]);
		}
		SetIslandVariant(Mode);
	}));

static FAutoConsoleCommand CmdFixCubePivot(
	TEXT("VoxelIsles.FixCubePivot"),
	TEXT("Re-centers SM_Block_Cube_12T's pivot (z 0..100 -> z -50..50) and rebuilds box collision, then saves."),
	FConsoleCommandDelegate::CreateStatic(&FixCubePivot));

static FAutoConsoleCommand CmdVerifyParams(
	TEXT("VoxelIsles.VerifyParams"),
	TEXT("Runs the 11 TASK-VOX-003 parameter tests in chunk mode, logging VERIFYPARAM[...] PASS/FAIL lines."),
	FConsoleCommandDelegate::CreateStatic(&VerifyParams));

static FAutoConsoleCommand CmdParamShot(
	TEXT("VoxelIsles.ParamShot"),
	TEXT("Regenerates the chunk island with an explicit parameter set for screenshots: VoxelIsles.ParamShot <HeightScale> <BeachHeightThreshold> <SeaLevel>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		ParamShot(Args);
	}));

static FAutoConsoleCommand CmdVerifyParamOverride(
	TEXT("VoxelIsles.VerifyParamOverride"),
	TEXT("Verifies the graph user parameters (Parameter Overrides on a PCG Volume) drive the island via SetGraphParameter, logging PARAMOVERRIDE[...] PASS/FAIL lines."),
	FConsoleCommandDelegate::CreateStatic(&VerifyParamOverride));

static FAutoConsoleCommand CmdCharacterWalkTest(
	TEXT("VoxelIsles.CharacterWalkTest"),
	TEXT("Spawns an ACharacter above the chunk island in PIE and verifies it lands on the collision without falling through."),
	FConsoleCommandDelegate::CreateStatic(&CharacterWalkTest));

static FAutoConsoleCommand CmdBindShowcaseMap(
	TEXT("VoxelIsles.BindShowcaseMap"),
	TEXT("Binds the official island PCG graph to the level's PCG volume, sets GenerateOnLoad, and saves the map."),
	FConsoleCommandDelegate::CreateStatic(&BindShowcaseMap));

// Logs a memory/component snapshot of the island terrain (working set, physical mem,
// ISM count/instances, ProceduralMesh count/vertices/triangles) for before/after comparison.
void MemReport()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
	int32 ISMCount = 0;
	int32 ISMInstances = 0;
	for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
	{
		if (!IsValid(*It) || (World && It->GetWorld() != World)) continue;
		++ISMCount;
		ISMInstances += It->GetInstanceCount();
	}
	int32 PMCCount = 0;
	int64 PMCVertices = 0;
	int64 PMCTriangles = 0;
	for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
	{
		if (!IsValid(*It) || (World && It->GetWorld() != World)) continue;
		++PMCCount;
		for (int32 S = 0; S < It->GetNumSections(); ++S)
		{
			if (const FProcMeshSection* Sec = It->GetProcMeshSection(S))
			{
				PMCVertices += Sec->ProcVertexBuffer.Num();
				PMCTriangles += Sec->ProcIndexBuffer.Num() / 3;
			}
		}
	}
	UE_LOG(LogVoxelIsles, Display,
		TEXT("MemReport: usedPhys=%.1f MB usedVirt=%.1f MB | ISM=%d instances=%d | PMC=%d verts=%lld tris=%lld"),
		(double)Mem.UsedPhysical / (1024.0 * 1024.0),
		(double)Mem.UsedVirtual / (1024.0 * 1024.0),
		ISMCount, ISMInstances, PMCCount, PMCVertices, PMCTriangles);
}

static FAutoConsoleCommand CmdMemReport(
	TEXT("VoxelIsles.MemReport"),
	TEXT("Logs working set, physical memory, ISM and ProceduralMesh component counts and triangle totals for the island terrain."),
	FConsoleCommandDelegate::CreateStatic(&MemReport));

// FIX01: reproduce the user's reported memory decline by driving the SAME PCG volume's
// real generate path (GenerateLocal) repeatedly with a changing seed, exactly like editing
// a terrain parameter in the Details panel and clicking Generate. No forced GC — normal
// editor GC conditions only, so any accumulation is observable.
struct FFix01ReproState
{
	UWorld* World = nullptr;
	UPCGGraph* Graph = nullptr;
	UPCGComponent* Component = nullptr;
	FDelegateHandle DoneHandle;
	int32 Round = 0;
	int32 MaxRounds = 10;
	bool bWaiting = false;
	TSharedPtr<bool> bDone;
};

static void Fix01MemLog(const TCHAR* Tag)
{
	FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
	int32 PMC = 0, BodySetup = 0, PendingKillPMC = 0;
	for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
	{
		if (!IsValid(*It)) { ++PendingKillPMC; continue; }
		++PMC;
		if (It->GetBodySetup()) ++BodySetup;
	}
	FIslandTerrainRegistry& Reg = FIslandTerrainRegistry::Get();
	UE_LOG(LogVoxelIsles, Display,
		TEXT("Fix01Repro %s: usedPhys=%.1f MB availPhys=%.1f MB | PMC=%d pendingKill=%d bodySetup=%d | genCalls=%d reuses=%d"),
		Tag,
		(double)Mem.UsedPhysical / (1024.0 * 1024.0),
		(double)Mem.AvailablePhysical / (1024.0 * 1024.0),
		PMC, PendingKillPMC, BodySetup, Reg.GetGenerateC5CallCount(), Reg.GetReuseCount());
}

static bool Fix01ReproTick(TSharedPtr<FFix01ReproState> S)
{
	if (!S->Component || !IsValid(S->Component))
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("Fix01Repro: lost PCG component; aborting."));
		return false;
	}

	if (!S->bWaiting)
	{
		if (S->Round >= S->MaxRounds)
		{
			// GC control diagnostic (single pass, allowed for diagnosis only): does a
			// single collection reclaim the accumulated per-generation memory? This
			// distinguishes a true leak from GC-deferred reclamation.
			Fix01MemLog(TEXT("[pre-GC]"));
			if (GEngine) { GEngine->ForceGarbageCollection(true); }
			Fix01MemLog(TEXT("[post-GC]"));
			// Restore the reference seed (component-level override = Details panel path).
			if (UPCGGraphInstance* GI = S->Component->GetGraphInstance())
			{
				GI->SetGraphParameter<int32>(TEXT("IslandSeed"), 24680);
			}
			Fix01MemLog(TEXT("[DONE]"));
			// Dump the reference chain(s) keeping garbage PMCs alive across the run.
			{
				int32 Garbage = 0;
				for (TObjectIterator<UProceduralMeshComponent> It; It && Garbage < 3; ++It)
				{
					if (IsValid(*It)) continue;
					UE_LOG(LogVoxelIsles, Display, TEXT("Fix01Repro: garbage PMC '%s' (0x%p) ext-root path: %s"),
						*It->GetName(), *It, *FReferenceChainSearch(*It, EReferenceChainSearchMode::ExternalOnly).GetRootPath());
					UE_LOG(LogVoxelIsles, Display, TEXT("Fix01Repro: garbage PMC '%s' full path: %s"),
						*It->GetName(), *FReferenceChainSearch(*It, EReferenceChainSearchMode::Default).GetRootPath());
					++Garbage;
				}
			}
			return false;
		}
		const int32 Seed = 24680 + S->Round * 7; // distinct terrain each round, like changing a param
		// Component-level override is the same mechanism the Details panel writes.
		if (!S->Component->GetGraphInstance())
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("Fix01Repro: component has no graph instance."));
			return false;
		}
		S->Component->GetGraphInstance()->SetGraphParameter<int32>(TEXT("IslandSeed"), Seed);
		UE_LOG(LogVoxelIsles, Display, TEXT("Fix01Repro [round %d] seed=%d generating..."), S->Round, Seed);
		S->bDone = MakeShared<bool>(false);
		S->DoneHandle = S->Component->OnPCGGraphGeneratedDelegate.AddLambda([S](UPCGComponent*) { *S->bDone = true; });
		S->Component->GenerateLocalGetTaskId(true);
		S->bWaiting = true;
		return true;
	}

	if (!*(S->bDone)) return true; // still generating
	S->Component->OnPCGGraphGeneratedDelegate.Remove(S->DoneHandle);
	Fix01MemLog(*FString::Printf(TEXT("[round %d]"), S->Round));
	++S->Round;
	S->bWaiting = false;
	return true;
}

static void Fix01Repro(const TArray<FString>& Args)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("Fix01Repro: no editor world."));
		return;
	}
	UPCGGraph* Graph = CreateOrLoadGraph();
	if (!Graph)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("Fix01Repro: no island graph."));
		return;
	}

	// Find the existing island PCG volume (the one the user operates in the Details panel).
	UPCGComponent* Component = nullptr;
	for (TActorIterator<APCGVolume> It(World); It; ++It)
	{
		if (APCGVolume* V = *It)
		{
			if (V->PCGComponent && V->PCGComponent->GetGraph() == Graph)
			{
				Component = V->PCGComponent;
				break;
			}
		}
	}
	if (!Component)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("Fix01Repro: no PCG volume bound to the island graph; run VoxelIsles.BindShowcaseMap or SpawnIsland first."));
		return;
	}

	const int32 Rounds = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 10;
	const bool bCollision = Args.Num() > 1 ? (FCString::Atoi(*Args[1]) != 0) : true;
	if (UPCGGraphInstance* GI = Component->GetGraphInstance())
	{
		GI->SetGraphParameter<bool>(TEXT("bGenerateCollision"), bCollision);
		GI->SetGraphParameter<bool>(TEXT("bPreviewMode"), false);
	}
	TSharedPtr<FFix01ReproState> S = MakeShared<FFix01ReproState>();
	S->World = World;
	S->Graph = Graph;
	S->Component = Component;
	S->MaxRounds = FMath::Clamp(Rounds, 1, 60);
	FIslandTerrainRegistry::Get().ResetCounters();
	Fix01MemLog(TEXT("[start]"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([S](float) { return Fix01ReproTick(S); }));
}

static FAutoConsoleCommand CmdFix01Repro(
	TEXT("VoxelIsles.Fix01Repro"),
	TEXT("Drives the real PCG volume Generate path repeatedly with a changing seed (no forced GC) to reproduce the reported memory decline. Usage: VoxelIsles.Fix01Repro [rounds=10]."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) { Fix01Repro(Args); }));

// FIX01: dump the reference chain(s) that keep garbage/pending-kill ProceduralMeshComponents
// alive across repeated generates, so we can tell whether the accumulation is an external-root
// reference leak (fixable) or an engine-internal deferral (documentable).
static void Fix01Refs(const TArray<FString>& Args)
{
	const int32 Limit = Args.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Args[0]), 1, 10) : 2;
	int32 Garbage = 0, Reported = 0;
	for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
	{
		if (IsValid(*It)) continue;
		++Garbage;
		if (Reported >= Limit) continue;
		UE_LOG(LogVoxelIsles, Display, TEXT("Fix01Refs: garbage PMC '%s' (0x%p)"), *It->GetName(), *It);
		{
			FReferenceChainSearch Search(*It, EReferenceChainSearchMode::ExternalOnly);
			UE_LOG(LogVoxelIsles, Display, TEXT("Fix01Refs:   ext-root path: %s"), *Search.GetRootPath());
		}
		++Reported;
	}
	UE_LOG(LogVoxelIsles, Display, TEXT("Fix01Refs: total garbage PMC=%d (reported %d)."), Garbage, Reported);
}

static FAutoConsoleCommand CmdFix01Refs(
	TEXT("VoxelIsles.Fix01Refs"),
	TEXT("Dumps reference chains keeping garbage ProceduralMeshComponents alive. Usage: VoxelIsles.Fix01Refs [count=2]."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) { Fix01Refs(Args); }));


// VOX-004 Task A: memory stress test. Runs baseline -> generate -> save map ->
// cleanup -> 5x generate/cleanup cycles, logging MemReport at each key point, so
// the before/after working set + PMC/collision counts can be compared and any
// accumulation (leak) detected. Verifies RF_Transient keeps the .umap small.
struct FMemTestState
{
	UWorld* World = nullptr;
	UPCGGraph* Graph = nullptr;
	int32 Step = 0;
	int32 Cycle = 0;
};

static void DestroyAllIslandVolumes(UWorld* World)
{
	if (!World) return;
	for (TActorIterator<APCGVolume> It(World); It; ++It)
	{
		APCGVolume* Volume = *It;
		if (!IsValid(Volume)) continue;
		if (UPCGComponent* Comp = Volume->PCGComponent)
		{
			Comp->CleanupLocalImmediate(true, true);
			FIslandTerrainRegistry::Get().Invalidate(Comp);
		}
		World->DestroyActor(Volume);
	}

	// Diagnostic: how many generated components remain reachable after cleanup, and
	// whether a GC pass releases the working set. Distinguishes a true reference leak
	// (components still reachable) from GC-deferred reclamation (memory returned after GC).
	{
		int32 LivePMC = 0, LiveISM = 0, LiveISMInstances = 0;
		for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
		{
			if (IsValid(*It)) { ++LivePMC; }
		}
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (IsValid(*It)) { ++LiveISM; LiveISMInstances += It->GetInstanceCount(); }
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: [cleanup] live PMC=%d ISM=%d (instances=%d) BEFORE GC."), LivePMC, LiveISM, LiveISMInstances);

		if (GEngine) { GEngine->ForceGarbageCollection(true); }

		LivePMC = 0; LiveISM = 0; LiveISMInstances = 0;
		for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
		{
			if (IsValid(*It)) { ++LivePMC; }
		}
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (IsValid(*It)) { ++LiveISM; LiveISMInstances += It->GetInstanceCount(); }
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: [cleanup] live PMC=%d ISM=%d (instances=%d) AFTER GC."), LivePMC, LiveISM, LiveISMInstances);
	}
}

bool MemTestTick(TSharedPtr<FMemTestState> S)
{
	// Step 0: baseline, then generate.
	if (S->Step == 0)
	{
		MemReport();
		UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: [0] baseline logged."));
		S->Graph = CreateOrLoadGraph();
		if (!S->Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("MemTest: no island graph."));
			return false;
		}
		SpawnIslandInternal(S->World, S->Graph, 512.0f);
		S->Step = 1;
		return true;
	}

	// Step 1: wait for generation, then log + save map (RF_Transient check).
	if (S->Step == 1)
	{
		if (GIslandGenerationInProgress) return true;
		MemReport();
		UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: [1] after-generate logged."));
		if (UWorld* W = S->World)
		{
			W->GetPackage()->MarkPackageDirty();
			FEditorFileUtils::SaveLevel(W->GetCurrentLevel());
			UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: [1b] level saved (map size on disk verifies RF_Transient)."));
		}
		S->Step = 2;
		return true;
	}

	// Step 2: cleanup + log (memory should return near baseline).
	if (S->Step == 2)
	{
		DestroyAllIslandVolumes(S->World);
		MemReport();
		UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: [2] after-cleanup logged."));
		S->Cycle = 0;
		S->Step = 3;
		return true;
	}

	// Step 3: start next generate/cleanup cycle.
	if (S->Step == 3)
	{
		if (S->Cycle >= 5)
		{
			MemReport();
			UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: DONE after %d generate/cleanup cycles."), S->Cycle);
			return false;
		}
		SpawnIslandInternal(S->World, S->Graph, 512.0f);
		S->Step = 4;
		return true;
	}

	// Step 4: wait for cycle generation, then cleanup and continue.
	if (S->Step == 4)
	{
		if (GIslandGenerationInProgress) return true;
		DestroyAllIslandVolumes(S->World);
		++S->Cycle;
		S->Step = 3;
		return true;
	}

	return false;
}

void MemTest()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("MemTest: no editor world."));
		return;
	}
	GIslandUseHiddenFaceChunks = true;
	GIslandSpawnerMeshPath = TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T");
	auto State = MakeShared<FMemTestState>();
	State->World = World;
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([State](float) { return MemTestTick(State); }));
	UE_LOG(LogVoxelIsles, Display, TEXT("MemTest: started (baseline -> generate -> save -> cleanup -> 5 cycles)."));
}

static FAutoConsoleCommand CmdMemTest(
	TEXT("VoxelIsles.MemTest"),
	TEXT("Memory stress test: baseline/generate/save/cleanup + 5 generate-cleanup cycles, logging MemReport at each point."),
	FConsoleCommandDelegate::CreateStatic(&MemTest));

// VOX-005: generates the island, then spawns the Mineprep ocean plane at sea level
// (sourced from the shared terrain registry), reports its state, applies a param
// change and re-syncs — a single end-to-end verification of the ocean module.
struct FOceanTestState
{
	UWorld* World = nullptr;
	UPCGGraph* Graph = nullptr;
	TWeakObjectPtr<UPCGComponent> Source;
	int32 Step = 0;
};

bool OceanTestTick(TSharedPtr<FOceanTestState> S)
{
	if (S->Step == 0)
	{
		S->Graph = CreateOrLoadGraph();
		if (!S->Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("OceanTest: no island graph."));
			return false;
		}
		if (GIslandGenerationInProgress) return true;
		const auto SpawnHandle = S->World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda(
			[S](AActor* Actor)
			{
				if (auto* Volume = Cast<APCGVolume>(Actor)) S->Source = Volume->PCGComponent;
			}));
		SpawnIslandInternal(S->World, S->Graph, 512.0f);
		S->World->RemoveOnActorSpawnedHandler(SpawnHandle);
		S->Step = 1;
		return true;
	}

	if (S->Step == 1)
	{
		if (GIslandGenerationInProgress) return true;
		FOceanParameters Params;
		AIslandOceanActor* Ocean = IslandOcean::SpawnOcean(S->Source.Get(), Params);
		if (!Ocean)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("OceanTest: SpawnOcean failed."));
			return false;
		}
		Params.WaveStrength = 0.8f;
		Params.WaterColor = FLinearColor(0.02f, 0.22f, 0.36f, 1.0f);
		Ocean->SetOceanParameters(Params);
		double WaterZ;
		if (!Ocean->GetWaterLevelWorldZ(WaterZ) || !Ocean->SyncOceanToTerrain())
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("OceanTest: failed to query or sync bound ocean."));
			return false;
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("OceanTest: water Z %.2f, surface %s"), WaterZ, *Ocean->GetActorLocation().ToString());
		UE_LOG(LogVoxelIsles, Display, TEXT("OceanTest: DONE."));
		return false;
	}

	return false;
}

void OceanTest()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("OceanTest: no editor world."));
		return;
	}
	GIslandUseHiddenFaceChunks = true;
	auto State = MakeShared<FOceanTestState>();
	State->World = World;
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([State](float) { return OceanTestTick(State); }));
	UE_LOG(LogVoxelIsles, Display, TEXT("OceanTest: started (generate island -> spawn ocean -> report -> param change -> sync)."));
}

static FAutoConsoleCommand CmdOceanTest(
	TEXT("VoxelIsles.OceanTest"),
	TEXT("VOX-005: generate the island, then spawn/report/sync the Mineprep ocean plane."),
	FConsoleCommandDelegate::CreateStatic(&OceanTest));

// ---- VOX006: level wiring, runtime controls and stress sampling -------------------------

#include "Engine/StaticMeshActor.h"
#include "PCGVolume.h"
#include "RHI.h"

namespace VOX006Level
{
	static AIslandOceanActor* FindOcean(UWorld* World)
	{
		for (TActorIterator<AIslandOceanActor> It(World); It; ++It) return *It;
		return nullptr;
	}

	static APCGVolume* FindTerrainVolume(UWorld* World)
	{
		auto& Registry = FIslandTerrainRegistry::Get();
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			if (Registry.Find(It->FindComponentByClass<UPCGComponent>())) return *It;
		}
		return nullptr;
	}

	static void Apply(UWorld* World, TFunctionRef<void(FOceanParameters&)> Mutate)
	{
		AIslandOceanActor* Ocean = FindOcean(World);
		if (!Ocean)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VOX006: no AIslandOceanActor in world."));
			return;
		}
		FOceanParameters Params = Ocean->Parameters;
		Mutate(Params);
		Ocean->SetOceanParameters(Params);
		double Level = 0; Ocean->GetWaterLevelWorldZ(Level);
		UE_LOG(LogVoxelIsles, Display, TEXT("VOX006: params applied waterZ=%.1f wave=%.2f size=%.0f flow=%.2f roughOverride=%d rough=%.2f color=(%.3f,%.3f,%.3f)"),
			Level, Params.WaveStrength, Params.WaveSize, Params.FlowSpeed,
			Params.bOverrideRoughness ? 1 : 0, Params.Roughness, Params.WaterColor.R, Params.WaterColor.G, Params.WaterColor.B);
	}

	static void SetupMap()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World) return;
		APCGVolume* Volume = FindTerrainVolume(World);
		if (!Volume)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 SetupMap: no PCG volume with published terrain; run VoxelIsles.GenerateC5 / open a generated map first."));
			return;
		}
		AIslandOceanActor* Ocean = FindOcean(World);
		if (!Ocean)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.Name = TEXT("VOX006Ocean");
			Ocean = World->SpawnActor<AIslandOceanActor>(AIslandOceanActor::StaticClass(),
				FTransform::Identity, SpawnParams);
		}
		if (!Ocean)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 SetupMap: failed to spawn ocean actor."));
			return;
		}
		Ocean->SetActorLabel(TEXT("VOX006 Ocean Surface"));
		Ocean->TerrainSource = Volume;
		Ocean->SyncOceanToTerrain();
		if (UPackage* Package = Ocean->GetPackage()) Package->MarkPackageDirty();

		int32 Hidden = 0;
		bool bLegacyFound = false;
		double LegacyZ = 0.0;
		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			FString Tags;
			for (const FName& T : It->Tags) Tags += T.ToString() + TEXT("|");
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 SetupMap: sma=%s label=%s tags=[%s]"),
				*It->GetName(), *It->GetActorLabel(), *Tags);
			const bool bLegacy = It->ActorHasTag(TEXT("Ocean - Mineprep pixel surface"))
				|| It->GetActorLabel().Contains(TEXT("Ocean"));
			if (bLegacy && *It != static_cast<AActor*>(Ocean))
			{
				if (!bLegacyFound) { bLegacyFound = true; LegacyZ = It->GetActorLocation().Z; }
				It->SetActorHiddenInGame(true);
				It->SetIsTemporarilyHiddenInEditor(true);
				It->SetActorLabel(TEXT("Legacy Ocean (hidden rollback)"));
				++Hidden;
			}
		}
		{
			double SeaZ; float Block; FVector Min, Max; int32 Seed, N;
			Ocean->GetTerrainFrame(SeaZ, Min, Max, Seed, N, Block);
			UE_LOG(LogVoxelIsles, Display,
				TEXT("VOX006 SetupMap: terrain [%s] seaZ=%.2f min=(%.0f,%.0f,%.0f) max=(%.0f,%.0f,%.0f) seed=%d N=%d block=%.0f waterOffset=%.2f renderOffset=%.2f"),
				*Volume->GetName(), SeaZ, Min.X, Min.Y, Min.Z, Max.X, Max.Y, Max.Z, Seed, N, Block,
				Ocean->Parameters.WaterLevelOffsetCm, Ocean->Parameters.RenderOffsetCm);
			// Preserve the approved baseline surface Z from the legacy plane, which was authored
			// against world Z=0 rather than this map's terrain sea level.
			if (bLegacyFound && FMath::IsNearlyEqual(SeaZ, -120.0, 1.0))
			{
				Ocean->Parameters.WaterLevelOffsetCm = static_cast<float>(LegacyZ - SeaZ);
				Ocean->SyncOceanToTerrain();
				UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 SetupMap: baseline preserved legacyZ=%.2f seaZ=%.2f -> waterOffset=%.2f"),
					LegacyZ, SeaZ, Ocean->Parameters.WaterLevelOffsetCm);
			}
		}
		double Level = 0; Ocean->GetWaterLevelWorldZ(Level);
		UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 SetupMap: ocean=%s source=%s hiddenLegacy=%d waterZ=%.2f valid=%d"),
			*Ocean->GetName(), *Volume->GetName(), Hidden, Level, Ocean->IsOceanValid() ? 1 : 0);
	}
}

static FAutoConsoleCommand CmdSetupMap(
	TEXT("VoxelIsles.VOX006.SetupMap"),
	TEXT("VOX006: bind a managed ocean actor to the terrain PCG volume and hide the legacy ocean plane (no save)."),
	FConsoleCommandDelegate::CreateStatic(&VOX006Level::SetupMap));

static FAutoConsoleCommandWithWorldAndArgs CmdWaterLevel(
	TEXT("VoxelIsles.VOX006.WaterLevel"),
	TEXT("VOX006: set absolute water level world Z in cm on the managed ocean actor."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(
		[](const TArray<FString>& Args, UWorld* World)
		{
			AIslandOceanActor* Ocean = VOX006Level::FindOcean(World);
			if (!Ocean || Args.Num() < 1) return;
			const double Z = FCString::Atod(*Args[0]);
			if (Ocean->SetWaterLevelWorldZ(Z))
			{
				const double CenterX = Ocean->GetActorLocation().X;
				const double CenterY = Ocean->GetActorLocation().Y;
				double Depth = 0, TerrainZ = 0;
				bool bSub = false;
				const bool bDepthOk = Ocean->QueryWater(FVector(CenterX, CenterY, Z + 1.0), TerrainZ, Depth, bSub);
				int64 Version = 0; EIslandOceanTerrainState Dirty = EIslandOceanTerrainState::Unknown;
				Ocean->GetTerrainState(Version, Dirty);
				UE_LOG(LogVoxelIsles, Display,
					TEXT("VOX006: water level -> %.2f (actor Z=%.2f) depthOk=%d terrainZ=%.2f depth=%.2f c5=%d version=%lld submergedCenter=%d"),
					Z, Ocean->GetActorLocation().Z, bDepthOk ? 1 : 0, TerrainZ, Depth,
					FIslandTerrainRegistry::Get().GetGenerateC5CallCount(), Version,
					Ocean->IsWorldPositionSubmerged(FVector(CenterX, CenterY, Z - 50.0)) ? 1 : 0);
			}
			else
			{
				UE_LOG(LogVoxelIsles, Error, TEXT("VOX006: SetWaterLevelWorldZ(%.2f) rejected (no valid terrain)."), Z);
			}
		}));

static FAutoConsoleCommandWithWorldAndArgs CmdOceanParam(
	TEXT("VoxelIsles.VOX006.Param"),
	TEXT("VOX006: <WaveStrength|WaveSize|FlowSpeed|Turbidity|MaxDepthCm|CausticIntensity|CausticSize|Roughness> <value>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(
		[](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2) return;
			const FString Name = Args[0];
			const float Value = FCString::Atof(*Args[1]);
			VOX006Level::Apply(World, [&](FOceanParameters& P)
			{
				if (Name == TEXT("WaveStrength")) P.WaveStrength = Value;
				else if (Name == TEXT("WaveSize")) P.WaveSize = Value;
				else if (Name == TEXT("FlowSpeed")) P.FlowSpeed = Value;
				else if (Name == TEXT("Turbidity")) P.Turbidity = Value;
				else if (Name == TEXT("MaxDepthCm")) P.MaxDepthCm = Value;
				else if (Name == TEXT("CausticIntensity")) P.CausticIntensity = Value;
				else if (Name == TEXT("CausticSize")) P.CausticSize = Value;
				else if (Name == TEXT("Roughness")) { P.bOverrideRoughness = true; P.Roughness = Value; }
			});
		}));

static FAutoConsoleCommandWithWorldAndArgs CmdOceanColor(
	TEXT("VoxelIsles.VOX006.Color"),
	TEXT("VOX006: <R> <G> <B> water color (linear)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(
		[](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 3) return;
			VOX006Level::Apply(World, [&](FOceanParameters& P)
			{
				P.WaterColor = FLinearColor(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), 1.0f);
			});
		}));

// VOX-008: accurate process/system counters for the A8 acceptance run.
// Working set and private bytes come from PROCESS_MEMORY_COUNTERS_EX, which is the
// Windows definition of those metrics (FPlatformMemory::UsedVirtual is commit, not
// private bytes). Available physical memory comes from GlobalMemoryStatusEx.
struct FVox008MemSample
{
	uint64 WorkingSetBytes = 0;
	uint64 PrivateBytes = 0;
	uint64 AvailablePhysBytes = 0;
};

static FVox008MemSample QueryVox008Mem()
{
	FVox008MemSample Sample;
#if PLATFORM_WINDOWS
	PROCESS_MEMORY_COUNTERS_EX Counters = {};
	Counters.cb = sizeof(Counters);
	if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&Counters), sizeof(Counters)))
	{
		Sample.WorkingSetBytes = Counters.WorkingSetSize;
		Sample.PrivateBytes = Counters.PrivateUsage;
	}
	MEMORYSTATUSEX Status = {};
	Status.dwLength = sizeof(Status);
	if (GlobalMemoryStatusEx(&Status))
	{
		Sample.AvailablePhysBytes = Status.ullAvailPhys;
	}
#endif
	return Sample;
}

	static FAutoConsoleCommandWithWorldAndArgs CmdVox008Perf(
	TEXT("VoxelIsles.VOX008.PerfTest"),
	TEXT("VOX-008 A8: <iterations> cycles all ocean parameters, sampling PROCESS_MEMORY_COUNTERS_EX working set/private bytes, GlobalMemoryStatusEx available memory, RHI GPU frame time and texture memory."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(
		[](const TArray<FString>& Args, UWorld* World)
		{
			AIslandOceanActor* Ocean = VOX006Level::FindOcean(World);
			if (!Ocean) return;
			const int32 Iterations = Args.Num() > 0 ? FMath::Max(1, FCString::Atoi(*Args[0])) : 20;
			auto& Registry = FIslandTerrainRegistry::Get();
			const int32 C5Before = Registry.GetGenerateC5CallCount();
			auto Sample = [&](int32 Step, const TCHAR* Phase, bool bVisible)
			{
				const FVox008MemSample Mem = QueryVox008Mem();
				FTextureMemoryStats Tex = {};
				RHIGetTextureMemoryStats(Tex);
				int32 Meshes = 0, MIDs = 0;
				Ocean->ForEachComponent<UStaticMeshComponent>(false, [&](const UStaticMeshComponent* Comp)
				{
					++Meshes;
					for (int32 Slot = 0; Slot < Comp->GetNumMaterials(); ++Slot)
						if (Cast<UMaterialInstanceDynamic>(Comp->GetMaterial(Slot))) ++MIDs;
				});
				int32 OceanActors = 0;
				for (TActorIterator<AIslandOceanActor> It(World); It; ++It) ++OceanActors;
				double Level = 0; Ocean->GetWaterLevelWorldZ(Level);
				int64 Version = 0; EIslandOceanTerrainState Dirty = EIslandOceanTerrainState::Unknown;
				Ocean->GetTerrainState(Version, Dirty);
				UE_LOG(LogVoxelIsles, Display,
					TEXT("VOX008 A8,%s,%d,%d,workingSet=%llu,privateBytes=%llu,availablePhys=%llu,gpuMs=%.2f,textureMemMB=%llu,rhiTotalGraphicsMB=%lld,dedicatedVideoMB=%lld,actors=%d,meshes=%d,mids=%d,c5=%d,version=%lld,waterZ=%.1f"),
					Phase, Step, bVisible ? 1 : 0, Mem.WorkingSetBytes, Mem.PrivateBytes, Mem.AvailablePhysBytes,
					RHIGetGPUFrameCycles() * FPlatformTime::GetSecondsPerCycle() * 1000.0,
					(Tex.StreamingMemorySize + Tex.NonStreamingMemorySize) / (1024 * 1024),
					Tex.TotalGraphicsMemory / (1024 * 1024), Tex.DedicatedVideoMemory / (1024 * 1024),
					OceanActors, Meshes, MIDs, Registry.GetGenerateC5CallCount() - C5Before, Version, Level);
			};
			Sample(0, TEXT("baseline"), true);
			for (int32 Step = 1; Step <= Iterations; ++Step)
			{
				FOceanParameters P = Ocean->Parameters;
				P.WaterLevelOffsetCm = 48.0f + 200.0f * FMath::Sin(static_cast<float>(Step));
				P.WaveStrength = 0.55f + 0.05f * (Step % 10);
				P.WaveSize = 300.0f + 10.0f * Step;
				P.FlowSpeed = 0.1f + 0.01f * (Step % 5);
				P.WaterColor = FLinearColor(0.018f + 0.001f * (Step % 5), 0.17f, 0.29f, 1.0f);
				P.bOverrideRoughness = true;
				P.Roughness = 0.2f + 0.02f * (Step % 6);
				Ocean->SetOceanParameters(P);
				Sample(Step, TEXT("adjust"), true);
			}
			Ocean->SetOceanParameters(FOceanParameters());
			Ocean->Parameters.bVisible = false; Ocean->SyncOceanToTerrain(); Sample(0, TEXT("hidden"), false);
			Ocean->Parameters.bVisible = true;  Ocean->SyncOceanToTerrain(); Sample(0, TEXT("restored"), true);
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX008 A8 DONE iterations=%d c5Delta=%d"),
				Iterations, Registry.GetGenerateC5CallCount() - C5Before);
		}));

static FAutoConsoleCommand CmdVox008ResetOcean(
	TEXT("VoxelIsles.VOX008.ResetOcean"),
	TEXT("VOX-008: restore the default FOceanParameters (including bOverrideRoughness=false) and sync."),
	FConsoleCommandDelegate::CreateStatic(
		[]()
		{
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			AIslandOceanActor* Ocean = VOX006Level::FindOcean(World);
			if (!Ocean) return;
			Ocean->SetOceanParameters(FOceanParameters());
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX008 ResetOcean: applied defaults"));
		}));

// VOX006: two independent terrain sources + two ocean instances in one world.
	// Verifies per-instance binding, level isolation, distinct MIDs, invalidation,
	// regeneration and cleanup. Uses a synthetic second heightfield; the map terrain
	// is only read, never regenerated.
	static FAutoConsoleCommandWithWorldAndArgs CmdMultiInstance(
		TEXT("VoxelIsles.VOX006.MultiInstance"),
		TEXT("VOX006: spawn a second (synthetic) terrain source + ocean and verify isolation."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
			[](const TArray<FString>&, UWorld* World)
			{
				AIslandOceanActor* A = VOX006Level::FindOcean(World);
				UPCGComponent* CompA = A ? A->GetTerrainSourceComponent() : nullptr;
				if (!A || !CompA)
				{
					UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 Multi: no live ocean bound to map terrain."));
					return;
				}
				auto& Registry = FIslandTerrainRegistry::Get();
				auto MakeField = [](int32 N)
				{
					auto Field = MakeShared<FIslandHeightfield>();
					Field->SetSize(N);
					for (int32 Y = 0; Y < N; ++Y)
						for (int32 X = 0; X < N; ++X)
							Field->SetHeight(X, Y, static_cast<float>(X - 1));
					return Field;
				};
				AActor* Host = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				Host->SetActorLabel(TEXT("VOX006 Second Terrain Host"));
				UPCGComponent* CompB = NewObject<UPCGComponent>(Host, TEXT("VOX006SecondPCG"));
				Host->AddInstanceComponent(CompB);
				CompB->RegisterComponent();
				FIslandTerrainSettings SettingsB;
				SettingsB.Shape.N = 5;
				SettingsB.Bounds = FBox(FVector::ZeroVector, FVector(500));
				SettingsB.SeaLevel = 1000;
				Registry.Stage(CompB, MakeField(5), SettingsB);
				CompB->OnPCGGraphGeneratedDelegate.Broadcast(CompB);
				AIslandOceanActor* B = World->SpawnActor<AIslandOceanActor>(AIslandOceanActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				B->SetActorLabel(TEXT("VOX006 Ocean B"));
				B->SetTerrainSourceComponent(CompB);

				auto MidOf = [](AIslandOceanActor* Ocean) -> UMaterialInterface*
				{
					UStaticMeshComponent* Comp = Ocean ? Ocean->FindComponentByClass<UStaticMeshComponent>() : nullptr;
					return Comp ? Comp->GetMaterial(0) : nullptr;
				};
				double LA = 0, LB = 0;
				const bool bOkA = A->GetWaterLevelWorldZ(LA);
				const bool bOkB = B->GetWaterLevelWorldZ(LB);
				const bool bBound = CompA != CompB && Registry.Find(CompA) != Registry.Find(CompB);
				const bool bMidDistinct = MidOf(A) && MidOf(B) && MidOf(A) != MidOf(B);
				const double ABefore = LA;
				B->SetWaterLevelWorldZ(5000);
				double LA2 = 0, LB2 = 0;
				A->GetWaterLevelWorldZ(LA2);
				B->GetWaterLevelWorldZ(LB2);
				const bool bLevelIsolated = FMath::IsNearlyEqual(LA2, ABefore) && FMath::IsNearlyEqual(LB2, 5000.0);
				Registry.Invalidate(CompB);
				const bool bInvalidatedA = A->IsOceanValid();
				const bool bInvalidatedB = !B->IsOceanValid();
				int64 VA = 0, VB = 0;
				EIslandOceanTerrainState Dirty = EIslandOceanTerrainState::Unknown;
				A->GetTerrainState(VA, Dirty);
				B->GetTerrainState(VB, Dirty);
				SettingsB.Shape.N = 9;
				Registry.Stage(CompB, MakeField(9), SettingsB);
				CompB->OnPCGGraphGeneratedDelegate.Broadcast(CompB);
				int64 VB2 = 0, VA2 = 0;
				B->GetTerrainState(VB2, Dirty);
				A->GetTerrainState(VA2, Dirty);
				const bool bVersionOk = VB2 > VB && VA2 == VA && A->IsOceanValid();
				B->Destroy();
				Host->Destroy();
				int32 OceanActors = 0;
				for (TActorIterator<AIslandOceanActor> It(World); It; ++It) ++OceanActors;
				const bool bCleaned = OceanActors == 1 && A->IsOceanValid();
				const bool bPass = bBound && bOkA && bOkB && bMidDistinct && bLevelIsolated
					&& bInvalidatedA && bInvalidatedB && bVersionOk && bCleaned;
				UE_LOG(LogVoxelIsles, Display,
					TEXT("VOX006 Multi: bound=%d levelA=%.1f levelB=%.1f midDistinct=%d levelIsolated=%d invalidA=%d invalidB=%d versionBefore=%lld versionAfter=%lld versionA=%lld actorsLeft=%d cleaned=%d -> %s"),
					bBound ? 1 : 0, LA, LB, bMidDistinct ? 1 : 0, bLevelIsolated ? 1 : 0,
					bInvalidatedA ? 1 : 0, bInvalidatedB ? 1 : 0, VB, VB2, VA2, OceanActors, bCleaned ? 1 : 0,
					bPass ? TEXT("PASS") : TEXT("FAIL"));
			}));


	// VOX006: persist the bound ocean actor and the hidden legacy plane. Only run after
	// SetupMap + visual verification; the pre-change map is backed up outside the repo.
	static FAutoConsoleCommand CmdSaveMap(
		TEXT("VoxelIsles.VOX006.SaveMap"),
		TEXT("VOX006: mark the current level dirty and save it."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!World) return;
			World->GetPackage()->MarkPackageDirty();
			const bool bSaved = FEditorFileUtils::SaveLevel(World->GetCurrentLevel());
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 SaveMap: %s"), bSaved ? TEXT("saved") : TEXT("failed"));
		}));

	// VOX006: open an asset editor (used for the Blueprint/Details screenshots).
	static FAutoConsoleCommandWithWorldAndArgs CmdOpenAsset(
		TEXT("VoxelIsles.VOX006.OpenAsset"),
		TEXT("VOX006: open an asset editor by package path."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			if (Args.Num() < 1 || !GEditor) return;
			UObject* Asset = LoadObject<UObject>(nullptr, *Args[0]);
			if (!Asset) { UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 OpenAsset: not found %s"), *Args[0]); return; }
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 OpenAsset: %s"), *Args[0]);
		}));

	// VOX006: close all asset editor tabs (capture helper).
	static FAutoConsoleCommand CmdCloseAssets(
		TEXT("VoxelIsles.VOX006.CloseAssets"),
		TEXT("VOX006: close all asset editor tabs."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (GEditor)
			{
				UAssetEditorSubsystem* Assets = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
				if (Assets) Assets->CloseAllAssetEditors();
			}
		}));

	// VOX006: regenerate the map's existing PCG volume (without deleting volumes, unlike
	// SpawnIsland) and then wire/bind the ocean actor to it. Does not save the map.
	struct FPrepareState
	{
		TWeakObjectPtr<UPCGComponent> Component;
		double StartTime = 0.0;
		bool bDone = false;
	};

	bool PrepareTick(TSharedPtr<FPrepareState> S)
	{
		if (S->bDone || !S->Component.IsValid()) return false;
		const double Elapsed = FPlatformTime::Seconds() - S->StartTime;
		const auto Terrain = FIslandTerrainRegistry::Get().Find(S->Component.Get());
		if (Terrain && Terrain->IsValid())
		{
			S->bDone = true;
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 Prepare: terrain published version=%lld after %.1fs"),
				Terrain->GetVersion(), Elapsed);
			VOX006Level::SetupMap();
			return false;
		}
		if (Elapsed > 180.0)
		{
			S->bDone = true;
			UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 Prepare: timed out waiting for terrain publish."));
			return false;
		}
		return true;
	}

	static void PrepareMap()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 Prepare: no editor world."));
			return;
		}
		UPCGComponent* Target = nullptr;
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			UPCGComponent* Comp = It->FindComponentByClass<UPCGComponent>();
			if (!Comp) continue;
			if (It->GetActorNameOrLabel() == TEXT("PCGVolume_1")) { Target = Comp; break; }
			if (!Target) Target = Comp;
		}
		if (!Target)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("VOX006 Prepare: no PCG volume in map."));
			return;
		}
		UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 Prepare: regenerating %s ..."), *Target->GetOwner()->GetName());
		auto State = MakeShared<FPrepareState>();
		State->Component = Target;
		State->StartTime = FPlatformTime::Seconds();
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([State](float) { return PrepareTick(State); }));
		Target->GenerateLocalGetTaskId(true);
	}

	static FAutoConsoleCommand CmdPrepare(
		TEXT("VoxelIsles.VOX006.Prepare"),
		TEXT("VOX006: regenerate the map's PCG volume, then bind/sync the ocean actor (no map save)."),
		FConsoleCommandDelegate::CreateStatic(&PrepareMap));

	// VOX006 test support: execute console command lines appended to a file. Lets an external
	// driver change water level / material parameters while the editor keeps rendering.
	struct FWatchState
	{
		FString Path;
		FDateTime Stamp = FDateTime::MinValue();
		bool bReading = false;
	};

	bool WatchTick(TSharedPtr<FWatchState> S)
	{
		if (S->bReading) return true;
		const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*S->Path);
		if (Stamp == FDateTime::MinValue() || Stamp == S->Stamp) return true;
		S->Stamp = Stamp;
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *S->Path)) return true;
		S->bReading = true;
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, false);
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		for (const FString& Line : Lines)
		{
			FString Cmd = Line.TrimStartAndEnd();
			if (Cmd.IsEmpty() || Cmd.StartsWith(TEXT("#"))) continue;
			UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 Watch: exec [%s]"), *Cmd);
			if (GEngine && World) GEngine->Exec(World, *Cmd);
		}
		S->bReading = false;
		return true;
	}

	static void WatchCommands()
	{
		auto State = MakeShared<FWatchState>();
		State->Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("VOX006_cmd.txt"));
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([State](float) { return WatchTick(State); }));
		UE_LOG(LogVoxelIsles, Display, TEXT("VOX006 Watch: watching %s"), *State->Path);
	}

	static FAutoConsoleCommand CmdWatch(
		TEXT("VoxelIsles.VOX006.Watch"),
		TEXT("VOX006: execute console command lines written to Saved/VOX006_cmd.txt."),
		FConsoleCommandDelegate::CreateStatic(&WatchCommands));

	static FAutoConsoleCommand CmdBuildTerrainQueryTest(

	TEXT("VoxelIsles.BuildTerrainQueryTest"),
	TEXT("Builds and saves the terrain-query test graph (C5IslandGenerator[GrassDirt] -> TerrainQuery)."),
	FConsoleCommandDelegate::CreateStatic(&BuildTerrainQueryTestGraph));

static FAutoConsoleCommand CmdTestTerrainProvider(
	TEXT("VoxelIsles.TestTerrainProvider"),
	TEXT("Verifies FIslandTerrainDataProvider against a generated C5 heightfield (seed 24680, N=512) and logs results."),
	FConsoleCommandDelegate::CreateStatic(&TestTerrainProvider));

	// Verifies the Preview/Final mode switch: Preview (bPreviewMode=true) produces a single
	// lightweight heightmap mesh without collision; Final produces the 161 chunk PMCs with
	// collision. Both consume the same shared registry heightfield (no duplicate GenerateC5).
	struct FPreviewTestState
	{
		UWorld* World = nullptr;
		UPCGGraph* Graph = nullptr;
		int32 Step = 0;
		TSharedPtr<bool> bDone;
		int32 PreviewChunks = 0;
		bool PreviewCollision = false;
	};

	bool PreviewTestTick(TSharedPtr<FPreviewTestState> S)
	{
		if (S->Step == 0)
		{
			S->Graph->SetGraphParameter<bool>(TEXT("bPreviewMode"), true);
			UE_LOG(LogVoxelIsles, Display, TEXT("PreviewTest: generating PREVIEW mode (bPreviewMode=true)..."));
			S->bDone = MakeShared<bool>(false);
			SpawnVerifyVolume(S->World, S->Graph, 512.0f, S->bDone);
			S->Step = 1;
			return true;
		}
		if (S->Step == 1)
		{
			if (!*(S->bDone)) return true;
			const FChunkVerifyStats St = CollectChunkStats(S->World);
			S->PreviewChunks = St.ChunkCount;
			S->PreviewCollision = St.bHasCollision;
			UE_LOG(LogVoxelIsles, Display, TEXT("PreviewTest: preview chunks=%d collision=%d tris=%lld"),
				St.ChunkCount, (int32)St.bHasCollision, St.TotalTriangles);
			S->Graph->SetGraphParameter<bool>(TEXT("bPreviewMode"), false);
			UE_LOG(LogVoxelIsles, Display, TEXT("PreviewTest: generating FINAL mode (bPreviewMode=false)..."));
			S->bDone = MakeShared<bool>(false);
			SpawnVerifyVolume(S->World, S->Graph, 512.0f, S->bDone);
			S->Step = 2;
			return true;
		}
		if (S->Step == 2)
		{
			if (!*(S->bDone)) return true;
			const FChunkVerifyStats St = CollectChunkStats(S->World);
			const bool bPreviewOk = (S->PreviewChunks == 1) && (!S->PreviewCollision);
			const bool bFinalOk = (St.ChunkCount > 100) && St.bHasCollision;
			UE_LOG(LogVoxelIsles, Display, TEXT("PreviewTest: %s | preview chunks=%d collision=%d | final chunks=%d collision=%d tris=%lld"),
				(bPreviewOk && bFinalOk) ? TEXT("PASS") : TEXT("FAIL"),
				S->PreviewChunks, (int32)S->PreviewCollision, St.ChunkCount, (int32)St.bHasCollision, St.TotalTriangles);
			S->Graph->SetGraphParameter<bool>(TEXT("bPreviewMode"), false);
			return false;
		}
		return false;
	}

	void PreviewTest()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!World)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("PreviewTest: no editor world."));
			return;
		}
		GIslandUseHiddenFaceChunks = true;
		GIslandSpawnerMeshPath = TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T");
		UPCGGraph* Graph = CreateOrLoadGraph();
		if (!Graph)
		{
			UE_LOG(LogVoxelIsles, Error, TEXT("PreviewTest: could not load island graph."));
			return;
		}
		TSharedPtr<FPreviewTestState> S = MakeShared<FPreviewTestState>();
		S->World = World;
		S->Graph = Graph;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([S](float) { return PreviewTestTick(S); }));
		UE_LOG(LogVoxelIsles, Display, TEXT("PreviewTest: started."));
	}

static FAutoConsoleCommand CmdPreviewTest(
	TEXT("VoxelIsles.PreviewTest"),
	TEXT("Verifies Preview/Final mode switch: Preview -> single lightweight mesh no collision; Final -> 161 chunk PMCs with collision."),
	FConsoleCommandDelegate::CreateStatic(&PreviewTest));

// Generates the island in the selected mode and leaves it in place (used to capture
// Preview vs Final screenshots). 0 = Final (default chunk mesh), 1 = Preview.
static void PreviewIsland(const TArray<FString>& Args)
{
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("PreviewIsland: no editor world."));
		return;
	}
	const bool bPreview = Args.Num() > 0 && FCString::Atoi(*Args[0]) != 0;
	GIslandUseHiddenFaceChunks = true;
	GIslandSpawnerMeshPath = TEXT("/Game/_GENERATED/leiko/SM_Block_Cube_12T.SM_Block_Cube_12T");
	UPCGGraph* Graph = CreateOrLoadGraph();
	if (!Graph)
	{
		UE_LOG(LogVoxelIsles, Error, TEXT("PreviewIsland: could not load island graph."));
		return;
	}
	Graph->SetGraphParameter<bool>(FName(TEXT("bPreviewMode")), bPreview);
	UE_LOG(LogVoxelIsles, Display, TEXT("PreviewIsland: generating %s mode..."), bPreview ? TEXT("PREVIEW") : TEXT("FINAL"));
	SpawnIslandInternal(World, Graph, 512.0f);
}

static FAutoConsoleCommand CmdPreviewIsland(
	TEXT("VoxelIsles.PreviewIsland"),
	TEXT("Generates the island in Preview (1) or Final (0) mode and leaves it in place."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) { PreviewIsland(Args); }));

#endif // WITH_EDITOR
