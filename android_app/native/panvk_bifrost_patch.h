#ifndef PANVK_BIFROST_PATCH_H
#define PANVK_BIFROST_PATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "vk_shim_types.h"

extern void *malloc(size_t size);
extern void *calloc(size_t count, size_t size);
extern void free(void *ptr);
extern void *memcpy(void *dst, const void *src, size_t n);
extern void *memset(void *dst, int c, size_t n);
extern int strcmp(const char *a, const char *b);

#define PANVK_ARM_VENDOR_ID 0x13B5U
#define PANVK_BIFROST_MAX_SAMPLERS 65535U
#define PANVK_BIFROST_MAX_SAMPLED_IMAGES 65535U
#define PANVK_BIFROST_MAX_UBOS 223U
#define PANVK_BIFROST_MAX_SSBOS 4096U
#define PANVK_BIFROST_MAX_STORAGE_IMAGES 256U
#define PANVK_BIFROST_MAX_INPUT_ATTACHMENTS 9U
#define PANVK_BIFROST_MAX_DYN_UBOS 16U
#define PANVK_BIFROST_MAX_DYN_SSBOS 8U
#define PANVK_DESCRIPTOR_INDEXING_EXT_NAME "VK_EXT_descriptor_indexing"

struct PanvkSavedBool {
    VkBool32 *ptr;
    VkBool32 original;
};

struct PanvkSanitizedDeviceCreate {
    VkDeviceCreateInfo info;
    VkPhysicalDeviceFeatures2 cloned_f2;
    VkPhysicalDeviceVulkan11Features cloned_v11;
    VkPhysicalDeviceVulkan12Features cloned_v12;
    VkPhysicalDeviceDescriptorIndexingFeatures cloned_di;
    bool has_cloned_f2;
    bool has_cloned_v11;
    bool has_cloned_v12;
    bool has_cloned_di;
    struct PanvkSavedBool saved[32];
    size_t saved_count;
    const char **filtered_exts;
};

static inline bool panvk_bifrost_needs_shim(
    uint32_t vendor_id,
    uint32_t api_version,
    VkBool32 runtime_descriptor_array,
    VkBool32 descriptor_indexing)
{
    return vendor_id == PANVK_ARM_VENDOR_ID
        && api_version >= VK_MAKE_API_VERSION(0, 1, 3, 0)
        && runtime_descriptor_array == VK_TRUE
        && descriptor_indexing == VK_FALSE;
}

static inline void panvk_bifrost_patch_features2(VkPhysicalDeviceFeatures2 *features2)
{
    if (!features2) {
        return;
    }
    VkBaseOutStructure *node = (VkBaseOutStructure *)features2->pNext;
    while (node) {
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES) {
            VkPhysicalDeviceVulkan12Features *v12 = (VkPhysicalDeviceVulkan12Features *)node;
            v12->descriptorIndexing = VK_TRUE;
            v12->descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
            v12->descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
            v12->descriptorBindingPartiallyBound = VK_TRUE;
        } else if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES) {
            VkPhysicalDeviceDescriptorIndexingFeatures *di = (VkPhysicalDeviceDescriptorIndexingFeatures *)node;
            di->descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
            di->descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
            di->descriptorBindingPartiallyBound = VK_TRUE;
        }
        node = node->pNext;
    }
}

