#include "TextureAllocator.h"

#include "Context.h"
#include "buffer/BufferAllocator.h"
#include "command/OneTimeCommand.h"

namespace kailux::texture_allocator
{
    Texture create_from_image_data(const Context &context, const image_loader::ImageData &data)
    {
       auto texture = details::alloc(
            context,
            data.width,
            data.height,
            data.mipLevels,
            vk::Format::eR8G8B8A8Unorm,
            vk::ImageUsageFlagBits::eSampled |
            vk::ImageUsageFlagBits::eTransferSrc |
            vk::ImageUsageFlagBits::eTransferDst,
            vk::ImageAspectFlagBits::eColor
        );
        details::upload_with_mipmaps(context, texture, data);

        return texture;
    }

    std::optional<Texture> create_from_image_data(const Context &context, TextureMemoryPool &pool,
        const image_loader::ImageData &data)
    {
        auto texture{
            details::alloc_pooled(
                context,
                pool,
                data.width,
                data.height,
                data.mipLevels,
                vk::Format::eR8G8B8A8Unorm,
                vk::ImageUsageFlagBits::eSampled |
                vk::ImageUsageFlagBits::eTransferSrc |
                vk::ImageUsageFlagBits::eTransferDst,
                vk::ImageAspectFlagBits::eColor
            )
        };
        if (!texture)
            return std::nullopt;

        details::upload_with_mipmaps(context, *texture, data);

        return texture;
    }

    std::optional<AsyncTextureResult> create_from_image_data_async(const Context &context,
                                                                   TextureMemoryPool &pool,
                                                                   const image_loader::ImageData &data)
    {
        auto texture = details::alloc_pooled(
            context,
            pool,
            data.width,
            data.height,
            data.mipLevels,
            vk::Format::eR8G8B8A8Unorm,
            vk::ImageUsageFlagBits::eSampled |
            vk::ImageUsageFlagBits::eTransferSrc |
            vk::ImageUsageFlagBits::eTransferDst,
            vk::ImageAspectFlagBits::eColor
        );
        if (!texture)
            return std::nullopt;

        vk::DeviceSize imageSize = data.pixels.size() * sizeof(image_loader::ImageData::Pixel);
        auto stagingBuffer = buffer_allocator::alloc_staging(context, imageSize);
        stagingBuffer.Upload(data.pixels.data(), imageSize);

        return AsyncTextureResult{
            std::move(*texture),
            std::move(stagingBuffer),
            data.width,
            data.height,
            data.mipLevels
        };
    }

