add_library(omg_rhi
    vulkan/context.cpp
    vulkan/device.cpp
    vulkan/swapchain.cpp
    vulkan/readback.cpp
    vulkan/scene_gpu.cpp
)
target_link_libraries(omg_rhi PRIVATE omg_options Vulkan::Vulkan SDL3::SDL3 glm::glm)
