#include "DirectXShaderCompiler.h"

#include "Core.h"
#include "Shared/DLLLoader.h"
#include "Shared/Log.h"
#include "String/IString.h"

#include <dxcapi.h>

namespace Immortal
{

#ifdef _WIN32
template <class T>
using CComPtr = Microsoft::WRL::ComPtr<T>;
#else
using ::CComPtr;
#endif

static inline const wchar_t *GetShaderTarget(ShaderStage stage)
{
    switch (stage)
    {
        case ShaderStage::Vertex:
            return L"vs_6_1";
        case ShaderStage::Pixel:
            return L"ps_6_1";
        case ShaderStage::Compute:
            return L"cs_6_1";
		case ShaderStage::Mesh:
			return L"ms_6_5";
		case ShaderStage::WorkGraph:
			return L"lib_6_8";
        default:
            return nullptr;
    }
}

DirectXShaderCompiler::DirectXShaderCompiler() :
    dxc{},
    utils{},
    compiler{}
{
#ifdef _WIN32
    static const std::string dxcLib = "dxcompiler.dll";
#elif defined(__APPLE__)
    static const std::string dxcLib = "libdxcompiler.dylib";
#else
    static const std::string dxcLib = "./libdxcompiler.so";
#endif
    dxc = dxcLib;
    if (!dxc)
    {
		LOG::ERR("Failed to load {}, please check if there is DirectXShaderCompiler installed!", dxcLib);
    }
    auto pDxcCreateInstance = dxc.GetFunc<decltype(&DxcCreateInstance)>("DxcCreateInstance");
    if (!pDxcCreateInstance)
    {
		LOG::ERR("Failed to get handle to DxcCreateInstance!");
		return;
    }

    if (FAILED(pDxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))
    {
		LOG::ERR("Failed to init DirectX Shader Compiler");
		return;
    }

    if (FAILED(pDxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils))))
    {
	   LOG::ERR("Could not init DXC Utiliy");
        return;
    }
}

DirectXShaderCompiler::~DirectXShaderCompiler()
{
    if (compiler)
    {
		compiler->Release();
		compiler = nullptr;
    }
    if (utils)
    {
		utils->Release();
		compiler = nullptr;
    }
}

bool DirectXShaderCompiler::Compile(const std::string     &name,
				                    ShaderSourceType       sourceType,
	                                ShaderBinaryType       binaryType,
	                                ShaderStage            stage,
	                                uint32_t               size,
	                                const char            *data,
	                                const std::string     &entryPoint,
	                                std::vector<uint8_t>  &binary,
	                                std::string           &error,
				                    const ShaderMacro     *pMacro,
		                            uint32_t               numMacro,
		                            bool                   vulkanDescriptorBindings,
                                    bool                   storageImageWithoutFormat)
{
	std::wstring lEntryPoint = {entryPoint.begin(), entryPoint.end()};
    std::vector<LPCWSTR> arguments = {
        L"name",
	    L"-E", lEntryPoint.c_str(),
        L"-T", GetShaderTarget(stage),
    };
    CComPtr<IDxcIncludeHandler> includes;
    if (binaryType == ShaderBinaryType::SPIRV)
    {
        arguments.emplace_back(L"-I");
        arguments.emplace_back(L"Assets/Shaders/hlsl");
        if (FAILED(utils->CreateDefaultIncludeHandler(&includes)))
        {
            error = "Cannot create the HLSL include handler.";
            return false;
        }
		arguments.emplace_back(L"-fvk-use-scalar-layout");
		if (vulkanDescriptorBindings)
		{
			arguments.emplace_back(L"-fvk-s-shift");
			arguments.emplace_back(L"128");
			arguments.emplace_back(L"0");
		}
	}

	arguments.reserve(arguments.size() + numMacro * 2);

    std::vector<std::wstring> macros;
	macros.reserve(numMacro * 2);
    for (uint32_t i = 0; i < numMacro; i++)
    {
		std::wstring definition = String2WString(pMacro[i].name);
        if (pMacro[i].definition)
        {
			definition += L"=" + String2WString(pMacro[i].definition);
        }

		macros.emplace_back(std::move(definition));

		arguments.emplace_back(L"-D");
		arguments.emplace_back(macros.back().c_str());
    }

    if (binaryType == ShaderBinaryType::SPIRV)
    {
		arguments.emplace_back(L"-spirv");
        if (storageImageWithoutFormat)
        {
            // The bundled DXC 1.7 supports vk::image_format attributes but
            // predates -fspv-use-unknown-image-format. Only float RGBA image
            // declarations opt in; typed integer/atomic buffers stay typed.
            arguments.emplace_back(L"-D");
            arguments.emplace_back(L"IMMORTAL_FLEXIBLE_STORAGE_IMAGE_FORMATS=1");
        }
    }

    DxcBuffer buffer = {
	    buffer.Ptr      = data,
	    buffer.Size     = size,
	    buffer.Encoding = DXC_CP_ACP
    };

    CComPtr<IDxcOperationResult> result{nullptr};
    auto hres = compiler->Compile(
        &buffer,
        arguments.data(),
        (uint32_t) arguments.size(),
        includes ? includes.operator->() : nullptr,
        IID_PPV_ARGS(&result)
    );

    if (SUCCEEDED(hres))
    {
        result->GetStatus(&hres);
    }

    if (FAILED(hres) && (result))
    {
        CComPtr<IDxcBlobEncoding> errorBlob;
        hres = result->GetErrorBuffer(&errorBlob);
        if (SUCCEEDED(hres) && errorBlob)
        {
			error = std::move(std::string((const char *) errorBlob->GetBufferPointer()));
			return false;
        }
    }

    CComPtr<IDxcBlob> code;
    result->GetResult(&code);

    binary.resize(code->GetBufferSize());
	memcpy(binary.data(), code->GetBufferPointer(), binary.size());

    return true;
}

bool DirectXShaderCompiler::Reflect(ShaderBinaryType binaryType, const std::vector<uint8_t> &binary, ID3D12ShaderReflection **ppvReflection)
{
    DxcBuffer buffer = {
         .Ptr     = binary.data(),
	    .Size     = binary.size(),
        .Encoding = 0,
    };

    if (FAILED(utils->CreateReflection(&buffer, IID_PPV_ARGS(ppvReflection))))
    {
		LOG::ERR("Failed to create shader reflection!");
		return false;
    }

    return true;
}

bool DirectXShaderCompiler::Reflect(ShaderBinaryType binaryType, const std::vector<uint8_t> &binary, ID3D12LibraryReflection **ppvReflection)
{
    DxcBuffer buffer = {
         .Ptr     = binary.data(),
	    .Size     = binary.size(),
        .Encoding = 0,
	};

    if (FAILED(utils->CreateReflection(&buffer, IID_PPV_ARGS(ppvReflection))))
    {
		LOG::ERR("Failed to create shader reflection!");
		return false;
    }

    return true;
}

};
