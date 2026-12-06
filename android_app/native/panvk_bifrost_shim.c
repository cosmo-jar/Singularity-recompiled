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

struct shim_instance_entry {
    bool active;
    VkInstance instance;
    PFN_vkGetInstanceProcAddr real_gipa;
    PFN_vkDestroyInstance real_DestroyInstance;
    PFN_vkGetPhysicalDeviceProperties real_GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceProperties2 real_GetPhysicalDeviceProperties2;
    PFN_vkGetPhysicalDeviceProperties2 real_GetPhysicalDeviceProperties2KHR;
    PFN_vkGetPhysicalDeviceFeatures2 real_GetPhysicalDeviceFeatures2;
    PFN_vkGetPhysicalDeviceFeatures2 real_GetPhysicalDeviceFeatures2KHR;
    PFN_vkEnumerateDeviceExtensionProperties real_EnumerateDeviceExtensionProperties;
    PFN_vkCreateDevice real_CreateDevice;
};

struct shim_phys_entry {
    bool active;
    VkPhysicalDevice phys;
    VkInstance instance;
    bool needs_shim;
};

static volatile int g_lock = 0;
static bool g_real_attempted = false;
static void *g_real_handle = NULL;
static const struct hwvulkan_module_t *g_real_hmi = NULL;
static PFN_vkNegotiateLoaderICDInterfaceVersion g_real_icd_negotiate = NULL;
static PFN_vkGetInstanceProcAddr g_real_icd_gipa = NULL;
static PFN_vkGetPhysicalDeviceProcAddr g_real_icd_gpda = NULL;
static struct shim_instance_entry g_instances[MAX_INSTANCES];
static struct shim_phys_entry g_phys[MAX_PHYS_CACHE];

static void spin_lock(void)
{
    while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE) != 0) {
    }
}

static void spin_unlock(void)
{
    __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE);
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
        return inst.real_CreateDevice(phys, pCreateInfo, pAllocator, pDevice);
    }

    struct PanvkSanitizedDeviceCreate sanitized;
    panvk_bifrost_sanitize_device_create_info(pCreateInfo, &sanitized);
    VkResult res = inst.real_CreateDevice(phys, &sanitized.info, pAllocator, pDevice);
    panvk_bifrost_free_sanitized_device_create(&sanitized);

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
