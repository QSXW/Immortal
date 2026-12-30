#include "Shader.h"
#include "Framework/Utils.h"
#include "FileSystem/FileSystem.h"
#include "Graphics/DirectXShaderCompiler.h"

namespace Immortal
{
namespace D3D12
{

static const char *GetShaderTarget(ShaderStage stage)
{
    switch (stage)
    {
        case ShaderStage::Vertex:
            return "vs_5_1";
        case ShaderStage::Pixel:
            return "ps_5_1";
        case ShaderStage::Compute:
            return "cs_5_1";
        default:
            return nullptr;
    }
}

static D3D12_SHADER_VISIBILITY CAST(ShaderStage stage)
{
    switch (stage)
    {
        case ShaderStage::Vertex:
            return D3D12_SHADER_VISIBILITY_VERTEX;
        case ShaderStage::Mesh:
            return D3D12_SHADER_VISIBILITY_MESH;
        case ShaderStage::Pixel:
            return D3D12_SHADER_VISIBILITY_PIXEL;
        case ShaderStage::Geometry:
            return D3D12_SHADER_VISIBILITY_GEOMETRY;
        case ShaderStage::TesselationEvaluation:
            return D3D12_SHADER_VISIBILITY_DOMAIN;
        case ShaderStage::TesselationControl:
            return D3D12_SHADER_VISIBILITY_HULL;
        default:
            return D3D12_SHADER_VISIBILITY_ALL;
    }
}

Shader::Shader(const std::string &name, Stage stage, const std::string &source, const std::string &entryPoint, const ShaderMacro *pMacro, uint32_t numMacro) :
    Super{},
    IClass{ __FUNCTION__ },
    stage{ stage },
    visibility{ CAST(stage) },
    pushConstants{},
    pushConstantIndex{}
{
	LoadByteCodes(source, name, stage, entryPoint, pMacro, numMacro);
}

Shader::Shader(Stage stage, ShaderBinaryType type, const void *binary, uint32_t size) :
    Super{},
    stage{ stage },
    visibility{ CAST(stage) },
    pushConstants{},
    pushConstantIndex{}
{
    if (type != ShaderBinaryType::DXIL)
    {
		CLOG_ERROR("Unknown shader binary type. Only DXIL is supported!");
		return;
    }

    dxil.resize(size);
	memcpy(dxil.data(), binary, size);

	DirectXShaderCompiler directXShaderCompiler;
	ComPtr<ID3D12ShaderReflection> shaderReflection;
	if (directXShaderCompiler.Reflect(ShaderBinaryType::DXIL, dxil, &shaderReflection))
	{
		SetupDescriptorRanges(shaderReflection);
		return;
	}
    else
    {
		Reflect();
    }
}

Shader::~Shader()
{

}

void Shader::LoadByteCodes(const std::string &source, const std::string &name, ShaderStage stage, const std::string &entryPoint, const ShaderMacro *pMacro, uint32_t numMacro)
{
    {
		DirectXShaderCompiler directXShaderCompiler;
        std::string error;
		if (!(directXShaderCompiler.Compile(
                name,
                ShaderSourceType::HLSL,
                ShaderBinaryType::DXIL,
                stage,
                source.size(),
                source.c_str(),
                entryPoint,
                dxil,
                error,
                pMacro,
                numMacro))
            )
        {
		    LOG::ERR("Shader compiling failing: \n\n{}", error);
   		    throw std::runtime_error("Compiler Error");
        }

        if (stage & ShaderStage::WorkGraph)
		{
			ComPtr<ID3D12LibraryReflection> libraryReflection;
			if (directXShaderCompiler.Reflect(ShaderBinaryType::DXIL, dxil, &libraryReflection))
			{
				
				SetupDescriptorRanges(libraryReflection);
				return;
			}
        }
        else
        {
			ComPtr<ID3D12ShaderReflection> shaderReflection;
			if (directXShaderCompiler.Reflect(ShaderBinaryType::DXIL, dxil, &shaderReflection))
			{
				SetupDescriptorRanges(shaderReflection);
				return;
			}
        }

    }

    UINT compileFlags = 0;
#ifdef _DEBUG
    compileFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

    std::vector<D3D_SHADER_MACRO> defines;
	defines.reserve(2 + numMacro);
	defines.emplace_back(D3D_SHADER_MACRO{ "__D3D12__", NULL });
    for (uint32_t i = 0; i < numMacro; i++)
    {
		defines.emplace_back(D3D_SHADER_MACRO{ pMacro[i].name, pMacro[i].definition });
    }
	defines.emplace_back(D3D_SHADER_MACRO{ NULL, NULL });

    ComPtr<ID3DBlob> error;
	ComPtr<ID3DBlob> byteCodesBlob;
    if(FAILED(D3DCompile(
              source.c_str(),
              source.size(),
              name.c_str(),
              defines.data(),
              nullptr,
              entryPoint.c_str(),
              GetShaderTarget(stage),
              compileFlags,
              0,
              &byteCodesBlob,
              &error)))
    {
        LOG::ERR("D3D12 Shader Compiling failed with...\n{}", (const char *)(error->GetBufferPointer()));
		byteCodesBlob->Release();
		byteCodesBlob = nullptr;
        return;
    }

    dxil.resize(byteCodesBlob->GetBufferSize());
	memcpy(dxil.data(), byteCodesBlob->GetBufferPointer(), dxil.size());

    Reflect();
}

void Shader::Reflect()
{
    ComPtr<ID3D12ShaderReflection> shaderReflection;;

    D3D12_SHADER_BYTECODE byteCodes = GetByteCodes();
	if (FAILED(D3DReflect(byteCodes.pShaderBytecode, byteCodes.BytecodeLength, IID_PPV_ARGS(&shaderReflection))))
    {
        LOG::ERR("Failed to reflect byte codes!");
        return;
    }

    SetupDescriptorRanges(shaderReflection);
}

template <class DESC, class Reflection>
static void TSetupDescriptorRanges(Reflection *reflection, std::vector<DescriptorRange> &descriptorRanges, PushConstants &pushConstants, uint32_t &pushConstantIndex)
{
	DESC desc{};
	Check(reflection->GetDesc(&desc));

    for (uint32_t i = 0; i < desc.BoundResources; i++)
    {
        DescriptorRange range{};
        D3D12_DESCRIPTOR_RANGE_TYPE rangeType{};
        D3D12_SHADER_INPUT_BIND_DESC inputDesc{};
		if (FAILED(reflection->GetResourceBindingDesc(i, &inputDesc)))
        {
            break;
        }

        switch (inputDesc.Type)
		{
			case D3D_SIT_CBUFFER:
				if (!strcmp(inputDesc.Name, "push_constant") ||
				    !strcmp(inputDesc.Name, "PushConstant") ||
				    !strcmp(inputDesc.Name, "$Globals"))
				{
					D3D12_SHADER_BUFFER_DESC bufferDesc{};
					ID3D12ShaderReflectionConstantBuffer *constantBuffer = reflection->GetConstantBufferByName(inputDesc.Name);
					Check(constantBuffer->GetDesc(&bufferDesc));
					pushConstants.size = bufferDesc.Size;
					pushConstants.biding = inputDesc.BindPoint;
					pushConstantIndex = i;
					continue;
				}
				rangeType = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
				break;

			case D3D_SIT_TBUFFER:
			case D3D_SIT_TEXTURE:
			case D3D_SIT_STRUCTURED:
			case D3D_SIT_BYTEADDRESS:
			case D3D_SIT_RTACCELERATIONSTRUCTURE:
				rangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
				break;

			case D3D_SIT_SAMPLER:
				rangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
				break;

            case D3D_SIT_UAV_RWTYPED:
            case D3D_SIT_UAV_RWSTRUCTURED:
			case D3D_SIT_UAV_RWBYTEADDRESS:
			case D3D_SIT_UAV_APPEND_STRUCTURED:
			case D3D_SIT_UAV_CONSUME_STRUCTURED:
			case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
				rangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
				break;

			default:
				break;
		}
        range.Init(rangeType, inputDesc.BindCount, inputDesc.BindPoint, inputDesc.Space, D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE);
        descriptorRanges.emplace_back(range);
    }
}

void Shader::SetupDescriptorRanges(ComPtr<ID3D12ShaderReflection> shaderReflection)
{
	TSetupDescriptorRanges<D3D12_SHADER_DESC>(shaderReflection.Get(), descriptorRanges, pushConstants, pushConstantIndex);
}


void Shader::SetupDescriptorRanges(ComPtr<ID3D12LibraryReflection> libraryReflection)
{
	D3D12_LIBRARY_DESC desc;
	if (FAILED(libraryReflection->GetDesc(&desc)))
	{
		LOG::ERR("Failed to get desc of library reflection!");
		return;
	}

	for (uint32_t i = 0; i < desc.FunctionCount; i++)
	{
		ID3D12FunctionReflection *functionReflection = libraryReflection->GetFunctionByIndex(i);

		D3D12_FUNCTION_DESC functionDesc;
		if (FAILED(functionReflection->GetDesc(&functionDesc)))
		{
			LOG::ERR("Failed to get desc of function reflection at {}", i);
			return;
		}

        std::vector<DescriptorRange> ranges;
		TSetupDescriptorRanges<D3D12_FUNCTION_DESC>(functionReflection, ranges, pushConstants, pushConstantIndex);

        for (auto &range : ranges)
        {
			size_t j;
			for (j = 0; j < descriptorRanges.size(); j++)
            {
				if (range.RangeType == ranges[j].RangeType &&
                    range.BaseShaderRegister == ranges[j].BaseShaderRegister &&
				    range.NumDescriptors == ranges[j].NumDescriptors)
                {
					break;
                }
            }
            if (j == descriptorRanges.size())
            {
				descriptorRanges.emplace_back(range);
            }
        }
	}
}

}
}
