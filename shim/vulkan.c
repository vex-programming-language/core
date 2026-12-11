#include "shim/vulkan.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__has_include)
#if __has_include(<vulkan/vulkan.h>)
#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan.h>
#define VEX_HAS_VULKAN_HEADERS 1
#endif
#endif

#if defined(VEX_HAS_VULKAN_HEADERS) && !defined(VEX_SOFTWARE_ONLY)

/**
 * Internal Vulkan dynamic-loader device state holding instance, device, compute queue,
 * command pool, and a 16-byte dummy storage buffer for unused descriptor slots.
 */
typedef struct VulkanShimDevice {
    void *loaderLib;
    PFN_vkGetInstanceProcAddr pGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr pGetDeviceProcAddr;
    PFN_vkDestroyInstance pDestroyInstance;
    PFN_vkEnumeratePhysicalDevices pEnumeratePhysicalDevices;
    PFN_vkGetPhysicalDeviceProperties pGetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties pGetPhysicalDeviceQueueFamilyProperties;
    PFN_vkGetPhysicalDeviceMemoryProperties pGetPhysicalDeviceMemoryProperties;
    PFN_vkCreateDevice pCreateDevice;
    PFN_vkDestroyDevice pDestroyDevice;
    PFN_vkGetDeviceQueue pGetDeviceQueue;
    PFN_vkDeviceWaitIdle pDeviceWaitIdle;
    PFN_vkQueueSubmit pQueueSubmit;
    PFN_vkQueueWaitIdle pQueueWaitIdle;
    PFN_vkCreateCommandPool pCreateCommandPool;
    PFN_vkDestroyCommandPool pDestroyCommandPool;
    PFN_vkAllocateCommandBuffers pAllocateCommandBuffers;
    PFN_vkFreeCommandBuffers pFreeCommandBuffers;
    PFN_vkBeginCommandBuffer pBeginCommandBuffer;
    PFN_vkEndCommandBuffer pEndCommandBuffer;
    PFN_vkCmdBindPipeline pCmdBindPipeline;
    PFN_vkCmdBindDescriptorSets pCmdBindDescriptorSets;
    PFN_vkCmdDispatch pCmdDispatch;
    PFN_vkCreateBuffer pCreateBuffer;
    PFN_vkDestroyBuffer pDestroyBuffer;
    PFN_vkGetBufferMemoryRequirements pGetBufferMemoryRequirements;
    PFN_vkAllocateMemory pAllocateMemory;
    PFN_vkFreeMemory pFreeMemory;
    PFN_vkBindBufferMemory pBindBufferMemory;
    PFN_vkMapMemory pMapMemory;
    PFN_vkUnmapMemory pUnmapMemory;
    PFN_vkCreateShaderModule pCreateShaderModule;
    PFN_vkDestroyShaderModule pDestroyShaderModule;
    PFN_vkCreateDescriptorSetLayout pCreateDescriptorSetLayout;
    PFN_vkDestroyDescriptorSetLayout pDestroyDescriptorSetLayout;
    PFN_vkCreatePipelineLayout pCreatePipelineLayout;
    PFN_vkDestroyPipelineLayout pDestroyPipelineLayout;
    PFN_vkCreateComputePipelines pCreateComputePipelines;
    PFN_vkDestroyPipeline pDestroyPipeline;
    PFN_vkCreateDescriptorPool pCreateDescriptorPool;
    PFN_vkDestroyDescriptorPool pDestroyDescriptorPool;
    PFN_vkAllocateDescriptorSets pAllocateDescriptorSets;
    PFN_vkUpdateDescriptorSets pUpdateDescriptorSets;

    VkInstance instance;
    VkPhysicalDevice physDev;
    VkDevice device;
    VkQueue computeQueue;
    u32 computeQueueFamily;
    VkCommandPool cmdPool;
    VkPhysicalDeviceMemoryProperties memProps;
    VkBuffer dummyBuffer;
    VkDeviceMemory dummyMemory;

    char nameBuf[256];
    u64 maxBufferBytes;
    bool unifiedMemory;
} VulkanShimDevice;

/**
 * Internal Vulkan host-visible storage buffer state.
 */
typedef struct VulkanShimBuffer {
    VulkanShimDevice *dev;
    VkBuffer buffer;
    VkDeviceMemory memory;
    u8 *mapped;
    bytes sizeBytes;
} VulkanShimBuffer;

/**
 * Internal Vulkan 2D texture backing state.
 */
typedef struct VulkanShimTexture {
    u8 *pixels;
    u32 width;
    u32 height;
    u32 pixelFormat;
    bytes bpp;
} VulkanShimTexture;

/**
 * Internal Vulkan compute pipeline state (3 storage buffer bindings: 0, 1, 2).
 */
typedef struct VulkanShimCompute {
    VulkanShimDevice *dev;
    VkShaderModule shaderModule;
    VkDescriptorSetLayout descSetLayout;
    VkPipelineLayout pipeLayout;
    VkPipeline pipeline;
} VulkanShimCompute;

