#pragma once
#include "../Context.h"
#include "../Core.h"

namespace kailux
{
    class CommandRecorder;

    class ShadowMap
    {
    public:
        KAILUX_DECLARE_NON_COPYABLE_MOVABLE(ShadowMap)

        static ShadowMap create(
            const Context &context,
            uint32_t resolution,
            uint32_t layerCount,
            vk::Format format,
            bool createCube);

        vk::Image     GetImage() const;
        vk::ImageView GetArrayView() const;
        vk::ImageView GetLayerView(uint32_t layer) const;

        vk::ImageView GetCubeView(uint32_t cube) const;
        uint32_t      GetCubeCount() const;

        vk::Sampler   GetSampler() const;

        uint32_t      GetResolution() const;
        uint32_t      GetLayerCount() const;
        vk::Extent2D  GetExtent() const;

        void TransitionForRendering(const CommandRecorder &recorder);
        void TransitionForSampling(const CommandRecorder &recorder);

    private:
        void CreateImage(const Context &context, uint32_t resolution, uint32_t layerCount, vk::Format format, bool createCube);
        void CreateViews(const Context &context, uint32_t layerCount, vk::Format format, bool createCube);
        void CreateSampler(const Context &context);

        vk::raii::Image                  mImage{nullptr};
        vk::raii::DeviceMemory           mMemory{nullptr};
        vk::raii::ImageView              mArrayView{nullptr};
        std::vector<vk::raii::ImageView> mLayerViews;
        std::vector<vk::raii::ImageView> mCubeViews;
        vk::raii::Sampler                mSampler{nullptr};

        uint32_t mResolution{};
        uint32_t mLayerCount{};
        vk::ImageLayout mLayout{vk::ImageLayout::eUndefined};
    };
}
