#pragma once

#include <vulkan/vulkan.hpp>

namespace kailux
{
    class CommandRecorder;
    class RenderTarget;
}

namespace kailux::render_transitions
{
    void for_main_pass(const RenderTarget &sceneView, const CommandRecorder &recorder);
    void for_simulation_pass(const RenderTarget &simulationView, const CommandRecorder &recorder);
    void for_gizmo_pass(const RenderTarget &sceneView, const CommandRecorder &recorder);
    void for_outline_pass(const RenderTarget &sceneView, const CommandRecorder &recorder, vk::Image swapchainImage);
    void for_picker_and_post_process(const RenderTarget &sceneView, const CommandRecorder &recorder);
    void for_present(const CommandRecorder &recorder, vk::Image swapchainImage);
    void for_blit(const RenderTarget &simulationView, const CommandRecorder &recorder, vk::Image swapchainImage, bool hasSource);
    void after_blit(const CommandRecorder &recorder, vk::Image swapchainImage, bool overlay);
}
