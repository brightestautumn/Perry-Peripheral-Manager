#include "phantom_air/vendor_capture.hpp"

#include <cstdio>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unistd.h>

namespace phantom_air {

namespace {

std::uint32_t read_u32_le(const std::vector<std::uint8_t>& buf, std::size_t pos) {
    return static_cast<std::uint32_t>(buf[pos]) |
           (static_cast<std::uint32_t>(buf[pos + 1]) << 8) |
           (static_cast<std::uint32_t>(buf[pos + 2]) << 16) |
           (static_cast<std::uint32_t>(buf[pos + 3]) << 24);
}

}  // namespace

ParsedCapture parse_vendor_capture(const std::vector<std::uint8_t>& raw) {
    std::vector<std::vector<std::uint8_t>> packets;
    std::size_t pos = 0;
    while (pos < raw.size()) {
        if (pos + 8 > raw.size()) {
            throw std::runtime_error("Truncated frame header at byte " + std::to_string(pos));
        }
        std::uint32_t requested = read_u32_le(raw, pos);
        std::uint32_t captured = read_u32_le(raw, pos + 4);
        if (pos + 8 + captured > raw.size()) {
            throw std::runtime_error("Truncated frame body at byte " + std::to_string(pos));
        }
        if (requested != 0 && requested != captured) {
            throw std::runtime_error(
                "Frame at byte " + std::to_string(pos) + " requested " +
                std::to_string(requested) + ", captured " + std::to_string(captured));
        }
        packets.emplace_back(raw.begin() + static_cast<std::ptrdiff_t>(pos + 8),
                             raw.begin() + static_cast<std::ptrdiff_t>(pos + 8 + captured));
        pos += 8 + captured;
    }

    ParsedCapture result;
    std::map<std::uint16_t, std::map<std::uint8_t, std::uint8_t>> pending;

    for (const auto& pkt : packets) {
        if (pkt.size() != 8 || pkt[0] != 0x07 || pkt[1] != 0x18) {
            result.direct_reports.push_back(pkt);
            continue;
        }
        std::uint8_t op = pkt[2];
        std::uint8_t offset = pkt[3];
        std::uint16_t address = static_cast<std::uint16_t>(pkt[4] | (pkt[5] << 8));
        std::uint8_t value = pkt[6];
        std::uint8_t last = pkt[7];

        if (op == 0x03) {
            auto& staged = pending[address];
            if (staged.count(offset)) {
                char buf[80];
                std::snprintf(buf, sizeof(buf),
                              "Offset %u staged twice for address 0x%04x", offset, address);
                throw std::runtime_error(buf);
            }
            staged[offset] = value;
        } else if (op == 0x09 && pending.count(address)) {
            auto staged = std::move(pending[address]);
            pending.erase(address);
            std::vector<std::uint8_t> assembled;
            assembled.reserve(static_cast<std::size_t>(last) + 1);
            for (int idx = 0; idx <= static_cast<int>(last); ++idx) {
                auto it = staged.find(static_cast<std::uint8_t>(idx));
                if (it == staged.end()) {
                    char buf[80];
                    std::snprintf(buf, sizeof(buf),
                                  "Address 0x%04x committed with unstaged offset %d", address, idx);
                    throw std::runtime_error(buf);
                }
                assembled.push_back(it->second);
            }
            result.transactions.push_back(MemoryTransaction{address, std::move(assembled)});
        } else {
            result.direct_reports.push_back(pkt);
        }
    }
    return result;
}

std::filesystem::path default_baseline_capture_path() {
    std::vector<std::filesystem::path> candidates;
    char exe[4096] = {};
    ssize_t len = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (len > 0) {
        exe[len] = '\0';
        std::filesystem::path exe_dir = std::filesystem::path(exe).parent_path();
        candidates.push_back(exe_dir / "../share/phantom-air-control/evofox-capture-baseline.bin");
        candidates.push_back(exe_dir / "../../fixtures/vendor-capture/evofox-capture-baseline.bin");
    }
    candidates.push_back(std::filesystem::path(PHANTOM_AIR_SOURCE_DIR) /
                         "fixtures/vendor-capture/evofox-capture-baseline.bin");
    candidates.push_back("fixtures/vendor-capture/evofox-capture-baseline.bin");
    candidates.push_back("/usr/local/share/phantom-air-control/evofox-capture-baseline.bin");
    candidates.push_back("/usr/share/phantom-air-control/evofox-capture-baseline.bin");

    std::error_code ec;
    for (const auto& c : candidates) {
        if (std::filesystem::exists(c, ec)) {
            return std::filesystem::weakly_canonical(c, ec);
        }
    }
    return std::filesystem::path(PHANTOM_AIR_SOURCE_DIR) /
           "fixtures/vendor-capture/evofox-capture-baseline.bin";
}

ParsedCapture load_baseline_capture(const std::filesystem::path& path) {
    std::filesystem::path target = path.empty() ? default_baseline_capture_path() : path;
    std::ifstream in(target, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open baseline capture: " + target.string());
    }
    std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    return parse_vendor_capture(raw);
}

std::string format_capture_summary(const ParsedCapture& capture) {
    std::ostringstream out;
    out << "transactions=" << capture.transactions.size()
        << " direct=" << capture.direct_reports.size() << '\n';
    for (const auto& tx : capture.transactions) {
        out << std::hex << std::setfill('0') << std::setw(4) << tx.address
            << ' ' << std::dec << std::setfill(' ') << std::setw(3) << tx.data.size() << ' ';
        for (std::size_t i = 0; i < tx.data.size(); ++i) {
            if (i > 0) out << ' ';
            out << std::hex << std::setfill('0') << std::setw(2) << static_cast<int>(tx.data[i]);
        }
        out << std::dec << '\n';
    }
    for (const auto& d : capture.direct_reports) {
        out << "direct ";
        for (std::size_t i = 0; i < d.size(); ++i) {
            if (i > 0) out << ' ';
            out << std::hex << std::setfill('0') << std::setw(2) << static_cast<int>(d[i]);
        }
        out << std::dec << '\n';
    }
    return out.str();
}

}  // namespace phantom_air
