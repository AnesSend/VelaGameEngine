#include "VelaPch.h"

#include "Vela/Core/Version.h"
#include "Vela/Renderer/VulkanContext.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <vulkan/vulkan.hpp>

#include <algorithm>
#include <cstring>
#include <set>

namespace Vela
{
    namespace
    {
        class NvrhiMessageCallback final : public nvrhi::IMessageCallback
        {
        public:
            void message(nvrhi::MessageSeverity severity, const char* messageText) override
            {
                switch (severity)
                {
                    case nvrhi::MessageSeverity::Info: VELA_CORE_INFO("NVRHI: %s", messageText); break;
                    case nvrhi::MessageSeverity::Warning: VELA_CORE_WARN("NVRHI: %s", messageText); break;
                    case nvrhi::MessageSeverity::Error: VELA_CORE_ERROR("NVRHI: %s", messageText); break;
                    case nvrhi::MessageSeverity::Fatal: VELA_CORE_FATAL("NVRHI: %s", messageText); break;
                }
            }
        };

        NvrhiMessageCallback g_NvrhiMessageCallback;

        VKAPI_ATTR VkBool32 VKAPI_CALL DebugUtilsCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
            VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT* data, void* userData)
        {
            (void)type;
            (void)userData;

            switch (severity)
            {
                case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
                    VELA_CORE_ERROR("[Vulkan] %s", data->pMessage);
                    break;
                case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
                    VELA_CORE_WARN("[Vulkan] %s", data->pMessage);
                    break;
                default:
                    VELA_CORE_TRACE("[Vulkan] %s", data->pMessage);
                    break;
            }
            return VK_FALSE;
        }

        bool HasExtension(const std::vector<VkExtensionProperties>& available, const char* name)
        {
            return std::any_of(available.begin(), available.end(), [name](const VkExtensionProperties& extension)
            {
                return std::strcmp(extension.extensionName, name) == 0;
            });
        }

