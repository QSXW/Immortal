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

static void AddDescriptors(std::vector<Descriptor> &descriptors, uint32_t binding, uint32_t count, DescriptorType type)
{
	const uint32_t end = binding + count;
	if (descriptors.size() < end)
	{
		descriptors.resize(end);
	}

	for (uint32_t slot = binding; slot < end; slot++)
	{
		Descriptor &descriptor = descriptors[slot];
		if (descriptor.type != DescriptorType::None && descriptor.type != type)
		{
			LOG::ERR("OpenGL pipeline binding {} is shared by incompatible descriptor types", slot);
			continue;
		}

		descriptor.binding = slot;
		descriptor.type = type;
	}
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
	descriptors.clear();
	pushConstantIndex = PUSH_CONSTANT_LOCATION;

	GLint numUniforms = 0;
	glGetProgramiv(handle, GL_ACTIVE_UNIFORMS, &numUniforms);
	for (GLint i = 0; i < numUniforms; i++)
	{
		GLsizei length = 0;
		GLint count = 0;
		GLenum type = GL_NONE;
		GLchar name[256] = {};
		glGetActiveUniform(handle, GLuint(i), sizeof(name), &length, &count, &type, name);

		DescriptorType descriptorType = DescriptorType::None;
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
		else if (IsSampledTexture(type))
		{
			descriptorType = DescriptorType::SamplerImage2D;
		}

		if (descriptorType == DescriptorType::None)
		{
			continue;
		}

		const GLint location = glGetUniformLocation(handle, name);
		if (location < 0)
		{
			continue;
		}

		GLint binding = 0;
		glGetUniformiv(handle, location, &binding);
		AddDescriptors(descriptors, uint32_t(binding), uint32_t(count), descriptorType);
	}

	GLint numUniformBlocks = 0;
	glGetProgramiv(handle, GL_ACTIVE_UNIFORM_BLOCKS, &numUniformBlocks);
	for (GLint i = 0; i < numUniformBlocks; i++)
	{
		GLint binding = 0;
		glGetActiveUniformBlockiv(handle, GLuint(i), GL_UNIFORM_BLOCK_BINDING, &binding);
		if (binding == PUSH_CONSTANT_LOCATION)
		{
			pushConstantIndex = uint32_t(binding);
			continue;
		}

		AddDescriptors(descriptors, uint32_t(binding), 1, DescriptorType::UniformBuffer);
	}

	GLint numStorageBlocks = 0;
	glGetProgramInterfaceiv(handle, GL_SHADER_STORAGE_BLOCK, GL_ACTIVE_RESOURCES, &numStorageBlocks);
	for (GLint i = 0; i < numStorageBlocks; i++)
	{
		constexpr GLenum property = GL_BUFFER_BINDING;
		GLint binding = 0;
		glGetProgramResourceiv(handle, GL_SHADER_STORAGE_BLOCK, GLuint(i), 1, &property, 1, nullptr, &binding);
		AddDescriptors(descriptors, uint32_t(binding), 1, DescriptorType::StorageBuffer);
	}
}

}
}
