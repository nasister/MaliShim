#include <jni.h>
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNAVAIL "\xe4\xb8\x8d\xe5\x8f\xaf\xe7\x94\xa8"

static void fmt_version(uint32_t v, char *out, size_t n) {
    snprintf(out, n, "%u.%u.%u", VK_VERSION_MAJOR(v), VK_VERSION_MINOR(v), VK_VERSION_PATCH(v));
}

static void copy_str(char *dst, size_t n, const char *src) {
    if (src == NULL || src[0] == '\0') {
        snprintf(dst, n, "%s", UNAVAIL);
        return;
    }
    snprintf(dst, n, "%s", src);
}

static void probe(char *loader, size_t loader_n,
                  char *api, size_t api_n,
                  char *devname, size_t devname_n,
                  char *drvname, size_t drvname_n,
                  char *drvinfo, size_t drvinfo_n,
                  char *drvver, size_t drvver_n) {
    snprintf(loader, loader_n, "%s", UNAVAIL);
    snprintf(api, api_n, "%s", UNAVAIL);
    snprintf(devname, devname_n, "%s", UNAVAIL);
    snprintf(drvname, drvname_n, "%s", UNAVAIL);
    snprintf(drvinfo, drvinfo_n, "%s", UNAVAIL);
    snprintf(drvver, drvver_n, "%s", UNAVAIL);

    void *lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (lib == NULL) return;

    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr) dlsym(lib, "vkGetInstanceProcAddr");
    if (gipa == NULL) {
        dlclose(lib);
        return;
    }

    uint32_t instance_ver = VK_API_VERSION_1_0;
    PFN_vkEnumerateInstanceVersion enum_ver =
            (PFN_vkEnumerateInstanceVersion) gipa(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
    if (enum_ver != NULL) {
        uint32_t v = 0;
        if (enum_ver(&v) == VK_SUCCESS) instance_ver = v;
    }
    fmt_version(instance_ver, loader, loader_n);

    PFN_vkCreateInstance create_instance =
            (PFN_vkCreateInstance) gipa(VK_NULL_HANDLE, "vkCreateInstance");
    if (create_instance == NULL) {
        dlclose(lib);
        return;
    }

    VkApplicationInfo app;
    memset(&app, 0, sizeof(app));
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "MaliShim";
    app.applicationVersion = 1;
    app.pEngineName = "MaliShim";
    app.engineVersion = 1;
    app.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;

    VkInstance inst = VK_NULL_HANDLE;
    if (create_instance(&ici, NULL, &inst) != VK_SUCCESS || inst == VK_NULL_HANDLE) {
        dlclose(lib);
        return;
    }

    PFN_vkDestroyInstance destroy_instance =
            (PFN_vkDestroyInstance) gipa(inst, "vkDestroyInstance");
    PFN_vkEnumeratePhysicalDevices enum_phys =
            (PFN_vkEnumeratePhysicalDevices) gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties get_props =
            (PFN_vkGetPhysicalDeviceProperties) gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkEnumerateDeviceExtensionProperties enum_ext =
            (PFN_vkEnumerateDeviceExtensionProperties) gipa(inst, "vkEnumerateDeviceExtensionProperties");
    PFN_vkGetPhysicalDeviceProperties2 get_props2 =
            (PFN_vkGetPhysicalDeviceProperties2) gipa(inst, "vkGetPhysicalDeviceProperties2");
    PFN_vkGetPhysicalDeviceProperties2 get_props2_khr =
            (PFN_vkGetPhysicalDeviceProperties2) gipa(inst, "vkGetPhysicalDeviceProperties2KHR");

    if (enum_phys == NULL || get_props == NULL) goto cleanup;

    uint32_t count = 0;
    if (enum_phys(inst, &count, NULL) != VK_SUCCESS || count == 0) goto cleanup;
    VkPhysicalDevice *devs = (VkPhysicalDevice *) calloc(count, sizeof(VkPhysicalDevice));
    if (devs == NULL) goto cleanup;
    if (enum_phys(inst, &count, devs) != VK_SUCCESS || count == 0) {
        free(devs);
        goto cleanup;
    }

    VkPhysicalDevice phys = devs[0];
    free(devs);

    VkPhysicalDeviceProperties prop;
    memset(&prop, 0, sizeof(prop));
    get_props(phys, &prop);

    fmt_version(prop.apiVersion, api, api_n);
    copy_str(devname, devname_n, prop.deviceName);
    snprintf(drvver, drvver_n, "0x%08x", prop.driverVersion);

    int has_driver_ext = 0;
    if (enum_ext != NULL) {
        uint32_t ec = 0;
        if (enum_ext(phys, NULL, &ec, NULL) == VK_SUCCESS && ec > 0) {
            VkExtensionProperties *exts =
                    (VkExtensionProperties *) calloc(ec, sizeof(VkExtensionProperties));
            if (exts != NULL) {
                if (enum_ext(phys, NULL, &ec, exts) == VK_SUCCESS) {
                    for (uint32_t i = 0; i < ec; i++) {
                        if (strcmp(exts[i].extensionName, "VK_KHR_driver_properties") == 0) {
                            has_driver_ext = 1;
                            break;
                        }
                    }
                }
                free(exts);
            }
        }
    }

    int can_query_driver_props = (prop.apiVersion >= VK_API_VERSION_1_2) || has_driver_ext;
    PFN_vkGetPhysicalDeviceProperties2 fn2 = NULL;
    if (prop.apiVersion >= VK_API_VERSION_1_1 && get_props2 != NULL) {
        fn2 = get_props2;
    } else if (get_props2_khr != NULL) {
        fn2 = get_props2_khr;
    }
    if (can_query_driver_props && fn2 != NULL) {
        VkPhysicalDeviceDriverProperties dp;
        memset(&dp, 0, sizeof(dp));
        dp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
        VkPhysicalDeviceProperties2 p2;
        memset(&p2, 0, sizeof(p2));
        p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        p2.pNext = &dp;
        fn2(phys, &p2);
        copy_str(drvname, drvname_n, dp.driverName);
        copy_str(drvinfo, drvinfo_n, dp.driverInfo);
    }

cleanup:
    if (destroy_instance != NULL) destroy_instance(inst, NULL);
    dlclose(lib);
}

JNIEXPORT jobjectArray JNICALL
Java_com_malishim_MainActivity_nativeVulkanInfo(JNIEnv *env, jclass clazz) {
    (void) clazz;

    char loader[32], api[32], devname[256], drvname[128], drvinfo[256], drvver[32];
    probe(loader, sizeof(loader), api, sizeof(api),
          devname, sizeof(devname), drvname, sizeof(drvname),
          drvinfo, sizeof(drvinfo), drvver, sizeof(drvver));

    const char *vals[6] = {loader, api, devname, drvname, drvinfo, drvver};
    jclass str_cls = (*env)->FindClass(env, "java/lang/String");
    if (str_cls == NULL) return NULL;
    jobjectArray arr = (*env)->NewObjectArray(env, 6, str_cls, NULL);
    if (arr == NULL) return NULL;
    for (int i = 0; i < 6; i++) {
        jstring s = (*env)->NewStringUTF(env, vals[i]);
        if (s == NULL) return NULL;
        (*env)->SetObjectArrayElement(env, arr, i, s);
        (*env)->DeleteLocalRef(env, s);
    }
    return arr;
}
