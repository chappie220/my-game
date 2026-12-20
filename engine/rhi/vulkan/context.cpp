#include "context.hpp"
#include "scene_resources.hpp"

#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace omg::vk {
std::atomic_uint validationErrorCount{};

void check(VkResult result, const char* operation) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(operation) + " returned VkResult " + std::to_string(result));
    }
}

namespace {
VKAPI_ATTR VkBool32 VKAPI_CALL report(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                      VkDebugUtilsMessageTypeFlagsEXT,
                                      const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++validationErrorCount;
    std::cerr << "[Vulkan validation] " << data->pMessage << '\n';
    return VK_FALSE;
}

struct Candidate {
    VkPhysicalDevice adapter;
    uint32_t graphics, present, timeBits;
    int score;
};

std::optional<Candidate> inspect(VkPhysicalDevice adapter, VkSurfaceKHR surface) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(adapter, &props);
    std::clog << "[Vulkan] adapter " << props.deviceName << " API "
              << VK_API_VERSION_MAJOR(props.apiVersion) << '.' << VK_API_VERSION_MINOR(props.apiVersion)
              << '.' << VK_API_VERSION_PATCH(props.apiVersion) << '\n';
    const auto reject = [&](const char* reason) -> std::optional<Candidate> {
        std::clog << "[Vulkan] skipping " << props.deviceName << ": " << reason << '\n';
        return {};
    };
    if (props.apiVersion < VK_API_VERSION_1_3) return reject("Vulkan 1.3 required");
    const auto extensions = enumerate<VkExtensionProperties>(
        [&](auto* count, VkExtensionProperties* out) {
            return vkEnumerateDeviceExtensionProperties(adapter, nullptr, count, out);
        }, "enumerate device extensions");
    if (surface && std::ranges::none_of(extensions, [](const auto& e) {
            return std::string_view(e.extensionName) == VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        })) return reject("VK_KHR_swapchain unavailable");
    VkPhysicalDeviceVulkan13Features features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceFeatures2 features2{};
    features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features2.pNext = &features;
    vkGetPhysicalDeviceFeatures2(adapter, &features2);
    if (!features.dynamicRendering) return reject("dynamic rendering unavailable");
    if (!features.synchronization2) return reject("Synchronization2 unavailable");
    VkFormatProperties joints{};
    vkGetPhysicalDeviceFormatProperties(adapter, VK_FORMAT_R16G16B16A16_UINT, &joints);
    if (!(joints.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))
        return reject("unsigned 16-bit joint vertex input unavailable");
    VkFormatProperties hdr{};
    vkGetPhysicalDeviceFormatProperties(adapter, scene_detail::hdrFormat, &hdr);
    constexpr VkFormatFeatureFlags hdrFlags =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((hdr.optimalTilingFeatures & hdrFlags) != hdrFlags)
        return reject("RGBA32F attachment blending, sampling and mip blits required");
    VkFormatProperties depth{};
    vkGetPhysicalDeviceFormatProperties(adapter, VK_FORMAT_D32_SFLOAT, &depth);
    constexpr VkFormatFeatureFlags requiredDepth = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((depth.optimalTilingFeatures & requiredDepth) != requiredDepth) return reject("sampleable D32 depth unavailable");
    VkFormatProperties albedo{};
    vkGetPhysicalDeviceFormatProperties(adapter, VK_FORMAT_R8G8B8A8_UNORM, &albedo);
    constexpr VkFormatFeatureFlags requiredAlbedo = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((albedo.optimalTilingFeatures & requiredAlbedo) != requiredAlbedo) return reject("filterable RGBA8 transfer destination unavailable");
    vkGetPhysicalDeviceFormatProperties(adapter, VK_FORMAT_R8G8B8A8_SRGB, &albedo);
    if ((albedo.optimalTilingFeatures & requiredAlbedo) != requiredAlbedo) return reject("sRGB texture unavailable");
    if (surface) {
        VkSurfaceCapabilitiesKHR caps{};
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(adapter, surface, &caps), "surface caps");
        if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) return reject("surface cannot bind color attachments");
        const auto formats = enumerate<VkSurfaceFormatKHR>(
            [&](auto* count, VkSurfaceFormatKHR* out) {
                return vkGetPhysicalDeviceSurfaceFormatsKHR(adapter, surface, count, out);
            }, "surface formats");
        if (std::ranges::none_of(formats, [](auto f) {
                return (f.format == VK_FORMAT_R8G8B8A8_SRGB || f.format == VK_FORMAT_B8G8R8A8_SRGB ||
                        f.format == VK_FORMAT_UNDEFINED) && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            })) return reject("sRGB swapchain format unavailable");
    } else {
        constexpr VkFormatFeatureFlags target = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                                VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
        if ((albedo.optimalTilingFeatures & target) != target)
            return reject("readable offscreen sRGB color attachment unavailable");
    }
    uint32_t count{};
    vkGetPhysicalDeviceQueueFamilyProperties(adapter, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(adapter, &count, families.data());
    std::optional<uint32_t> graphics, present;
    for (uint32_t i = 0; i < count; ++i) {
        const bool draws = families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT;
        if (!surface) {
            if (draws) { graphics = present = i; break; }
            continue;
        }
        VkBool32 supported{};
        check(vkGetPhysicalDeviceSurfaceSupportKHR(adapter, i, surface, &supported), "queue present support");
        if (draws && supported) { graphics = present = i; break; }
        if (draws && !graphics) graphics = i;
        if (supported && !present) present = i;
    }
    if (!graphics || !present) return reject("required graphics or presentation queue unavailable");
    int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 100 :
                props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 50 : 1;
    return Candidate{adapter, *graphics, *present, families[*graphics].timestampValidBits, score};
}
}

