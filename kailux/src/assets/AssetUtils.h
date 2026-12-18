#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace kailux::asset_utils
{
    std::optional<std::filesystem::path> get_supported_mesh_type(const std::filesystem::path &directory);
    bool is_mesh_type_supported(const std::filesystem::path &path);
    bool is_image_type_supported(const std::filesystem::path &path);
    std::string get_extension(const std::filesystem::path &path);
}
