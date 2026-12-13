#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "phantom_air/vendor_capture.hpp"

using namespace phantom_air;

namespace {

std::vector<std::uint8_t> make_frame(std::uint32_t requested, std::initializer_list<std::uint8_t> pkt) {
    std::vector<std::uint8_t> out;
    auto push_u32 = [&](std::uint32_t v) {
        out.push_back(static_cast<std::uint8_t>(v & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
    };
    push_u32(requested);
    push_u32(static_cast<std::uint32_t>(pkt.size()));
    out.insert(out.end(), pkt.begin(), pkt.end());
    return out;
}

}  // namespace

TEST(VendorCaptureTest, GroupsStagedTransactionsAndSeparatesDirectReports) {
    std::vector<std::uint8_t> raw;
    for (auto& chunk : {
             make_frame(8, {0x07, 0x18, 0x03, 0x00, 0x08, 0x00, 0x21, 0x07}),
             make_frame(8, {0x07, 0x18, 0x03, 0x01, 0x08, 0x00, 0x22, 0x07}),
             make_frame(8, {0x07, 0x18, 0x09, 0x00, 0x08, 0x00, 0x00, 0x01}),
             make_frame(8, {0x07, 0x18, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00}),
             make_frame(8, {0x07, 0x13, 0xFF, 0xA3, 0x1B, 0x08, 0x00, 0x00}),
         }) {
        raw.insert(raw.end(), chunk.begin(), chunk.end());
    }
    auto parsed = parse_vendor_capture(raw);
    ASSERT_EQ(parsed.transactions.size(), 1u);
    EXPECT_EQ(parsed.transactions[0].address, 0x0008);
    EXPECT_EQ(parsed.transactions[0].data, (std::vector<std::uint8_t>{0x21, 0x22}));
    ASSERT_EQ(parsed.direct_reports.size(), 2u);
}

TEST(VendorCaptureTest, RejectsDoubleStageAndMissingOffsetAndTruncated) {
    auto f = make_frame(8, {0x07, 0x18, 0x03, 0x00, 0x08, 0x00, 0x21, 0x07});
    std::vector<std::uint8_t> doubled = f;
    doubled.insert(doubled.end(), f.begin(), f.end());
    EXPECT_THROW(parse_vendor_capture(doubled), std::runtime_error);

    auto f1 = make_frame(8, {0x07, 0x18, 0x03, 0x01, 0x08, 0x00, 0x22, 0x07});
    auto f2 = make_frame(8, {0x07, 0x18, 0x09, 0x00, 0x08, 0x00, 0x00, 0x01});
    f1.insert(f1.end(), f2.begin(), f2.end());
    EXPECT_THROW(parse_vendor_capture(f1), std::runtime_error);

    EXPECT_THROW(parse_vendor_capture({0x08, 0x00, 0x00, 0x00}), std::runtime_error);
}

TEST(VendorCaptureTest, BaselineFixtureShapeMatchesOfficialCapture) {
    auto parsed = load_baseline_capture();
    EXPECT_EQ(parsed.transactions.size(), 89u);
    EXPECT_EQ(parsed.transactions[0].address, 0x0001);
    EXPECT_EQ(parsed.transactions[0].data, (std::vector<std::uint8_t>{0x03}));
    EXPECT_GT(parsed.direct_reports.size(), 80u);

    bool found_buttons = false;
    bool found_state = false;
    for (const auto& tx : parsed.transactions) {
        if (tx.address == 0x0008) {
            found_buttons = true;
            EXPECT_EQ(std::vector<std::uint8_t>(tx.data.begin(), tx.data.begin() + 6),
                      (std::vector<std::uint8_t>{0x21, 0x22, 0x23, 0x24, 0x25, 0x26}));
        } else if (tx.address == 0x0018) {
            found_state = true;
            EXPECT_EQ(tx.data[0], 0x19);
            EXPECT_EQ(tx.data[1], 0x3F);
        }
    }
    EXPECT_TRUE(found_buttons);
    EXPECT_TRUE(found_state);
}