void Context::initialize(SDL_Window* target, bool validation, bool windowSurface) {
    window = target;
    uint32_t version{};
    check(vkEnumerateInstanceVersion(&version), "instance version");
    if (version < VK_API_VERSION_1_3) throw std::runtime_error("Vulkan 1.3 loader required");
    std::vector<const char*> extensions;
    if (windowSurface) {
        uint32_t count{};
        auto names = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!names) throw std::runtime_error(SDL_GetError());
        extensions.assign(names, names + count);
    }
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pEngineName = "Oh My Game";
    app.pApplicationName = "OMG Runtime";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    const char* layer = "VK_LAYER_KHRONOS_validation";
    VkDebugUtilsMessengerCreateInfoEXT debugInfo{};
    debugInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    VkValidationFeaturesEXT validationConfig{};
    const VkValidationFeatureEnableEXT sync = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    if (validation) {
        const auto layers = enumerate<VkLayerProperties>(vkEnumerateInstanceLayerProperties, "instance layers");
        if (std::ranges::none_of(layers, [&](const auto& entry) {
            return std::string_view(entry.layerName) == layer;
        })) throw std::runtime_error("Requested VK_LAYER_KHRONOS_validation is unavailable");
        info.enabledLayerCount = 1;
        info.ppEnabledLayerNames = &layer;
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        debugInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        debugInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        debugInfo.pfnUserCallback = report;
        const auto layerExtensions = enumerate<VkExtensionProperties>([&](auto* n, VkExtensionProperties* out) {
            return vkEnumerateInstanceExtensionProperties(layer, n, out);
        }, "validation layer extensions");
        if (std::ranges::none_of(layerExtensions, [](const auto& ext) {
            return std::string_view(ext.extensionName) == VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME;
        })) throw std::runtime_error("Validation layer lacks synchronization validation support");
        extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        validationConfig.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
        validationConfig.enabledValidationFeatureCount = 1;
        validationConfig.pEnabledValidationFeatures = &sync;
        validationConfig.pNext = &debugInfo;
        info.pNext = &validationConfig;
        std::clog << "[Vulkan] core and synchronization validation requested\n";
    }
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    check(vkCreateInstance(&info, nullptr, &instance), "create Vulkan 1.3 instance");
    if (validation) {
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
        if (!create) throw std::runtime_error("VK_EXT_debug_utils entry point unavailable");
        check(create(instance, &debugInfo, nullptr, &debug), "create debug messenger");
    }
    if (windowSurface && !SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface))
        throw std::runtime_error(SDL_GetError());
    const auto adapters = enumerate<VkPhysicalDevice>([&](auto* n, VkPhysicalDevice* out) {
        return vkEnumeratePhysicalDevices(instance, n, out);
    }, "physical devices");
    std::optional<Candidate> best;
    for (auto adapter : adapters) {
        auto candidate = inspect(adapter, surface);
        if (candidate && (!best || best->score < candidate->score)) best = candidate;
    }
    if (!best) throw std::runtime_error("No suitable Vulkan 1.3 device with dynamic rendering, sampled D32, graphics and sRGB output");
    physical = best->adapter;
    graphicsFamily = best->graphics;
    presentFamily = best->present;
    timestampBits = best->timeBits;
    vkGetPhysicalDeviceProperties(physical, &properties);
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queues[2]{};
    queues[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queues[0].queueFamilyIndex = graphicsFamily;
    queues[0].queueCount = 1;
    queues[0].pQueuePriorities = &priority;
    queues[1] = queues[0];
    queues[1].queueFamilyIndex = presentFamily;
    VkPhysicalDeviceVulkan13Features features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features.dynamicRendering = VK_TRUE;
    features.synchronization2 = VK_TRUE;
    VkPhysicalDeviceVulkan12Features optional{};
    optional.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceFeatures2 support{};
    support.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    support.pNext = &optional;
    vkGetPhysicalDeviceFeatures2(physical, &support);
    std::clog << "[Vulkan] supported multiDrawIndirect=" << support.features.multiDrawIndirect
              << " indirectCount=" << optional.drawIndirectCount
              << " runtimeArray=" << optional.runtimeDescriptorArray
              << " partiallyBound=" << optional.descriptorBindingPartiallyBound
              << " sampledNonUniform=" << optional.shaderSampledImageArrayNonUniformIndexing
              << " updateAfterBind=" << optional.descriptorBindingSampledImageUpdateAfterBind << '\n';
    const char* required = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo request{};
    request.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    VkPhysicalDeviceFeatures enabled{};
    enabled.samplerAnisotropy = support.features.samplerAnisotropy;
    if (enabled.samplerAnisotropy)
        textureAnisotropy = std::min(8.f, properties.limits.maxSamplerAnisotropy);
    request.pEnabledFeatures = &enabled;
    request.pNext = &features;
    request.queueCreateInfoCount = graphicsFamily == presentFamily ? 1u : 2u;
    request.pQueueCreateInfos = queues;
    if (surface) {
        request.enabledExtensionCount = 1;
        request.ppEnabledExtensionNames = &required;
    }
    check(vkCreateDevice(physical, &request, nullptr, &device), "create device");
    vkGetDeviceQueue(device, graphicsFamily, 0, &graphics);
    if (surface) vkGetDeviceQueue(device, presentFamily, 0, &present);
    std::clog << "[Vulkan] selected " << properties.deviceName << ", queue families " << graphicsFamily
              << '/' << presentFamily << ", timestamp bits " << timestampBits << '\n';
}

Context::~Context() {
    if (device) vkDestroyDevice(device, nullptr);
    if (surface) SDL_Vulkan_DestroySurface(instance, surface, nullptr);
    if (debug) {
        auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
        destroy(instance, debug, nullptr);
    }
    if (instance) vkDestroyInstance(instance, nullptr);
}
}
