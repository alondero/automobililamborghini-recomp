// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_music_decoder.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

namespace lambo::music {
namespace {
constexpr std::uint32_t kLowestRate = 8000, kHighestRate = 192000;

bool usable(std::uint32_t rate) { return rate >= kLowestRate && rate <= kHighestRate; }

struct Close { void operator()(std::FILE* file) const { std::fclose(file); } };
using File = std::unique_ptr<std::FILE, Close>;

File open_file(const std::filesystem::path& path) {
#if defined(_WIN32)
    return File(_wfopen(path.c_str(), L"rb"));
#else
    return File(std::fopen(path.c_str(), "rb"));
#endif
}
bool go(std::FILE* file, std::uint64_t offset) {
#if defined(_WIN32)
    return _fseeki64(file, std::int64_t(offset), SEEK_SET) == 0;
#else
    return fseeko(file, off_t(offset), SEEK_SET) == 0;
#endif
}
// Nothing for a file whose size cannot be told.
std::optional<std::uint64_t> size_of(std::FILE* file) {
    if (std::fseek(file, 0, SEEK_END) != 0) return std::nullopt;
#if defined(_WIN32)
    const std::int64_t size = _ftelli64(file);
#else
    const std::int64_t size = ftello(file);
#endif
    return size >= 0 ? std::optional(std::uint64_t(size)) : std::nullopt;
}
std::uint32_t little(const std::uint8_t* at, int bytes) {
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) value |= std::uint32_t(at[i]) << (8 * i);
    return value;
}

// A damaged file can hold anything; the comparison also refuses what is not a number.
float tame(float value) { return value >= -4 && value <= 4 ? value : 0; }

// LOOPSTART with LOOPEND or LOOPLENGTH, in frames: the marks that game music packs use.
struct LoopTags {
    std::uint64_t start = 0, end = 0, length = 0;
    void add(std::string_view comment) {
        const auto split = comment.find('=');
        if (split == std::string_view::npos || split > 16) return;
        std::string key(comment.substr(0, split)), value(comment.substr(split + 1));
        key.erase(std::remove(key.begin(), key.end(), '_'), key.end());
        for (char& c : key) c = char(std::toupper(static_cast<unsigned char>(c)));
        if (value.empty() || !std::isdigit(static_cast<unsigned char>(value[0]))) return;
        const std::uint64_t number = std::strtoull(value.c_str(), nullptr, 10);
        if (key == "LOOPSTART") start = number;
        else if (key == "LOOPEND") end = number;
        else if (key == "LOOPLENGTH") length = number;
    }
    Loop loop() const { return {start, end ? end : length ? start + length : 0}; }
};

class Wav final : public Decoder {
public:
    static std::unique_ptr<Decoder> open(File file) {
        auto wav = std::make_unique<Wav>();
        wav->file_ = std::move(file);
        return wav->start() ? std::move(wav) : nullptr;
    }
    std::size_t read(float* stereo, std::size_t frames) override {
        const std::size_t want = std::size_t(std::min<std::uint64_t>(frames, length - at_));
        buffer_.resize(want * frame_bytes_);
        const std::size_t got = want ? std::fread(buffer_.data(), frame_bytes_, want, file_.get()) : 0;
        for (std::size_t i = 0; i < got; ++i) {
            const std::uint8_t* from = buffer_.data() + i * frame_bytes_;
            stereo[2 * i] = sample(from);
            stereo[2 * i + 1] = channels_ > 1 ? sample(from + bits_ / 8) : stereo[2 * i];
        }
        at_ += got;
        return got;
    }
    bool seek(std::uint64_t frame) override {
        if (frame >= length || !go(file_.get(), data_ + frame * frame_bytes_)) return false;
        at_ = frame;
        return true;
    }

private:
    bool start() {
        std::uint8_t head[12];
        if (std::fread(head, 1, 12, file_.get()) != 12) return false;
        std::uint64_t at = 12, bytes = 0;
        bool format = false;
        for (std::uint8_t chunk[8]; go(file_.get(), at) && std::fread(chunk, 1, 8, file_.get()) == 8;) {
            const std::uint32_t size = little(chunk + 4, 4);
            std::uint8_t body[60]{};
            if (!std::memcmp(chunk, "fmt ", 4) && size >= 16) {
                const std::size_t got = std::fread(body, 1, std::min<std::size_t>(size, 40), file_.get());
                unsigned kind = little(body, 2);
                if (kind == 0xFFFE && got >= 26) kind = little(body + 24, 2); // the long form names it later
                channels_ = little(body + 2, 2); rate = little(body + 4, 4); bits_ = little(body + 14, 2);
                real_ = kind == 3;
                format = usable(rate) && channels_ >= 1 && channels_ <= 8 &&
                    (real_ ? bits_ == 32 : kind == 1 && (bits_ == 16 || bits_ == 24 || bits_ == 32));
            } else if (!std::memcmp(chunk, "data", 4)) {
                data_ = at + 8; bytes = size;
            } else if (!std::memcmp(chunk, "smpl", 4) && size >= 60 && std::fread(body, 1, 60, file_.get()) == 60 && little(body + 28, 4) > 0) {
                loop = {little(body + 44, 4), std::uint64_t(little(body + 48, 4)) + 1}; // the last frame is part of it
            }
            at += 8 + std::uint64_t(size) + (size & 1);
        }
        if (!format || !data_) return false;
        frame_bytes_ = channels_ * bits_ / 8;
        // A size from a broken recorder can point past the end of the file.
        const auto whole = size_of(file_.get());
        length = whole && *whole > data_ ? std::min<std::uint64_t>(bytes, *whole - data_) / frame_bytes_ : 0;
        return length > 0 && seek(0);
    }
    float sample(const std::uint8_t* at) const {
        const std::uint32_t raw = little(at, int(bits_ / 8));
        if (real_) {
            float value;
            std::memcpy(&value, &raw, 4);
            return tame(value);
        }
        return float(double(std::int32_t(raw << (32 - bits_))) / 2147483648.0);
    }
    File file_;
    std::vector<std::uint8_t> buffer_;
    std::uint64_t data_ = 0, at_ = 0;
    std::uint32_t channels_ = 0, bits_ = 0, frame_bytes_ = 0;
    bool real_ = false;
};

class Vorbis final : public Decoder {
public:
    static std::unique_ptr<Decoder> open(File file) {
        auto ogg = std::make_unique<Vorbis>();
        int error = 0;
        ogg->stream_ = stb_vorbis_open_file(file.get(), 0, &error, nullptr);
        if (!ogg->stream_) return nullptr;
        ogg->file_ = std::move(file);
        ogg->rate = stb_vorbis_get_info(ogg->stream_).sample_rate;
        ogg->length = stb_vorbis_stream_length_in_samples(ogg->stream_);
        const stb_vorbis_comment comments = stb_vorbis_get_comment(ogg->stream_);
        LoopTags tags;
        for (int i = 0; i < comments.comment_list_length; ++i) tags.add(comments.comment_list[i]);
        ogg->loop = tags.loop();
        return usable(ogg->rate) && ogg->length > 0 ? std::move(ogg) : nullptr;
    }
    ~Vorbis() override { if (stream_) stb_vorbis_close(stream_); }
    std::size_t read(float* stereo, std::size_t frames) override {
        const auto got = std::size_t(std::max(0, stb_vorbis_get_samples_float_interleaved(stream_, 2, stereo, int(frames * 2))));
        std::transform(stereo, stereo + 2 * got, stereo, tame);
        return got;
    }
    bool seek(std::uint64_t frame) override { return frame < length && stb_vorbis_seek(stream_, unsigned(frame)); }

private:
    File file_; // closed after the stream that reads it
    stb_vorbis* stream_ = nullptr;
};

// The FLAC subset that every encoder writes: 8 to 24 bits, up to eight channels.
class Flac final : public Decoder {
public:
    static std::unique_ptr<Decoder> open(File file) {
        auto flac = std::make_unique<Flac>();
        flac->file_ = std::move(file);
        return flac->start() ? std::move(flac) : nullptr;
    }
    std::size_t read(float* stereo, std::size_t frames) override {
        std::size_t done = 0;
        while (done < frames) {
            if (used_ == block_ && !next()) break;
            const std::size_t take = std::min(frames - done, std::size_t(block_ - used_));
            const auto &left = samples_[0], &right = samples_[channels_ > 1 ? 1 : 0];
            const float scale = 1.0f / float(1u << (bits_ - 1));
            for (std::size_t i = 0; i < take; ++i) {
                stereo[2 * (done + i)] = tame(float(left[used_ + i]) * scale);
                stereo[2 * (done + i) + 1] = tame(float(right[used_ + i]) * scale);
            }
            used_ += std::uint32_t(take);
            done += take;
        }
        return done;
    }
    // A loop goes back to a place that was read before, so the frames seen so far are index enough.
    bool seek(std::uint64_t frame) override {
        auto after = std::upper_bound(index_.begin(), index_.end(), frame, [](std::uint64_t f, const Place& p) { return f < p.frame; });
        if (after == index_.begin()) return false;
        const Place place = *(after - 1);
        if (!go(file_.get(), place.offset)) return false;
        restart(place.offset);
        frame_ = place.frame;
        block_ = used_ = 0;
        while (frame_ <= frame) if (!next()) return false;
        used_ = std::uint32_t(frame - (frame_ - block_));
        return true;
    }

private:
    struct Place { std::uint64_t frame, offset; };
    static constexpr std::uint32_t kLargestBlock = 65535;
    static constexpr std::uint32_t kLongestRun = 1u << 26; // of a sample of 25 bits, with nothing else in it