        std::vector<VkExtensionProperties> EnumerateInstanceExtensions()
        {
            uint32_t count = 0;
            vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
            std::vector<VkExtensionProperties> extensions(count);
            vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data());
            return extensions;
        }

        std::vector<VkExtensionProperties> EnumerateDeviceExtensions(VkPhysicalDevice device)
        {
            uint32_t count = 0;
            vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
            std::vector<VkExtensionProperties> extensions(count);
            vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
            return extensions;
        }

        bool HasLayer(const char* name)
        {
            uint32_t count = 0;
            vkEnumerateInstanceLayerProperties(&count, nullptr);
            std::vector<VkLayerProperties> layers(count);
            vkEnumerateInstanceLayerProperties(&count, layers.data());
            return std::any_of(layers.begin(), layers.end(), [name](const VkLayerProperties& layer)
            {
                return std::strcmp(layer.layerName, name) == 0;
            });
        }

        bool SupportsRequiredFeatures(VkPhysicalDevice device, VkPhysicalDeviceFeatures& features,
            VkPhysicalDeviceVulkan12Features& features12, VkPhysicalDeviceVulkan13Features& features13)
        {
            VkPhysicalDeviceFeatures2 features2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            features2.pNext = &features12;
            features12 = {};
            features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            features12.pNext = &features13;
            features13 = {};
            features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;

            vkGetPhysicalDeviceFeatures2(device, &features2);
            features = features2.features;

            return features12.timelineSemaphore && features12.bufferDeviceAddress &&
                features12.descriptorIndexing && features13.dynamicRendering && features13.synchronization2;
        }

        void TransitionImageLayout(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout oldLayout,
            VkImageLayout newLayout)
        {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.oldLayout = oldLayout;
            barrier.newLayout = newLayout;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = image;
            barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            barrier.subresourceRange.baseMipLevel = 0;
            barrier.subresourceRange.levelCount = 1;
            barrier.subresourceRange.baseArrayLayer = 0;
            barrier.subresourceRange.layerCount = 1;

            VkPipelineStageFlags sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            VkPipelineStageFlags destinationStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

            if (newLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR)
            {
                sourceStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
                destinationStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
            }

            vkCmdPipelineBarrier(commandBuffer, sourceStage, destinationStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        }
    }

    VulkanContext::VulkanContext() = default;

    VulkanContext::~VulkanContext()
    {
        Shutdown();
    }

    bool VulkanContext::Init(const VulkanContextSpec& spec)
    {
        VELA_CORE_INFO("Initializing Vulkan context (%s)", spec.Headless ? "headless" : "windowed");

        m_Headless = spec.Headless;
        m_VSync = spec.VSync;
        m_Window = spec.Window;

        if (!spec.Headless && !spec.Window)
        {
            VELA_CORE_ERROR("Windowed Vulkan initialization requires a window");
            return false;
        }

        if (!CreateInstance())
            return false;
        if (!CreateSurface())
            return false;
        if (!PickPhysicalDevice())
            return false;
        if (!CreateDevice())
            return false;
        if (!CreateCommandPool())
            return false;

        if (!m_Headless)
        {
            uint32_t width = spec.HeadlessWidth;
            uint32_t height = spec.HeadlessHeight;
            if (m_Window)
            {
                int framebufferWidth = 0;
                int framebufferHeight = 0;
                glfwGetFramebufferSize(m_Window, &framebufferWidth, &framebufferHeight);
                width = static_cast<uint32_t>(std::max(framebufferWidth, 0));
                height = static_cast<uint32_t>(std::max(framebufferHeight, 0));
            }

            if (!CreateSwapchain(std::max(width, 1u), std::max(height, 1u)))
                return false;
        }

        VELA_CORE_INFO("Vulkan context ready (device: %s)", m_DeviceName.c_str());
        return true;
    }

    bool VulkanContext::CreateInstance()
    {
        uint32_t glfwExtensionCount = 0;
        const char** glfwExtensions = nullptr;
        if (m_Window)
            glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

        const std::vector<VkExtensionProperties> availableExtensions = EnumerateInstanceExtensions();

        m_InstanceExtensions.clear();
        for (uint32_t i = 0; i < glfwExtensionCount; ++i)
        {
            if (HasExtension(availableExtensions, glfwExtensions[i]))
            {
                m_InstanceExtensions.push_back(glfwExtensions[i]);
            }
            else
            {
                // A missing surface extension only shows up much later as an opaque
                // surface creation failure, so report it where it happens.
                VELA_CORE_ERROR("Required Vulkan instance extension '%s' is not available; "
                                "the installed Vulkan loader or driver is incomplete",
                    glfwExtensions[i]);
                return false;
            }
        }

        if (HasExtension(availableExtensions, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
            m_InstanceExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);

        if (HasExtension(availableExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
            m_InstanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

        VkApplicationInfo applicationInfo{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        applicationInfo.pApplicationName = "Vela";
        applicationInfo.applicationVersion = VK_MAKE_VERSION(EngineVersionMajor, EngineVersionMinor, EngineVersionPatch);
        applicationInfo.pEngineName = "Vela";
        applicationInfo.engineVersion = VK_MAKE_VERSION(EngineVersionMajor, EngineVersionMinor, EngineVersionPatch);
        // Request the highest API version both the loader and this build know about:
        // asking for more than the loader supports makes vkCreateInstance fail with
        // VK_ERROR_INCOMPATIBLE_DRIVER on machines with an older vulkan-1.dll.
        uint32_t loaderVersion = VK_API_VERSION_1_0;
        if (auto enumerateInstanceVersion =
                reinterpret_cast<PFN_vkEnumerateInstanceVersion>(vkGetInstanceProcAddr(nullptr,
                    "vkEnumerateInstanceVersion")))
        {
            if (enumerateInstanceVersion(&loaderVersion) != VK_SUCCESS)
                loaderVersion = VK_API_VERSION_1_0;
        }

        const uint32_t requestedVersion = std::min(loaderVersion, VK_API_VERSION_1_3);
        applicationInfo.apiVersion = requestedVersion;
        VELA_CORE_INFO("Vulkan loader API version %u.%u.%u, requesting %u.%u.%u",
            VK_API_VERSION_MAJOR(loaderVersion), VK_API_VERSION_MINOR(loaderVersion),
            VK_API_VERSION_PATCH(loaderVersion), VK_API_VERSION_MAJOR(requestedVersion),
            VK_API_VERSION_MINOR(requestedVersion), VK_API_VERSION_PATCH(requestedVersion));

        m_ValidationEnabled = false;
        std::vector<const char*> layers;
        if (HasLayer("VK_LAYER_KHRONOS_validation"))
        {
            bool wantValidation = false;
#if !defined(NDEBUG)
            wantValidation = true;
#endif
            const char* env = std::getenv("VELA_VULKAN_VALIDATION");
            if (env)
                wantValidation = std::string_view(env) != "0";

            if (wantValidation)
            {
                m_ValidationEnabled = true;
                layers.push_back("VK_LAYER_KHRONOS_validation");
            }
        }

        VkInstanceCreateInfo createInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        createInfo.pApplicationInfo = &applicationInfo;
        createInfo.enabledExtensionCount = static_cast<uint32_t>(m_InstanceExtensions.size());
        createInfo.ppEnabledExtensionNames = m_InstanceExtensions.empty() ? nullptr : m_InstanceExtensions.data();
        createInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
        createInfo.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();
#if defined(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)
        if (HasExtension(availableExtensions, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
            createInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif

        const VkResult result = vkCreateInstance(&createInfo, nullptr, &m_Instance);
        if (result != VK_SUCCESS)
        {
            VELA_CORE_ERROR("Failed to create Vulkan instance (%d)", static_cast<int>(result));
            return false;
        }

        vk::detail::defaultDispatchLoaderDynamic.init(m_Instance, vkGetInstanceProcAddr);

        if (m_ValidationEnabled && HasExtension(availableExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        {
            VkDebugUtilsMessengerCreateInfoEXT messengerInfo{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            messengerInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            messengerInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            messengerInfo.pfnUserCallback = DebugUtilsCallback;

            auto createMessenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                GetInstanceProc("vkCreateDebugUtilsMessengerEXT"));
            if (createMessenger)
                createMessenger(m_Instance, &messengerInfo, nullptr, &m_DebugMessenger);

            VELA_CORE_INFO("Vulkan validation layers enabled");
        }

        return true;
    }

    void* VulkanContext::GetInstanceProc(const char* name) const
    {
        return reinterpret_cast<void*>(vkGetInstanceProcAddr(m_Instance, name));
    }

    bool VulkanContext::CreateSurface()
    {
        if (m_Headless)
            return true;

        if (!glfwVulkanSupported())
        {
            VELA_CORE_ERROR("GLFW reports that Vulkan is not supported");
            return false;
        }

        const VkResult result = glfwCreateWindowSurface(m_Instance, m_Window, nullptr, &m_Surface);
        if (result != VK_SUCCESS)
        {
            VELA_CORE_ERROR("Failed to create window surface (%d)", static_cast<int>(result));
            return false;
        }

        return true;
    }

    bool VulkanContext::PickPhysicalDevice()
    {
        uint32_t deviceCount = 0;
        vkEnumeratePhysicalDevices(m_Instance, &deviceCount, nullptr);
        if (deviceCount == 0)
        {
            VELA_CORE_ERROR("No Vulkan physical devices found");
            return false;
        }

        std::vector<VkPhysicalDevice> devices(deviceCount);
        vkEnumeratePhysicalDevices(m_Instance, &deviceCount, devices.data());

        struct Candidate
        {
            VkPhysicalDevice Device = VK_NULL_HANDLE;
            VkPhysicalDeviceProperties Properties{};
            uint32_t GraphicsQueueFamily = InvalidIndex;
            int Score = 0;
            std::string Name;
        };

        std::vector<Candidate> candidates;

        for (const VkPhysicalDevice device : devices)
        {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(device, &properties);

            if (properties.apiVersion < VK_API_VERSION_1_3)
            {
                VELA_CORE_INFO("Skipping device '%s': Vulkan 1.3 is required", properties.deviceName);
                continue;
            }

            uint32_t queueFamilyCount = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, nullptr);
            std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
            vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, queueFamilies.data());

            uint32_t graphicsFamily = InvalidIndex;
            bool supportsPresent = m_Headless;
            for (uint32_t i = 0; i < queueFamilyCount; ++i)
            {
                const VkQueueFamilyProperties& family = queueFamilies[i];
                if (!(family.queueFlags & VK_QUEUE_GRAPHICS_BIT))
                    continue;

                if (m_Headless)
                {
                    graphicsFamily = i;
                    break;
                }

                VkBool32 presentSupport = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_Surface, &presentSupport);
                if (presentSupport)
                {
                    graphicsFamily = i;
                    supportsPresent = true;
                    break;
                }
            }

            if (graphicsFamily == InvalidIndex || !supportsPresent)
            {
                VELA_CORE_INFO("Skipping device '%s': no suitable graphics/present queue", properties.deviceName);
                continue;
            }

            const std::vector<VkExtensionProperties> extensions = EnumerateDeviceExtensions(device);
            if (!m_Headless && !HasExtension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
            {
                VELA_CORE_INFO("Skipping device '%s': swapchain extension unavailable", properties.deviceName);
                continue;
            }

            VkPhysicalDeviceFeatures features{};
            VkPhysicalDeviceVulkan12Features features12{};
            VkPhysicalDeviceVulkan13Features features13{};
            if (!SupportsRequiredFeatures(device, features, features12, features13))
            {
                VELA_CORE_INFO("Skipping device '%s': required Vulkan features unavailable", properties.deviceName);
                continue;
            }

            Candidate candidate;
            candidate.Device = device;
            candidate.Properties = properties;
            candidate.GraphicsQueueFamily = graphicsFamily;
            candidate.Name = properties.deviceName;

            if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
                candidate.Score += 1000;
            else if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
                candidate.Score += 500;
            else if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU)
                candidate.Score += 250;
            candidate.Score += static_cast<int>(properties.limits.maxImageDimension2D / 1024);

            candidates.push_back(candidate);
            VELA_CORE_INFO("Found Vulkan device: %s (%s)", properties.deviceName,
                properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? "discrete" :
                properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? "integrated" : "other");
        }

        if (candidates.empty())
        {
            VELA_CORE_ERROR("No suitable Vulkan device found");
            return false;
        }

        std::string requestedName;
        int requestedIndex = -1;
        if (const char* env = std::getenv("VELA_VULKAN_DEVICE"))
        {
            requestedName = env;
            try
            {
                size_t consumed = 0;
                const int index = std::stoi(requestedName, &consumed);
                if (consumed == requestedName.size())
                    requestedIndex = index;
            }
            catch (...)
            {
                requestedIndex = -1;
            }
        }

        const Candidate* chosen = nullptr;
        if (requestedIndex >= 0 && static_cast<size_t>(requestedIndex) < candidates.size())
        {
            chosen = &candidates[static_cast<size_t>(requestedIndex)];
        }
        else if (!requestedName.empty())
        {
            std::string lowerName = requestedName;
            std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            for (const Candidate& candidate : candidates)
            {
                std::string candidateName = candidate.Name;
                std::transform(candidateName.begin(), candidateName.end(), candidateName.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (candidateName.find(lowerName) != std::string::npos)
                {
                    chosen = &candidate;
                    break;
                }
            }
        }

        if (!chosen)
        {
            chosen = &*std::max_element(candidates.begin(), candidates.end(),
                [](const Candidate& a, const Candidate& b) { return a.Score < b.Score; });
        }

        m_PhysicalDevice = chosen->Device;
        m_Properties = chosen->Properties;
        m_GraphicsQueueFamily = chosen->GraphicsQueueFamily;
        m_DeviceName = chosen->Name;

        return true;
    }

    bool VulkanContext::CreateDevice()
    {
        const float queuePriority = 1.0f;

        VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueInfo.queueFamilyIndex = m_GraphicsQueueFamily;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &queuePriority;

        VkPhysicalDeviceFeatures supportedFeatures{};
        VkPhysicalDeviceVulkan12Features supportedFeatures12{};
        VkPhysicalDeviceVulkan13Features supportedFeatures13{};
        SupportsRequiredFeatures(m_PhysicalDevice, supportedFeatures, supportedFeatures12, supportedFeatures13);

        VkPhysicalDeviceFeatures features{};
        features.samplerAnisotropy = supportedFeatures.samplerAnisotropy;
        features.fillModeNonSolid = supportedFeatures.fillModeNonSolid;
        features.independentBlend = supportedFeatures.independentBlend;
        features.depthClamp = supportedFeatures.depthClamp;
        features.wideLines = supportedFeatures.wideLines;
        features.fragmentStoresAndAtomics = supportedFeatures.fragmentStoresAndAtomics;
        features.vertexPipelineStoresAndAtomics = supportedFeatures.vertexPipelineStoresAndAtomics;
        features.shaderStorageImageWriteWithoutFormat = supportedFeatures.shaderStorageImageWriteWithoutFormat;
        features.imageCubeArray = supportedFeatures.imageCubeArray;

        VkPhysicalDeviceVulkan12Features features12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        features12.timelineSemaphore = VK_TRUE;
        features12.bufferDeviceAddress = supportedFeatures12.bufferDeviceAddress;
        features12.descriptorIndexing = supportedFeatures12.descriptorIndexing;
        features12.shaderSampledImageArrayNonUniformIndexing = supportedFeatures12.shaderSampledImageArrayNonUniformIndexing;
        features12.runtimeDescriptorArray = supportedFeatures12.runtimeDescriptorArray;
        features12.descriptorBindingPartiallyBound = supportedFeatures12.descriptorBindingPartiallyBound;
        features12.descriptorBindingUpdateUnusedWhilePending = supportedFeatures12.descriptorBindingUpdateUnusedWhilePending;
        features12.descriptorBindingSampledImageUpdateAfterBind = supportedFeatures12.descriptorBindingSampledImageUpdateAfterBind;
        features12.descriptorBindingStorageImageUpdateAfterBind = supportedFeatures12.descriptorBindingStorageImageUpdateAfterBind;
        features12.descriptorBindingStorageBufferUpdateAfterBind = supportedFeatures12.descriptorBindingStorageBufferUpdateAfterBind;
        features12.descriptorBindingUniformBufferUpdateAfterBind = supportedFeatures12.descriptorBindingUniformBufferUpdateAfterBind;
        features12.scalarBlockLayout = supportedFeatures12.scalarBlockLayout;
        features12.uniformBufferStandardLayout = supportedFeatures12.uniformBufferStandardLayout;
        features12.hostQueryReset = supportedFeatures12.hostQueryReset;
        features12.shaderSubgroupExtendedTypes = supportedFeatures12.shaderSubgroupExtendedTypes;

        VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        features13.dynamicRendering = VK_TRUE;
        features13.synchronization2 = VK_TRUE;
        features13.maintenance4 = supportedFeatures13.maintenance4;
        features13.shaderDemoteToHelperInvocation = supportedFeatures13.shaderDemoteToHelperInvocation;

        VkPhysicalDeviceFeatures2 features2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features2.features = features;
        features2.pNext = &features12;
        features12.pNext = &features13;

        m_DeviceExtensions.clear();
        const std::vector<VkExtensionProperties> availableExtensions = EnumerateDeviceExtensions(m_PhysicalDevice);
        if (!m_Headless && HasExtension(availableExtensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
            m_DeviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        if (HasExtension(availableExtensions, "VK_KHR_portability_subset"))
            m_DeviceExtensions.push_back("VK_KHR_portability_subset");

        VkDeviceCreateInfo createInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        createInfo.pNext = &features2;
        createInfo.queueCreateInfoCount = 1;
        createInfo.pQueueCreateInfos = &queueInfo;
        createInfo.enabledExtensionCount = static_cast<uint32_t>(m_DeviceExtensions.size());
        createInfo.ppEnabledExtensionNames = m_DeviceExtensions.empty() ? nullptr : m_DeviceExtensions.data();

        const VkResult result = vkCreateDevice(m_PhysicalDevice, &createInfo, nullptr, &m_Device);
        if (result != VK_SUCCESS)
        {
            VELA_CORE_ERROR("Failed to create Vulkan device (%d)", static_cast<int>(result));
            return false;
        }

        vkGetDeviceQueue(m_Device, m_GraphicsQueueFamily, 0, &m_GraphicsQueue);

        // NVRHI's static Vulkan backend uses Vulkan-Hpp's process-wide dispatcher.
        vk::detail::defaultDispatchLoaderDynamic.init(m_Instance, vkGetInstanceProcAddr, m_Device);

        nvrhi::vulkan::DeviceDesc deviceDesc;
        deviceDesc.errorCB = &g_NvrhiMessageCallback;
        deviceDesc.instance = m_Instance;
        deviceDesc.physicalDevice = m_PhysicalDevice;
        deviceDesc.device = m_Device;
        deviceDesc.graphicsQueue = m_GraphicsQueue;
        deviceDesc.graphicsQueueIndex = static_cast<int>(m_GraphicsQueueFamily);
        deviceDesc.allocationCallbacks = nullptr;
        deviceDesc.instanceExtensions = m_InstanceExtensions.data();
        deviceDesc.numInstanceExtensions = m_InstanceExtensions.size();
        deviceDesc.deviceExtensions = m_DeviceExtensions.data();
        deviceDesc.numDeviceExtensions = m_DeviceExtensions.size();
        deviceDesc.bufferDeviceAddressSupported = features12.bufferDeviceAddress == VK_TRUE;
        deviceDesc.descriptorBindingUniformBufferUpdateAfterBind = features12.descriptorBindingUniformBufferUpdateAfterBind == VK_TRUE;

        m_NvrhiDevice = nvrhi::vulkan::createDevice(deviceDesc);
        if (!m_NvrhiDevice)
        {
            VELA_CORE_ERROR("Failed to create the NVRHI Vulkan device");
            return false;
        }

        m_NvrhiVulkanDevice = dynamic_cast<nvrhi::vulkan::IDevice*>(m_NvrhiDevice.Get());
        VELA_CORE_VERIFY(m_NvrhiVulkanDevice != nullptr);

        return true;
    }

    bool VulkanContext::CreateCommandPool()
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = m_GraphicsQueueFamily;

        const VkResult result = vkCreateCommandPool(m_Device, &poolInfo, nullptr, &m_CommandPool);
        if (result != VK_SUCCESS)
        {
            VELA_CORE_ERROR("Failed to create Vulkan command pool (%d)", static_cast<int>(result));
            return false;
        }

        return true;
    }

    bool VulkanContext::CreateSwapchain(uint32_t width, uint32_t height)
    {
        VkSurfaceCapabilitiesKHR capabilities{};
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_PhysicalDevice, m_Surface, &capabilities);

        uint32_t formatCount = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(m_PhysicalDevice, m_Surface, &formatCount, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(formatCount);
        vkGetPhysicalDeviceSurfaceFormatsKHR(m_PhysicalDevice, m_Surface, &formatCount, formats.data());

        // The renderer writes display referred values itself, so an UNORM
        // swapchain avoids a second hardware sRGB encode.
        VkSurfaceFormatKHR surfaceFormat = formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats[0];
        bool foundUnorm = false;
        for (const VkSurfaceFormatKHR& candidate : formats)
        {
            if ((candidate.format == VK_FORMAT_B8G8R8A8_UNORM || candidate.format == VK_FORMAT_R8G8B8A8_UNORM) &&
                candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                surfaceFormat = candidate;
                foundUnorm = true;
                break;
            }
        }

        if (!foundUnorm)
        {
            for (const VkSurfaceFormatKHR& candidate : formats)
            {
                if ((candidate.format == VK_FORMAT_B8G8R8A8_SRGB || candidate.format == VK_FORMAT_R8G8B8A8_SRGB) &&
                    candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                {
                    surfaceFormat = candidate;
                    break;
                }
            }
        }

        uint32_t presentModeCount = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_PhysicalDevice, m_Surface, &presentModeCount, nullptr);
        std::vector<VkPresentModeKHR> presentModes(presentModeCount);
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_PhysicalDevice, m_Surface, &presentModeCount, presentModes.data());

        VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
        if (!m_VSync)
        {
            for (const VkPresentModeKHR candidate : presentModes)
            {
                if (candidate == VK_PRESENT_MODE_IMMEDIATE_KHR)
                {
                    presentMode = candidate;
                    break;
                }
                if (candidate == VK_PRESENT_MODE_MAILBOX_KHR)
                    presentMode = candidate;
            }
        }

        VkExtent2D extent = capabilities.currentExtent;
        if (extent.width == std::numeric_limits<uint32_t>::max())
        {
            extent.width = std::clamp(width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
            extent.height = std::clamp(height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
        }

        uint32_t imageCount = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0)
            imageCount = std::min(imageCount, capabilities.maxImageCount);

        VkSwapchainCreateInfoKHR createInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        createInfo.surface = m_Surface;
        createInfo.minImageCount = imageCount;
        createInfo.imageFormat = surfaceFormat.format;
        createInfo.imageColorSpace = surfaceFormat.colorSpace;
        createInfo.imageExtent = extent;
        createInfo.imageArrayLayers = 1;
        createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        createInfo.preTransform = capabilities.currentTransform;
        createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        createInfo.presentMode = presentMode;
        createInfo.clipped = VK_TRUE;
        createInfo.oldSwapchain = m_Swapchain;

        VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
        VkResult result = vkCreateSwapchainKHR(m_Device, &createInfo, nullptr, &newSwapchain);
        if (result != VK_SUCCESS)
        {
            VELA_CORE_ERROR("Failed to create the swapchain (%d)", static_cast<int>(result));
            return false;
        }

        DestroySwapchain();
        m_Swapchain = newSwapchain;
        m_SwapchainFormat = surfaceFormat.format;
        m_SwapchainColorSpace = surfaceFormat.colorSpace;
        m_SwapchainExtent = extent;

        uint32_t actualImageCount = 0;
        vkGetSwapchainImagesKHR(m_Device, m_Swapchain, &actualImageCount, nullptr);
        m_SwapchainImages.resize(actualImageCount);
        vkGetSwapchainImagesKHR(m_Device, m_Swapchain, &actualImageCount, m_SwapchainImages.data());

        nvrhi::TextureDesc textureDesc;
        textureDesc.width = extent.width;
        textureDesc.height = extent.height;
        switch (m_SwapchainFormat)
        {
            case VK_FORMAT_R8G8B8A8_UNORM: textureDesc.format = nvrhi::Format::RGBA8_UNORM; break;
            case VK_FORMAT_R8G8B8A8_SRGB: textureDesc.format = nvrhi::Format::SRGBA8_UNORM; break;
            case VK_FORMAT_B8G8R8A8_SRGB: textureDesc.format = nvrhi::Format::SBGRA8_UNORM; break;
            default: textureDesc.format = nvrhi::Format::BGRA8_UNORM; break;
        }
        textureDesc.isRenderTarget = true;
        textureDesc.isShaderResource = true;
        textureDesc.depth = 1;
        textureDesc.mipLevels = 1;
        textureDesc.debugName = "SwapchainImage";
        textureDesc.initialState = nvrhi::ResourceStates::Present;
        textureDesc.keepInitialState = true;

        m_SwapchainTextures.clear();
        for (const VkImage image : m_SwapchainImages)
        {
            nvrhi::TextureHandle texture = m_NvrhiDevice->createHandleForNativeTexture(
                nvrhi::ObjectTypes::VK_Image, nvrhi::Object(reinterpret_cast<uint64_t>(image)), textureDesc);
            m_SwapchainTextures.push_back(texture);
        }

        const VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        m_PresentSemaphores.resize(m_SwapchainImages.size());
        for (VkSemaphore& semaphore : m_PresentSemaphores)
            vkCreateSemaphore(m_Device, &semaphoreInfo, nullptr, &semaphore);

        m_ImageAvailableSemaphores.resize(m_SwapchainImages.size());
        for (VkSemaphore& semaphore : m_ImageAvailableSemaphores)
            vkCreateSemaphore(m_Device, &semaphoreInfo, nullptr, &semaphore);

        // Move the freshly created images from UNDEFINED to PRESENT so that NVRHI's
        // state tracking starts from a known layout.
        VkCommandBufferAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocateInfo.commandPool = m_CommandPool;
        allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocateInfo.commandBufferCount = 1;

        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        vkAllocateCommandBuffers(m_Device, &allocateInfo, &commandBuffer);

        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(commandBuffer, &beginInfo);
        for (const VkImage image : m_SwapchainImages)
            TransitionImageLayout(commandBuffer, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        vkEndCommandBuffer(commandBuffer);

        VkSubmitInfo submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer;
        vkQueueSubmit(m_GraphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
        vkQueueWaitIdle(m_GraphicsQueue);
        vkFreeCommandBuffers(m_Device, m_CommandPool, 1, &commandBuffer);

        VELA_CORE_INFO("Swapchain created: %ux%u, format %d, %u images, present mode %d", extent.width, extent.height,
            static_cast<int>(m_SwapchainFormat), actualImageCount, static_cast<int>(presentMode));

        return true;
    }

    void VulkanContext::DestroySwapchain()
    {
        m_SwapchainTextures.clear();

        for (VkSemaphore semaphore : m_PresentSemaphores)
        {
            if (semaphore != VK_NULL_HANDLE)
                vkDestroySemaphore(m_Device, semaphore, nullptr);
        }
        m_PresentSemaphores.clear();

        for (VkSemaphore semaphore : m_ImageAvailableSemaphores)
        {
            if (semaphore != VK_NULL_HANDLE)
                vkDestroySemaphore(m_Device, semaphore, nullptr);
        }
        m_ImageAvailableSemaphores.clear();

        if (m_Swapchain != VK_NULL_HANDLE)
        {
            vkDestroySwapchainKHR(m_Device, m_Swapchain, nullptr);
            m_Swapchain = VK_NULL_HANDLE;
        }

        m_SwapchainImages.clear();
        m_SwapchainExtent = {};
    }

    bool VulkanContext::RecreateSwapchain(uint32_t width, uint32_t height)
    {
        if (m_Headless || m_Device == VK_NULL_HANDLE)
            return false;

        WaitIdle();
        return CreateSwapchain(std::max(width, 1u), std::max(height, 1u));
    }

    void VulkanContext::WaitIdle()
    {
        if (m_Device != VK_NULL_HANDLE)
            vkDeviceWaitIdle(m_Device);
        if (m_NvrhiDevice)
            m_NvrhiDevice->runGarbageCollection();
    }

    bool VulkanContext::BeginFrame()
    {
        m_FrameIndex++;

        if (m_Headless || m_Swapchain == VK_NULL_HANDLE)
            return true;

        const uint32_t semaphoreIndex = m_FrameIndex % static_cast<uint32_t>(m_ImageAvailableSemaphores.size());
        VkSemaphore imageAvailable = m_ImageAvailableSemaphores[semaphoreIndex];

        const VkResult result = vkAcquireNextImageKHR(m_Device, m_Swapchain, std::numeric_limits<uint64_t>::max(),
            imageAvailable, VK_NULL_HANDLE, &m_CurrentImageIndex);
        if (result == VK_ERROR_OUT_OF_DATE_KHR)
            return false;

        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
        {
            VELA_CORE_ERROR("Failed to acquire swapchain image (%d)", static_cast<int>(result));
            return false;
        }

        m_CurrentImageAvailableSemaphore = imageAvailable;
        return true;
    }

    void VulkanContext::PreparePresent()
    {
        if (m_Headless || m_Swapchain == VK_NULL_HANDLE)
            return;

        if (m_NvrhiVulkanDevice && m_CurrentImageAvailableSemaphore != VK_NULL_HANDLE)
        {
            m_NvrhiVulkanDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, m_CurrentImageAvailableSemaphore, 0);
            m_NvrhiVulkanDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics,
                m_PresentSemaphores[m_CurrentImageIndex], 0);
        }
    }

    void VulkanContext::EndFrame()
    {
        if (m_Headless || m_Swapchain == VK_NULL_HANDLE)
            return;

        VkPresentInfoKHR presentInfo{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        presentInfo.waitSemaphoreCount = 1;
        presentInfo.pWaitSemaphores = &m_PresentSemaphores[m_CurrentImageIndex];
        presentInfo.swapchainCount = 1;
        presentInfo.pSwapchains = &m_Swapchain;
        presentInfo.pImageIndices = &m_CurrentImageIndex;

        const VkResult result = vkQueuePresentKHR(m_GraphicsQueue, &presentInfo);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
            m_SwapchainOutOfDate = true;
        else if (result != VK_SUCCESS)
            VELA_CORE_ERROR("Failed to present swapchain image (%d)", static_cast<int>(result));

        m_CurrentImageAvailableSemaphore = VK_NULL_HANDLE;
    }

    nvrhi::ITexture* VulkanContext::GetCurrentSwapchainTexture() const
    {
        if (m_SwapchainTextures.empty())
            return nullptr;
        return m_SwapchainTextures[m_CurrentImageIndex];
    }

    nvrhi::ITexture* VulkanContext::GetSwapchainTexture(uint32_t index) const
    {
        if (index >= m_SwapchainTextures.size())
            return nullptr;
        return m_SwapchainTextures[index];
    }

    void VulkanContext::Shutdown()
    {
        if (m_Device != VK_NULL_HANDLE)
            vkDeviceWaitIdle(m_Device);

        if (m_NvrhiDevice)
        {
            m_NvrhiVulkanDevice = nullptr;
            m_NvrhiDevice = nullptr;
        }

        DestroySwapchain();

        if (m_CommandPool != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(m_Device, m_CommandPool, nullptr);
            m_CommandPool = VK_NULL_HANDLE;
        }

        if (m_Device != VK_NULL_HANDLE)
        {
            vkDestroyDevice(m_Device, nullptr);
            m_Device = VK_NULL_HANDLE;
        }

        if (m_Surface != VK_NULL_HANDLE)
        {
            vkDestroySurfaceKHR(m_Instance, m_Surface, nullptr);
            m_Surface = VK_NULL_HANDLE;
        }

        if (m_DebugMessenger != VK_NULL_HANDLE)
        {
            auto destroyMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                GetInstanceProc("vkDestroyDebugUtilsMessengerEXT"));
            if (destroyMessenger)
                destroyMessenger(m_Instance, m_DebugMessenger, nullptr);
            m_DebugMessenger = VK_NULL_HANDLE;
        }

        if (m_Instance != VK_NULL_HANDLE)
        {
            vkDestroyInstance(m_Instance, nullptr);
            m_Instance = VK_NULL_HANDLE;
        }

        m_SwapchainOutOfDate = false;
        m_PhysicalDevice = VK_NULL_HANDLE;
        m_GraphicsQueue = VK_NULL_HANDLE;
        m_GraphicsQueueFamily = InvalidIndex;
    }
}