    Texture create_cubemap(
        const Context &context,
        const std::array<image_loader::ImageData, 6> &faces
    )
    {
        uint32_t width = faces[0].width;
        uint32_t height = faces[0].height;
        uint32_t mipLevels = faces[0].mipLevels;
        vk::DeviceSize layerSize = faces[0].pixels.size() * sizeof(image_loader::ImageData::Pixel);
        vk::DeviceSize totalSize = layerSize * 6;

        auto stagingBuffer = buffer_allocator::alloc_staging(context, totalSize);

        for (uint32_t i = 0; i < 6; ++i)
            stagingBuffer.Upload(faces[i].pixels.data(), layerSize, i * layerSize);

        vk::ImageCreateInfo imageInfo{};
        imageInfo.imageType = vk::ImageType::e2D;
        imageInfo.format = vk::Format::eR8G8B8A8Unorm;
        imageInfo.extent = vk::Extent3D(width, height, 1);
        imageInfo.mipLevels = mipLevels;
        imageInfo.arrayLayers = 6;
        imageInfo.flags = vk::ImageCreateFlagBits::eCubeCompatible;
        imageInfo.usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst
                          | vk::ImageUsageFlagBits::eTransferSrc;
        imageInfo.tiling = vk::ImageTiling::eOptimal;
        imageInfo.sharingMode = vk::SharingMode::eExclusive;
        imageInfo.initialLayout = vk::ImageLayout::eUndefined;

        vk::raii::Image image(context.GetRAIIDevice(), imageInfo);

        auto memRequirements = image.getMemoryRequirements();
        vk::MemoryAllocateInfo allocInfo{
            memRequirements.size,
            context.FindMemoryType(memRequirements.memoryTypeBits, vk::MemoryPropertyFlagBits::eDeviceLocal)
        };
        vk::raii::DeviceMemory memory(context.GetRAIIDevice(), allocInfo);
        image.bindMemory(*memory, 0);

        auto otc = OneTimeCommand::create(context);
        details::transition_layout(
            otc.GetCommandBuffer(),
            *image,
            mipLevels,
            6,
            vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal
        );

        vk::BufferImageCopy region{};
        region.bufferOffset = 0;
        region.imageSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
        region.imageSubresource.mipLevel = 0;
        region.imageSubresource.baseArrayLayer = 0;
        region.imageSubresource.layerCount = 6;
        region.imageExtent = imageInfo.extent;

        otc.GetCommandBuffer().copyBufferToImage(stagingBuffer.GetBuffer(), *image,
                                                 vk::ImageLayout::eTransferDstOptimal, region);

        for (uint32_t face = 0; face < 6; ++face)
            details::generate_mipmaps_cubemap(otc.GetCommandBuffer(), *image, width, height, mipLevels, face);

        otc.Submit(context);

        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.image = *image;
        viewInfo.viewType = vk::ImageViewType::eCube;
        viewInfo.format = imageInfo.format;
        viewInfo.subresourceRange.aspectMask = vk::ImageAspectFlagBits::eColor;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = mipLevels;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 6;

        vk::raii::ImageView imageView(context.GetRAIIDevice(), viewInfo);

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.magFilter = vk::Filter::eLinear;
        samplerInfo.minFilter = vk::Filter::eLinear;
        samplerInfo.addressModeU = vk::SamplerAddressMode::eClampToEdge;
        samplerInfo.addressModeV = vk::SamplerAddressMode::eClampToEdge;
        samplerInfo.addressModeW = vk::SamplerAddressMode::eClampToEdge;
        samplerInfo.mipmapMode = vk::SamplerMipmapMode::eLinear;
        samplerInfo.minLod = 0.f;
        samplerInfo.maxLod = static_cast<float>(mipLevels);

        vk::raii::Sampler sampler(context.GetRAIIDevice(), samplerInfo);
        assert(viewInfo.viewType == vk::ImageViewType::eCube);

        return {
            std::move(image),
            std::move(memory),
            std::move(imageView),
            std::move(sampler)
        };
    }

    Texture create_empty(
        const Context &context,
        uint32_t width,
        uint32_t height,
        vk::Format format,
        vk::ImageUsageFlags usage,
        vk::ImageAspectFlags aspect,
        vk::SampleCountFlagBits samples
    )
    {
        return details::alloc(context, width, height, 1, format, usage, aspect, samples);
    }

