#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "panvk_bifrost_patch.h"

#define SHIM_RTLD_NOW 2
#define SHIM_RTLD_LOCAL 0
#define SHIM_ANDROID_LOG_INFO 4
#define SHIM_ANDROID_LOG_WARN 5
#define SHIM_ANDROID_LOG_ERROR 6
#define SHIM_LOG_TAG "panvk_bifrost_shim"

#define HARDWARE_MODULE_TAG 0x48574D54U
#define HARDWARE_DEVICE_TAG 0x48574454U
#define HARDWARE_HAL_API_VERSION 0x0100U
#define HWVULKAN_MODULE_API_VERSION_0_1 0x0001U
#define HWVULKAN_DEVICE_API_VERSION_0_1 0x00010000U
#define HWVULKAN_HARDWARE_MODULE_ID "vulkan"
#define HWVULKAN_DEVICE_0 "vk0"

extern void *dlopen(const char *filename, int flags);
extern void *dlsym(void *handle, const char *symbol);
extern const char *dlerror(void);
extern char *getenv(const char *name);
extern int __android_log_print(int prio, const char *tag, const char *fmt, ...);

struct hw_module_t;
struct hw_device_t;

struct hw_module_methods_t {
    int (*open)(const struct hw_module_t *module, const char *id, struct hw_device_t **device);
};

struct hw_module_t {
    uint32_t tag;
    uint16_t module_api_version;
    uint16_t hal_api_version;
    const char *id;
    const char *name;
    const char *author;
    struct hw_module_methods_t *methods;
    void *dso;
    uint64_t reserved[32 - 7];
};

struct hw_device_t {
    uint32_t tag;
    uint32_t version;
    struct hw_module_t *module;
    uint64_t reserved[12];
    int (*close)(struct hw_device_t *device);
};

struct hwvulkan_module_t {
    struct hw_module_t common;
};

typedef VkResult (*PFN_vkEnumerateInstanceExtensionProperties)(
    const char *pLayerName,
    uint32_t *pPropertyCount,
    VkExtensionProperties *pProperties);

typedef VkResult (*PFN_vkCreateInstance)(
    const VkInstanceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkInstance *pInstance);

typedef PFN_vkVoidFunction (*PFN_vkGetInstanceProcAddr)(
    VkInstance instance,
    const char *pName);

typedef PFN_vkVoidFunction (*PFN_vkGetPhysicalDeviceProcAddr)(
    VkInstance instance,
    const char *pName);

typedef VkResult (*PFN_vkNegotiateLoaderICDInterfaceVersion)(uint32_t *pSupportedVersion);

typedef void (*PFN_vkDestroyInstance)(
    VkInstance instance,
    const VkAllocationCallbacks *pAllocator);

typedef void (*PFN_vkGetPhysicalDeviceProperties)(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceProperties *pProperties);

typedef void (*PFN_vkGetPhysicalDeviceProperties2)(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceProperties2 *pProperties);

typedef void (*PFN_vkGetPhysicalDeviceFeatures2)(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceFeatures2 *pFeatures);

typedef VkResult (*PFN_vkEnumerateDeviceExtensionProperties)(
    VkPhysicalDevice physicalDevice,
    const char *pLayerName,
    uint32_t *pPropertyCount,
    VkExtensionProperties *pProperties);

typedef VkResult (*PFN_vkCreateDevice)(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDevice *pDevice);

struct hwvulkan_device_t {
    struct hw_device_t common;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
    PFN_vkCreateInstance CreateInstance;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
};

struct shim_hwvulkan_device_t {
    struct hwvulkan_device_t wrapper;
    struct hwvulkan_device_t *real_dev;
};

extern struct hwvulkan_module_t HMI;

_Static_assert(sizeof(struct hwvulkan_module_t) == 248U, "hwvulkan_module_t ABI size");

#define MAX_INSTANCES 16U
#define MAX_PHYS_CACHE 32U
#define MAX_DEVICES 8U
#define MAX_MEM_TRACK 8192U

struct shim_instance_entry {
    bool active;
    VkInstance instance;
    PFN_vkGetInstanceProcAddr real_gipa;
    PFN_vkGetDeviceProcAddr real_GetDeviceProcAddr;
    PFN_vkDestroyInstance real_DestroyInstance;
    PFN_vkGetPhysicalDeviceProperties real_GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceProperties2 real_GetPhysicalDeviceProperties2;
    PFN_vkGetPhysicalDeviceProperties2 real_GetPhysicalDeviceProperties2KHR;
    PFN_vkGetPhysicalDeviceFeatures2 real_GetPhysicalDeviceFeatures2;
    PFN_vkGetPhysicalDeviceFeatures2 real_GetPhysicalDeviceFeatures2KHR;
    PFN_vkEnumerateDeviceExtensionProperties real_EnumerateDeviceExtensionProperties;
    PFN_vkCreateDevice real_CreateDevice;
};

struct shim_device_entry {
    bool active;
    bool needs_shim;
    VkDevice device;
    PFN_vkGetDeviceProcAddr real_gdpa;
    PFN_vkDestroyDevice real_DestroyDevice;
    PFN_vkAllocateMemory real_AllocateMemory;
    PFN_vkFreeMemory real_FreeMemory;
    PFN_vkCreateDescriptorPool real_CreateDescriptorPool;
    PFN_vkDestroyDescriptorPool real_DestroyDescriptorPool;
    PFN_vkCreateGraphicsPipelines real_CreateGraphicsPipelines;
    PFN_vkDestroyPipeline real_DestroyPipeline;
    PFN_vkResetCommandPool real_ResetCommandPool;
    PFN_vkTrimCommandPool real_TrimCommandPool;
    PFN_vkResetCommandBuffer real_ResetCommandBuffer;
};

struct shim_mem_snapshot {
    bool should_log;
    unsigned long long alloc_mb;
    uint32_t alloc_cnt;
    uint32_t free_cnt;
    uint32_t desc_live;
    uint32_t pipes_live;
    uint32_t cmd_resets;
};

