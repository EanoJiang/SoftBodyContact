#pragma once
#include "SoftContactTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SoftContactTopologyBuilder.generated.h"

UCLASS()
class SOFTBODYCONTACTDEFORMER_API USoftContactTopologyBuilder : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static FSoftContactLodPtr Build(USkeletalMesh* Mesh, int32 LodIndex, const FSoftContactSolverSettings& Settings,
		bool UseColors, const TArray<FString>& Exclusions, const FString& ProfilePath, FString* Report = nullptr);

	UFUNCTION(BlueprintCallable, Category="Soft Contact")
	static bool FitCollar(USkeletalMesh* FaceMesh,USkeletalMesh* BodyMesh,FString Path);
    UFUNCTION(BlueprintCallable, Category="Soft Contact")
    static bool ImportSubdivision(USkeletalMesh* Mesh,FString Path);
    UFUNCTION(BlueprintCallable, Category="Soft Contact")
    static bool ExportWireData(USkeletalMesh* Mesh,FString Path);
    UFUNCTION(BlueprintCallable, Category="Soft Contact")
    static FString InspectTopology(USkeletalMesh* Mesh, int32 LodIndex, FString ProfileRelativePath);
};

