#include "Texture.h"
#include <utility>

namespace kailux
{
    Texture::Texture() = default;
    Texture::Texture(Texture &&other) noexcept = default;

    Texture &Texture::operator=(Texture &&other) noexcept
    {
        if (this != &other)
        {
            mSampler = std::move(other.mSampler);
            mImageView = std::move(other.mImageView);
            mImage = std::move(other.mImage);
            mMemory = std::move(other.mMemory);
            mAllocation = std::move(other.mAllocation);
        }
        return *this;
    }

    Texture::Texture(vk::raii::Image &&image,
                     vk::raii::DeviceMemory &&memory,
                     vk::raii::ImageView &&view,
                     vk::raii::Sampler &&sampler)
        : mMemory(std::move(memory)), mImage(std::move(image)), mImageView(std::move(view)), mSampler(std::move(sampler))
    {
    }

    Texture::Texture(vk::raii::Image &&image,
                     Scoped<TextureMemoryPool::Allocation> allocation,
                     vk::raii::ImageView &&view,
                     vk::raii::Sampler &&sampler)
        : mAllocation(std::move(allocation)), mImage(std::move(image)), mImageView(std::move(view)), mSampler(std::move(sampler))
    {
    }

    vk::Image Texture::GetImage() const
    {
        return *mImage;
    }

    vk::ImageView Texture::GetImageView() const
    {
        return *mImageView;
    }

    vk::Sampler Texture::GetSampler() const
    {
        return *mSampler;
    }
}