static bytes VulkanShim_bpp(u32 fmt)
{
    switch (fmt) {
        case 0u:  return 4u;
        case 1u:  return 4u;
        case 2u:  return 8u;
        case 3u:  return 16u;
        case 4u:  return 4u;
        case 5u:  return 2u;
        case 6u:  return 4u;
        case 7u:  return 4u;
        case 8u:  return 4u;
        case 9u:  return 8u;
        case 10u: return 1u;
        default:  return 4u;
    }
}

static void *VulkanShim_openLoader(void)
{
    static const string candidates[6] = {
        "/opt/homebrew/lib/libvulkan.1.dylib",
        "/opt/homebrew/lib/libMoltenVK.dylib",
        "libvulkan.1.dylib",
        "libMoltenVK.dylib",
        "libvulkan.so.1",
        "libvulkan.so"
    };
    for (u32 i = 0u; i < 6u; i = i + 1u) {
        void *lib = dlopen(candidates[i], RTLD_LAZY | RTLD_LOCAL);
        if (lib != NULL) {
            return lib;
        }
    }
    return NULL;
}

static bool VulkanShim_findMemoryType(const VulkanShimDevice *dev, u32 typeBits,
                                      VkMemoryPropertyFlags reqFlags, u32 *outIndex)
{
    for (u32 i = 0u; i < (*dev).memProps.memoryTypeCount; i = i + 1u) {
        u32 bit = (u32) 1u << i;
        if ((typeBits & bit) != 0u &&
            ((*dev).memProps.memoryTypes[i].propertyFlags & reqFlags) == reqFlags) {
            *outIndex = i;
            return true;
        }
    }
    return false;
}

static bool VulkanShim_createRawBuffer(VulkanShimDevice *dev, bytes sizeBytes,
                                       VkBuffer *outBuf, VkDeviceMemory *outMem, u8 **outMapped)
{
    VkBufferCreateInfo bci;
    memset(&bci, 0, sizeof(bci));
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = (VkDeviceSize) sizeBytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkBuffer buf = VK_NULL_HANDLE;
    if ((*dev).pCreateBuffer((*dev).device, &bci, NULL, &buf) != VK_SUCCESS) {
        return false;
    }

    VkMemoryRequirements req;
    memset(&req, 0, sizeof(req));
    (*dev).pGetBufferMemoryRequirements((*dev).device, buf, &req);

    u32 memIdx = 0u;
    VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (!VulkanShim_findMemoryType(dev, req.memoryTypeBits, flags, &memIdx)) {
        (*dev).pDestroyBuffer((*dev).device, buf, NULL);
        return false;
    }

    VkMemoryAllocateInfo mai;
    memset(&mai, 0, sizeof(mai));
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = memIdx;

    VkDeviceMemory mem = VK_NULL_HANDLE;
    if ((*dev).pAllocateMemory((*dev).device, &mai, NULL, &mem) != VK_SUCCESS) {
        (*dev).pDestroyBuffer((*dev).device, buf, NULL);
        return false;
    }

    if ((*dev).pBindBufferMemory((*dev).device, buf, mem, 0u) != VK_SUCCESS) {
        (*dev).pFreeMemory((*dev).device, mem, NULL);
        (*dev).pDestroyBuffer((*dev).device, buf, NULL);
        return false;
    }

    void *ptr = NULL;
    if (outMapped != NULL) {
        if ((*dev).pMapMemory((*dev).device, mem, 0u, (VkDeviceSize) sizeBytes, 0u, &ptr) != VK_SUCCESS) {
            (*dev).pFreeMemory((*dev).device, mem, NULL);
            (*dev).pDestroyBuffer((*dev).device, buf, NULL);
            return false;
        }
        memset(ptr, 0, sizeBytes);
        *outMapped = (u8*) ptr;
    }

    *outBuf = buf;
    *outMem = mem;
    return true;
}

bool vulkan_is_available(void)
{
    u64 probe = vulkan_device_create();
    if (probe == 0u) {
        return false;
    }
    vulkan_device_destroy(probe);
    return true;
}