struct shim_mem_slot {
    uint8_t state;
    VkDeviceMemory memory;
    uint64_t size;
};

struct shim_phys_entry {
    bool active;
    VkPhysicalDevice phys;
    VkInstance instance;
    bool needs_shim;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_real_attempted = false;
static void *g_real_handle = NULL;
static const struct hwvulkan_module_t *g_real_hmi = NULL;
static PFN_vkNegotiateLoaderICDInterfaceVersion g_real_icd_negotiate = NULL;
static PFN_vkGetInstanceProcAddr g_real_icd_gipa = NULL;
static PFN_vkGetPhysicalDeviceProcAddr g_real_icd_gpda = NULL;
static struct shim_instance_entry g_instances[MAX_INSTANCES];
static struct shim_phys_entry g_phys[MAX_PHYS_CACHE];
static struct shim_device_entry g_devices[MAX_DEVICES];
static struct shim_mem_slot g_mem_slots[MAX_MEM_TRACK];
static uint64_t g_alloc_live_bytes = 0ULL;
static uint64_t g_last_logged_bytes = 0ULL;
static uint32_t g_alloc_cnt = 0U;
static uint32_t g_free_cnt = 0U;
static uint32_t g_desc_live = 0U;
static uint32_t g_last_logged_desc = 0U;
static uint32_t g_pipes_live = 0U;
static uint32_t g_last_logged_pipes = 0U;
static uint32_t g_cmd_resets = 0U;

static void spin_lock(void)
{
    pthread_mutex_lock(&g_lock);
}

static void spin_unlock(void)
{
    pthread_mutex_unlock(&g_lock);
}

static bool ensure_real_driver_loaded(void)
{
    spin_lock();
    if (g_real_attempted) {
        bool ok = g_real_handle != NULL;
        spin_unlock();
        return ok;
    }
    g_real_attempted = true;

    const char *real_path = getenv("ME_REAL_GPU_DRIVER_PATH");
    const char *real_lib = getenv("ME_REAL_GPU_DRIVER_LIB");
    const char *target = (real_path && real_path[0]) ? real_path : real_lib;

    if (!target || !target[0]) {
        __android_log_print(SHIM_ANDROID_LOG_ERROR, SHIM_LOG_TAG, "ME_REAL_GPU_DRIVER_PATH/LIB not set");
        spin_unlock();
        return false;
    }

    g_real_handle = dlopen(target, SHIM_RTLD_NOW | SHIM_RTLD_LOCAL);
    if (!g_real_handle && real_lib && real_lib[0] && target != real_lib) {
        __android_log_print(SHIM_ANDROID_LOG_WARN, SHIM_LOG_TAG, "dlopen(%s) failed (%s), retrying %s",
            target, dlerror(), real_lib);
        g_real_handle = dlopen(real_lib, SHIM_RTLD_NOW | SHIM_RTLD_LOCAL);
    }

    if (!g_real_handle) {
        __android_log_print(SHIM_ANDROID_LOG_ERROR, SHIM_LOG_TAG, "failed to load real driver %s: %s",
            target, dlerror());
        spin_unlock();
        return false;
    }

    g_real_hmi = (const struct hwvulkan_module_t *)dlsym(g_real_handle, "HMI");
    g_real_icd_negotiate = (PFN_vkNegotiateLoaderICDInterfaceVersion)dlsym(
        g_real_handle, "vk_icdNegotiateLoaderICDInterfaceVersion");
    g_real_icd_gipa = (PFN_vkGetInstanceProcAddr)dlsym(g_real_handle, "vk_icdGetInstanceProcAddr");
    g_real_icd_gpda = (PFN_vkGetPhysicalDeviceProcAddr)dlsym(g_real_handle, "vk_icdGetPhysicalDeviceProcAddr");

    __android_log_print(SHIM_ANDROID_LOG_INFO, SHIM_LOG_TAG,
        "loaded real driver %s (HMI=%p icd_gipa=%p)", target, (const void *)g_real_hmi, (void *)g_real_icd_gipa);

    spin_unlock();
    return true;
}

static void record_instance(VkInstance instance, PFN_vkGetInstanceProcAddr gipa)
{
    if (!instance || !gipa) {
        return;
    }
    struct shim_instance_entry entry;
    memset(&entry, 0, sizeof(entry));
    entry.active = true;
    entry.instance = instance;
    entry.real_gipa = gipa;
    entry.real_GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)gipa(instance, "vkGetDeviceProcAddr");
    entry.real_DestroyInstance = (PFN_vkDestroyInstance)gipa(instance, "vkDestroyInstance");
    entry.real_GetPhysicalDeviceProperties = (PFN_vkGetPhysicalDeviceProperties)gipa(
        instance, "vkGetPhysicalDeviceProperties");
    entry.real_GetPhysicalDeviceProperties2 = (PFN_vkGetPhysicalDeviceProperties2)gipa(
        instance, "vkGetPhysicalDeviceProperties2");
    entry.real_GetPhysicalDeviceProperties2KHR = (PFN_vkGetPhysicalDeviceProperties2)gipa(
        instance, "vkGetPhysicalDeviceProperties2KHR");
    entry.real_GetPhysicalDeviceFeatures2 = (PFN_vkGetPhysicalDeviceFeatures2)gipa(
        instance, "vkGetPhysicalDeviceFeatures2");
    entry.real_GetPhysicalDeviceFeatures2KHR = (PFN_vkGetPhysicalDeviceFeatures2)gipa(
        instance, "vkGetPhysicalDeviceFeatures2KHR");
    entry.real_EnumerateDeviceExtensionProperties = (PFN_vkEnumerateDeviceExtensionProperties)gipa(
        instance, "vkEnumerateDeviceExtensionProperties");
    entry.real_CreateDevice = (PFN_vkCreateDevice)gipa(instance, "vkCreateDevice");