static inline void panvk_bifrost_patch_properties2(VkPhysicalDeviceProperties2 *props2)
{
    if (!props2) {
        return;
    }
    VkBaseOutStructure *node = (VkBaseOutStructure *)props2->pNext;
    while (node) {
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES) {
            VkPhysicalDeviceVulkan12Properties *p12 = (VkPhysicalDeviceVulkan12Properties *)node;
            if (p12->maxDescriptorSetUpdateAfterBindSamplers == 0U) {
                p12->maxUpdateAfterBindDescriptorsInAllPools = PANVK_BIFROST_MAX_SAMPLERS;
                p12->maxPerStageDescriptorUpdateAfterBindSamplers = PANVK_BIFROST_MAX_SAMPLERS;
                p12->maxPerStageDescriptorUpdateAfterBindUniformBuffers = PANVK_BIFROST_MAX_UBOS;
                p12->maxPerStageDescriptorUpdateAfterBindStorageBuffers = PANVK_BIFROST_MAX_SSBOS;
                p12->maxPerStageDescriptorUpdateAfterBindSampledImages = PANVK_BIFROST_MAX_SAMPLED_IMAGES;
                p12->maxPerStageDescriptorUpdateAfterBindStorageImages = PANVK_BIFROST_MAX_STORAGE_IMAGES;
                p12->maxPerStageDescriptorUpdateAfterBindInputAttachments = PANVK_BIFROST_MAX_INPUT_ATTACHMENTS;
                p12->maxPerStageUpdateAfterBindResources = PANVK_BIFROST_MAX_SAMPLED_IMAGES;
                p12->maxDescriptorSetUpdateAfterBindSamplers = PANVK_BIFROST_MAX_SAMPLERS;
                p12->maxDescriptorSetUpdateAfterBindUniformBuffers = PANVK_BIFROST_MAX_UBOS;
                p12->maxDescriptorSetUpdateAfterBindUniformBuffersDynamic = PANVK_BIFROST_MAX_DYN_UBOS;
                p12->maxDescriptorSetUpdateAfterBindStorageBuffers = PANVK_BIFROST_MAX_SSBOS;
                p12->maxDescriptorSetUpdateAfterBindStorageBuffersDynamic = PANVK_BIFROST_MAX_DYN_SSBOS;
                p12->maxDescriptorSetUpdateAfterBindSampledImages = PANVK_BIFROST_MAX_SAMPLED_IMAGES;
                p12->maxDescriptorSetUpdateAfterBindStorageImages = PANVK_BIFROST_MAX_STORAGE_IMAGES;
                p12->maxDescriptorSetUpdateAfterBindInputAttachments = PANVK_BIFROST_MAX_INPUT_ATTACHMENTS;
            }
        } else if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES) {
            VkPhysicalDeviceDescriptorIndexingProperties *pdi = (VkPhysicalDeviceDescriptorIndexingProperties *)node;
            if (pdi->maxDescriptorSetUpdateAfterBindSamplers == 0U) {
                pdi->maxUpdateAfterBindDescriptorsInAllPools = PANVK_BIFROST_MAX_SAMPLERS;
                pdi->maxPerStageDescriptorUpdateAfterBindSamplers = PANVK_BIFROST_MAX_SAMPLERS;
                pdi->maxPerStageDescriptorUpdateAfterBindUniformBuffers = PANVK_BIFROST_MAX_UBOS;
                pdi->maxPerStageDescriptorUpdateAfterBindStorageBuffers = PANVK_BIFROST_MAX_SSBOS;
                pdi->maxPerStageDescriptorUpdateAfterBindSampledImages = PANVK_BIFROST_MAX_SAMPLED_IMAGES;
                pdi->maxPerStageDescriptorUpdateAfterBindStorageImages = PANVK_BIFROST_MAX_STORAGE_IMAGES;
                pdi->maxPerStageDescriptorUpdateAfterBindInputAttachments = PANVK_BIFROST_MAX_INPUT_ATTACHMENTS;
                pdi->maxPerStageUpdateAfterBindResources = PANVK_BIFROST_MAX_SAMPLED_IMAGES;
                pdi->maxDescriptorSetUpdateAfterBindSamplers = PANVK_BIFROST_MAX_SAMPLERS;
                pdi->maxDescriptorSetUpdateAfterBindUniformBuffers = PANVK_BIFROST_MAX_UBOS;
                pdi->maxDescriptorSetUpdateAfterBindUniformBuffersDynamic = PANVK_BIFROST_MAX_DYN_UBOS;
                pdi->maxDescriptorSetUpdateAfterBindStorageBuffers = PANVK_BIFROST_MAX_SSBOS;
                pdi->maxDescriptorSetUpdateAfterBindStorageBuffersDynamic = PANVK_BIFROST_MAX_DYN_SSBOS;
                pdi->maxDescriptorSetUpdateAfterBindSampledImages = PANVK_BIFROST_MAX_SAMPLED_IMAGES;
                pdi->maxDescriptorSetUpdateAfterBindStorageImages = PANVK_BIFROST_MAX_STORAGE_IMAGES;
                pdi->maxDescriptorSetUpdateAfterBindInputAttachments = PANVK_BIFROST_MAX_INPUT_ATTACHMENTS;
            }
        }
        node = node->pNext;
    }
}

