#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace nbl::detail {

std::uint32_t crc32(std::string_view payload);
std::string_view checked_payload(std::string_view bytes);
void publish_state(const std::filesystem::path& file, std::string payload, void (*before_publish)() = nullptr);

} // namespace nbl::detail