    spin_lock();
    for (uint32_t i = 0U; i < MAX_INSTANCES; i++) {
        if (g_instances[i].active && g_instances[i].instance == instance) {
            g_instances[i] = entry;
            spin_unlock();
            return;
        }
    }
    for (uint32_t i = 0U; i < MAX_INSTANCES; i++) {
        if (!g_instances[i].active) {
            g_instances[i] = entry;
            spin_unlock();
            return;
        }
    }
    g_instances[0] = entry;
    spin_unlock();
}

static bool get_instance_entry(VkInstance instance, struct shim_instance_entry *out)
{
    spin_lock();
    for (uint32_t i = 0U; i < MAX_INSTANCES; i++) {
        if (g_instances[i].active && g_instances[i].instance == instance) {
            *out = g_instances[i];
            spin_unlock();
            return true;
        }
    }
    spin_unlock();
    return false;
}

static bool get_instance_entry_for_phys(VkPhysicalDevice phys, struct shim_instance_entry *out)
{
    spin_lock();
    for (uint32_t i = 0U; i < MAX_PHYS_CACHE; i++) {
        if (g_phys[i].active && g_phys[i].phys == phys) {
            VkInstance inst = g_phys[i].instance;
            for (uint32_t j = 0U; j < MAX_INSTANCES; j++) {
                if (g_instances[j].active && g_instances[j].instance == inst) {
                    *out = g_instances[j];
                    spin_unlock();
                    return true;
                }
            }
        }
    }
    for (uint32_t j = 0U; j < MAX_INSTANCES; j++) {
        if (g_instances[j].active) {
            *out = g_instances[j];
            spin_unlock();
            return true;
        }
    }
    spin_unlock();
    return false;
}

static void remove_instance(VkInstance instance)
{
    spin_lock();
    for (uint32_t i = 0U; i < MAX_INSTANCES; i++) {
        if (g_instances[i].active && g_instances[i].instance == instance) {
            g_instances[i].active = false;
        }
    }
    for (uint32_t i = 0U; i < MAX_PHYS_CACHE; i++) {
        if (g_phys[i].active && g_phys[i].instance == instance) {
            g_phys[i].active = false;
        }
    }
    spin_unlock();
}

static bool is_bifrost_shim_needed(
    const struct shim_instance_entry *inst,
    VkPhysicalDevice phys)
{
    if (!inst || !phys) {
        return false;
    }

    spin_lock();
    for (uint32_t i = 0U; i < MAX_PHYS_CACHE; i++) {
        if (g_phys[i].active && g_phys[i].phys == phys) {
            bool cached = g_phys[i].needs_shim;
            spin_unlock();
            return cached;
        }
    }
    spin_unlock();

    if (!inst->real_GetPhysicalDeviceProperties) {
        return false;
    }

    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof(props));
    inst->real_GetPhysicalDeviceProperties(phys, &props);

    PFN_vkGetPhysicalDeviceFeatures2 gf2 = inst->real_GetPhysicalDeviceFeatures2
        ? inst->real_GetPhysicalDeviceFeatures2
        : inst->real_GetPhysicalDeviceFeatures2KHR;

    VkBool32 runtime_desc_array = VK_FALSE;
    VkBool32 desc_indexing = VK_FALSE;
    if (gf2) {
        VkPhysicalDeviceVulkan12Features v12;
        VkPhysicalDeviceFeatures2 f2;
        memset(&v12, 0, sizeof(v12));
        memset(&f2, 0, sizeof(f2));
        v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        f2.pNext = &v12;
        gf2(phys, &f2);
        runtime_desc_array = v12.runtimeDescriptorArray;
        desc_indexing = v12.descriptorIndexing;
    }

    bool needed = panvk_bifrost_needs_shim(
        props.vendorID, props.apiVersion, runtime_desc_array, desc_indexing);

    __android_log_print(SHIM_ANDROID_LOG_INFO, SHIM_LOG_TAG,
        "device=%s vendor=0x%x api=0x%x runtimeDesc=%u descIdx=%u shim=%d",
        props.deviceName, props.vendorID, props.apiVersion,
        runtime_desc_array, desc_indexing, needed ? 1 : 0);

    spin_lock();
    bool placed = false;
    for (uint32_t i = 0U; i < MAX_PHYS_CACHE; i++) {
        if (!g_phys[i].active) {
            g_phys[i].active = true;
            g_phys[i].phys = phys;
            g_phys[i].instance = inst->instance;
            g_phys[i].needs_shim = needed;
            placed = true;
            break;
        }
    }
    if (!placed) {
        g_phys[0].active = true;
        g_phys[0].phys = phys;
        g_phys[0].instance = inst->instance;
        g_phys[0].needs_shim = needed;
    }
    spin_unlock();

    return needed;
}

static void shim_GetPhysicalDeviceFeatures2_common(
    VkPhysicalDevice phys,
    VkPhysicalDeviceFeatures2 *features2,
    bool use_khr)
{
    struct shim_instance_entry inst;
    if (!get_instance_entry_for_phys(phys, &inst)) {
        return;
    }
    PFN_vkGetPhysicalDeviceFeatures2 fn = use_khr
        ? (inst.real_GetPhysicalDeviceFeatures2KHR ? inst.real_GetPhysicalDeviceFeatures2KHR : inst.real_GetPhysicalDeviceFeatures2)
        : (inst.real_GetPhysicalDeviceFeatures2 ? inst.real_GetPhysicalDeviceFeatures2 : inst.real_GetPhysicalDeviceFeatures2KHR);
    if (!fn) {
        return;
    }
    fn(phys, features2);
    if (is_bifrost_shim_needed(&inst, phys)) {
        panvk_bifrost_patch_features2(features2);
    }
}

static void shim_GetPhysicalDeviceFeatures2(
    VkPhysicalDevice phys,
    VkPhysicalDeviceFeatures2 *features2)
{
    shim_GetPhysicalDeviceFeatures2_common(phys, features2, false);
}

