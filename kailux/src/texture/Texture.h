#pragma once

#include "TextureMemoryPool.h"

namespace kailux
{
    class Texture
    {
    public:
        KAILUX_DECLARE_NON_COPYABLE_MOVABLE(Texture)
        Texture(
            vk::raii::Image &&image,
            vk::raii::DeviceMemory&& memory,
            vk::raii::ImageView &&view,
            vk::raii::Sampler &&sampler
        );
        Texture(
            vk::raii::Image &&image,
            Scoped<TextureMemoryPool::Allocation> allocation,
            vk::raii::ImageView &&view,
            vk::raii::Sampler &&sampler
        );

        vk::Image      GetImage() const;
        vk::ImageView  GetImageView() const;
        vk::Sampler    GetSampler() const;

    private:
        Scoped<TextureMemoryPool::Allocation> mAllocation;
        vk::raii::DeviceMemory                mMemory{nullptr};
        vk::raii::Image                       mImage{nullptr};
        vk::raii::ImageView                   mImageView{nullptr};
        vk::raii::Sampler                     mSampler{nullptr};
    };
}
