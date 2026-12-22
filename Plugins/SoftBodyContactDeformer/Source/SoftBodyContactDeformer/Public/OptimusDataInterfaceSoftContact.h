#pragma once
#include "OptimusComputeDataInterface.h"
#include "ComputeFramework/ComputeDataProvider.h"
#include "OptimusDataInterfaceSoftContact.generated.h"

UCLASS(Category=ComputeFramework)
class SOFTBODYCONTACTDEFORMER_API UOptimusSoftContactDataInterface : public UOptimusComputeDataInterface
{
	GENERATED_BODY()
public:
	FString GetDisplayName() const override { return TEXT("SoftContact"); }
	TCHAR const* GetClassName() const override { return TEXT("SoftContact"); }
	bool CanSupportUnifiedDispatch() const override { return true; }
	TArray<FOptimusCDIPinDefinition> GetPinDefinitions() const override;
	TSubclassOf<UActorComponent> GetRequiredComponentClass() const override;
	UClass* GetBindingType() const override;
	void GetSupportedInputs(TArray<FShaderFunctionDefinition>& OutFunctions) const override;
	void GetShaderParameters(const TCHAR*, FShaderParametersMetadataBuilder&, FShaderParametersMetadataAllocations&) const override;
	const TCHAR* GetShaderVirtualPath() const override;
	void GetShaderHash(FString&) const override;
	void GetHLSL(FString&,const FString&) const override;
	UComputeDataProvider* CreateDataProvider() const override;
};

UCLASS(EditInlineNew)
class SOFTBODYCONTACTDEFORMER_API UOptimusSoftContactDataProvider : public UComputeDataProvider
{
	GENERATED_BODY()
public:
	void Initialize(const UComputeDataInterface*, UObject* InBinding, uint64, uint64) override;
	FComputeDataProviderRenderProxy* GetRenderProxy() override;
private:
	TWeakObjectPtr<USkinnedMeshComponent> Component;
	TWeakObjectPtr<USkeletalMesh> Asset;
	TArray<TSharedPtr<struct FSoftContactGpuLod, ESPMode::ThreadSafe>> Lods;
};
