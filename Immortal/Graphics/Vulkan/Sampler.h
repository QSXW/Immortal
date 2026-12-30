#pragma once

#include "Common.h"
#include "Handle.h"
#include "Graphics/Sampler.h"

#include <vector>

namespace Immortal
{
namespace Vulkan
{

class Device;
class Sampler : public SuperSampler, public Handle<VkSampler>
{
public:

public:
    Sampler();

    Sampler(Device *device, const VkSamplerCreateInfo *pCreateInfo);

    Sampler(Device *device, Filter filter, AddressMode addressMode, CompareOperation compareOperation, float minLod, float maxLod);

    virtual ~Sampler() override;

    void Release();

public:
    const std::vector<uint8_t> &GetHeapDescriptor() const { return heapDescriptor; }

    void Swap(Sampler &other)
    {
        Handle::Swap(other);
        std::swap(device, other.device);
        std::swap(heapDescriptor, other.heapDescriptor);
    }

private:
    void ConstructHeapDescriptor(const VkSamplerCreateInfo &createInfo);

    std::vector<uint8_t> heapDescriptor;

    Device *device;
};

}
}
