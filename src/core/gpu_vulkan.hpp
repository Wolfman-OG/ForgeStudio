#pragma once

#include <vulkan/vulkan.h>

#include <optional>

#include "core/hardware.hpp"

namespace forgestudio {

// Empty for software renderers such as llvmpipe, which are not GPUs.
std::optional<GpuInfo> describeGpu(const VkPhysicalDeviceProperties& properties,
                                   const VkPhysicalDeviceMemoryProperties& memory);

QList<GpuInfo> detectGpus(QString* error);

}  // namespace forgestudio