    // --- bits ---
    void restart(std::uint64_t offset) { from_ = offset; have_ = next_ = 0; bit_ = 0; held_ = 0; bad_ = false; }
    int byte() {
        if (next_ == have_) {
            from_ += have_;
            have_ = std::fread(input_.data(), 1, input_.size(), file_.get());
            next_ = 0;
            if (!have_) { bad_ = true; return 0; }
        }
        return input_[next_++];
    }
    std::uint64_t offset() const { return from_ + next_; }
    std::uint32_t bits(int count) {
        while (held_ < count) { bit_ = bit_ << 8 | std::uint64_t(byte()); held_ += 8; }
        held_ -= count;
        return count ? std::uint32_t(bit_ >> held_ & ((std::uint64_t(1) << count) - 1)) : 0;
    }
    std::int32_t signed_bits(int count) {
        if (count == 0) return 0;
        const std::uint32_t value = bits(count);
        return std::int32_t(value << (32 - count)) >> (32 - count);
    }
    std::uint32_t zeros() {
        std::uint32_t count = 0;
        while (!bad_ && bits(1) == 0) if (++count > kLongestRun) bad_ = true;
        return count;
    }

    // --- file ---
    bool start() {
        restart(0);
        std::uint8_t mark[10];
        for (std::uint8_t& b : mark) b = std::uint8_t(byte());
        std::uint64_t at = 0;
        if (!std::memcmp(mark, "ID3", 3)) // some taggers put this in front
            at = 10 + (std::uint64_t(mark[6] & 127) << 21 | std::uint64_t(mark[7] & 127) << 14 | std::uint64_t(mark[8] & 127) << 7 | (mark[9] & 127));
        if (!go(file_.get(), at)) return false;
        restart(at);
        if (bits(32) != 0x664C6143u) return false; // fLaC
        LoopTags tags;
        bool last = false, described = false;
        while (!last) {
            last = bits(1);
            const unsigned kind = bits(7), size = bits(24);
            if (bad_) return false;
            const std::uint64_t end = offset() + size;
            if (kind == 0 && size >= 34) {
                bits(16); bits(16); bits(24); bits(24);
                rate = bits(20); channels_ = bits(3) + 1; bits_ = bits(5) + 1;
                length = std::uint64_t(bits(4)) << 32;
                length |= bits(32);
                described = usable(rate) && bits_ >= 8 && bits_ <= 24;
            } else if (kind == 4 && size < 1u << 20) {
                std::string text(size, '\0');
                for (char& c : text) c = char(byte());
                // Lengths are compared with what is left, so that no sum of them can wrap.
                std::string_view left = text;
                const auto number = [&]() -> std::optional<std::uint32_t> {
                    if (left.size() < 4) return std::nullopt;
                    const std::uint32_t value = little(reinterpret_cast<const std::uint8_t*>(left.data()), 4);
                    left.remove_prefix(4);
                    return value;
                };
                const auto words = [&]() -> std::optional<std::string_view> {
                    const auto bytes = number();
                    if (!bytes || *bytes > left.size()) return std::nullopt;
                    const std::string_view result = left.substr(0, *bytes);
                    left.remove_prefix(*bytes);
                    return result;
                };
                const auto count = words() ? number() : std::nullopt; // after the name of the encoder
                for (std::uint32_t i = 0; count && i < *count; ++i) {
                    const auto comment = words();
                    if (!comment) break;
                    tags.add(*comment);
                }
            }
            if (!go(file_.get(), end)) return false;
            restart(end);
        }
        loop = tags.loop();
        for (auto& channel : samples_) channel.resize(kLargestBlock + 1);
        return described && !bad_ && next();
    }

    // Reads one frame. A damaged one ends the song; the player then starts it again or gives up.
    bool next() {
        const std::uint64_t place = offset();
        block_ = used_ = 0;
        held_ = 0;
        if (bits(15) != 0x7FFC || bad_) return false; // the frame mark
        bits(1);
        const unsigned size_code = bits(4), rate_code = bits(4), layout = bits(4), width_code = bits(3);
        bits(1);
        for (std::uint32_t first = bits(8), more = first >= 0xC0 ? std::uint32_t(std::countl_one(std::uint8_t(first))) - 1 : 0; more; --more) bits(8);
        std::uint32_t block = 0;
        if (size_code == 1) block = 192;
        else if (size_code >= 2 && size_code <= 5) block = 576u << (size_code - 2);
        else if (size_code == 6) block = bits(8) + 1;
        else if (size_code == 7) block = bits(16) + 1;
        else if (size_code >= 8) block = 256u << (size_code - 8);
        if (rate_code == 12) bits(8);
        else if (rate_code == 13 || rate_code == 14) bits(16);
        bits(8); // check sum
        constexpr unsigned kWidths[] = {0, 8, 12, 0, 16, 20, 24, 0};
        const unsigned width = width_code ? kWidths[width_code] : bits_, channels = layout < 8 ? layout + 1 : 2;
        if (bad_ || !block || block > kLargestBlock || layout > 10 || width != bits_ || channels != channels_) return false;
        for (unsigned c = 0; c < channels; ++c) {
            const bool side = (layout == 8 && c == 1) || (layout == 9 && c == 0) || (layout == 10 && c == 1);
            if (!channel(samples_[std::min(c, 2u)], block, width + side)) return false;
        }
        held_ = 0; // the rest of a byte, then the check sum
        bits(16);
        if (bad_) return false;
        auto &a = samples_[0], &b = samples_[1];
        for (std::uint32_t i = 0; i < block && layout >= 8; ++i) {
            if (layout == 8) b[i] = a[i] - b[i];
            else if (layout == 9) a[i] += b[i];
            else {
                const std::int32_t middle = std::int32_t(std::uint32_t(a[i]) << 1 | (std::uint32_t(b[i]) & 1)), side = b[i];
                a[i] = (middle + side) >> 1;
                b[i] = (middle - side) >> 1;
            }
        }
        if (index_.empty() || index_.back().frame < frame_) index_.push_back({frame_, place});
        block_ = block;
        frame_ += block;
        return true;
    }

    bool channel(std::vector<std::int32_t>& out, std::uint32_t block, unsigned width) {
        if (bits(1)) return false;
        const unsigned kind = bits(6);
        unsigned wasted = 0;
        if (bits(1)) wasted = zeros() + 1;
        if (bad_ || wasted >= width) return false;
        width -= wasted;
        if (kind == 0) std::fill_n(out.begin(), block, signed_bits(int(width)));
        else if (kind == 1) for (std::uint32_t i = 0; i < block; ++i) out[i] = signed_bits(int(width));
        else {
            const bool fixed = kind >= 8 && kind <= 12;
            const unsigned order = fixed ? kind - 8 : kind >= 32 ? kind - 31 : 99;
            if (order == 99 || order > block) return false;
            for (unsigned i = 0; i < order; ++i) out[i] = signed_bits(int(width));
            std::array<std::int32_t, 32> weight{};
            int shift = 0;
            if (fixed) {
                constexpr std::int32_t kFixed[5][4] = {{}, {1}, {2, -1}, {3, -3, 1}, {4, -6, 4, -1}};
                std::copy_n(kFixed[order], 4, weight.begin());
            } else {
                const unsigned precision = bits(4) + 1;
                shift = signed_bits(5);
                if (precision == 16 || shift < 0) return false;
                for (unsigned i = 0; i < order; ++i) weight[i] = signed_bits(int(precision));
            }
            if (!residual(out, block, order)) return false;
            for (std::uint32_t i = order; i < block; ++i) {
                std::int64_t sum = 0;
                for (unsigned k = 0; k < order; ++k) sum += std::int64_t(weight[k]) * out[i - 1 - k];
                out[i] = std::int32_t(std::uint32_t(out[i]) + std::uint32_t(sum >> shift));
            }
        }
        if (wasted) for (std::uint32_t i = 0; i < block; ++i) out[i] = std::int32_t(std::uint32_t(out[i]) << wasted);
        return !bad_;
    }

