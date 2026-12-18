#include "AssetUtils.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace kailux::asset_utils
{
    std::optional<std::filesystem::path> get_supported_mesh_type(const std::filesystem::path &directory)
    {
        for (const auto& entry : std::filesystem::recursive_directory_iterator{directory})
            if (entry.is_regular_file() && is_mesh_type_supported(entry.path()))
                return entry.path();

        return std::nullopt;
    }

    bool is_mesh_type_supported(const std::filesystem::path &path)
    {
        using namespace std::string_view_literals;
        static constexpr std::array supported =
        {
            "fbx"sv,
            "gltf"sv,
            "obj"sv
        };

        return std::ranges::contains(supported, get_extension(path));
    }

    bool is_image_type_supported(const std::filesystem::path &path)
    {
        using namespace std::string_view_literals;
        static constexpr std::array supported =
        {
            "jpeg"sv,
            "jpg"sv,
            "png"sv
        };

        return std::ranges::contains(supported, get_extension(path));
    }

    std::string get_extension(const std::filesystem::path &path)
    {
        auto extension{path.extension().string()};
        if (!extension.empty())
            extension.erase(0, 1);

        std::ranges::transform(extension, extension.begin(),
                               [](unsigned char c)
                               {
                                   return static_cast<char>(std::tolower(c));
                               });

        return extension;
    }
}
