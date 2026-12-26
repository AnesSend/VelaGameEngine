#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"

#include <nvrhi/nvrhi.h>
#include <nvrhi/vulkan.h>

#include <vulkan/vulkan.h>

struct GLFWwindow;

namespace Vela
{
    struct VulkanContextSpec
    {
        GLFWwindow* Window = nullptr;
        bool Headless = false;
        bool EnableValidation = false;
        bool VSync = true;
        uint32_t HeadlessWidth = 1280;
        uint32_t HeadlessHeight = 720;
        int PreferredDeviceIndex = -1;
        std::string PreferredDeviceName;
    };

    // Owns the Vulkan instance, device, queues and swapchain, and hands the
    // device to NVRHI. NVRHI is the only renderer user of the device.
    class VulkanContext
    {
    public:
        VulkanContext();
        ~VulkanContext();

        VulkanContext(const VulkanContext&) = delete;
        VulkanContext& operator=(const VulkanContext&) = delete;

        bool Init(const VulkanContextSpec& spec);
        void Shutdown();

        bool IsInitialized() const { return m_Device != VK_NULL_HANDLE; }
        bool IsHeadless() const { return m_Headless; }
        bool HasSwapchain() const { return m_Swapchain != VK_NULL_HANDLE; }

        // Acquires the next swapchain image. Returns false when the swapchain is
        // out of date and must be recreated.
        bool BeginFrame();
        void EndFrame();

        // Called after the renderer submitted its work and before EndFrame().
        void PreparePresent();

        bool RecreateSwapchain(uint32_t width, uint32_t height);
        void WaitIdle();
        bool IsSwapchainOutOfDate() const { return m_SwapchainOutOfDate; }
        void ClearSwapchainOutOfDate() { m_SwapchainOutOfDate = false; }

        VkInstance GetInstance() const { return m_Instance; }
        VkPhysicalDevice GetPhysicalDevice() const { return m_PhysicalDevice; }
        VkDevice GetDevice() const { return m_Device; }
        VkSurfaceKHR GetSurface() const { return m_Surface; }
        VkQueue GetGraphicsQueue() const { return m_GraphicsQueue; }
        uint32_t GetGraphicsQueueFamily() const { return m_GraphicsQueueFamily; }
        VkFormat GetSwapchainFormat() const { return m_SwapchainFormat; }
        VkExtent2D GetSwapchainExtent() const { return m_SwapchainExtent; }
        uint32_t GetCurrentImageIndex() const { return m_CurrentImageIndex; }
        uint32_t GetFrameIndex() const { return m_FrameIndex; }
        const VkPhysicalDeviceProperties& GetDeviceProperties() const { return m_Properties; }
        const std::string& GetDeviceName() const { return m_DeviceName; }

        nvrhi::IDevice* GetNvrhiDevice() const { return m_NvrhiDevice; }
        nvrhi::vulkan::IDevice* GetNvrhiVulkanDevice() const { return m_NvrhiVulkanDevice; }

        // NVRHI texture wrapping the current swapchain image (may be null in headless mode).
        nvrhi::ITexture* GetCurrentSwapchainTexture() const;
        nvrhi::ITexture* GetSwapchainTexture(uint32_t index) const;

    private:
        bool CreateInstance();
        bool CreateSurface();
        bool PickPhysicalDevice();
        bool CreateDevice();
        bool CreateSwapchain(uint32_t width, uint32_t height);
        void DestroySwapchain();
        bool CreateCommandPool();

        void* GetInstanceProc(const char* name) const;

        VkInstance m_Instance = VK_NULL_HANDLE;
        VkDebugUtilsMessengerEXT m_DebugMessenger = VK_NULL_HANDLE;
        VkSurfaceKHR m_Surface = VK_NULL_HANDLE;
        VkPhysicalDevice m_PhysicalDevice = VK_NULL_HANDLE;
        VkDevice m_Device = VK_NULL_HANDLE;
        VkQueue m_GraphicsQueue = VK_NULL_HANDLE;
        uint32_t m_GraphicsQueueFamily = InvalidIndex;
        VkPhysicalDeviceProperties m_Properties{};
        std::string m_DeviceName;

        std::vector<const char*> m_InstanceExtensions;
        std::vector<const char*> m_DeviceExtensions;
        bool m_ValidationEnabled = false;

        VkSwapchainKHR m_Swapchain = VK_NULL_HANDLE;
        VkFormat m_SwapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
        VkColorSpaceKHR m_SwapchainColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        VkExtent2D m_SwapchainExtent{};
        std::vector<VkImage> m_SwapchainImages;
        std::vector<nvrhi::TextureHandle> m_SwapchainTextures;
        std::vector<VkSemaphore> m_PresentSemaphores;
        std::vector<VkSemaphore> m_ImageAvailableSemaphores;
        VkSemaphore m_CurrentImageAvailableSemaphore = VK_NULL_HANDLE;
        uint32_t m_CurrentImageIndex = 0;
        uint32_t m_FrameIndex = 0;
        bool m_SwapchainOutOfDate = false;

        VkCommandPool m_CommandPool = VK_NULL_HANDLE;

        nvrhi::DeviceHandle m_NvrhiDevice;
        nvrhi::vulkan::IDevice* m_NvrhiVulkanDevice = nullptr;

        bool m_Headless = false;
        bool m_VSync = true;
        GLFWwindow* m_Window = nullptr;
    };
}