u64 vulkan_device_create(void)
{
    void *lib = VulkanShim_openLoader();
    if (lib == NULL) {
        return 0u;
    }
    PFN_vkGetInstanceProcAddr getInstProc = (PFN_vkGetInstanceProcAddr) dlsym(lib, "vkGetInstanceProcAddr");
    if (getInstProc == NULL) {
        dlclose(lib);
        return 0u;
    }

    PFN_vkCreateInstance pCreateInstance = (PFN_vkCreateInstance) getInstProc(VK_NULL_HANDLE, "vkCreateInstance");
    PFN_vkEnumerateInstanceExtensionProperties pEnumExts =
        (PFN_vkEnumerateInstanceExtensionProperties) getInstProc(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
    if (pCreateInstance == NULL) {
        dlclose(lib);
        return 0u;
    }

    bool hasPortability = false;
    if (pEnumExts != NULL) {
        u32 extCount = 0u;
        if (pEnumExts(NULL, &extCount, NULL) == VK_SUCCESS && extCount > 0u) {
            VkExtensionProperties *exts = (VkExtensionProperties*) calloc(extCount, sizeof(VkExtensionProperties));
            if (exts != NULL) {
                if (pEnumExts(NULL, &extCount, exts) == VK_SUCCESS) {
                    for (u32 i = 0u; i < extCount; i = i + 1u) {
                        if (strcmp(exts[i].extensionName, "VK_KHR_portability_enumeration") == 0) {
                            hasPortability = true;
                            break;
                        }
                    }
                }
                free(exts);
            }
        }
    }

    VkApplicationInfo appInfo;
    memset(&appInfo, 0, sizeof(appInfo));
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "vexlang";
    appInfo.applicationVersion = 1u;
    appInfo.pEngineName = "graphvex";
    appInfo.engineVersion = 1u;
    appInfo.apiVersion = VK_API_VERSION_1_1;

    const char *portExt = "VK_KHR_portability_enumeration";
    VkInstanceCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &appInfo;
    if (hasPortability) {
        ici.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
        ici.enabledExtensionCount = 1u;
        ici.ppEnabledExtensionNames = &portExt;
    }

    VkInstance inst = VK_NULL_HANDLE;
    if (pCreateInstance(&ici, NULL, &inst) != VK_SUCCESS || inst == VK_NULL_HANDLE) {
        dlclose(lib);
        return 0u;
    }

    VulkanShimDevice *st = (VulkanShimDevice*) calloc(1u, sizeof(VulkanShimDevice));
    if (st == NULL) {
        PFN_vkDestroyInstance pDi = (PFN_vkDestroyInstance) getInstProc(inst, "vkDestroyInstance");
        if (pDi != NULL) {
            pDi(inst, NULL);
        }
        dlclose(lib);
        return 0u;
    }

    (*st).loaderLib = lib;
    (*st).pGetInstanceProcAddr = getInstProc;
    (*st).instance = inst;
    (*st).pDestroyInstance = (PFN_vkDestroyInstance) getInstProc(inst, "vkDestroyInstance");
    (*st).pGetDeviceProcAddr = (PFN_vkGetDeviceProcAddr) getInstProc(inst, "vkGetDeviceProcAddr");
    (*st).pEnumeratePhysicalDevices = (PFN_vkEnumeratePhysicalDevices) getInstProc(inst, "vkEnumeratePhysicalDevices");
    (*st).pGetPhysicalDeviceProperties = (PFN_vkGetPhysicalDeviceProperties) getInstProc(inst, "vkGetPhysicalDeviceProperties");
    (*st).pGetPhysicalDeviceQueueFamilyProperties =
        (PFN_vkGetPhysicalDeviceQueueFamilyProperties) getInstProc(inst, "vkGetPhysicalDeviceQueueFamilyProperties");
    (*st).pGetPhysicalDeviceMemoryProperties =
        (PFN_vkGetPhysicalDeviceMemoryProperties) getInstProc(inst, "vkGetPhysicalDeviceMemoryProperties");
    (*st).pCreateDevice = (PFN_vkCreateDevice) getInstProc(inst, "vkCreateDevice");

    if ((*st).pEnumeratePhysicalDevices == NULL || (*st).pCreateDevice == NULL || (*st).pGetDeviceProcAddr == NULL) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }

    u32 physCount = 0u;
    if ((*st).pEnumeratePhysicalDevices(inst, &physCount, NULL) != VK_SUCCESS || physCount == 0u) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }

    VkPhysicalDevice physList[8];
    u32 take = physCount < 8u ? physCount : 8u;
    if ((*st).pEnumeratePhysicalDevices(inst, &take, physList) != VK_SUCCESS || take == 0u) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }

    (*st).physDev = physList[0];
    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof(props));
    (*st).pGetPhysicalDeviceProperties((*st).physDev, &props);
    strncpy((*st).nameBuf, props.deviceName, sizeof((*st).nameBuf) - 1u);
    (*st).nameBuf[sizeof((*st).nameBuf) - 1u] = '\0';
    (*st).maxBufferBytes = (u64) props.limits.maxStorageBufferRange;
    if ((*st).maxBufferBytes == 0u) {
        (*st).maxBufferBytes = 268435456ULL;
    }
    (*st).unifiedMemory = (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU);
    (*st).pGetPhysicalDeviceMemoryProperties((*st).physDev, &(*st).memProps);

    u32 qfCount = 0u;
    (*st).pGetPhysicalDeviceQueueFamilyProperties((*st).physDev, &qfCount, NULL);
    if (qfCount == 0u) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }
    VkQueueFamilyProperties qfProps[16];
    u32 qfTake = qfCount < 16u ? qfCount : 16u;
    (*st).pGetPhysicalDeviceQueueFamilyProperties((*st).physDev, &qfTake, qfProps);

    u32 computeFamily = 0xFFFFFFFFu;
    for (u32 i = 0u; i < qfTake; i = i + 1u) {
        if ((qfProps[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0u) {
            computeFamily = i;
            break;
        }
    }
    if (computeFamily == 0xFFFFFFFFu) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }
    (*st).computeQueueFamily = computeFamily;

    f32 prio = 1.0f;
    VkDeviceQueueCreateInfo qci;
    memset(&qci, 0, sizeof(qci));
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = computeFamily;
    qci.queueCount = 1u;
    qci.pQueuePriorities = &prio;

    VkDeviceCreateInfo dci;
    memset(&dci, 0, sizeof(dci));
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1u;
    dci.pQueueCreateInfos = &qci;

    if ((*st).pCreateDevice((*st).physDev, &dci, NULL, &(*st).device) != VK_SUCCESS || (*st).device == VK_NULL_HANDLE) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }

    PFN_vkGetDeviceProcAddr gdp = (*st).pGetDeviceProcAddr;
    VkDevice dev = (*st).device;
    (*st).pDestroyDevice = (PFN_vkDestroyDevice) gdp(dev, "vkDestroyDevice");
    (*st).pGetDeviceQueue = (PFN_vkGetDeviceQueue) gdp(dev, "vkGetDeviceQueue");
    (*st).pDeviceWaitIdle = (PFN_vkDeviceWaitIdle) gdp(dev, "vkDeviceWaitIdle");
    (*st).pQueueSubmit = (PFN_vkQueueSubmit) gdp(dev, "vkQueueSubmit");
    (*st).pQueueWaitIdle = (PFN_vkQueueWaitIdle) gdp(dev, "vkQueueWaitIdle");
    (*st).pCreateCommandPool = (PFN_vkCreateCommandPool) gdp(dev, "vkCreateCommandPool");
    (*st).pDestroyCommandPool = (PFN_vkDestroyCommandPool) gdp(dev, "vkDestroyCommandPool");
    (*st).pAllocateCommandBuffers = (PFN_vkAllocateCommandBuffers) gdp(dev, "vkAllocateCommandBuffers");
    (*st).pFreeCommandBuffers = (PFN_vkFreeCommandBuffers) gdp(dev, "vkFreeCommandBuffers");
    (*st).pBeginCommandBuffer = (PFN_vkBeginCommandBuffer) gdp(dev, "vkBeginCommandBuffer");
    (*st).pEndCommandBuffer = (PFN_vkEndCommandBuffer) gdp(dev, "vkEndCommandBuffer");
    (*st).pCmdBindPipeline = (PFN_vkCmdBindPipeline) gdp(dev, "vkCmdBindPipeline");
    (*st).pCmdBindDescriptorSets = (PFN_vkCmdBindDescriptorSets) gdp(dev, "vkCmdBindDescriptorSets");
    (*st).pCmdDispatch = (PFN_vkCmdDispatch) gdp(dev, "vkCmdDispatch");
    (*st).pCreateBuffer = (PFN_vkCreateBuffer) gdp(dev, "vkCreateBuffer");
    (*st).pDestroyBuffer = (PFN_vkDestroyBuffer) gdp(dev, "vkDestroyBuffer");
    (*st).pGetBufferMemoryRequirements = (PFN_vkGetBufferMemoryRequirements) gdp(dev, "vkGetBufferMemoryRequirements");
    (*st).pAllocateMemory = (PFN_vkAllocateMemory) gdp(dev, "vkAllocateMemory");
    (*st).pFreeMemory = (PFN_vkFreeMemory) gdp(dev, "vkFreeMemory");
    (*st).pBindBufferMemory = (PFN_vkBindBufferMemory) gdp(dev, "vkBindBufferMemory");
    (*st).pMapMemory = (PFN_vkMapMemory) gdp(dev, "vkMapMemory");
    (*st).pUnmapMemory = (PFN_vkUnmapMemory) gdp(dev, "vkUnmapMemory");
    (*st).pCreateShaderModule = (PFN_vkCreateShaderModule) gdp(dev, "vkCreateShaderModule");
    (*st).pDestroyShaderModule = (PFN_vkDestroyShaderModule) gdp(dev, "vkDestroyShaderModule");
    (*st).pCreateDescriptorSetLayout = (PFN_vkCreateDescriptorSetLayout) gdp(dev, "vkCreateDescriptorSetLayout");
    (*st).pDestroyDescriptorSetLayout = (PFN_vkDestroyDescriptorSetLayout) gdp(dev, "vkDestroyDescriptorSetLayout");
    (*st).pCreatePipelineLayout = (PFN_vkCreatePipelineLayout) gdp(dev, "vkCreatePipelineLayout");
    (*st).pDestroyPipelineLayout = (PFN_vkDestroyPipelineLayout) gdp(dev, "vkDestroyPipelineLayout");
    (*st).pCreateComputePipelines = (PFN_vkCreateComputePipelines) gdp(dev, "vkCreateComputePipelines");
    (*st).pDestroyPipeline = (PFN_vkDestroyPipeline) gdp(dev, "vkDestroyPipeline");
    (*st).pCreateDescriptorPool = (PFN_vkCreateDescriptorPool) gdp(dev, "vkCreateDescriptorPool");
    (*st).pDestroyDescriptorPool = (PFN_vkDestroyDescriptorPool) gdp(dev, "vkDestroyDescriptorPool");
    (*st).pAllocateDescriptorSets = (PFN_vkAllocateDescriptorSets) gdp(dev, "vkAllocateDescriptorSets");
    (*st).pUpdateDescriptorSets = (PFN_vkUpdateDescriptorSets) gdp(dev, "vkUpdateDescriptorSets");

    (*st).pGetDeviceQueue(dev, computeFamily, 0u, &(*st).computeQueue);

    VkCommandPoolCreateInfo cpci;
    memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    cpci.queueFamilyIndex = computeFamily;
    if ((*st).pCreateCommandPool(dev, &cpci, NULL, &(*st).cmdPool) != VK_SUCCESS) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }

    if (!VulkanShim_createRawBuffer(st, 16u, &(*st).dummyBuffer, &(*st).dummyMemory, NULL)) {
        vulkan_device_destroy((u64) (uintptr_t) st);
        return 0u;
    }

    return (u64) (uintptr_t) st;
}

