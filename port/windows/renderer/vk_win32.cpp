// written by tools/windowsrender.py from vulkan_core.h and vulkan_win32.h (#4724): the Vulkan functions,
// each looked up in the Vulkan loader on its first call: nothing of vulkan-1.dll is imported
#include <windows.h>
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>

void *PortVulkanProcAddress(const char *name);

extern "C" {
VkResult VKAPI_CALL vkCreateInstance(const VkInstanceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkInstance* pInstance)
{
    static PFN_vkCreateInstance loaded;
    if (!loaded)
        loaded = (PFN_vkCreateInstance)PortVulkanProcAddress("vkCreateInstance");
    return loaded(pCreateInfo, pAllocator, pInstance);
}
void VKAPI_CALL vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyInstance loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyInstance)PortVulkanProcAddress("vkDestroyInstance");
    loaded(instance, pAllocator);
}
VkResult VKAPI_CALL vkEnumeratePhysicalDevices(VkInstance instance, uint32_t* pPhysicalDeviceCount, VkPhysicalDevice* pPhysicalDevices)
{
    static PFN_vkEnumeratePhysicalDevices loaded;
    if (!loaded)
        loaded = (PFN_vkEnumeratePhysicalDevices)PortVulkanProcAddress("vkEnumeratePhysicalDevices");
    return loaded(instance, pPhysicalDeviceCount, pPhysicalDevices);
}
void VKAPI_CALL vkGetPhysicalDeviceFeatures(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures)
{
    static PFN_vkGetPhysicalDeviceFeatures loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFeatures)PortVulkanProcAddress("vkGetPhysicalDeviceFeatures");
    loaded(physicalDevice, pFeatures);
}
void VKAPI_CALL vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties)
{
    static PFN_vkGetPhysicalDeviceFormatProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFormatProperties)PortVulkanProcAddress("vkGetPhysicalDeviceFormatProperties");
    loaded(physicalDevice, format, pFormatProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* pImageFormatProperties)
{
    static PFN_vkGetPhysicalDeviceImageFormatProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceImageFormatProperties)PortVulkanProcAddress("vkGetPhysicalDeviceImageFormatProperties");
    return loaded(physicalDevice, format, type, tiling, usage, flags, pImageFormatProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties)
{
    static PFN_vkGetPhysicalDeviceProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceProperties)PortVulkanProcAddress("vkGetPhysicalDeviceProperties");
    loaded(physicalDevice, pProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyProperties");
    loaded(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties)
{
    static PFN_vkGetPhysicalDeviceMemoryProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceMemoryProperties)PortVulkanProcAddress("vkGetPhysicalDeviceMemoryProperties");
    loaded(physicalDevice, pMemoryProperties);
}
PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char* pName)
{
    static PFN_vkGetInstanceProcAddr loaded;
    if (!loaded)
        loaded = (PFN_vkGetInstanceProcAddr)PortVulkanProcAddress("vkGetInstanceProcAddr");
    return loaded(instance, pName);
}
PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char* pName)
{
    static PFN_vkGetDeviceProcAddr loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceProcAddr)PortVulkanProcAddress("vkGetDeviceProcAddr");
    return loaded(device, pName);
}
VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDevice* pDevice)
{
    static PFN_vkCreateDevice loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDevice)PortVulkanProcAddress("vkCreateDevice");
    return loaded(physicalDevice, pCreateInfo, pAllocator, pDevice);
}
void VKAPI_CALL vkDestroyDevice(VkDevice device, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDevice loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDevice)PortVulkanProcAddress("vkDestroyDevice");
    loaded(device, pAllocator);
}
VkResult VKAPI_CALL vkEnumerateInstanceExtensionProperties(const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties)
{
    static PFN_vkEnumerateInstanceExtensionProperties loaded;
    if (!loaded)
        loaded = (PFN_vkEnumerateInstanceExtensionProperties)PortVulkanProcAddress("vkEnumerateInstanceExtensionProperties");
    return loaded(pLayerName, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice, const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties)
{
    static PFN_vkEnumerateDeviceExtensionProperties loaded;
    if (!loaded)
        loaded = (PFN_vkEnumerateDeviceExtensionProperties)PortVulkanProcAddress("vkEnumerateDeviceExtensionProperties");
    return loaded(physicalDevice, pLayerName, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkEnumerateInstanceLayerProperties(uint32_t* pPropertyCount, VkLayerProperties* pProperties)
{
    static PFN_vkEnumerateInstanceLayerProperties loaded;
    if (!loaded)
        loaded = (PFN_vkEnumerateInstanceLayerProperties)PortVulkanProcAddress("vkEnumerateInstanceLayerProperties");
    return loaded(pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkEnumerateDeviceLayerProperties(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkLayerProperties* pProperties)
{
    static PFN_vkEnumerateDeviceLayerProperties loaded;
    if (!loaded)
        loaded = (PFN_vkEnumerateDeviceLayerProperties)PortVulkanProcAddress("vkEnumerateDeviceLayerProperties");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
void VKAPI_CALL vkGetDeviceQueue(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue* pQueue)
{
    static PFN_vkGetDeviceQueue loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceQueue)PortVulkanProcAddress("vkGetDeviceQueue");
    loaded(device, queueFamilyIndex, queueIndex, pQueue);
}
VkResult VKAPI_CALL vkQueueSubmit(VkQueue queue, uint32_t submitCount, const VkSubmitInfo* pSubmits, VkFence fence)
{
    static PFN_vkQueueSubmit loaded;
    if (!loaded)
        loaded = (PFN_vkQueueSubmit)PortVulkanProcAddress("vkQueueSubmit");
    return loaded(queue, submitCount, pSubmits, fence);
}
VkResult VKAPI_CALL vkQueueWaitIdle(VkQueue queue)
{
    static PFN_vkQueueWaitIdle loaded;
    if (!loaded)
        loaded = (PFN_vkQueueWaitIdle)PortVulkanProcAddress("vkQueueWaitIdle");
    return loaded(queue);
}
VkResult VKAPI_CALL vkDeviceWaitIdle(VkDevice device)
{
    static PFN_vkDeviceWaitIdle loaded;
    if (!loaded)
        loaded = (PFN_vkDeviceWaitIdle)PortVulkanProcAddress("vkDeviceWaitIdle");
    return loaded(device);
}
VkResult VKAPI_CALL vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo* pAllocateInfo, const VkAllocationCallbacks* pAllocator, VkDeviceMemory* pMemory)
{
    static PFN_vkAllocateMemory loaded;
    if (!loaded)
        loaded = (PFN_vkAllocateMemory)PortVulkanProcAddress("vkAllocateMemory");
    return loaded(device, pAllocateInfo, pAllocator, pMemory);
}
void VKAPI_CALL vkFreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkFreeMemory loaded;
    if (!loaded)
        loaded = (PFN_vkFreeMemory)PortVulkanProcAddress("vkFreeMemory");
    loaded(device, memory, pAllocator);
}
VkResult VKAPI_CALL vkMapMemory(VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void** ppData)
{
    static PFN_vkMapMemory loaded;
    if (!loaded)
        loaded = (PFN_vkMapMemory)PortVulkanProcAddress("vkMapMemory");
    return loaded(device, memory, offset, size, flags, ppData);
}
void VKAPI_CALL vkUnmapMemory(VkDevice device, VkDeviceMemory memory)
{
    static PFN_vkUnmapMemory loaded;
    if (!loaded)
        loaded = (PFN_vkUnmapMemory)PortVulkanProcAddress("vkUnmapMemory");
    loaded(device, memory);
}
VkResult VKAPI_CALL vkFlushMappedMemoryRanges(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges)
{
    static PFN_vkFlushMappedMemoryRanges loaded;
    if (!loaded)
        loaded = (PFN_vkFlushMappedMemoryRanges)PortVulkanProcAddress("vkFlushMappedMemoryRanges");
    return loaded(device, memoryRangeCount, pMemoryRanges);
}
VkResult VKAPI_CALL vkInvalidateMappedMemoryRanges(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges)
{
    static PFN_vkInvalidateMappedMemoryRanges loaded;
    if (!loaded)
        loaded = (PFN_vkInvalidateMappedMemoryRanges)PortVulkanProcAddress("vkInvalidateMappedMemoryRanges");
    return loaded(device, memoryRangeCount, pMemoryRanges);
}
void VKAPI_CALL vkGetDeviceMemoryCommitment(VkDevice device, VkDeviceMemory memory, VkDeviceSize* pCommittedMemoryInBytes)
{
    static PFN_vkGetDeviceMemoryCommitment loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceMemoryCommitment)PortVulkanProcAddress("vkGetDeviceMemoryCommitment");
    loaded(device, memory, pCommittedMemoryInBytes);
}
VkResult VKAPI_CALL vkBindBufferMemory(VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset)
{
    static PFN_vkBindBufferMemory loaded;
    if (!loaded)
        loaded = (PFN_vkBindBufferMemory)PortVulkanProcAddress("vkBindBufferMemory");
    return loaded(device, buffer, memory, memoryOffset);
}
VkResult VKAPI_CALL vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset)
{
    static PFN_vkBindImageMemory loaded;
    if (!loaded)
        loaded = (PFN_vkBindImageMemory)PortVulkanProcAddress("vkBindImageMemory");
    return loaded(device, image, memory, memoryOffset);
}
void VKAPI_CALL vkGetBufferMemoryRequirements(VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements)
{
    static PFN_vkGetBufferMemoryRequirements loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferMemoryRequirements)PortVulkanProcAddress("vkGetBufferMemoryRequirements");
    loaded(device, buffer, pMemoryRequirements);
}
void VKAPI_CALL vkGetImageMemoryRequirements(VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements)
{
    static PFN_vkGetImageMemoryRequirements loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageMemoryRequirements)PortVulkanProcAddress("vkGetImageMemoryRequirements");
    loaded(device, image, pMemoryRequirements);
}
void VKAPI_CALL vkGetImageSparseMemoryRequirements(VkDevice device, VkImage image, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements* pSparseMemoryRequirements)
{
    static PFN_vkGetImageSparseMemoryRequirements loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSparseMemoryRequirements)PortVulkanProcAddress("vkGetImageSparseMemoryRequirements");
    loaded(device, image, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}
void VKAPI_CALL vkGetPhysicalDeviceSparseImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImageTiling tiling, uint32_t* pPropertyCount, VkSparseImageFormatProperties* pProperties)
{
    static PFN_vkGetPhysicalDeviceSparseImageFormatProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSparseImageFormatProperties)PortVulkanProcAddress("vkGetPhysicalDeviceSparseImageFormatProperties");
    loaded(physicalDevice, format, type, samples, usage, tiling, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkQueueBindSparse(VkQueue queue, uint32_t bindInfoCount, const VkBindSparseInfo* pBindInfo, VkFence fence)
{
    static PFN_vkQueueBindSparse loaded;
    if (!loaded)
        loaded = (PFN_vkQueueBindSparse)PortVulkanProcAddress("vkQueueBindSparse");
    return loaded(queue, bindInfoCount, pBindInfo, fence);
}
VkResult VKAPI_CALL vkCreateFence(VkDevice device, const VkFenceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence)
{
    static PFN_vkCreateFence loaded;
    if (!loaded)
        loaded = (PFN_vkCreateFence)PortVulkanProcAddress("vkCreateFence");
    return loaded(device, pCreateInfo, pAllocator, pFence);
}
void VKAPI_CALL vkDestroyFence(VkDevice device, VkFence fence, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyFence loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyFence)PortVulkanProcAddress("vkDestroyFence");
    loaded(device, fence, pAllocator);
}
VkResult VKAPI_CALL vkResetFences(VkDevice device, uint32_t fenceCount, const VkFence* pFences)
{
    static PFN_vkResetFences loaded;
    if (!loaded)
        loaded = (PFN_vkResetFences)PortVulkanProcAddress("vkResetFences");
    return loaded(device, fenceCount, pFences);
}
VkResult VKAPI_CALL vkGetFenceStatus(VkDevice device, VkFence fence)
{
    static PFN_vkGetFenceStatus loaded;
    if (!loaded)
        loaded = (PFN_vkGetFenceStatus)PortVulkanProcAddress("vkGetFenceStatus");
    return loaded(device, fence);
}
VkResult VKAPI_CALL vkWaitForFences(VkDevice device, uint32_t fenceCount, const VkFence* pFences, VkBool32 waitAll, uint64_t timeout)
{
    static PFN_vkWaitForFences loaded;
    if (!loaded)
        loaded = (PFN_vkWaitForFences)PortVulkanProcAddress("vkWaitForFences");
    return loaded(device, fenceCount, pFences, waitAll, timeout);
}
VkResult VKAPI_CALL vkCreateSemaphore(VkDevice device, const VkSemaphoreCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSemaphore* pSemaphore)
{
    static PFN_vkCreateSemaphore loaded;
    if (!loaded)
        loaded = (PFN_vkCreateSemaphore)PortVulkanProcAddress("vkCreateSemaphore");
    return loaded(device, pCreateInfo, pAllocator, pSemaphore);
}
void VKAPI_CALL vkDestroySemaphore(VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroySemaphore loaded;
    if (!loaded)
        loaded = (PFN_vkDestroySemaphore)PortVulkanProcAddress("vkDestroySemaphore");
    loaded(device, semaphore, pAllocator);
}
VkResult VKAPI_CALL vkCreateQueryPool(VkDevice device, const VkQueryPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkQueryPool* pQueryPool)
{
    static PFN_vkCreateQueryPool loaded;
    if (!loaded)
        loaded = (PFN_vkCreateQueryPool)PortVulkanProcAddress("vkCreateQueryPool");
    return loaded(device, pCreateInfo, pAllocator, pQueryPool);
}
void VKAPI_CALL vkDestroyQueryPool(VkDevice device, VkQueryPool queryPool, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyQueryPool loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyQueryPool)PortVulkanProcAddress("vkDestroyQueryPool");
    loaded(device, queryPool, pAllocator);
}
VkResult VKAPI_CALL vkGetQueryPoolResults(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, size_t dataSize, void* pData, VkDeviceSize stride, VkQueryResultFlags flags)
{
    static PFN_vkGetQueryPoolResults loaded;
    if (!loaded)
        loaded = (PFN_vkGetQueryPoolResults)PortVulkanProcAddress("vkGetQueryPoolResults");
    return loaded(device, queryPool, firstQuery, queryCount, dataSize, pData, stride, flags);
}
VkResult VKAPI_CALL vkCreateBuffer(VkDevice device, const VkBufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBuffer* pBuffer)
{
    static PFN_vkCreateBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCreateBuffer)PortVulkanProcAddress("vkCreateBuffer");
    return loaded(device, pCreateInfo, pAllocator, pBuffer);
}
void VKAPI_CALL vkDestroyBuffer(VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyBuffer)PortVulkanProcAddress("vkDestroyBuffer");
    loaded(device, buffer, pAllocator);
}
VkResult VKAPI_CALL vkCreateImage(VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage)
{
    static PFN_vkCreateImage loaded;
    if (!loaded)
        loaded = (PFN_vkCreateImage)PortVulkanProcAddress("vkCreateImage");
    return loaded(device, pCreateInfo, pAllocator, pImage);
}
void VKAPI_CALL vkDestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyImage loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyImage)PortVulkanProcAddress("vkDestroyImage");
    loaded(device, image, pAllocator);
}
void VKAPI_CALL vkGetImageSubresourceLayout(VkDevice device, VkImage image, const VkImageSubresource* pSubresource, VkSubresourceLayout* pLayout)
{
    static PFN_vkGetImageSubresourceLayout loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSubresourceLayout)PortVulkanProcAddress("vkGetImageSubresourceLayout");
    loaded(device, image, pSubresource, pLayout);
}
VkResult VKAPI_CALL vkCreateImageView(VkDevice device, const VkImageViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImageView* pView)
{
    static PFN_vkCreateImageView loaded;
    if (!loaded)
        loaded = (PFN_vkCreateImageView)PortVulkanProcAddress("vkCreateImageView");
    return loaded(device, pCreateInfo, pAllocator, pView);
}
void VKAPI_CALL vkDestroyImageView(VkDevice device, VkImageView imageView, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyImageView loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyImageView)PortVulkanProcAddress("vkDestroyImageView");
    loaded(device, imageView, pAllocator);
}
VkResult VKAPI_CALL vkCreateCommandPool(VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCommandPool* pCommandPool)
{
    static PFN_vkCreateCommandPool loaded;
    if (!loaded)
        loaded = (PFN_vkCreateCommandPool)PortVulkanProcAddress("vkCreateCommandPool");
    return loaded(device, pCreateInfo, pAllocator, pCommandPool);
}
void VKAPI_CALL vkDestroyCommandPool(VkDevice device, VkCommandPool commandPool, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyCommandPool loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyCommandPool)PortVulkanProcAddress("vkDestroyCommandPool");
    loaded(device, commandPool, pAllocator);
}
VkResult VKAPI_CALL vkResetCommandPool(VkDevice device, VkCommandPool commandPool, VkCommandPoolResetFlags flags)
{
    static PFN_vkResetCommandPool loaded;
    if (!loaded)
        loaded = (PFN_vkResetCommandPool)PortVulkanProcAddress("vkResetCommandPool");
    return loaded(device, commandPool, flags);
}
VkResult VKAPI_CALL vkAllocateCommandBuffers(VkDevice device, const VkCommandBufferAllocateInfo* pAllocateInfo, VkCommandBuffer* pCommandBuffers)
{
    static PFN_vkAllocateCommandBuffers loaded;
    if (!loaded)
        loaded = (PFN_vkAllocateCommandBuffers)PortVulkanProcAddress("vkAllocateCommandBuffers");
    return loaded(device, pAllocateInfo, pCommandBuffers);
}
void VKAPI_CALL vkFreeCommandBuffers(VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers)
{
    static PFN_vkFreeCommandBuffers loaded;
    if (!loaded)
        loaded = (PFN_vkFreeCommandBuffers)PortVulkanProcAddress("vkFreeCommandBuffers");
    loaded(device, commandPool, commandBufferCount, pCommandBuffers);
}
VkResult VKAPI_CALL vkBeginCommandBuffer(VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo* pBeginInfo)
{
    static PFN_vkBeginCommandBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkBeginCommandBuffer)PortVulkanProcAddress("vkBeginCommandBuffer");
    return loaded(commandBuffer, pBeginInfo);
}
VkResult VKAPI_CALL vkEndCommandBuffer(VkCommandBuffer commandBuffer)
{
    static PFN_vkEndCommandBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkEndCommandBuffer)PortVulkanProcAddress("vkEndCommandBuffer");
    return loaded(commandBuffer);
}
VkResult VKAPI_CALL vkResetCommandBuffer(VkCommandBuffer commandBuffer, VkCommandBufferResetFlags flags)
{
    static PFN_vkResetCommandBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkResetCommandBuffer)PortVulkanProcAddress("vkResetCommandBuffer");
    return loaded(commandBuffer, flags);
}
void VKAPI_CALL vkCmdCopyBuffer(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferCopy* pRegions)
{
    static PFN_vkCmdCopyBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyBuffer)PortVulkanProcAddress("vkCmdCopyBuffer");
    loaded(commandBuffer, srcBuffer, dstBuffer, regionCount, pRegions);
}
void VKAPI_CALL vkCmdCopyImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageCopy* pRegions)
{
    static PFN_vkCmdCopyImage loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImage)PortVulkanProcAddress("vkCmdCopyImage");
    loaded(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
}
void VKAPI_CALL vkCmdCopyBufferToImage(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkBufferImageCopy* pRegions)
{
    static PFN_vkCmdCopyBufferToImage loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyBufferToImage)PortVulkanProcAddress("vkCmdCopyBufferToImage");
    loaded(commandBuffer, srcBuffer, dstImage, dstImageLayout, regionCount, pRegions);
}
void VKAPI_CALL vkCmdCopyImageToBuffer(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy* pRegions)
{
    static PFN_vkCmdCopyImageToBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImageToBuffer)PortVulkanProcAddress("vkCmdCopyImageToBuffer");
    loaded(commandBuffer, srcImage, srcImageLayout, dstBuffer, regionCount, pRegions);
}
void VKAPI_CALL vkCmdUpdateBuffer(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize dataSize, const void* pData)
{
    static PFN_vkCmdUpdateBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCmdUpdateBuffer)PortVulkanProcAddress("vkCmdUpdateBuffer");
    loaded(commandBuffer, dstBuffer, dstOffset, dataSize, pData);
}
void VKAPI_CALL vkCmdFillBuffer(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize size, uint32_t data)
{
    static PFN_vkCmdFillBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCmdFillBuffer)PortVulkanProcAddress("vkCmdFillBuffer");
    loaded(commandBuffer, dstBuffer, dstOffset, size, data);
}
void VKAPI_CALL vkCmdPipelineBarrier(VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers)
{
    static PFN_vkCmdPipelineBarrier loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPipelineBarrier)PortVulkanProcAddress("vkCmdPipelineBarrier");
    loaded(commandBuffer, srcStageMask, dstStageMask, dependencyFlags, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
}
void VKAPI_CALL vkCmdBeginQuery(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags)
{
    static PFN_vkCmdBeginQuery loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginQuery)PortVulkanProcAddress("vkCmdBeginQuery");
    loaded(commandBuffer, queryPool, query, flags);
}
void VKAPI_CALL vkCmdEndQuery(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query)
{
    static PFN_vkCmdEndQuery loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndQuery)PortVulkanProcAddress("vkCmdEndQuery");
    loaded(commandBuffer, queryPool, query);
}
void VKAPI_CALL vkCmdResetQueryPool(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount)
{
    static PFN_vkCmdResetQueryPool loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResetQueryPool)PortVulkanProcAddress("vkCmdResetQueryPool");
    loaded(commandBuffer, queryPool, firstQuery, queryCount);
}
void VKAPI_CALL vkCmdWriteTimestamp(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkQueryPool queryPool, uint32_t query)
{
    static PFN_vkCmdWriteTimestamp loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteTimestamp)PortVulkanProcAddress("vkCmdWriteTimestamp");
    loaded(commandBuffer, pipelineStage, queryPool, query);
}
void VKAPI_CALL vkCmdCopyQueryPoolResults(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize stride, VkQueryResultFlags flags)
{
    static PFN_vkCmdCopyQueryPoolResults loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyQueryPoolResults)PortVulkanProcAddress("vkCmdCopyQueryPoolResults");
    loaded(commandBuffer, queryPool, firstQuery, queryCount, dstBuffer, dstOffset, stride, flags);
}
void VKAPI_CALL vkCmdExecuteCommands(VkCommandBuffer commandBuffer, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers)
{
    static PFN_vkCmdExecuteCommands loaded;
    if (!loaded)
        loaded = (PFN_vkCmdExecuteCommands)PortVulkanProcAddress("vkCmdExecuteCommands");
    loaded(commandBuffer, commandBufferCount, pCommandBuffers);
}
VkResult VKAPI_CALL vkCreateEvent(VkDevice device, const VkEventCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkEvent* pEvent)
{
    static PFN_vkCreateEvent loaded;
    if (!loaded)
        loaded = (PFN_vkCreateEvent)PortVulkanProcAddress("vkCreateEvent");
    return loaded(device, pCreateInfo, pAllocator, pEvent);
}
void VKAPI_CALL vkDestroyEvent(VkDevice device, VkEvent event, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyEvent loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyEvent)PortVulkanProcAddress("vkDestroyEvent");
    loaded(device, event, pAllocator);
}
VkResult VKAPI_CALL vkGetEventStatus(VkDevice device, VkEvent event)
{
    static PFN_vkGetEventStatus loaded;
    if (!loaded)
        loaded = (PFN_vkGetEventStatus)PortVulkanProcAddress("vkGetEventStatus");
    return loaded(device, event);
}
VkResult VKAPI_CALL vkSetEvent(VkDevice device, VkEvent event)
{
    static PFN_vkSetEvent loaded;
    if (!loaded)
        loaded = (PFN_vkSetEvent)PortVulkanProcAddress("vkSetEvent");
    return loaded(device, event);
}
VkResult VKAPI_CALL vkResetEvent(VkDevice device, VkEvent event)
{
    static PFN_vkResetEvent loaded;
    if (!loaded)
        loaded = (PFN_vkResetEvent)PortVulkanProcAddress("vkResetEvent");
    return loaded(device, event);
}
VkResult VKAPI_CALL vkCreateBufferView(VkDevice device, const VkBufferViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBufferView* pView)
{
    static PFN_vkCreateBufferView loaded;
    if (!loaded)
        loaded = (PFN_vkCreateBufferView)PortVulkanProcAddress("vkCreateBufferView");
    return loaded(device, pCreateInfo, pAllocator, pView);
}
void VKAPI_CALL vkDestroyBufferView(VkDevice device, VkBufferView bufferView, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyBufferView loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyBufferView)PortVulkanProcAddress("vkDestroyBufferView");
    loaded(device, bufferView, pAllocator);
}
VkResult VKAPI_CALL vkCreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule)
{
    static PFN_vkCreateShaderModule loaded;
    if (!loaded)
        loaded = (PFN_vkCreateShaderModule)PortVulkanProcAddress("vkCreateShaderModule");
    return loaded(device, pCreateInfo, pAllocator, pShaderModule);
}
void VKAPI_CALL vkDestroyShaderModule(VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyShaderModule loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyShaderModule)PortVulkanProcAddress("vkDestroyShaderModule");
    loaded(device, shaderModule, pAllocator);
}
VkResult VKAPI_CALL vkCreatePipelineCache(VkDevice device, const VkPipelineCacheCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineCache* pPipelineCache)
{
    static PFN_vkCreatePipelineCache loaded;
    if (!loaded)
        loaded = (PFN_vkCreatePipelineCache)PortVulkanProcAddress("vkCreatePipelineCache");
    return loaded(device, pCreateInfo, pAllocator, pPipelineCache);
}
void VKAPI_CALL vkDestroyPipelineCache(VkDevice device, VkPipelineCache pipelineCache, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyPipelineCache loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyPipelineCache)PortVulkanProcAddress("vkDestroyPipelineCache");
    loaded(device, pipelineCache, pAllocator);
}
VkResult VKAPI_CALL vkGetPipelineCacheData(VkDevice device, VkPipelineCache pipelineCache, size_t* pDataSize, void* pData)
{
    static PFN_vkGetPipelineCacheData loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineCacheData)PortVulkanProcAddress("vkGetPipelineCacheData");
    return loaded(device, pipelineCache, pDataSize, pData);
}
VkResult VKAPI_CALL vkMergePipelineCaches(VkDevice device, VkPipelineCache dstCache, uint32_t srcCacheCount, const VkPipelineCache* pSrcCaches)
{
    static PFN_vkMergePipelineCaches loaded;
    if (!loaded)
        loaded = (PFN_vkMergePipelineCaches)PortVulkanProcAddress("vkMergePipelineCaches");
    return loaded(device, dstCache, srcCacheCount, pSrcCaches);
}
VkResult VKAPI_CALL vkCreateComputePipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkComputePipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    static PFN_vkCreateComputePipelines loaded;
    if (!loaded)
        loaded = (PFN_vkCreateComputePipelines)PortVulkanProcAddress("vkCreateComputePipelines");
    return loaded(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}
void VKAPI_CALL vkDestroyPipeline(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyPipeline loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyPipeline)PortVulkanProcAddress("vkDestroyPipeline");
    loaded(device, pipeline, pAllocator);
}
VkResult VKAPI_CALL vkCreatePipelineLayout(VkDevice device, const VkPipelineLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineLayout* pPipelineLayout)
{
    static PFN_vkCreatePipelineLayout loaded;
    if (!loaded)
        loaded = (PFN_vkCreatePipelineLayout)PortVulkanProcAddress("vkCreatePipelineLayout");
    return loaded(device, pCreateInfo, pAllocator, pPipelineLayout);
}
void VKAPI_CALL vkDestroyPipelineLayout(VkDevice device, VkPipelineLayout pipelineLayout, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyPipelineLayout loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyPipelineLayout)PortVulkanProcAddress("vkDestroyPipelineLayout");
    loaded(device, pipelineLayout, pAllocator);
}
VkResult VKAPI_CALL vkCreateSampler(VkDevice device, const VkSamplerCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSampler* pSampler)
{
    static PFN_vkCreateSampler loaded;
    if (!loaded)
        loaded = (PFN_vkCreateSampler)PortVulkanProcAddress("vkCreateSampler");
    return loaded(device, pCreateInfo, pAllocator, pSampler);
}
void VKAPI_CALL vkDestroySampler(VkDevice device, VkSampler sampler, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroySampler loaded;
    if (!loaded)
        loaded = (PFN_vkDestroySampler)PortVulkanProcAddress("vkDestroySampler");
    loaded(device, sampler, pAllocator);
}
VkResult VKAPI_CALL vkCreateDescriptorSetLayout(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorSetLayout* pSetLayout)
{
    static PFN_vkCreateDescriptorSetLayout loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDescriptorSetLayout)PortVulkanProcAddress("vkCreateDescriptorSetLayout");
    return loaded(device, pCreateInfo, pAllocator, pSetLayout);
}
void VKAPI_CALL vkDestroyDescriptorSetLayout(VkDevice device, VkDescriptorSetLayout descriptorSetLayout, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDescriptorSetLayout loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDescriptorSetLayout)PortVulkanProcAddress("vkDestroyDescriptorSetLayout");
    loaded(device, descriptorSetLayout, pAllocator);
}
VkResult VKAPI_CALL vkCreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorPool* pDescriptorPool)
{
    static PFN_vkCreateDescriptorPool loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDescriptorPool)PortVulkanProcAddress("vkCreateDescriptorPool");
    return loaded(device, pCreateInfo, pAllocator, pDescriptorPool);
}
void VKAPI_CALL vkDestroyDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDescriptorPool loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDescriptorPool)PortVulkanProcAddress("vkDestroyDescriptorPool");
    loaded(device, descriptorPool, pAllocator);
}
VkResult VKAPI_CALL vkResetDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, VkDescriptorPoolResetFlags flags)
{
    static PFN_vkResetDescriptorPool loaded;
    if (!loaded)
        loaded = (PFN_vkResetDescriptorPool)PortVulkanProcAddress("vkResetDescriptorPool");
    return loaded(device, descriptorPool, flags);
}
VkResult VKAPI_CALL vkAllocateDescriptorSets(VkDevice device, const VkDescriptorSetAllocateInfo* pAllocateInfo, VkDescriptorSet* pDescriptorSets)
{
    static PFN_vkAllocateDescriptorSets loaded;
    if (!loaded)
        loaded = (PFN_vkAllocateDescriptorSets)PortVulkanProcAddress("vkAllocateDescriptorSets");
    return loaded(device, pAllocateInfo, pDescriptorSets);
}
VkResult VKAPI_CALL vkFreeDescriptorSets(VkDevice device, VkDescriptorPool descriptorPool, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets)
{
    static PFN_vkFreeDescriptorSets loaded;
    if (!loaded)
        loaded = (PFN_vkFreeDescriptorSets)PortVulkanProcAddress("vkFreeDescriptorSets");
    return loaded(device, descriptorPool, descriptorSetCount, pDescriptorSets);
}
void VKAPI_CALL vkUpdateDescriptorSets(VkDevice device, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites, uint32_t descriptorCopyCount, const VkCopyDescriptorSet* pDescriptorCopies)
{
    static PFN_vkUpdateDescriptorSets loaded;
    if (!loaded)
        loaded = (PFN_vkUpdateDescriptorSets)PortVulkanProcAddress("vkUpdateDescriptorSets");
    loaded(device, descriptorWriteCount, pDescriptorWrites, descriptorCopyCount, pDescriptorCopies);
}
void VKAPI_CALL vkCmdBindPipeline(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline)
{
    static PFN_vkCmdBindPipeline loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindPipeline)PortVulkanProcAddress("vkCmdBindPipeline");
    loaded(commandBuffer, pipelineBindPoint, pipeline);
}
void VKAPI_CALL vkCmdBindDescriptorSets(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets, uint32_t dynamicOffsetCount, const uint32_t* pDynamicOffsets)
{
    static PFN_vkCmdBindDescriptorSets loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindDescriptorSets)PortVulkanProcAddress("vkCmdBindDescriptorSets");
    loaded(commandBuffer, pipelineBindPoint, layout, firstSet, descriptorSetCount, pDescriptorSets, dynamicOffsetCount, pDynamicOffsets);
}
void VKAPI_CALL vkCmdClearColorImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearColorValue* pColor, uint32_t rangeCount, const VkImageSubresourceRange* pRanges)
{
    static PFN_vkCmdClearColorImage loaded;
    if (!loaded)
        loaded = (PFN_vkCmdClearColorImage)PortVulkanProcAddress("vkCmdClearColorImage");
    loaded(commandBuffer, image, imageLayout, pColor, rangeCount, pRanges);
}
void VKAPI_CALL vkCmdDispatch(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    static PFN_vkCmdDispatch loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatch)PortVulkanProcAddress("vkCmdDispatch");
    loaded(commandBuffer, groupCountX, groupCountY, groupCountZ);
}
void VKAPI_CALL vkCmdDispatchIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset)
{
    static PFN_vkCmdDispatchIndirect loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatchIndirect)PortVulkanProcAddress("vkCmdDispatchIndirect");
    loaded(commandBuffer, buffer, offset);
}
void VKAPI_CALL vkCmdSetEvent(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask)
{
    static PFN_vkCmdSetEvent loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetEvent)PortVulkanProcAddress("vkCmdSetEvent");
    loaded(commandBuffer, event, stageMask);
}
void VKAPI_CALL vkCmdResetEvent(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask)
{
    static PFN_vkCmdResetEvent loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResetEvent)PortVulkanProcAddress("vkCmdResetEvent");
    loaded(commandBuffer, event, stageMask);
}
void VKAPI_CALL vkCmdWaitEvents(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers)
{
    static PFN_vkCmdWaitEvents loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWaitEvents)PortVulkanProcAddress("vkCmdWaitEvents");
    loaded(commandBuffer, eventCount, pEvents, srcStageMask, dstStageMask, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
}
void VKAPI_CALL vkCmdPushConstants(VkCommandBuffer commandBuffer, VkPipelineLayout layout, VkShaderStageFlags stageFlags, uint32_t offset, uint32_t size, const void* pValues)
{
    static PFN_vkCmdPushConstants loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushConstants)PortVulkanProcAddress("vkCmdPushConstants");
    loaded(commandBuffer, layout, stageFlags, offset, size, pValues);
}
VkResult VKAPI_CALL vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    static PFN_vkCreateGraphicsPipelines loaded;
    if (!loaded)
        loaded = (PFN_vkCreateGraphicsPipelines)PortVulkanProcAddress("vkCreateGraphicsPipelines");
    return loaded(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}
