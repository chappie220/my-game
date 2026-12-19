if(OMG_RHI STREQUAL "DX12")
  add_library(omg_rhi dx12/device.cpp dx12/pipeline.cpp dx12/scene.cpp)
  find_package(PNG 1.6 REQUIRED)
  target_link_libraries(omg_rhi PRIVATE d3d12 dxgi PNG::PNG)
else()
  add_library(omg_rhi
      vulkan/context.cpp
      vulkan/device.cpp
      vulkan/swapchain.cpp
      vulkan/readback.cpp
      vulkan/scene_gpu.cpp
  )
  target_link_libraries(omg_rhi PRIVATE Vulkan::Vulkan)
endif()
target_link_libraries(omg_rhi PRIVATE omg_options SDL3::SDL3 glm::glm)
