#include "panvk_bifrost_patch.h"

extern void _exit(int status);
extern int printf(const char *fmt, ...);
extern long write(int fd, const void *buf, size_t count);

static void fail(int code)
{
    printf("FAIL code=%d\n", code);
    _exit(code);
}

#define CHECK(cond, code) do { if (!(cond)) fail(code); } while (0)

struct DummyUnknownStruct {
    VkStructureType sType;
    void *pNext;
    uint32_t payload;
};

static void test_needs_shim(void)
{
    CHECK(panvk_bifrost_needs_shim(0x13B5U, VK_MAKE_API_VERSION(0, 1, 4, 363), VK_TRUE, VK_FALSE) == true, 10);
    CHECK(panvk_bifrost_needs_shim(0x13B5U, VK_MAKE_API_VERSION(0, 1, 3, 280), VK_TRUE, VK_FALSE) == true, 11);
    CHECK(panvk_bifrost_needs_shim(0x13B5U, VK_MAKE_API_VERSION(0, 1, 4, 363), VK_TRUE, VK_TRUE) == false, 12);
    CHECK(panvk_bifrost_needs_shim(0x13B5U, VK_MAKE_API_VERSION(0, 1, 1, 131), VK_TRUE, VK_FALSE) == false, 13);
    CHECK(panvk_bifrost_needs_shim(0x13B5U, VK_MAKE_API_VERSION(0, 1, 4, 363), VK_FALSE, VK_FALSE) == false, 14);
    CHECK(panvk_bifrost_needs_shim(0x5143U, VK_MAKE_API_VERSION(0, 1, 4, 363), VK_TRUE, VK_FALSE) == false, 15);
}

static void test_patch_features2(void)
{
    VkPhysicalDeviceDescriptorIndexingFeatures di;
    VkPhysicalDeviceVulkan12Features v12;
    VkPhysicalDeviceFeatures2 f2;

    memset(&di, 0, sizeof(di));
    memset(&v12, 0, sizeof(v12));
    memset(&f2, 0, sizeof(f2));

    di.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    di.pNext = NULL;

    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v12.pNext = &di;
    v12.runtimeDescriptorArray = VK_TRUE;

    f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f2.pNext = &v12;

    panvk_bifrost_patch_features2(&f2);

    CHECK(v12.descriptorIndexing == VK_TRUE, 20);
    CHECK(v12.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE, 21);
    CHECK(v12.descriptorBindingUpdateUnusedWhilePending == VK_TRUE, 22);
    CHECK(v12.descriptorBindingPartiallyBound == VK_TRUE, 23);
    CHECK(v12.runtimeDescriptorArray == VK_TRUE, 24);
    CHECK(v12.descriptorBindingStorageImageUpdateAfterBind == VK_FALSE, 25);

    CHECK(di.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE, 26);
    CHECK(di.descriptorBindingUpdateUnusedWhilePending == VK_TRUE, 27);
    CHECK(di.descriptorBindingPartiallyBound == VK_TRUE, 28);
    CHECK(di.descriptorBindingStorageBufferUpdateAfterBind == VK_FALSE, 29);
}

static void test_patch_properties2(void)
{
    VkPhysicalDeviceDescriptorIndexingProperties pdi;
    VkPhysicalDeviceVulkan12Properties p12;
    VkPhysicalDeviceProperties2 props2;

    memset(&pdi, 0, sizeof(pdi));
    memset(&p12, 0, sizeof(p12));
    memset(&props2, 0, sizeof(props2));

    pdi.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES;
    p12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
    p12.pNext = &pdi;
    props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    props2.pNext = &p12;

    panvk_bifrost_patch_properties2(&props2);

    CHECK(p12.maxUpdateAfterBindDescriptorsInAllPools == 65535U, 30);
    CHECK(p12.maxPerStageDescriptorUpdateAfterBindSamplers == 65535U, 31);
    CHECK(p12.maxPerStageDescriptorUpdateAfterBindSampledImages == 65535U, 32);
    CHECK(p12.maxDescriptorSetUpdateAfterBindSamplers == 65535U, 33);
    CHECK(p12.maxDescriptorSetUpdateAfterBindSampledImages == 65535U, 34);
    CHECK(p12.maxDescriptorSetUpdateAfterBindUniformBuffers == 223U, 35);
    CHECK(p12.maxDescriptorSetUpdateAfterBindStorageBuffers == 4096U, 36);
    CHECK(p12.maxDescriptorSetUpdateAfterBindStorageImages == 256U, 37);
    CHECK(p12.maxDescriptorSetUpdateAfterBindInputAttachments == 9U, 38);
    CHECK(p12.maxDescriptorSetUpdateAfterBindUniformBuffersDynamic == 16U, 39);
    CHECK(p12.maxDescriptorSetUpdateAfterBindStorageBuffersDynamic == 8U, 40);

    CHECK(pdi.maxDescriptorSetUpdateAfterBindSamplers == 65535U, 41);
    CHECK(pdi.maxDescriptorSetUpdateAfterBindSampledImages == 65535U, 42);

    p12.maxDescriptorSetUpdateAfterBindSamplers = 1048576U;
    p12.maxPerStageDescriptorUpdateAfterBindSamplers = 1048576U;
    panvk_bifrost_patch_properties2(&props2);
    CHECK(p12.maxPerStageDescriptorUpdateAfterBindSamplers == 1048576U, 43);
}

