/*
 * OpenXR API layer: OpenGL sessions for Windows apps running under Wine.
 *
 * Proton's wineopenxr forwards XrGraphicsBindingOpenGLWin32KHR untouched to the
 * Linux runtime, which rejects it with XR_ERROR_GRAPHICS_DEVICE_INVALID. Wine
 * unix calls run on the caller's own thread, so the host EGL context behind the
 * app's HGLRC is current here; hand that to the runtime as
 * XrGraphicsBindingEGLMNDX instead. Proton defaults to GLX: WINE_USE_EGL=1 is
 * required.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The EGL subset used here; the host ships no EGL headers. */
typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLContext;
typedef unsigned int EGLenum;

#define XR_USE_PLATFORM_EGL
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>

#define LAYER_NAME "XR_APILAYER_LOCAL_wine_wgl"
#define LOG(...) fprintf(stderr, "[xr-wine-wgl] " __VA_ARGS__)

static PFN_xrGetInstanceProcAddr next_gipa;

static XrResult XRAPI_CALL layer_xrCreateSession(XrInstance instance, const XrSessionCreateInfo *info,
                                                 XrSession *session)
{
    const XrBaseInStructure *binding = info->next;
    PFN_xrCreateSession next_create;
    XrResult res;

    res = next_gipa(instance, "xrCreateSession", (PFN_xrVoidFunction *)&next_create);
    if (res != XR_SUCCESS) return res;

    if (!binding || binding->type != XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR)
        return next_create(instance, info, session);

    /* Same soname Wine loads, so this is Wine's own libEGL. */
    void *egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!egl) {
        LOG("cannot load libEGL.so.1: %s\n", dlerror());
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    }
    EGLDisplay (*get_display)(void) = (EGLDisplay (*)(void))dlsym(egl, "eglGetCurrentDisplay");
    EGLContext (*get_context)(void) = (EGLContext (*)(void))dlsym(egl, "eglGetCurrentContext");

    /* Wine creates its contexts with EGL_NO_CONFIG_KHR, hence the NULL config. */
    XrGraphicsBindingEGLMNDX egl_binding = {
        .type = XR_TYPE_GRAPHICS_BINDING_EGL_MNDX,
        .next = binding->next,
        .getProcAddress = (PFN_xrEglGetProcAddressMNDX)dlsym(egl, "eglGetProcAddress"),
        .display = get_display(),
        .config = NULL,
        .context = get_context(),
    };
    if (!egl_binding.context) {
        LOG("no EGL context is current on the xrCreateSession thread (is WINE_USE_EGL=1 set?)\n");
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    }

    XrSessionCreateInfo egl_info = *info;
    egl_info.next = &egl_binding;
    res = next_create(instance, &egl_info, session);
    LOG("xrCreateSession: WGL -> EGL display %p context %p: result %d\n", egl_binding.display,
        egl_binding.context, res);
    return res;
}

static XrResult XRAPI_CALL layer_xrGetInstanceProcAddr(XrInstance instance, const char *name,
                                                       PFN_xrVoidFunction *function)
{
    if (!strcmp(name, "xrCreateSession")) {
        *function = (PFN_xrVoidFunction)layer_xrCreateSession;
        return XR_SUCCESS;
    }
    return next_gipa(instance, name, function);
}

static XrResult XRAPI_CALL layer_xrCreateApiLayerInstance(const XrInstanceCreateInfo *info,
                                                          const XrApiLayerCreateInfo *layer_info,
                                                          XrInstance *instance)
{
    const XrApiLayerNextInfo *next = layer_info->nextInfo;
    XrApiLayerCreateInfo next_layer_info = *layer_info;
    XrInstanceCreateInfo egl_info = *info;
    const char **extensions;
    int has_gl = 0, has_egl = 0;
    uint32_t i;
    XrResult res;

    next_gipa = next->nextGetInstanceProcAddr;
    next_layer_info.nextInfo = next->next;

    for (i = 0; i < info->enabledExtensionCount; ++i) {
        has_gl |= !strcmp(info->enabledExtensionNames[i], XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
        has_egl |= !strcmp(info->enabledExtensionNames[i], XR_MNDX_EGL_ENABLE_EXTENSION_NAME);
    }
    if (!has_gl || has_egl) return next->nextCreateApiLayerInstance(info, &next_layer_info, instance);

    if (!(extensions = malloc((info->enabledExtensionCount + 1) * sizeof(*extensions))))
        return XR_ERROR_OUT_OF_MEMORY;
    memcpy(extensions, info->enabledExtensionNames, info->enabledExtensionCount * sizeof(*extensions));
    extensions[info->enabledExtensionCount] = XR_MNDX_EGL_ENABLE_EXTENSION_NAME;
    egl_info.enabledExtensionNames = extensions;
    egl_info.enabledExtensionCount = info->enabledExtensionCount + 1;

    res = next->nextCreateApiLayerInstance(&egl_info, &next_layer_info, instance);
    LOG("xrCreateInstance with " XR_MNDX_EGL_ENABLE_EXTENSION_NAME ": result %d\n", res);
    free(extensions);
    return res;
}

__attribute__((visibility("default"))) XrResult XRAPI_CALL xrNegotiateLoaderApiLayerInterface(
    const XrNegotiateLoaderInfo *loader_info, const char *layer_name, XrNegotiateApiLayerRequest *request)
{
    if (!loader_info || !request || (layer_name && strcmp(layer_name, LAYER_NAME)) ||
        loader_info->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        request->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST ||
        loader_info->minInterfaceVersion > XR_CURRENT_LOADER_API_LAYER_VERSION ||
        loader_info->maxInterfaceVersion < XR_CURRENT_LOADER_API_LAYER_VERSION)
        return XR_ERROR_INITIALIZATION_FAILED;

    request->layerInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    request->layerApiVersion = XR_CURRENT_API_VERSION;
    request->getInstanceProcAddr = layer_xrGetInstanceProcAddr;
    request->createApiLayerInstance = layer_xrCreateApiLayerInstance;
    return XR_SUCCESS;
}