fn vulkan_device_destroy(u64 devHandle)
{
    if (devHandle == 0u) {
        return;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    if ((*st).device != VK_NULL_HANDLE) {
        if ((*st).pDeviceWaitIdle != NULL) {
            (*st).pDeviceWaitIdle((*st).device);
        }
        if ((*st).dummyBuffer != VK_NULL_HANDLE && (*st).pDestroyBuffer != NULL) {
            (*st).pDestroyBuffer((*st).device, (*st).dummyBuffer, NULL);
        }
        if ((*st).dummyMemory != VK_NULL_HANDLE && (*st).pFreeMemory != NULL) {
            (*st).pFreeMemory((*st).device, (*st).dummyMemory, NULL);
        }
        if ((*st).cmdPool != VK_NULL_HANDLE && (*st).pDestroyCommandPool != NULL) {
            (*st).pDestroyCommandPool((*st).device, (*st).cmdPool, NULL);
        }
        if ((*st).pDestroyDevice != NULL) {
            (*st).pDestroyDevice((*st).device, NULL);
        }
        (*st).device = VK_NULL_HANDLE;
    }
    if ((*st).instance != VK_NULL_HANDLE && (*st).pDestroyInstance != NULL) {
        (*st).pDestroyInstance((*st).instance, NULL);
        (*st).instance = VK_NULL_HANDLE;
    }
    if ((*st).loaderLib != NULL) {
        dlclose((*st).loaderLib);
        (*st).loaderLib = NULL;
    }
    free(st);
}

string vulkan_device_name(u64 devHandle)
{
    if (devHandle == 0u) {
        return "none";
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    return (*st).nameBuf;
}

u64 vulkan_device_max_buffer_bytes(u64 devHandle)
{
    if (devHandle == 0u) {
        return 0u;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    return (*st).maxBufferBytes;
}

bool vulkan_device_has_unified_memory(u64 devHandle)
{
    if (devHandle == 0u) {
        return false;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    return (*st).unifiedMemory;
}

bool vulkan_device_wait_idle(u64 devHandle)
{
    if (devHandle == 0u) {
        return false;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    if ((*st).device == VK_NULL_HANDLE || (*st).pDeviceWaitIdle == NULL) {
        return false;
    }
    return (*st).pDeviceWaitIdle((*st).device) == VK_SUCCESS;
}

u64 vulkan_buffer_alloc(u64 devHandle, bytes sizeBytes)
{
    if (devHandle == 0u || sizeBytes == 0u) {
        return 0u;
    }
    VulkanShimDevice *dev = (VulkanShimDevice*) (uintptr_t) devHandle;
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    u8 *mapped = NULL;
    if (!VulkanShim_createRawBuffer(dev, sizeBytes, &buf, &mem, &mapped)) {
        return 0u;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) calloc(1u, sizeof(VulkanShimBuffer));
    if (st == NULL) {
        (*dev).pUnmapMemory((*dev).device, mem);
        (*dev).pFreeMemory((*dev).device, mem, NULL);
        (*dev).pDestroyBuffer((*dev).device, buf, NULL);
        return 0u;
    }
    (*st).dev = dev;
    (*st).buffer = buf;
    (*st).memory = mem;
    (*st).mapped = mapped;
    (*st).sizeBytes = sizeBytes;
    return (u64) (uintptr_t) st;
}

fn vulkan_buffer_free(u64 bufHandle)
{
    if (bufHandle == 0u) {
        return;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    VulkanShimDevice *dev = (*st).dev;
    if (dev != NULL && (*dev).device != VK_NULL_HANDLE) {
        if ((*st).mapped != NULL) {
            (*dev).pUnmapMemory((*dev).device, (*st).memory);
            (*st).mapped = NULL;
        }
        if ((*st).buffer != VK_NULL_HANDLE) {
            (*dev).pDestroyBuffer((*dev).device, (*st).buffer, NULL);
        }
        if ((*st).memory != VK_NULL_HANDLE) {
            (*dev).pFreeMemory((*dev).device, (*st).memory, NULL);
        }
    }
    free(st);
}

bytes vulkan_buffer_size(u64 bufHandle)
{
    if (bufHandle == 0u) {
        return 0u;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    return (*st).sizeBytes;
}

bool vulkan_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len)
{
    if (bufHandle == 0u || src.ptr == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    if ((*st).mapped == NULL || dstOffset > (*st).sizeBytes || len > (*st).sizeBytes - dstOffset) {
        return false;
    }
    if (srcOffset > src.len || len > src.len - srcOffset) {
        return false;
    }
    memcpy((*st).mapped + dstOffset, src.ptr + srcOffset, len);
    return true;
}

bool vulkan_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len)
{
    if (bufHandle == 0u || dst.ptr == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    if ((*st).mapped == NULL || srcOffset > (*st).sizeBytes || len > (*st).sizeBytes - srcOffset) {
        return false;
    }
    if (dstOffset > dst.len || len > dst.len - dstOffset) {
        return false;
    }
    memcpy(dst.ptr + dstOffset, (*st).mapped + srcOffset, len);
    return true;
}

u64 vulkan_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat)
{
    if (devHandle == 0u || width == 0u || height == 0u) {
        return 0u;
    }
    bytes bpp = VulkanShim_bpp(pixelFormat);
    bytes total = (bytes) width * (bytes) height * bpp;
    u8 *mem = (u8*) calloc(1u, total);
    if (mem == NULL) {
        return 0u;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) calloc(1u, sizeof(VulkanShimTexture));
    if (st == NULL) {
        free(mem);
        return 0u;
    }
    (*st).pixels = mem;
    (*st).width = width;
    (*st).height = height;
    (*st).pixelFormat = pixelFormat;
    (*st).bpp = bpp;
    return (u64) (uintptr_t) st;
}

fn vulkan_texture_free(u64 texHandle)
{
    if (texHandle == 0u) {
        return;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    if ((*st).pixels != NULL) {
        free((*st).pixels);
        (*st).pixels = NULL;
    }
    free(st);
}

bool vulkan_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes)
{
    if (texHandle == 0u || pixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    bytes tightRow = (bytes) (*st).width * (*st).bpp;
    if (rowStrideBytes < tightRow || pixels.len < rowStrideBytes * (bytes) (*st).height) {
        return false;
    }
    for (u32 y = 0u; y < (*st).height; y = y + 1u) {
        memcpy((*st).pixels + (bytes) y * tightRow, pixels.ptr + (bytes) y * rowStrideBytes, tightRow);
    }
    return true;
}

bool vulkan_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes)
{
    if (texHandle == 0u || outPixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    bytes tightRow = (bytes) (*st).width * (*st).bpp;
    if (rowStrideBytes < tightRow || outPixels.len < rowStrideBytes * (bytes) (*st).height) {
        return false;
    }
    for (u32 y = 0u; y < (*st).height; y = y + 1u) {
        memcpy(outPixels.ptr + (bytes) y * rowStrideBytes, (*st).pixels + (bytes) y * tightRow, tightRow);
    }
    return true;
}

bool vulkan_texture_clear(u64 devHandle, u64 texHandle, u32 rgba)
{
    if (devHandle == 0u || texHandle == 0u) {
        return false;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    if ((*st).bpp != 4u) {
        return false;
    }
    u8 r = (u8) ((rgba >> 24) & 0xFFu);
    u8 g = (u8) ((rgba >> 16) & 0xFFu);
    u8 b = (u8) ((rgba >> 8) & 0xFFu);
    u8 a = (u8) (rgba & 0xFFu);
    bytes count = (bytes) (*st).width * (bytes) (*st).height;
    for (bytes i = 0u; i < count; i = i + 1u) {
        bytes o = i * 4u;
        (*st).pixels[o] = r;
        (*st).pixels[o + 1u] = g;
        (*st).pixels[o + 2u] = b;
        (*st).pixels[o + 3u] = a;
    }
    return true;
}

u64 vulkan_compute_pipeline_create(u64 devHandle, string spvPath, string entryName)
{
    if (devHandle == 0u || spvPath == NULL || entryName == NULL) {
        return 0u;
    }
    VulkanShimDevice *dev = (VulkanShimDevice*) (uintptr_t) devHandle;
    FILE *f = fopen(spvPath, "rb");
    if (f == NULL) {
        return 0u;
    }
    (void) fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    (void) fseek(f, 0, SEEK_SET);
    if (sz <= 0 || (sz % 4) != 0) {
        fclose(f);
        return 0u;
    }
    u32 *code = (u32*) malloc((bytes) sz);
    if (code == NULL) {
        fclose(f);
        return 0u;
    }
    bytes got = fread(code, 1u, (bytes) sz, f);
    fclose(f);
    if (got != (bytes) sz) {
        free(code);
        return 0u;
    }

    VkShaderModuleCreateInfo smci;
    memset(&smci, 0, sizeof(smci));
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = (bytes) sz;
    smci.pCode = code;

    VkShaderModule mod = VK_NULL_HANDLE;
    VkResult r = (*dev).pCreateShaderModule((*dev).device, &smci, NULL, &mod);
    free(code);
    if (r != VK_SUCCESS || mod == VK_NULL_HANDLE) {
        return 0u;
    }

    VkDescriptorSetLayoutBinding bindings[3];
    memset(bindings, 0, sizeof(bindings));
    for (u32 i = 0u; i < 3u; i = i + 1u) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[i].descriptorCount = 1u;
        bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }

    VkDescriptorSetLayoutCreateInfo dslci;
    memset(&dslci, 0, sizeof(dslci));
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = 3u;
    dslci.pBindings = bindings;

    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    if ((*dev).pCreateDescriptorSetLayout((*dev).device, &dslci, NULL, &dsl) != VK_SUCCESS) {
        (*dev).pDestroyShaderModule((*dev).device, mod, NULL);
        return 0u;
    }

    VkPipelineLayoutCreateInfo plci;
    memset(&plci, 0, sizeof(plci));
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1u;
    plci.pSetLayouts = &dsl;

    VkPipelineLayout pl = VK_NULL_HANDLE;
    if ((*dev).pCreatePipelineLayout((*dev).device, &plci, NULL, &pl) != VK_SUCCESS) {
        (*dev).pDestroyDescriptorSetLayout((*dev).device, dsl, NULL);
        (*dev).pDestroyShaderModule((*dev).device, mod, NULL);
        return 0u;
    }

    VkComputePipelineCreateInfo cpci;
    memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cpci.stage.module = mod;
    cpci.stage.pName = entryName;
    cpci.layout = pl;

    VkPipeline pipe = VK_NULL_HANDLE;
    if ((*dev).pCreateComputePipelines((*dev).device, VK_NULL_HANDLE, 1u, &cpci, NULL, &pipe) != VK_SUCCESS) {
        (*dev).pDestroyPipelineLayout((*dev).device, pl, NULL);
        (*dev).pDestroyDescriptorSetLayout((*dev).device, dsl, NULL);
        (*dev).pDestroyShaderModule((*dev).device, mod, NULL);
        return 0u;
    }

    VulkanShimCompute *st = (VulkanShimCompute*) calloc(1u, sizeof(VulkanShimCompute));
    if (st == NULL) {
        (*dev).pDestroyPipeline((*dev).device, pipe, NULL);
        (*dev).pDestroyPipelineLayout((*dev).device, pl, NULL);
        (*dev).pDestroyDescriptorSetLayout((*dev).device, dsl, NULL);
        (*dev).pDestroyShaderModule((*dev).device, mod, NULL);
        return 0u;
    }
    (*st).dev = dev;
    (*st).shaderModule = mod;
    (*st).descSetLayout = dsl;
    (*st).pipeLayout = pl;
    (*st).pipeline = pipe;
    return (u64) (uintptr_t) st;
}

fn vulkan_compute_pipeline_destroy(u64 pipeHandle)
{
    if (pipeHandle == 0u) {
        return;
    }
    VulkanShimCompute *st = (VulkanShimCompute*) (uintptr_t) pipeHandle;
    VulkanShimDevice *dev = (*st).dev;
    if (dev != NULL && (*dev).device != VK_NULL_HANDLE) {
        if ((*st).pipeline != VK_NULL_HANDLE) {
            (*dev).pDestroyPipeline((*dev).device, (*st).pipeline, NULL);
        }
        if ((*st).pipeLayout != VK_NULL_HANDLE) {
            (*dev).pDestroyPipelineLayout((*dev).device, (*st).pipeLayout, NULL);
        }
        if ((*st).descSetLayout != VK_NULL_HANDLE) {
            (*dev).pDestroyDescriptorSetLayout((*dev).device, (*st).descSetLayout, NULL);
        }
        if ((*st).shaderModule != VK_NULL_HANDLE) {
            (*dev).pDestroyShaderModule((*dev).device, (*st).shaderModule, NULL);
        }
    }
    free(st);
}

bool vulkan_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads)
{
    if (devHandle == 0u || pipeHandle == 0u || threads == 0u) {
        return false;
    }
    VulkanShimDevice *dev = (VulkanShimDevice*) (uintptr_t) devHandle;
    VulkanShimCompute *comp = (VulkanShimCompute*) (uintptr_t) pipeHandle;

    VkDescriptorPoolSize poolSize;
    memset(&poolSize, 0, sizeof(poolSize));
    poolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    poolSize.descriptorCount = 3u;

    VkDescriptorPoolCreateInfo dpci;
    memset(&dpci, 0, sizeof(dpci));
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = 1u;
    dpci.poolSizeCount = 1u;
    dpci.pPoolSizes = &poolSize;

    VkDescriptorPool dpool = VK_NULL_HANDLE;
    if ((*dev).pCreateDescriptorPool((*dev).device, &dpci, NULL, &dpool) != VK_SUCCESS) {
        return false;
    }

    VkDescriptorSetAllocateInfo dsai;
    memset(&dsai, 0, sizeof(dsai));
    dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool = dpool;
    dsai.descriptorSetCount = 1u;
    dsai.pSetLayouts = &(*comp).descSetLayout;

    VkDescriptorSet dset = VK_NULL_HANDLE;
    if ((*dev).pAllocateDescriptorSets((*dev).device, &dsai, &dset) != VK_SUCCESS) {
        (*dev).pDestroyDescriptorPool((*dev).device, dpool, NULL);
        return false;
    }

    u64 handles[3] = { buf0, buf1, buf2 };
    VkDescriptorBufferInfo dbis[3];
    VkWriteDescriptorSet writes[3];
    memset(dbis, 0, sizeof(dbis));
    memset(writes, 0, sizeof(writes));
    for (u32 i = 0u; i < 3u; i = i + 1u) {
        if (handles[i] != 0u) {
            VulkanShimBuffer *b = (VulkanShimBuffer*) (uintptr_t) handles[i];
            dbis[i].buffer = (*b).buffer;
            dbis[i].offset = 0u;
            dbis[i].range = (VkDeviceSize) (*b).sizeBytes;
        } else {
            dbis[i].buffer = (*dev).dummyBuffer;
            dbis[i].offset = 0u;
            dbis[i].range = 16u;
        }
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = dset;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1u;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].pBufferInfo = &dbis[i];
    }
    (*dev).pUpdateDescriptorSets((*dev).device, 3u, writes, 0u, NULL);

    VkCommandBufferAllocateInfo cbai;
    memset(&cbai, 0, sizeof(cbai));
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = (*dev).cmdPool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1u;

    VkCommandBuffer cb = VK_NULL_HANDLE;
    if ((*dev).pAllocateCommandBuffers((*dev).device, &cbai, &cb) != VK_SUCCESS) {
        (*dev).pDestroyDescriptorPool((*dev).device, dpool, NULL);
        return false;
    }

    VkCommandBufferBeginInfo cbbi;
    memset(&cbbi, 0, sizeof(cbbi));
    cbbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    bool ok = false;
    if ((*dev).pBeginCommandBuffer(cb, &cbbi) == VK_SUCCESS) {
        (*dev).pCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, (*comp).pipeline);
        (*dev).pCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, (*comp).pipeLayout,
                                      0u, 1u, &dset, 0u, NULL);
        u32 groups = (threads + 63u) / 64u;
        (*dev).pCmdDispatch(cb, groups, 1u, 1u);
        if ((*dev).pEndCommandBuffer(cb) == VK_SUCCESS) {
            VkSubmitInfo si;
            memset(&si, 0, sizeof(si));
            si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            si.commandBufferCount = 1u;
            si.pCommandBuffers = &cb;
            if ((*dev).pQueueSubmit((*dev).computeQueue, 1u, &si, VK_NULL_HANDLE) == VK_SUCCESS) {
                ok = ((*dev).pQueueWaitIdle((*dev).computeQueue) == VK_SUCCESS);
            }
        }
    }

    (*dev).pFreeCommandBuffers((*dev).device, (*dev).cmdPool, 1u, &cb);
    (*dev).pDestroyDescriptorPool((*dev).device, dpool, NULL);
    return ok;
}

#else

bool vulkan_is_available(void) { return false; }
u64 vulkan_device_create(void) { return 0u; }
fn vulkan_device_destroy(u64 devHandle) { (void) devHandle; }
string vulkan_device_name(u64 devHandle) { (void) devHandle; return "none"; }
u64 vulkan_device_max_buffer_bytes(u64 devHandle) { (void) devHandle; return 0u; }
bool vulkan_device_has_unified_memory(u64 devHandle) { (void) devHandle; return false; }
bool vulkan_device_wait_idle(u64 devHandle) { (void) devHandle; return false; }
u64 vulkan_buffer_alloc(u64 devHandle, bytes sizeBytes) { (void) devHandle; (void) sizeBytes; return 0u; }
fn vulkan_buffer_free(u64 bufHandle) { (void) bufHandle; }
bytes vulkan_buffer_size(u64 bufHandle) { (void) bufHandle; return 0u; }
bool vulkan_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len) { (void) bufHandle; (void) dstOffset; (void) src; (void) srcOffset; (void) len; return false; }
bool vulkan_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len) { (void) bufHandle; (void) srcOffset; (void) dst; (void) dstOffset; (void) len; return false; }
u64 vulkan_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat) { (void) devHandle; (void) width; (void) height; (void) pixelFormat; return 0u; }
fn vulkan_texture_free(u64 texHandle) { (void) texHandle; }
bool vulkan_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes) { (void) texHandle; (void) pixels; (void) rowStrideBytes; return false; }
bool vulkan_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes) { (void) texHandle; (void) outPixels; (void) rowStrideBytes; return false; }
bool vulkan_texture_clear(u64 devHandle, u64 texHandle, u32 rgba) { (void) devHandle; (void) texHandle; (void) rgba; return false; }
u64 vulkan_compute_pipeline_create(u64 devHandle, string spvPath, string entryName) { (void) devHandle; (void) spvPath; (void) entryName; return 0u; }
fn vulkan_compute_pipeline_destroy(u64 pipeHandle) { (void) pipeHandle; }
bool vulkan_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads) { (void) devHandle; (void) pipeHandle; (void) buf0; (void) buf1; (void) buf2; (void) threads; return false; }

#endif
