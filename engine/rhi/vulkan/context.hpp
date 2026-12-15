#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

#include <atomic>
#include <vector>

namespace omg::vk {
void check(VkResult result, const char* operation);
extern std::atomic_uint validationErrorCount;

template<class T, class Query>
std::vector<T> enumerate(Query query, const char* operation) {
    for (;;) {
        uint32_t count{};
        check(query(&count, nullptr), operation);
        std::vector<T> values(count);
        if (!count) return values;
        const auto result = query(&count, values.data());
        if (result == VK_INCOMPLETE) continue;
        check(result, operation);
        values.resize(count);
        return values;
    }
}

struct Context {
    VkInstance instance{};
    VkDebugUtilsMessengerEXT debug{};
    SDL_Window* window{};
    VkSurfaceKHR surface{};
    VkPhysicalDevice physical{};
    VkPhysicalDeviceProperties properties{};
    uint32_t graphicsFamily{}, presentFamily{}, timestampBits{};
    float textureAnisotropy{};
    VkDevice device{};
    VkQueue graphics{}, present{};

    Context() = default;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    ~Context();
    void initialize(SDL_Window* target, bool validation, bool windowSurface);
};
}
