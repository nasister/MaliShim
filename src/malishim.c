// MaliShim: FCL Vulkan driver plugin (replacement vendor HAL)

#include <vulkan/vulkan.h>

#include <android/dlext.h>
#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>

#define TAG "malishim"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

// AOSP hardware.h / hwvulkan.h ABI
#define MAKE_TAG_CONSTANT(A, B, C, D) (((A) << 24) | ((B) << 16) | ((C) << 8) | (D))
#define HARDWARE_MODULE_TAG MAKE_TAG_CONSTANT('H', 'W', 'M', 'T')
#define HARDWARE_DEVICE_TAG MAKE_TAG_CONSTANT('H', 'W', 'D', 'T')
#define HARDWARE_MAKE_API_VERSION(maj, min) ((((maj) & 0xff) << 8) | ((min) & 0xff))
#define HARDWARE_MAKE_API_VERSION_2(maj, min, hdr) \
    ((((maj) & 0xff) << 24) | (((min) & 0xff) << 16) | ((hdr) & 0xffff))
#define HARDWARE_HAL_API_VERSION HARDWARE_MAKE_API_VERSION(1, 0)

#define HWVULKAN_HARDWARE_MODULE_ID "vulkan"
#define HWVULKAN_MODULE_API_VERSION_0_1 HARDWARE_MAKE_API_VERSION(0, 1)
#define HWVULKAN_DEVICE_API_VERSION_0_1 HARDWARE_MAKE_API_VERSION_2(0, 1, 0)
#define HWVULKAN_DEVICE_0 "vk0"

typedef struct hw_module_t hw_module_t;
typedef struct hw_device_t hw_device_t;

typedef struct hw_module_methods_t {
    int (*open)(const hw_module_t* module, const char* id, hw_device_t** device);
} hw_module_methods_t;

struct hw_module_t {
    uint32_t tag;
    uint16_t module_api_version;
    uint16_t hal_api_version;
    const char* id;
    const char* name;
    const char* author;
    hw_module_methods_t* methods;
    void* dso;
    uint64_t reserved[32 - 7];
};

struct hw_device_t {
    uint32_t tag;
    uint32_t version;
    hw_module_t* module;
    uint64_t reserved[12];
    int (*close)(hw_device_t* device);
};

typedef struct hwvulkan_module_t {
    hw_module_t common;
} hwvulkan_module_t;

typedef struct hwvulkan_device_t {
    hw_device_t common;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
    PFN_vkCreateInstance CreateInstance;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
} hwvulkan_device_t;

#define EXT_SPEC_VERSION 3

#ifndef VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME
#define VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME "VK_KHR_vertex_attribute_divisor"
#endif
#ifndef VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_KHR
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_KHR \
    ((VkStructureType) 1000525000)
#endif
#ifndef VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR \
    ((VkStructureType) 1000190002)
#endif

#define MAX_TRACKED_PHYSICAL_DEVICES 8

struct chain_node {
    VkStructureType sType;
    void* pNext;
};