static void shim_GetPhysicalDeviceFeatures2KHR(
    VkPhysicalDevice phys,
    VkPhysicalDeviceFeatures2 *features2)
{
    shim_GetPhysicalDeviceFeatures2_common(phys, features2, true);
}

static void shim_GetPhysicalDeviceProperties2_common(
    VkPhysicalDevice phys,
    VkPhysicalDeviceProperties2 *props2,
    bool use_khr)
{
    struct shim_instance_entry inst;
    if (!get_instance_entry_for_phys(phys, &inst)) {
        return;
    }
    PFN_vkGetPhysicalDeviceProperties2 fn = use_khr
        ? (inst.real_GetPhysicalDeviceProperties2KHR ? inst.real_GetPhysicalDeviceProperties2KHR : inst.real_GetPhysicalDeviceProperties2)
        : (inst.real_GetPhysicalDeviceProperties2 ? inst.real_GetPhysicalDeviceProperties2 : inst.real_GetPhysicalDeviceProperties2KHR);
    if (!fn) {
        return;
    }
    fn(phys, props2);
    if (is_bifrost_shim_needed(&inst, phys)) {
        panvk_bifrost_patch_properties2(props2);
    }
}

static void shim_GetPhysicalDeviceProperties2(
    VkPhysicalDevice phys,
    VkPhysicalDeviceProperties2 *props2)
{
    shim_GetPhysicalDeviceProperties2_common(phys, props2, false);
}

static void shim_GetPhysicalDeviceProperties2KHR(
    VkPhysicalDevice phys,
    VkPhysicalDeviceProperties2 *props2)
{
    shim_GetPhysicalDeviceProperties2_common(phys, props2, true);
}

static VkResult shim_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice phys,
    const char *pLayerName,
    uint32_t *pPropertyCount,
    VkExtensionProperties *pProperties)
{
    struct shim_instance_entry inst;
    if (!get_instance_entry_for_phys(phys, &inst) || !inst.real_EnumerateDeviceExtensionProperties) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pLayerName != NULL || !pPropertyCount || !is_bifrost_shim_needed(&inst, phys)) {
        return inst.real_EnumerateDeviceExtensionProperties(phys, pLayerName, pPropertyCount, pProperties);
    }

    uint32_t real_count = 0U;
    VkResult res = inst.real_EnumerateDeviceExtensionProperties(phys, NULL, &real_count, NULL);
    if (res != VK_SUCCESS) {
        return res;
    }

    VkExtensionProperties *tmp = (VkExtensionProperties *)calloc(
        real_count > 0U ? real_count : 1U, sizeof(VkExtensionProperties));
    if (!tmp) {
        return inst.real_EnumerateDeviceExtensionProperties(phys, NULL, pPropertyCount, pProperties);
    }

    uint32_t fetched = real_count;
    res = inst.real_EnumerateDeviceExtensionProperties(phys, NULL, &fetched, tmp);
    if (res != VK_SUCCESS && res != VK_INCOMPLETE) {
        free(tmp);
        return res;
    }

    bool already_present = false;
    for (uint32_t i = 0U; i < fetched; i++) {
        if (strcmp(tmp[i].extensionName, PANVK_DESCRIPTOR_INDEXING_EXT_NAME) == 0) {
            already_present = true;
            break;
        }
    }

    uint32_t total = already_present ? fetched : (fetched + 1U);
    if (pProperties == NULL) {
        *pPropertyCount = total;
        free(tmp);
        return VK_SUCCESS;
    }

    uint32_t cap = *pPropertyCount;
    uint32_t copy_real = cap < fetched ? cap : fetched;
    if (copy_real > 0U) {
        memcpy(pProperties, tmp, copy_real * sizeof(VkExtensionProperties));
    }

    VkResult out_res = VK_SUCCESS;
    if (!already_present) {
        if (cap >= total) {
            memset(&pProperties[fetched], 0, sizeof(VkExtensionProperties));
            memcpy(pProperties[fetched].extensionName, PANVK_DESCRIPTOR_INDEXING_EXT_NAME,
                sizeof(PANVK_DESCRIPTOR_INDEXING_EXT_NAME));
            pProperties[fetched].specVersion = 2U;
            *pPropertyCount = total;
        } else {
            *pPropertyCount = cap;
            out_res = VK_INCOMPLETE;
        }
    } else {
        *pPropertyCount = copy_real;
        if (cap < total) {
            out_res = VK_INCOMPLETE;
        }
    }

    free(tmp);
    return out_res;
}

static void record_device(VkDevice device, PFN_vkGetDeviceProcAddr gdpa, bool needs_shim)
{
    if (!device || !gdpa) {
        return;
    }
    struct shim_device_entry entry;
    memset(&entry, 0, sizeof(entry));
    entry.active = true;
    entry.needs_shim = needs_shim;
    entry.device = device;
    entry.real_gdpa = gdpa;
    entry.real_DestroyDevice = (PFN_vkDestroyDevice)gdpa(device, "vkDestroyDevice");
    entry.real_AllocateMemory = (PFN_vkAllocateMemory)gdpa(device, "vkAllocateMemory");
    entry.real_FreeMemory = (PFN_vkFreeMemory)gdpa(device, "vkFreeMemory");
    entry.real_CreateDescriptorPool = (PFN_vkCreateDescriptorPool)gdpa(device, "vkCreateDescriptorPool");
    entry.real_DestroyDescriptorPool = (PFN_vkDestroyDescriptorPool)gdpa(device, "vkDestroyDescriptorPool");
    entry.real_CreateGraphicsPipelines = (PFN_vkCreateGraphicsPipelines)gdpa(device, "vkCreateGraphicsPipelines");
    entry.real_DestroyPipeline = (PFN_vkDestroyPipeline)gdpa(device, "vkDestroyPipeline");
    entry.real_ResetCommandPool = (PFN_vkResetCommandPool)gdpa(device, "vkResetCommandPool");
    entry.real_TrimCommandPool = (PFN_vkTrimCommandPool)gdpa(device, "vkTrimCommandPool");
    if (!entry.real_TrimCommandPool) {
        entry.real_TrimCommandPool = (PFN_vkTrimCommandPool)gdpa(device, "vkTrimCommandPoolKHR");
    }
    entry.real_ResetCommandBuffer = (PFN_vkResetCommandBuffer)gdpa(device, "vkResetCommandBuffer");

    spin_lock();
    for (uint32_t i = 0U; i < MAX_DEVICES; i++) {
        if (g_devices[i].active && g_devices[i].device == device) {
            g_devices[i] = entry;
            spin_unlock();
            return;
        }
    }
    for (uint32_t i = 0U; i < MAX_DEVICES; i++) {
        if (!g_devices[i].active) {
            g_devices[i] = entry;
            spin_unlock();
            return;
        }
    }
    g_devices[0] = entry;
    spin_unlock();
}