VkResult VKAPI_CALL vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFramebuffer* pFramebuffer)
{
    static PFN_vkCreateFramebuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCreateFramebuffer)PortVulkanProcAddress("vkCreateFramebuffer");
    return loaded(device, pCreateInfo, pAllocator, pFramebuffer);
}
void VKAPI_CALL vkDestroyFramebuffer(VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyFramebuffer loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyFramebuffer)PortVulkanProcAddress("vkDestroyFramebuffer");
    loaded(device, framebuffer, pAllocator);
}
VkResult VKAPI_CALL vkCreateRenderPass(VkDevice device, const VkRenderPassCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass)
{
    static PFN_vkCreateRenderPass loaded;
    if (!loaded)
        loaded = (PFN_vkCreateRenderPass)PortVulkanProcAddress("vkCreateRenderPass");
    return loaded(device, pCreateInfo, pAllocator, pRenderPass);
}
void VKAPI_CALL vkDestroyRenderPass(VkDevice device, VkRenderPass renderPass, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyRenderPass loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyRenderPass)PortVulkanProcAddress("vkDestroyRenderPass");
    loaded(device, renderPass, pAllocator);
}
void VKAPI_CALL vkGetRenderAreaGranularity(VkDevice device, VkRenderPass renderPass, VkExtent2D* pGranularity)
{
    static PFN_vkGetRenderAreaGranularity loaded;
    if (!loaded)
        loaded = (PFN_vkGetRenderAreaGranularity)PortVulkanProcAddress("vkGetRenderAreaGranularity");
    loaded(device, renderPass, pGranularity);
}
void VKAPI_CALL vkCmdSetViewport(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewport* pViewports)
{
    static PFN_vkCmdSetViewport loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewport)PortVulkanProcAddress("vkCmdSetViewport");
    loaded(commandBuffer, firstViewport, viewportCount, pViewports);
}
void VKAPI_CALL vkCmdSetScissor(VkCommandBuffer commandBuffer, uint32_t firstScissor, uint32_t scissorCount, const VkRect2D* pScissors)
{
    static PFN_vkCmdSetScissor loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetScissor)PortVulkanProcAddress("vkCmdSetScissor");
    loaded(commandBuffer, firstScissor, scissorCount, pScissors);
}
void VKAPI_CALL vkCmdSetLineWidth(VkCommandBuffer commandBuffer, float lineWidth)
{
    static PFN_vkCmdSetLineWidth loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLineWidth)PortVulkanProcAddress("vkCmdSetLineWidth");
    loaded(commandBuffer, lineWidth);
}
void VKAPI_CALL vkCmdSetDepthBias(VkCommandBuffer commandBuffer, float depthBiasConstantFactor, float depthBiasClamp, float depthBiasSlopeFactor)
{
    static PFN_vkCmdSetDepthBias loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBias)PortVulkanProcAddress("vkCmdSetDepthBias");
    loaded(commandBuffer, depthBiasConstantFactor, depthBiasClamp, depthBiasSlopeFactor);
}
void VKAPI_CALL vkCmdSetBlendConstants(VkCommandBuffer commandBuffer, const float blendConstants[4])
{
    static PFN_vkCmdSetBlendConstants loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetBlendConstants)PortVulkanProcAddress("vkCmdSetBlendConstants");
    loaded(commandBuffer, blendConstants);
}
void VKAPI_CALL vkCmdSetDepthBounds(VkCommandBuffer commandBuffer, float minDepthBounds, float maxDepthBounds)
{
    static PFN_vkCmdSetDepthBounds loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBounds)PortVulkanProcAddress("vkCmdSetDepthBounds");
    loaded(commandBuffer, minDepthBounds, maxDepthBounds);
}
void VKAPI_CALL vkCmdSetStencilCompareMask(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t compareMask)
{
    static PFN_vkCmdSetStencilCompareMask loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilCompareMask)PortVulkanProcAddress("vkCmdSetStencilCompareMask");
    loaded(commandBuffer, faceMask, compareMask);
}
void VKAPI_CALL vkCmdSetStencilWriteMask(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t writeMask)
{
    static PFN_vkCmdSetStencilWriteMask loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilWriteMask)PortVulkanProcAddress("vkCmdSetStencilWriteMask");
    loaded(commandBuffer, faceMask, writeMask);
}
void VKAPI_CALL vkCmdSetStencilReference(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t reference)
{
    static PFN_vkCmdSetStencilReference loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilReference)PortVulkanProcAddress("vkCmdSetStencilReference");
    loaded(commandBuffer, faceMask, reference);
}
void VKAPI_CALL vkCmdBindIndexBuffer(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkIndexType indexType)
{
    static PFN_vkCmdBindIndexBuffer loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindIndexBuffer)PortVulkanProcAddress("vkCmdBindIndexBuffer");
    loaded(commandBuffer, buffer, offset, indexType);
}
void VKAPI_CALL vkCmdBindVertexBuffers(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets)
{
    static PFN_vkCmdBindVertexBuffers loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindVertexBuffers)PortVulkanProcAddress("vkCmdBindVertexBuffers");
    loaded(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets);
}
void VKAPI_CALL vkCmdDraw(VkCommandBuffer commandBuffer, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance)
{
    static PFN_vkCmdDraw loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDraw)PortVulkanProcAddress("vkCmdDraw");
    loaded(commandBuffer, vertexCount, instanceCount, firstVertex, firstInstance);
}
void VKAPI_CALL vkCmdDrawIndexed(VkCommandBuffer commandBuffer, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance)
{
    static PFN_vkCmdDrawIndexed loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexed)PortVulkanProcAddress("vkCmdDrawIndexed");
    loaded(commandBuffer, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
}
void VKAPI_CALL vkCmdDrawIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndirect loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirect)PortVulkanProcAddress("vkCmdDrawIndirect");
    loaded(commandBuffer, buffer, offset, drawCount, stride);
}
void VKAPI_CALL vkCmdDrawIndexedIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndexedIndirect loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexedIndirect)PortVulkanProcAddress("vkCmdDrawIndexedIndirect");
    loaded(commandBuffer, buffer, offset, drawCount, stride);
}
void VKAPI_CALL vkCmdBlitImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageBlit* pRegions, VkFilter filter)
{
    static PFN_vkCmdBlitImage loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBlitImage)PortVulkanProcAddress("vkCmdBlitImage");
    loaded(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions, filter);
}
void VKAPI_CALL vkCmdClearDepthStencilImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearDepthStencilValue* pDepthStencil, uint32_t rangeCount, const VkImageSubresourceRange* pRanges)
{
    static PFN_vkCmdClearDepthStencilImage loaded;
    if (!loaded)
        loaded = (PFN_vkCmdClearDepthStencilImage)PortVulkanProcAddress("vkCmdClearDepthStencilImage");
    loaded(commandBuffer, image, imageLayout, pDepthStencil, rangeCount, pRanges);
}
void VKAPI_CALL vkCmdClearAttachments(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkClearAttachment* pAttachments, uint32_t rectCount, const VkClearRect* pRects)
{
    static PFN_vkCmdClearAttachments loaded;
    if (!loaded)
        loaded = (PFN_vkCmdClearAttachments)PortVulkanProcAddress("vkCmdClearAttachments");
    loaded(commandBuffer, attachmentCount, pAttachments, rectCount, pRects);
}
void VKAPI_CALL vkCmdResolveImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageResolve* pRegions)
{
    static PFN_vkCmdResolveImage loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResolveImage)PortVulkanProcAddress("vkCmdResolveImage");
    loaded(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
}
void VKAPI_CALL vkCmdBeginRenderPass(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, VkSubpassContents contents)
{
    static PFN_vkCmdBeginRenderPass loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginRenderPass)PortVulkanProcAddress("vkCmdBeginRenderPass");
    loaded(commandBuffer, pRenderPassBegin, contents);
}
void VKAPI_CALL vkCmdNextSubpass(VkCommandBuffer commandBuffer, VkSubpassContents contents)
{
    static PFN_vkCmdNextSubpass loaded;
    if (!loaded)
        loaded = (PFN_vkCmdNextSubpass)PortVulkanProcAddress("vkCmdNextSubpass");
    loaded(commandBuffer, contents);
}
void VKAPI_CALL vkCmdEndRenderPass(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdEndRenderPass loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRenderPass)PortVulkanProcAddress("vkCmdEndRenderPass");
    loaded(commandBuffer);
}
VkResult VKAPI_CALL vkEnumerateInstanceVersion(uint32_t* pApiVersion)
{
    static PFN_vkEnumerateInstanceVersion loaded;
    if (!loaded)
        loaded = (PFN_vkEnumerateInstanceVersion)PortVulkanProcAddress("vkEnumerateInstanceVersion");
    return loaded(pApiVersion);
}
VkResult VKAPI_CALL vkBindBufferMemory2(VkDevice device, uint32_t bindInfoCount, const VkBindBufferMemoryInfo* pBindInfos)
{
    static PFN_vkBindBufferMemory2 loaded;
    if (!loaded)
        loaded = (PFN_vkBindBufferMemory2)PortVulkanProcAddress("vkBindBufferMemory2");
    return loaded(device, bindInfoCount, pBindInfos);
}
VkResult VKAPI_CALL vkBindImageMemory2(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos)
{
    static PFN_vkBindImageMemory2 loaded;
    if (!loaded)
        loaded = (PFN_vkBindImageMemory2)PortVulkanProcAddress("vkBindImageMemory2");
    return loaded(device, bindInfoCount, pBindInfos);
}
void VKAPI_CALL vkGetDeviceGroupPeerMemoryFeatures(VkDevice device, uint32_t heapIndex, uint32_t localDeviceIndex, uint32_t remoteDeviceIndex, VkPeerMemoryFeatureFlags* pPeerMemoryFeatures)
{
    static PFN_vkGetDeviceGroupPeerMemoryFeatures loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceGroupPeerMemoryFeatures)PortVulkanProcAddress("vkGetDeviceGroupPeerMemoryFeatures");
    loaded(device, heapIndex, localDeviceIndex, remoteDeviceIndex, pPeerMemoryFeatures);
}
void VKAPI_CALL vkCmdSetDeviceMask(VkCommandBuffer commandBuffer, uint32_t deviceMask)
{
    static PFN_vkCmdSetDeviceMask loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDeviceMask)PortVulkanProcAddress("vkCmdSetDeviceMask");
    loaded(commandBuffer, deviceMask);
}
VkResult VKAPI_CALL vkEnumeratePhysicalDeviceGroups(VkInstance instance, uint32_t* pPhysicalDeviceGroupCount, VkPhysicalDeviceGroupProperties* pPhysicalDeviceGroupProperties)
{
    static PFN_vkEnumeratePhysicalDeviceGroups loaded;
    if (!loaded)
        loaded = (PFN_vkEnumeratePhysicalDeviceGroups)PortVulkanProcAddress("vkEnumeratePhysicalDeviceGroups");
    return loaded(instance, pPhysicalDeviceGroupCount, pPhysicalDeviceGroupProperties);
}
void VKAPI_CALL vkGetImageMemoryRequirements2(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetImageMemoryRequirements2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageMemoryRequirements2)PortVulkanProcAddress("vkGetImageMemoryRequirements2");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetBufferMemoryRequirements2(VkDevice device, const VkBufferMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetBufferMemoryRequirements2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferMemoryRequirements2)PortVulkanProcAddress("vkGetBufferMemoryRequirements2");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetImageSparseMemoryRequirements2(VkDevice device, const VkImageSparseMemoryRequirementsInfo2* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    static PFN_vkGetImageSparseMemoryRequirements2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSparseMemoryRequirements2)PortVulkanProcAddress("vkGetImageSparseMemoryRequirements2");
    loaded(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}
void VKAPI_CALL vkGetPhysicalDeviceFeatures2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures)
{
    static PFN_vkGetPhysicalDeviceFeatures2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFeatures2)PortVulkanProcAddress("vkGetPhysicalDeviceFeatures2");
    loaded(physicalDevice, pFeatures);
}
void VKAPI_CALL vkGetPhysicalDeviceProperties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties)
{
    static PFN_vkGetPhysicalDeviceProperties2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceProperties2)PortVulkanProcAddress("vkGetPhysicalDeviceProperties2");
    loaded(physicalDevice, pProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties)
{
    static PFN_vkGetPhysicalDeviceFormatProperties2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFormatProperties2)PortVulkanProcAddress("vkGetPhysicalDeviceFormatProperties2");
    loaded(physicalDevice, format, pFormatProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceImageFormatProperties2(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo, VkImageFormatProperties2* pImageFormatProperties)
{
    static PFN_vkGetPhysicalDeviceImageFormatProperties2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceImageFormatProperties2)PortVulkanProcAddress("vkGetPhysicalDeviceImageFormatProperties2");
    return loaded(physicalDevice, pImageFormatInfo, pImageFormatProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties2(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties2* pQueueFamilyProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyProperties2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyProperties2)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyProperties2");
    loaded(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties2* pMemoryProperties)
{
    static PFN_vkGetPhysicalDeviceMemoryProperties2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceMemoryProperties2)PortVulkanProcAddress("vkGetPhysicalDeviceMemoryProperties2");
    loaded(physicalDevice, pMemoryProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceSparseImageFormatProperties2(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo, uint32_t* pPropertyCount, VkSparseImageFormatProperties2* pProperties)
{
    static PFN_vkGetPhysicalDeviceSparseImageFormatProperties2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSparseImageFormatProperties2)PortVulkanProcAddress("vkGetPhysicalDeviceSparseImageFormatProperties2");
    loaded(physicalDevice, pFormatInfo, pPropertyCount, pProperties);
}
void VKAPI_CALL vkTrimCommandPool(VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags)
{
    static PFN_vkTrimCommandPool loaded;
    if (!loaded)
        loaded = (PFN_vkTrimCommandPool)PortVulkanProcAddress("vkTrimCommandPool");
    loaded(device, commandPool, flags);
}
void VKAPI_CALL vkGetDeviceQueue2(VkDevice device, const VkDeviceQueueInfo2* pQueueInfo, VkQueue* pQueue)
{
    static PFN_vkGetDeviceQueue2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceQueue2)PortVulkanProcAddress("vkGetDeviceQueue2");
    loaded(device, pQueueInfo, pQueue);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalBufferProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo, VkExternalBufferProperties* pExternalBufferProperties)
{
    static PFN_vkGetPhysicalDeviceExternalBufferProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalBufferProperties)PortVulkanProcAddress("vkGetPhysicalDeviceExternalBufferProperties");
    loaded(physicalDevice, pExternalBufferInfo, pExternalBufferProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalFenceProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo, VkExternalFenceProperties* pExternalFenceProperties)
{
    static PFN_vkGetPhysicalDeviceExternalFenceProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalFenceProperties)PortVulkanProcAddress("vkGetPhysicalDeviceExternalFenceProperties");
    loaded(physicalDevice, pExternalFenceInfo, pExternalFenceProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalSemaphoreProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo, VkExternalSemaphoreProperties* pExternalSemaphoreProperties)
{
    static PFN_vkGetPhysicalDeviceExternalSemaphoreProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)PortVulkanProcAddress("vkGetPhysicalDeviceExternalSemaphoreProperties");
    loaded(physicalDevice, pExternalSemaphoreInfo, pExternalSemaphoreProperties);
}
void VKAPI_CALL vkCmdDispatchBase(VkCommandBuffer commandBuffer, uint32_t baseGroupX, uint32_t baseGroupY, uint32_t baseGroupZ, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    static PFN_vkCmdDispatchBase loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatchBase)PortVulkanProcAddress("vkCmdDispatchBase");
    loaded(commandBuffer, baseGroupX, baseGroupY, baseGroupZ, groupCountX, groupCountY, groupCountZ);
}
VkResult VKAPI_CALL vkCreateDescriptorUpdateTemplate(VkDevice device, const VkDescriptorUpdateTemplateCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorUpdateTemplate* pDescriptorUpdateTemplate)
{
    static PFN_vkCreateDescriptorUpdateTemplate loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDescriptorUpdateTemplate)PortVulkanProcAddress("vkCreateDescriptorUpdateTemplate");
    return loaded(device, pCreateInfo, pAllocator, pDescriptorUpdateTemplate);
}
void VKAPI_CALL vkDestroyDescriptorUpdateTemplate(VkDevice device, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDescriptorUpdateTemplate loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDescriptorUpdateTemplate)PortVulkanProcAddress("vkDestroyDescriptorUpdateTemplate");
    loaded(device, descriptorUpdateTemplate, pAllocator);
}
void VKAPI_CALL vkUpdateDescriptorSetWithTemplate(VkDevice device, VkDescriptorSet descriptorSet, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const void* pData)
{
    static PFN_vkUpdateDescriptorSetWithTemplate loaded;
    if (!loaded)
        loaded = (PFN_vkUpdateDescriptorSetWithTemplate)PortVulkanProcAddress("vkUpdateDescriptorSetWithTemplate");
    loaded(device, descriptorSet, descriptorUpdateTemplate, pData);
}
void VKAPI_CALL vkGetDescriptorSetLayoutSupport(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, VkDescriptorSetLayoutSupport* pSupport)
{
    static PFN_vkGetDescriptorSetLayoutSupport loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorSetLayoutSupport)PortVulkanProcAddress("vkGetDescriptorSetLayoutSupport");
    loaded(device, pCreateInfo, pSupport);
}
VkResult VKAPI_CALL vkCreateSamplerYcbcrConversion(VkDevice device, const VkSamplerYcbcrConversionCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSamplerYcbcrConversion* pYcbcrConversion)
{
    static PFN_vkCreateSamplerYcbcrConversion loaded;
    if (!loaded)
        loaded = (PFN_vkCreateSamplerYcbcrConversion)PortVulkanProcAddress("vkCreateSamplerYcbcrConversion");
    return loaded(device, pCreateInfo, pAllocator, pYcbcrConversion);
}
void VKAPI_CALL vkDestroySamplerYcbcrConversion(VkDevice device, VkSamplerYcbcrConversion ycbcrConversion, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroySamplerYcbcrConversion loaded;
    if (!loaded)
        loaded = (PFN_vkDestroySamplerYcbcrConversion)PortVulkanProcAddress("vkDestroySamplerYcbcrConversion");
    loaded(device, ycbcrConversion, pAllocator);
}
void VKAPI_CALL vkResetQueryPool(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount)
{
    static PFN_vkResetQueryPool loaded;
    if (!loaded)
        loaded = (PFN_vkResetQueryPool)PortVulkanProcAddress("vkResetQueryPool");
    loaded(device, queryPool, firstQuery, queryCount);
}
VkResult VKAPI_CALL vkGetSemaphoreCounterValue(VkDevice device, VkSemaphore semaphore, uint64_t* pValue)
{
    static PFN_vkGetSemaphoreCounterValue loaded;
    if (!loaded)
        loaded = (PFN_vkGetSemaphoreCounterValue)PortVulkanProcAddress("vkGetSemaphoreCounterValue");
    return loaded(device, semaphore, pValue);
}
VkResult VKAPI_CALL vkWaitSemaphores(VkDevice device, const VkSemaphoreWaitInfo* pWaitInfo, uint64_t timeout)
{
    static PFN_vkWaitSemaphores loaded;
    if (!loaded)
        loaded = (PFN_vkWaitSemaphores)PortVulkanProcAddress("vkWaitSemaphores");
    return loaded(device, pWaitInfo, timeout);
}
VkResult VKAPI_CALL vkSignalSemaphore(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo)
{
    static PFN_vkSignalSemaphore loaded;
    if (!loaded)
        loaded = (PFN_vkSignalSemaphore)PortVulkanProcAddress("vkSignalSemaphore");
    return loaded(device, pSignalInfo);
}
VkDeviceAddress VKAPI_CALL vkGetBufferDeviceAddress(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    static PFN_vkGetBufferDeviceAddress loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferDeviceAddress)PortVulkanProcAddress("vkGetBufferDeviceAddress");
    return loaded(device, pInfo);
}
uint64_t VKAPI_CALL vkGetBufferOpaqueCaptureAddress(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    static PFN_vkGetBufferOpaqueCaptureAddress loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferOpaqueCaptureAddress)PortVulkanProcAddress("vkGetBufferOpaqueCaptureAddress");
    return loaded(device, pInfo);
}
uint64_t VKAPI_CALL vkGetDeviceMemoryOpaqueCaptureAddress(VkDevice device, const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo)
{
    static PFN_vkGetDeviceMemoryOpaqueCaptureAddress loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceMemoryOpaqueCaptureAddress)PortVulkanProcAddress("vkGetDeviceMemoryOpaqueCaptureAddress");
    return loaded(device, pInfo);
}
void VKAPI_CALL vkCmdDrawIndirectCount(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndirectCount loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirectCount)PortVulkanProcAddress("vkCmdDrawIndirectCount");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
void VKAPI_CALL vkCmdDrawIndexedIndirectCount(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndexedIndirectCount loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexedIndirectCount)PortVulkanProcAddress("vkCmdDrawIndexedIndirectCount");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
VkResult VKAPI_CALL vkCreateRenderPass2(VkDevice device, const VkRenderPassCreateInfo2* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass)
{
    static PFN_vkCreateRenderPass2 loaded;
    if (!loaded)
        loaded = (PFN_vkCreateRenderPass2)PortVulkanProcAddress("vkCreateRenderPass2");
    return loaded(device, pCreateInfo, pAllocator, pRenderPass);
}
void VKAPI_CALL vkCmdBeginRenderPass2(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, const VkSubpassBeginInfo* pSubpassBeginInfo)
{
    static PFN_vkCmdBeginRenderPass2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginRenderPass2)PortVulkanProcAddress("vkCmdBeginRenderPass2");
    loaded(commandBuffer, pRenderPassBegin, pSubpassBeginInfo);
}
void VKAPI_CALL vkCmdNextSubpass2(VkCommandBuffer commandBuffer, const VkSubpassBeginInfo* pSubpassBeginInfo, const VkSubpassEndInfo* pSubpassEndInfo)
{
    static PFN_vkCmdNextSubpass2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdNextSubpass2)PortVulkanProcAddress("vkCmdNextSubpass2");
    loaded(commandBuffer, pSubpassBeginInfo, pSubpassEndInfo);
}
void VKAPI_CALL vkCmdEndRenderPass2(VkCommandBuffer commandBuffer, const VkSubpassEndInfo* pSubpassEndInfo)
{
    static PFN_vkCmdEndRenderPass2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRenderPass2)PortVulkanProcAddress("vkCmdEndRenderPass2");
    loaded(commandBuffer, pSubpassEndInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceToolProperties(VkPhysicalDevice physicalDevice, uint32_t* pToolCount, VkPhysicalDeviceToolProperties* pToolProperties)
{
    static PFN_vkGetPhysicalDeviceToolProperties loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceToolProperties)PortVulkanProcAddress("vkGetPhysicalDeviceToolProperties");
    return loaded(physicalDevice, pToolCount, pToolProperties);
}
VkResult VKAPI_CALL vkCreatePrivateDataSlot(VkDevice device, const VkPrivateDataSlotCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPrivateDataSlot* pPrivateDataSlot)
{
    static PFN_vkCreatePrivateDataSlot loaded;
    if (!loaded)
        loaded = (PFN_vkCreatePrivateDataSlot)PortVulkanProcAddress("vkCreatePrivateDataSlot");
    return loaded(device, pCreateInfo, pAllocator, pPrivateDataSlot);
}
void VKAPI_CALL vkDestroyPrivateDataSlot(VkDevice device, VkPrivateDataSlot privateDataSlot, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyPrivateDataSlot loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyPrivateDataSlot)PortVulkanProcAddress("vkDestroyPrivateDataSlot");
    loaded(device, privateDataSlot, pAllocator);
}
VkResult VKAPI_CALL vkSetPrivateData(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t data)
{
    static PFN_vkSetPrivateData loaded;
    if (!loaded)
        loaded = (PFN_vkSetPrivateData)PortVulkanProcAddress("vkSetPrivateData");
    return loaded(device, objectType, objectHandle, privateDataSlot, data);
}
void VKAPI_CALL vkGetPrivateData(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t* pData)
{
    static PFN_vkGetPrivateData loaded;
    if (!loaded)
        loaded = (PFN_vkGetPrivateData)PortVulkanProcAddress("vkGetPrivateData");
    loaded(device, objectType, objectHandle, privateDataSlot, pData);
}
void VKAPI_CALL vkCmdPipelineBarrier2(VkCommandBuffer commandBuffer, const VkDependencyInfo* pDependencyInfo)
{
    static PFN_vkCmdPipelineBarrier2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPipelineBarrier2)PortVulkanProcAddress("vkCmdPipelineBarrier2");
    loaded(commandBuffer, pDependencyInfo);
}
void VKAPI_CALL vkCmdWriteTimestamp2(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkQueryPool queryPool, uint32_t query)
{
    static PFN_vkCmdWriteTimestamp2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteTimestamp2)PortVulkanProcAddress("vkCmdWriteTimestamp2");
    loaded(commandBuffer, stage, queryPool, query);
}
VkResult VKAPI_CALL vkQueueSubmit2(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence)
{
    static PFN_vkQueueSubmit2 loaded;
    if (!loaded)
        loaded = (PFN_vkQueueSubmit2)PortVulkanProcAddress("vkQueueSubmit2");
    return loaded(queue, submitCount, pSubmits, fence);
}
void VKAPI_CALL vkCmdCopyBuffer2(VkCommandBuffer commandBuffer, const VkCopyBufferInfo2* pCopyBufferInfo)
{
    static PFN_vkCmdCopyBuffer2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyBuffer2)PortVulkanProcAddress("vkCmdCopyBuffer2");
    loaded(commandBuffer, pCopyBufferInfo);
}
void VKAPI_CALL vkCmdCopyImage2(VkCommandBuffer commandBuffer, const VkCopyImageInfo2* pCopyImageInfo)
{
    static PFN_vkCmdCopyImage2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImage2)PortVulkanProcAddress("vkCmdCopyImage2");
    loaded(commandBuffer, pCopyImageInfo);
}
void VKAPI_CALL vkCmdCopyBufferToImage2(VkCommandBuffer commandBuffer, const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo)
{
    static PFN_vkCmdCopyBufferToImage2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyBufferToImage2)PortVulkanProcAddress("vkCmdCopyBufferToImage2");
    loaded(commandBuffer, pCopyBufferToImageInfo);
}
void VKAPI_CALL vkCmdCopyImageToBuffer2(VkCommandBuffer commandBuffer, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo)
{
    static PFN_vkCmdCopyImageToBuffer2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImageToBuffer2)PortVulkanProcAddress("vkCmdCopyImageToBuffer2");
    loaded(commandBuffer, pCopyImageToBufferInfo);
}
void VKAPI_CALL vkGetDeviceBufferMemoryRequirements(VkDevice device, const VkDeviceBufferMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetDeviceBufferMemoryRequirements loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceBufferMemoryRequirements)PortVulkanProcAddress("vkGetDeviceBufferMemoryRequirements");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetDeviceImageMemoryRequirements(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetDeviceImageMemoryRequirements loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceImageMemoryRequirements)PortVulkanProcAddress("vkGetDeviceImageMemoryRequirements");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetDeviceImageSparseMemoryRequirements(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    static PFN_vkGetDeviceImageSparseMemoryRequirements loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceImageSparseMemoryRequirements)PortVulkanProcAddress("vkGetDeviceImageSparseMemoryRequirements");
    loaded(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}
