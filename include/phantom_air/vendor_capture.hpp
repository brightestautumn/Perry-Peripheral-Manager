#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "phantom_air/protocol.hpp"

namespace phantom_air {

struct MemoryTransaction {
    std::uint16_t address = 0;
    std::vector<std::uint8_t> data;

    bool operator==(const MemoryTransaction&) const = default;
};

struct ParsedCapture {
    std::vector<MemoryTransaction> transactions;
    std::vector<std::vector<std::uint8_t>> direct_reports;
};

ParsedCapture parse_vendor_capture(const std::vector<std::uint8_t>& raw);
std::filesystem::path default_baseline_capture_path();
ParsedCapture load_baseline_capture(const std::filesystem::path& path = {});
std::string format_capture_summary(const ParsedCapture& capture);

}  // namespace phantom_air