static void test_sanitize_cloned_chain(void)
{
    VkPhysicalDeviceVulkan12Features v12;
    VkPhysicalDeviceVulkan11Features v11;
    VkPhysicalDeviceFeatures2 f2;
    const char *exts[3] = {
        "VK_KHR_swapchain",
        "VK_EXT_descriptor_indexing",
        "VK_EXT_robustness2"
    };
    VkDeviceCreateInfo dci;
    struct PanvkSanitizedDeviceCreate sanitized;

    memset(&v12, 0, sizeof(v12));
    memset(&v11, 0, sizeof(v11));
    memset(&f2, 0, sizeof(f2));
    memset(&dci, 0, sizeof(dci));

    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v12.descriptorIndexing = VK_TRUE;
    v12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    v12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    v12.descriptorBindingPartiallyBound = VK_TRUE;
    v12.runtimeDescriptorArray = VK_TRUE;
    v12.timelineSemaphore = VK_TRUE;
    v12.bufferDeviceAddress = VK_TRUE;

    v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    v11.pNext = &v12;
    v11.shaderDrawParameters = VK_TRUE;

    f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f2.pNext = &v11;

    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.pNext = &f2;
    dci.enabledExtensionCount = 3U;
    dci.ppEnabledExtensionNames = exts;

    panvk_bifrost_sanitize_device_create_info(&dci, &sanitized);

    CHECK(sanitized.info.enabledExtensionCount == 2U, 50);
    CHECK(strcmp(sanitized.info.ppEnabledExtensionNames[0], "VK_KHR_swapchain") == 0, 51);
    CHECK(strcmp(sanitized.info.ppEnabledExtensionNames[1], "VK_EXT_robustness2") == 0, 52);

    const VkPhysicalDeviceFeatures2 *out_f2 = (const VkPhysicalDeviceFeatures2 *)sanitized.info.pNext;
    const VkPhysicalDeviceVulkan11Features *out_v11 = (const VkPhysicalDeviceVulkan11Features *)out_f2->pNext;
    const VkPhysicalDeviceVulkan12Features *out_v12 = (const VkPhysicalDeviceVulkan12Features *)out_v11->pNext;

    CHECK(out_f2 != &f2, 53);
    CHECK(out_v11 != &v11, 54);
    CHECK(out_v12 != &v12, 55);
    CHECK(out_v11->shaderDrawParameters == VK_TRUE, 56);
    CHECK(out_v12->descriptorIndexing == VK_FALSE, 57);
    CHECK(out_v12->descriptorBindingSampledImageUpdateAfterBind == VK_FALSE, 58);
    CHECK(out_v12->descriptorBindingUpdateUnusedWhilePending == VK_FALSE, 59);
    CHECK(out_v12->descriptorBindingPartiallyBound == VK_FALSE, 60);
    CHECK(out_v12->runtimeDescriptorArray == VK_TRUE, 61);
    CHECK(out_v12->timelineSemaphore == VK_TRUE, 62);
    CHECK(out_v12->bufferDeviceAddress == VK_TRUE, 63);

    CHECK(v12.descriptorIndexing == VK_TRUE, 64);
    CHECK(v12.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE, 65);

    panvk_bifrost_free_sanitized_device_create(&sanitized);
}

static void test_sanitize_unknown_prefix_fallback(void)
{
    VkPhysicalDeviceDescriptorIndexingFeatures di;
    struct DummyUnknownStruct unk;
    VkDeviceCreateInfo dci;
    struct PanvkSanitizedDeviceCreate sanitized;

    memset(&di, 0, sizeof(di));
    memset(&unk, 0, sizeof(unk));
    memset(&dci, 0, sizeof(dci));

    di.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    di.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    di.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    di.descriptorBindingPartiallyBound = VK_TRUE;
    di.runtimeDescriptorArray = VK_TRUE;

    unk.sType = (VkStructureType)999999;
    unk.pNext = &di;

    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.pNext = &unk;

    panvk_bifrost_sanitize_device_create_info(&dci, &sanitized);
    CHECK(di.descriptorBindingSampledImageUpdateAfterBind == VK_FALSE, 70);
    CHECK(di.descriptorBindingUpdateUnusedWhilePending == VK_FALSE, 71);
    CHECK(di.descriptorBindingPartiallyBound == VK_FALSE, 72);
    CHECK(di.runtimeDescriptorArray == VK_TRUE, 73);

    panvk_bifrost_free_sanitized_device_create(&sanitized);
    CHECK(di.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE, 74);
    CHECK(di.descriptorBindingUpdateUnusedWhilePending == VK_TRUE, 75);
    CHECK(di.descriptorBindingPartiallyBound == VK_TRUE, 76);
}

void _start(void)
{
    test_needs_shim();
    test_patch_features2();
    test_patch_properties2();
    test_sanitize_cloned_chain();
    test_sanitize_unknown_prefix_fallback();
    write(1, "ALL PANVK BIFROST PATCH TESTS PASSED\n", 37U);
    _exit(0);
}