void VKAPI_CALL vkCmdSetEvent2(VkCommandBuffer commandBuffer, VkEvent event, const VkDependencyInfo* pDependencyInfo)
{
    static PFN_vkCmdSetEvent2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetEvent2)PortVulkanProcAddress("vkCmdSetEvent2");
    loaded(commandBuffer, event, pDependencyInfo);
}
void VKAPI_CALL vkCmdResetEvent2(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags2 stageMask)
{
    static PFN_vkCmdResetEvent2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResetEvent2)PortVulkanProcAddress("vkCmdResetEvent2");
    loaded(commandBuffer, event, stageMask);
}
void VKAPI_CALL vkCmdWaitEvents2(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, const VkDependencyInfo* pDependencyInfos)
{
    static PFN_vkCmdWaitEvents2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWaitEvents2)PortVulkanProcAddress("vkCmdWaitEvents2");
    loaded(commandBuffer, eventCount, pEvents, pDependencyInfos);
}
void VKAPI_CALL vkCmdBlitImage2(VkCommandBuffer commandBuffer, const VkBlitImageInfo2* pBlitImageInfo)
{
    static PFN_vkCmdBlitImage2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBlitImage2)PortVulkanProcAddress("vkCmdBlitImage2");
    loaded(commandBuffer, pBlitImageInfo);
}
void VKAPI_CALL vkCmdResolveImage2(VkCommandBuffer commandBuffer, const VkResolveImageInfo2* pResolveImageInfo)
{
    static PFN_vkCmdResolveImage2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResolveImage2)PortVulkanProcAddress("vkCmdResolveImage2");
    loaded(commandBuffer, pResolveImageInfo);
}
void VKAPI_CALL vkCmdBeginRendering(VkCommandBuffer commandBuffer, const VkRenderingInfo* pRenderingInfo)
{
    static PFN_vkCmdBeginRendering loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginRendering)PortVulkanProcAddress("vkCmdBeginRendering");
    loaded(commandBuffer, pRenderingInfo);
}
void VKAPI_CALL vkCmdEndRendering(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdEndRendering loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRendering)PortVulkanProcAddress("vkCmdEndRendering");
    loaded(commandBuffer);
}
void VKAPI_CALL vkCmdSetCullMode(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode)
{
    static PFN_vkCmdSetCullMode loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCullMode)PortVulkanProcAddress("vkCmdSetCullMode");
    loaded(commandBuffer, cullMode);
}
void VKAPI_CALL vkCmdSetFrontFace(VkCommandBuffer commandBuffer, VkFrontFace frontFace)
{
    static PFN_vkCmdSetFrontFace loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetFrontFace)PortVulkanProcAddress("vkCmdSetFrontFace");
    loaded(commandBuffer, frontFace);
}
void VKAPI_CALL vkCmdSetPrimitiveTopology(VkCommandBuffer commandBuffer, VkPrimitiveTopology primitiveTopology)
{
    static PFN_vkCmdSetPrimitiveTopology loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPrimitiveTopology)PortVulkanProcAddress("vkCmdSetPrimitiveTopology");
    loaded(commandBuffer, primitiveTopology);
}
void VKAPI_CALL vkCmdSetViewportWithCount(VkCommandBuffer commandBuffer, uint32_t viewportCount, const VkViewport* pViewports)
{
    static PFN_vkCmdSetViewportWithCount loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewportWithCount)PortVulkanProcAddress("vkCmdSetViewportWithCount");
    loaded(commandBuffer, viewportCount, pViewports);
}
void VKAPI_CALL vkCmdSetScissorWithCount(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D* pScissors)
{
    static PFN_vkCmdSetScissorWithCount loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetScissorWithCount)PortVulkanProcAddress("vkCmdSetScissorWithCount");
    loaded(commandBuffer, scissorCount, pScissors);
}
void VKAPI_CALL vkCmdBindVertexBuffers2(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes, const VkDeviceSize* pStrides)
{
    static PFN_vkCmdBindVertexBuffers2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindVertexBuffers2)PortVulkanProcAddress("vkCmdBindVertexBuffers2");
    loaded(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets, pSizes, pStrides);
}
void VKAPI_CALL vkCmdSetDepthTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthTestEnable)
{
    static PFN_vkCmdSetDepthTestEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthTestEnable)PortVulkanProcAddress("vkCmdSetDepthTestEnable");
    loaded(commandBuffer, depthTestEnable);
}
void VKAPI_CALL vkCmdSetDepthWriteEnable(VkCommandBuffer commandBuffer, VkBool32 depthWriteEnable)
{
    static PFN_vkCmdSetDepthWriteEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthWriteEnable)PortVulkanProcAddress("vkCmdSetDepthWriteEnable");
    loaded(commandBuffer, depthWriteEnable);
}
void VKAPI_CALL vkCmdSetDepthCompareOp(VkCommandBuffer commandBuffer, VkCompareOp depthCompareOp)
{
    static PFN_vkCmdSetDepthCompareOp loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthCompareOp)PortVulkanProcAddress("vkCmdSetDepthCompareOp");
    loaded(commandBuffer, depthCompareOp);
}
void VKAPI_CALL vkCmdSetDepthBoundsTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable)
{
    static PFN_vkCmdSetDepthBoundsTestEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBoundsTestEnable)PortVulkanProcAddress("vkCmdSetDepthBoundsTestEnable");
    loaded(commandBuffer, depthBoundsTestEnable);
}
void VKAPI_CALL vkCmdSetStencilTestEnable(VkCommandBuffer commandBuffer, VkBool32 stencilTestEnable)
{
    static PFN_vkCmdSetStencilTestEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilTestEnable)PortVulkanProcAddress("vkCmdSetStencilTestEnable");
    loaded(commandBuffer, stencilTestEnable);
}
void VKAPI_CALL vkCmdSetStencilOp(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, VkStencilOp failOp, VkStencilOp passOp, VkStencilOp depthFailOp, VkCompareOp compareOp)
{
    static PFN_vkCmdSetStencilOp loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilOp)PortVulkanProcAddress("vkCmdSetStencilOp");
    loaded(commandBuffer, faceMask, failOp, passOp, depthFailOp, compareOp);
}
void VKAPI_CALL vkCmdSetRasterizerDiscardEnable(VkCommandBuffer commandBuffer, VkBool32 rasterizerDiscardEnable)
{
    static PFN_vkCmdSetRasterizerDiscardEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRasterizerDiscardEnable)PortVulkanProcAddress("vkCmdSetRasterizerDiscardEnable");
    loaded(commandBuffer, rasterizerDiscardEnable);
}
void VKAPI_CALL vkCmdSetDepthBiasEnable(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable)
{
    static PFN_vkCmdSetDepthBiasEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBiasEnable)PortVulkanProcAddress("vkCmdSetDepthBiasEnable");
    loaded(commandBuffer, depthBiasEnable);
}
void VKAPI_CALL vkCmdSetPrimitiveRestartEnable(VkCommandBuffer commandBuffer, VkBool32 primitiveRestartEnable)
{
    static PFN_vkCmdSetPrimitiveRestartEnable loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPrimitiveRestartEnable)PortVulkanProcAddress("vkCmdSetPrimitiveRestartEnable");
    loaded(commandBuffer, primitiveRestartEnable);
}
VkResult VKAPI_CALL vkMapMemory2(VkDevice device, const VkMemoryMapInfo* pMemoryMapInfo, void** ppData)
{
    static PFN_vkMapMemory2 loaded;
    if (!loaded)
        loaded = (PFN_vkMapMemory2)PortVulkanProcAddress("vkMapMemory2");
    return loaded(device, pMemoryMapInfo, ppData);
}
VkResult VKAPI_CALL vkUnmapMemory2(VkDevice device, const VkMemoryUnmapInfo* pMemoryUnmapInfo)
{
    static PFN_vkUnmapMemory2 loaded;
    if (!loaded)
        loaded = (PFN_vkUnmapMemory2)PortVulkanProcAddress("vkUnmapMemory2");
    return loaded(device, pMemoryUnmapInfo);
}
void VKAPI_CALL vkGetDeviceImageSubresourceLayout(VkDevice device, const VkDeviceImageSubresourceInfo* pInfo, VkSubresourceLayout2* pLayout)
{
    static PFN_vkGetDeviceImageSubresourceLayout loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceImageSubresourceLayout)PortVulkanProcAddress("vkGetDeviceImageSubresourceLayout");
    loaded(device, pInfo, pLayout);
}
void VKAPI_CALL vkGetImageSubresourceLayout2(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout)
{
    static PFN_vkGetImageSubresourceLayout2 loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSubresourceLayout2)PortVulkanProcAddress("vkGetImageSubresourceLayout2");
    loaded(device, image, pSubresource, pLayout);
}
VkResult VKAPI_CALL vkCopyMemoryToImage(VkDevice device, const VkCopyMemoryToImageInfo* pCopyMemoryToImageInfo)
{
    static PFN_vkCopyMemoryToImage loaded;
    if (!loaded)
        loaded = (PFN_vkCopyMemoryToImage)PortVulkanProcAddress("vkCopyMemoryToImage");
    return loaded(device, pCopyMemoryToImageInfo);
}
VkResult VKAPI_CALL vkCopyImageToMemory(VkDevice device, const VkCopyImageToMemoryInfo* pCopyImageToMemoryInfo)
{
    static PFN_vkCopyImageToMemory loaded;
    if (!loaded)
        loaded = (PFN_vkCopyImageToMemory)PortVulkanProcAddress("vkCopyImageToMemory");
    return loaded(device, pCopyImageToMemoryInfo);
}
VkResult VKAPI_CALL vkCopyImageToImage(VkDevice device, const VkCopyImageToImageInfo* pCopyImageToImageInfo)
{
    static PFN_vkCopyImageToImage loaded;
    if (!loaded)
        loaded = (PFN_vkCopyImageToImage)PortVulkanProcAddress("vkCopyImageToImage");
    return loaded(device, pCopyImageToImageInfo);
}
VkResult VKAPI_CALL vkTransitionImageLayout(VkDevice device, uint32_t transitionCount, const VkHostImageLayoutTransitionInfo* pTransitions)
{
    static PFN_vkTransitionImageLayout loaded;
    if (!loaded)
        loaded = (PFN_vkTransitionImageLayout)PortVulkanProcAddress("vkTransitionImageLayout");
    return loaded(device, transitionCount, pTransitions);
}
void VKAPI_CALL vkCmdPushDescriptorSet(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites)
{
    static PFN_vkCmdPushDescriptorSet loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSet)PortVulkanProcAddress("vkCmdPushDescriptorSet");
    loaded(commandBuffer, pipelineBindPoint, layout, set, descriptorWriteCount, pDescriptorWrites);
}
void VKAPI_CALL vkCmdPushDescriptorSetWithTemplate(VkCommandBuffer commandBuffer, VkDescriptorUpdateTemplate descriptorUpdateTemplate, VkPipelineLayout layout, uint32_t set, const void* pData)
{
    static PFN_vkCmdPushDescriptorSetWithTemplate loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSetWithTemplate)PortVulkanProcAddress("vkCmdPushDescriptorSetWithTemplate");
    loaded(commandBuffer, descriptorUpdateTemplate, layout, set, pData);
}
void VKAPI_CALL vkCmdBindDescriptorSets2(VkCommandBuffer commandBuffer, const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo)
{
    static PFN_vkCmdBindDescriptorSets2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindDescriptorSets2)PortVulkanProcAddress("vkCmdBindDescriptorSets2");
    loaded(commandBuffer, pBindDescriptorSetsInfo);
}
void VKAPI_CALL vkCmdPushConstants2(VkCommandBuffer commandBuffer, const VkPushConstantsInfo* pPushConstantsInfo)
{
    static PFN_vkCmdPushConstants2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushConstants2)PortVulkanProcAddress("vkCmdPushConstants2");
    loaded(commandBuffer, pPushConstantsInfo);
}
void VKAPI_CALL vkCmdPushDescriptorSet2(VkCommandBuffer commandBuffer, const VkPushDescriptorSetInfo* pPushDescriptorSetInfo)
{
    static PFN_vkCmdPushDescriptorSet2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSet2)PortVulkanProcAddress("vkCmdPushDescriptorSet2");
    loaded(commandBuffer, pPushDescriptorSetInfo);
}
void VKAPI_CALL vkCmdPushDescriptorSetWithTemplate2(VkCommandBuffer commandBuffer, const VkPushDescriptorSetWithTemplateInfo* pPushDescriptorSetWithTemplateInfo)
{
    static PFN_vkCmdPushDescriptorSetWithTemplate2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSetWithTemplate2)PortVulkanProcAddress("vkCmdPushDescriptorSetWithTemplate2");
    loaded(commandBuffer, pPushDescriptorSetWithTemplateInfo);
}
void VKAPI_CALL vkCmdSetLineStipple(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern)
{
    static PFN_vkCmdSetLineStipple loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLineStipple)PortVulkanProcAddress("vkCmdSetLineStipple");
    loaded(commandBuffer, lineStippleFactor, lineStipplePattern);
}
void VKAPI_CALL vkCmdBindIndexBuffer2(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkIndexType indexType)
{
    static PFN_vkCmdBindIndexBuffer2 loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindIndexBuffer2)PortVulkanProcAddress("vkCmdBindIndexBuffer2");
    loaded(commandBuffer, buffer, offset, size, indexType);
}
void VKAPI_CALL vkGetRenderingAreaGranularity(VkDevice device, const VkRenderingAreaInfo* pRenderingAreaInfo, VkExtent2D* pGranularity)
{
    static PFN_vkGetRenderingAreaGranularity loaded;
    if (!loaded)
        loaded = (PFN_vkGetRenderingAreaGranularity)PortVulkanProcAddress("vkGetRenderingAreaGranularity");
    loaded(device, pRenderingAreaInfo, pGranularity);
}
void VKAPI_CALL vkCmdSetRenderingAttachmentLocations(VkCommandBuffer commandBuffer, const VkRenderingAttachmentLocationInfo* pLocationInfo)
{
    static PFN_vkCmdSetRenderingAttachmentLocations loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRenderingAttachmentLocations)PortVulkanProcAddress("vkCmdSetRenderingAttachmentLocations");
    loaded(commandBuffer, pLocationInfo);
}
void VKAPI_CALL vkCmdSetRenderingInputAttachmentIndices(VkCommandBuffer commandBuffer, const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo)
{
    static PFN_vkCmdSetRenderingInputAttachmentIndices loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRenderingInputAttachmentIndices)PortVulkanProcAddress("vkCmdSetRenderingInputAttachmentIndices");
    loaded(commandBuffer, pInputAttachmentIndexInfo);
}
void VKAPI_CALL vkDestroySurfaceKHR(VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroySurfaceKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroySurfaceKHR)PortVulkanProcAddress("vkDestroySurfaceKHR");
    loaded(instance, surface, pAllocator);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32* pSupported)
{
    static PFN_vkGetPhysicalDeviceSurfaceSupportKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfaceSupportKHR)PortVulkanProcAddress("vkGetPhysicalDeviceSurfaceSupportKHR");
    return loaded(physicalDevice, queueFamilyIndex, surface, pSupported);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* pSurfaceCapabilities)
{
    static PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    return loaded(physicalDevice, surface, pSurfaceCapabilities);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pSurfaceFormatCount, VkSurfaceFormatKHR* pSurfaceFormats)
{
    static PFN_vkGetPhysicalDeviceSurfaceFormatsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfaceFormatsKHR)PortVulkanProcAddress("vkGetPhysicalDeviceSurfaceFormatsKHR");
    return loaded(physicalDevice, surface, pSurfaceFormatCount, pSurfaceFormats);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes)
{
    static PFN_vkGetPhysicalDeviceSurfacePresentModesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfacePresentModesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceSurfacePresentModesKHR");
    return loaded(physicalDevice, surface, pPresentModeCount, pPresentModes);
}
VkResult VKAPI_CALL vkCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchain)
{
    static PFN_vkCreateSwapchainKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateSwapchainKHR)PortVulkanProcAddress("vkCreateSwapchainKHR");
    return loaded(device, pCreateInfo, pAllocator, pSwapchain);
}
void VKAPI_CALL vkDestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroySwapchainKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroySwapchainKHR)PortVulkanProcAddress("vkDestroySwapchainKHR");
    loaded(device, swapchain, pAllocator);
}
VkResult VKAPI_CALL vkGetSwapchainImagesKHR(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages)
{
    static PFN_vkGetSwapchainImagesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetSwapchainImagesKHR)PortVulkanProcAddress("vkGetSwapchainImagesKHR");
    return loaded(device, swapchain, pSwapchainImageCount, pSwapchainImages);
}
VkResult VKAPI_CALL vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex)
{
    static PFN_vkAcquireNextImageKHR loaded;
    if (!loaded)
        loaded = (PFN_vkAcquireNextImageKHR)PortVulkanProcAddress("vkAcquireNextImageKHR");
    return loaded(device, swapchain, timeout, semaphore, fence, pImageIndex);
}
VkResult VKAPI_CALL vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* pPresentInfo)
{
    static PFN_vkQueuePresentKHR loaded;
    if (!loaded)
        loaded = (PFN_vkQueuePresentKHR)PortVulkanProcAddress("vkQueuePresentKHR");
    return loaded(queue, pPresentInfo);
}
VkResult VKAPI_CALL vkGetDeviceGroupPresentCapabilitiesKHR(VkDevice device, VkDeviceGroupPresentCapabilitiesKHR* pDeviceGroupPresentCapabilities)
{
    static PFN_vkGetDeviceGroupPresentCapabilitiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceGroupPresentCapabilitiesKHR)PortVulkanProcAddress("vkGetDeviceGroupPresentCapabilitiesKHR");
    return loaded(device, pDeviceGroupPresentCapabilities);
}
VkResult VKAPI_CALL vkGetDeviceGroupSurfacePresentModesKHR(VkDevice device, VkSurfaceKHR surface, VkDeviceGroupPresentModeFlagsKHR* pModes)
{
    static PFN_vkGetDeviceGroupSurfacePresentModesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceGroupSurfacePresentModesKHR)PortVulkanProcAddress("vkGetDeviceGroupSurfacePresentModesKHR");
    return loaded(device, surface, pModes);
}
VkResult VKAPI_CALL vkGetPhysicalDevicePresentRectanglesKHR(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pRectCount, VkRect2D* pRects)
{
    static PFN_vkGetPhysicalDevicePresentRectanglesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDevicePresentRectanglesKHR)PortVulkanProcAddress("vkGetPhysicalDevicePresentRectanglesKHR");
    return loaded(physicalDevice, surface, pRectCount, pRects);
}
VkResult VKAPI_CALL vkAcquireNextImage2KHR(VkDevice device, const VkAcquireNextImageInfoKHR* pAcquireInfo, uint32_t* pImageIndex)
{
    static PFN_vkAcquireNextImage2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkAcquireNextImage2KHR)PortVulkanProcAddress("vkAcquireNextImage2KHR");
    return loaded(device, pAcquireInfo, pImageIndex);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayPropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPropertiesKHR* pProperties)
{
    static PFN_vkGetPhysicalDeviceDisplayPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceDisplayPropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceDisplayPropertiesKHR");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayPlanePropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPlanePropertiesKHR* pProperties)
{
    static PFN_vkGetPhysicalDeviceDisplayPlanePropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceDisplayPlanePropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceDisplayPlanePropertiesKHR");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkGetDisplayPlaneSupportedDisplaysKHR(VkPhysicalDevice physicalDevice, uint32_t planeIndex, uint32_t* pDisplayCount, VkDisplayKHR* pDisplays)
{
    static PFN_vkGetDisplayPlaneSupportedDisplaysKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDisplayPlaneSupportedDisplaysKHR)PortVulkanProcAddress("vkGetDisplayPlaneSupportedDisplaysKHR");
    return loaded(physicalDevice, planeIndex, pDisplayCount, pDisplays);
}
VkResult VKAPI_CALL vkGetDisplayModePropertiesKHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, uint32_t* pPropertyCount, VkDisplayModePropertiesKHR* pProperties)
{
    static PFN_vkGetDisplayModePropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDisplayModePropertiesKHR)PortVulkanProcAddress("vkGetDisplayModePropertiesKHR");
    return loaded(physicalDevice, display, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkCreateDisplayModeKHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, const VkDisplayModeCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDisplayModeKHR* pMode)
{
    static PFN_vkCreateDisplayModeKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDisplayModeKHR)PortVulkanProcAddress("vkCreateDisplayModeKHR");
    return loaded(physicalDevice, display, pCreateInfo, pAllocator, pMode);
}
VkResult VKAPI_CALL vkGetDisplayPlaneCapabilitiesKHR(VkPhysicalDevice physicalDevice, VkDisplayModeKHR mode, uint32_t planeIndex, VkDisplayPlaneCapabilitiesKHR* pCapabilities)
{
    static PFN_vkGetDisplayPlaneCapabilitiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDisplayPlaneCapabilitiesKHR)PortVulkanProcAddress("vkGetDisplayPlaneCapabilitiesKHR");
    return loaded(physicalDevice, mode, planeIndex, pCapabilities);
}
VkResult VKAPI_CALL vkCreateDisplayPlaneSurfaceKHR(VkInstance instance, const VkDisplaySurfaceCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface)
{
    static PFN_vkCreateDisplayPlaneSurfaceKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDisplayPlaneSurfaceKHR)PortVulkanProcAddress("vkCreateDisplayPlaneSurfaceKHR");
    return loaded(instance, pCreateInfo, pAllocator, pSurface);
}
VkResult VKAPI_CALL vkCreateSharedSwapchainsKHR(VkDevice device, uint32_t swapchainCount, const VkSwapchainCreateInfoKHR* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchains)
{
    static PFN_vkCreateSharedSwapchainsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateSharedSwapchainsKHR)PortVulkanProcAddress("vkCreateSharedSwapchainsKHR");
    return loaded(device, swapchainCount, pCreateInfos, pAllocator, pSwapchains);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceVideoCapabilitiesKHR(VkPhysicalDevice physicalDevice, const VkVideoProfileInfoKHR* pVideoProfile, VkVideoCapabilitiesKHR* pCapabilities)
{
    static PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceVideoCapabilitiesKHR");
    return loaded(physicalDevice, pVideoProfile, pCapabilities);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceVideoFormatPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceVideoFormatInfoKHR* pVideoFormatInfo, uint32_t* pVideoFormatPropertyCount, VkVideoFormatPropertiesKHR* pVideoFormatProperties)
{
    static PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceVideoFormatPropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceVideoFormatPropertiesKHR");
    return loaded(physicalDevice, pVideoFormatInfo, pVideoFormatPropertyCount, pVideoFormatProperties);
}
VkResult VKAPI_CALL vkCreateVideoSessionKHR(VkDevice device, const VkVideoSessionCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkVideoSessionKHR* pVideoSession)
{
    static PFN_vkCreateVideoSessionKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateVideoSessionKHR)PortVulkanProcAddress("vkCreateVideoSessionKHR");
    return loaded(device, pCreateInfo, pAllocator, pVideoSession);
}
void VKAPI_CALL vkDestroyVideoSessionKHR(VkDevice device, VkVideoSessionKHR videoSession, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyVideoSessionKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyVideoSessionKHR)PortVulkanProcAddress("vkDestroyVideoSessionKHR");
    loaded(device, videoSession, pAllocator);
}
VkResult VKAPI_CALL vkGetVideoSessionMemoryRequirementsKHR(VkDevice device, VkVideoSessionKHR videoSession, uint32_t* pMemoryRequirementsCount, VkVideoSessionMemoryRequirementsKHR* pMemoryRequirements)
{
    static PFN_vkGetVideoSessionMemoryRequirementsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetVideoSessionMemoryRequirementsKHR)PortVulkanProcAddress("vkGetVideoSessionMemoryRequirementsKHR");
    return loaded(device, videoSession, pMemoryRequirementsCount, pMemoryRequirements);
}
VkResult VKAPI_CALL vkBindVideoSessionMemoryKHR(VkDevice device, VkVideoSessionKHR videoSession, uint32_t bindSessionMemoryInfoCount, const VkBindVideoSessionMemoryInfoKHR* pBindSessionMemoryInfos)
{
    static PFN_vkBindVideoSessionMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkBindVideoSessionMemoryKHR)PortVulkanProcAddress("vkBindVideoSessionMemoryKHR");
    return loaded(device, videoSession, bindSessionMemoryInfoCount, pBindSessionMemoryInfos);
}
VkResult VKAPI_CALL vkCreateVideoSessionParametersKHR(VkDevice device, const VkVideoSessionParametersCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkVideoSessionParametersKHR* pVideoSessionParameters)
{
    static PFN_vkCreateVideoSessionParametersKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateVideoSessionParametersKHR)PortVulkanProcAddress("vkCreateVideoSessionParametersKHR");
    return loaded(device, pCreateInfo, pAllocator, pVideoSessionParameters);
}
VkResult VKAPI_CALL vkUpdateVideoSessionParametersKHR(VkDevice device, VkVideoSessionParametersKHR videoSessionParameters, const VkVideoSessionParametersUpdateInfoKHR* pUpdateInfo)
{
    static PFN_vkUpdateVideoSessionParametersKHR loaded;
    if (!loaded)
        loaded = (PFN_vkUpdateVideoSessionParametersKHR)PortVulkanProcAddress("vkUpdateVideoSessionParametersKHR");
    return loaded(device, videoSessionParameters, pUpdateInfo);
}
void VKAPI_CALL vkDestroyVideoSessionParametersKHR(VkDevice device, VkVideoSessionParametersKHR videoSessionParameters, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyVideoSessionParametersKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyVideoSessionParametersKHR)PortVulkanProcAddress("vkDestroyVideoSessionParametersKHR");
    loaded(device, videoSessionParameters, pAllocator);
}
void VKAPI_CALL vkCmdBeginVideoCodingKHR(VkCommandBuffer commandBuffer, const VkVideoBeginCodingInfoKHR* pBeginInfo)
{
    static PFN_vkCmdBeginVideoCodingKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginVideoCodingKHR)PortVulkanProcAddress("vkCmdBeginVideoCodingKHR");
    loaded(commandBuffer, pBeginInfo);
}
void VKAPI_CALL vkCmdEndVideoCodingKHR(VkCommandBuffer commandBuffer, const VkVideoEndCodingInfoKHR* pEndCodingInfo)
{
    static PFN_vkCmdEndVideoCodingKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndVideoCodingKHR)PortVulkanProcAddress("vkCmdEndVideoCodingKHR");
    loaded(commandBuffer, pEndCodingInfo);
}
void VKAPI_CALL vkCmdControlVideoCodingKHR(VkCommandBuffer commandBuffer, const VkVideoCodingControlInfoKHR* pCodingControlInfo)
{
    static PFN_vkCmdControlVideoCodingKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdControlVideoCodingKHR)PortVulkanProcAddress("vkCmdControlVideoCodingKHR");
    loaded(commandBuffer, pCodingControlInfo);
}
void VKAPI_CALL vkCmdDecodeVideoKHR(VkCommandBuffer commandBuffer, const VkVideoDecodeInfoKHR* pDecodeInfo)
{
    static PFN_vkCmdDecodeVideoKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDecodeVideoKHR)PortVulkanProcAddress("vkCmdDecodeVideoKHR");
    loaded(commandBuffer, pDecodeInfo);
}
void VKAPI_CALL vkCmdBeginRenderingKHR(VkCommandBuffer commandBuffer, const VkRenderingInfo* pRenderingInfo)
{
    static PFN_vkCmdBeginRenderingKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginRenderingKHR)PortVulkanProcAddress("vkCmdBeginRenderingKHR");
    loaded(commandBuffer, pRenderingInfo);
}
void VKAPI_CALL vkCmdEndRenderingKHR(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdEndRenderingKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRenderingKHR)PortVulkanProcAddress("vkCmdEndRenderingKHR");
    loaded(commandBuffer);
}
void VKAPI_CALL vkGetPhysicalDeviceFeatures2KHR(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures)
{
    static PFN_vkGetPhysicalDeviceFeatures2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFeatures2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceFeatures2KHR");
    loaded(physicalDevice, pFeatures);
}
void VKAPI_CALL vkGetPhysicalDeviceProperties2KHR(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties)
{
    static PFN_vkGetPhysicalDeviceProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceProperties2KHR");
    loaded(physicalDevice, pProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceFormatProperties2KHR(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties)
{
    static PFN_vkGetPhysicalDeviceFormatProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFormatProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceFormatProperties2KHR");
    loaded(physicalDevice, format, pFormatProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceImageFormatProperties2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo, VkImageFormatProperties2* pImageFormatProperties)
{
    static PFN_vkGetPhysicalDeviceImageFormatProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceImageFormatProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceImageFormatProperties2KHR");
    return loaded(physicalDevice, pImageFormatInfo, pImageFormatProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties2* pQueueFamilyProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyProperties2KHR");
    loaded(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties2KHR(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties2* pMemoryProperties)
{
    static PFN_vkGetPhysicalDeviceMemoryProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceMemoryProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceMemoryProperties2KHR");
    loaded(physicalDevice, pMemoryProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceSparseImageFormatProperties2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo, uint32_t* pPropertyCount, VkSparseImageFormatProperties2* pProperties)
{
    static PFN_vkGetPhysicalDeviceSparseImageFormatProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSparseImageFormatProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceSparseImageFormatProperties2KHR");
    loaded(physicalDevice, pFormatInfo, pPropertyCount, pProperties);
}
void VKAPI_CALL vkGetDeviceGroupPeerMemoryFeaturesKHR(VkDevice device, uint32_t heapIndex, uint32_t localDeviceIndex, uint32_t remoteDeviceIndex, VkPeerMemoryFeatureFlags* pPeerMemoryFeatures)
{
    static PFN_vkGetDeviceGroupPeerMemoryFeaturesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceGroupPeerMemoryFeaturesKHR)PortVulkanProcAddress("vkGetDeviceGroupPeerMemoryFeaturesKHR");
    loaded(device, heapIndex, localDeviceIndex, remoteDeviceIndex, pPeerMemoryFeatures);
}
void VKAPI_CALL vkCmdSetDeviceMaskKHR(VkCommandBuffer commandBuffer, uint32_t deviceMask)
{
    static PFN_vkCmdSetDeviceMaskKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDeviceMaskKHR)PortVulkanProcAddress("vkCmdSetDeviceMaskKHR");
    loaded(commandBuffer, deviceMask);
}
void VKAPI_CALL vkCmdDispatchBaseKHR(VkCommandBuffer commandBuffer, uint32_t baseGroupX, uint32_t baseGroupY, uint32_t baseGroupZ, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    static PFN_vkCmdDispatchBaseKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatchBaseKHR)PortVulkanProcAddress("vkCmdDispatchBaseKHR");
    loaded(commandBuffer, baseGroupX, baseGroupY, baseGroupZ, groupCountX, groupCountY, groupCountZ);
}
void VKAPI_CALL vkTrimCommandPoolKHR(VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags)
{
    static PFN_vkTrimCommandPoolKHR loaded;
    if (!loaded)
        loaded = (PFN_vkTrimCommandPoolKHR)PortVulkanProcAddress("vkTrimCommandPoolKHR");
    loaded(device, commandPool, flags);
}
VkResult VKAPI_CALL vkEnumeratePhysicalDeviceGroupsKHR(VkInstance instance, uint32_t* pPhysicalDeviceGroupCount, VkPhysicalDeviceGroupProperties* pPhysicalDeviceGroupProperties)
{
    static PFN_vkEnumeratePhysicalDeviceGroupsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkEnumeratePhysicalDeviceGroupsKHR)PortVulkanProcAddress("vkEnumeratePhysicalDeviceGroupsKHR");
    return loaded(instance, pPhysicalDeviceGroupCount, pPhysicalDeviceGroupProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalBufferPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo, VkExternalBufferProperties* pExternalBufferProperties)
{
    static PFN_vkGetPhysicalDeviceExternalBufferPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalBufferPropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceExternalBufferPropertiesKHR");
    loaded(physicalDevice, pExternalBufferInfo, pExternalBufferProperties);
}
VkResult VKAPI_CALL vkGetMemoryFdKHR(VkDevice device, const VkMemoryGetFdInfoKHR* pGetFdInfo, int* pFd)
{
    static PFN_vkGetMemoryFdKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryFdKHR)PortVulkanProcAddress("vkGetMemoryFdKHR");
    return loaded(device, pGetFdInfo, pFd);
}
VkResult VKAPI_CALL vkGetMemoryFdPropertiesKHR(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, int fd, VkMemoryFdPropertiesKHR* pMemoryFdProperties)
{
    static PFN_vkGetMemoryFdPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryFdPropertiesKHR)PortVulkanProcAddress("vkGetMemoryFdPropertiesKHR");
    return loaded(device, handleType, fd, pMemoryFdProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalSemaphorePropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo, VkExternalSemaphoreProperties* pExternalSemaphoreProperties)
{
    static PFN_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceExternalSemaphorePropertiesKHR");
    loaded(physicalDevice, pExternalSemaphoreInfo, pExternalSemaphoreProperties);
}
VkResult VKAPI_CALL vkImportSemaphoreFdKHR(VkDevice device, const VkImportSemaphoreFdInfoKHR* pImportSemaphoreFdInfo)
{
    static PFN_vkImportSemaphoreFdKHR loaded;
    if (!loaded)
        loaded = (PFN_vkImportSemaphoreFdKHR)PortVulkanProcAddress("vkImportSemaphoreFdKHR");
    return loaded(device, pImportSemaphoreFdInfo);
}
VkResult VKAPI_CALL vkGetSemaphoreFdKHR(VkDevice device, const VkSemaphoreGetFdInfoKHR* pGetFdInfo, int* pFd)
{
    static PFN_vkGetSemaphoreFdKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetSemaphoreFdKHR)PortVulkanProcAddress("vkGetSemaphoreFdKHR");
    return loaded(device, pGetFdInfo, pFd);
}
void VKAPI_CALL vkCmdPushDescriptorSetKHR(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites)
{
    static PFN_vkCmdPushDescriptorSetKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSetKHR)PortVulkanProcAddress("vkCmdPushDescriptorSetKHR");
    loaded(commandBuffer, pipelineBindPoint, layout, set, descriptorWriteCount, pDescriptorWrites);
}
void VKAPI_CALL vkCmdPushDescriptorSetWithTemplateKHR(VkCommandBuffer commandBuffer, VkDescriptorUpdateTemplate descriptorUpdateTemplate, VkPipelineLayout layout, uint32_t set, const void* pData)
{
    static PFN_vkCmdPushDescriptorSetWithTemplateKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSetWithTemplateKHR)PortVulkanProcAddress("vkCmdPushDescriptorSetWithTemplateKHR");
    loaded(commandBuffer, descriptorUpdateTemplate, layout, set, pData);
}
VkResult VKAPI_CALL vkCreateDescriptorUpdateTemplateKHR(VkDevice device, const VkDescriptorUpdateTemplateCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorUpdateTemplate* pDescriptorUpdateTemplate)
{
    static PFN_vkCreateDescriptorUpdateTemplateKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDescriptorUpdateTemplateKHR)PortVulkanProcAddress("vkCreateDescriptorUpdateTemplateKHR");
    return loaded(device, pCreateInfo, pAllocator, pDescriptorUpdateTemplate);
}
void VKAPI_CALL vkDestroyDescriptorUpdateTemplateKHR(VkDevice device, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDescriptorUpdateTemplateKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDescriptorUpdateTemplateKHR)PortVulkanProcAddress("vkDestroyDescriptorUpdateTemplateKHR");
    loaded(device, descriptorUpdateTemplate, pAllocator);
}
void VKAPI_CALL vkUpdateDescriptorSetWithTemplateKHR(VkDevice device, VkDescriptorSet descriptorSet, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const void* pData)
{
    static PFN_vkUpdateDescriptorSetWithTemplateKHR loaded;
    if (!loaded)
        loaded = (PFN_vkUpdateDescriptorSetWithTemplateKHR)PortVulkanProcAddress("vkUpdateDescriptorSetWithTemplateKHR");
    loaded(device, descriptorSet, descriptorUpdateTemplate, pData);
}
VkResult VKAPI_CALL vkCreateRenderPass2KHR(VkDevice device, const VkRenderPassCreateInfo2* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass)
{
    static PFN_vkCreateRenderPass2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateRenderPass2KHR)PortVulkanProcAddress("vkCreateRenderPass2KHR");
    return loaded(device, pCreateInfo, pAllocator, pRenderPass);
}
void VKAPI_CALL vkCmdBeginRenderPass2KHR(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, const VkSubpassBeginInfo* pSubpassBeginInfo)
{
    static PFN_vkCmdBeginRenderPass2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginRenderPass2KHR)PortVulkanProcAddress("vkCmdBeginRenderPass2KHR");
    loaded(commandBuffer, pRenderPassBegin, pSubpassBeginInfo);
}
void VKAPI_CALL vkCmdNextSubpass2KHR(VkCommandBuffer commandBuffer, const VkSubpassBeginInfo* pSubpassBeginInfo, const VkSubpassEndInfo* pSubpassEndInfo)
{
    static PFN_vkCmdNextSubpass2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdNextSubpass2KHR)PortVulkanProcAddress("vkCmdNextSubpass2KHR");
    loaded(commandBuffer, pSubpassBeginInfo, pSubpassEndInfo);
}
void VKAPI_CALL vkCmdEndRenderPass2KHR(VkCommandBuffer commandBuffer, const VkSubpassEndInfo* pSubpassEndInfo)
{
    static PFN_vkCmdEndRenderPass2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRenderPass2KHR)PortVulkanProcAddress("vkCmdEndRenderPass2KHR");
    loaded(commandBuffer, pSubpassEndInfo);
}
VkResult VKAPI_CALL vkGetSwapchainStatusKHR(VkDevice device, VkSwapchainKHR swapchain)
{
    static PFN_vkGetSwapchainStatusKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetSwapchainStatusKHR)PortVulkanProcAddress("vkGetSwapchainStatusKHR");
    return loaded(device, swapchain);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalFencePropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo, VkExternalFenceProperties* pExternalFenceProperties)
{
    static PFN_vkGetPhysicalDeviceExternalFencePropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalFencePropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceExternalFencePropertiesKHR");
    loaded(physicalDevice, pExternalFenceInfo, pExternalFenceProperties);
}
VkResult VKAPI_CALL vkImportFenceFdKHR(VkDevice device, const VkImportFenceFdInfoKHR* pImportFenceFdInfo)
{
    static PFN_vkImportFenceFdKHR loaded;
    if (!loaded)
        loaded = (PFN_vkImportFenceFdKHR)PortVulkanProcAddress("vkImportFenceFdKHR");
    return loaded(device, pImportFenceFdInfo);
}
VkResult VKAPI_CALL vkGetFenceFdKHR(VkDevice device, const VkFenceGetFdInfoKHR* pGetFdInfo, int* pFd)
{
    static PFN_vkGetFenceFdKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetFenceFdKHR)PortVulkanProcAddress("vkGetFenceFdKHR");
    return loaded(device, pGetFdInfo, pFd);
}
VkResult VKAPI_CALL vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pCounterCount, VkPerformanceCounterKHR* pCounters, VkPerformanceCounterDescriptionKHR* pCounterDescriptions)
{
    static PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR loaded;
    if (!loaded)
        loaded = (PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR)PortVulkanProcAddress("vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR");
    return loaded(physicalDevice, queueFamilyIndex, pCounterCount, pCounters, pCounterDescriptions);
}
void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR(VkPhysicalDevice physicalDevice, const VkQueryPoolPerformanceCreateInfoKHR* pPerformanceQueryCreateInfo, uint32_t* pNumPasses)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR");
    loaded(physicalDevice, pPerformanceQueryCreateInfo, pNumPasses);
}
VkResult VKAPI_CALL vkAcquireProfilingLockKHR(VkDevice device, const VkAcquireProfilingLockInfoKHR* pInfo)
{
    static PFN_vkAcquireProfilingLockKHR loaded;
    if (!loaded)
        loaded = (PFN_vkAcquireProfilingLockKHR)PortVulkanProcAddress("vkAcquireProfilingLockKHR");
    return loaded(device, pInfo);
}
void VKAPI_CALL vkReleaseProfilingLockKHR(VkDevice device)
{
    static PFN_vkReleaseProfilingLockKHR loaded;
    if (!loaded)
        loaded = (PFN_vkReleaseProfilingLockKHR)PortVulkanProcAddress("vkReleaseProfilingLockKHR");
    loaded(device);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilities2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, VkSurfaceCapabilities2KHR* pSurfaceCapabilities)
{
    static PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceSurfaceCapabilities2KHR");
    return loaded(physicalDevice, pSurfaceInfo, pSurfaceCapabilities);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceFormats2KHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, uint32_t* pSurfaceFormatCount, VkSurfaceFormat2KHR* pSurfaceFormats)
{
    static PFN_vkGetPhysicalDeviceSurfaceFormats2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfaceFormats2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceSurfaceFormats2KHR");
    return loaded(physicalDevice, pSurfaceInfo, pSurfaceFormatCount, pSurfaceFormats);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayProperties2KHR* pProperties)
{
    static PFN_vkGetPhysicalDeviceDisplayProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceDisplayProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceDisplayProperties2KHR");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceDisplayPlaneProperties2KHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkDisplayPlaneProperties2KHR* pProperties)
{
    static PFN_vkGetPhysicalDeviceDisplayPlaneProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceDisplayPlaneProperties2KHR)PortVulkanProcAddress("vkGetPhysicalDeviceDisplayPlaneProperties2KHR");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkGetDisplayModeProperties2KHR(VkPhysicalDevice physicalDevice, VkDisplayKHR display, uint32_t* pPropertyCount, VkDisplayModeProperties2KHR* pProperties)
{
    static PFN_vkGetDisplayModeProperties2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDisplayModeProperties2KHR)PortVulkanProcAddress("vkGetDisplayModeProperties2KHR");
    return loaded(physicalDevice, display, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkGetDisplayPlaneCapabilities2KHR(VkPhysicalDevice physicalDevice, const VkDisplayPlaneInfo2KHR* pDisplayPlaneInfo, VkDisplayPlaneCapabilities2KHR* pCapabilities)
{
    static PFN_vkGetDisplayPlaneCapabilities2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDisplayPlaneCapabilities2KHR)PortVulkanProcAddress("vkGetDisplayPlaneCapabilities2KHR");
    return loaded(physicalDevice, pDisplayPlaneInfo, pCapabilities);
}
void VKAPI_CALL vkGetImageMemoryRequirements2KHR(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetImageMemoryRequirements2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageMemoryRequirements2KHR)PortVulkanProcAddress("vkGetImageMemoryRequirements2KHR");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetBufferMemoryRequirements2KHR(VkDevice device, const VkBufferMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetBufferMemoryRequirements2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferMemoryRequirements2KHR)PortVulkanProcAddress("vkGetBufferMemoryRequirements2KHR");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetImageSparseMemoryRequirements2KHR(VkDevice device, const VkImageSparseMemoryRequirementsInfo2* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    static PFN_vkGetImageSparseMemoryRequirements2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSparseMemoryRequirements2KHR)PortVulkanProcAddress("vkGetImageSparseMemoryRequirements2KHR");
    loaded(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}
VkResult VKAPI_CALL vkCreateSamplerYcbcrConversionKHR(VkDevice device, const VkSamplerYcbcrConversionCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSamplerYcbcrConversion* pYcbcrConversion)
{
    static PFN_vkCreateSamplerYcbcrConversionKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateSamplerYcbcrConversionKHR)PortVulkanProcAddress("vkCreateSamplerYcbcrConversionKHR");
    return loaded(device, pCreateInfo, pAllocator, pYcbcrConversion);
}
void VKAPI_CALL vkDestroySamplerYcbcrConversionKHR(VkDevice device, VkSamplerYcbcrConversion ycbcrConversion, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroySamplerYcbcrConversionKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroySamplerYcbcrConversionKHR)PortVulkanProcAddress("vkDestroySamplerYcbcrConversionKHR");
    loaded(device, ycbcrConversion, pAllocator);
}
VkResult VKAPI_CALL vkBindBufferMemory2KHR(VkDevice device, uint32_t bindInfoCount, const VkBindBufferMemoryInfo* pBindInfos)
{
    static PFN_vkBindBufferMemory2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkBindBufferMemory2KHR)PortVulkanProcAddress("vkBindBufferMemory2KHR");
    return loaded(device, bindInfoCount, pBindInfos);
}
VkResult VKAPI_CALL vkBindImageMemory2KHR(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos)
{
    static PFN_vkBindImageMemory2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkBindImageMemory2KHR)PortVulkanProcAddress("vkBindImageMemory2KHR");
    return loaded(device, bindInfoCount, pBindInfos);
}
void VKAPI_CALL vkGetDescriptorSetLayoutSupportKHR(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, VkDescriptorSetLayoutSupport* pSupport)
{
    static PFN_vkGetDescriptorSetLayoutSupportKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorSetLayoutSupportKHR)PortVulkanProcAddress("vkGetDescriptorSetLayoutSupportKHR");
    loaded(device, pCreateInfo, pSupport);
}
void VKAPI_CALL vkCmdDrawIndirectCountKHR(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndirectCountKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirectCountKHR)PortVulkanProcAddress("vkCmdDrawIndirectCountKHR");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
void VKAPI_CALL vkCmdDrawIndexedIndirectCountKHR(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndexedIndirectCountKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexedIndirectCountKHR)PortVulkanProcAddress("vkCmdDrawIndexedIndirectCountKHR");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
VkResult VKAPI_CALL vkGetSemaphoreCounterValueKHR(VkDevice device, VkSemaphore semaphore, uint64_t* pValue)
{
    static PFN_vkGetSemaphoreCounterValueKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetSemaphoreCounterValueKHR)PortVulkanProcAddress("vkGetSemaphoreCounterValueKHR");
    return loaded(device, semaphore, pValue);
}
VkResult VKAPI_CALL vkWaitSemaphoresKHR(VkDevice device, const VkSemaphoreWaitInfo* pWaitInfo, uint64_t timeout)
{
    static PFN_vkWaitSemaphoresKHR loaded;
    if (!loaded)
        loaded = (PFN_vkWaitSemaphoresKHR)PortVulkanProcAddress("vkWaitSemaphoresKHR");
    return loaded(device, pWaitInfo, timeout);
}
VkResult VKAPI_CALL vkSignalSemaphoreKHR(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo)
{
    static PFN_vkSignalSemaphoreKHR loaded;
    if (!loaded)
        loaded = (PFN_vkSignalSemaphoreKHR)PortVulkanProcAddress("vkSignalSemaphoreKHR");
    return loaded(device, pSignalInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceFragmentShadingRatesKHR(VkPhysicalDevice physicalDevice, uint32_t* pFragmentShadingRateCount, VkPhysicalDeviceFragmentShadingRateKHR* pFragmentShadingRates)
{
    static PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceFragmentShadingRatesKHR");
    return loaded(physicalDevice, pFragmentShadingRateCount, pFragmentShadingRates);
}
void VKAPI_CALL vkCmdSetFragmentShadingRateKHR(VkCommandBuffer commandBuffer, const VkExtent2D* pFragmentSize, const VkFragmentShadingRateCombinerOpKHR combinerOps[2])
{
    static PFN_vkCmdSetFragmentShadingRateKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetFragmentShadingRateKHR)PortVulkanProcAddress("vkCmdSetFragmentShadingRateKHR");
    loaded(commandBuffer, pFragmentSize, combinerOps);
}
void VKAPI_CALL vkCmdSetRenderingAttachmentLocationsKHR(VkCommandBuffer commandBuffer, const VkRenderingAttachmentLocationInfo* pLocationInfo)
{
    static PFN_vkCmdSetRenderingAttachmentLocationsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRenderingAttachmentLocationsKHR)PortVulkanProcAddress("vkCmdSetRenderingAttachmentLocationsKHR");
    loaded(commandBuffer, pLocationInfo);
}
void VKAPI_CALL vkCmdSetRenderingInputAttachmentIndicesKHR(VkCommandBuffer commandBuffer, const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo)
{
    static PFN_vkCmdSetRenderingInputAttachmentIndicesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRenderingInputAttachmentIndicesKHR)PortVulkanProcAddress("vkCmdSetRenderingInputAttachmentIndicesKHR");
    loaded(commandBuffer, pInputAttachmentIndexInfo);
}
VkResult VKAPI_CALL vkWaitForPresentKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t presentId, uint64_t timeout)
{
    static PFN_vkWaitForPresentKHR loaded;
    if (!loaded)
        loaded = (PFN_vkWaitForPresentKHR)PortVulkanProcAddress("vkWaitForPresentKHR");
    return loaded(device, swapchain, presentId, timeout);
}
VkDeviceAddress VKAPI_CALL vkGetBufferDeviceAddressKHR(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    static PFN_vkGetBufferDeviceAddressKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferDeviceAddressKHR)PortVulkanProcAddress("vkGetBufferDeviceAddressKHR");
    return loaded(device, pInfo);
}
uint64_t VKAPI_CALL vkGetBufferOpaqueCaptureAddressKHR(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    static PFN_vkGetBufferOpaqueCaptureAddressKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferOpaqueCaptureAddressKHR)PortVulkanProcAddress("vkGetBufferOpaqueCaptureAddressKHR");
    return loaded(device, pInfo);
}
uint64_t VKAPI_CALL vkGetDeviceMemoryOpaqueCaptureAddressKHR(VkDevice device, const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo)
{
    static PFN_vkGetDeviceMemoryOpaqueCaptureAddressKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceMemoryOpaqueCaptureAddressKHR)PortVulkanProcAddress("vkGetDeviceMemoryOpaqueCaptureAddressKHR");
    return loaded(device, pInfo);
}
VkResult VKAPI_CALL vkCreateDeferredOperationKHR(VkDevice device, const VkAllocationCallbacks* pAllocator, VkDeferredOperationKHR* pDeferredOperation)
{
    static PFN_vkCreateDeferredOperationKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDeferredOperationKHR)PortVulkanProcAddress("vkCreateDeferredOperationKHR");
    return loaded(device, pAllocator, pDeferredOperation);
}
void VKAPI_CALL vkDestroyDeferredOperationKHR(VkDevice device, VkDeferredOperationKHR operation, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDeferredOperationKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDeferredOperationKHR)PortVulkanProcAddress("vkDestroyDeferredOperationKHR");
    loaded(device, operation, pAllocator);
}
uint32_t VKAPI_CALL vkGetDeferredOperationMaxConcurrencyKHR(VkDevice device, VkDeferredOperationKHR operation)
{
    static PFN_vkGetDeferredOperationMaxConcurrencyKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeferredOperationMaxConcurrencyKHR)PortVulkanProcAddress("vkGetDeferredOperationMaxConcurrencyKHR");
    return loaded(device, operation);
}
VkResult VKAPI_CALL vkGetDeferredOperationResultKHR(VkDevice device, VkDeferredOperationKHR operation)
{
    static PFN_vkGetDeferredOperationResultKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeferredOperationResultKHR)PortVulkanProcAddress("vkGetDeferredOperationResultKHR");
    return loaded(device, operation);
}
VkResult VKAPI_CALL vkDeferredOperationJoinKHR(VkDevice device, VkDeferredOperationKHR operation)
{
    static PFN_vkDeferredOperationJoinKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDeferredOperationJoinKHR)PortVulkanProcAddress("vkDeferredOperationJoinKHR");
    return loaded(device, operation);
}
VkResult VKAPI_CALL vkGetPipelineExecutablePropertiesKHR(VkDevice device, const VkPipelineInfoKHR* pPipelineInfo, uint32_t* pExecutableCount, VkPipelineExecutablePropertiesKHR* pProperties)
{
    static PFN_vkGetPipelineExecutablePropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineExecutablePropertiesKHR)PortVulkanProcAddress("vkGetPipelineExecutablePropertiesKHR");
    return loaded(device, pPipelineInfo, pExecutableCount, pProperties);
}
VkResult VKAPI_CALL vkGetPipelineExecutableStatisticsKHR(VkDevice device, const VkPipelineExecutableInfoKHR* pExecutableInfo, uint32_t* pStatisticCount, VkPipelineExecutableStatisticKHR* pStatistics)
{
    static PFN_vkGetPipelineExecutableStatisticsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineExecutableStatisticsKHR)PortVulkanProcAddress("vkGetPipelineExecutableStatisticsKHR");
    return loaded(device, pExecutableInfo, pStatisticCount, pStatistics);
}
VkResult VKAPI_CALL vkGetPipelineExecutableInternalRepresentationsKHR(VkDevice device, const VkPipelineExecutableInfoKHR* pExecutableInfo, uint32_t* pInternalRepresentationCount, VkPipelineExecutableInternalRepresentationKHR* pInternalRepresentations)
{
    static PFN_vkGetPipelineExecutableInternalRepresentationsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineExecutableInternalRepresentationsKHR)PortVulkanProcAddress("vkGetPipelineExecutableInternalRepresentationsKHR");
    return loaded(device, pExecutableInfo, pInternalRepresentationCount, pInternalRepresentations);
}
VkResult VKAPI_CALL vkMapMemory2KHR(VkDevice device, const VkMemoryMapInfo* pMemoryMapInfo, void** ppData)
{
    static PFN_vkMapMemory2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkMapMemory2KHR)PortVulkanProcAddress("vkMapMemory2KHR");
    return loaded(device, pMemoryMapInfo, ppData);
}
VkResult VKAPI_CALL vkUnmapMemory2KHR(VkDevice device, const VkMemoryUnmapInfo* pMemoryUnmapInfo)
{
    static PFN_vkUnmapMemory2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkUnmapMemory2KHR)PortVulkanProcAddress("vkUnmapMemory2KHR");
    return loaded(device, pMemoryUnmapInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceVideoEncodeQualityLevelInfoKHR* pQualityLevelInfo, VkVideoEncodeQualityLevelPropertiesKHR* pQualityLevelProperties)
{
    static PFN_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR");
    return loaded(physicalDevice, pQualityLevelInfo, pQualityLevelProperties);
}
VkResult VKAPI_CALL vkGetEncodedVideoSessionParametersKHR(VkDevice device, const VkVideoEncodeSessionParametersGetInfoKHR* pVideoSessionParametersInfo, VkVideoEncodeSessionParametersFeedbackInfoKHR* pFeedbackInfo, size_t* pDataSize, void* pData)
{
    static PFN_vkGetEncodedVideoSessionParametersKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetEncodedVideoSessionParametersKHR)PortVulkanProcAddress("vkGetEncodedVideoSessionParametersKHR");
    return loaded(device, pVideoSessionParametersInfo, pFeedbackInfo, pDataSize, pData);
}
void VKAPI_CALL vkCmdEncodeVideoKHR(VkCommandBuffer commandBuffer, const VkVideoEncodeInfoKHR* pEncodeInfo)
{
    static PFN_vkCmdEncodeVideoKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEncodeVideoKHR)PortVulkanProcAddress("vkCmdEncodeVideoKHR");
    loaded(commandBuffer, pEncodeInfo);
}
void VKAPI_CALL vkCmdSetEvent2KHR(VkCommandBuffer commandBuffer, VkEvent event, const VkDependencyInfo* pDependencyInfo)
{
    static PFN_vkCmdSetEvent2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetEvent2KHR)PortVulkanProcAddress("vkCmdSetEvent2KHR");
    loaded(commandBuffer, event, pDependencyInfo);
}
void VKAPI_CALL vkCmdResetEvent2KHR(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags2 stageMask)
{
    static PFN_vkCmdResetEvent2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResetEvent2KHR)PortVulkanProcAddress("vkCmdResetEvent2KHR");
    loaded(commandBuffer, event, stageMask);
}
void VKAPI_CALL vkCmdWaitEvents2KHR(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, const VkDependencyInfo* pDependencyInfos)
{
    static PFN_vkCmdWaitEvents2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWaitEvents2KHR)PortVulkanProcAddress("vkCmdWaitEvents2KHR");
    loaded(commandBuffer, eventCount, pEvents, pDependencyInfos);
}
void VKAPI_CALL vkCmdPipelineBarrier2KHR(VkCommandBuffer commandBuffer, const VkDependencyInfo* pDependencyInfo)
{
    static PFN_vkCmdPipelineBarrier2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPipelineBarrier2KHR)PortVulkanProcAddress("vkCmdPipelineBarrier2KHR");
    loaded(commandBuffer, pDependencyInfo);
}
void VKAPI_CALL vkCmdWriteTimestamp2KHR(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkQueryPool queryPool, uint32_t query)
{
    static PFN_vkCmdWriteTimestamp2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteTimestamp2KHR)PortVulkanProcAddress("vkCmdWriteTimestamp2KHR");
    loaded(commandBuffer, stage, queryPool, query);
}
VkResult VKAPI_CALL vkQueueSubmit2KHR(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence)
{
    static PFN_vkQueueSubmit2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkQueueSubmit2KHR)PortVulkanProcAddress("vkQueueSubmit2KHR");
    return loaded(queue, submitCount, pSubmits, fence);
}
void VKAPI_CALL vkCmdBindIndexBuffer3KHR(VkCommandBuffer commandBuffer, const VkBindIndexBuffer3InfoKHR* pInfo)
{
    static PFN_vkCmdBindIndexBuffer3KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindIndexBuffer3KHR)PortVulkanProcAddress("vkCmdBindIndexBuffer3KHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdBindVertexBuffers3KHR(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBindVertexBuffer3InfoKHR* pBindingInfos)
{
    static PFN_vkCmdBindVertexBuffers3KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindVertexBuffers3KHR)PortVulkanProcAddress("vkCmdBindVertexBuffers3KHR");
    loaded(commandBuffer, firstBinding, bindingCount, pBindingInfos);
}
void VKAPI_CALL vkCmdDrawIndirect2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirect2InfoKHR* pInfo)
{
    static PFN_vkCmdDrawIndirect2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirect2KHR)PortVulkanProcAddress("vkCmdDrawIndirect2KHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdDrawIndexedIndirect2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirect2InfoKHR* pInfo)
{
    static PFN_vkCmdDrawIndexedIndirect2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexedIndirect2KHR)PortVulkanProcAddress("vkCmdDrawIndexedIndirect2KHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdDispatchIndirect2KHR(VkCommandBuffer commandBuffer, const VkDispatchIndirect2InfoKHR* pInfo)
{
    static PFN_vkCmdDispatchIndirect2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatchIndirect2KHR)PortVulkanProcAddress("vkCmdDispatchIndirect2KHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdCopyMemoryKHR(VkCommandBuffer commandBuffer, const VkCopyDeviceMemoryInfoKHR* pCopyMemoryInfo)
{
    static PFN_vkCmdCopyMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryKHR)PortVulkanProcAddress("vkCmdCopyMemoryKHR");
    loaded(commandBuffer, pCopyMemoryInfo);
}
void VKAPI_CALL vkCmdCopyMemoryToImageKHR(VkCommandBuffer commandBuffer, const VkCopyDeviceMemoryImageInfoKHR* pCopyMemoryInfo)
{
    static PFN_vkCmdCopyMemoryToImageKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryToImageKHR)PortVulkanProcAddress("vkCmdCopyMemoryToImageKHR");
    loaded(commandBuffer, pCopyMemoryInfo);
}
void VKAPI_CALL vkCmdCopyImageToMemoryKHR(VkCommandBuffer commandBuffer, const VkCopyDeviceMemoryImageInfoKHR* pCopyMemoryInfo)
{
    static PFN_vkCmdCopyImageToMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImageToMemoryKHR)PortVulkanProcAddress("vkCmdCopyImageToMemoryKHR");
    loaded(commandBuffer, pCopyMemoryInfo);
}
void VKAPI_CALL vkCmdUpdateMemoryKHR(VkCommandBuffer commandBuffer, const VkDeviceAddressRangeKHR* pDstRange, VkAddressCommandFlagsKHR dstFlags, VkDeviceSize dataSize, const void* pData)
{
    static PFN_vkCmdUpdateMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdUpdateMemoryKHR)PortVulkanProcAddress("vkCmdUpdateMemoryKHR");
    loaded(commandBuffer, pDstRange, dstFlags, dataSize, pData);
}
void VKAPI_CALL vkCmdFillMemoryKHR(VkCommandBuffer commandBuffer, const VkDeviceAddressRangeKHR* pDstRange, VkAddressCommandFlagsKHR dstFlags, uint32_t data)
{
    static PFN_vkCmdFillMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdFillMemoryKHR)PortVulkanProcAddress("vkCmdFillMemoryKHR");
    loaded(commandBuffer, pDstRange, dstFlags, data);
}
void VKAPI_CALL vkCmdCopyQueryPoolResultsToMemoryKHR(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, const VkStridedDeviceAddressRangeKHR* pDstRange, VkAddressCommandFlagsKHR dstFlags, VkQueryResultFlags queryResultFlags)
{
    static PFN_vkCmdCopyQueryPoolResultsToMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyQueryPoolResultsToMemoryKHR)PortVulkanProcAddress("vkCmdCopyQueryPoolResultsToMemoryKHR");
    loaded(commandBuffer, queryPool, firstQuery, queryCount, pDstRange, dstFlags, queryResultFlags);
}
void VKAPI_CALL vkCmdDrawIndirectCount2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirectCount2InfoKHR* pInfo)
{
    static PFN_vkCmdDrawIndirectCount2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirectCount2KHR)PortVulkanProcAddress("vkCmdDrawIndirectCount2KHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdDrawIndexedIndirectCount2KHR(VkCommandBuffer commandBuffer, const VkDrawIndirectCount2InfoKHR* pInfo)
{
    static PFN_vkCmdDrawIndexedIndirectCount2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexedIndirectCount2KHR)PortVulkanProcAddress("vkCmdDrawIndexedIndirectCount2KHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdBeginConditionalRendering2EXT(VkCommandBuffer commandBuffer, const VkConditionalRenderingBeginInfo2EXT* pConditionalRenderingBegin)
{
    static PFN_vkCmdBeginConditionalRendering2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginConditionalRendering2EXT)PortVulkanProcAddress("vkCmdBeginConditionalRendering2EXT");
    loaded(commandBuffer, pConditionalRenderingBegin);
}
void VKAPI_CALL vkCmdBindTransformFeedbackBuffers2EXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBindTransformFeedbackBuffer2InfoEXT* pBindingInfos)
{
    static PFN_vkCmdBindTransformFeedbackBuffers2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindTransformFeedbackBuffers2EXT)PortVulkanProcAddress("vkCmdBindTransformFeedbackBuffers2EXT");
    loaded(commandBuffer, firstBinding, bindingCount, pBindingInfos);
}
void VKAPI_CALL vkCmdBeginTransformFeedback2EXT(VkCommandBuffer commandBuffer, uint32_t firstCounterRange, uint32_t counterRangeCount, const VkBindTransformFeedbackBuffer2InfoEXT* pCounterInfos)
{
    static PFN_vkCmdBeginTransformFeedback2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginTransformFeedback2EXT)PortVulkanProcAddress("vkCmdBeginTransformFeedback2EXT");
    loaded(commandBuffer, firstCounterRange, counterRangeCount, pCounterInfos);
}
void VKAPI_CALL vkCmdEndTransformFeedback2EXT(VkCommandBuffer commandBuffer, uint32_t firstCounterRange, uint32_t counterRangeCount, const VkBindTransformFeedbackBuffer2InfoEXT* pCounterInfos)
{
    static PFN_vkCmdEndTransformFeedback2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndTransformFeedback2EXT)PortVulkanProcAddress("vkCmdEndTransformFeedback2EXT");
    loaded(commandBuffer, firstCounterRange, counterRangeCount, pCounterInfos);
}
void VKAPI_CALL vkCmdDrawIndirectByteCount2EXT(VkCommandBuffer commandBuffer, uint32_t instanceCount, uint32_t firstInstance, const VkBindTransformFeedbackBuffer2InfoEXT* pCounterInfo, uint32_t counterOffset, uint32_t vertexStride)
{
    static PFN_vkCmdDrawIndirectByteCount2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirectByteCount2EXT)PortVulkanProcAddress("vkCmdDrawIndirectByteCount2EXT");
    loaded(commandBuffer, instanceCount, firstInstance, pCounterInfo, counterOffset, vertexStride);
}
void VKAPI_CALL vkCmdDrawMeshTasksIndirect2EXT(VkCommandBuffer commandBuffer, const VkDrawIndirect2InfoKHR* pInfo)
{
    static PFN_vkCmdDrawMeshTasksIndirect2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksIndirect2EXT)PortVulkanProcAddress("vkCmdDrawMeshTasksIndirect2EXT");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdDrawMeshTasksIndirectCount2EXT(VkCommandBuffer commandBuffer, const VkDrawIndirectCount2InfoKHR* pInfo)
{
    static PFN_vkCmdDrawMeshTasksIndirectCount2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksIndirectCount2EXT)PortVulkanProcAddress("vkCmdDrawMeshTasksIndirectCount2EXT");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdWriteMarkerToMemoryAMD(VkCommandBuffer commandBuffer, const VkMemoryMarkerInfoAMD* pInfo)
{
    static PFN_vkCmdWriteMarkerToMemoryAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteMarkerToMemoryAMD)PortVulkanProcAddress("vkCmdWriteMarkerToMemoryAMD");
    loaded(commandBuffer, pInfo);
}
VkResult VKAPI_CALL vkCreateAccelerationStructure2KHR(VkDevice device, const VkAccelerationStructureCreateInfo2KHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkAccelerationStructureKHR* pAccelerationStructure)
{
    static PFN_vkCreateAccelerationStructure2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateAccelerationStructure2KHR)PortVulkanProcAddress("vkCreateAccelerationStructure2KHR");
    return loaded(device, pCreateInfo, pAllocator, pAccelerationStructure);
}
void VKAPI_CALL vkCmdCopyBuffer2KHR(VkCommandBuffer commandBuffer, const VkCopyBufferInfo2* pCopyBufferInfo)
{
    static PFN_vkCmdCopyBuffer2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyBuffer2KHR)PortVulkanProcAddress("vkCmdCopyBuffer2KHR");
    loaded(commandBuffer, pCopyBufferInfo);
}
void VKAPI_CALL vkCmdCopyImage2KHR(VkCommandBuffer commandBuffer, const VkCopyImageInfo2* pCopyImageInfo)
{
    static PFN_vkCmdCopyImage2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImage2KHR)PortVulkanProcAddress("vkCmdCopyImage2KHR");
    loaded(commandBuffer, pCopyImageInfo);
}
void VKAPI_CALL vkCmdCopyBufferToImage2KHR(VkCommandBuffer commandBuffer, const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo)
{
    static PFN_vkCmdCopyBufferToImage2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyBufferToImage2KHR)PortVulkanProcAddress("vkCmdCopyBufferToImage2KHR");
    loaded(commandBuffer, pCopyBufferToImageInfo);
}
void VKAPI_CALL vkCmdCopyImageToBuffer2KHR(VkCommandBuffer commandBuffer, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo)
{
    static PFN_vkCmdCopyImageToBuffer2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyImageToBuffer2KHR)PortVulkanProcAddress("vkCmdCopyImageToBuffer2KHR");
    loaded(commandBuffer, pCopyImageToBufferInfo);
}
void VKAPI_CALL vkCmdBlitImage2KHR(VkCommandBuffer commandBuffer, const VkBlitImageInfo2* pBlitImageInfo)
{
    static PFN_vkCmdBlitImage2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBlitImage2KHR)PortVulkanProcAddress("vkCmdBlitImage2KHR");
    loaded(commandBuffer, pBlitImageInfo);
}
void VKAPI_CALL vkCmdResolveImage2KHR(VkCommandBuffer commandBuffer, const VkResolveImageInfo2* pResolveImageInfo)
{
    static PFN_vkCmdResolveImage2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdResolveImage2KHR)PortVulkanProcAddress("vkCmdResolveImage2KHR");
    loaded(commandBuffer, pResolveImageInfo);
}
void VKAPI_CALL vkCmdTraceRaysIndirect2KHR(VkCommandBuffer commandBuffer, VkDeviceAddress indirectDeviceAddress)
{
    static PFN_vkCmdTraceRaysIndirect2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdTraceRaysIndirect2KHR)PortVulkanProcAddress("vkCmdTraceRaysIndirect2KHR");
    loaded(commandBuffer, indirectDeviceAddress);
}
void VKAPI_CALL vkGetDeviceBufferMemoryRequirementsKHR(VkDevice device, const VkDeviceBufferMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetDeviceBufferMemoryRequirementsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceBufferMemoryRequirementsKHR)PortVulkanProcAddress("vkGetDeviceBufferMemoryRequirementsKHR");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetDeviceImageMemoryRequirementsKHR(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetDeviceImageMemoryRequirementsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceImageMemoryRequirementsKHR)PortVulkanProcAddress("vkGetDeviceImageMemoryRequirementsKHR");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkGetDeviceImageSparseMemoryRequirementsKHR(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements)
{
    static PFN_vkGetDeviceImageSparseMemoryRequirementsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceImageSparseMemoryRequirementsKHR)PortVulkanProcAddress("vkGetDeviceImageSparseMemoryRequirementsKHR");
    loaded(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
}
void VKAPI_CALL vkCmdBindIndexBuffer2KHR(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkIndexType indexType)
{
    static PFN_vkCmdBindIndexBuffer2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindIndexBuffer2KHR)PortVulkanProcAddress("vkCmdBindIndexBuffer2KHR");
    loaded(commandBuffer, buffer, offset, size, indexType);
}
void VKAPI_CALL vkGetRenderingAreaGranularityKHR(VkDevice device, const VkRenderingAreaInfo* pRenderingAreaInfo, VkExtent2D* pGranularity)
{
    static PFN_vkGetRenderingAreaGranularityKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetRenderingAreaGranularityKHR)PortVulkanProcAddress("vkGetRenderingAreaGranularityKHR");
    loaded(device, pRenderingAreaInfo, pGranularity);
}
void VKAPI_CALL vkGetDeviceImageSubresourceLayoutKHR(VkDevice device, const VkDeviceImageSubresourceInfo* pInfo, VkSubresourceLayout2* pLayout)
{
    static PFN_vkGetDeviceImageSubresourceLayoutKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceImageSubresourceLayoutKHR)PortVulkanProcAddress("vkGetDeviceImageSubresourceLayoutKHR");
    loaded(device, pInfo, pLayout);
}
void VKAPI_CALL vkGetImageSubresourceLayout2KHR(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout)
{
    static PFN_vkGetImageSubresourceLayout2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSubresourceLayout2KHR)PortVulkanProcAddress("vkGetImageSubresourceLayout2KHR");
    loaded(device, image, pSubresource, pLayout);
}
VkResult VKAPI_CALL vkWaitForPresent2KHR(VkDevice device, VkSwapchainKHR swapchain, const VkPresentWait2InfoKHR* pPresentWait2Info)
{
    static PFN_vkWaitForPresent2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkWaitForPresent2KHR)PortVulkanProcAddress("vkWaitForPresent2KHR");
    return loaded(device, swapchain, pPresentWait2Info);
}
VkResult VKAPI_CALL vkCreatePipelineBinariesKHR(VkDevice device, const VkPipelineBinaryCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineBinaryHandlesInfoKHR* pBinaries)
{
    static PFN_vkCreatePipelineBinariesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreatePipelineBinariesKHR)PortVulkanProcAddress("vkCreatePipelineBinariesKHR");
    return loaded(device, pCreateInfo, pAllocator, pBinaries);
}
void VKAPI_CALL vkDestroyPipelineBinaryKHR(VkDevice device, VkPipelineBinaryKHR pipelineBinary, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyPipelineBinaryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyPipelineBinaryKHR)PortVulkanProcAddress("vkDestroyPipelineBinaryKHR");
    loaded(device, pipelineBinary, pAllocator);
}
VkResult VKAPI_CALL vkGetPipelineKeyKHR(VkDevice device, const VkPipelineCreateInfoKHR* pPipelineCreateInfo, VkPipelineBinaryKeyKHR* pPipelineKey)
{
    static PFN_vkGetPipelineKeyKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineKeyKHR)PortVulkanProcAddress("vkGetPipelineKeyKHR");
    return loaded(device, pPipelineCreateInfo, pPipelineKey);
}
VkResult VKAPI_CALL vkGetPipelineBinaryDataKHR(VkDevice device, const VkPipelineBinaryDataInfoKHR* pInfo, VkPipelineBinaryKeyKHR* pPipelineBinaryKey, size_t* pPipelineBinaryDataSize, void* pPipelineBinaryData)
{
    static PFN_vkGetPipelineBinaryDataKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineBinaryDataKHR)PortVulkanProcAddress("vkGetPipelineBinaryDataKHR");
    return loaded(device, pInfo, pPipelineBinaryKey, pPipelineBinaryDataSize, pPipelineBinaryData);
}
VkResult VKAPI_CALL vkReleaseCapturedPipelineDataKHR(VkDevice device, const VkReleaseCapturedPipelineDataInfoKHR* pInfo, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkReleaseCapturedPipelineDataKHR loaded;
    if (!loaded)
        loaded = (PFN_vkReleaseCapturedPipelineDataKHR)PortVulkanProcAddress("vkReleaseCapturedPipelineDataKHR");
    return loaded(device, pInfo, pAllocator);
}
VkResult VKAPI_CALL vkReleaseSwapchainImagesKHR(VkDevice device, const VkReleaseSwapchainImagesInfoKHR* pReleaseInfo)
{
    static PFN_vkReleaseSwapchainImagesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkReleaseSwapchainImagesKHR)PortVulkanProcAddress("vkReleaseSwapchainImagesKHR");
    return loaded(device, pReleaseInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixPropertiesKHR* pProperties)
{
    static PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR)PortVulkanProcAddress("vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
void VKAPI_CALL vkCmdSetLineStippleKHR(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern)
{
    static PFN_vkCmdSetLineStippleKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLineStippleKHR)PortVulkanProcAddress("vkCmdSetLineStippleKHR");
    loaded(commandBuffer, lineStippleFactor, lineStipplePattern);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceCalibrateableTimeDomainsKHR(VkPhysicalDevice physicalDevice, uint32_t* pTimeDomainCount, VkTimeDomainKHR* pTimeDomains)
{
    static PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR)PortVulkanProcAddress("vkGetPhysicalDeviceCalibrateableTimeDomainsKHR");
    return loaded(physicalDevice, pTimeDomainCount, pTimeDomains);
}
VkResult VKAPI_CALL vkGetCalibratedTimestampsKHR(VkDevice device, uint32_t timestampCount, const VkCalibratedTimestampInfoKHR* pTimestampInfos, uint64_t* pTimestamps, uint64_t* pMaxDeviation)
{
    static PFN_vkGetCalibratedTimestampsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetCalibratedTimestampsKHR)PortVulkanProcAddress("vkGetCalibratedTimestampsKHR");
    return loaded(device, timestampCount, pTimestampInfos, pTimestamps, pMaxDeviation);
}
void VKAPI_CALL vkCmdBindDescriptorSets2KHR(VkCommandBuffer commandBuffer, const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo)
{
    static PFN_vkCmdBindDescriptorSets2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindDescriptorSets2KHR)PortVulkanProcAddress("vkCmdBindDescriptorSets2KHR");
    loaded(commandBuffer, pBindDescriptorSetsInfo);
}
void VKAPI_CALL vkCmdPushConstants2KHR(VkCommandBuffer commandBuffer, const VkPushConstantsInfo* pPushConstantsInfo)
{
    static PFN_vkCmdPushConstants2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushConstants2KHR)PortVulkanProcAddress("vkCmdPushConstants2KHR");
    loaded(commandBuffer, pPushConstantsInfo);
}
void VKAPI_CALL vkCmdPushDescriptorSet2KHR(VkCommandBuffer commandBuffer, const VkPushDescriptorSetInfo* pPushDescriptorSetInfo)
{
    static PFN_vkCmdPushDescriptorSet2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSet2KHR)PortVulkanProcAddress("vkCmdPushDescriptorSet2KHR");
    loaded(commandBuffer, pPushDescriptorSetInfo);
}
void VKAPI_CALL vkCmdPushDescriptorSetWithTemplate2KHR(VkCommandBuffer commandBuffer, const VkPushDescriptorSetWithTemplateInfo* pPushDescriptorSetWithTemplateInfo)
{
    static PFN_vkCmdPushDescriptorSetWithTemplate2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDescriptorSetWithTemplate2KHR)PortVulkanProcAddress("vkCmdPushDescriptorSetWithTemplate2KHR");
    loaded(commandBuffer, pPushDescriptorSetWithTemplateInfo);
}
void VKAPI_CALL vkCmdSetDescriptorBufferOffsets2EXT(VkCommandBuffer commandBuffer, const VkSetDescriptorBufferOffsetsInfoEXT* pSetDescriptorBufferOffsetsInfo)
{
    static PFN_vkCmdSetDescriptorBufferOffsets2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDescriptorBufferOffsets2EXT)PortVulkanProcAddress("vkCmdSetDescriptorBufferOffsets2EXT");
    loaded(commandBuffer, pSetDescriptorBufferOffsetsInfo);
}
void VKAPI_CALL vkCmdBindDescriptorBufferEmbeddedSamplers2EXT(VkCommandBuffer commandBuffer, const VkBindDescriptorBufferEmbeddedSamplersInfoEXT* pBindDescriptorBufferEmbeddedSamplersInfo)
{
    static PFN_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT)PortVulkanProcAddress("vkCmdBindDescriptorBufferEmbeddedSamplers2EXT");
    loaded(commandBuffer, pBindDescriptorBufferEmbeddedSamplersInfo);
}
void VKAPI_CALL vkCmdCopyMemoryIndirectKHR(VkCommandBuffer commandBuffer, const VkCopyMemoryIndirectInfoKHR* pCopyMemoryIndirectInfo)
{
    static PFN_vkCmdCopyMemoryIndirectKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryIndirectKHR)PortVulkanProcAddress("vkCmdCopyMemoryIndirectKHR");
    loaded(commandBuffer, pCopyMemoryIndirectInfo);
}
void VKAPI_CALL vkCmdCopyMemoryToImageIndirectKHR(VkCommandBuffer commandBuffer, const VkCopyMemoryToImageIndirectInfoKHR* pCopyMemoryToImageIndirectInfo)
{
    static PFN_vkCmdCopyMemoryToImageIndirectKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryToImageIndirectKHR)PortVulkanProcAddress("vkCmdCopyMemoryToImageIndirectKHR");
    loaded(commandBuffer, pCopyMemoryToImageIndirectInfo);
}
VkResult VKAPI_CALL vkGetDeviceFaultReportsKHR(VkDevice device, uint64_t timeout, uint32_t* pFaultCounts, VkDeviceFaultInfoKHR* pFaultInfo)
{
    static PFN_vkGetDeviceFaultReportsKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceFaultReportsKHR)PortVulkanProcAddress("vkGetDeviceFaultReportsKHR");
    return loaded(device, timeout, pFaultCounts, pFaultInfo);
}
VkResult VKAPI_CALL vkGetDeviceFaultDebugInfoKHR(VkDevice device, VkDeviceFaultDebugInfoKHR* pDebugInfo)
{
    static PFN_vkGetDeviceFaultDebugInfoKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceFaultDebugInfoKHR)PortVulkanProcAddress("vkGetDeviceFaultDebugInfoKHR");
    return loaded(device, pDebugInfo);
}
void VKAPI_CALL vkCmdEndRendering2KHR(VkCommandBuffer commandBuffer, const VkRenderingEndInfoKHR* pRenderingEndInfo)
{
    static PFN_vkCmdEndRendering2KHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRendering2KHR)PortVulkanProcAddress("vkCmdEndRendering2KHR");
    loaded(commandBuffer, pRenderingEndInfo);
}
VkResult VKAPI_CALL vkCreateDebugReportCallbackEXT(VkInstance instance, const VkDebugReportCallbackCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugReportCallbackEXT* pCallback)
{
    static PFN_vkCreateDebugReportCallbackEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDebugReportCallbackEXT)PortVulkanProcAddress("vkCreateDebugReportCallbackEXT");
    return loaded(instance, pCreateInfo, pAllocator, pCallback);
}
void VKAPI_CALL vkDestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDebugReportCallbackEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDebugReportCallbackEXT)PortVulkanProcAddress("vkDestroyDebugReportCallbackEXT");
    loaded(instance, callback, pAllocator);
}
void VKAPI_CALL vkDebugReportMessageEXT(VkInstance instance, VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType, uint64_t object, size_t location, int32_t messageCode, const char* pLayerPrefix, const char* pMessage)
{
    static PFN_vkDebugReportMessageEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDebugReportMessageEXT)PortVulkanProcAddress("vkDebugReportMessageEXT");
    loaded(instance, flags, objectType, object, location, messageCode, pLayerPrefix, pMessage);
}
VkResult VKAPI_CALL vkDebugMarkerSetObjectTagEXT(VkDevice device, const VkDebugMarkerObjectTagInfoEXT* pTagInfo)
{
    static PFN_vkDebugMarkerSetObjectTagEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDebugMarkerSetObjectTagEXT)PortVulkanProcAddress("vkDebugMarkerSetObjectTagEXT");
    return loaded(device, pTagInfo);
}
VkResult VKAPI_CALL vkDebugMarkerSetObjectNameEXT(VkDevice device, const VkDebugMarkerObjectNameInfoEXT* pNameInfo)
{
    static PFN_vkDebugMarkerSetObjectNameEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDebugMarkerSetObjectNameEXT)PortVulkanProcAddress("vkDebugMarkerSetObjectNameEXT");
    return loaded(device, pNameInfo);
}
void VKAPI_CALL vkCmdDebugMarkerBeginEXT(VkCommandBuffer commandBuffer, const VkDebugMarkerMarkerInfoEXT* pMarkerInfo)
{
    static PFN_vkCmdDebugMarkerBeginEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDebugMarkerBeginEXT)PortVulkanProcAddress("vkCmdDebugMarkerBeginEXT");
    loaded(commandBuffer, pMarkerInfo);
}
void VKAPI_CALL vkCmdDebugMarkerEndEXT(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdDebugMarkerEndEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDebugMarkerEndEXT)PortVulkanProcAddress("vkCmdDebugMarkerEndEXT");
    loaded(commandBuffer);
}
void VKAPI_CALL vkCmdDebugMarkerInsertEXT(VkCommandBuffer commandBuffer, const VkDebugMarkerMarkerInfoEXT* pMarkerInfo)
{
    static PFN_vkCmdDebugMarkerInsertEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDebugMarkerInsertEXT)PortVulkanProcAddress("vkCmdDebugMarkerInsertEXT");
    loaded(commandBuffer, pMarkerInfo);
}
void VKAPI_CALL vkCmdBindTransformFeedbackBuffersEXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes)
{
    static PFN_vkCmdBindTransformFeedbackBuffersEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindTransformFeedbackBuffersEXT)PortVulkanProcAddress("vkCmdBindTransformFeedbackBuffersEXT");
    loaded(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets, pSizes);
}
void VKAPI_CALL vkCmdBeginTransformFeedbackEXT(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets)
{
    static PFN_vkCmdBeginTransformFeedbackEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginTransformFeedbackEXT)PortVulkanProcAddress("vkCmdBeginTransformFeedbackEXT");
    loaded(commandBuffer, firstCounterBuffer, counterBufferCount, pCounterBuffers, pCounterBufferOffsets);
}
void VKAPI_CALL vkCmdEndTransformFeedbackEXT(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets)
{
    static PFN_vkCmdEndTransformFeedbackEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndTransformFeedbackEXT)PortVulkanProcAddress("vkCmdEndTransformFeedbackEXT");
    loaded(commandBuffer, firstCounterBuffer, counterBufferCount, pCounterBuffers, pCounterBufferOffsets);
}
void VKAPI_CALL vkCmdBeginQueryIndexedEXT(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags, uint32_t index)
{
    static PFN_vkCmdBeginQueryIndexedEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginQueryIndexedEXT)PortVulkanProcAddress("vkCmdBeginQueryIndexedEXT");
    loaded(commandBuffer, queryPool, query, flags, index);
}
void VKAPI_CALL vkCmdEndQueryIndexedEXT(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, uint32_t index)
{
    static PFN_vkCmdEndQueryIndexedEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndQueryIndexedEXT)PortVulkanProcAddress("vkCmdEndQueryIndexedEXT");
    loaded(commandBuffer, queryPool, query, index);
}
void VKAPI_CALL vkCmdDrawIndirectByteCountEXT(VkCommandBuffer commandBuffer, uint32_t instanceCount, uint32_t firstInstance, VkBuffer counterBuffer, VkDeviceSize counterBufferOffset, uint32_t counterOffset, uint32_t vertexStride)
{
    static PFN_vkCmdDrawIndirectByteCountEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirectByteCountEXT)PortVulkanProcAddress("vkCmdDrawIndirectByteCountEXT");
    loaded(commandBuffer, instanceCount, firstInstance, counterBuffer, counterBufferOffset, counterOffset, vertexStride);
}
VkResult VKAPI_CALL vkCreateCuModuleNVX(VkDevice device, const VkCuModuleCreateInfoNVX* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCuModuleNVX* pModule)
{
    static PFN_vkCreateCuModuleNVX loaded;
    if (!loaded)
        loaded = (PFN_vkCreateCuModuleNVX)PortVulkanProcAddress("vkCreateCuModuleNVX");
    return loaded(device, pCreateInfo, pAllocator, pModule);
}
VkResult VKAPI_CALL vkCreateCuFunctionNVX(VkDevice device, const VkCuFunctionCreateInfoNVX* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCuFunctionNVX* pFunction)
{
    static PFN_vkCreateCuFunctionNVX loaded;
    if (!loaded)
        loaded = (PFN_vkCreateCuFunctionNVX)PortVulkanProcAddress("vkCreateCuFunctionNVX");
    return loaded(device, pCreateInfo, pAllocator, pFunction);
}
void VKAPI_CALL vkDestroyCuModuleNVX(VkDevice device, VkCuModuleNVX module, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyCuModuleNVX loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyCuModuleNVX)PortVulkanProcAddress("vkDestroyCuModuleNVX");
    loaded(device, module, pAllocator);
}
void VKAPI_CALL vkDestroyCuFunctionNVX(VkDevice device, VkCuFunctionNVX function, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyCuFunctionNVX loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyCuFunctionNVX)PortVulkanProcAddress("vkDestroyCuFunctionNVX");
    loaded(device, function, pAllocator);
}
void VKAPI_CALL vkCmdCuLaunchKernelNVX(VkCommandBuffer commandBuffer, const VkCuLaunchInfoNVX* pLaunchInfo)
{
    static PFN_vkCmdCuLaunchKernelNVX loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCuLaunchKernelNVX)PortVulkanProcAddress("vkCmdCuLaunchKernelNVX");
    loaded(commandBuffer, pLaunchInfo);
}
uint32_t VKAPI_CALL vkGetImageViewHandleNVX(VkDevice device, const VkImageViewHandleInfoNVX* pInfo)
{
    static PFN_vkGetImageViewHandleNVX loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageViewHandleNVX)PortVulkanProcAddress("vkGetImageViewHandleNVX");
    return loaded(device, pInfo);
}
uint64_t VKAPI_CALL vkGetImageViewHandle64NVX(VkDevice device, const VkImageViewHandleInfoNVX* pInfo)
{
    static PFN_vkGetImageViewHandle64NVX loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageViewHandle64NVX)PortVulkanProcAddress("vkGetImageViewHandle64NVX");
    return loaded(device, pInfo);
}
VkResult VKAPI_CALL vkGetImageViewAddressNVX(VkDevice device, VkImageView imageView, VkImageViewAddressPropertiesNVX* pProperties)
{
    static PFN_vkGetImageViewAddressNVX loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageViewAddressNVX)PortVulkanProcAddress("vkGetImageViewAddressNVX");
    return loaded(device, imageView, pProperties);
}
uint64_t VKAPI_CALL vkGetDeviceCombinedImageSamplerIndexNVX(VkDevice device, uint64_t imageViewIndex, uint64_t samplerIndex)
{
    static PFN_vkGetDeviceCombinedImageSamplerIndexNVX loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceCombinedImageSamplerIndexNVX)PortVulkanProcAddress("vkGetDeviceCombinedImageSamplerIndexNVX");
    return loaded(device, imageViewIndex, samplerIndex);
}
void VKAPI_CALL vkCmdDrawIndirectCountAMD(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndirectCountAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndirectCountAMD)PortVulkanProcAddress("vkCmdDrawIndirectCountAMD");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
void VKAPI_CALL vkCmdDrawIndexedIndirectCountAMD(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawIndexedIndirectCountAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawIndexedIndirectCountAMD)PortVulkanProcAddress("vkCmdDrawIndexedIndirectCountAMD");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
VkResult VKAPI_CALL vkGetShaderInfoAMD(VkDevice device, VkPipeline pipeline, VkShaderStageFlagBits shaderStage, VkShaderInfoTypeAMD infoType, size_t* pInfoSize, void* pInfo)
{
    static PFN_vkGetShaderInfoAMD loaded;
    if (!loaded)
        loaded = (PFN_vkGetShaderInfoAMD)PortVulkanProcAddress("vkGetShaderInfoAMD");
    return loaded(device, pipeline, shaderStage, infoType, pInfoSize, pInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceExternalImageFormatPropertiesNV(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkExternalMemoryHandleTypeFlagsNV externalHandleType, VkExternalImageFormatPropertiesNV* pExternalImageFormatProperties)
{
    static PFN_vkGetPhysicalDeviceExternalImageFormatPropertiesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalImageFormatPropertiesNV)PortVulkanProcAddress("vkGetPhysicalDeviceExternalImageFormatPropertiesNV");
    return loaded(physicalDevice, format, type, tiling, usage, flags, externalHandleType, pExternalImageFormatProperties);
}
void VKAPI_CALL vkCmdBeginConditionalRenderingEXT(VkCommandBuffer commandBuffer, const VkConditionalRenderingBeginInfoEXT* pConditionalRenderingBegin)
{
    static PFN_vkCmdBeginConditionalRenderingEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginConditionalRenderingEXT)PortVulkanProcAddress("vkCmdBeginConditionalRenderingEXT");
    loaded(commandBuffer, pConditionalRenderingBegin);
}
void VKAPI_CALL vkCmdEndConditionalRenderingEXT(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdEndConditionalRenderingEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndConditionalRenderingEXT)PortVulkanProcAddress("vkCmdEndConditionalRenderingEXT");
    loaded(commandBuffer);
}
void VKAPI_CALL vkCmdSetViewportWScalingNV(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewportWScalingNV* pViewportWScalings)
{
    static PFN_vkCmdSetViewportWScalingNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewportWScalingNV)PortVulkanProcAddress("vkCmdSetViewportWScalingNV");
    loaded(commandBuffer, firstViewport, viewportCount, pViewportWScalings);
}
VkResult VKAPI_CALL vkReleaseDisplayEXT(VkPhysicalDevice physicalDevice, VkDisplayKHR display)
{
    static PFN_vkReleaseDisplayEXT loaded;
    if (!loaded)
        loaded = (PFN_vkReleaseDisplayEXT)PortVulkanProcAddress("vkReleaseDisplayEXT");
    return loaded(physicalDevice, display);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilities2EXT(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilities2EXT* pSurfaceCapabilities)
{
    static PFN_vkGetPhysicalDeviceSurfaceCapabilities2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2EXT)PortVulkanProcAddress("vkGetPhysicalDeviceSurfaceCapabilities2EXT");
    return loaded(physicalDevice, surface, pSurfaceCapabilities);
}
VkResult VKAPI_CALL vkDisplayPowerControlEXT(VkDevice device, VkDisplayKHR display, const VkDisplayPowerInfoEXT* pDisplayPowerInfo)
{
    static PFN_vkDisplayPowerControlEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDisplayPowerControlEXT)PortVulkanProcAddress("vkDisplayPowerControlEXT");
    return loaded(device, display, pDisplayPowerInfo);
}
VkResult VKAPI_CALL vkRegisterDeviceEventEXT(VkDevice device, const VkDeviceEventInfoEXT* pDeviceEventInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence)
{
    static PFN_vkRegisterDeviceEventEXT loaded;
    if (!loaded)
        loaded = (PFN_vkRegisterDeviceEventEXT)PortVulkanProcAddress("vkRegisterDeviceEventEXT");
    return loaded(device, pDeviceEventInfo, pAllocator, pFence);
}
VkResult VKAPI_CALL vkRegisterDisplayEventEXT(VkDevice device, VkDisplayKHR display, const VkDisplayEventInfoEXT* pDisplayEventInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence)
{
    static PFN_vkRegisterDisplayEventEXT loaded;
    if (!loaded)
        loaded = (PFN_vkRegisterDisplayEventEXT)PortVulkanProcAddress("vkRegisterDisplayEventEXT");
    return loaded(device, display, pDisplayEventInfo, pAllocator, pFence);
}
VkResult VKAPI_CALL vkGetSwapchainCounterEXT(VkDevice device, VkSwapchainKHR swapchain, VkSurfaceCounterFlagBitsEXT counter, uint64_t* pCounterValue)
{
    static PFN_vkGetSwapchainCounterEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetSwapchainCounterEXT)PortVulkanProcAddress("vkGetSwapchainCounterEXT");
    return loaded(device, swapchain, counter, pCounterValue);
}
VkResult VKAPI_CALL vkGetRefreshCycleDurationGOOGLE(VkDevice device, VkSwapchainKHR swapchain, VkRefreshCycleDurationGOOGLE* pDisplayTimingProperties)
{
    static PFN_vkGetRefreshCycleDurationGOOGLE loaded;
    if (!loaded)
        loaded = (PFN_vkGetRefreshCycleDurationGOOGLE)PortVulkanProcAddress("vkGetRefreshCycleDurationGOOGLE");
    return loaded(device, swapchain, pDisplayTimingProperties);
}
VkResult VKAPI_CALL vkGetPastPresentationTimingGOOGLE(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pPresentationTimingCount, VkPastPresentationTimingGOOGLE* pPresentationTimings)
{
    static PFN_vkGetPastPresentationTimingGOOGLE loaded;
    if (!loaded)
        loaded = (PFN_vkGetPastPresentationTimingGOOGLE)PortVulkanProcAddress("vkGetPastPresentationTimingGOOGLE");
    return loaded(device, swapchain, pPresentationTimingCount, pPresentationTimings);
}
void VKAPI_CALL vkCmdSetDiscardRectangleEXT(VkCommandBuffer commandBuffer, uint32_t firstDiscardRectangle, uint32_t discardRectangleCount, const VkRect2D* pDiscardRectangles)
{
    static PFN_vkCmdSetDiscardRectangleEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDiscardRectangleEXT)PortVulkanProcAddress("vkCmdSetDiscardRectangleEXT");
    loaded(commandBuffer, firstDiscardRectangle, discardRectangleCount, pDiscardRectangles);
}
void VKAPI_CALL vkCmdSetDiscardRectangleEnableEXT(VkCommandBuffer commandBuffer, VkBool32 discardRectangleEnable)
{
    static PFN_vkCmdSetDiscardRectangleEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDiscardRectangleEnableEXT)PortVulkanProcAddress("vkCmdSetDiscardRectangleEnableEXT");
    loaded(commandBuffer, discardRectangleEnable);
}
void VKAPI_CALL vkCmdSetDiscardRectangleModeEXT(VkCommandBuffer commandBuffer, VkDiscardRectangleModeEXT discardRectangleMode)
{
    static PFN_vkCmdSetDiscardRectangleModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDiscardRectangleModeEXT)PortVulkanProcAddress("vkCmdSetDiscardRectangleModeEXT");
    loaded(commandBuffer, discardRectangleMode);
}
void VKAPI_CALL vkSetHdrMetadataEXT(VkDevice device, uint32_t swapchainCount, const VkSwapchainKHR* pSwapchains, const VkHdrMetadataEXT* pMetadata)
{
    static PFN_vkSetHdrMetadataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSetHdrMetadataEXT)PortVulkanProcAddress("vkSetHdrMetadataEXT");
    loaded(device, swapchainCount, pSwapchains, pMetadata);
}
VkResult VKAPI_CALL vkSetDebugUtilsObjectNameEXT(VkDevice device, const VkDebugUtilsObjectNameInfoEXT* pNameInfo)
{
    static PFN_vkSetDebugUtilsObjectNameEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSetDebugUtilsObjectNameEXT)PortVulkanProcAddress("vkSetDebugUtilsObjectNameEXT");
    return loaded(device, pNameInfo);
}
VkResult VKAPI_CALL vkSetDebugUtilsObjectTagEXT(VkDevice device, const VkDebugUtilsObjectTagInfoEXT* pTagInfo)
{
    static PFN_vkSetDebugUtilsObjectTagEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSetDebugUtilsObjectTagEXT)PortVulkanProcAddress("vkSetDebugUtilsObjectTagEXT");
    return loaded(device, pTagInfo);
}
void VKAPI_CALL vkQueueBeginDebugUtilsLabelEXT(VkQueue queue, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    static PFN_vkQueueBeginDebugUtilsLabelEXT loaded;
    if (!loaded)
        loaded = (PFN_vkQueueBeginDebugUtilsLabelEXT)PortVulkanProcAddress("vkQueueBeginDebugUtilsLabelEXT");
    loaded(queue, pLabelInfo);
}
void VKAPI_CALL vkQueueEndDebugUtilsLabelEXT(VkQueue queue)
{
    static PFN_vkQueueEndDebugUtilsLabelEXT loaded;
    if (!loaded)
        loaded = (PFN_vkQueueEndDebugUtilsLabelEXT)PortVulkanProcAddress("vkQueueEndDebugUtilsLabelEXT");
    loaded(queue);
}
void VKAPI_CALL vkQueueInsertDebugUtilsLabelEXT(VkQueue queue, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    static PFN_vkQueueInsertDebugUtilsLabelEXT loaded;
    if (!loaded)
        loaded = (PFN_vkQueueInsertDebugUtilsLabelEXT)PortVulkanProcAddress("vkQueueInsertDebugUtilsLabelEXT");
    loaded(queue, pLabelInfo);
}
void VKAPI_CALL vkCmdBeginDebugUtilsLabelEXT(VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    static PFN_vkCmdBeginDebugUtilsLabelEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginDebugUtilsLabelEXT)PortVulkanProcAddress("vkCmdBeginDebugUtilsLabelEXT");
    loaded(commandBuffer, pLabelInfo);
}
void VKAPI_CALL vkCmdEndDebugUtilsLabelEXT(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdEndDebugUtilsLabelEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndDebugUtilsLabelEXT)PortVulkanProcAddress("vkCmdEndDebugUtilsLabelEXT");
    loaded(commandBuffer);
}
void VKAPI_CALL vkCmdInsertDebugUtilsLabelEXT(VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT* pLabelInfo)
{
    static PFN_vkCmdInsertDebugUtilsLabelEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdInsertDebugUtilsLabelEXT)PortVulkanProcAddress("vkCmdInsertDebugUtilsLabelEXT");
    loaded(commandBuffer, pLabelInfo);
}
VkResult VKAPI_CALL vkCreateDebugUtilsMessengerEXT(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugUtilsMessengerEXT* pMessenger)
{
    static PFN_vkCreateDebugUtilsMessengerEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDebugUtilsMessengerEXT)PortVulkanProcAddress("vkCreateDebugUtilsMessengerEXT");
    return loaded(instance, pCreateInfo, pAllocator, pMessenger);
}
void VKAPI_CALL vkDestroyDebugUtilsMessengerEXT(VkInstance instance, VkDebugUtilsMessengerEXT messenger, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDebugUtilsMessengerEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDebugUtilsMessengerEXT)PortVulkanProcAddress("vkDestroyDebugUtilsMessengerEXT");
    loaded(instance, messenger, pAllocator);
}
void VKAPI_CALL vkSubmitDebugUtilsMessageEXT(VkInstance instance, VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity, VkDebugUtilsMessageTypeFlagsEXT messageTypes, const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData)
{
    static PFN_vkSubmitDebugUtilsMessageEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSubmitDebugUtilsMessageEXT)PortVulkanProcAddress("vkSubmitDebugUtilsMessageEXT");
    loaded(instance, messageSeverity, messageTypes, pCallbackData);
}
VkResult VKAPI_CALL vkCreateGpaSessionAMD(VkDevice device, const VkGpaSessionCreateInfoAMD* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkGpaSessionAMD* pGpaSession)
{
    static PFN_vkCreateGpaSessionAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCreateGpaSessionAMD)PortVulkanProcAddress("vkCreateGpaSessionAMD");
    return loaded(device, pCreateInfo, pAllocator, pGpaSession);
}
void VKAPI_CALL vkDestroyGpaSessionAMD(VkDevice device, VkGpaSessionAMD gpaSession, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyGpaSessionAMD loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyGpaSessionAMD)PortVulkanProcAddress("vkDestroyGpaSessionAMD");
    loaded(device, gpaSession, pAllocator);
}
VkResult VKAPI_CALL vkSetGpaDeviceClockModeAMD(VkDevice device, VkGpaDeviceClockModeInfoAMD* pInfo)
{
    static PFN_vkSetGpaDeviceClockModeAMD loaded;
    if (!loaded)
        loaded = (PFN_vkSetGpaDeviceClockModeAMD)PortVulkanProcAddress("vkSetGpaDeviceClockModeAMD");
    return loaded(device, pInfo);
}
VkResult VKAPI_CALL vkGetGpaDeviceClockInfoAMD(VkDevice device, VkGpaDeviceGetClockInfoAMD* pInfo)
{
    static PFN_vkGetGpaDeviceClockInfoAMD loaded;
    if (!loaded)
        loaded = (PFN_vkGetGpaDeviceClockInfoAMD)PortVulkanProcAddress("vkGetGpaDeviceClockInfoAMD");
    return loaded(device, pInfo);
}
VkResult VKAPI_CALL vkCmdBeginGpaSessionAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession)
{
    static PFN_vkCmdBeginGpaSessionAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginGpaSessionAMD)PortVulkanProcAddress("vkCmdBeginGpaSessionAMD");
    return loaded(commandBuffer, gpaSession);
}
VkResult VKAPI_CALL vkCmdEndGpaSessionAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession)
{
    static PFN_vkCmdEndGpaSessionAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndGpaSessionAMD)PortVulkanProcAddress("vkCmdEndGpaSessionAMD");
    return loaded(commandBuffer, gpaSession);
}
VkResult VKAPI_CALL vkCmdBeginGpaSampleAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession, const VkGpaSampleBeginInfoAMD* pGpaSampleBeginInfo, uint32_t* pSampleID)
{
    static PFN_vkCmdBeginGpaSampleAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginGpaSampleAMD)PortVulkanProcAddress("vkCmdBeginGpaSampleAMD");
    return loaded(commandBuffer, gpaSession, pGpaSampleBeginInfo, pSampleID);
}
void VKAPI_CALL vkCmdEndGpaSampleAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession, uint32_t sampleID)
{
    static PFN_vkCmdEndGpaSampleAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndGpaSampleAMD)PortVulkanProcAddress("vkCmdEndGpaSampleAMD");
    loaded(commandBuffer, gpaSession, sampleID);
}
VkResult VKAPI_CALL vkGetGpaSessionStatusAMD(VkDevice device, VkGpaSessionAMD gpaSession)
{
    static PFN_vkGetGpaSessionStatusAMD loaded;
    if (!loaded)
        loaded = (PFN_vkGetGpaSessionStatusAMD)PortVulkanProcAddress("vkGetGpaSessionStatusAMD");
    return loaded(device, gpaSession);
}
VkResult VKAPI_CALL vkGetGpaSessionResultsAMD(VkDevice device, VkGpaSessionAMD gpaSession, uint32_t sampleID, size_t* pSizeInBytes, void* pData)
{
    static PFN_vkGetGpaSessionResultsAMD loaded;
    if (!loaded)
        loaded = (PFN_vkGetGpaSessionResultsAMD)PortVulkanProcAddress("vkGetGpaSessionResultsAMD");
    return loaded(device, gpaSession, sampleID, pSizeInBytes, pData);
}
VkResult VKAPI_CALL vkResetGpaSessionAMD(VkDevice device, VkGpaSessionAMD gpaSession)
{
    static PFN_vkResetGpaSessionAMD loaded;
    if (!loaded)
        loaded = (PFN_vkResetGpaSessionAMD)PortVulkanProcAddress("vkResetGpaSessionAMD");
    return loaded(device, gpaSession);
}
void VKAPI_CALL vkCmdCopyGpaSessionResultsAMD(VkCommandBuffer commandBuffer, VkGpaSessionAMD gpaSession)
{
    static PFN_vkCmdCopyGpaSessionResultsAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyGpaSessionResultsAMD)PortVulkanProcAddress("vkCmdCopyGpaSessionResultsAMD");
    loaded(commandBuffer, gpaSession);
}
VkResult VKAPI_CALL vkWriteSamplerDescriptorsEXT(VkDevice device, uint32_t samplerCount, const VkSamplerCreateInfo* pSamplers, const VkHostAddressRangeEXT* pDescriptors)
{
    static PFN_vkWriteSamplerDescriptorsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkWriteSamplerDescriptorsEXT)PortVulkanProcAddress("vkWriteSamplerDescriptorsEXT");
    return loaded(device, samplerCount, pSamplers, pDescriptors);
}
VkResult VKAPI_CALL vkWriteResourceDescriptorsEXT(VkDevice device, uint32_t resourceCount, const VkResourceDescriptorInfoEXT* pResources, const VkHostAddressRangeEXT* pDescriptors)
{
    static PFN_vkWriteResourceDescriptorsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkWriteResourceDescriptorsEXT)PortVulkanProcAddress("vkWriteResourceDescriptorsEXT");
    return loaded(device, resourceCount, pResources, pDescriptors);
}
void VKAPI_CALL vkCmdBindSamplerHeapEXT(VkCommandBuffer commandBuffer, const VkBindHeapInfoEXT* pBindInfo)
{
    static PFN_vkCmdBindSamplerHeapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindSamplerHeapEXT)PortVulkanProcAddress("vkCmdBindSamplerHeapEXT");
    loaded(commandBuffer, pBindInfo);
}
void VKAPI_CALL vkCmdBindResourceHeapEXT(VkCommandBuffer commandBuffer, const VkBindHeapInfoEXT* pBindInfo)
{
    static PFN_vkCmdBindResourceHeapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindResourceHeapEXT)PortVulkanProcAddress("vkCmdBindResourceHeapEXT");
    loaded(commandBuffer, pBindInfo);
}
void VKAPI_CALL vkCmdPushDataEXT(VkCommandBuffer commandBuffer, const VkPushDataInfoEXT* pPushDataInfo)
{
    static PFN_vkCmdPushDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPushDataEXT)PortVulkanProcAddress("vkCmdPushDataEXT");
    loaded(commandBuffer, pPushDataInfo);
}
VkResult VKAPI_CALL vkGetImageOpaqueCaptureDataEXT(VkDevice device, uint32_t imageCount, const VkImage* pImages, VkHostAddressRangeEXT* pDatas)
{
    static PFN_vkGetImageOpaqueCaptureDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageOpaqueCaptureDataEXT)PortVulkanProcAddress("vkGetImageOpaqueCaptureDataEXT");
    return loaded(device, imageCount, pImages, pDatas);
}
VkDeviceSize VKAPI_CALL vkGetPhysicalDeviceDescriptorSizeEXT(VkPhysicalDevice physicalDevice, VkDescriptorType descriptorType)
{
    static PFN_vkGetPhysicalDeviceDescriptorSizeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceDescriptorSizeEXT)PortVulkanProcAddress("vkGetPhysicalDeviceDescriptorSizeEXT");
    return loaded(physicalDevice, descriptorType);
}
VkResult VKAPI_CALL vkRegisterCustomBorderColorEXT(VkDevice device, const VkSamplerCustomBorderColorCreateInfoEXT* pBorderColor, VkBool32 requestIndex, uint32_t* pIndex)
{
    static PFN_vkRegisterCustomBorderColorEXT loaded;
    if (!loaded)
        loaded = (PFN_vkRegisterCustomBorderColorEXT)PortVulkanProcAddress("vkRegisterCustomBorderColorEXT");
    return loaded(device, pBorderColor, requestIndex, pIndex);
}
void VKAPI_CALL vkUnregisterCustomBorderColorEXT(VkDevice device, uint32_t index)
{
    static PFN_vkUnregisterCustomBorderColorEXT loaded;
    if (!loaded)
        loaded = (PFN_vkUnregisterCustomBorderColorEXT)PortVulkanProcAddress("vkUnregisterCustomBorderColorEXT");
    loaded(device, index);
}
VkResult VKAPI_CALL vkGetTensorOpaqueCaptureDataARM(VkDevice device, uint32_t tensorCount, const VkTensorARM* pTensors, VkHostAddressRangeEXT* pDatas)
{
    static PFN_vkGetTensorOpaqueCaptureDataARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetTensorOpaqueCaptureDataARM)PortVulkanProcAddress("vkGetTensorOpaqueCaptureDataARM");
    return loaded(device, tensorCount, pTensors, pDatas);
}
void VKAPI_CALL vkCmdSetSampleLocationsEXT(VkCommandBuffer commandBuffer, const VkSampleLocationsInfoEXT* pSampleLocationsInfo)
{
    static PFN_vkCmdSetSampleLocationsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetSampleLocationsEXT)PortVulkanProcAddress("vkCmdSetSampleLocationsEXT");
    loaded(commandBuffer, pSampleLocationsInfo);
}
void VKAPI_CALL vkGetPhysicalDeviceMultisamplePropertiesEXT(VkPhysicalDevice physicalDevice, VkSampleCountFlagBits samples, VkMultisamplePropertiesEXT* pMultisampleProperties)
{
    static PFN_vkGetPhysicalDeviceMultisamplePropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceMultisamplePropertiesEXT)PortVulkanProcAddress("vkGetPhysicalDeviceMultisamplePropertiesEXT");
    loaded(physicalDevice, samples, pMultisampleProperties);
}
VkResult VKAPI_CALL vkGetImageDrmFormatModifierPropertiesEXT(VkDevice device, VkImage image, VkImageDrmFormatModifierPropertiesEXT* pProperties)
{
    static PFN_vkGetImageDrmFormatModifierPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageDrmFormatModifierPropertiesEXT)PortVulkanProcAddress("vkGetImageDrmFormatModifierPropertiesEXT");
    return loaded(device, image, pProperties);
}
VkResult VKAPI_CALL vkCreateValidationCacheEXT(VkDevice device, const VkValidationCacheCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkValidationCacheEXT* pValidationCache)
{
    static PFN_vkCreateValidationCacheEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateValidationCacheEXT)PortVulkanProcAddress("vkCreateValidationCacheEXT");
    return loaded(device, pCreateInfo, pAllocator, pValidationCache);
}
void VKAPI_CALL vkDestroyValidationCacheEXT(VkDevice device, VkValidationCacheEXT validationCache, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyValidationCacheEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyValidationCacheEXT)PortVulkanProcAddress("vkDestroyValidationCacheEXT");
    loaded(device, validationCache, pAllocator);
}
VkResult VKAPI_CALL vkMergeValidationCachesEXT(VkDevice device, VkValidationCacheEXT dstCache, uint32_t srcCacheCount, const VkValidationCacheEXT* pSrcCaches)
{
    static PFN_vkMergeValidationCachesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkMergeValidationCachesEXT)PortVulkanProcAddress("vkMergeValidationCachesEXT");
    return loaded(device, dstCache, srcCacheCount, pSrcCaches);
}
VkResult VKAPI_CALL vkGetValidationCacheDataEXT(VkDevice device, VkValidationCacheEXT validationCache, size_t* pDataSize, void* pData)
{
    static PFN_vkGetValidationCacheDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetValidationCacheDataEXT)PortVulkanProcAddress("vkGetValidationCacheDataEXT");
    return loaded(device, validationCache, pDataSize, pData);
}
void VKAPI_CALL vkCmdBindShadingRateImageNV(VkCommandBuffer commandBuffer, VkImageView imageView, VkImageLayout imageLayout)
{
    static PFN_vkCmdBindShadingRateImageNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindShadingRateImageNV)PortVulkanProcAddress("vkCmdBindShadingRateImageNV");
    loaded(commandBuffer, imageView, imageLayout);
}
void VKAPI_CALL vkCmdSetViewportShadingRatePaletteNV(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkShadingRatePaletteNV* pShadingRatePalettes)
{
    static PFN_vkCmdSetViewportShadingRatePaletteNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewportShadingRatePaletteNV)PortVulkanProcAddress("vkCmdSetViewportShadingRatePaletteNV");
    loaded(commandBuffer, firstViewport, viewportCount, pShadingRatePalettes);
}
void VKAPI_CALL vkCmdSetCoarseSampleOrderNV(VkCommandBuffer commandBuffer, VkCoarseSampleOrderTypeNV sampleOrderType, uint32_t customSampleOrderCount, const VkCoarseSampleOrderCustomNV* pCustomSampleOrders)
{
    static PFN_vkCmdSetCoarseSampleOrderNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoarseSampleOrderNV)PortVulkanProcAddress("vkCmdSetCoarseSampleOrderNV");
    loaded(commandBuffer, sampleOrderType, customSampleOrderCount, pCustomSampleOrders);
}
VkResult VKAPI_CALL vkCreateAccelerationStructureNV(VkDevice device, const VkAccelerationStructureCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkAccelerationStructureNV* pAccelerationStructure)
{
    static PFN_vkCreateAccelerationStructureNV loaded;
    if (!loaded)
        loaded = (PFN_vkCreateAccelerationStructureNV)PortVulkanProcAddress("vkCreateAccelerationStructureNV");
    return loaded(device, pCreateInfo, pAllocator, pAccelerationStructure);
}
void VKAPI_CALL vkDestroyAccelerationStructureNV(VkDevice device, VkAccelerationStructureNV accelerationStructure, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyAccelerationStructureNV loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyAccelerationStructureNV)PortVulkanProcAddress("vkDestroyAccelerationStructureNV");
    loaded(device, accelerationStructure, pAllocator);
}
void VKAPI_CALL vkGetAccelerationStructureMemoryRequirementsNV(VkDevice device, const VkAccelerationStructureMemoryRequirementsInfoNV* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetAccelerationStructureMemoryRequirementsNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetAccelerationStructureMemoryRequirementsNV)PortVulkanProcAddress("vkGetAccelerationStructureMemoryRequirementsNV");
    loaded(device, pInfo, pMemoryRequirements);
}
VkResult VKAPI_CALL vkBindAccelerationStructureMemoryNV(VkDevice device, uint32_t bindInfoCount, const VkBindAccelerationStructureMemoryInfoNV* pBindInfos)
{
    static PFN_vkBindAccelerationStructureMemoryNV loaded;
    if (!loaded)
        loaded = (PFN_vkBindAccelerationStructureMemoryNV)PortVulkanProcAddress("vkBindAccelerationStructureMemoryNV");
    return loaded(device, bindInfoCount, pBindInfos);
}
void VKAPI_CALL vkCmdBuildAccelerationStructureNV(VkCommandBuffer commandBuffer, const VkAccelerationStructureInfoNV* pInfo, VkBuffer instanceData, VkDeviceSize instanceOffset, VkBool32 update, VkAccelerationStructureNV dst, VkAccelerationStructureNV src, VkBuffer scratch, VkDeviceSize scratchOffset)
{
    static PFN_vkCmdBuildAccelerationStructureNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBuildAccelerationStructureNV)PortVulkanProcAddress("vkCmdBuildAccelerationStructureNV");
    loaded(commandBuffer, pInfo, instanceData, instanceOffset, update, dst, src, scratch, scratchOffset);
}
void VKAPI_CALL vkCmdCopyAccelerationStructureNV(VkCommandBuffer commandBuffer, VkAccelerationStructureNV dst, VkAccelerationStructureNV src, VkCopyAccelerationStructureModeKHR mode)
{
    static PFN_vkCmdCopyAccelerationStructureNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyAccelerationStructureNV)PortVulkanProcAddress("vkCmdCopyAccelerationStructureNV");
    loaded(commandBuffer, dst, src, mode);
}
void VKAPI_CALL vkCmdTraceRaysNV(VkCommandBuffer commandBuffer, VkBuffer raygenShaderBindingTableBuffer, VkDeviceSize raygenShaderBindingOffset, VkBuffer missShaderBindingTableBuffer, VkDeviceSize missShaderBindingOffset, VkDeviceSize missShaderBindingStride, VkBuffer hitShaderBindingTableBuffer, VkDeviceSize hitShaderBindingOffset, VkDeviceSize hitShaderBindingStride, VkBuffer callableShaderBindingTableBuffer, VkDeviceSize callableShaderBindingOffset, VkDeviceSize callableShaderBindingStride, uint32_t width, uint32_t height, uint32_t depth)
{
    static PFN_vkCmdTraceRaysNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdTraceRaysNV)PortVulkanProcAddress("vkCmdTraceRaysNV");
    loaded(commandBuffer, raygenShaderBindingTableBuffer, raygenShaderBindingOffset, missShaderBindingTableBuffer, missShaderBindingOffset, missShaderBindingStride, hitShaderBindingTableBuffer, hitShaderBindingOffset, hitShaderBindingStride, callableShaderBindingTableBuffer, callableShaderBindingOffset, callableShaderBindingStride, width, height, depth);
}
VkResult VKAPI_CALL vkCreateRayTracingPipelinesNV(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkRayTracingPipelineCreateInfoNV* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    static PFN_vkCreateRayTracingPipelinesNV loaded;
    if (!loaded)
        loaded = (PFN_vkCreateRayTracingPipelinesNV)PortVulkanProcAddress("vkCreateRayTracingPipelinesNV");
    return loaded(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}
VkResult VKAPI_CALL vkGetRayTracingShaderGroupHandlesKHR(VkDevice device, VkPipeline pipeline, uint32_t firstGroup, uint32_t groupCount, size_t dataSize, void* pData)
{
    static PFN_vkGetRayTracingShaderGroupHandlesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetRayTracingShaderGroupHandlesKHR)PortVulkanProcAddress("vkGetRayTracingShaderGroupHandlesKHR");
    return loaded(device, pipeline, firstGroup, groupCount, dataSize, pData);
}
VkResult VKAPI_CALL vkGetRayTracingShaderGroupHandlesNV(VkDevice device, VkPipeline pipeline, uint32_t firstGroup, uint32_t groupCount, size_t dataSize, void* pData)
{
    static PFN_vkGetRayTracingShaderGroupHandlesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetRayTracingShaderGroupHandlesNV)PortVulkanProcAddress("vkGetRayTracingShaderGroupHandlesNV");
    return loaded(device, pipeline, firstGroup, groupCount, dataSize, pData);
}
VkResult VKAPI_CALL vkGetAccelerationStructureHandleNV(VkDevice device, VkAccelerationStructureNV accelerationStructure, size_t dataSize, void* pData)
{
    static PFN_vkGetAccelerationStructureHandleNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetAccelerationStructureHandleNV)PortVulkanProcAddress("vkGetAccelerationStructureHandleNV");
    return loaded(device, accelerationStructure, dataSize, pData);
}
void VKAPI_CALL vkCmdWriteAccelerationStructuresPropertiesNV(VkCommandBuffer commandBuffer, uint32_t accelerationStructureCount, const VkAccelerationStructureNV* pAccelerationStructures, VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery)
{
    static PFN_vkCmdWriteAccelerationStructuresPropertiesNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteAccelerationStructuresPropertiesNV)PortVulkanProcAddress("vkCmdWriteAccelerationStructuresPropertiesNV");
    loaded(commandBuffer, accelerationStructureCount, pAccelerationStructures, queryType, queryPool, firstQuery);
}
VkResult VKAPI_CALL vkCompileDeferredNV(VkDevice device, VkPipeline pipeline, uint32_t shader)
{
    static PFN_vkCompileDeferredNV loaded;
    if (!loaded)
        loaded = (PFN_vkCompileDeferredNV)PortVulkanProcAddress("vkCompileDeferredNV");
    return loaded(device, pipeline, shader);
}
VkResult VKAPI_CALL vkGetMemoryHostPointerPropertiesEXT(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, const void* pHostPointer, VkMemoryHostPointerPropertiesEXT* pMemoryHostPointerProperties)
{
    static PFN_vkGetMemoryHostPointerPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryHostPointerPropertiesEXT)PortVulkanProcAddress("vkGetMemoryHostPointerPropertiesEXT");
    return loaded(device, handleType, pHostPointer, pMemoryHostPointerProperties);
}
void VKAPI_CALL vkCmdWriteBufferMarkerAMD(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkBuffer dstBuffer, VkDeviceSize dstOffset, uint32_t marker)
{
    static PFN_vkCmdWriteBufferMarkerAMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteBufferMarkerAMD)PortVulkanProcAddress("vkCmdWriteBufferMarkerAMD");
    loaded(commandBuffer, pipelineStage, dstBuffer, dstOffset, marker);
}
void VKAPI_CALL vkCmdWriteBufferMarker2AMD(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkBuffer dstBuffer, VkDeviceSize dstOffset, uint32_t marker)
{
    static PFN_vkCmdWriteBufferMarker2AMD loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteBufferMarker2AMD)PortVulkanProcAddress("vkCmdWriteBufferMarker2AMD");
    loaded(commandBuffer, stage, dstBuffer, dstOffset, marker);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceCalibrateableTimeDomainsEXT(VkPhysicalDevice physicalDevice, uint32_t* pTimeDomainCount, VkTimeDomainKHR* pTimeDomains)
{
    static PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT)PortVulkanProcAddress("vkGetPhysicalDeviceCalibrateableTimeDomainsEXT");
    return loaded(physicalDevice, pTimeDomainCount, pTimeDomains);
}
VkResult VKAPI_CALL vkGetCalibratedTimestampsEXT(VkDevice device, uint32_t timestampCount, const VkCalibratedTimestampInfoKHR* pTimestampInfos, uint64_t* pTimestamps, uint64_t* pMaxDeviation)
{
    static PFN_vkGetCalibratedTimestampsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetCalibratedTimestampsEXT)PortVulkanProcAddress("vkGetCalibratedTimestampsEXT");
    return loaded(device, timestampCount, pTimestampInfos, pTimestamps, pMaxDeviation);
}
void VKAPI_CALL vkCmdDrawMeshTasksNV(VkCommandBuffer commandBuffer, uint32_t taskCount, uint32_t firstTask)
{
    static PFN_vkCmdDrawMeshTasksNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksNV)PortVulkanProcAddress("vkCmdDrawMeshTasksNV");
    loaded(commandBuffer, taskCount, firstTask);
}
void VKAPI_CALL vkCmdDrawMeshTasksIndirectNV(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    static PFN_vkCmdDrawMeshTasksIndirectNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksIndirectNV)PortVulkanProcAddress("vkCmdDrawMeshTasksIndirectNV");
    loaded(commandBuffer, buffer, offset, drawCount, stride);
}
void VKAPI_CALL vkCmdDrawMeshTasksIndirectCountNV(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawMeshTasksIndirectCountNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksIndirectCountNV)PortVulkanProcAddress("vkCmdDrawMeshTasksIndirectCountNV");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
void VKAPI_CALL vkCmdSetExclusiveScissorEnableNV(VkCommandBuffer commandBuffer, uint32_t firstExclusiveScissor, uint32_t exclusiveScissorCount, const VkBool32* pExclusiveScissorEnables)
{
    static PFN_vkCmdSetExclusiveScissorEnableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetExclusiveScissorEnableNV)PortVulkanProcAddress("vkCmdSetExclusiveScissorEnableNV");
    loaded(commandBuffer, firstExclusiveScissor, exclusiveScissorCount, pExclusiveScissorEnables);
}
void VKAPI_CALL vkCmdSetExclusiveScissorNV(VkCommandBuffer commandBuffer, uint32_t firstExclusiveScissor, uint32_t exclusiveScissorCount, const VkRect2D* pExclusiveScissors)
{
    static PFN_vkCmdSetExclusiveScissorNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetExclusiveScissorNV)PortVulkanProcAddress("vkCmdSetExclusiveScissorNV");
    loaded(commandBuffer, firstExclusiveScissor, exclusiveScissorCount, pExclusiveScissors);
}
void VKAPI_CALL vkCmdSetCheckpointNV(VkCommandBuffer commandBuffer, const void* pCheckpointMarker)
{
    static PFN_vkCmdSetCheckpointNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCheckpointNV)PortVulkanProcAddress("vkCmdSetCheckpointNV");
    loaded(commandBuffer, pCheckpointMarker);
}
void VKAPI_CALL vkGetQueueCheckpointDataNV(VkQueue queue, uint32_t* pCheckpointDataCount, VkCheckpointDataNV* pCheckpointData)
{
    static PFN_vkGetQueueCheckpointDataNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetQueueCheckpointDataNV)PortVulkanProcAddress("vkGetQueueCheckpointDataNV");
    loaded(queue, pCheckpointDataCount, pCheckpointData);
}
void VKAPI_CALL vkGetQueueCheckpointData2NV(VkQueue queue, uint32_t* pCheckpointDataCount, VkCheckpointData2NV* pCheckpointData)
{
    static PFN_vkGetQueueCheckpointData2NV loaded;
    if (!loaded)
        loaded = (PFN_vkGetQueueCheckpointData2NV)PortVulkanProcAddress("vkGetQueueCheckpointData2NV");
    loaded(queue, pCheckpointDataCount, pCheckpointData);
}
VkResult VKAPI_CALL vkSetSwapchainPresentTimingQueueSizeEXT(VkDevice device, VkSwapchainKHR swapchain, uint32_t size)
{
    static PFN_vkSetSwapchainPresentTimingQueueSizeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSetSwapchainPresentTimingQueueSizeEXT)PortVulkanProcAddress("vkSetSwapchainPresentTimingQueueSizeEXT");
    return loaded(device, swapchain, size);
}
VkResult VKAPI_CALL vkGetSwapchainTimingPropertiesEXT(VkDevice device, VkSwapchainKHR swapchain, VkSwapchainTimingPropertiesEXT* pSwapchainTimingProperties, uint64_t* pSwapchainTimingPropertiesCounter)
{
    static PFN_vkGetSwapchainTimingPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetSwapchainTimingPropertiesEXT)PortVulkanProcAddress("vkGetSwapchainTimingPropertiesEXT");
    return loaded(device, swapchain, pSwapchainTimingProperties, pSwapchainTimingPropertiesCounter);
}
VkResult VKAPI_CALL vkGetSwapchainTimeDomainPropertiesEXT(VkDevice device, VkSwapchainKHR swapchain, VkSwapchainTimeDomainPropertiesEXT* pSwapchainTimeDomainProperties, uint64_t* pTimeDomainsCounter)
{
    static PFN_vkGetSwapchainTimeDomainPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetSwapchainTimeDomainPropertiesEXT)PortVulkanProcAddress("vkGetSwapchainTimeDomainPropertiesEXT");
    return loaded(device, swapchain, pSwapchainTimeDomainProperties, pTimeDomainsCounter);
}
VkResult VKAPI_CALL vkGetPastPresentationTimingEXT(VkDevice device, const VkPastPresentationTimingInfoEXT* pPastPresentationTimingInfo, VkPastPresentationTimingPropertiesEXT* pPastPresentationTimingProperties)
{
    static PFN_vkGetPastPresentationTimingEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPastPresentationTimingEXT)PortVulkanProcAddress("vkGetPastPresentationTimingEXT");
    return loaded(device, pPastPresentationTimingInfo, pPastPresentationTimingProperties);
}
VkResult VKAPI_CALL vkInitializePerformanceApiINTEL(VkDevice device, const VkInitializePerformanceApiInfoINTEL* pInitializeInfo)
{
    static PFN_vkInitializePerformanceApiINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkInitializePerformanceApiINTEL)PortVulkanProcAddress("vkInitializePerformanceApiINTEL");
    return loaded(device, pInitializeInfo);
}
void VKAPI_CALL vkUninitializePerformanceApiINTEL(VkDevice device)
{
    static PFN_vkUninitializePerformanceApiINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkUninitializePerformanceApiINTEL)PortVulkanProcAddress("vkUninitializePerformanceApiINTEL");
    loaded(device);
}
VkResult VKAPI_CALL vkCmdSetPerformanceMarkerINTEL(VkCommandBuffer commandBuffer, const VkPerformanceMarkerInfoINTEL* pMarkerInfo)
{
    static PFN_vkCmdSetPerformanceMarkerINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPerformanceMarkerINTEL)PortVulkanProcAddress("vkCmdSetPerformanceMarkerINTEL");
    return loaded(commandBuffer, pMarkerInfo);
}
VkResult VKAPI_CALL vkCmdSetPerformanceStreamMarkerINTEL(VkCommandBuffer commandBuffer, const VkPerformanceStreamMarkerInfoINTEL* pMarkerInfo)
{
    static PFN_vkCmdSetPerformanceStreamMarkerINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPerformanceStreamMarkerINTEL)PortVulkanProcAddress("vkCmdSetPerformanceStreamMarkerINTEL");
    return loaded(commandBuffer, pMarkerInfo);
}
VkResult VKAPI_CALL vkCmdSetPerformanceOverrideINTEL(VkCommandBuffer commandBuffer, const VkPerformanceOverrideInfoINTEL* pOverrideInfo)
{
    static PFN_vkCmdSetPerformanceOverrideINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPerformanceOverrideINTEL)PortVulkanProcAddress("vkCmdSetPerformanceOverrideINTEL");
    return loaded(commandBuffer, pOverrideInfo);
}
VkResult VKAPI_CALL vkAcquirePerformanceConfigurationINTEL(VkDevice device, const VkPerformanceConfigurationAcquireInfoINTEL* pAcquireInfo, VkPerformanceConfigurationINTEL* pConfiguration)
{
    static PFN_vkAcquirePerformanceConfigurationINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkAcquirePerformanceConfigurationINTEL)PortVulkanProcAddress("vkAcquirePerformanceConfigurationINTEL");
    return loaded(device, pAcquireInfo, pConfiguration);
}
VkResult VKAPI_CALL vkReleasePerformanceConfigurationINTEL(VkDevice device, VkPerformanceConfigurationINTEL configuration)
{
    static PFN_vkReleasePerformanceConfigurationINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkReleasePerformanceConfigurationINTEL)PortVulkanProcAddress("vkReleasePerformanceConfigurationINTEL");
    return loaded(device, configuration);
}
VkResult VKAPI_CALL vkQueueSetPerformanceConfigurationINTEL(VkQueue queue, VkPerformanceConfigurationINTEL configuration)
{
    static PFN_vkQueueSetPerformanceConfigurationINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkQueueSetPerformanceConfigurationINTEL)PortVulkanProcAddress("vkQueueSetPerformanceConfigurationINTEL");
    return loaded(queue, configuration);
}
VkResult VKAPI_CALL vkGetPerformanceParameterINTEL(VkDevice device, VkPerformanceParameterTypeINTEL parameter, VkPerformanceValueINTEL* pValue)
{
    static PFN_vkGetPerformanceParameterINTEL loaded;
    if (!loaded)
        loaded = (PFN_vkGetPerformanceParameterINTEL)PortVulkanProcAddress("vkGetPerformanceParameterINTEL");
    return loaded(device, parameter, pValue);
}
void VKAPI_CALL vkSetLocalDimmingAMD(VkDevice device, VkSwapchainKHR swapChain, VkBool32 localDimmingEnable)
{
    static PFN_vkSetLocalDimmingAMD loaded;
    if (!loaded)
        loaded = (PFN_vkSetLocalDimmingAMD)PortVulkanProcAddress("vkSetLocalDimmingAMD");
    loaded(device, swapChain, localDimmingEnable);
}
VkDeviceAddress VKAPI_CALL vkGetBufferDeviceAddressEXT(VkDevice device, const VkBufferDeviceAddressInfo* pInfo)
{
    static PFN_vkGetBufferDeviceAddressEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferDeviceAddressEXT)PortVulkanProcAddress("vkGetBufferDeviceAddressEXT");
    return loaded(device, pInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceToolPropertiesEXT(VkPhysicalDevice physicalDevice, uint32_t* pToolCount, VkPhysicalDeviceToolProperties* pToolProperties)
{
    static PFN_vkGetPhysicalDeviceToolPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceToolPropertiesEXT)PortVulkanProcAddress("vkGetPhysicalDeviceToolPropertiesEXT");
    return loaded(physicalDevice, pToolCount, pToolProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceCooperativeMatrixPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixPropertiesNV* pProperties)
{
    static PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV)PortVulkanProcAddress("vkGetPhysicalDeviceCooperativeMatrixPropertiesNV");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV(VkPhysicalDevice physicalDevice, uint32_t* pCombinationCount, VkFramebufferMixedSamplesCombinationNV* pCombinations)
{
    static PFN_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV)PortVulkanProcAddress("vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV");
    return loaded(physicalDevice, pCombinationCount, pCombinations);
}
VkResult VKAPI_CALL vkCreateHeadlessSurfaceEXT(VkInstance instance, const VkHeadlessSurfaceCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface)
{
    static PFN_vkCreateHeadlessSurfaceEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateHeadlessSurfaceEXT)PortVulkanProcAddress("vkCreateHeadlessSurfaceEXT");
    return loaded(instance, pCreateInfo, pAllocator, pSurface);
}
void VKAPI_CALL vkCmdSetLineStippleEXT(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern)
{
    static PFN_vkCmdSetLineStippleEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLineStippleEXT)PortVulkanProcAddress("vkCmdSetLineStippleEXT");
    loaded(commandBuffer, lineStippleFactor, lineStipplePattern);
}
void VKAPI_CALL vkResetQueryPoolEXT(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount)
{
    static PFN_vkResetQueryPoolEXT loaded;
    if (!loaded)
        loaded = (PFN_vkResetQueryPoolEXT)PortVulkanProcAddress("vkResetQueryPoolEXT");
    loaded(device, queryPool, firstQuery, queryCount);
}
void VKAPI_CALL vkCmdSetCullModeEXT(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode)
{
    static PFN_vkCmdSetCullModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCullModeEXT)PortVulkanProcAddress("vkCmdSetCullModeEXT");
    loaded(commandBuffer, cullMode);
}
void VKAPI_CALL vkCmdSetFrontFaceEXT(VkCommandBuffer commandBuffer, VkFrontFace frontFace)
{
    static PFN_vkCmdSetFrontFaceEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetFrontFaceEXT)PortVulkanProcAddress("vkCmdSetFrontFaceEXT");
    loaded(commandBuffer, frontFace);
}
void VKAPI_CALL vkCmdSetPrimitiveTopologyEXT(VkCommandBuffer commandBuffer, VkPrimitiveTopology primitiveTopology)
{
    static PFN_vkCmdSetPrimitiveTopologyEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPrimitiveTopologyEXT)PortVulkanProcAddress("vkCmdSetPrimitiveTopologyEXT");
    loaded(commandBuffer, primitiveTopology);
}
void VKAPI_CALL vkCmdSetViewportWithCountEXT(VkCommandBuffer commandBuffer, uint32_t viewportCount, const VkViewport* pViewports)
{
    static PFN_vkCmdSetViewportWithCountEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewportWithCountEXT)PortVulkanProcAddress("vkCmdSetViewportWithCountEXT");
    loaded(commandBuffer, viewportCount, pViewports);
}
void VKAPI_CALL vkCmdSetScissorWithCountEXT(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D* pScissors)
{
    static PFN_vkCmdSetScissorWithCountEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetScissorWithCountEXT)PortVulkanProcAddress("vkCmdSetScissorWithCountEXT");
    loaded(commandBuffer, scissorCount, pScissors);
}
void VKAPI_CALL vkCmdBindVertexBuffers2EXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes, const VkDeviceSize* pStrides)
{
    static PFN_vkCmdBindVertexBuffers2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindVertexBuffers2EXT)PortVulkanProcAddress("vkCmdBindVertexBuffers2EXT");
    loaded(commandBuffer, firstBinding, bindingCount, pBuffers, pOffsets, pSizes, pStrides);
}
void VKAPI_CALL vkCmdSetDepthTestEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthTestEnable)
{
    static PFN_vkCmdSetDepthTestEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthTestEnableEXT)PortVulkanProcAddress("vkCmdSetDepthTestEnableEXT");
    loaded(commandBuffer, depthTestEnable);
}
void VKAPI_CALL vkCmdSetDepthWriteEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthWriteEnable)
{
    static PFN_vkCmdSetDepthWriteEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthWriteEnableEXT)PortVulkanProcAddress("vkCmdSetDepthWriteEnableEXT");
    loaded(commandBuffer, depthWriteEnable);
}
void VKAPI_CALL vkCmdSetDepthCompareOpEXT(VkCommandBuffer commandBuffer, VkCompareOp depthCompareOp)
{
    static PFN_vkCmdSetDepthCompareOpEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthCompareOpEXT)PortVulkanProcAddress("vkCmdSetDepthCompareOpEXT");
    loaded(commandBuffer, depthCompareOp);
}
void VKAPI_CALL vkCmdSetDepthBoundsTestEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable)
{
    static PFN_vkCmdSetDepthBoundsTestEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBoundsTestEnableEXT)PortVulkanProcAddress("vkCmdSetDepthBoundsTestEnableEXT");
    loaded(commandBuffer, depthBoundsTestEnable);
}
void VKAPI_CALL vkCmdSetStencilTestEnableEXT(VkCommandBuffer commandBuffer, VkBool32 stencilTestEnable)
{
    static PFN_vkCmdSetStencilTestEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilTestEnableEXT)PortVulkanProcAddress("vkCmdSetStencilTestEnableEXT");
    loaded(commandBuffer, stencilTestEnable);
}
void VKAPI_CALL vkCmdSetStencilOpEXT(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, VkStencilOp failOp, VkStencilOp passOp, VkStencilOp depthFailOp, VkCompareOp compareOp)
{
    static PFN_vkCmdSetStencilOpEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetStencilOpEXT)PortVulkanProcAddress("vkCmdSetStencilOpEXT");
    loaded(commandBuffer, faceMask, failOp, passOp, depthFailOp, compareOp);
}
VkResult VKAPI_CALL vkCopyMemoryToImageEXT(VkDevice device, const VkCopyMemoryToImageInfo* pCopyMemoryToImageInfo)
{
    static PFN_vkCopyMemoryToImageEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCopyMemoryToImageEXT)PortVulkanProcAddress("vkCopyMemoryToImageEXT");
    return loaded(device, pCopyMemoryToImageInfo);
}
VkResult VKAPI_CALL vkCopyImageToMemoryEXT(VkDevice device, const VkCopyImageToMemoryInfo* pCopyImageToMemoryInfo)
{
    static PFN_vkCopyImageToMemoryEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCopyImageToMemoryEXT)PortVulkanProcAddress("vkCopyImageToMemoryEXT");
    return loaded(device, pCopyImageToMemoryInfo);
}
VkResult VKAPI_CALL vkCopyImageToImageEXT(VkDevice device, const VkCopyImageToImageInfo* pCopyImageToImageInfo)
{
    static PFN_vkCopyImageToImageEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCopyImageToImageEXT)PortVulkanProcAddress("vkCopyImageToImageEXT");
    return loaded(device, pCopyImageToImageInfo);
}
VkResult VKAPI_CALL vkTransitionImageLayoutEXT(VkDevice device, uint32_t transitionCount, const VkHostImageLayoutTransitionInfo* pTransitions)
{
    static PFN_vkTransitionImageLayoutEXT loaded;
    if (!loaded)
        loaded = (PFN_vkTransitionImageLayoutEXT)PortVulkanProcAddress("vkTransitionImageLayoutEXT");
    return loaded(device, transitionCount, pTransitions);
}
void VKAPI_CALL vkGetImageSubresourceLayout2EXT(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout)
{
    static PFN_vkGetImageSubresourceLayout2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageSubresourceLayout2EXT)PortVulkanProcAddress("vkGetImageSubresourceLayout2EXT");
    loaded(device, image, pSubresource, pLayout);
}
VkResult VKAPI_CALL vkReleaseSwapchainImagesEXT(VkDevice device, const VkReleaseSwapchainImagesInfoKHR* pReleaseInfo)
{
    static PFN_vkReleaseSwapchainImagesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkReleaseSwapchainImagesEXT)PortVulkanProcAddress("vkReleaseSwapchainImagesEXT");
    return loaded(device, pReleaseInfo);
}
void VKAPI_CALL vkGetGeneratedCommandsMemoryRequirementsNV(VkDevice device, const VkGeneratedCommandsMemoryRequirementsInfoNV* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetGeneratedCommandsMemoryRequirementsNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetGeneratedCommandsMemoryRequirementsNV)PortVulkanProcAddress("vkGetGeneratedCommandsMemoryRequirementsNV");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkCmdPreprocessGeneratedCommandsNV(VkCommandBuffer commandBuffer, const VkGeneratedCommandsInfoNV* pGeneratedCommandsInfo)
{
    static PFN_vkCmdPreprocessGeneratedCommandsNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPreprocessGeneratedCommandsNV)PortVulkanProcAddress("vkCmdPreprocessGeneratedCommandsNV");
    loaded(commandBuffer, pGeneratedCommandsInfo);
}
void VKAPI_CALL vkCmdExecuteGeneratedCommandsNV(VkCommandBuffer commandBuffer, VkBool32 isPreprocessed, const VkGeneratedCommandsInfoNV* pGeneratedCommandsInfo)
{
    static PFN_vkCmdExecuteGeneratedCommandsNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdExecuteGeneratedCommandsNV)PortVulkanProcAddress("vkCmdExecuteGeneratedCommandsNV");
    loaded(commandBuffer, isPreprocessed, pGeneratedCommandsInfo);
}
void VKAPI_CALL vkCmdBindPipelineShaderGroupNV(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline, uint32_t groupIndex)
{
    static PFN_vkCmdBindPipelineShaderGroupNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindPipelineShaderGroupNV)PortVulkanProcAddress("vkCmdBindPipelineShaderGroupNV");
    loaded(commandBuffer, pipelineBindPoint, pipeline, groupIndex);
}
VkResult VKAPI_CALL vkCreateIndirectCommandsLayoutNV(VkDevice device, const VkIndirectCommandsLayoutCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkIndirectCommandsLayoutNV* pIndirectCommandsLayout)
{
    static PFN_vkCreateIndirectCommandsLayoutNV loaded;
    if (!loaded)
        loaded = (PFN_vkCreateIndirectCommandsLayoutNV)PortVulkanProcAddress("vkCreateIndirectCommandsLayoutNV");
    return loaded(device, pCreateInfo, pAllocator, pIndirectCommandsLayout);
}
void VKAPI_CALL vkDestroyIndirectCommandsLayoutNV(VkDevice device, VkIndirectCommandsLayoutNV indirectCommandsLayout, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyIndirectCommandsLayoutNV loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyIndirectCommandsLayoutNV)PortVulkanProcAddress("vkDestroyIndirectCommandsLayoutNV");
    loaded(device, indirectCommandsLayout, pAllocator);
}
void VKAPI_CALL vkCmdSetDepthBias2EXT(VkCommandBuffer commandBuffer, const VkDepthBiasInfoEXT* pDepthBiasInfo)
{
    static PFN_vkCmdSetDepthBias2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBias2EXT)PortVulkanProcAddress("vkCmdSetDepthBias2EXT");
    loaded(commandBuffer, pDepthBiasInfo);
}
VkResult VKAPI_CALL vkAcquireDrmDisplayEXT(VkPhysicalDevice physicalDevice, int32_t drmFd, VkDisplayKHR display)
{
    static PFN_vkAcquireDrmDisplayEXT loaded;
    if (!loaded)
        loaded = (PFN_vkAcquireDrmDisplayEXT)PortVulkanProcAddress("vkAcquireDrmDisplayEXT");
    return loaded(physicalDevice, drmFd, display);
}
VkResult VKAPI_CALL vkGetDrmDisplayEXT(VkPhysicalDevice physicalDevice, int32_t drmFd, uint32_t connectorId, VkDisplayKHR* display)
{
    static PFN_vkGetDrmDisplayEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDrmDisplayEXT)PortVulkanProcAddress("vkGetDrmDisplayEXT");
    return loaded(physicalDevice, drmFd, connectorId, display);
}
VkResult VKAPI_CALL vkCreatePrivateDataSlotEXT(VkDevice device, const VkPrivateDataSlotCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPrivateDataSlot* pPrivateDataSlot)
{
    static PFN_vkCreatePrivateDataSlotEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreatePrivateDataSlotEXT)PortVulkanProcAddress("vkCreatePrivateDataSlotEXT");
    return loaded(device, pCreateInfo, pAllocator, pPrivateDataSlot);
}
void VKAPI_CALL vkDestroyPrivateDataSlotEXT(VkDevice device, VkPrivateDataSlot privateDataSlot, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyPrivateDataSlotEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyPrivateDataSlotEXT)PortVulkanProcAddress("vkDestroyPrivateDataSlotEXT");
    loaded(device, privateDataSlot, pAllocator);
}
VkResult VKAPI_CALL vkSetPrivateDataEXT(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t data)
{
    static PFN_vkSetPrivateDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSetPrivateDataEXT)PortVulkanProcAddress("vkSetPrivateDataEXT");
    return loaded(device, objectType, objectHandle, privateDataSlot, data);
}
void VKAPI_CALL vkGetPrivateDataEXT(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t* pData)
{
    static PFN_vkGetPrivateDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPrivateDataEXT)PortVulkanProcAddress("vkGetPrivateDataEXT");
    loaded(device, objectType, objectHandle, privateDataSlot, pData);
}
VkResult VKAPI_CALL vkQueueSetPerfHintQCOM(VkQueue queue, const VkPerfHintInfoQCOM* pPerfHintInfo)
{
    static PFN_vkQueueSetPerfHintQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkQueueSetPerfHintQCOM)PortVulkanProcAddress("vkQueueSetPerfHintQCOM");
    return loaded(queue, pPerfHintInfo);
}
void VKAPI_CALL vkCmdDispatchTileQCOM(VkCommandBuffer commandBuffer, const VkDispatchTileInfoQCOM* pDispatchTileInfo)
{
    static PFN_vkCmdDispatchTileQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatchTileQCOM)PortVulkanProcAddress("vkCmdDispatchTileQCOM");
    loaded(commandBuffer, pDispatchTileInfo);
}
void VKAPI_CALL vkCmdBeginPerTileExecutionQCOM(VkCommandBuffer commandBuffer, const VkPerTileBeginInfoQCOM* pPerTileBeginInfo)
{
    static PFN_vkCmdBeginPerTileExecutionQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginPerTileExecutionQCOM)PortVulkanProcAddress("vkCmdBeginPerTileExecutionQCOM");
    loaded(commandBuffer, pPerTileBeginInfo);
}
void VKAPI_CALL vkCmdEndPerTileExecutionQCOM(VkCommandBuffer commandBuffer, const VkPerTileEndInfoQCOM* pPerTileEndInfo)
{
    static PFN_vkCmdEndPerTileExecutionQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndPerTileExecutionQCOM)PortVulkanProcAddress("vkCmdEndPerTileExecutionQCOM");
    loaded(commandBuffer, pPerTileEndInfo);
}
void VKAPI_CALL vkSetLatencySleepModeLegacyNV(VkDevice device, VkBool32 lowLatencyMode, VkBool32 lowLatencyBoost, uint32_t minimumIntervalUs)
{
    static PFN_vkSetLatencySleepModeLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkSetLatencySleepModeLegacyNV)PortVulkanProcAddress("vkSetLatencySleepModeLegacyNV");
    loaded(device, lowLatencyMode, lowLatencyBoost, minimumIntervalUs);
}
void VKAPI_CALL vkLatencySleepLegacyNV(VkDevice device, VkSemaphore signalSemaphore, uint64_t value)
{
    static PFN_vkLatencySleepLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkLatencySleepLegacyNV)PortVulkanProcAddress("vkLatencySleepLegacyNV");
    loaded(device, signalSemaphore, value);
}
void VKAPI_CALL vkSetLatencyMarkerLegacyNV(VkDevice device, uint64_t frameID, uint32_t marker)
{
    static PFN_vkSetLatencyMarkerLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkSetLatencyMarkerLegacyNV)PortVulkanProcAddress("vkSetLatencyMarkerLegacyNV");
    loaded(device, frameID, marker);
}
void VKAPI_CALL vkGetLatencyTimingsLegacyNV(VkDevice device, void* pTimings)
{
    static PFN_vkGetLatencyTimingsLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetLatencyTimingsLegacyNV)PortVulkanProcAddress("vkGetLatencyTimingsLegacyNV");
    loaded(device, pTimings);
}
void VKAPI_CALL vkQueueNotifyOutOfBandLegacyNV(VkQueue queue, uint32_t queueType)
{
    static PFN_vkQueueNotifyOutOfBandLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkQueueNotifyOutOfBandLegacyNV)PortVulkanProcAddress("vkQueueNotifyOutOfBandLegacyNV");
    loaded(queue, queueType);
}
void VKAPI_CALL vkGetSleepStatusLegacyNV(VkDevice device, VkBool32* pLowLatencyMode)
{
    static PFN_vkGetSleepStatusLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetSleepStatusLegacyNV)PortVulkanProcAddress("vkGetSleepStatusLegacyNV");
    loaded(device, pLowLatencyMode);
}
void VKAPI_CALL vkShutdownLatencyDeviceLegacyNV(VkDevice device)
{
    static PFN_vkShutdownLatencyDeviceLegacyNV loaded;
    if (!loaded)
        loaded = (PFN_vkShutdownLatencyDeviceLegacyNV)PortVulkanProcAddress("vkShutdownLatencyDeviceLegacyNV");
    loaded(device);
}
void VKAPI_CALL vkGetDescriptorSetLayoutSizeEXT(VkDevice device, VkDescriptorSetLayout layout, VkDeviceSize* pLayoutSizeInBytes)
{
    static PFN_vkGetDescriptorSetLayoutSizeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorSetLayoutSizeEXT)PortVulkanProcAddress("vkGetDescriptorSetLayoutSizeEXT");
    loaded(device, layout, pLayoutSizeInBytes);
}
void VKAPI_CALL vkGetDescriptorSetLayoutBindingOffsetEXT(VkDevice device, VkDescriptorSetLayout layout, uint32_t binding, VkDeviceSize* pOffset)
{
    static PFN_vkGetDescriptorSetLayoutBindingOffsetEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorSetLayoutBindingOffsetEXT)PortVulkanProcAddress("vkGetDescriptorSetLayoutBindingOffsetEXT");
    loaded(device, layout, binding, pOffset);
}
void VKAPI_CALL vkGetDescriptorEXT(VkDevice device, const VkDescriptorGetInfoEXT* pDescriptorInfo, size_t dataSize, void* pDescriptor)
{
    static PFN_vkGetDescriptorEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorEXT)PortVulkanProcAddress("vkGetDescriptorEXT");
    loaded(device, pDescriptorInfo, dataSize, pDescriptor);
}
void VKAPI_CALL vkCmdBindDescriptorBuffersEXT(VkCommandBuffer commandBuffer, uint32_t bufferCount, const VkDescriptorBufferBindingInfoEXT* pBindingInfos)
{
    static PFN_vkCmdBindDescriptorBuffersEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindDescriptorBuffersEXT)PortVulkanProcAddress("vkCmdBindDescriptorBuffersEXT");
    loaded(commandBuffer, bufferCount, pBindingInfos);
}
void VKAPI_CALL vkCmdSetDescriptorBufferOffsetsEXT(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t setCount, const uint32_t* pBufferIndices, const VkDeviceSize* pOffsets)
{
    static PFN_vkCmdSetDescriptorBufferOffsetsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDescriptorBufferOffsetsEXT)PortVulkanProcAddress("vkCmdSetDescriptorBufferOffsetsEXT");
    loaded(commandBuffer, pipelineBindPoint, layout, firstSet, setCount, pBufferIndices, pOffsets);
}
void VKAPI_CALL vkCmdBindDescriptorBufferEmbeddedSamplersEXT(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set)
{
    static PFN_vkCmdBindDescriptorBufferEmbeddedSamplersEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindDescriptorBufferEmbeddedSamplersEXT)PortVulkanProcAddress("vkCmdBindDescriptorBufferEmbeddedSamplersEXT");
    loaded(commandBuffer, pipelineBindPoint, layout, set);
}
VkResult VKAPI_CALL vkGetBufferOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkBufferCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    static PFN_vkGetBufferOpaqueCaptureDescriptorDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetBufferOpaqueCaptureDescriptorDataEXT)PortVulkanProcAddress("vkGetBufferOpaqueCaptureDescriptorDataEXT");
    return loaded(device, pInfo, pData);
}
VkResult VKAPI_CALL vkGetImageOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkImageCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    static PFN_vkGetImageOpaqueCaptureDescriptorDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageOpaqueCaptureDescriptorDataEXT)PortVulkanProcAddress("vkGetImageOpaqueCaptureDescriptorDataEXT");
    return loaded(device, pInfo, pData);
}
VkResult VKAPI_CALL vkGetImageViewOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkImageViewCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    static PFN_vkGetImageViewOpaqueCaptureDescriptorDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetImageViewOpaqueCaptureDescriptorDataEXT)PortVulkanProcAddress("vkGetImageViewOpaqueCaptureDescriptorDataEXT");
    return loaded(device, pInfo, pData);
}
VkResult VKAPI_CALL vkGetSamplerOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkSamplerCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    static PFN_vkGetSamplerOpaqueCaptureDescriptorDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetSamplerOpaqueCaptureDescriptorDataEXT)PortVulkanProcAddress("vkGetSamplerOpaqueCaptureDescriptorDataEXT");
    return loaded(device, pInfo, pData);
}
VkResult VKAPI_CALL vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT(VkDevice device, const VkAccelerationStructureCaptureDescriptorDataInfoEXT* pInfo, void* pData)
{
    static PFN_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT)PortVulkanProcAddress("vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT");
    return loaded(device, pInfo, pData);
}
void VKAPI_CALL vkCmdSetFragmentShadingRateEnumNV(VkCommandBuffer commandBuffer, VkFragmentShadingRateNV shadingRate, const VkFragmentShadingRateCombinerOpKHR combinerOps[2])
{
    static PFN_vkCmdSetFragmentShadingRateEnumNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetFragmentShadingRateEnumNV)PortVulkanProcAddress("vkCmdSetFragmentShadingRateEnumNV");
    loaded(commandBuffer, shadingRate, combinerOps);
}
VkResult VKAPI_CALL vkGetDeviceFaultInfoEXT(VkDevice device, VkDeviceFaultCountsEXT* pFaultCounts, VkDeviceFaultInfoEXT* pFaultInfo)
{
    static PFN_vkGetDeviceFaultInfoEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceFaultInfoEXT)PortVulkanProcAddress("vkGetDeviceFaultInfoEXT");
    return loaded(device, pFaultCounts, pFaultInfo);
}
void VKAPI_CALL vkCmdSetVertexInputEXT(VkCommandBuffer commandBuffer, uint32_t vertexBindingDescriptionCount, const VkVertexInputBindingDescription2EXT* pVertexBindingDescriptions, uint32_t vertexAttributeDescriptionCount, const VkVertexInputAttributeDescription2EXT* pVertexAttributeDescriptions)
{
    static PFN_vkCmdSetVertexInputEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetVertexInputEXT)PortVulkanProcAddress("vkCmdSetVertexInputEXT");
    loaded(commandBuffer, vertexBindingDescriptionCount, pVertexBindingDescriptions, vertexAttributeDescriptionCount, pVertexAttributeDescriptions);
}
VkResult VKAPI_CALL vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI(VkDevice device, VkRenderPass renderpass, VkExtent2D* pMaxWorkgroupSize)
{
    static PFN_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI)PortVulkanProcAddress("vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI");
    return loaded(device, renderpass, pMaxWorkgroupSize);
}
void VKAPI_CALL vkCmdSubpassShadingHUAWEI(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdSubpassShadingHUAWEI loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSubpassShadingHUAWEI)PortVulkanProcAddress("vkCmdSubpassShadingHUAWEI");
    loaded(commandBuffer);
}
void VKAPI_CALL vkCmdBindInvocationMaskHUAWEI(VkCommandBuffer commandBuffer, VkImageView imageView, VkImageLayout imageLayout)
{
    static PFN_vkCmdBindInvocationMaskHUAWEI loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindInvocationMaskHUAWEI)PortVulkanProcAddress("vkCmdBindInvocationMaskHUAWEI");
    loaded(commandBuffer, imageView, imageLayout);
}
VkResult VKAPI_CALL vkGetMemoryRemoteAddressNV(VkDevice device, const VkMemoryGetRemoteAddressInfoNV* pMemoryGetRemoteAddressInfo, VkRemoteAddressNV* pAddress)
{
    static PFN_vkGetMemoryRemoteAddressNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryRemoteAddressNV)PortVulkanProcAddress("vkGetMemoryRemoteAddressNV");
    return loaded(device, pMemoryGetRemoteAddressInfo, pAddress);
}
VkResult VKAPI_CALL vkGetPipelinePropertiesEXT(VkDevice device, const VkPipelineInfoKHR* pPipelineInfo, VkBaseOutStructure* pPipelineProperties)
{
    static PFN_vkGetPipelinePropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelinePropertiesEXT)PortVulkanProcAddress("vkGetPipelinePropertiesEXT");
    return loaded(device, pPipelineInfo, pPipelineProperties);
}
void VKAPI_CALL vkCmdSetPatchControlPointsEXT(VkCommandBuffer commandBuffer, uint32_t patchControlPoints)
{
    static PFN_vkCmdSetPatchControlPointsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPatchControlPointsEXT)PortVulkanProcAddress("vkCmdSetPatchControlPointsEXT");
    loaded(commandBuffer, patchControlPoints);
}
void VKAPI_CALL vkCmdSetRasterizerDiscardEnableEXT(VkCommandBuffer commandBuffer, VkBool32 rasterizerDiscardEnable)
{
    static PFN_vkCmdSetRasterizerDiscardEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRasterizerDiscardEnableEXT)PortVulkanProcAddress("vkCmdSetRasterizerDiscardEnableEXT");
    loaded(commandBuffer, rasterizerDiscardEnable);
}
void VKAPI_CALL vkCmdSetDepthBiasEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable)
{
    static PFN_vkCmdSetDepthBiasEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthBiasEnableEXT)PortVulkanProcAddress("vkCmdSetDepthBiasEnableEXT");
    loaded(commandBuffer, depthBiasEnable);
}
void VKAPI_CALL vkCmdSetLogicOpEXT(VkCommandBuffer commandBuffer, VkLogicOp logicOp)
{
    static PFN_vkCmdSetLogicOpEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLogicOpEXT)PortVulkanProcAddress("vkCmdSetLogicOpEXT");
    loaded(commandBuffer, logicOp);
}
void VKAPI_CALL vkCmdSetPrimitiveRestartEnableEXT(VkCommandBuffer commandBuffer, VkBool32 primitiveRestartEnable)
{
    static PFN_vkCmdSetPrimitiveRestartEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPrimitiveRestartEnableEXT)PortVulkanProcAddress("vkCmdSetPrimitiveRestartEnableEXT");
    loaded(commandBuffer, primitiveRestartEnable);
}
void VKAPI_CALL vkCmdSetColorWriteEnableEXT(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkBool32* pColorWriteEnables)
{
    static PFN_vkCmdSetColorWriteEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetColorWriteEnableEXT)PortVulkanProcAddress("vkCmdSetColorWriteEnableEXT");
    loaded(commandBuffer, attachmentCount, pColorWriteEnables);
}
void VKAPI_CALL vkCmdDrawMultiEXT(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawInfoEXT* pVertexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride)
{
    static PFN_vkCmdDrawMultiEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMultiEXT)PortVulkanProcAddress("vkCmdDrawMultiEXT");
    loaded(commandBuffer, drawCount, pVertexInfo, instanceCount, firstInstance, stride);
}
void VKAPI_CALL vkCmdDrawMultiIndexedEXT(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawIndexedInfoEXT* pIndexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride, const int32_t* pVertexOffset)
{
    static PFN_vkCmdDrawMultiIndexedEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMultiIndexedEXT)PortVulkanProcAddress("vkCmdDrawMultiIndexedEXT");
    loaded(commandBuffer, drawCount, pIndexInfo, instanceCount, firstInstance, stride, pVertexOffset);
}
VkResult VKAPI_CALL vkCreateMicromapEXT(VkDevice device, const VkMicromapCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkMicromapEXT* pMicromap)
{
    static PFN_vkCreateMicromapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateMicromapEXT)PortVulkanProcAddress("vkCreateMicromapEXT");
    return loaded(device, pCreateInfo, pAllocator, pMicromap);
}
void VKAPI_CALL vkDestroyMicromapEXT(VkDevice device, VkMicromapEXT micromap, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyMicromapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyMicromapEXT)PortVulkanProcAddress("vkDestroyMicromapEXT");
    loaded(device, micromap, pAllocator);
}
void VKAPI_CALL vkCmdBuildMicromapsEXT(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkMicromapBuildInfoEXT* pInfos)
{
    static PFN_vkCmdBuildMicromapsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBuildMicromapsEXT)PortVulkanProcAddress("vkCmdBuildMicromapsEXT");
    loaded(commandBuffer, infoCount, pInfos);
}
VkResult VKAPI_CALL vkBuildMicromapsEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, uint32_t infoCount, const VkMicromapBuildInfoEXT* pInfos)
{
    static PFN_vkBuildMicromapsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkBuildMicromapsEXT)PortVulkanProcAddress("vkBuildMicromapsEXT");
    return loaded(device, deferredOperation, infoCount, pInfos);
}
VkResult VKAPI_CALL vkCopyMicromapEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMicromapInfoEXT* pInfo)
{
    static PFN_vkCopyMicromapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCopyMicromapEXT)PortVulkanProcAddress("vkCopyMicromapEXT");
    return loaded(device, deferredOperation, pInfo);
}
VkResult VKAPI_CALL vkCopyMicromapToMemoryEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMicromapToMemoryInfoEXT* pInfo)
{
    static PFN_vkCopyMicromapToMemoryEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCopyMicromapToMemoryEXT)PortVulkanProcAddress("vkCopyMicromapToMemoryEXT");
    return loaded(device, deferredOperation, pInfo);
}
VkResult VKAPI_CALL vkCopyMemoryToMicromapEXT(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMemoryToMicromapInfoEXT* pInfo)
{
    static PFN_vkCopyMemoryToMicromapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCopyMemoryToMicromapEXT)PortVulkanProcAddress("vkCopyMemoryToMicromapEXT");
    return loaded(device, deferredOperation, pInfo);
}
VkResult VKAPI_CALL vkWriteMicromapsPropertiesEXT(VkDevice device, uint32_t micromapCount, const VkMicromapEXT* pMicromaps, VkQueryType queryType, size_t dataSize, void* pData, size_t stride)
{
    static PFN_vkWriteMicromapsPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkWriteMicromapsPropertiesEXT)PortVulkanProcAddress("vkWriteMicromapsPropertiesEXT");
    return loaded(device, micromapCount, pMicromaps, queryType, dataSize, pData, stride);
}
void VKAPI_CALL vkCmdCopyMicromapEXT(VkCommandBuffer commandBuffer, const VkCopyMicromapInfoEXT* pInfo)
{
    static PFN_vkCmdCopyMicromapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMicromapEXT)PortVulkanProcAddress("vkCmdCopyMicromapEXT");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdCopyMicromapToMemoryEXT(VkCommandBuffer commandBuffer, const VkCopyMicromapToMemoryInfoEXT* pInfo)
{
    static PFN_vkCmdCopyMicromapToMemoryEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMicromapToMemoryEXT)PortVulkanProcAddress("vkCmdCopyMicromapToMemoryEXT");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdCopyMemoryToMicromapEXT(VkCommandBuffer commandBuffer, const VkCopyMemoryToMicromapInfoEXT* pInfo)
{
    static PFN_vkCmdCopyMemoryToMicromapEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryToMicromapEXT)PortVulkanProcAddress("vkCmdCopyMemoryToMicromapEXT");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdWriteMicromapsPropertiesEXT(VkCommandBuffer commandBuffer, uint32_t micromapCount, const VkMicromapEXT* pMicromaps, VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery)
{
    static PFN_vkCmdWriteMicromapsPropertiesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteMicromapsPropertiesEXT)PortVulkanProcAddress("vkCmdWriteMicromapsPropertiesEXT");
    loaded(commandBuffer, micromapCount, pMicromaps, queryType, queryPool, firstQuery);
}
void VKAPI_CALL vkGetDeviceMicromapCompatibilityEXT(VkDevice device, const VkMicromapVersionInfoEXT* pVersionInfo, VkAccelerationStructureCompatibilityKHR* pCompatibility)
{
    static PFN_vkGetDeviceMicromapCompatibilityEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceMicromapCompatibilityEXT)PortVulkanProcAddress("vkGetDeviceMicromapCompatibilityEXT");
    loaded(device, pVersionInfo, pCompatibility);
}
void VKAPI_CALL vkGetMicromapBuildSizesEXT(VkDevice device, VkAccelerationStructureBuildTypeKHR buildType, const VkMicromapBuildInfoEXT* pBuildInfo, VkMicromapBuildSizesInfoEXT* pSizeInfo)
{
    static PFN_vkGetMicromapBuildSizesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetMicromapBuildSizesEXT)PortVulkanProcAddress("vkGetMicromapBuildSizesEXT");
    loaded(device, buildType, pBuildInfo, pSizeInfo);
}
void VKAPI_CALL vkCmdDrawClusterHUAWEI(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    static PFN_vkCmdDrawClusterHUAWEI loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawClusterHUAWEI)PortVulkanProcAddress("vkCmdDrawClusterHUAWEI");
    loaded(commandBuffer, groupCountX, groupCountY, groupCountZ);
}
void VKAPI_CALL vkCmdDrawClusterIndirectHUAWEI(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset)
{
    static PFN_vkCmdDrawClusterIndirectHUAWEI loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawClusterIndirectHUAWEI)PortVulkanProcAddress("vkCmdDrawClusterIndirectHUAWEI");
    loaded(commandBuffer, buffer, offset);
}
void VKAPI_CALL vkSetDeviceMemoryPriorityEXT(VkDevice device, VkDeviceMemory memory, float priority)
{
    static PFN_vkSetDeviceMemoryPriorityEXT loaded;
    if (!loaded)
        loaded = (PFN_vkSetDeviceMemoryPriorityEXT)PortVulkanProcAddress("vkSetDeviceMemoryPriorityEXT");
    loaded(device, memory, priority);
}
void VKAPI_CALL vkCmdSetDispatchParametersARM(VkCommandBuffer commandBuffer, const VkDispatchParametersARM* pDispatchParameters)
{
    static PFN_vkCmdSetDispatchParametersARM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDispatchParametersARM)PortVulkanProcAddress("vkCmdSetDispatchParametersARM");
    loaded(commandBuffer, pDispatchParameters);
}
void VKAPI_CALL vkGetDescriptorSetLayoutHostMappingInfoVALVE(VkDevice device, const VkDescriptorSetBindingReferenceVALVE* pBindingReference, VkDescriptorSetLayoutHostMappingInfoVALVE* pHostMapping)
{
    static PFN_vkGetDescriptorSetLayoutHostMappingInfoVALVE loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorSetLayoutHostMappingInfoVALVE)PortVulkanProcAddress("vkGetDescriptorSetLayoutHostMappingInfoVALVE");
    loaded(device, pBindingReference, pHostMapping);
}
void VKAPI_CALL vkGetDescriptorSetHostMappingVALVE(VkDevice device, VkDescriptorSet descriptorSet, void** ppData)
{
    static PFN_vkGetDescriptorSetHostMappingVALVE loaded;
    if (!loaded)
        loaded = (PFN_vkGetDescriptorSetHostMappingVALVE)PortVulkanProcAddress("vkGetDescriptorSetHostMappingVALVE");
    loaded(device, descriptorSet, ppData);
}
void VKAPI_CALL vkCmdCopyMemoryIndirectNV(VkCommandBuffer commandBuffer, VkDeviceAddress copyBufferAddress, uint32_t copyCount, uint32_t stride)
{
    static PFN_vkCmdCopyMemoryIndirectNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryIndirectNV)PortVulkanProcAddress("vkCmdCopyMemoryIndirectNV");
    loaded(commandBuffer, copyBufferAddress, copyCount, stride);
}
void VKAPI_CALL vkCmdCopyMemoryToImageIndirectNV(VkCommandBuffer commandBuffer, VkDeviceAddress copyBufferAddress, uint32_t copyCount, uint32_t stride, VkImage dstImage, VkImageLayout dstImageLayout, const VkImageSubresourceLayers* pImageSubresources)
{
    static PFN_vkCmdCopyMemoryToImageIndirectNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryToImageIndirectNV)PortVulkanProcAddress("vkCmdCopyMemoryToImageIndirectNV");
    loaded(commandBuffer, copyBufferAddress, copyCount, stride, dstImage, dstImageLayout, pImageSubresources);
}
void VKAPI_CALL vkCmdDecompressMemoryNV(VkCommandBuffer commandBuffer, uint32_t decompressRegionCount, const VkDecompressMemoryRegionNV* pDecompressMemoryRegions)
{
    static PFN_vkCmdDecompressMemoryNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDecompressMemoryNV)PortVulkanProcAddress("vkCmdDecompressMemoryNV");
    loaded(commandBuffer, decompressRegionCount, pDecompressMemoryRegions);
}
void VKAPI_CALL vkCmdDecompressMemoryIndirectCountNV(VkCommandBuffer commandBuffer, VkDeviceAddress indirectCommandsAddress, VkDeviceAddress indirectCommandsCountAddress, uint32_t stride)
{
    static PFN_vkCmdDecompressMemoryIndirectCountNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDecompressMemoryIndirectCountNV)PortVulkanProcAddress("vkCmdDecompressMemoryIndirectCountNV");
    loaded(commandBuffer, indirectCommandsAddress, indirectCommandsCountAddress, stride);
}
void VKAPI_CALL vkGetPipelineIndirectMemoryRequirementsNV(VkDevice device, const VkComputePipelineCreateInfo* pCreateInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetPipelineIndirectMemoryRequirementsNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineIndirectMemoryRequirementsNV)PortVulkanProcAddress("vkGetPipelineIndirectMemoryRequirementsNV");
    loaded(device, pCreateInfo, pMemoryRequirements);
}
void VKAPI_CALL vkCmdUpdatePipelineIndirectBufferNV(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline)
{
    static PFN_vkCmdUpdatePipelineIndirectBufferNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdUpdatePipelineIndirectBufferNV)PortVulkanProcAddress("vkCmdUpdatePipelineIndirectBufferNV");
    loaded(commandBuffer, pipelineBindPoint, pipeline);
}
VkDeviceAddress VKAPI_CALL vkGetPipelineIndirectDeviceAddressNV(VkDevice device, const VkPipelineIndirectDeviceAddressInfoNV* pInfo)
{
    static PFN_vkGetPipelineIndirectDeviceAddressNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPipelineIndirectDeviceAddressNV)PortVulkanProcAddress("vkGetPipelineIndirectDeviceAddressNV");
    return loaded(device, pInfo);
}
void VKAPI_CALL vkCmdSetDepthClampEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthClampEnable)
{
    static PFN_vkCmdSetDepthClampEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthClampEnableEXT)PortVulkanProcAddress("vkCmdSetDepthClampEnableEXT");
    loaded(commandBuffer, depthClampEnable);
}
void VKAPI_CALL vkCmdSetPolygonModeEXT(VkCommandBuffer commandBuffer, VkPolygonMode polygonMode)
{
    static PFN_vkCmdSetPolygonModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPolygonModeEXT)PortVulkanProcAddress("vkCmdSetPolygonModeEXT");
    loaded(commandBuffer, polygonMode);
}
void VKAPI_CALL vkCmdSetRasterizationSamplesEXT(VkCommandBuffer commandBuffer, VkSampleCountFlagBits rasterizationSamples)
{
    static PFN_vkCmdSetRasterizationSamplesEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRasterizationSamplesEXT)PortVulkanProcAddress("vkCmdSetRasterizationSamplesEXT");
    loaded(commandBuffer, rasterizationSamples);
}
void VKAPI_CALL vkCmdSetSampleMaskEXT(VkCommandBuffer commandBuffer, VkSampleCountFlagBits samples, const VkSampleMask* pSampleMask)
{
    static PFN_vkCmdSetSampleMaskEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetSampleMaskEXT)PortVulkanProcAddress("vkCmdSetSampleMaskEXT");
    loaded(commandBuffer, samples, pSampleMask);
}
void VKAPI_CALL vkCmdSetAlphaToCoverageEnableEXT(VkCommandBuffer commandBuffer, VkBool32 alphaToCoverageEnable)
{
    static PFN_vkCmdSetAlphaToCoverageEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetAlphaToCoverageEnableEXT)PortVulkanProcAddress("vkCmdSetAlphaToCoverageEnableEXT");
    loaded(commandBuffer, alphaToCoverageEnable);
}
void VKAPI_CALL vkCmdSetAlphaToOneEnableEXT(VkCommandBuffer commandBuffer, VkBool32 alphaToOneEnable)
{
    static PFN_vkCmdSetAlphaToOneEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetAlphaToOneEnableEXT)PortVulkanProcAddress("vkCmdSetAlphaToOneEnableEXT");
    loaded(commandBuffer, alphaToOneEnable);
}
void VKAPI_CALL vkCmdSetLogicOpEnableEXT(VkCommandBuffer commandBuffer, VkBool32 logicOpEnable)
{
    static PFN_vkCmdSetLogicOpEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLogicOpEnableEXT)PortVulkanProcAddress("vkCmdSetLogicOpEnableEXT");
    loaded(commandBuffer, logicOpEnable);
}
void VKAPI_CALL vkCmdSetColorBlendEnableEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkBool32* pColorBlendEnables)
{
    static PFN_vkCmdSetColorBlendEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetColorBlendEnableEXT)PortVulkanProcAddress("vkCmdSetColorBlendEnableEXT");
    loaded(commandBuffer, firstAttachment, attachmentCount, pColorBlendEnables);
}
void VKAPI_CALL vkCmdSetColorBlendEquationEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorBlendEquationEXT* pColorBlendEquations)
{
    static PFN_vkCmdSetColorBlendEquationEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetColorBlendEquationEXT)PortVulkanProcAddress("vkCmdSetColorBlendEquationEXT");
    loaded(commandBuffer, firstAttachment, attachmentCount, pColorBlendEquations);
}
void VKAPI_CALL vkCmdSetColorWriteMaskEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorComponentFlags* pColorWriteMasks)
{
    static PFN_vkCmdSetColorWriteMaskEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetColorWriteMaskEXT)PortVulkanProcAddress("vkCmdSetColorWriteMaskEXT");
    loaded(commandBuffer, firstAttachment, attachmentCount, pColorWriteMasks);
}
void VKAPI_CALL vkCmdSetTessellationDomainOriginEXT(VkCommandBuffer commandBuffer, VkTessellationDomainOrigin domainOrigin)
{
    static PFN_vkCmdSetTessellationDomainOriginEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetTessellationDomainOriginEXT)PortVulkanProcAddress("vkCmdSetTessellationDomainOriginEXT");
    loaded(commandBuffer, domainOrigin);
}
void VKAPI_CALL vkCmdSetRasterizationStreamEXT(VkCommandBuffer commandBuffer, uint32_t rasterizationStream)
{
    static PFN_vkCmdSetRasterizationStreamEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRasterizationStreamEXT)PortVulkanProcAddress("vkCmdSetRasterizationStreamEXT");
    loaded(commandBuffer, rasterizationStream);
}
void VKAPI_CALL vkCmdSetConservativeRasterizationModeEXT(VkCommandBuffer commandBuffer, VkConservativeRasterizationModeEXT conservativeRasterizationMode)
{
    static PFN_vkCmdSetConservativeRasterizationModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetConservativeRasterizationModeEXT)PortVulkanProcAddress("vkCmdSetConservativeRasterizationModeEXT");
    loaded(commandBuffer, conservativeRasterizationMode);
}
void VKAPI_CALL vkCmdSetExtraPrimitiveOverestimationSizeEXT(VkCommandBuffer commandBuffer, float extraPrimitiveOverestimationSize)
{
    static PFN_vkCmdSetExtraPrimitiveOverestimationSizeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetExtraPrimitiveOverestimationSizeEXT)PortVulkanProcAddress("vkCmdSetExtraPrimitiveOverestimationSizeEXT");
    loaded(commandBuffer, extraPrimitiveOverestimationSize);
}
void VKAPI_CALL vkCmdSetDepthClipEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthClipEnable)
{
    static PFN_vkCmdSetDepthClipEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthClipEnableEXT)PortVulkanProcAddress("vkCmdSetDepthClipEnableEXT");
    loaded(commandBuffer, depthClipEnable);
}
void VKAPI_CALL vkCmdSetSampleLocationsEnableEXT(VkCommandBuffer commandBuffer, VkBool32 sampleLocationsEnable)
{
    static PFN_vkCmdSetSampleLocationsEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetSampleLocationsEnableEXT)PortVulkanProcAddress("vkCmdSetSampleLocationsEnableEXT");
    loaded(commandBuffer, sampleLocationsEnable);
}
void VKAPI_CALL vkCmdSetColorBlendAdvancedEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorBlendAdvancedEXT* pColorBlendAdvanced)
{
    static PFN_vkCmdSetColorBlendAdvancedEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetColorBlendAdvancedEXT)PortVulkanProcAddress("vkCmdSetColorBlendAdvancedEXT");
    loaded(commandBuffer, firstAttachment, attachmentCount, pColorBlendAdvanced);
}
void VKAPI_CALL vkCmdSetProvokingVertexModeEXT(VkCommandBuffer commandBuffer, VkProvokingVertexModeEXT provokingVertexMode)
{
    static PFN_vkCmdSetProvokingVertexModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetProvokingVertexModeEXT)PortVulkanProcAddress("vkCmdSetProvokingVertexModeEXT");
    loaded(commandBuffer, provokingVertexMode);
}
void VKAPI_CALL vkCmdSetLineRasterizationModeEXT(VkCommandBuffer commandBuffer, VkLineRasterizationModeEXT lineRasterizationMode)
{
    static PFN_vkCmdSetLineRasterizationModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLineRasterizationModeEXT)PortVulkanProcAddress("vkCmdSetLineRasterizationModeEXT");
    loaded(commandBuffer, lineRasterizationMode);
}
void VKAPI_CALL vkCmdSetLineStippleEnableEXT(VkCommandBuffer commandBuffer, VkBool32 stippledLineEnable)
{
    static PFN_vkCmdSetLineStippleEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetLineStippleEnableEXT)PortVulkanProcAddress("vkCmdSetLineStippleEnableEXT");
    loaded(commandBuffer, stippledLineEnable);
}
void VKAPI_CALL vkCmdSetDepthClipNegativeOneToOneEXT(VkCommandBuffer commandBuffer, VkBool32 negativeOneToOne)
{
    static PFN_vkCmdSetDepthClipNegativeOneToOneEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthClipNegativeOneToOneEXT)PortVulkanProcAddress("vkCmdSetDepthClipNegativeOneToOneEXT");
    loaded(commandBuffer, negativeOneToOne);
}
void VKAPI_CALL vkCmdSetViewportWScalingEnableNV(VkCommandBuffer commandBuffer, VkBool32 viewportWScalingEnable)
{
    static PFN_vkCmdSetViewportWScalingEnableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewportWScalingEnableNV)PortVulkanProcAddress("vkCmdSetViewportWScalingEnableNV");
    loaded(commandBuffer, viewportWScalingEnable);
}
void VKAPI_CALL vkCmdSetViewportSwizzleNV(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewportSwizzleNV* pViewportSwizzles)
{
    static PFN_vkCmdSetViewportSwizzleNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetViewportSwizzleNV)PortVulkanProcAddress("vkCmdSetViewportSwizzleNV");
    loaded(commandBuffer, firstViewport, viewportCount, pViewportSwizzles);
}
void VKAPI_CALL vkCmdSetCoverageToColorEnableNV(VkCommandBuffer commandBuffer, VkBool32 coverageToColorEnable)
{
    static PFN_vkCmdSetCoverageToColorEnableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoverageToColorEnableNV)PortVulkanProcAddress("vkCmdSetCoverageToColorEnableNV");
    loaded(commandBuffer, coverageToColorEnable);
}
void VKAPI_CALL vkCmdSetCoverageToColorLocationNV(VkCommandBuffer commandBuffer, uint32_t coverageToColorLocation)
{
    static PFN_vkCmdSetCoverageToColorLocationNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoverageToColorLocationNV)PortVulkanProcAddress("vkCmdSetCoverageToColorLocationNV");
    loaded(commandBuffer, coverageToColorLocation);
}
void VKAPI_CALL vkCmdSetCoverageModulationModeNV(VkCommandBuffer commandBuffer, VkCoverageModulationModeNV coverageModulationMode)
{
    static PFN_vkCmdSetCoverageModulationModeNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoverageModulationModeNV)PortVulkanProcAddress("vkCmdSetCoverageModulationModeNV");
    loaded(commandBuffer, coverageModulationMode);
}
void VKAPI_CALL vkCmdSetCoverageModulationTableEnableNV(VkCommandBuffer commandBuffer, VkBool32 coverageModulationTableEnable)
{
    static PFN_vkCmdSetCoverageModulationTableEnableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoverageModulationTableEnableNV)PortVulkanProcAddress("vkCmdSetCoverageModulationTableEnableNV");
    loaded(commandBuffer, coverageModulationTableEnable);
}
void VKAPI_CALL vkCmdSetCoverageModulationTableNV(VkCommandBuffer commandBuffer, uint32_t coverageModulationTableCount, const float* pCoverageModulationTable)
{
    static PFN_vkCmdSetCoverageModulationTableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoverageModulationTableNV)PortVulkanProcAddress("vkCmdSetCoverageModulationTableNV");
    loaded(commandBuffer, coverageModulationTableCount, pCoverageModulationTable);
}
void VKAPI_CALL vkCmdSetShadingRateImageEnableNV(VkCommandBuffer commandBuffer, VkBool32 shadingRateImageEnable)
{
    static PFN_vkCmdSetShadingRateImageEnableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetShadingRateImageEnableNV)PortVulkanProcAddress("vkCmdSetShadingRateImageEnableNV");
    loaded(commandBuffer, shadingRateImageEnable);
}
void VKAPI_CALL vkCmdSetRepresentativeFragmentTestEnableNV(VkCommandBuffer commandBuffer, VkBool32 representativeFragmentTestEnable)
{
    static PFN_vkCmdSetRepresentativeFragmentTestEnableNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRepresentativeFragmentTestEnableNV)PortVulkanProcAddress("vkCmdSetRepresentativeFragmentTestEnableNV");
    loaded(commandBuffer, representativeFragmentTestEnable);
}
void VKAPI_CALL vkCmdSetCoverageReductionModeNV(VkCommandBuffer commandBuffer, VkCoverageReductionModeNV coverageReductionMode)
{
    static PFN_vkCmdSetCoverageReductionModeNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetCoverageReductionModeNV)PortVulkanProcAddress("vkCmdSetCoverageReductionModeNV");
    loaded(commandBuffer, coverageReductionMode);
}
VkResult VKAPI_CALL vkCreateTensorARM(VkDevice device, const VkTensorCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkTensorARM* pTensor)
{
    static PFN_vkCreateTensorARM loaded;
    if (!loaded)
        loaded = (PFN_vkCreateTensorARM)PortVulkanProcAddress("vkCreateTensorARM");
    return loaded(device, pCreateInfo, pAllocator, pTensor);
}
void VKAPI_CALL vkDestroyTensorARM(VkDevice device, VkTensorARM tensor, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyTensorARM loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyTensorARM)PortVulkanProcAddress("vkDestroyTensorARM");
    loaded(device, tensor, pAllocator);
}
VkResult VKAPI_CALL vkCreateTensorViewARM(VkDevice device, const VkTensorViewCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkTensorViewARM* pView)
{
    static PFN_vkCreateTensorViewARM loaded;
    if (!loaded)
        loaded = (PFN_vkCreateTensorViewARM)PortVulkanProcAddress("vkCreateTensorViewARM");
    return loaded(device, pCreateInfo, pAllocator, pView);
}
void VKAPI_CALL vkDestroyTensorViewARM(VkDevice device, VkTensorViewARM tensorView, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyTensorViewARM loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyTensorViewARM)PortVulkanProcAddress("vkDestroyTensorViewARM");
    loaded(device, tensorView, pAllocator);
}
void VKAPI_CALL vkGetTensorMemoryRequirementsARM(VkDevice device, const VkTensorMemoryRequirementsInfoARM* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetTensorMemoryRequirementsARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetTensorMemoryRequirementsARM)PortVulkanProcAddress("vkGetTensorMemoryRequirementsARM");
    loaded(device, pInfo, pMemoryRequirements);
}
VkResult VKAPI_CALL vkBindTensorMemoryARM(VkDevice device, uint32_t bindInfoCount, const VkBindTensorMemoryInfoARM* pBindInfos)
{
    static PFN_vkBindTensorMemoryARM loaded;
    if (!loaded)
        loaded = (PFN_vkBindTensorMemoryARM)PortVulkanProcAddress("vkBindTensorMemoryARM");
    return loaded(device, bindInfoCount, pBindInfos);
}
void VKAPI_CALL vkGetDeviceTensorMemoryRequirementsARM(VkDevice device, const VkDeviceTensorMemoryRequirementsARM* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetDeviceTensorMemoryRequirementsARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceTensorMemoryRequirementsARM)PortVulkanProcAddress("vkGetDeviceTensorMemoryRequirementsARM");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkCmdCopyTensorARM(VkCommandBuffer commandBuffer, const VkCopyTensorInfoARM* pCopyTensorInfo)
{
    static PFN_vkCmdCopyTensorARM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyTensorARM)PortVulkanProcAddress("vkCmdCopyTensorARM");
    loaded(commandBuffer, pCopyTensorInfo);
}
void VKAPI_CALL vkGetPhysicalDeviceExternalTensorPropertiesARM(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalTensorInfoARM* pExternalTensorInfo, VkExternalTensorPropertiesARM* pExternalTensorProperties)
{
    static PFN_vkGetPhysicalDeviceExternalTensorPropertiesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceExternalTensorPropertiesARM)PortVulkanProcAddress("vkGetPhysicalDeviceExternalTensorPropertiesARM");
    loaded(physicalDevice, pExternalTensorInfo, pExternalTensorProperties);
}
VkResult VKAPI_CALL vkGetTensorOpaqueCaptureDescriptorDataARM(VkDevice device, const VkTensorCaptureDescriptorDataInfoARM* pInfo, void* pData)
{
    static PFN_vkGetTensorOpaqueCaptureDescriptorDataARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetTensorOpaqueCaptureDescriptorDataARM)PortVulkanProcAddress("vkGetTensorOpaqueCaptureDescriptorDataARM");
    return loaded(device, pInfo, pData);
}
VkResult VKAPI_CALL vkGetTensorViewOpaqueCaptureDescriptorDataARM(VkDevice device, const VkTensorViewCaptureDescriptorDataInfoARM* pInfo, void* pData)
{
    static PFN_vkGetTensorViewOpaqueCaptureDescriptorDataARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetTensorViewOpaqueCaptureDescriptorDataARM)PortVulkanProcAddress("vkGetTensorViewOpaqueCaptureDescriptorDataARM");
    return loaded(device, pInfo, pData);
}
void VKAPI_CALL vkGetShaderModuleIdentifierEXT(VkDevice device, VkShaderModule shaderModule, VkShaderModuleIdentifierEXT* pIdentifier)
{
    static PFN_vkGetShaderModuleIdentifierEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetShaderModuleIdentifierEXT)PortVulkanProcAddress("vkGetShaderModuleIdentifierEXT");
    loaded(device, shaderModule, pIdentifier);
}
void VKAPI_CALL vkGetShaderModuleCreateInfoIdentifierEXT(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, VkShaderModuleIdentifierEXT* pIdentifier)
{
    static PFN_vkGetShaderModuleCreateInfoIdentifierEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetShaderModuleCreateInfoIdentifierEXT)PortVulkanProcAddress("vkGetShaderModuleCreateInfoIdentifierEXT");
    loaded(device, pCreateInfo, pIdentifier);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceOpticalFlowImageFormatsNV(VkPhysicalDevice physicalDevice, const VkOpticalFlowImageFormatInfoNV* pOpticalFlowImageFormatInfo, uint32_t* pFormatCount, VkOpticalFlowImageFormatPropertiesNV* pImageFormatProperties)
{
    static PFN_vkGetPhysicalDeviceOpticalFlowImageFormatsNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceOpticalFlowImageFormatsNV)PortVulkanProcAddress("vkGetPhysicalDeviceOpticalFlowImageFormatsNV");
    return loaded(physicalDevice, pOpticalFlowImageFormatInfo, pFormatCount, pImageFormatProperties);
}
VkResult VKAPI_CALL vkCreateOpticalFlowSessionNV(VkDevice device, const VkOpticalFlowSessionCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkOpticalFlowSessionNV* pSession)
{
    static PFN_vkCreateOpticalFlowSessionNV loaded;
    if (!loaded)
        loaded = (PFN_vkCreateOpticalFlowSessionNV)PortVulkanProcAddress("vkCreateOpticalFlowSessionNV");
    return loaded(device, pCreateInfo, pAllocator, pSession);
}
void VKAPI_CALL vkDestroyOpticalFlowSessionNV(VkDevice device, VkOpticalFlowSessionNV session, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyOpticalFlowSessionNV loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyOpticalFlowSessionNV)PortVulkanProcAddress("vkDestroyOpticalFlowSessionNV");
    loaded(device, session, pAllocator);
}
VkResult VKAPI_CALL vkBindOpticalFlowSessionImageNV(VkDevice device, VkOpticalFlowSessionNV session, VkOpticalFlowSessionBindingPointNV bindingPoint, VkImageView view, VkImageLayout layout)
{
    static PFN_vkBindOpticalFlowSessionImageNV loaded;
    if (!loaded)
        loaded = (PFN_vkBindOpticalFlowSessionImageNV)PortVulkanProcAddress("vkBindOpticalFlowSessionImageNV");
    return loaded(device, session, bindingPoint, view, layout);
}
void VKAPI_CALL vkCmdOpticalFlowExecuteNV(VkCommandBuffer commandBuffer, VkOpticalFlowSessionNV session, const VkOpticalFlowExecuteInfoNV* pExecuteInfo)
{
    static PFN_vkCmdOpticalFlowExecuteNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdOpticalFlowExecuteNV)PortVulkanProcAddress("vkCmdOpticalFlowExecuteNV");
    loaded(commandBuffer, session, pExecuteInfo);
}
void VKAPI_CALL vkAntiLagUpdateAMD(VkDevice device, const VkAntiLagDataAMD* pData)
{
    static PFN_vkAntiLagUpdateAMD loaded;
    if (!loaded)
        loaded = (PFN_vkAntiLagUpdateAMD)PortVulkanProcAddress("vkAntiLagUpdateAMD");
    loaded(device, pData);
}
VkResult VKAPI_CALL vkCreateShadersEXT(VkDevice device, uint32_t createInfoCount, const VkShaderCreateInfoEXT* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkShaderEXT* pShaders)
{
    static PFN_vkCreateShadersEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateShadersEXT)PortVulkanProcAddress("vkCreateShadersEXT");
    return loaded(device, createInfoCount, pCreateInfos, pAllocator, pShaders);
}
void VKAPI_CALL vkDestroyShaderEXT(VkDevice device, VkShaderEXT shader, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyShaderEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyShaderEXT)PortVulkanProcAddress("vkDestroyShaderEXT");
    loaded(device, shader, pAllocator);
}
VkResult VKAPI_CALL vkGetShaderBinaryDataEXT(VkDevice device, VkShaderEXT shader, size_t* pDataSize, void* pData)
{
    static PFN_vkGetShaderBinaryDataEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetShaderBinaryDataEXT)PortVulkanProcAddress("vkGetShaderBinaryDataEXT");
    return loaded(device, shader, pDataSize, pData);
}
void VKAPI_CALL vkCmdBindShadersEXT(VkCommandBuffer commandBuffer, uint32_t stageCount, const VkShaderStageFlagBits* pStages, const VkShaderEXT* pShaders)
{
    static PFN_vkCmdBindShadersEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindShadersEXT)PortVulkanProcAddress("vkCmdBindShadersEXT");
    loaded(commandBuffer, stageCount, pStages, pShaders);
}
void VKAPI_CALL vkCmdSetDepthClampRangeEXT(VkCommandBuffer commandBuffer, VkDepthClampModeEXT depthClampMode, const VkDepthClampRangeEXT* pDepthClampRange)
{
    static PFN_vkCmdSetDepthClampRangeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetDepthClampRangeEXT)PortVulkanProcAddress("vkCmdSetDepthClampRangeEXT");
    loaded(commandBuffer, depthClampMode, pDepthClampRange);
}
VkResult VKAPI_CALL vkGetFramebufferTilePropertiesQCOM(VkDevice device, VkFramebuffer framebuffer, uint32_t* pPropertiesCount, VkTilePropertiesQCOM* pProperties)
{
    static PFN_vkGetFramebufferTilePropertiesQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkGetFramebufferTilePropertiesQCOM)PortVulkanProcAddress("vkGetFramebufferTilePropertiesQCOM");
    return loaded(device, framebuffer, pPropertiesCount, pProperties);
}
VkResult VKAPI_CALL vkGetDynamicRenderingTilePropertiesQCOM(VkDevice device, const VkRenderingInfo* pRenderingInfo, VkTilePropertiesQCOM* pProperties)
{
    static PFN_vkGetDynamicRenderingTilePropertiesQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkGetDynamicRenderingTilePropertiesQCOM)PortVulkanProcAddress("vkGetDynamicRenderingTilePropertiesQCOM");
    return loaded(device, pRenderingInfo, pProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceCooperativeVectorPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeVectorPropertiesNV* pProperties)
{
    static PFN_vkGetPhysicalDeviceCooperativeVectorPropertiesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceCooperativeVectorPropertiesNV)PortVulkanProcAddress("vkGetPhysicalDeviceCooperativeVectorPropertiesNV");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkConvertCooperativeVectorMatrixNV(VkDevice device, const VkConvertCooperativeVectorMatrixInfoNV* pInfo)
{
    static PFN_vkConvertCooperativeVectorMatrixNV loaded;
    if (!loaded)
        loaded = (PFN_vkConvertCooperativeVectorMatrixNV)PortVulkanProcAddress("vkConvertCooperativeVectorMatrixNV");
    return loaded(device, pInfo);
}
void VKAPI_CALL vkCmdConvertCooperativeVectorMatrixNV(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkConvertCooperativeVectorMatrixInfoNV* pInfos)
{
    static PFN_vkCmdConvertCooperativeVectorMatrixNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdConvertCooperativeVectorMatrixNV)PortVulkanProcAddress("vkCmdConvertCooperativeVectorMatrixNV");
    loaded(commandBuffer, infoCount, pInfos);
}
VkResult VKAPI_CALL vkSetLatencySleepModeNV(VkDevice device, VkSwapchainKHR swapchain, const VkLatencySleepModeInfoNV* pSleepModeInfo)
{
    static PFN_vkSetLatencySleepModeNV loaded;
    if (!loaded)
        loaded = (PFN_vkSetLatencySleepModeNV)PortVulkanProcAddress("vkSetLatencySleepModeNV");
    return loaded(device, swapchain, pSleepModeInfo);
}
VkResult VKAPI_CALL vkLatencySleepNV(VkDevice device, VkSwapchainKHR swapchain, const VkLatencySleepInfoNV* pSleepInfo)
{
    static PFN_vkLatencySleepNV loaded;
    if (!loaded)
        loaded = (PFN_vkLatencySleepNV)PortVulkanProcAddress("vkLatencySleepNV");
    return loaded(device, swapchain, pSleepInfo);
}
void VKAPI_CALL vkSetLatencyMarkerNV(VkDevice device, VkSwapchainKHR swapchain, const VkSetLatencyMarkerInfoNV* pLatencyMarkerInfo)
{
    static PFN_vkSetLatencyMarkerNV loaded;
    if (!loaded)
        loaded = (PFN_vkSetLatencyMarkerNV)PortVulkanProcAddress("vkSetLatencyMarkerNV");
    loaded(device, swapchain, pLatencyMarkerInfo);
}
void VKAPI_CALL vkGetLatencyTimingsNV(VkDevice device, VkSwapchainKHR swapchain, VkGetLatencyMarkerInfoNV* pLatencyMarkerInfo)
{
    static PFN_vkGetLatencyTimingsNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetLatencyTimingsNV)PortVulkanProcAddress("vkGetLatencyTimingsNV");
    loaded(device, swapchain, pLatencyMarkerInfo);
}
void VKAPI_CALL vkQueueNotifyOutOfBandNV(VkQueue queue, const VkOutOfBandQueueTypeInfoNV* pQueueTypeInfo)
{
    static PFN_vkQueueNotifyOutOfBandNV loaded;
    if (!loaded)
        loaded = (PFN_vkQueueNotifyOutOfBandNV)PortVulkanProcAddress("vkQueueNotifyOutOfBandNV");
    loaded(queue, pQueueTypeInfo);
}
VkResult VKAPI_CALL vkCreateDataGraphPipelinesARM(VkDevice device, VkDeferredOperationKHR deferredOperation, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkDataGraphPipelineCreateInfoARM* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    static PFN_vkCreateDataGraphPipelinesARM loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDataGraphPipelinesARM)PortVulkanProcAddress("vkCreateDataGraphPipelinesARM");
    return loaded(device, deferredOperation, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}