static bool get_device_entry(VkDevice device, struct shim_device_entry *out)
{
    spin_lock();
    for (uint32_t i = 0U; i < MAX_DEVICES; i++) {
        if (g_devices[i].active && g_devices[i].device == device) {
            *out = g_devices[i];
            spin_unlock();
            return true;
        }
    }
    spin_unlock();
    return false;
}

static bool get_first_active_device(struct shim_device_entry *out)
{
    spin_lock();
    for (uint32_t i = 0U; i < MAX_DEVICES; i++) {
        if (g_devices[i].active) {
            *out = g_devices[i];
            spin_unlock();
            return true;
        }
    }
    spin_unlock();
    return false;
}

static void remove_device(VkDevice device)
{
    spin_lock();
    for (uint32_t i = 0U; i < MAX_DEVICES; i++) {
        if (g_devices[i].active && g_devices[i].device == device) {
            g_devices[i].active = false;
        }
    }
    spin_unlock();
}

static uint32_t mem_hash(VkDeviceMemory mem)
{
    uint64_t x = mem;
    x ^= x >> 33U;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33U;
    return (uint32_t)(x & (MAX_MEM_TRACK - 1U));
}

static void track_mem_alloc_locked(VkDeviceMemory mem, uint64_t size)
{
    uint32_t start = mem_hash(mem);
    uint32_t first_tomb = MAX_MEM_TRACK;
    for (uint32_t step = 0U; step < MAX_MEM_TRACK; step++) {
        uint32_t idx = (start + step) & (MAX_MEM_TRACK - 1U);
        uint8_t st = g_mem_slots[idx].state;
        if (st == 1U && g_mem_slots[idx].memory == mem) {
            g_alloc_live_bytes = g_alloc_live_bytes - g_mem_slots[idx].size + size;
            g_mem_slots[idx].size = size;
            return;
        }
        if (st == 2U && first_tomb == MAX_MEM_TRACK) {
            first_tomb = idx;
        }
        if (st == 0U) {
            uint32_t dst = first_tomb < MAX_MEM_TRACK ? first_tomb : idx;
            g_mem_slots[dst].state = 1U;
            g_mem_slots[dst].memory = mem;
            g_mem_slots[dst].size = size;
            g_alloc_live_bytes += size;
            g_alloc_cnt += 1U;
            return;
        }
    }
}

static void track_mem_free_locked(VkDeviceMemory mem)
{
    uint32_t start = mem_hash(mem);
    for (uint32_t step = 0U; step < MAX_MEM_TRACK; step++) {
        uint32_t idx = (start + step) & (MAX_MEM_TRACK - 1U);
        uint8_t st = g_mem_slots[idx].state;
        if (st == 0U) {
            return;
        }
        if (st == 1U && g_mem_slots[idx].memory == mem) {
            if (g_alloc_live_bytes >= g_mem_slots[idx].size) {
                g_alloc_live_bytes -= g_mem_slots[idx].size;
            } else {
                g_alloc_live_bytes = 0ULL;
            }
            g_mem_slots[idx].state = 2U;
            g_mem_slots[idx].memory = 0ULL;
            g_mem_slots[idx].size = 0ULL;
            g_free_cnt += 1U;
            return;
        }
    }
}

static void capture_mem_snapshot_locked(struct shim_mem_snapshot *snap)
{
    const uint64_t thresh = 32ULL << 20U;
    uint64_t diff_bytes = g_alloc_live_bytes >= g_last_logged_bytes
        ? (g_alloc_live_bytes - g_last_logged_bytes)
        : (g_last_logged_bytes - g_alloc_live_bytes);
    uint32_t diff_desc = g_desc_live >= g_last_logged_desc
        ? (g_desc_live - g_last_logged_desc)
        : (g_last_logged_desc - g_desc_live);
    uint32_t diff_pipes = g_pipes_live >= g_last_logged_pipes
        ? (g_pipes_live - g_last_logged_pipes)
        : (g_last_logged_pipes - g_pipes_live);

    if (diff_bytes >= thresh || diff_desc >= 50U || diff_pipes >= 25U) {
        g_last_logged_bytes = g_alloc_live_bytes;
        g_last_logged_desc = g_desc_live;
        g_last_logged_pipes = g_pipes_live;
        snap->should_log = true;
        snap->alloc_mb = (unsigned long long)(g_alloc_live_bytes >> 20U);
        snap->alloc_cnt = g_alloc_cnt;
        snap->free_cnt = g_free_cnt;
        snap->desc_live = g_desc_live;
        snap->pipes_live = g_pipes_live;
        snap->cmd_resets = g_cmd_resets;
    } else {
        snap->should_log = false;
    }
}

