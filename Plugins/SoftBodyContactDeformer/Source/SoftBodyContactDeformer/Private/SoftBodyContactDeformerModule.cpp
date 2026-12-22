#include "SoftBodyContactDeformerModule.h"
#include "Interfaces/IPluginManager.h"
#include "ShaderCore.h"

IMPLEMENT_MODULE(FSoftBodyContactDeformerModule, SoftBodyContactDeformer)

void FSoftBodyContactDeformerModule::StartupModule()
{
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("SoftBodyContactDeformer"));
	AddShaderSourceDirectoryMapping(TEXT("/Plugin/SoftBodyContactDeformer"), Plugin->GetBaseDir() / TEXT("Shaders"));
}
