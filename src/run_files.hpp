#pragma once

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace nbl::detail {

inline std::string read_file(const std::filesystem::path& file, std::size_t max_bytes) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    const auto size = in.tellg();
    if (size < 0 || size > static_cast<std::streamoff>(max_bytes)) {
        throw std::runtime_error("cannot read file within size limit: " + file.string());
    }
    std::string bytes(static_cast<std::size_t>(size), '\0');
    in.seekg(0);
    if (!in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) {
        throw std::runtime_error("cannot read file: " + file.string());
    }
    return bytes;
}

inline void create_run_directory(const std::filesystem::path& directory) {
    if (directory.has_parent_path()) {
        std::filesystem::create_directories(directory.parent_path());
    }
    if (!std::filesystem::create_directory(directory)) {
        throw std::invalid_argument("run directory already exists: " + directory.string());
    }
}

} // namespace nbl::detail