struct driver_mode {
    bool translate;             // EXT divisor requested -> map to KHR
    bool add_khr;
    bool divisor_feature;
    bool zero_divisor_feature;
    bool spoof_vp_stores;
    VkExtensionProperties* merged_exts;
    uint32_t merged_ext_count;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static hwvulkan_device_t* g_real_dev;
static bool g_real_load_attempted;
static bool g_real_ready;
static VkInstance g_instance;

static struct {
    PFN_vkEnumerateDeviceExtensionProperties enumerate_device_extension_properties;
    PFN_vkGetPhysicalDeviceFeatures get_physical_device_features;
    PFN_vkGetPhysicalDeviceFeatures2 get_physical_device_features2;
    PFN_vkGetPhysicalDeviceFeatures2KHR get_physical_device_features2_khr;
    PFN_vkGetPhysicalDeviceProperties2 get_physical_device_properties2;
    PFN_vkGetPhysicalDeviceProperties2KHR get_physical_device_properties2_khr;
    PFN_vkCreateDevice create_device;
    PFN_vkGetDeviceProcAddr get_device_proc_addr;
    bool resolved;
} real;

static VkPhysicalDevice g_physical_devices[MAX_TRACKED_PHYSICAL_DEVICES];
static struct driver_mode g_physical_device_modes[MAX_TRACKED_PHYSICAL_DEVICES];
static uintptr_t g_physical_device_keys[MAX_TRACKED_PHYSICAL_DEVICES];
static int g_physical_device_count;

static bool resolve_real_procs(VkInstance instance);
static struct driver_mode driver_mode_of(VkPhysicalDevice physicalDevice);
static PFN_vkVoidFunction shim_get_device_proc_addr(VkDevice device, const char* pName);

static VkResult shim_enumerate_device_extension_properties(VkPhysicalDevice physicalDevice, const char* pLayerName,
                                                           uint32_t* pPropertyCount,
                                                           VkExtensionProperties* pProperties);
static VkResult shim_create_device(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo,
                                   const VkAllocationCallbacks* pAllocator, VkDevice* pDevice);
static void shim_get_physical_device_features(VkPhysicalDevice physicalDevice,
                                              VkPhysicalDeviceFeatures* pFeatures);
static void shim_get_physical_device_features2(VkPhysicalDevice physicalDevice,
                                               VkPhysicalDeviceFeatures2* pFeatures);
static void shim_get_physical_device_features2_khr(VkPhysicalDevice physicalDevice,
                                                   VkPhysicalDeviceFeatures2* pFeatures);
static void shim_get_physical_device_properties2(VkPhysicalDevice physicalDevice,
                                                 VkPhysicalDeviceProperties2* pProperties);
static void shim_get_physical_device_properties2_khr(VkPhysicalDevice physicalDevice,
                                                     VkPhysicalDeviceProperties2* pProperties);

static bool extension_list_contains(const VkExtensionProperties* list, uint32_t count, const char* name) {
    for (uint32_t i = 0; i < count; i++) {
        if (strcmp(list[i].extensionName, name) == 0) return true;
    }
    return false;
}

static struct chain_node* chain_find(const void* pNext, VkStructureType sType) {
    struct chain_node* node = (struct chain_node*) pNext;
    while (node != NULL) {
        if (node->sType == sType) return node;
        node = (struct chain_node*) node->pNext;
    }
    return NULL;
}

static void** chain_splice_tail(void** head_link, void* node) {
    struct chain_node* last = *head_link;
    if (last == NULL) {
        *head_link = node;
        return head_link;
    }
    while (last->pNext != NULL) last = (struct chain_node*) last->pNext;
    last->pNext = node;
    return &last->pNext;
}

typedef struct android_namespace_t* (*get_exported_namespace_fn)(const char*);

// Vendor HAL dependencies live in /vendor; the plugin runs in an isolated namespace.
static void* open_in_exported_namespace(const char* path) {
    static const char* kNamespaces[] = {"sphal", "vendor", "default"};
    void* dl_android = dlopen("libdl_android.so", RTLD_NOW | RTLD_LOCAL);
    if (dl_android == NULL) dl_android = RTLD_DEFAULT;
    get_exported_namespace_fn get_ns =
            (get_exported_namespace_fn) dlsym(dl_android, "android_get_exported_namespace");
    if (get_ns == NULL) get_ns = (get_exported_namespace_fn) dlsym(dl_android, "__loader_android_get_exported_namespace");
    if (get_ns == NULL) get_ns = (get_exported_namespace_fn) dlsym(RTLD_DEFAULT, "__loader_android_get_exported_namespace");
    if (get_ns == NULL) {
        LOGE("android_get_exported_namespace unavailable");
        return NULL;
    }
    for (size_t i = 0; i < sizeof(kNamespaces) / sizeof(kNamespaces[0]); i++) {
        struct android_namespace_t* ns = get_ns(kNamespaces[i]);
        if (ns == NULL) continue;
        android_dlextinfo info;
        memset(&info, 0, sizeof(info));
        info.flags = ANDROID_DLEXT_USE_NAMESPACE;
        info.library_namespace = ns;
        void* handle = android_dlopen_ext(path, RTLD_NOW | RTLD_LOCAL, &info);
        if (handle != NULL) return handle;
    }
    return NULL;
}

static bool open_vendor_library(const char* path) {
    if (path == NULL || path[0] == '\0') return false;
    void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) handle = open_in_exported_namespace(path);
    if (handle == NULL) {
        LOGE("failed to load vendor HAL %s: %s", path, dlerror());
        return false;
    }
    hwvulkan_module_t* module = (hwvulkan_module_t*) dlsym(handle, "HMI");
    if (module == NULL) {
        LOGE("%s: no HMI symbol: %s", path, dlerror());
        dlclose(handle);
        return false;
    }
    if (module->common.id == NULL || strcmp(module->common.id, HWVULKAN_HARDWARE_MODULE_ID) != 0) {
        LOGE("%s: invalid HAL id", path);
        dlclose(handle);
        return false;
    }
    if (module->common.methods == NULL || module->common.methods->open == NULL) {
        LOGE("%s: HAL module has no open method", path);
        dlclose(handle);
        return false;
    }
    hw_device_t* raw_device = NULL;
    int rc = module->common.methods->open(&module->common, HWVULKAN_DEVICE_0, &raw_device);
    if (rc != 0 || raw_device == NULL) {
        LOGE("%s: HAL open failed rc=%d", path, rc);
        dlclose(handle);
        return false;
    }
    g_real_dev = (hwvulkan_device_t*) raw_device;
    return true;
}