    Texture create_cubemap_with_mips(const Context &context,
                                                       std::span<const std::array<image_loader::ImageData, 6>> mips)
    {
        auto mipLevels = static_cast<uint32_t>(mips.size());
        auto width = mips[0][0].width;
        auto height = mips[0][0].height;

        vk::DeviceSize totalSize = 0;
        std::vector<vk::DeviceSize> offsets;
        offsets.reserve(mipLevels * 6);

        for (const auto &mipFaces: mips)
            for (const auto &face: mipFaces)
            {
                offsets.push_back(totalSize);
                totalSize += face.pixels.size() * sizeof(image_loader::ImageData::Pixel);
            }

        auto stagingBuffer = buffer_allocator::alloc_staging(context, totalSize);

        for (uint32_t mip = 0; mip < mipLevels; mip++)
            for (uint32_t face = 0; face < 6; face++)
            {
                const auto &faceData = mips[mip][face];
                vk::DeviceSize faceSize = faceData.pixels.size() * sizeof(image_loader::ImageData::Pixel);
                stagingBuffer.Upload(faceData.pixels.data(), faceSize, offsets[mip * 6 + face]);
            }

        vk::ImageCreateInfo imageInfo{};
        imageInfo.imageType = vk::ImageType::e2D;
        imageInfo.format = vk::Format::eR8G8B8A8Unorm;
        imageInfo.extent = vk::Extent3D(width, height, 1);
        imageInfo.mipLevels = mipLevels;
        imageInfo.arrayLayers = 6;
        imageInfo.flags = vk::ImageCreateFlagBits::eCubeCompatible;
        imageInfo.usage = vk::ImageUsageFlagBits::eSampled
                          | vk::ImageUsageFlagBits::eTransferDst;
        imageInfo.tiling = vk::ImageTiling::eOptimal;
        imageInfo.sharingMode = vk::SharingMode::eExclusive;
        imageInfo.initialLayout = vk::ImageLayout::eUndefined;

        vk::raii::Image image(context.GetRAIIDevice(), imageInfo);

        auto memRequirements = image.getMemoryRequirements();
        vk::MemoryAllocateInfo allocInfo{
            memRequirements.size,
            context.FindMemoryType(memRequirements.memoryTypeBits, vk::MemoryPropertyFlagBits::eDeviceLocal)
        };
        vk::raii::DeviceMemory memory(context.GetRAIIDevice(), allocInfo);
        image.bindMemory(*memory, 0);

        auto otc = OneTimeCommand::create(context);

        details::transition_layout(
            otc.GetCommandBuffer(),
            *image,
            mipLevels,
            6,
            vk::ImageLayout::eUndefined,
            vk::ImageLayout::eTransferDstOptimal
        );

        std::vector<vk::BufferImageCopy> regions;
        regions.reserve(mipLevels * 6);

        uint32_t mipWidth = width;
        uint32_t mipHeight = height;
        for (uint32_t mip = 0; mip < mipLevels; mip++)
        {
            for (uint32_t face = 0; face < 6; face++)
            {
                vk::BufferImageCopy region{};
                region.bufferOffset = offsets[mip * 6 + face];
                region.bufferRowLength = 0;
                region.bufferImageHeight = 0;
                region.imageSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
                region.imageSubresource.mipLevel = mip;
                region.imageSubresource.baseArrayLayer = face;
                region.imageSubresource.layerCount = 1;
                region.imageOffset = vk::Offset3D(0, 0, 0);
                region.imageExtent = vk::Extent3D(mipWidth, mipHeight, 1);
                regions.push_back(region);
            }

            if (mipWidth > 1)
                mipWidth /= 2;
            if (mipHeight > 1)
                mipHeight /= 2;
        }

        otc.GetCommandBuffer().copyBufferToImage(
            stagingBuffer.GetBuffer(),
            *image,
            vk::ImageLayout::eTransferDstOptimal,
            regions
        );

        details::transition_layout(
            otc.GetCommandBuffer(),
            *image,
            mipLevels,
            6,
            vk::ImageLayout::eTransferDstOptimal,
            vk::ImageLayout::eShaderReadOnlyOptimal
        );

        otc.Submit(context);


        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.image = *image;
        viewInfo.viewType = vk::ImageViewType::eCube;
        viewInfo.format = imageInfo.format;
        viewInfo.subresourceRange.aspectMask = vk::ImageAspectFlagBits::eColor;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = mipLevels;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 6;

        vk::raii::ImageView imageView(context.GetRAIIDevice(), viewInfo);

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.magFilter = vk::Filter::eLinear;
        samplerInfo.minFilter = vk::Filter::eLinear;
        samplerInfo.addressModeU = vk::SamplerAddressMode::eClampToEdge;
        samplerInfo.addressModeV = vk::SamplerAddressMode::eClampToEdge;
        samplerInfo.addressModeW = vk::SamplerAddressMode::eClampToEdge;
        samplerInfo.mipmapMode = vk::SamplerMipmapMode::eLinear;
        samplerInfo.minLod = 0.f;
        samplerInfo.maxLod = static_cast<float>(mipLevels - 1);

        vk::raii::Sampler sampler(context.GetRAIIDevice(), samplerInfo);

        return {
            std::move(image),
            std::move(memory),
            std::move(imageView),
            std::move(sampler)
        };
    }

    void record_texture_copy(vk::CommandBuffer cmd, vk::Image image, vk::Buffer staging,
                                               uint32_t width, uint32_t height, uint32_t mipLevels)
    {
        details::transition_layout(
            cmd,
            image,
            mipLevels,
            1,
            vk::ImageLayout::eUndefined,
            vk::ImageLayout::eTransferDstOptimal
        );

        vk::BufferImageCopy region{};
        region.imageSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
        region.imageSubresource.mipLevel = 0;
        region.imageSubresource.layerCount = 1;
        region.imageExtent = vk::Extent3D(width, height, 1);

        cmd.copyBufferToImage(
            staging,
            image,
            vk::ImageLayout::eTransferDstOptimal,
            region
        );
    }

    void record_texture_mipmaps(vk::CommandBuffer cmd, vk::Image image, uint32_t width,
                                                  uint32_t height, uint32_t mipLevels)
    {
        details::generate_mipmaps(cmd, image, width, height, mipLevels);
    }