static void emit_mem_snapshot(const struct shim_mem_snapshot *snap)
{
    if (snap->should_log) {
        __android_log_print(SHIM_ANDROID_LOG_INFO, SHIM_LOG_TAG,
            "mem alloc_live=%lluM alloc_cnt=%u free_cnt=%u desc_live=%u pipes_live=%u cmd_resets=%u",
            snap->alloc_mb, snap->alloc_cnt, snap->free_cnt, snap->desc_live, snap->pipes_live, snap->cmd_resets);
    }
}

static VkResult shim_AllocateMemory(
    VkDevice device,
    const VkMemoryAllocateInfo *pAllocateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDeviceMemory *pMemory)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_AllocateMemory) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = dev.real_AllocateMemory(device, pAllocateInfo, pAllocator, pMemory);
    if (res == VK_SUCCESS && pAllocateInfo && pMemory && *pMemory != 0ULL) {
        struct shim_mem_snapshot snap;
        spin_lock();
        track_mem_alloc_locked(*pMemory, pAllocateInfo->allocationSize);
        capture_mem_snapshot_locked(&snap);
        spin_unlock();
        emit_mem_snapshot(&snap);
    }
    return res;
}

static void shim_FreeMemory(
    VkDevice device,
    VkDeviceMemory memory,
    const VkAllocationCallbacks *pAllocator)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_FreeMemory) {
        return;
    }
    dev.real_FreeMemory(device, memory, pAllocator);
    if (memory != 0ULL) {
        struct shim_mem_snapshot snap;
        spin_lock();
        track_mem_free_locked(memory);
        capture_mem_snapshot_locked(&snap);
        spin_unlock();
        emit_mem_snapshot(&snap);
    }
}

static VkResult shim_CreateDescriptorPool(
    VkDevice device,
    const VkDescriptorPoolCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDescriptorPool *pDescriptorPool)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_CreateDescriptorPool) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = dev.real_CreateDescriptorPool(device, pCreateInfo, pAllocator, pDescriptorPool);
    if (res == VK_SUCCESS && pDescriptorPool && *pDescriptorPool != 0ULL) {
        struct shim_mem_snapshot snap;
        spin_lock();
        g_desc_live += 1U;
        capture_mem_snapshot_locked(&snap);
        spin_unlock();
        emit_mem_snapshot(&snap);
    }
    return res;
}

static void shim_DestroyDescriptorPool(
    VkDevice device,
    VkDescriptorPool descriptorPool,
    const VkAllocationCallbacks *pAllocator)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_DestroyDescriptorPool) {
        return;
    }
    dev.real_DestroyDescriptorPool(device, descriptorPool, pAllocator);
    if (descriptorPool != 0ULL) {
        struct shim_mem_snapshot snap;
        spin_lock();
        if (g_desc_live > 0U) {
            g_desc_live -= 1U;
        }
        capture_mem_snapshot_locked(&snap);
        spin_unlock();
        emit_mem_snapshot(&snap);
    }
}

static VkResult shim_CreateGraphicsPipelines(
    VkDevice device,
    VkPipelineCache pipelineCache,
    uint32_t createInfoCount,
    const VkGraphicsPipelineCreateInfo *pCreateInfos,
    const VkAllocationCallbacks *pAllocator,
    VkPipeline *pPipelines)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_CreateGraphicsPipelines) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = dev.real_CreateGraphicsPipelines(
        device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    if (pPipelines && createInfoCount > 0U) {
        uint32_t created = 0U;
        for (uint32_t i = 0U; i < createInfoCount; i++) {
            if (pPipelines[i] != 0ULL) {
                created += 1U;
            }
        }
        if (created > 0U) {
            struct shim_mem_snapshot snap;
            spin_lock();
            g_pipes_live += created;
            capture_mem_snapshot_locked(&snap);
            spin_unlock();
            emit_mem_snapshot(&snap);
        }
    }
    return res;
}

static void shim_DestroyPipeline(
    VkDevice device,
    VkPipeline pipeline,
    const VkAllocationCallbacks *pAllocator)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_DestroyPipeline) {
        return;
    }
    dev.real_DestroyPipeline(device, pipeline, pAllocator);
    if (pipeline != 0ULL) {
        struct shim_mem_snapshot snap;
        spin_lock();
        if (g_pipes_live > 0U) {
            g_pipes_live -= 1U;
        }
        capture_mem_snapshot_locked(&snap);
        spin_unlock();
        emit_mem_snapshot(&snap);
    }
}

static VkResult shim_ResetCommandPool(
    VkDevice device,
    VkCommandPool commandPool,
    VkCommandPoolResetFlags flags)
{
    struct shim_device_entry dev;
    if (!get_device_entry(device, &dev) || !dev.real_ResetCommandPool) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = dev.real_ResetCommandPool(
        device, commandPool, flags | VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT);
    if (res == VK_SUCCESS && dev.real_TrimCommandPool) {
        dev.real_TrimCommandPool(device, commandPool, 0U);
    }
    spin_lock();
    g_cmd_resets += 1U;
    spin_unlock();
    return res;
}

static VkResult shim_ResetCommandBuffer(
    VkCommandBuffer commandBuffer,
    VkCommandBufferResetFlags flags)
{
    struct shim_device_entry dev;
    if (!get_first_active_device(&dev) || !dev.real_ResetCommandBuffer) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return dev.real_ResetCommandBuffer(
        commandBuffer, flags | VK_COMMAND_BUFFER_RESET_RELEASE_RESOURCES_BIT);
}

static void shim_DestroyDevice(
    VkDevice device,
    const VkAllocationCallbacks *pAllocator)
{
    struct shim_device_entry dev;
    if (get_device_entry(device, &dev) && dev.real_DestroyDevice) {
        dev.real_DestroyDevice(device, pAllocator);
    }
    remove_device(device);
}