static bool load_real_vendor_hal(void) {
    if (g_real_ready) return true;
    if (g_real_load_attempted) return false;
    g_real_load_attempted = true;

    char sub_name[PROP_VALUE_MAX + 1] = {0};
    char platform[PROP_VALUE_MAX + 1] = {0};
    __system_property_get("ro.hardware.vulkan", sub_name);
    __system_property_get("ro.board.platform", platform);

    const char* prefixes[] = {"/vendor/lib64/hw/", "/odm/lib64/hw/", "/vendor/lib64/", "/odm/lib64/"};
    char path[256];
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        if (sub_name[0] != '\0') {
            snprintf(path, sizeof(path), "%svulkan.%s.so", prefixes[i], sub_name);
            if (open_vendor_library(path)) { g_real_ready = true; return true; }
        }
        if (platform[0] != '\0') {
            snprintf(path, sizeof(path), "%svulkan.%s.so", prefixes[i], platform);
            if (open_vendor_library(path)) { g_real_ready = true; return true; }
        }
        snprintf(path, sizeof(path), "%svulkan.so", prefixes[i]);
        if (open_vendor_library(path)) { g_real_ready = true; return true; }
    }
    LOGE("unable to open any real vendor Vulkan HAL");
    return false;
}

static bool resolve_real_procs(VkInstance instance) {
    if (instance != NULL && g_instance == NULL) g_instance = instance;
    if (real.resolved) return true;
    if (g_real_dev == NULL || g_real_dev->GetInstanceProcAddr == NULL || g_instance == NULL) return false;
    real.enumerate_device_extension_properties = (PFN_vkEnumerateDeviceExtensionProperties)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkEnumerateDeviceExtensionProperties");
    real.get_physical_device_features = (PFN_vkGetPhysicalDeviceFeatures)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkGetPhysicalDeviceFeatures");
    real.get_physical_device_features2 = (PFN_vkGetPhysicalDeviceFeatures2)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkGetPhysicalDeviceFeatures2");
    real.get_physical_device_features2_khr = (PFN_vkGetPhysicalDeviceFeatures2KHR)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkGetPhysicalDeviceFeatures2KHR");
    real.get_physical_device_properties2 = (PFN_vkGetPhysicalDeviceProperties2)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkGetPhysicalDeviceProperties2");
    real.get_physical_device_properties2_khr = (PFN_vkGetPhysicalDeviceProperties2KHR)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkGetPhysicalDeviceProperties2KHR");
    real.create_device = (PFN_vkCreateDevice)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkCreateDevice");
    real.get_device_proc_addr = (PFN_vkGetDeviceProcAddr)
            g_real_dev->GetInstanceProcAddr(g_instance, "vkGetDeviceProcAddr");
    real.resolved = true;
    return real.enumerate_device_extension_properties != NULL;
}

