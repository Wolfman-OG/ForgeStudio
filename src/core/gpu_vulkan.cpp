#include "core/gpu_vulkan.hpp"

#include <vector>

#ifdef Q_OS_WIN
#include <QLibrary>
#endif

namespace forgestudio {

std::optional<GpuInfo> describeGpu(const VkPhysicalDeviceProperties& properties,
                                   const VkPhysicalDeviceMemoryProperties& memory) {
    if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
        return std::nullopt;
    }
    GpuInfo gpu;
    gpu.name = QString::fromUtf8(properties.deviceName);
    gpu.integrated = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    for (uint32_t i = 0; i < memory.memoryHeapCount; ++i) {
        if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
            gpu.memoryBytes += memory.memoryHeaps[i].size;
        }
    }
    return gpu;
}

#ifdef Q_OS_MACOS
// macOS has no Vulkan; llama.cpp uses Metal there by itself.
QList<GpuInfo> detectGpus(QString*) { return {}; }
#else
QList<GpuInfo> detectGpus(QString* error) {
#ifdef Q_OS_WIN
    QLibrary library(QStringLiteral("vulkan-1"));
    const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        library.resolve("vkGetInstanceProcAddr"));
    if (getProc == nullptr) {
        *error = QStringLiteral("Vulkan is not available (no graphics driver provides it)");
        return {};
    }
    const auto vkCreateInstance =
        reinterpret_cast<PFN_vkCreateInstance>(getProc(nullptr, "vkCreateInstance"));
#endif
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "ForgeStudio";
    app.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create.pApplicationInfo = &app;

    VkInstance instance = VK_NULL_HANDLE;
    VkResult result = vkCreateInstance(&create, nullptr, &instance);
    if (result != VK_SUCCESS) {
        *error = QStringLiteral("Vulkan is not available (error %1)").arg(result);
        return {};
    }

#ifdef Q_OS_WIN
#define LOAD(name) const auto name = reinterpret_cast<PFN_##name>(getProc(instance, #name))
    LOAD(vkEnumeratePhysicalDevices);
    LOAD(vkGetPhysicalDeviceProperties);
    LOAD(vkGetPhysicalDeviceMemoryProperties);
    LOAD(vkDestroyInstance);
#undef LOAD
#endif

    QList<GpuInfo> gpus;
    uint32_t count = 0;
    result = vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (result == VK_SUCCESS && count > 0) {
        result = vkEnumeratePhysicalDevices(instance, &count, devices.data());
    }
    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
        *error = QStringLiteral("Could not list Vulkan devices (error %1)").arg(result);
        count = 0;
    }
    for (uint32_t i = 0; i < count; ++i) {
        VkPhysicalDeviceProperties properties{};
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceProperties(devices[i], &properties);
        vkGetPhysicalDeviceMemoryProperties(devices[i], &memory);
        if (const auto gpu = describeGpu(properties, memory)) {
            gpus.append(*gpu);
        }
    }
    vkDestroyInstance(instance, nullptr);
    return gpus;
}
#endif

}  // namespace forgestudio
