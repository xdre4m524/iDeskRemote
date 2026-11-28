// Tests for the SPS rewrite that removes one frame of decoder latency
// (h264::sps_without_reordering in upstream/src/Core/src/Media/H264.cpp).
#include "Media/H264.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace iPhoneMirror;

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (condition) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}

std::vector<std::uint8_t> bytes(const std::string& hex) {
    std::vector<std::uint8_t> result;
    for (std::size_t index = 0; index + 1 < hex.size(); index += 2)
        result.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(index, 2), nullptr, 16)));
    return result;
}

} // namespace

int main() {
    // SPS sent by an iPhone 14 on iOS 26.2 (High profile, 1170x2532, one
    // reference frame, VUI present, no bitstream_restriction).
    const auto iphone = bytes("27640033ac56804a013fe2279b80868081");
    const auto patched = h264::sps_without_reordering(iphone);
    // Same SPS up to the VUI tail, then: restriction present, default limits,
    // max_num_reorder_frames = 0, max_dec_frame_buffering = 1.
    check(patched == bytes("27640033ac56804a013fe2279b80868083682211a8"), "iPhone SPS is rewritten as expected");
    check(h264::sps_without_reordering(patched) == patched, "an SPS that declares no reordering is left alone");
    const auto format = h264::sample_format_from_sps(patched);
    check(format && format->chroma_format == 1 && format->bit_depth_luma == 8, "rewritten SPS still parses");

    // Baseline SPS without VUI (profile 66, 320x240): a VUI holding only the
    // restriction is appended.
    const auto plain = bytes("6742c00d95a0507c40");
    const auto plain_patched = h264::sps_without_reordering(plain);
    check(plain_patched != plain && plain_patched.size() > plain.size(), "VUI is added when absent");
    check(h264::sps_without_reordering(plain_patched) == plain_patched, "added VUI declares no reordering");

    // Anything that is not a parsable SPS comes back untouched.
    const auto pps = bytes("28ee3cb0");
    check(h264::sps_without_reordering(pps) == pps, "non-SPS NAL is untouched");
    const auto truncated = bytes("27640033ac");
    check(h264::sps_without_reordering(truncated) == truncated, "truncated SPS is untouched");

    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("h264 tests passed\n");
    return 0;
}