static struct driver_mode compute_driver_mode(VkPhysicalDevice physicalDevice) {
    struct driver_mode mode;
    memset(&mode, 0, sizeof(mode));
    if (!resolve_real_procs(NULL) || real.enumerate_device_extension_properties == NULL) return mode;

    uint32_t count = 0;
    if (real.enumerate_device_extension_properties(physicalDevice, NULL, &count, NULL) != VK_SUCCESS) {
        return mode;
    }
    VkExtensionProperties* list = NULL;
    if (count > 0) {
        list = malloc(count * sizeof(VkExtensionProperties));
        if (list == NULL ||
            real.enumerate_device_extension_properties(physicalDevice, NULL, &count, list) != VK_SUCCESS) {
            free(list);
            return mode;
        }
    }
    bool has_ext = extension_list_contains(list, count, VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME);
    bool has_khr = extension_list_contains(list, count, VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME);

    uint32_t merged_count = count + (has_ext ? 0 : 1);
    VkExtensionProperties* merged = malloc(merged_count * sizeof(VkExtensionProperties));
    if (merged != NULL) {
        if (count > 0) memcpy(merged, list, count * sizeof(VkExtensionProperties));
        if (!has_ext) {
            VkExtensionProperties* entry = &merged[count];
            memset(entry, 0, sizeof(*entry));
            strncpy(entry->extensionName, VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME,
                    sizeof(entry->extensionName) - 1);
            entry->specVersion = EXT_SPEC_VERSION;
        }
        mode.merged_exts = merged;
        mode.merged_ext_count = merged_count;
    }
    free(list);

    if (!has_ext && has_khr) {
        mode.translate = true;
        mode.add_khr = true;
        if (real.get_physical_device_features2 != NULL) {
            VkPhysicalDeviceVertexAttributeDivisorFeaturesKHR divisor_features = {
                    VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR,
                    NULL,
                    VK_FALSE,
                    VK_FALSE,
            };
            VkPhysicalDeviceFeatures2 features2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = NULL};
            features2.pNext = &divisor_features;
            real.get_physical_device_features2(physicalDevice, &features2);
            mode.divisor_feature = divisor_features.vertexAttributeInstanceRateDivisor == VK_TRUE;
            mode.zero_divisor_feature = divisor_features.vertexAttributeInstanceRateZeroDivisor == VK_TRUE;
        } else {
            mode.divisor_feature = true;
        }
    }

    if (real.get_physical_device_features != NULL) {
        VkPhysicalDeviceFeatures core_features;
        memset(&core_features, 0, sizeof(core_features));
        real.get_physical_device_features(physicalDevice, &core_features);
        mode.spoof_vp_stores = (core_features.vertexPipelineStoresAndAtomics == VK_FALSE);
    }
    return mode;
}

static struct driver_mode driver_mode_of(VkPhysicalDevice physicalDevice) {
    uintptr_t key = (uintptr_t) physicalDevice;
    int count = __atomic_load_n(&g_physical_device_count, __ATOMIC_ACQUIRE);
    for (int i = 0; i < count; i++) {
        if (__atomic_load_n(&g_physical_device_keys[i], __ATOMIC_ACQUIRE) == key) {
            return g_physical_device_modes[i];
        }
    }