    vk::raii::Image details::create_image(const Context &context, uint32_t width, uint32_t height, uint32_t mipLevels,
        vk::Format format, vk::ImageUsageFlags usage, vk::SampleCountFlagBits samples)
    {
        vk::ImageCreateInfo imageInfo{};
        imageInfo.imageType = vk::ImageType::e2D;
        imageInfo.format = format;
        imageInfo.extent = vk::Extent3D(width, height, 1);
        imageInfo.mipLevels = mipLevels;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = samples;
        imageInfo.tiling = vk::ImageTiling::eOptimal;
        imageInfo.usage = usage;
        imageInfo.sharingMode = vk::SharingMode::eExclusive;
        imageInfo.initialLayout = vk::ImageLayout::eUndefined;

        return {context.GetRAIIDevice(), imageInfo};
    }

    vk::raii::ImageView details::create_view(const Context &context, vk::Image image, uint32_t mipLevels,
        vk::Format format, vk::ImageAspectFlags aspect)
    {
        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.image = image;
        viewInfo.viewType = vk::ImageViewType::e2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = aspect;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = mipLevels;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        return {context.GetRAIIDevice(), viewInfo};
    }

    vk::raii::Sampler details::create_sampler(const Context &context, uint32_t mipLevels)
    {
        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.magFilter = vk::Filter::eLinear;
        samplerInfo.minFilter = vk::Filter::eLinear;
        samplerInfo.addressModeU = vk::SamplerAddressMode::eRepeat;
        samplerInfo.addressModeV = vk::SamplerAddressMode::eRepeat;
        samplerInfo.addressModeW = vk::SamplerAddressMode::eRepeat;
        samplerInfo.borderColor = vk::BorderColor::eIntOpaqueBlack;
        samplerInfo.unnormalizedCoordinates = vk::False;
        samplerInfo.compareEnable = vk::False;
        samplerInfo.compareOp = vk::CompareOp::eAlways;
        samplerInfo.mipmapMode = vk::SamplerMipmapMode::eLinear;
        samplerInfo.mipLodBias = 0.f;
        samplerInfo.minLod = 0.f;
        samplerInfo.maxLod = static_cast<float>(mipLevels);

        return {context.GetRAIIDevice(), samplerInfo};
    }

    namespace details
    {
        Texture alloc(
            const Context &context,
            uint32_t width,
            uint32_t height,
            uint32_t mipLevels,
            vk::Format format,
            vk::ImageUsageFlags usage,
            vk::ImageAspectFlags aspect,
            vk::SampleCountFlagBits samples
        )
        {
            auto image{
                create_image(
                    context,
                    width,
                    height,
                    mipLevels,
                    format,
                    usage,
                    samples
                )
            };

            const auto memRequirements{image.getMemoryRequirements()};
            vk::MemoryAllocateInfo allocInfo{};
            allocInfo.allocationSize = memRequirements.size;
            allocInfo.memoryTypeIndex = context.FindMemoryType(
                memRequirements.memoryTypeBits,
                vk::MemoryPropertyFlagBits::eDeviceLocal
            );

            vk::raii::DeviceMemory memory{context.GetRAIIDevice(), allocInfo};
            image.bindMemory(*memory, 0);

            auto imageView{create_view(context, *image, mipLevels, format, aspect)};
            auto sampler{create_sampler(context, mipLevels)};

            return {
                std::move(image),
                std::move(memory),
                std::move(imageView),
                std::move(sampler)
            };
        }

        std::optional<Texture> alloc_pooled(const Context &context, TextureMemoryPool &pool, uint32_t width,
            uint32_t height, uint32_t mipLevels, vk::Format format, vk::ImageUsageFlags usage,
            vk::ImageAspectFlags aspect)
        {
            Scoped<TextureMemoryPool::Allocation> allocation;
            auto image{create_image(context, width, height, mipLevels, format, usage, vk::SampleCountFlagBits::e1)};
            allocation = pool.Alloc(context, image.getMemoryRequirements());
            if (!allocation)
                return std::nullopt;

            image.bindMemory(allocation->GetMemory(), allocation->GetOffset());

            auto imageView = create_view(context, *image, mipLevels, format, aspect);
            auto sampler = create_sampler(context, mipLevels);

            return Texture{
                std::move(image),
                std::move(allocation),
                std::move(imageView),
                std::move(sampler)
            };
        }