static inline void panvk_bifrost_clear_v12_fields(VkPhysicalDeviceVulkan12Features *v12)
{
    v12->descriptorIndexing = VK_FALSE;
    v12->descriptorBindingUniformBufferUpdateAfterBind = VK_FALSE;
    v12->descriptorBindingSampledImageUpdateAfterBind = VK_FALSE;
    v12->descriptorBindingStorageImageUpdateAfterBind = VK_FALSE;
    v12->descriptorBindingStorageBufferUpdateAfterBind = VK_FALSE;
    v12->descriptorBindingUniformTexelBufferUpdateAfterBind = VK_FALSE;
    v12->descriptorBindingStorageTexelBufferUpdateAfterBind = VK_FALSE;
    v12->descriptorBindingUpdateUnusedWhilePending = VK_FALSE;
    v12->descriptorBindingPartiallyBound = VK_FALSE;
}

static inline void panvk_bifrost_clear_di_fields(VkPhysicalDeviceDescriptorIndexingFeatures *di)
{
    di->descriptorBindingUniformBufferUpdateAfterBind = VK_FALSE;
    di->descriptorBindingSampledImageUpdateAfterBind = VK_FALSE;
    di->descriptorBindingStorageImageUpdateAfterBind = VK_FALSE;
    di->descriptorBindingStorageBufferUpdateAfterBind = VK_FALSE;
    di->descriptorBindingUniformTexelBufferUpdateAfterBind = VK_FALSE;
    di->descriptorBindingStorageTexelBufferUpdateAfterBind = VK_FALSE;
    di->descriptorBindingUpdateUnusedWhilePending = VK_FALSE;
    di->descriptorBindingPartiallyBound = VK_FALSE;
}

static inline void panvk_bifrost_save_and_clear(struct PanvkSanitizedDeviceCreate *dst, VkBool32 *field)
{
    if (*field != VK_FALSE && dst->saved_count < 32U) {
        dst->saved[dst->saved_count].ptr = field;
        dst->saved[dst->saved_count].original = *field;
        dst->saved_count++;
        *field = VK_FALSE;
    }
}

static inline void panvk_bifrost_save_clear_v12(
    struct PanvkSanitizedDeviceCreate *dst,
    VkPhysicalDeviceVulkan12Features *v12)
{
    panvk_bifrost_save_and_clear(dst, &v12->descriptorIndexing);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingUniformBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingSampledImageUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingStorageImageUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingStorageBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingUniformTexelBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingStorageTexelBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingUpdateUnusedWhilePending);
    panvk_bifrost_save_and_clear(dst, &v12->descriptorBindingPartiallyBound);
}

static inline void panvk_bifrost_save_clear_di(
    struct PanvkSanitizedDeviceCreate *dst,
    VkPhysicalDeviceDescriptorIndexingFeatures *di)
{
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingUniformBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingSampledImageUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingStorageImageUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingStorageBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingUniformTexelBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingStorageTexelBufferUpdateAfterBind);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingUpdateUnusedWhilePending);
    panvk_bifrost_save_and_clear(dst, &di->descriptorBindingPartiallyBound);
}

static inline void panvk_bifrost_sanitize_device_create_info(
    const VkDeviceCreateInfo *src,
    struct PanvkSanitizedDeviceCreate *dst)
{
    memset(dst, 0, sizeof(*dst));
    if (!src) {
        return;
    }
    dst->info = *src;

