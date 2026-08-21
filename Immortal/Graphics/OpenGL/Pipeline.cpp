#include "Pipeline.h"
#include "Shader.h"
#include "Buffer.h"
#include "Shared/Log.h"

namespace Immortal
{
namespace OpenGL
{

static bool IsSampledTexture(GLenum type)
{
	switch (type)
	{
	case GL_SAMPLER_2D:
	case GL_SAMPLER_2D_ARRAY:
	case GL_SAMPLER_CUBE:
	case GL_INT_SAMPLER_2D:
	case GL_INT_SAMPLER_2D_ARRAY:
	case GL_INT_SAMPLER_CUBE:
	case GL_UNSIGNED_INT_SAMPLER_2D:
	case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY:
	case GL_UNSIGNED_INT_SAMPLER_CUBE:
		return true;
	default:
		return false;
	}
}

static bool IsStorageImage(GLenum type)
{
	switch (type)
	{
	case GL_IMAGE_2D:
	case GL_IMAGE_2D_ARRAY:
	case GL_IMAGE_CUBE:
	case GL_INT_IMAGE_2D:
	case GL_INT_IMAGE_2D_ARRAY:
	case GL_INT_IMAGE_CUBE:
	case GL_UNSIGNED_INT_IMAGE_2D:
	case GL_UNSIGNED_INT_IMAGE_2D_ARRAY:
	case GL_UNSIGNED_INT_IMAGE_CUBE:
		return true;
	default:
		return false;
	}
}

Pipeline::Pipeline() :
    Super{},
    Handle{},
    pushConstantIndex{}
{
}

Pipeline::~Pipeline()
{
}

void Pipeline::Construct(SuperShader **_ppShader, size_t shaderCount, const InputElementDescription &description, const std::vector<Format> &outputDescription)
{
    Shader **ppShader = (Shader **) _ppShader;
    LikeProgram(ppShader, shaderCount);
    Reflect();

    vertexArray = VertexArray{ description };
}


void Pipeline::SetState()
{
    glEnable(GL_SCISSOR_TEST);
    if (flags & State::Blend)
    {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    if (flags & State::Depth)
    {
        glEnable(GL_DEPTH_TEST);
		if (flags & State::ShadowPass)
		{
			glEnable(GL_CULL_FACE);
			glCullFace(GL_FRONT);
			glEnable(GL_POLYGON_OFFSET_FILL);
			glPolygonOffset(1.75f, 1.25f);
		}
		else
		{
			glDisable(GL_POLYGON_OFFSET_FILL);
			glDisable(GL_CULL_FACE);
		}
    }
    else
    {
        glDisable(GL_CULL_FACE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
    }
}

static bool IsSampledBuffer(GLenum type)
{
	return type == GL_SAMPLER_BUFFER ||
	       type == GL_INT_SAMPLER_BUFFER ||
	       type == GL_UNSIGNED_INT_SAMPLER_BUFFER;
}

static bool IsStorageBufferImage(GLenum type)
{
	return type == GL_IMAGE_BUFFER ||
	       type == GL_INT_IMAGE_BUFFER ||
	       type == GL_UNSIGNED_INT_IMAGE_BUFFER;
}

void Pipeline::LikeProgram(Shader **ppShader, size_t shaderCount)
{
    handle = glCreateProgram();

    for (size_t i = 0; i < shaderCount; i++)
    {
        glAttachShader(handle, *ppShader[i]);
    }
    glLinkProgram(handle);

    GLint status = GL_TRUE;
    glGetProgramiv(handle, GL_LINK_STATUS, &status);
    if (status == GL_FALSE)
    {
        GLint maxLength = 0;
        glGetProgramiv(handle, GL_INFO_LOG_LENGTH, &maxLength);

        std::vector<GLchar> error;
        error.resize(maxLength);
        glGetProgramInfoLog(handle, maxLength, &maxLength, error.data());

        LOG::ERR("Program link failure!");
        LOG::ERR("{}", error.data());
    }

    for (size_t i = 0; i < shaderCount; i++)
    {
        glDetachShader(handle, *ppShader[i]);
    }
}

void Pipeline::Reflect()
{
    GLsizei length;
    GLint size;
    GLenum type;
    GLchar name[256] = {};

    GLint numUniform;
    glGetProgramiv(handle, GL_ACTIVE_UNIFORMS, &numUniform);

    uint32_t bufferIndex = 0;

    for (int i = 0; i < numUniform; i++)
    {
        glGetActiveUniform(handle, i, sizeof(name), &length, &size, &type, name);
        if (std::string{name}.find("push_constant") != std::string::npos ||
            std::string{name}.find("PushConstant") != std::string::npos)
        {
            pushConstantIndex = i;
            continue;
        }

        DescriptorType descriptorType = DescriptorType::UniformBuffer;
        if (IsSampledTexture(type) || IsStorageImage(type) || IsSampledBuffer(type) || IsStorageBufferImage(type))
        {
			if (IsStorageImage(type))
			{
				descriptorType = DescriptorType::Image2D;
			}
			else if (IsSampledBuffer(type))
			{
				descriptorType = DescriptorType::SamplerBuffer;
			}
			else if (IsStorageBufferImage(type))
			{
				descriptorType = DescriptorType::ImageBuffer;
			}
			else
			{
				descriptorType = DescriptorType::SamplerImage2D;
			}
            if (descriptors.size() <= size_t(i))
            {
                descriptors.resize(i + 1);
            }
            descriptors[i] = Descriptor{
                .handle  = 0,
                .binding = (uint32_t)i,
                .type    = descriptorType
            };
        }

    }
}

}
}