        void upload_with_mipmaps(const Context &context, const Texture &texture, const image_loader::ImageData &data)
        {
            const vk::DeviceSize imageSize{data.pixels.size() * sizeof(image_loader::ImageData::Pixel)};
            const auto stagingBuffer{buffer_allocator::alloc_staging(context, imageSize)};
            stagingBuffer.Upload(data.pixels.data(), imageSize);

            const auto otc{OneTimeCommand::create(context)};
            record_texture_copy(
                otc.GetCommandBuffer(),
                texture.GetImage(),
                stagingBuffer.GetBuffer(),
                data.width,
                data.height,
                data.mipLevels
            );
            generate_mipmaps(
                otc.GetCommandBuffer(),
                texture.GetImage(),
                data.width,
                data.height,
                data.mipLevels
            );
            otc.Submit(context);
        }

        void transition_layout(
            vk::CommandBuffer cmd,
            vk::Image image,
            uint32_t mipLevels,
            uint32_t layerCount,
            vk::ImageLayout oldLayout, vk::ImageLayout newLayout
        )
        {
            vk::ImageMemoryBarrier barrier{};
            barrier.oldLayout = oldLayout;
            barrier.newLayout = newLayout;
            barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
            barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
            barrier.image = image;
            barrier.subresourceRange.aspectMask = vk::ImageAspectFlagBits::eColor;
            barrier.subresourceRange.baseMipLevel = 0;
            barrier.subresourceRange.levelCount = mipLevels;
            barrier.subresourceRange.baseArrayLayer = 0;
            barrier.subresourceRange.layerCount = layerCount;

            vk::PipelineStageFlags sourceStage;
            vk::PipelineStageFlags destinationStage;

            if (oldLayout == vk::ImageLayout::eUndefined &&
                newLayout == vk::ImageLayout::eTransferDstOptimal)
            {
                barrier.srcAccessMask = vk::AccessFlagBits::eNone;
                barrier.dstAccessMask = vk::AccessFlagBits::eTransferWrite;
                sourceStage = vk::PipelineStageFlagBits::eTopOfPipe;
                destinationStage = vk::PipelineStageFlagBits::eTransfer;
            } else if (oldLayout == vk::ImageLayout::eTransferDstOptimal &&
                       newLayout == vk::ImageLayout::eShaderReadOnlyOptimal)
            {
                barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
                barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;
                sourceStage = vk::PipelineStageFlagBits::eTransfer;
                destinationStage = vk::PipelineStageFlagBits::eFragmentShader;
            } else
                throw std::runtime_error("Unsupported layout transition");

            cmd.pipelineBarrier(
                sourceStage,
                destinationStage,
                {},
                nullptr,
                nullptr,
                barrier
            );
        }