static PFN_vkVoidFunction shim_GetDeviceProcAddr(
    VkDevice device,
    const char *pName)
{
    if (!pName) {
        return NULL;
    }
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) {
        return (PFN_vkVoidFunction)shim_GetDeviceProcAddr;
    }
    if (strcmp(pName, "vkDestroyDevice") == 0) {
        return (PFN_vkVoidFunction)shim_DestroyDevice;
    }
    struct shim_device_entry dev;
    bool has_dev = (device != NULL) && get_device_entry(device, &dev);
    if (has_dev && dev.needs_shim) {
        if (strcmp(pName, "vkAllocateMemory") == 0) {
            return (PFN_vkVoidFunction)shim_AllocateMemory;
        }
        if (strcmp(pName, "vkFreeMemory") == 0) {
            return (PFN_vkVoidFunction)shim_FreeMemory;
        }
        if (strcmp(pName, "vkCreateDescriptorPool") == 0) {
            return (PFN_vkVoidFunction)shim_CreateDescriptorPool;
        }
        if (strcmp(pName, "vkDestroyDescriptorPool") == 0) {
            return (PFN_vkVoidFunction)shim_DestroyDescriptorPool;
        }
        if (strcmp(pName, "vkCreateGraphicsPipelines") == 0) {
            return (PFN_vkVoidFunction)shim_CreateGraphicsPipelines;
        }
        if (strcmp(pName, "vkDestroyPipeline") == 0) {
            return (PFN_vkVoidFunction)shim_DestroyPipeline;
        }
        if (strcmp(pName, "vkResetCommandPool") == 0) {
            return (PFN_vkVoidFunction)shim_ResetCommandPool;
        }
        if (strcmp(pName, "vkResetCommandBuffer") == 0) {
            return (PFN_vkVoidFunction)shim_ResetCommandBuffer;
        }
    }
    if (has_dev && dev.real_gdpa) {
        return dev.real_gdpa(device, pName);
    }
    return NULL;
}

static VkResult shim_CreateDevice(
    VkPhysicalDevice phys,
    const VkDeviceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDevice *pDevice)
{
    struct shim_instance_entry inst;
    if (!get_instance_entry_for_phys(phys, &inst) || !inst.real_CreateDevice) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (!is_bifrost_shim_needed(&inst, phys)) {
        VkResult raw_res = inst.real_CreateDevice(phys, pCreateInfo, pAllocator, pDevice);
        if (raw_res == VK_SUCCESS && pDevice && *pDevice && inst.real_GetDeviceProcAddr) {
            record_device(*pDevice, inst.real_GetDeviceProcAddr, false);
        }
        return raw_res;
    }

    struct PanvkSanitizedDeviceCreate sanitized;
    panvk_bifrost_sanitize_device_create_info(pCreateInfo, &sanitized);
    VkResult res = inst.real_CreateDevice(phys, &sanitized.info, pAllocator, pDevice);
    panvk_bifrost_free_sanitized_device_create(&sanitized);

    if (res == VK_SUCCESS && pDevice && *pDevice && inst.real_GetDeviceProcAddr) {
        record_device(*pDevice, inst.real_GetDeviceProcAddr, true);
    }

    __android_log_print(SHIM_ANDROID_LOG_INFO, SHIM_LOG_TAG,
        "vkCreateDevice(sanitized exts=%u) -> %d",
        sanitized.info.enabledExtensionCount, (int)res);
    return res;
}

static void shim_DestroyInstance(
    VkInstance instance,
    const VkAllocationCallbacks *pAllocator)
{
    struct shim_instance_entry inst;
    if (get_instance_entry(instance, &inst) && inst.real_DestroyInstance) {
        inst.real_DestroyInstance(instance, pAllocator);
    }
    remove_instance(instance);
}

static PFN_vkVoidFunction lookup_intercept(const char *pName)
{
    if (!pName) {
        return NULL;
    }
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures2") == 0) {
        return (PFN_vkVoidFunction)shim_GetPhysicalDeviceFeatures2;
    }
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures2KHR") == 0) {
        return (PFN_vkVoidFunction)shim_GetPhysicalDeviceFeatures2KHR;
    }
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2") == 0) {
        return (PFN_vkVoidFunction)shim_GetPhysicalDeviceProperties2;
    }
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2KHR") == 0) {
        return (PFN_vkVoidFunction)shim_GetPhysicalDeviceProperties2KHR;
    }
    if (strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) {
        return (PFN_vkVoidFunction)shim_EnumerateDeviceExtensionProperties;
    }
    if (strcmp(pName, "vkCreateDevice") == 0) {
        return (PFN_vkVoidFunction)shim_CreateDevice;
    }
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) {
        return (PFN_vkVoidFunction)shim_GetDeviceProcAddr;
    }
    if (strcmp(pName, "vkDestroyInstance") == 0) {
        return (PFN_vkVoidFunction)shim_DestroyInstance;
    }
    return NULL;
}

static PFN_vkVoidFunction shim_GetInstanceProcAddr(
    VkInstance instance,
    const char *pName);

static VkResult shim_CreateInstance_with_fns(
    PFN_vkCreateInstance real_create,
    PFN_vkGetInstanceProcAddr real_gipa,
    const VkInstanceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkInstance *pInstance)
{
    if (!real_create) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = real_create(pCreateInfo, pAllocator, pInstance);
    if (res == VK_SUCCESS && pInstance && *pInstance && real_gipa) {
        record_instance(*pInstance, real_gipa);
    }
    return res;
}

static VkResult shim_hal_CreateInstance(
    const VkInstanceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkInstance *pInstance);

static PFN_vkVoidFunction shim_GetInstanceProcAddr(
    VkInstance instance,
    const char *pName)
{
    if (!pName) {
        return NULL;
    }
    if (strcmp(pName, "vkGetInstanceProcAddr") == 0) {
        return (PFN_vkVoidFunction)shim_GetInstanceProcAddr;
    }
    if (instance == NULL && strcmp(pName, "vkCreateInstance") == 0) {
        return (PFN_vkVoidFunction)shim_hal_CreateInstance;
    }
    PFN_vkVoidFunction intercepted = lookup_intercept(pName);
    if (intercepted) {
        return intercepted;
    }
    if (instance != NULL) {
        struct shim_instance_entry inst;
        if (get_instance_entry(instance, &inst) && inst.real_gipa) {
            return inst.real_gipa(instance, pName);
        }
    }
    if (ensure_real_driver_loaded() && g_real_icd_gipa) {
        return g_real_icd_gipa(instance, pName);
    }
    return NULL;
}