    struct driver_mode mode = compute_driver_mode(physicalDevice);

    pthread_mutex_lock(&g_lock);
    bool registered = false;
    for (int i = 0; i < g_physical_device_count; i++) {
        if (g_physical_devices[i] == physicalDevice) {
            mode = g_physical_device_modes[i];
            registered = true;
            break;
        }
    }
    if (!registered && g_physical_device_count < MAX_TRACKED_PHYSICAL_DEVICES) {
        int idx = g_physical_device_count;
        g_physical_devices[idx] = physicalDevice;
        g_physical_device_modes[idx] = mode;
        __atomic_store_n(&g_physical_device_keys[idx], key, __ATOMIC_RELEASE);
        __atomic_store_n(&g_physical_device_count, idx + 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_lock);
    return mode;
}

static VkResult shim_enumerate_device_extension_properties(VkPhysicalDevice physicalDevice, const char* pLayerName,
                                                           uint32_t* pPropertyCount,
                                                           VkExtensionProperties* pProperties) {
    if (!resolve_real_procs(NULL) || real.enumerate_device_extension_properties == NULL) {
        LOGE("vkEnumerateDeviceExtensionProperties: real proc missing");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pLayerName != NULL) {
        return real.enumerate_device_extension_properties(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }
    if (pPropertyCount == NULL) return VK_ERROR_INITIALIZATION_FAILED;

    struct driver_mode mode = driver_mode_of(physicalDevice);
    if (mode.merged_exts == NULL) {
        return real.enumerate_device_extension_properties(physicalDevice, NULL, pPropertyCount, pProperties);
    }
    uint32_t total = mode.merged_ext_count;
    if (pProperties == NULL) {
        *pPropertyCount = total;
        return VK_SUCCESS;
    }
    uint32_t limit = *pPropertyCount < total ? *pPropertyCount : total;
    if (limit > 0) memcpy(pProperties, mode.merged_exts, limit * sizeof(VkExtensionProperties));
    *pPropertyCount = limit;
    return limit < total ? VK_INCOMPLETE : VK_SUCCESS;
}

static void shim_get_physical_device_features(VkPhysicalDevice physicalDevice,
                                              VkPhysicalDeviceFeatures* pFeatures) {
    if (real.get_physical_device_features == NULL || pFeatures == NULL) return;
    real.get_physical_device_features(physicalDevice, pFeatures);
    if (driver_mode_of(physicalDevice).spoof_vp_stores) {
        pFeatures->vertexPipelineStoresAndAtomics = VK_TRUE;
    }
}

static void shim_get_physical_device_features2(VkPhysicalDevice physicalDevice,
                                               VkPhysicalDeviceFeatures2* pFeatures) {
    if (real.get_physical_device_features2 == NULL || pFeatures == NULL) return;
    real.get_physical_device_features2(physicalDevice, pFeatures);
    if (driver_mode_of(physicalDevice).spoof_vp_stores) {
        pFeatures->features.vertexPipelineStoresAndAtomics = VK_TRUE;
    }
}

static void shim_get_physical_device_features2_khr(VkPhysicalDevice physicalDevice,
                                                   VkPhysicalDeviceFeatures2* pFeatures) {
    if (pFeatures == NULL) return;
    if (real.get_physical_device_features2_khr != NULL) {
        real.get_physical_device_features2_khr(physicalDevice, pFeatures);
    } else if (real.get_physical_device_features2 != NULL) {
        real.get_physical_device_features2(physicalDevice, pFeatures);
    } else {
        return;
    }
    if (driver_mode_of(physicalDevice).spoof_vp_stores) {
        pFeatures->features.vertexPipelineStoresAndAtomics = VK_TRUE;
    }
}

static void translate_properties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties,
                                  PFN_vkGetPhysicalDeviceProperties2 real_fn) {
    if (real_fn == NULL) return;
    if (pProperties == NULL) {
        real_fn(physicalDevice, pProperties);
        return;
    }
    struct driver_mode mode = driver_mode_of(physicalDevice);
    if (!mode.translate) {
        real_fn(physicalDevice, pProperties);
        return;
    }

    void** link = &pProperties->pNext;
    VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT* ext = NULL;
    while (*link != NULL) {
        struct chain_node* node = *link;
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_EXT) {
            ext = (VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT*) node;
            break;
        }
        link = &node->pNext;
    }
    if (ext == NULL) {
        real_fn(physicalDevice, pProperties);
        return;
    }