        void generate_mipmaps(
            vk::CommandBuffer cmd,
            vk::Image image,
            uint32_t width,
            uint32_t height,
            uint32_t mipLevels
        )
        {
            vk::ImageMemoryBarrier barrier{};
            barrier.image = image;
            barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
            barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
            barrier.subresourceRange.aspectMask = vk::ImageAspectFlagBits::eColor;
            barrier.subresourceRange.baseArrayLayer = 0;
            barrier.subresourceRange.layerCount = 1;
            barrier.subresourceRange.levelCount = 1;

            auto mipWidth = static_cast<int32_t>(width);
            auto mipHeight = static_cast<int32_t>(height);

            for (uint32_t i = 1; i < mipLevels; i++)
            {
                barrier.subresourceRange.baseMipLevel = i - 1;
                barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
                barrier.newLayout = vk::ImageLayout::eTransferSrcOptimal;
                barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
                barrier.dstAccessMask = vk::AccessFlagBits::eTransferRead;

                cmd.pipelineBarrier(
                    vk::PipelineStageFlagBits::eTransfer,
                    vk::PipelineStageFlagBits::eTransfer,
                    {},
                    nullptr,
                    nullptr,
                    barrier
                );

                vk::ImageBlit blit{};
                blit.srcOffsets[0] = vk::Offset3D(0, 0, 0);
                blit.srcOffsets[1] = vk::Offset3D(mipWidth, mipHeight, 1);
                blit.srcSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
                blit.srcSubresource.mipLevel = i - 1;
                blit.srcSubresource.baseArrayLayer = 0;
                blit.srcSubresource.layerCount = 1;

                blit.dstOffsets[0] = vk::Offset3D(0, 0, 0);
                blit.dstOffsets[1] = vk::Offset3D(mipWidth > 1 ? mipWidth / 2 : 1, mipHeight > 1 ? mipHeight / 2 : 1, 1);
                blit.dstSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
                blit.dstSubresource.mipLevel = i;
                blit.dstSubresource.baseArrayLayer = 0;
                blit.dstSubresource.layerCount = 1;

                cmd.blitImage(
                    image,
                    vk::ImageLayout::eTransferSrcOptimal,
                    image,
                    vk::ImageLayout::eTransferDstOptimal,
                    blit,
                    vk::Filter::eLinear
                );

                barrier.oldLayout = vk::ImageLayout::eTransferSrcOptimal;
                barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
                barrier.srcAccessMask = vk::AccessFlagBits::eTransferRead;
                barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;

                cmd.pipelineBarrier(
                    vk::PipelineStageFlagBits::eTransfer,
                    vk::PipelineStageFlagBits::eFragmentShader,
                    {},
                    nullptr,
                    nullptr,
                    barrier
                );

                if (mipWidth > 1)
                    mipWidth /= 2;
                if (mipHeight > 1)
                    mipHeight /= 2;
            }

            barrier.subresourceRange.baseMipLevel = mipLevels - 1;
            barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
            barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
            barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;

            cmd.pipelineBarrier(
                vk::PipelineStageFlagBits::eTransfer,
                vk::PipelineStageFlagBits::eFragmentShader,
                {},
                nullptr,
                nullptr,
                barrier
            );
        }

        void generate_mipmaps_cubemap(
            vk::CommandBuffer cmd,
            vk::Image image,
            uint32_t width,
            uint32_t height,
            uint32_t mipLevels,
            uint32_t face
        )
        {
            vk::ImageMemoryBarrier barrier{};
            barrier.image = image;
            barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
            barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
            barrier.subresourceRange.aspectMask = vk::ImageAspectFlagBits::eColor;
            barrier.subresourceRange.baseArrayLayer = face;
            barrier.subresourceRange.layerCount = 1;
            barrier.subresourceRange.levelCount = 1;

            auto mipWidth = static_cast<int32_t>(width);
            auto mipHeight = static_cast<int32_t>(height);

            for (uint32_t i = 1; i < mipLevels; i++)
            {
                barrier.subresourceRange.baseMipLevel = i - 1;
                barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
                barrier.newLayout = vk::ImageLayout::eTransferSrcOptimal;
                barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
                barrier.dstAccessMask = vk::AccessFlagBits::eTransferRead;
                cmd.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer,
                                    {}, nullptr, nullptr, barrier);

                vk::ImageBlit blit{};
                blit.srcOffsets[0] = vk::Offset3D(0, 0, 0);
                blit.srcOffsets[1] = vk::Offset3D(mipWidth, mipHeight, 1);
                blit.srcSubresource = {vk::ImageAspectFlagBits::eColor, i - 1, face, 1};
                blit.dstOffsets[0] = vk::Offset3D(0, 0, 0);
                blit.dstOffsets[1] = vk::Offset3D(mipWidth > 1 ? mipWidth / 2 : 1, mipHeight > 1 ? mipHeight / 2 : 1, 1);
                blit.dstSubresource = {vk::ImageAspectFlagBits::eColor, i, face, 1};

                cmd.blitImage(image, vk::ImageLayout::eTransferSrcOptimal,
                              image, vk::ImageLayout::eTransferDstOptimal, blit, vk::Filter::eLinear);

                barrier.oldLayout = vk::ImageLayout::eTransferSrcOptimal;
                barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
                barrier.srcAccessMask = vk::AccessFlagBits::eTransferRead;
                barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;
                cmd.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eFragmentShader,
                                    {}, nullptr, nullptr, barrier);

                if (mipWidth > 1) mipWidth /= 2;
                if (mipHeight > 1) mipHeight /= 2;
            }

            barrier.subresourceRange.baseMipLevel = mipLevels - 1;
            barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
            barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
            barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;
            cmd.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eFragmentShader,
                                {}, nullptr, nullptr, barrier);
        }
    }
}
