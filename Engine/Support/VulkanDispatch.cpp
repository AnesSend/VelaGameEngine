// Vulkan-Hpp uses a process-wide dynamic dispatcher. NVRHI requests it in static
// builds, so exactly one translation unit must provide the storage.

#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1

#include <vulkan/vulkan.hpp>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE
