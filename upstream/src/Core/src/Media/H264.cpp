#include "Media/H264.h"

#include <limits>
#include <stdexcept>

namespace iPhoneMirror::h264 {
namespace {

std::uint32_t read_length(std::span<const std::uint8_t> bytes, std::uint8_t width) {
    std::uint32_t result{};
    for (std::uint8_t index = 0; index < width; ++index) result = (result << 8U) | bytes[index];
    return result;
}

template <typename Visitor>
void visit_nalus(std::span<const std::uint8_t> sample, std::uint8_t width, Visitor&& visitor) {
    if (width < 1 || width > 4) throw std::invalid_argument("AVCC length field must be 1..4 bytes");
    std::size_t offset{};
    while (offset < sample.size()) {
        if (sample.size() - offset < width) throw std::runtime_error("truncated AVCC NAL length");
        const auto length = read_length(sample.subspan(offset, width), width);
        offset += width;
        if (length == 0 || length > sample.size() - offset) throw std::runtime_error("invalid AVCC NAL length");
        visitor(sample.subspan(offset, length));
        offset += length;
    }
}

} // namespace

std::optional<SampleFormat> sample_format_from_sps(std::span<const std::uint8_t> sps) noexcept {
    try {
        if (sps.size() < 4 || (sps[0] & 31U) != 7) return std::nullopt;
        const auto profile = sps[1];
        if (profile != 100 && profile != 110 && profile != 122 && profile != 244 &&
            profile != 44 && profile != 83 && profile != 86 && profile != 118 &&
            profile != 128 && profile != 138 && profile != 139 && profile != 134 && profile != 135)
            return SampleFormat{};
        std::vector<std::uint8_t> rbsp;
        for (std::size_t i = 4; i < sps.size(); ++i) {
            if (sps[i] == 3 && i >= 2 && sps[i - 1] == 0 && sps[i - 2] == 0) continue;
            rbsp.push_back(sps[i]);
        }
        std::size_t position{};
        const auto bit = [&]() -> unsigned {
            if (position >= rbsp.size() * 8) throw std::runtime_error("truncated SPS");
            const auto value = (rbsp[position / 8] >> (7 - position % 8)) & 1U;
            ++position;
            return value;
        };
        const auto ue = [&]() -> unsigned {
            unsigned zeros{};
            while (!bit()) if (++zeros > 16) throw std::runtime_error("oversized SPS value");
            unsigned value = 1;
            for (unsigned n = 0; n < zeros; ++n) value = (value << 1U) | bit();
            return value - 1;
        };
        (void)ue(); // seq_parameter_set_id
        const auto chroma = ue();
        if (chroma > 3) return std::nullopt;
        if (chroma == 3) (void)bit(); // separate_colour_plane_flag
        const auto luma = ue(), color = ue();
        if (luma > 6 || color > 6) return std::nullopt;
        return SampleFormat{static_cast<std::uint8_t>(chroma),
            static_cast<std::uint8_t>(8 + luma), static_cast<std::uint8_t>(8 + color)};
    } catch (...) {
        return std::nullopt;
    }
}

std::vector<std::uint8_t> avcc_to_annex_b(std::span<const std::uint8_t> sample, std::uint8_t length_field_bytes) {
    std::vector<std::uint8_t> output;
    output.reserve(sample.size() + 32);
    visit_nalus(sample, length_field_bytes, [&output](std::span<const std::uint8_t> nalu) {
        output.insert(output.end(), {0, 0, 0, 1});
        output.insert(output.end(), nalu.begin(), nalu.end());
    });
    return output;
}

namespace {

class BitReader {
public:
    explicit BitReader(const std::vector<std::uint8_t>& data) : data_(data) {}
    unsigned bit() {
        if (position_ >= data_.size() * 8) throw std::runtime_error("truncated SPS");
        const unsigned value = (data_[position_ / 8] >> (7 - position_ % 8)) & 1U;
        ++position_;
        return value;
    }
    unsigned bits(unsigned count) {
        unsigned value{};
        while (count--) value = (value << 1U) | bit();
        return value;
    }
    unsigned ue() {
        unsigned zeros{};
        while (!bit()) if (++zeros > 24) throw std::runtime_error("oversized SPS value");
        return ((1U << zeros) | bits(zeros)) - 1U;
    }
    void se() { (void)ue(); }
    [[nodiscard]] std::size_t position() const noexcept { return position_; }

private:
    const std::vector<std::uint8_t>& data_;
    std::size_t position_{};
};

class BitWriter {
public:
    void bit(unsigned value) {
        if (used_ == 0) data_.push_back(0);
        if (value & 1U) data_.back() |= static_cast<std::uint8_t>(1U << (7 - used_));
        used_ = (used_ + 1) % 8;
    }
    void ue(unsigned value) {
        const unsigned code = value + 1;
        unsigned length{};
        while ((code >> length) > 1) ++length;
        for (unsigned index = 0; index < length; ++index) bit(0);
        for (unsigned index = length + 1; index-- > 0;) bit(code >> index);
    }
    void copy(const std::vector<std::uint8_t>& source, std::size_t bit_count) {
        BitReader reader(source);
        while (bit_count--) bit(reader.bit());
    }
    [[nodiscard]] const std::vector<std::uint8_t>& data() const noexcept { return data_; }

private:
    std::vector<std::uint8_t> data_;
    unsigned used_{};
};

} // namespace

std::vector<std::uint8_t> sps_without_reordering(std::span<const std::uint8_t> sps) {
    std::vector<std::uint8_t> original(sps.begin(), sps.end());
    try {
        if (sps.size() < 5 || (sps[0] & 31U) != 7) return original;
        std::vector<std::uint8_t> rbsp; // payload after the NAL header, emulation bytes removed
        for (std::size_t index = 1; index < sps.size(); ++index) {
            if (sps[index] == 3 && index >= 3 && sps[index - 1] == 0 && sps[index - 2] == 0) continue;
            rbsp.push_back(sps[index]);
        }
        BitReader reader(rbsp);
        const auto profile = reader.bits(8);
        (void)reader.bits(16); // constraint flags, level_idc
        (void)reader.ue();     // seq_parameter_set_id
        if (profile == 100 || profile == 110 || profile == 122 || profile == 244 ||
            profile == 44 || profile == 83 || profile == 86 || profile == 118 ||
            profile == 128 || profile == 138 || profile == 139 || profile == 134 || profile == 135) {
            if (reader.ue() == 3) (void)reader.bit(); // chroma_format_idc, separate_colour_plane
            (void)reader.ue();                        // bit_depth_luma_minus8
            (void)reader.ue();                        // bit_depth_chroma_minus8
            (void)reader.bit();                       // qpprime_y_zero_transform_bypass
            if (reader.bit()) return original;        // scaling matrices: not rewritten
        }
        (void)reader.ue(); // log2_max_frame_num_minus4
        const auto order_type = reader.ue();
        if (order_type == 0) (void)reader.ue();
        else if (order_type == 1) return original; // offset tables: not rewritten
        const auto reference_frames = reader.ue();
        (void)reader.bit(); // gaps_in_frame_num_value_allowed
        (void)reader.ue();  // pic_width_in_mbs_minus1
        (void)reader.ue();  // pic_height_in_map_units_minus1
        if (!reader.bit()) (void)reader.bit(); // frame_mbs_only, mb_adaptive_frame_field
        (void)reader.bit();                    // direct_8x8_inference
        if (reader.bit()) for (int edge = 0; edge < 4; ++edge) (void)reader.ue(); // cropping

        const auto vui_position = reader.position();
        const bool vui_present = reader.bit() != 0;
        std::size_t restriction_position{};
        if (vui_present) {
            if (reader.bit() && reader.bits(8) == 255) (void)reader.bits(32); // aspect ratio
            if (reader.bit()) (void)reader.bit();                              // overscan
            if (reader.bit()) {                                                // video signal
                (void)reader.bits(4);
                if (reader.bit()) (void)reader.bits(24);
            }
            if (reader.bit()) { (void)reader.ue(); (void)reader.ue(); }        // chroma location
            if (reader.bit()) { (void)reader.bits(32); (void)reader.bits(32); (void)reader.bit(); }
            if (reader.bit() || reader.bit()) return original; // HRD parameters: not rewritten
            (void)reader.bit();                                // pic_struct_present
            restriction_position = reader.position();
            if (reader.bit()) {
                (void)reader.bit();
                for (int field = 0; field < 4; ++field) (void)reader.ue();
                if (reader.ue() == 0) return original; // already declares no reordering
            }
        }

        BitWriter writer;
        if (vui_present) {
            writer.copy(rbsp, restriction_position);
        } else {
            writer.copy(rbsp, vui_position);
            writer.bit(1);                                        // vui_parameters_present
            for (int flag = 0; flag < 8; ++flag) writer.bit(0);   // every optional VUI part absent
        }
        writer.bit(1);  // bitstream_restriction_flag
        writer.bit(1);  // motion_vectors_over_pic_boundaries (the default)
        writer.ue(2);   // max_bytes_per_pic_denom (default)
        writer.ue(1);   // max_bits_per_mb_denom (default)
        writer.ue(16);  // log2_max_mv_length_horizontal (default)
        writer.ue(16);  // log2_max_mv_length_vertical (default)
        writer.ue(0);   // max_num_reorder_frames
        writer.ue(reference_frames ? reference_frames : 1U); // max_dec_frame_buffering
        writer.bit(1);  // rbsp_stop_one_bit; the writer zero-pads the byte

        std::vector<std::uint8_t> result{sps[0]};
        unsigned zeros{};
        for (const auto byte : writer.data()) { // restore emulation prevention
            if (zeros >= 2 && byte <= 3) {
                result.push_back(3);
                zeros = 0;
            }
            result.push_back(byte);
            zeros = byte == 0 ? zeros + 1 : 0;
        }
        return result;
    } catch (...) {
        return original;
    }
}

bool is_keyframe_avcc(std::span<const std::uint8_t> sample, std::uint8_t length_field_bytes) {
    bool keyframe{};
    visit_nalus(sample, length_field_bytes, [&keyframe](std::span<const std::uint8_t> nalu) {
        const auto type = nalu.front() & 0x1fU;
        if (type == 5) keyframe = true;
    });
    return keyframe;
}

} // namespace iPhoneMirror::h264

