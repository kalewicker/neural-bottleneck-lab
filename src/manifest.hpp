#pragma once

#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nbl::detail {

template<class UInt>
UInt integer(std::string_view token) {
    UInt number{};
    const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), number);
    if (error != std::errc{} || end != token.data() + token.size()) {
        throw std::invalid_argument("invalid unsigned integer: " + std::string(token));
    }
    return number;
}

inline std::string_view trim(std::string_view value) {
    constexpr auto whitespace = " \t\r";
    const auto first = value.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
}

class Manifest {
public:
    explicit Manifest(const std::string& text) {
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) {
            const auto value = trim(std::string_view(line).substr(0, line.find('#')));
            if (value.empty()) {
                continue;
            }
            const auto eq = value.find('=');
            if (eq == std::string_view::npos ||
                !values_.emplace(trim(value.substr(0, eq)), trim(value.substr(eq + 1))).second) {
                throw std::invalid_argument("malformed or duplicate manifest field: " + std::string(value));
            }
        }
    }

    template<class UInt>
    UInt number(const char* name) { return integer<UInt>(take(name)); }

    template<class UInt>
    std::optional<UInt> optional_number(const char* name) {
        if (values_.contains(name)) {
            return number<UInt>(name);
        }
        return {};
    }

    template<class UInt>
    std::vector<UInt> numbers(const char* name) {
        const auto value = take(name);
        if (!value.starts_with('[') || !value.ends_with(']')) {
            throw std::invalid_argument("expected an array for " + std::string(name));
        }
        auto remaining = trim(std::string_view(value).substr(1, value.size() - 2));
        std::vector<UInt> result;
        while (!remaining.empty()) {
            const auto comma = remaining.find(',');
            result.push_back(integer<UInt>(trim(remaining.substr(0, comma))));
            if (comma == std::string_view::npos) {
                break;
            }
            remaining = trim(remaining.substr(comma + 1));
        }
        return result;
    }

    void finish() const {
        if (!values_.empty()) {
            throw std::invalid_argument("unknown manifest key: " + values_.begin()->first);
        }
    }

private:
    std::string take(const char* name) {
        auto entry = values_.extract(name);
        if (entry.empty() || entry.mapped().empty()) {
            throw std::invalid_argument("missing manifest value: " + std::string(name));
        }
        return std::move(entry.mapped());
    }

    std::map<std::string, std::string> values_;
};

} // namespace nbl::detail