    VkPhysicalDeviceVertexAttributeDivisorPropertiesKHR khr;
    khr.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_KHR;
    khr.pNext = ext->pNext;
    khr.maxVertexAttribDivisor = 0;
    khr.supportsNonZeroFirstInstance = VK_FALSE;

    *link = &khr;
    real_fn(physicalDevice, pProperties);
    ext->maxVertexAttribDivisor = khr.maxVertexAttribDivisor;
    *link = ext;
}

static void shim_get_physical_device_properties2(VkPhysicalDevice physicalDevice,
                                                 VkPhysicalDeviceProperties2* pProperties) {
    if (real.get_physical_device_properties2 == NULL) return;
    translate_properties2(physicalDevice, pProperties, real.get_physical_device_properties2);
}

static void shim_get_physical_device_properties2_khr(VkPhysicalDevice physicalDevice,
                                                     VkPhysicalDeviceProperties2* pProperties) {
    if (real.get_physical_device_properties2_khr != NULL) {
        translate_properties2(physicalDevice, pProperties,
                              (PFN_vkGetPhysicalDeviceProperties2) real.get_physical_device_properties2_khr);
    } else if (real.get_physical_device_properties2 != NULL) {
        translate_properties2(physicalDevice, pProperties, real.get_physical_device_properties2);
    }
}

