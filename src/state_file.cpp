#include "state_file.hpp"

#include "manifest.hpp"

#include <cerrno>
#include <cstdlib>
#include <stdexcept>
#include <system_error>

#include <unistd.h>

namespace nbl::detail {

std::uint32_t crc32(std::string_view payload) {
    auto crc = 0xffffffffU;
    for (const char byte : payload) {
        crc ^= static_cast<unsigned char>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1U) ^ ((0U - (crc & 1U)) & 0xedb88320U);
        }
    }
    return crc ^ 0xffffffffU;
}

std::string_view checked_payload(std::string_view bytes) {
    if (bytes.size() < 2 || bytes.back() != '\n') {
        throw std::invalid_argument("truncated checkpoint");
    }
    const auto boundary = bytes.rfind('\n', bytes.size() - 2);
    if (boundary == std::string_view::npos) {
        throw std::invalid_argument("missing checkpoint checksum");
    }
    const auto payload = bytes.substr(0, boundary + 1);
    const auto footer = bytes.substr(boundary + 1, bytes.size() - boundary - 2);
    if (crc32(payload) != integer<std::uint32_t>(footer)) {
        throw std::invalid_argument("checkpoint checksum mismatch");
    }
    return payload;
}

void publish_state(const std::filesystem::path& file, std::string payload, void (*before_publish)()) {
    payload += std::to_string(crc32(payload)) + '\n';
    auto pending = (file.parent_path() / (file.stem().string() + ".pending-XXXXXX")).string();
    const int fd = ::mkstemp(pending.data());
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), "create checkpoint staging file");
    }
    std::string_view unwritten(payload);
    while (!unwritten.empty()) {
        const auto count = ::write(fd, unwritten.data(), unwritten.size());
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            const auto error = count < 0 ? errno : EIO;
            ::close(fd);
            throw std::system_error(error, std::generic_category(), "write checkpoint");
        }
        unwritten.remove_prefix(static_cast<std::size_t>(count));
    }
    if (::close(fd) != 0) {
        throw std::system_error(errno, std::generic_category(), "close checkpoint");
    }
    if (before_publish) {
        before_publish();
    }
    std::filesystem::rename(pending, file);
}

} // namespace nbl::detail