VkResult VKAPI_CALL vkCreateDataGraphPipelineSessionARM(VkDevice device, const VkDataGraphPipelineSessionCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDataGraphPipelineSessionARM* pSession)
{
    static PFN_vkCreateDataGraphPipelineSessionARM loaded;
    if (!loaded)
        loaded = (PFN_vkCreateDataGraphPipelineSessionARM)PortVulkanProcAddress("vkCreateDataGraphPipelineSessionARM");
    return loaded(device, pCreateInfo, pAllocator, pSession);
}
VkResult VKAPI_CALL vkGetDataGraphPipelineSessionBindPointRequirementsARM(VkDevice device, const VkDataGraphPipelineSessionBindPointRequirementsInfoARM* pInfo, uint32_t* pBindPointRequirementCount, VkDataGraphPipelineSessionBindPointRequirementARM* pBindPointRequirements)
{
    static PFN_vkGetDataGraphPipelineSessionBindPointRequirementsARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetDataGraphPipelineSessionBindPointRequirementsARM)PortVulkanProcAddress("vkGetDataGraphPipelineSessionBindPointRequirementsARM");
    return loaded(device, pInfo, pBindPointRequirementCount, pBindPointRequirements);
}
void VKAPI_CALL vkGetDataGraphPipelineSessionMemoryRequirementsARM(VkDevice device, const VkDataGraphPipelineSessionMemoryRequirementsInfoARM* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetDataGraphPipelineSessionMemoryRequirementsARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetDataGraphPipelineSessionMemoryRequirementsARM)PortVulkanProcAddress("vkGetDataGraphPipelineSessionMemoryRequirementsARM");
    loaded(device, pInfo, pMemoryRequirements);
}
VkResult VKAPI_CALL vkBindDataGraphPipelineSessionMemoryARM(VkDevice device, uint32_t bindInfoCount, const VkBindDataGraphPipelineSessionMemoryInfoARM* pBindInfos)
{
    static PFN_vkBindDataGraphPipelineSessionMemoryARM loaded;
    if (!loaded)
        loaded = (PFN_vkBindDataGraphPipelineSessionMemoryARM)PortVulkanProcAddress("vkBindDataGraphPipelineSessionMemoryARM");
    return loaded(device, bindInfoCount, pBindInfos);
}
void VKAPI_CALL vkDestroyDataGraphPipelineSessionARM(VkDevice device, VkDataGraphPipelineSessionARM session, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyDataGraphPipelineSessionARM loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyDataGraphPipelineSessionARM)PortVulkanProcAddress("vkDestroyDataGraphPipelineSessionARM");
    loaded(device, session, pAllocator);
}
void VKAPI_CALL vkCmdDispatchDataGraphARM(VkCommandBuffer commandBuffer, VkDataGraphPipelineSessionARM session, const VkDataGraphPipelineDispatchInfoARM* pInfo)
{
    static PFN_vkCmdDispatchDataGraphARM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDispatchDataGraphARM)PortVulkanProcAddress("vkCmdDispatchDataGraphARM");
    loaded(commandBuffer, session, pInfo);
}
VkResult VKAPI_CALL vkGetDataGraphPipelineAvailablePropertiesARM(VkDevice device, const VkDataGraphPipelineInfoARM* pPipelineInfo, uint32_t* pPropertiesCount, VkDataGraphPipelinePropertyARM* pProperties)
{
    static PFN_vkGetDataGraphPipelineAvailablePropertiesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetDataGraphPipelineAvailablePropertiesARM)PortVulkanProcAddress("vkGetDataGraphPipelineAvailablePropertiesARM");
    return loaded(device, pPipelineInfo, pPropertiesCount, pProperties);
}
VkResult VKAPI_CALL vkGetDataGraphPipelinePropertiesARM(VkDevice device, const VkDataGraphPipelineInfoARM* pPipelineInfo, uint32_t propertiesCount, VkDataGraphPipelinePropertyQueryResultARM* pProperties)
{
    static PFN_vkGetDataGraphPipelinePropertiesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetDataGraphPipelinePropertiesARM)PortVulkanProcAddress("vkGetDataGraphPipelinePropertiesARM");
    return loaded(device, pPipelineInfo, propertiesCount, pProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pQueueFamilyDataGraphPropertyCount, VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyDataGraphPropertiesARM");
    return loaded(physicalDevice, queueFamilyIndex, pQueueFamilyDataGraphPropertyCount, pQueueFamilyDataGraphProperties);
}
void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceQueueFamilyDataGraphProcessingEngineInfoARM* pQueueFamilyDataGraphProcessingEngineInfo, VkQueueFamilyDataGraphProcessingEnginePropertiesARM* pQueueFamilyDataGraphProcessingEngineProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyDataGraphProcessingEnginePropertiesARM");
    loaded(physicalDevice, pQueueFamilyDataGraphProcessingEngineInfo, pQueueFamilyDataGraphProcessingEngineProperties);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, const VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties, VkBaseOutStructure* pProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyDataGraphEngineOperationPropertiesARM");
    return loaded(physicalDevice, queueFamilyIndex, pQueueFamilyDataGraphProperties, pProperties);
}
void VKAPI_CALL vkCmdSetAttachmentFeedbackLoopEnableEXT(VkCommandBuffer commandBuffer, VkImageAspectFlags aspectMask)
{
    static PFN_vkCmdSetAttachmentFeedbackLoopEnableEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetAttachmentFeedbackLoopEnableEXT)PortVulkanProcAddress("vkCmdSetAttachmentFeedbackLoopEnableEXT");
    loaded(commandBuffer, aspectMask);
}
void VKAPI_CALL vkCmdBindTileMemoryQCOM(VkCommandBuffer commandBuffer, const VkTileMemoryBindInfoQCOM* pTileMemoryBindInfo)
{
    static PFN_vkCmdBindTileMemoryQCOM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBindTileMemoryQCOM)PortVulkanProcAddress("vkCmdBindTileMemoryQCOM");
    loaded(commandBuffer, pTileMemoryBindInfo);
}
void VKAPI_CALL vkCmdDecompressMemoryEXT(VkCommandBuffer commandBuffer, const VkDecompressMemoryInfoEXT* pDecompressMemoryInfoEXT)
{
    static PFN_vkCmdDecompressMemoryEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDecompressMemoryEXT)PortVulkanProcAddress("vkCmdDecompressMemoryEXT");
    loaded(commandBuffer, pDecompressMemoryInfoEXT);
}
void VKAPI_CALL vkCmdDecompressMemoryIndirectCountEXT(VkCommandBuffer commandBuffer, VkMemoryDecompressionMethodFlagsEXT decompressionMethod, VkDeviceAddress indirectCommandsAddress, VkDeviceAddress indirectCommandsCountAddress, uint32_t maxDecompressionCount, uint32_t stride)
{
    static PFN_vkCmdDecompressMemoryIndirectCountEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDecompressMemoryIndirectCountEXT)PortVulkanProcAddress("vkCmdDecompressMemoryIndirectCountEXT");
    loaded(commandBuffer, decompressionMethod, indirectCommandsAddress, indirectCommandsCountAddress, maxDecompressionCount, stride);
}
VkResult VKAPI_CALL vkCreateExternalComputeQueueNV(VkDevice device, const VkExternalComputeQueueCreateInfoNV* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkExternalComputeQueueNV* pExternalQueue)
{
    static PFN_vkCreateExternalComputeQueueNV loaded;
    if (!loaded)
        loaded = (PFN_vkCreateExternalComputeQueueNV)PortVulkanProcAddress("vkCreateExternalComputeQueueNV");
    return loaded(device, pCreateInfo, pAllocator, pExternalQueue);
}
void VKAPI_CALL vkDestroyExternalComputeQueueNV(VkDevice device, VkExternalComputeQueueNV externalQueue, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyExternalComputeQueueNV loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyExternalComputeQueueNV)PortVulkanProcAddress("vkDestroyExternalComputeQueueNV");
    loaded(device, externalQueue, pAllocator);
}
void VKAPI_CALL vkGetExternalComputeQueueDataNV(VkExternalComputeQueueNV externalQueue, VkExternalComputeQueueDataParamsNV* params, void* pData)
{
    static PFN_vkGetExternalComputeQueueDataNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetExternalComputeQueueDataNV)PortVulkanProcAddress("vkGetExternalComputeQueueDataNV");
    loaded(externalQueue, params, pData);
}
void VKAPI_CALL vkGetClusterAccelerationStructureBuildSizesNV(VkDevice device, const VkClusterAccelerationStructureInputInfoNV* pInfo, VkAccelerationStructureBuildSizesInfoKHR* pSizeInfo)
{
    static PFN_vkGetClusterAccelerationStructureBuildSizesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetClusterAccelerationStructureBuildSizesNV)PortVulkanProcAddress("vkGetClusterAccelerationStructureBuildSizesNV");
    loaded(device, pInfo, pSizeInfo);
}
void VKAPI_CALL vkCmdBuildClusterAccelerationStructureIndirectNV(VkCommandBuffer commandBuffer, const VkClusterAccelerationStructureCommandsInfoNV* pCommandInfos)
{
    static PFN_vkCmdBuildClusterAccelerationStructureIndirectNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBuildClusterAccelerationStructureIndirectNV)PortVulkanProcAddress("vkCmdBuildClusterAccelerationStructureIndirectNV");
    loaded(commandBuffer, pCommandInfos);
}
void VKAPI_CALL vkGetPartitionedAccelerationStructuresBuildSizesNV(VkDevice device, const VkPartitionedAccelerationStructureInstancesInputNV* pInfo, VkAccelerationStructureBuildSizesInfoKHR* pSizeInfo)
{
    static PFN_vkGetPartitionedAccelerationStructuresBuildSizesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPartitionedAccelerationStructuresBuildSizesNV)PortVulkanProcAddress("vkGetPartitionedAccelerationStructuresBuildSizesNV");
    loaded(device, pInfo, pSizeInfo);
}
void VKAPI_CALL vkCmdBuildPartitionedAccelerationStructuresNV(VkCommandBuffer commandBuffer, const VkBuildPartitionedAccelerationStructureInfoNV* pBuildInfo)
{
    static PFN_vkCmdBuildPartitionedAccelerationStructuresNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBuildPartitionedAccelerationStructuresNV)PortVulkanProcAddress("vkCmdBuildPartitionedAccelerationStructuresNV");
    loaded(commandBuffer, pBuildInfo);
}
void VKAPI_CALL vkGetGeneratedCommandsMemoryRequirementsEXT(VkDevice device, const VkGeneratedCommandsMemoryRequirementsInfoEXT* pInfo, VkMemoryRequirements2* pMemoryRequirements)
{
    static PFN_vkGetGeneratedCommandsMemoryRequirementsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetGeneratedCommandsMemoryRequirementsEXT)PortVulkanProcAddress("vkGetGeneratedCommandsMemoryRequirementsEXT");
    loaded(device, pInfo, pMemoryRequirements);
}
void VKAPI_CALL vkCmdPreprocessGeneratedCommandsEXT(VkCommandBuffer commandBuffer, const VkGeneratedCommandsInfoEXT* pGeneratedCommandsInfo, VkCommandBuffer stateCommandBuffer)
{
    static PFN_vkCmdPreprocessGeneratedCommandsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdPreprocessGeneratedCommandsEXT)PortVulkanProcAddress("vkCmdPreprocessGeneratedCommandsEXT");
    loaded(commandBuffer, pGeneratedCommandsInfo, stateCommandBuffer);
}
void VKAPI_CALL vkCmdExecuteGeneratedCommandsEXT(VkCommandBuffer commandBuffer, VkBool32 isPreprocessed, const VkGeneratedCommandsInfoEXT* pGeneratedCommandsInfo)
{
    static PFN_vkCmdExecuteGeneratedCommandsEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdExecuteGeneratedCommandsEXT)PortVulkanProcAddress("vkCmdExecuteGeneratedCommandsEXT");
    loaded(commandBuffer, isPreprocessed, pGeneratedCommandsInfo);
}
VkResult VKAPI_CALL vkCreateIndirectCommandsLayoutEXT(VkDevice device, const VkIndirectCommandsLayoutCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkIndirectCommandsLayoutEXT* pIndirectCommandsLayout)
{
    static PFN_vkCreateIndirectCommandsLayoutEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateIndirectCommandsLayoutEXT)PortVulkanProcAddress("vkCreateIndirectCommandsLayoutEXT");
    return loaded(device, pCreateInfo, pAllocator, pIndirectCommandsLayout);
}
void VKAPI_CALL vkDestroyIndirectCommandsLayoutEXT(VkDevice device, VkIndirectCommandsLayoutEXT indirectCommandsLayout, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyIndirectCommandsLayoutEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyIndirectCommandsLayoutEXT)PortVulkanProcAddress("vkDestroyIndirectCommandsLayoutEXT");
    loaded(device, indirectCommandsLayout, pAllocator);
}
VkResult VKAPI_CALL vkCreateIndirectExecutionSetEXT(VkDevice device, const VkIndirectExecutionSetCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkIndirectExecutionSetEXT* pIndirectExecutionSet)
{
    static PFN_vkCreateIndirectExecutionSetEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCreateIndirectExecutionSetEXT)PortVulkanProcAddress("vkCreateIndirectExecutionSetEXT");
    return loaded(device, pCreateInfo, pAllocator, pIndirectExecutionSet);
}
void VKAPI_CALL vkDestroyIndirectExecutionSetEXT(VkDevice device, VkIndirectExecutionSetEXT indirectExecutionSet, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyIndirectExecutionSetEXT loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyIndirectExecutionSetEXT)PortVulkanProcAddress("vkDestroyIndirectExecutionSetEXT");
    loaded(device, indirectExecutionSet, pAllocator);
}
void VKAPI_CALL vkUpdateIndirectExecutionSetPipelineEXT(VkDevice device, VkIndirectExecutionSetEXT indirectExecutionSet, uint32_t executionSetWriteCount, const VkWriteIndirectExecutionSetPipelineEXT* pExecutionSetWrites)
{
    static PFN_vkUpdateIndirectExecutionSetPipelineEXT loaded;
    if (!loaded)
        loaded = (PFN_vkUpdateIndirectExecutionSetPipelineEXT)PortVulkanProcAddress("vkUpdateIndirectExecutionSetPipelineEXT");
    loaded(device, indirectExecutionSet, executionSetWriteCount, pExecutionSetWrites);
}
void VKAPI_CALL vkUpdateIndirectExecutionSetShaderEXT(VkDevice device, VkIndirectExecutionSetEXT indirectExecutionSet, uint32_t executionSetWriteCount, const VkWriteIndirectExecutionSetShaderEXT* pExecutionSetWrites)
{
    static PFN_vkUpdateIndirectExecutionSetShaderEXT loaded;
    if (!loaded)
        loaded = (PFN_vkUpdateIndirectExecutionSetShaderEXT)PortVulkanProcAddress("vkUpdateIndirectExecutionSetShaderEXT");
    loaded(device, indirectExecutionSet, executionSetWriteCount, pExecutionSetWrites);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkCooperativeMatrixFlexibleDimensionsPropertiesNV* pProperties)
{
    static PFN_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV)PortVulkanProcAddress("vkGetPhysicalDeviceCooperativeMatrixFlexibleDimensionsPropertiesNV");
    return loaded(physicalDevice, pPropertyCount, pProperties);
}
VkResult VKAPI_CALL vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, uint32_t* pCounterCount, VkPerformanceCounterARM* pCounters, VkPerformanceCounterDescriptionARM* pCounterDescriptions)
{
    static PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM loaded;
    if (!loaded)
        loaded = (PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM)PortVulkanProcAddress("vkEnumeratePhysicalDeviceQueueFamilyPerformanceCountersByRegionARM");
    return loaded(physicalDevice, queueFamilyIndex, pCounterCount, pCounters, pCounterDescriptions);
}
VkResult VKAPI_CALL vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM(VkPhysicalDevice physicalDevice, uint32_t* pDescriptionCount, VkShaderInstrumentationMetricDescriptionARM* pDescriptions)
{
    static PFN_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM loaded;
    if (!loaded)
        loaded = (PFN_vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM)PortVulkanProcAddress("vkEnumeratePhysicalDeviceShaderInstrumentationMetricsARM");
    return loaded(physicalDevice, pDescriptionCount, pDescriptions);
}
VkResult VKAPI_CALL vkCreateShaderInstrumentationARM(VkDevice device, const VkShaderInstrumentationCreateInfoARM* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderInstrumentationARM* pInstrumentation)
{
    static PFN_vkCreateShaderInstrumentationARM loaded;
    if (!loaded)
        loaded = (PFN_vkCreateShaderInstrumentationARM)PortVulkanProcAddress("vkCreateShaderInstrumentationARM");
    return loaded(device, pCreateInfo, pAllocator, pInstrumentation);
}
void VKAPI_CALL vkDestroyShaderInstrumentationARM(VkDevice device, VkShaderInstrumentationARM instrumentation, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyShaderInstrumentationARM loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyShaderInstrumentationARM)PortVulkanProcAddress("vkDestroyShaderInstrumentationARM");
    loaded(device, instrumentation, pAllocator);
}
void VKAPI_CALL vkCmdBeginShaderInstrumentationARM(VkCommandBuffer commandBuffer, VkShaderInstrumentationARM instrumentation)
{
    static PFN_vkCmdBeginShaderInstrumentationARM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginShaderInstrumentationARM)PortVulkanProcAddress("vkCmdBeginShaderInstrumentationARM");
    loaded(commandBuffer, instrumentation);
}
void VKAPI_CALL vkCmdEndShaderInstrumentationARM(VkCommandBuffer commandBuffer)
{
    static PFN_vkCmdEndShaderInstrumentationARM loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndShaderInstrumentationARM)PortVulkanProcAddress("vkCmdEndShaderInstrumentationARM");
    loaded(commandBuffer);
}
VkResult VKAPI_CALL vkGetShaderInstrumentationValuesARM(VkDevice device, VkShaderInstrumentationARM instrumentation, uint32_t* pMetricBlockCount, void* pMetricValues, VkShaderInstrumentationValuesFlagsARM flags)
{
    static PFN_vkGetShaderInstrumentationValuesARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetShaderInstrumentationValuesARM)PortVulkanProcAddress("vkGetShaderInstrumentationValuesARM");
    return loaded(device, instrumentation, pMetricBlockCount, pMetricValues, flags);
}
void VKAPI_CALL vkClearShaderInstrumentationMetricsARM(VkDevice device, VkShaderInstrumentationARM instrumentation)
{
    static PFN_vkClearShaderInstrumentationMetricsARM loaded;
    if (!loaded)
        loaded = (PFN_vkClearShaderInstrumentationMetricsARM)PortVulkanProcAddress("vkClearShaderInstrumentationMetricsARM");
    loaded(device, instrumentation);
}
void VKAPI_CALL vkCmdEndRendering2EXT(VkCommandBuffer commandBuffer, const VkRenderingEndInfoKHR* pRenderingEndInfo)
{
    static PFN_vkCmdEndRendering2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdEndRendering2EXT)PortVulkanProcAddress("vkCmdEndRendering2EXT");
    loaded(commandBuffer, pRenderingEndInfo);
}
void VKAPI_CALL vkCmdBeginCustomResolveEXT(VkCommandBuffer commandBuffer, const VkBeginCustomResolveInfoEXT* pBeginCustomResolveInfo)
{
    static PFN_vkCmdBeginCustomResolveEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBeginCustomResolveEXT)PortVulkanProcAddress("vkCmdBeginCustomResolveEXT");
    loaded(commandBuffer, pBeginCustomResolveInfo);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, const VkQueueFamilyDataGraphPropertiesARM* pQueueFamilyDataGraphProperties, const VkDataGraphOpticalFlowImageFormatInfoARM* pOpticalFlowImageFormatInfo, uint32_t* pFormatCount, VkDataGraphOpticalFlowImageFormatPropertiesARM* pImageFormatProperties)
{
    static PFN_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM)PortVulkanProcAddress("vkGetPhysicalDeviceQueueFamilyDataGraphOpticalFlowImageFormatsARM");
    return loaded(physicalDevice, queueFamilyIndex, pQueueFamilyDataGraphProperties, pOpticalFlowImageFormatInfo, pFormatCount, pImageFormatProperties);
}
void VKAPI_CALL vkCmdSetComputeOccupancyPriorityNV(VkCommandBuffer commandBuffer, const VkComputeOccupancyPriorityParametersNV* pParameters)
{
    static PFN_vkCmdSetComputeOccupancyPriorityNV loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetComputeOccupancyPriorityNV)PortVulkanProcAddress("vkCmdSetComputeOccupancyPriorityNV");
    loaded(commandBuffer, pParameters);
}
void VKAPI_CALL vkCmdSetPrimitiveRestartIndexEXT(VkCommandBuffer commandBuffer, uint32_t primitiveRestartIndex)
{
    static PFN_vkCmdSetPrimitiveRestartIndexEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetPrimitiveRestartIndexEXT)PortVulkanProcAddress("vkCmdSetPrimitiveRestartIndexEXT");
    loaded(commandBuffer, primitiveRestartIndex);
}
VkResult VKAPI_CALL vkCreateAccelerationStructureKHR(VkDevice device, const VkAccelerationStructureCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkAccelerationStructureKHR* pAccelerationStructure)
{
    static PFN_vkCreateAccelerationStructureKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateAccelerationStructureKHR)PortVulkanProcAddress("vkCreateAccelerationStructureKHR");
    return loaded(device, pCreateInfo, pAllocator, pAccelerationStructure);
}
void VKAPI_CALL vkDestroyAccelerationStructureKHR(VkDevice device, VkAccelerationStructureKHR accelerationStructure, const VkAllocationCallbacks* pAllocator)
{
    static PFN_vkDestroyAccelerationStructureKHR loaded;
    if (!loaded)
        loaded = (PFN_vkDestroyAccelerationStructureKHR)PortVulkanProcAddress("vkDestroyAccelerationStructureKHR");
    loaded(device, accelerationStructure, pAllocator);
}
void VKAPI_CALL vkCmdBuildAccelerationStructuresKHR(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR* pInfos, const VkAccelerationStructureBuildRangeInfoKHR* const* ppBuildRangeInfos)
{
    static PFN_vkCmdBuildAccelerationStructuresKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBuildAccelerationStructuresKHR)PortVulkanProcAddress("vkCmdBuildAccelerationStructuresKHR");
    loaded(commandBuffer, infoCount, pInfos, ppBuildRangeInfos);
}
void VKAPI_CALL vkCmdBuildAccelerationStructuresIndirectKHR(VkCommandBuffer commandBuffer, uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR* pInfos, const VkDeviceAddress* pIndirectDeviceAddresses, const uint32_t* pIndirectStrides, const uint32_t* const* ppMaxPrimitiveCounts)
{
    static PFN_vkCmdBuildAccelerationStructuresIndirectKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdBuildAccelerationStructuresIndirectKHR)PortVulkanProcAddress("vkCmdBuildAccelerationStructuresIndirectKHR");
    loaded(commandBuffer, infoCount, pInfos, pIndirectDeviceAddresses, pIndirectStrides, ppMaxPrimitiveCounts);
}
VkResult VKAPI_CALL vkBuildAccelerationStructuresKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR* pInfos, const VkAccelerationStructureBuildRangeInfoKHR* const* ppBuildRangeInfos)
{
    static PFN_vkBuildAccelerationStructuresKHR loaded;
    if (!loaded)
        loaded = (PFN_vkBuildAccelerationStructuresKHR)PortVulkanProcAddress("vkBuildAccelerationStructuresKHR");
    return loaded(device, deferredOperation, infoCount, pInfos, ppBuildRangeInfos);
}
VkResult VKAPI_CALL vkCopyAccelerationStructureKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyAccelerationStructureInfoKHR* pInfo)
{
    static PFN_vkCopyAccelerationStructureKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCopyAccelerationStructureKHR)PortVulkanProcAddress("vkCopyAccelerationStructureKHR");
    return loaded(device, deferredOperation, pInfo);
}
VkResult VKAPI_CALL vkCopyAccelerationStructureToMemoryKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyAccelerationStructureToMemoryInfoKHR* pInfo)
{
    static PFN_vkCopyAccelerationStructureToMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCopyAccelerationStructureToMemoryKHR)PortVulkanProcAddress("vkCopyAccelerationStructureToMemoryKHR");
    return loaded(device, deferredOperation, pInfo);
}
VkResult VKAPI_CALL vkCopyMemoryToAccelerationStructureKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, const VkCopyMemoryToAccelerationStructureInfoKHR* pInfo)
{
    static PFN_vkCopyMemoryToAccelerationStructureKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCopyMemoryToAccelerationStructureKHR)PortVulkanProcAddress("vkCopyMemoryToAccelerationStructureKHR");
    return loaded(device, deferredOperation, pInfo);
}
VkResult VKAPI_CALL vkWriteAccelerationStructuresPropertiesKHR(VkDevice device, uint32_t accelerationStructureCount, const VkAccelerationStructureKHR* pAccelerationStructures, VkQueryType queryType, size_t dataSize, void* pData, size_t stride)
{
    static PFN_vkWriteAccelerationStructuresPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkWriteAccelerationStructuresPropertiesKHR)PortVulkanProcAddress("vkWriteAccelerationStructuresPropertiesKHR");
    return loaded(device, accelerationStructureCount, pAccelerationStructures, queryType, dataSize, pData, stride);
}
void VKAPI_CALL vkCmdCopyAccelerationStructureKHR(VkCommandBuffer commandBuffer, const VkCopyAccelerationStructureInfoKHR* pInfo)
{
    static PFN_vkCmdCopyAccelerationStructureKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyAccelerationStructureKHR)PortVulkanProcAddress("vkCmdCopyAccelerationStructureKHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdCopyAccelerationStructureToMemoryKHR(VkCommandBuffer commandBuffer, const VkCopyAccelerationStructureToMemoryInfoKHR* pInfo)
{
    static PFN_vkCmdCopyAccelerationStructureToMemoryKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyAccelerationStructureToMemoryKHR)PortVulkanProcAddress("vkCmdCopyAccelerationStructureToMemoryKHR");
    loaded(commandBuffer, pInfo);
}
void VKAPI_CALL vkCmdCopyMemoryToAccelerationStructureKHR(VkCommandBuffer commandBuffer, const VkCopyMemoryToAccelerationStructureInfoKHR* pInfo)
{
    static PFN_vkCmdCopyMemoryToAccelerationStructureKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdCopyMemoryToAccelerationStructureKHR)PortVulkanProcAddress("vkCmdCopyMemoryToAccelerationStructureKHR");
    loaded(commandBuffer, pInfo);
}
VkDeviceAddress VKAPI_CALL vkGetAccelerationStructureDeviceAddressKHR(VkDevice device, const VkAccelerationStructureDeviceAddressInfoKHR* pInfo)
{
    static PFN_vkGetAccelerationStructureDeviceAddressKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetAccelerationStructureDeviceAddressKHR)PortVulkanProcAddress("vkGetAccelerationStructureDeviceAddressKHR");
    return loaded(device, pInfo);
}
void VKAPI_CALL vkCmdWriteAccelerationStructuresPropertiesKHR(VkCommandBuffer commandBuffer, uint32_t accelerationStructureCount, const VkAccelerationStructureKHR* pAccelerationStructures, VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery)
{
    static PFN_vkCmdWriteAccelerationStructuresPropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdWriteAccelerationStructuresPropertiesKHR)PortVulkanProcAddress("vkCmdWriteAccelerationStructuresPropertiesKHR");
    loaded(commandBuffer, accelerationStructureCount, pAccelerationStructures, queryType, queryPool, firstQuery);
}
void VKAPI_CALL vkGetDeviceAccelerationStructureCompatibilityKHR(VkDevice device, const VkAccelerationStructureVersionInfoKHR* pVersionInfo, VkAccelerationStructureCompatibilityKHR* pCompatibility)
{
    static PFN_vkGetDeviceAccelerationStructureCompatibilityKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceAccelerationStructureCompatibilityKHR)PortVulkanProcAddress("vkGetDeviceAccelerationStructureCompatibilityKHR");
    loaded(device, pVersionInfo, pCompatibility);
}
void VKAPI_CALL vkGetAccelerationStructureBuildSizesKHR(VkDevice device, VkAccelerationStructureBuildTypeKHR buildType, const VkAccelerationStructureBuildGeometryInfoKHR* pBuildInfo, const uint32_t* pMaxPrimitiveCounts, VkAccelerationStructureBuildSizesInfoKHR* pSizeInfo)
{
    static PFN_vkGetAccelerationStructureBuildSizesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetAccelerationStructureBuildSizesKHR)PortVulkanProcAddress("vkGetAccelerationStructureBuildSizesKHR");
    loaded(device, buildType, pBuildInfo, pMaxPrimitiveCounts, pSizeInfo);
}
void VKAPI_CALL vkCmdTraceRaysKHR(VkCommandBuffer commandBuffer, const VkStridedDeviceAddressRegionKHR* pRaygenShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pMissShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pHitShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pCallableShaderBindingTable, uint32_t width, uint32_t height, uint32_t depth)
{
    static PFN_vkCmdTraceRaysKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdTraceRaysKHR)PortVulkanProcAddress("vkCmdTraceRaysKHR");
    loaded(commandBuffer, pRaygenShaderBindingTable, pMissShaderBindingTable, pHitShaderBindingTable, pCallableShaderBindingTable, width, height, depth);
}
VkResult VKAPI_CALL vkCreateRayTracingPipelinesKHR(VkDevice device, VkDeferredOperationKHR deferredOperation, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkRayTracingPipelineCreateInfoKHR* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
    static PFN_vkCreateRayTracingPipelinesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateRayTracingPipelinesKHR)PortVulkanProcAddress("vkCreateRayTracingPipelinesKHR");
    return loaded(device, deferredOperation, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
}
VkResult VKAPI_CALL vkGetRayTracingCaptureReplayShaderGroupHandlesKHR(VkDevice device, VkPipeline pipeline, uint32_t firstGroup, uint32_t groupCount, size_t dataSize, void* pData)
{
    static PFN_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR)PortVulkanProcAddress("vkGetRayTracingCaptureReplayShaderGroupHandlesKHR");
    return loaded(device, pipeline, firstGroup, groupCount, dataSize, pData);
}
void VKAPI_CALL vkCmdTraceRaysIndirectKHR(VkCommandBuffer commandBuffer, const VkStridedDeviceAddressRegionKHR* pRaygenShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pMissShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pHitShaderBindingTable, const VkStridedDeviceAddressRegionKHR* pCallableShaderBindingTable, VkDeviceAddress indirectDeviceAddress)
{
    static PFN_vkCmdTraceRaysIndirectKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdTraceRaysIndirectKHR)PortVulkanProcAddress("vkCmdTraceRaysIndirectKHR");
    loaded(commandBuffer, pRaygenShaderBindingTable, pMissShaderBindingTable, pHitShaderBindingTable, pCallableShaderBindingTable, indirectDeviceAddress);
}
VkDeviceSize VKAPI_CALL vkGetRayTracingShaderGroupStackSizeKHR(VkDevice device, VkPipeline pipeline, uint32_t group, VkShaderGroupShaderKHR groupShader)
{
    static PFN_vkGetRayTracingShaderGroupStackSizeKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetRayTracingShaderGroupStackSizeKHR)PortVulkanProcAddress("vkGetRayTracingShaderGroupStackSizeKHR");
    return loaded(device, pipeline, group, groupShader);
}
void VKAPI_CALL vkCmdSetRayTracingPipelineStackSizeKHR(VkCommandBuffer commandBuffer, uint32_t pipelineStackSize)
{
    static PFN_vkCmdSetRayTracingPipelineStackSizeKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCmdSetRayTracingPipelineStackSizeKHR)PortVulkanProcAddress("vkCmdSetRayTracingPipelineStackSizeKHR");
    loaded(commandBuffer, pipelineStackSize);
}
void VKAPI_CALL vkCmdDrawMeshTasksEXT(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ)
{
    static PFN_vkCmdDrawMeshTasksEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksEXT)PortVulkanProcAddress("vkCmdDrawMeshTasksEXT");
    loaded(commandBuffer, groupCountX, groupCountY, groupCountZ);
}
void VKAPI_CALL vkCmdDrawMeshTasksIndirectEXT(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride)
{
    static PFN_vkCmdDrawMeshTasksIndirectEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksIndirectEXT)PortVulkanProcAddress("vkCmdDrawMeshTasksIndirectEXT");
    loaded(commandBuffer, buffer, offset, drawCount, stride);
}
void VKAPI_CALL vkCmdDrawMeshTasksIndirectCountEXT(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride)
{
    static PFN_vkCmdDrawMeshTasksIndirectCountEXT loaded;
    if (!loaded)
        loaded = (PFN_vkCmdDrawMeshTasksIndirectCountEXT)PortVulkanProcAddress("vkCmdDrawMeshTasksIndirectCountEXT");
    loaded(commandBuffer, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
}
VkResult VKAPI_CALL vkCreateWin32SurfaceKHR(VkInstance instance, const VkWin32SurfaceCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface)
{
    static PFN_vkCreateWin32SurfaceKHR loaded;
    if (!loaded)
        loaded = (PFN_vkCreateWin32SurfaceKHR)PortVulkanProcAddress("vkCreateWin32SurfaceKHR");
    return loaded(instance, pCreateInfo, pAllocator, pSurface);
}
VkBool32 VKAPI_CALL vkGetPhysicalDeviceWin32PresentationSupportKHR(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex)
{
    static PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR)PortVulkanProcAddress("vkGetPhysicalDeviceWin32PresentationSupportKHR");
    return loaded(physicalDevice, queueFamilyIndex);
}
VkResult VKAPI_CALL vkGetMemoryWin32HandleKHR(VkDevice device, const VkMemoryGetWin32HandleInfoKHR* pGetWin32HandleInfo, HANDLE* pHandle)
{
    static PFN_vkGetMemoryWin32HandleKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryWin32HandleKHR)PortVulkanProcAddress("vkGetMemoryWin32HandleKHR");
    return loaded(device, pGetWin32HandleInfo, pHandle);
}
VkResult VKAPI_CALL vkGetMemoryWin32HandlePropertiesKHR(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, HANDLE handle, VkMemoryWin32HandlePropertiesKHR* pMemoryWin32HandleProperties)
{
    static PFN_vkGetMemoryWin32HandlePropertiesKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryWin32HandlePropertiesKHR)PortVulkanProcAddress("vkGetMemoryWin32HandlePropertiesKHR");
    return loaded(device, handleType, handle, pMemoryWin32HandleProperties);
}
VkResult VKAPI_CALL vkImportSemaphoreWin32HandleKHR(VkDevice device, const VkImportSemaphoreWin32HandleInfoKHR* pImportSemaphoreWin32HandleInfo)
{
    static PFN_vkImportSemaphoreWin32HandleKHR loaded;
    if (!loaded)
        loaded = (PFN_vkImportSemaphoreWin32HandleKHR)PortVulkanProcAddress("vkImportSemaphoreWin32HandleKHR");
    return loaded(device, pImportSemaphoreWin32HandleInfo);
}
VkResult VKAPI_CALL vkGetSemaphoreWin32HandleKHR(VkDevice device, const VkSemaphoreGetWin32HandleInfoKHR* pGetWin32HandleInfo, HANDLE* pHandle)
{
    static PFN_vkGetSemaphoreWin32HandleKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetSemaphoreWin32HandleKHR)PortVulkanProcAddress("vkGetSemaphoreWin32HandleKHR");
    return loaded(device, pGetWin32HandleInfo, pHandle);
}
VkResult VKAPI_CALL vkImportFenceWin32HandleKHR(VkDevice device, const VkImportFenceWin32HandleInfoKHR* pImportFenceWin32HandleInfo)
{
    static PFN_vkImportFenceWin32HandleKHR loaded;
    if (!loaded)
        loaded = (PFN_vkImportFenceWin32HandleKHR)PortVulkanProcAddress("vkImportFenceWin32HandleKHR");
    return loaded(device, pImportFenceWin32HandleInfo);
}
VkResult VKAPI_CALL vkGetFenceWin32HandleKHR(VkDevice device, const VkFenceGetWin32HandleInfoKHR* pGetWin32HandleInfo, HANDLE* pHandle)
{
    static PFN_vkGetFenceWin32HandleKHR loaded;
    if (!loaded)
        loaded = (PFN_vkGetFenceWin32HandleKHR)PortVulkanProcAddress("vkGetFenceWin32HandleKHR");
    return loaded(device, pGetWin32HandleInfo, pHandle);
}
VkResult VKAPI_CALL vkGetMemoryWin32HandleNV(VkDevice device, VkDeviceMemory memory, VkExternalMemoryHandleTypeFlagsNV handleType, HANDLE* pHandle)
{
    static PFN_vkGetMemoryWin32HandleNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetMemoryWin32HandleNV)PortVulkanProcAddress("vkGetMemoryWin32HandleNV");
    return loaded(device, memory, handleType, pHandle);
}
VkResult VKAPI_CALL vkGetPhysicalDeviceSurfacePresentModes2EXT(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes)
{
    static PFN_vkGetPhysicalDeviceSurfacePresentModes2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetPhysicalDeviceSurfacePresentModes2EXT)PortVulkanProcAddress("vkGetPhysicalDeviceSurfacePresentModes2EXT");
    return loaded(physicalDevice, pSurfaceInfo, pPresentModeCount, pPresentModes);
}
VkResult VKAPI_CALL vkAcquireFullScreenExclusiveModeEXT(VkDevice device, VkSwapchainKHR swapchain)
{
    static PFN_vkAcquireFullScreenExclusiveModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkAcquireFullScreenExclusiveModeEXT)PortVulkanProcAddress("vkAcquireFullScreenExclusiveModeEXT");
    return loaded(device, swapchain);
}
VkResult VKAPI_CALL vkReleaseFullScreenExclusiveModeEXT(VkDevice device, VkSwapchainKHR swapchain)
{
    static PFN_vkReleaseFullScreenExclusiveModeEXT loaded;
    if (!loaded)
        loaded = (PFN_vkReleaseFullScreenExclusiveModeEXT)PortVulkanProcAddress("vkReleaseFullScreenExclusiveModeEXT");
    return loaded(device, swapchain);
}
VkResult VKAPI_CALL vkGetDeviceGroupSurfacePresentModes2EXT(VkDevice device, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, VkDeviceGroupPresentModeFlagsKHR* pModes)
{
    static PFN_vkGetDeviceGroupSurfacePresentModes2EXT loaded;
    if (!loaded)
        loaded = (PFN_vkGetDeviceGroupSurfacePresentModes2EXT)PortVulkanProcAddress("vkGetDeviceGroupSurfacePresentModes2EXT");
    return loaded(device, pSurfaceInfo, pModes);
}
VkResult VKAPI_CALL vkAcquireWinrtDisplayNV(VkPhysicalDevice physicalDevice, VkDisplayKHR display)
{
    static PFN_vkAcquireWinrtDisplayNV loaded;
    if (!loaded)
        loaded = (PFN_vkAcquireWinrtDisplayNV)PortVulkanProcAddress("vkAcquireWinrtDisplayNV");
    return loaded(physicalDevice, display);
}
VkResult VKAPI_CALL vkGetWinrtDisplayNV(VkPhysicalDevice physicalDevice, uint32_t deviceRelativeId, VkDisplayKHR* pDisplay)
{
    static PFN_vkGetWinrtDisplayNV loaded;
    if (!loaded)
        loaded = (PFN_vkGetWinrtDisplayNV)PortVulkanProcAddress("vkGetWinrtDisplayNV");
    return loaded(physicalDevice, deviceRelativeId, pDisplay);
}
}