static VkResult shim_create_device(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo,
                                   const VkAllocationCallbacks* pAllocator, VkDevice* pDevice) {
    if (!resolve_real_procs(NULL) || real.create_device == NULL) {
        LOGE("vkCreateDevice: real proc missing");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pCreateInfo == NULL) return real.create_device(physicalDevice, pCreateInfo, pAllocator, pDevice);

    struct driver_mode mode = driver_mode_of(physicalDevice);

    bool ext_enabled = false;
    bool khr_enabled = false;
    if (mode.translate) {
        for (uint32_t i = 0; i < pCreateInfo->enabledExtensionCount; i++) {
            const char* name = pCreateInfo->ppEnabledExtensionNames[i];
            if (name == NULL) continue;
            if (strcmp(name, VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME) == 0) {
                ext_enabled = true;
            } else if (strcmp(name, VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME) == 0) {
                khr_enabled = true;
            }
        }
    }

    VkPhysicalDeviceFeatures patched_features;
    bool features_copied = false;
    VkPhysicalDeviceFeatures2* chained_features = NULL;
    VkBool32 saved_vp = VK_FALSE;
    if (mode.spoof_vp_stores) {
        chained_features = (VkPhysicalDeviceFeatures2*) chain_find(
                pCreateInfo->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
        if (chained_features != NULL && chained_features->features.vertexPipelineStoresAndAtomics == VK_TRUE) {
            saved_vp = VK_TRUE;
            chained_features->features.vertexPipelineStoresAndAtomics = VK_FALSE;
        }
        if (pCreateInfo->pEnabledFeatures != NULL &&
            pCreateInfo->pEnabledFeatures->vertexPipelineStoresAndAtomics == VK_TRUE &&
            pCreateInfo->pEnabledFeatures !=
                    (chained_features != NULL ? &chained_features->features : NULL)) {
            patched_features = *pCreateInfo->pEnabledFeatures;
            patched_features.vertexPipelineStoresAndAtomics = VK_FALSE;
            features_copied = true;
        }
    }

    VkDeviceCreateInfo patched = *pCreateInfo;
    if (features_copied) patched.pEnabledFeatures = &patched_features;

    const char* stack_names[32];
    const char** names = NULL;
    bool names_heap = false;
    VkPhysicalDeviceVertexAttributeDivisorFeaturesKHR injected = {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR,
            NULL,
            mode.divisor_feature ? VK_TRUE : VK_FALSE,
            mode.zero_divisor_feature ? VK_TRUE : VK_FALSE,
    };
    VkPhysicalDeviceVertexAttributeDivisorFeaturesKHR* app_features = NULL;
    VkBool32 saved_divisor = VK_FALSE;
    VkBool32 saved_zero_divisor = VK_FALSE;
    void** restore = NULL;

    if (mode.translate && ext_enabled) {
        uint32_t needed = pCreateInfo->enabledExtensionCount + 1;
        if (needed <= (uint32_t) (sizeof(stack_names) / sizeof(stack_names[0]))) {
            names = stack_names;
        } else {
            names = malloc((size_t) needed * sizeof(char*));
            names_heap = (names != NULL);
        }
        if (names == NULL) {
            if (saved_vp && chained_features != NULL) {
                chained_features->features.vertexPipelineStoresAndAtomics = VK_TRUE;
            }
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        uint32_t count = 0;
        for (uint32_t i = 0; i < pCreateInfo->enabledExtensionCount; i++) {
            const char* name = pCreateInfo->ppEnabledExtensionNames[i];
            if (name != NULL && strcmp(name, VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME) == 0) continue;
            names[count++] = name;
        }
        if (mode.add_khr && !khr_enabled) names[count++] = VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME;
        patched.ppEnabledExtensionNames = names;
        patched.enabledExtensionCount = count;

        app_features = (VkPhysicalDeviceVertexAttributeDivisorFeaturesKHR*) chain_find(
                patched.pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR);
        if (app_features != NULL) {
            if (!mode.divisor_feature && app_features->vertexAttributeInstanceRateDivisor == VK_TRUE) {
                saved_divisor = VK_TRUE;
                app_features->vertexAttributeInstanceRateDivisor = VK_FALSE;
            }
            if (!mode.zero_divisor_feature && app_features->vertexAttributeInstanceRateZeroDivisor == VK_TRUE) {
                saved_zero_divisor = VK_TRUE;
                app_features->vertexAttributeInstanceRateZeroDivisor = VK_FALSE;
            }
        } else {
            restore = chain_splice_tail((void**) &patched.pNext, &injected);
        }
    }

    VkResult result = real.create_device(physicalDevice, &patched, pAllocator, pDevice);

    if (restore != NULL) *restore = NULL;
    if (saved_divisor) app_features->vertexAttributeInstanceRateDivisor = VK_TRUE;
    if (saved_zero_divisor) app_features->vertexAttributeInstanceRateZeroDivisor = VK_TRUE;
    if (saved_vp && chained_features != NULL) {
        chained_features->features.vertexPipelineStoresAndAtomics = VK_TRUE;
    }
    if (names_heap) free(names);
    return result;
}

static PFN_vkVoidFunction shim_get_device_proc_addr(VkDevice device, const char* pName) {
    if (pName == NULL) return NULL;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) {
        return (PFN_vkVoidFunction) &shim_get_device_proc_addr;
    }
    if (real.get_device_proc_addr == NULL) return NULL;
    return real.get_device_proc_addr(device, pName);
}

static VkResult hal_enumerate_instance_extension_properties(const char* pLayerName, uint32_t* pPropertyCount,
                                                            VkExtensionProperties* pProperties) {
    if (!g_real_ready) return VK_ERROR_INITIALIZATION_FAILED;
    return g_real_dev->EnumerateInstanceExtensionProperties(pLayerName, pPropertyCount, pProperties);
}

static VkResult hal_create_instance(const VkInstanceCreateInfo* pCreateInfo,
                                    const VkAllocationCallbacks* pAllocator, VkInstance* pInstance) {
    if (!g_real_ready) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult result = g_real_dev->CreateInstance(pCreateInfo, pAllocator, pInstance);
    if (result == VK_SUCCESS && pInstance != NULL) {
        g_instance = *pInstance;
        resolve_real_procs(g_instance);
    }
    return result;
}

static PFN_vkVoidFunction hal_get_instance_proc_addr(VkInstance instance, const char* pName) {
    if (pName == NULL) return NULL;
    if (instance != NULL && g_instance == NULL) {
        g_instance = instance;
    }
    if (!g_real_ready || g_real_dev->GetInstanceProcAddr == NULL) return NULL;

    if (pName[0] == 'v' && pName[1] == 'k') {
        if (strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_enumerate_device_extension_properties;
        }
        if (strcmp(pName, "vkCreateDevice") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_create_device;
        }
        if (strcmp(pName, "vkGetPhysicalDeviceFeatures") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_get_physical_device_features;
        }
        if (strcmp(pName, "vkGetPhysicalDeviceFeatures2") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_get_physical_device_features2;
        }
        if (strcmp(pName, "vkGetPhysicalDeviceFeatures2KHR") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_get_physical_device_features2_khr;
        }
        if (strcmp(pName, "vkGetPhysicalDeviceProperties2") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_get_physical_device_properties2;
        }
        if (strcmp(pName, "vkGetPhysicalDeviceProperties2KHR") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_get_physical_device_properties2_khr;
        }
        if (strcmp(pName, "vkGetDeviceProcAddr") == 0) {
            resolve_real_procs(instance);
            return (PFN_vkVoidFunction) &shim_get_device_proc_addr;
        }
        if (strcmp(pName, "vkGetInstanceProcAddr") == 0) {
            return (PFN_vkVoidFunction) &hal_get_instance_proc_addr;
        }
    }
    return g_real_dev->GetInstanceProcAddr(instance, pName);
}

static hwvulkan_device_t g_shim_device;
extern hwvulkan_module_t HMI;

static int hal_device_close(hw_device_t* device) {
    (void) device;
    return 0;
}

static int hal_module_open(const hw_module_t* module, const char* id, hw_device_t** device) {
    (void) module;
    if (device == NULL) return -1;
    if (id != NULL && strcmp(id, HWVULKAN_DEVICE_0) != 0) {
        LOGE("hal_module_open: unsupported device id '%s'", id);
        return -1;
    }
    if (!load_real_vendor_hal()) return -1;

    memset(&g_shim_device, 0, sizeof(g_shim_device));
    g_shim_device.common.tag = HARDWARE_DEVICE_TAG;
    g_shim_device.common.version = HWVULKAN_DEVICE_API_VERSION_0_1;
    g_shim_device.common.module = &HMI.common;
    g_shim_device.common.close = hal_device_close;
    g_shim_device.EnumerateInstanceExtensionProperties = hal_enumerate_instance_extension_properties;
    g_shim_device.CreateInstance = hal_create_instance;
    g_shim_device.GetInstanceProcAddr = hal_get_instance_proc_addr;
    *device = &g_shim_device.common;
    return 0;
}

static hw_module_methods_t g_module_methods = {
        .open = hal_module_open,
};

__attribute__((visibility("default"), used))
hwvulkan_module_t HMI = {
        .common = {
                .tag = HARDWARE_MODULE_TAG,
                .module_api_version = HWVULKAN_MODULE_API_VERSION_0_1,
                .hal_api_version = HARDWARE_HAL_API_VERSION,
                .id = HWVULKAN_HARDWARE_MODULE_ID,
                .name = "MaliShim Vulkan HAL",
                .author = "nasister",
                .methods = &g_module_methods,
                .dso = NULL,
        },
};