static PFN_vkGetInstanceProcAddr g_hal_gipa = NULL;
static PFN_vkCreateInstance g_hal_create_instance = NULL;
static PFN_vkEnumerateInstanceExtensionProperties g_hal_enum_inst_ext = NULL;

static VkResult shim_hal_EnumerateInstanceExtensionProperties(
    const char *pLayerName,
    uint32_t *pPropertyCount,
    VkExtensionProperties *pProperties)
{
    if (!g_hal_enum_inst_ext) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return g_hal_enum_inst_ext(pLayerName, pPropertyCount, pProperties);
}

static VkResult shim_hal_CreateInstance(
    const VkInstanceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkInstance *pInstance)
{
    PFN_vkCreateInstance create_fn = g_hal_create_instance;
    PFN_vkGetInstanceProcAddr gipa_fn = g_hal_gipa;
    if (!create_fn && ensure_real_driver_loaded() && g_real_icd_gipa) {
        gipa_fn = g_real_icd_gipa;
        create_fn = (PFN_vkCreateInstance)g_real_icd_gipa(NULL, "vkCreateInstance");
    }
    return shim_CreateInstance_with_fns(create_fn, gipa_fn, pCreateInfo, pAllocator, pInstance);
}

static int shim_hal_close(struct hw_device_t *dev)
{
    struct shim_hwvulkan_device_t *wrap = (struct shim_hwvulkan_device_t *)dev;
    int rc = 0;
    if (wrap) {
        if (wrap->real_dev && wrap->real_dev->common.close) {
            rc = wrap->real_dev->common.close(&wrap->real_dev->common);
        }
        free(wrap);
    }
    return rc;
}

static int shim_hal_open(
    const struct hw_module_t *module,
    const char *id,
    struct hw_device_t **device)
{
    (void)module;
    if (!ensure_real_driver_loaded() || !g_real_hmi || !g_real_hmi->common.methods || !g_real_hmi->common.methods->open) {
        return -1;
    }
    if (!id || strcmp(id, HWVULKAN_DEVICE_0) != 0 || !device) {
        return -1;
    }

    struct hw_device_t *real_hw_dev = NULL;
    int rc = g_real_hmi->common.methods->open(&g_real_hmi->common, id, &real_hw_dev);
    if (rc != 0 || !real_hw_dev) {
        __android_log_print(SHIM_ANDROID_LOG_ERROR, SHIM_LOG_TAG, "real hal open failed: %d", rc);
        return rc != 0 ? rc : -1;
    }

    struct hwvulkan_device_t *real_vk_dev = (struct hwvulkan_device_t *)real_hw_dev;
    struct shim_hwvulkan_device_t *wrap = (struct shim_hwvulkan_device_t *)calloc(1U, sizeof(*wrap));
    if (!wrap) {
        if (real_hw_dev->close) {
            real_hw_dev->close(real_hw_dev);
        }
        return -1;
    }

    spin_lock();
    g_hal_enum_inst_ext = real_vk_dev->EnumerateInstanceExtensionProperties;
    g_hal_create_instance = real_vk_dev->CreateInstance;
    g_hal_gipa = real_vk_dev->GetInstanceProcAddr;
    spin_unlock();

    wrap->real_dev = real_vk_dev;
    wrap->wrapper.common.tag = HARDWARE_DEVICE_TAG;
    wrap->wrapper.common.version = HWVULKAN_DEVICE_API_VERSION_0_1;
    wrap->wrapper.common.module = (struct hw_module_t *)&HMI.common;
    wrap->wrapper.common.close = shim_hal_close;
    wrap->wrapper.EnumerateInstanceExtensionProperties = shim_hal_EnumerateInstanceExtensionProperties;
    wrap->wrapper.CreateInstance = shim_hal_CreateInstance;
    wrap->wrapper.GetInstanceProcAddr = shim_GetInstanceProcAddr;

    *device = &wrap->wrapper.common;
    return 0;
}

static struct hw_module_methods_t g_shim_methods = {
    .open = shim_hal_open,
};

__attribute__((visibility("default")))
struct hwvulkan_module_t HMI = {
    .common = {
        .tag = HARDWARE_MODULE_TAG,
        .module_api_version = HWVULKAN_MODULE_API_VERSION_0_1,
        .hal_api_version = HARDWARE_HAL_API_VERSION,
        .id = HWVULKAN_HARDWARE_MODULE_ID,
        .name = "PanVK Bifrost DXVK Shim HAL",
        .author = "Singularity-recompiled",
        .methods = &g_shim_methods,
        .dso = NULL,
        .reserved = {0},
    },
};

__attribute__((visibility("default")))
VkResult vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *pSupportedVersion)
{
    if (!ensure_real_driver_loaded() || !g_real_icd_negotiate) {
        if (pSupportedVersion && *pSupportedVersion > 5U) {
            *pSupportedVersion = 5U;
        }
        return VK_SUCCESS;
    }
    return g_real_icd_negotiate(pSupportedVersion);
}

__attribute__((visibility("default")))
PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName)
{
    if (!ensure_real_driver_loaded()) {
        return NULL;
    }
    return shim_GetInstanceProcAddr(instance, pName);
}

__attribute__((visibility("default")))
PFN_vkVoidFunction vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName)
{
    PFN_vkVoidFunction intercepted = lookup_intercept(pName);
    if (intercepted) {
        return intercepted;
    }
    if (!ensure_real_driver_loaded() || !g_real_icd_gpda) {
        return NULL;
    }
    return g_real_icd_gpda(instance, pName);
}