    bool residual(std::vector<std::int32_t>& out, std::uint32_t block, unsigned order) {
        const unsigned method = bits(2), parts_log = bits(4);
        if (method > 1 || (block >> parts_log) << parts_log != block || block >> parts_log < order) return false;
        const int parameter_bits = method ? 5 : 4;
        std::uint32_t i = order;
        for (std::uint32_t part = 0; part < 1u << parts_log; ++part) {
            const std::uint32_t end = (part + 1) * (block >> parts_log);
            const unsigned parameter = bits(parameter_bits);
            if (parameter == (method ? 31u : 15u)) {
                const int raw = int(bits(5));
                for (; i < end; ++i) out[i] = signed_bits(raw);
            } else for (; i < end && !bad_; ++i) {
                const std::uint32_t high = zeros(), value = high << parameter | bits(int(parameter));
                out[i] = std::int32_t(value >> 1) ^ -std::int32_t(value & 1);
            }
            if (bad_) return false;
        }
        return true;
    }

    File file_;
    std::array<std::uint8_t, 16384> input_{};
    std::size_t have_ = 0, next_ = 0;
    std::uint64_t from_ = 0, bit_ = 0, frame_ = 0;
    int held_ = 0;
    bool bad_ = false;
    std::uint32_t channels_ = 0, bits_ = 0, block_ = 0, used_ = 0;
    std::array<std::vector<std::int32_t>, 3> samples_; // left, right, and one for any further channel
    std::vector<Place> index_;
};
} // namespace

std::unique_ptr<Decoder> open(const std::filesystem::path& path) {
    File file = open_file(path);
    if (!file) return nullptr;
    std::array<char, 12> mark{};
    if (std::fread(mark.data(), 1, mark.size(), file.get()) != mark.size() || !go(file.get(), 0)) return nullptr;
    const auto starts = [&](const char* text, std::size_t at = 0) { return !std::memcmp(mark.data() + at, text, std::strlen(text)); };
    std::unique_ptr<Decoder> decoder;
    if (starts("RIFF") && starts("WAVE", 8)) decoder = Wav::open(std::move(file));
    else if (starts("OggS")) decoder = Vorbis::open(std::move(file));
    else if (starts("fLaC") || starts("ID3")) decoder = Flac::open(std::move(file));
    if (!decoder) return nullptr;
    Loop& loop = decoder->loop;
    if (decoder->length && loop.end > decoder->length) loop.end = decoder->length;
    if (loop.end ? loop.start >= loop.end : decoder->length && loop.start >= decoder->length) loop = {};
    return decoder;
}

} // namespace lambo::music
