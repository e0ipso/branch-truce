// Generated lockfiles for the large merge tests, in the shape Composer writes.
#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace test_support {
// The seed of the random packages each upgrade bumps.
inline constexpr std::uint32_t kLockfileSeed = 20261215;

inline std::size_t pick(std::mt19937 &random, std::size_t count) { return random() % count; }

// A lockfile of `packages` entries, each with the repeated structure Composer
// writes. A package whose `bumped` flag is set has new version, reference and
// time lines, as an upgrade gives it.
inline std::string lockfile(std::string_view hash, const std::vector<bool> &bumped)
{
    std::string text = "{\n    \"content-hash\": \"" + std::string(hash) + "\",\n    \"packages\": [\n";
    for (std::size_t index = 0; index < bumped.size(); ++index) {
        const std::string major = bumped[index] ? "2." : "1.";
        text += "        {\n            \"name\": \"vendor/package-" + std::to_string(index) + "\",\n";
        text += "            \"version\": \"" + major + std::to_string(index % 7) + ".0\",\n";
        text += "            \"source\": {\n                \"type\": \"git\",\n";
        text += "                \"reference\": \"" + major + std::to_string(index * 7919) + "\"\n";
        text += "            },\n            \"type\": \"library\",\n";
        text += "            \"time\": \"" + std::string(bumped[index] ? "2026" : "2025") + "-01-01\"\n";
        text += index + 1 < bumped.size() ? "        },\n" : "        }\n";
    }
    return text + "    ]\n}\n";
}

// Every line of a lockfile with tab indentation instead of spaces, as a
// reformat gives it.
inline std::string tabIndented(std::string_view text)
{
    std::string result;
    std::size_t begin = 0;
    while (begin < text.size()) {
        auto end = text.find('\n', begin);
        end = end == std::string_view::npos ? text.size() : end + 1;
        auto line = text.substr(begin, end - begin);
        while (line.starts_with("    ")) {
            result += '\t';
            line.remove_prefix(4);
        }
        result += line;
        begin = end;
    }
    return result;
}
}