    if (src->enabledExtensionCount > 0U && src->ppEnabledExtensionNames) {
        bool has_di_ext = false;
        for (uint32_t i = 0U; i < src->enabledExtensionCount; i++) {
            if (src->ppEnabledExtensionNames[i]
                && strcmp(src->ppEnabledExtensionNames[i], PANVK_DESCRIPTOR_INDEXING_EXT_NAME) == 0) {
                has_di_ext = true;
                break;
            }
        }
        if (has_di_ext) {
            dst->filtered_exts = (const char **)calloc(src->enabledExtensionCount, sizeof(const char *));
            if (dst->filtered_exts) {
                uint32_t out_count = 0U;
                for (uint32_t i = 0U; i < src->enabledExtensionCount; i++) {
                    const char *ext = src->ppEnabledExtensionNames[i];
                    if (ext && strcmp(ext, PANVK_DESCRIPTOR_INDEXING_EXT_NAME) == 0) {
                        continue;
                    }
                    dst->filtered_exts[out_count++] = ext;
                }
                dst->info.enabledExtensionCount = out_count;
                dst->info.ppEnabledExtensionNames = dst->filtered_exts;
            }
        }
    }

    const VkBaseInStructure *cur = (const VkBaseInStructure *)src->pNext;
    VkBaseOutStructure **tail_next = (VkBaseOutStructure **)&dst->info.pNext;
    bool prefix_clonable = true;
    while (cur) {
        if (cur->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 && prefix_clonable && !dst->has_cloned_f2) {
            memcpy(&dst->cloned_f2, cur, sizeof(dst->cloned_f2));
            dst->has_cloned_f2 = true;
            *tail_next = (VkBaseOutStructure *)&dst->cloned_f2;
            tail_next = (VkBaseOutStructure **)&dst->cloned_f2.pNext;
        } else if (cur->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES && prefix_clonable && !dst->has_cloned_v11) {
            memcpy(&dst->cloned_v11, cur, sizeof(dst->cloned_v11));
            dst->has_cloned_v11 = true;
            *tail_next = (VkBaseOutStructure *)&dst->cloned_v11;
            tail_next = (VkBaseOutStructure **)&dst->cloned_v11.pNext;
        } else if (cur->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES) {
            if (prefix_clonable && !dst->has_cloned_v12) {
                memcpy(&dst->cloned_v12, cur, sizeof(dst->cloned_v12));
                panvk_bifrost_clear_v12_fields(&dst->cloned_v12);
                dst->has_cloned_v12 = true;
                *tail_next = (VkBaseOutStructure *)&dst->cloned_v12;
                tail_next = (VkBaseOutStructure **)&dst->cloned_v12.pNext;
            } else {
                panvk_bifrost_save_clear_v12(dst, (VkPhysicalDeviceVulkan12Features *)cur);
                prefix_clonable = false;
            }
        } else if (cur->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES) {
            if (prefix_clonable && !dst->has_cloned_di) {
                memcpy(&dst->cloned_di, cur, sizeof(dst->cloned_di));
                panvk_bifrost_clear_di_fields(&dst->cloned_di);
                dst->has_cloned_di = true;
                *tail_next = (VkBaseOutStructure *)&dst->cloned_di;
                tail_next = (VkBaseOutStructure **)&dst->cloned_di.pNext;
            } else {
                panvk_bifrost_save_clear_di(dst, (VkPhysicalDeviceDescriptorIndexingFeatures *)cur);
                prefix_clonable = false;
            }
        } else {
            prefix_clonable = false;
        }
        cur = cur->pNext;
    }
}

static inline void panvk_bifrost_free_sanitized_device_create(struct PanvkSanitizedDeviceCreate *dst)
{
    if (!dst) {
        return;
    }
    for (size_t i = dst->saved_count; i > 0U; i--) {
        struct PanvkSavedBool *entry = &dst->saved[i - 1U];
        if (entry->ptr) {
            *entry->ptr = entry->original;
        }
    }
    dst->saved_count = 0U;
    if (dst->filtered_exts) {
        free((void *)dst->filtered_exts);
        dst->filtered_exts = NULL;
    }
}

#endif
