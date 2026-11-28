#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace iPhoneMirror::h264 {

struct SampleFormat {
    std::uint8_t chroma_format{1};
    std::uint8_t bit_depth_luma{8};
    std::uint8_t bit_depth_chroma{8};
};
[[nodiscard]] std::optional<SampleFormat> sample_format_from_sps(
    std::span<const std::uint8_t> sps) noexcept;

// QuickTime CMSampleBuffer block data is AVCC: each NAL unit has a big-endian
// length prefix. Media Foundation/streaming outputs commonly accept Annex-B.
[[nodiscard]] std::vector<std::uint8_t> avcc_to_annex_b(
    std::span<const std::uint8_t> sample,
    std::uint8_t length_field_bytes = 4);

[[nodiscard]] bool is_keyframe_avcc(
    std::span<const std::uint8_t> sample,
    std::uint8_t length_field_bytes = 4);

// iDeskRemote addition (2026-11-28).
// The iPhone's SPS carries no bitstream_restriction, so a conforming decoder
// must assume frames may be reordered and holds every picture until the next
// one arrives: one frame of latency, or a whole inter-frame gap on a nearly
// idle screen. The stream never reorders (one reference frame, no B-frames),
// so this returns the same SPS with max_num_reorder_frames = 0 declared.
// The input is one SPS NAL unit without start code or length prefix. The SPS
// is returned unchanged when it already declares zero reordering or uses
// syntax this rewriter does not handle (HRD parameters, scaling matrices).
[[nodiscard]] std::vector<std::uint8_t> sps_without_reordering(
    std::span<const std::uint8_t> sps);

} // namespace iPhoneMirror::h264

