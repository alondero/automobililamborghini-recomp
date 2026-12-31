// The player's own music: decoders, loop points, fades and damaged files (docs/music.md).
#include "lambo_music_stream.h"
#include "music_fixtures.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <string>
#include <thread>
#include <vector>

using namespace lambo::music;
namespace fs = std::filesystem;

static thread_local bool counting = false;
static std::size_t allocations = 0;
#if defined(__GNUC__)
__attribute__((noinline))
#endif
void* operator new(std::size_t size) {
    if (counting) ++allocations;
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}
#if defined(__GNUC__)
__attribute__((noinline))
#endif
void operator delete(void* memory) noexcept { std::free(memory); }
#if defined(__GNUC__)
__attribute__((noinline))
#endif
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {
constexpr double kPi = 3.14159265358979;
fs::path folder;
[[noreturn]] void fail(const std::string& what) { std::fprintf(stderr, "FAIL %s\n", what.c_str()); std::exit(1); }
void require(bool condition, const char* what) { if (!condition) fail(what); }

fs::path write(const char* name, const void* data, std::size_t bytes) {
    std::ofstream(folder / name, std::ios::binary).write(static_cast<const char*>(data), std::streamsize(bytes));
    return folder / name;
}
void put(std::vector<unsigned char>& out, std::uint32_t value, int bytes) { for (int i = 0; i < bytes; ++i) out.push_back((unsigned char)(value >> (8 * i))); }
// A stereo file of 16 bits whose left channel counts its frames and whose right is a constant.
int ramp(std::uint64_t frame) { return int(frame % 20000) - 10000; }
std::vector<unsigned char> ramp_wav(std::uint32_t frames, std::uint32_t rate = 48000, std::uint32_t loop_start = 0, std::uint32_t loop_last = 0) {
    std::vector<unsigned char> out;
    const auto text = [&](const char* t) { out.insert(out.end(), t, t + 4); };
    text("RIFF"); put(out, 36 + frames * 4 + (loop_last ? 68 : 0), 4); text("WAVE");
    text("fmt "); put(out, 16, 4); put(out, 1, 2); put(out, 2, 2); put(out, rate, 4); put(out, rate * 4, 4); put(out, 4, 2); put(out, 16, 2);
    if (loop_last) {
        text("smpl"); put(out, 60, 4);
        for (std::uint32_t value : {0u, 0u, 0u, 60u, 0u, 0u, 0u, 1u, 0u, 0u, 0u, loop_start, loop_last, 0u, 0u}) put(out, value, 4);
    }
    text("data"); put(out, frames * 4, 4);
    for (std::uint32_t i = 0; i < frames; ++i) { put(out, std::uint32_t(ramp(i)), 2); put(out, 5000, 2); }
    return out;
}
fs::path write(const char* name, const std::vector<unsigned char>& data) { return write(name, data.data(), data.size()); }

// Plays in real pieces, and waits for the worker as an audio device would.
std::vector<std::int16_t> listen(Player& player, std::size_t frames, std::uint32_t rate = 48000) {
    std::vector<std::int16_t> out(frames * 2);
    for (std::size_t at = 0; at < frames; at += 512) {
        player.mix(out.data() + 2 * at, std::min<std::size_t>(512, frames - at), rate);
        if (at % 16384 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(70));
    }
    return out;
}
double tone(const std::vector<float>& stereo, int channel, double hertz, double rate) {
    double re = 0, im = 0;
    const std::size_t frames = stereo.size() / 2;
    for (std::size_t i = 0; i < frames; ++i) {
        re += stereo[2 * i + std::size_t(channel)] * std::cos(2 * kPi * hertz * double(i) / rate);
        im += stereo[2 * i + std::size_t(channel)] * std::sin(2 * kPi * hertz * double(i) / rate);
    }
    return 2 * std::hypot(re, im) / double(frames);
}
std::vector<float> all(Decoder& decoder) {
    std::vector<float> out, piece(1000);
    while (const std::size_t got = decoder.read(piece.data(), 500)) out.insert(out.end(), piece.begin(), piece.begin() + std::ptrdiff_t(2 * got));
    return out;
}
// The kinds of damage a download or a disk can do. None may crash, hang or read outside the file.
void damage(const char* name, const unsigned char* data, std::size_t size) {
    std::uint32_t random = 12345;
    for (int i = 0; i < 150; ++i) {
        std::vector<unsigned char> bytes(data, data + size);
        const auto next = [&] { random = random * 1664525 + 1013904223; return random >> 8; };
        if (i % 2) bytes.resize(next() % size);
        else for (int k = 0; k < 1 + i % 7; ++k) bytes[next() % size] = (unsigned char)next();
        const fs::path path = write(name, bytes);
        if (const auto decoder = open(path)) {
            std::vector<float> piece(8192);
            for (int k = 0; k < 40 && decoder->read(piece.data(), 4096); ++k)
                for (float value : piece) require(value > -9 && value < 9, "damage makes no bad numbers");
            decoder->seek(decoder->loop.start);
            decoder->read(piece.data(), 4096);
        }
    }
}
}

int main(int argc, char** argv) {
    if (argc == 3) { // compares two files, for a check against another decoder
        const auto a = open(argv[1]), b = open(argv[2]);
        require(a && b && a->rate == b->rate, "both files open");
        const auto x = all(*a), y = all(*b);
        double worst = 0;
        for (std::size_t i = 0; i < std::min(x.size(), y.size()); ++i) worst = std::max(worst, double(std::abs(x[i] - y[i])));
        std::printf("%zu and %zu frames, largest difference %g\n", x.size() / 2, y.size() / 2, worst);
        return x.size() == y.size() && worst < 1e-6 ? 0 : 1;
    }
    folder = fs::temp_directory_path() / ("lambo_music_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);

    { // Each kind of file is read whole, with its marks, and seeks to the frame.
        struct { const char* name; const unsigned char* data; std::size_t size, frames; Loop loop; double slack; } files[] = {
            {"tone.flac", kToneFlac, sizeof kToneFlac, 5292, {1000, 4000}, 0.001}, {"tone.ogg", kToneOgg, sizeof kToneOgg, 13230, {2000, 10000}, 0.03}};
        for (const auto& file : files) {
            const auto decoder = open(write(file.name, file.data, file.size));
            require(decoder && decoder->rate == 44100 && decoder->length == file.frames, "the file opens");
            require(decoder->loop.start == file.loop.start && decoder->loop.end == file.loop.end, "with its loop marks");
            const auto sound = all(*decoder);
            require(sound.size() == file.frames * 2, "every frame is read");
            require(std::abs(tone(sound, 0, 441, 44100) - 0.5) < file.slack + 0.01 && std::abs(tone(sound, 1, 882, 44100) - 0.4) < file.slack + 0.01, "the tones are right");
            for (std::uint64_t frame : {std::uint64_t(0), std::uint64_t(1000), std::uint64_t(4097), std::uint64_t(file.frames - 5)}) {
                float two[4];
                require(decoder->seek(frame) && decoder->read(two, 2) == 2, "seeks");
                require(std::abs(two[0] - sound[2 * frame]) < 1e-4 && std::abs(two[3] - sound[2 * frame + 3]) < 1e-4, "to the exact frame");
            }
            require(!decoder->seek(file.frames + 1), "not past the end");
        }
        const auto wav = open(write("ramp.wav", ramp_wav(30000, 48000, 5000, 19999)));
        require(wav && wav->length == 30000 && wav->loop.start == 5000 && wav->loop.end == 20000, "a WAV's sampler loop");
        const auto sound = all(*wav);
        for (std::uint64_t i = 0; i < 30000; i += 77) require(std::lround(sound[2 * i] * 32768) == ramp(i), "WAV samples are exact");
    }
    { // At the file's own rate the sound is the file, and the loop is exact to the frame.
        Player player;
        player.set_gain(1);
        require(player.play({folder / "ramp.wav", {}, {}, 1}) && player.playing(), "plays");
        const auto out = listen(player, 100000);
        for (std::uint64_t i = 600; i < 100000; ++i) {
            const std::uint64_t frame = i < 20000 ? i : 5000 + (i - 20000) % 15000;
            if (std::abs(out[2 * i] - ramp(frame)) > 2) fail("frame " + std::to_string(i) + " is " + std::to_string(out[2 * i]) + ", not " + std::to_string(ramp(frame)));
            require(std::abs(out[2 * i + 1] - 5000) <= 1, "without a gap");
        }
        require(std::abs(out[0]) < 200, "it fades in");
        require(player.position() >= 5000 && player.position() <= 21024, "and tells its place");

        // A manifest's marks win over the file's.
        require(player.play({folder / "ramp.wav", 100, 4100, 1}), "again");
        const auto own = listen(player, 40000);
        for (std::uint64_t i = 30000; i < 39000; i += 13) require(std::abs(own[2 * i] - ramp(100 + (i - 100) % 4000)) <= 2, "own loop marks");

        // Volume is smooth, and 0 is silent.
        player.set_gain(0);
        const auto fade = listen(player, 48000);
        require(std::abs(fade[1]) > 4000 && fade[2 * 47000 + 1] == 0, "volume fades");
        player.set_gain(0.5f);
        require(std::abs(listen(player, 48000)[2 * 47000 + 1] - 2500) <= 1, "half volume");

        // Stop fades out over about half a second; a start straight after it is not stopped by it.
        player.stop();
        require(!player.playing(), "stopped");
        const auto end = listen(player, 48000);
        require(std::abs(end[1]) > 2000 && std::abs(end[2 * 10000 + 1]) > 200 && end[2 * 40000 + 1] == 0, "stop fades out");
        player.play({folder / "ramp.wav", {}, {}, 1});
        player.stop();
        player.play({folder / "ramp.wav", {}, {}, 1});
        require(std::abs(listen(player, 48000)[2 * 40000 + 1] - 2500) <= 1, "stop and start in one buffer");
        player.play({folder / "ramp.wav", {}, {}, 1});
        player.stop();
        listen(player, 48000);
        require(listen(player, 4800)[2 * 4000 + 1] == 0, "start and stop in one buffer");
    }
    { // Another rate keeps the pitch and the time.
        write("tone44.wav", ramp_wav(44100, 44100));
        Player player;
        player.set_gain(1);
        player.play({folder / "tone.ogg", 0, 13200, 1});
        const auto out = listen(player, 96000);
        std::vector<float> sound(out.begin() + 96000, out.end());
        for (float& value : sound) value /= 32767;
        require(std::abs(tone(sound, 0, 441, 48000) - 0.5) < 0.04, "441 Hz stays 441 Hz at 48000");
        require(tone(sound, 0, 480, 48000) < 0.05, "and is not 480 Hz");
    }
    { // mix() asks for no memory, waits for nobody and adds without wrap-around.
        Player player;
        player.set_gain(1);
        player.play({folder / "ramp.wav", {}, {}, 2});
        std::vector<std::int16_t> loud(9600, 32000);
        listen(player, 4800);
        counting = true;
        player.mix(loud.data(), 4800, 48000);
        counting = false;
        require(allocations == 0, "mix() requests no memory");
        require(*std::min_element(loud.begin(), loud.end()) > 0 && *std::max_element(loud.begin(), loud.end()) == 32767, "held at the top");
        // A worker that cannot keep up gives silence, and the music goes on from the same place.
        std::vector<std::int16_t> all_at_once(2 * 200000);
        player.mix(all_at_once.data(), 200000, 48000);
        require(all_at_once[2 * 199999 + 1] == 0, "nothing to play is silence");
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        require(listen(player, 4800)[2 * 4000 + 1] > 9000, "it goes on");
    }
    { // The place is of the frame just heard, while the worker writes over the oldest ones. A loop of
      // an odd length moves its pieces against the blocks. lambo_music_stream_threads watches the memory.
        Player player;
        player.set_gain(1);
        require(player.play({folder / "ramp.wav", 77, 20000, 1}), "plays");
        std::vector<std::int16_t> piece(2 * 64);
        std::uint64_t highest = 0;
        const auto start = std::chrono::steady_clock::now();
        for (std::uint64_t heard = 64; heard < 300000; heard += 64) {
            player.mix(piece.data(), 64, 48000);
            const std::uint64_t place = player.position();
            require(place <= heard && place < 20000 + 1024, "the place is in the loop");
            highest = std::max(highest, place);
            if (heard % (3 * 64) == 0) std::this_thread::sleep_until(start + std::chrono::microseconds(heard * 6));
        }
        require(highest > 18000, "and it goes on");
    }
    { // A song that gives out as the next one starts must not take that one's place.
        std::vector<unsigned char> cut(kToneFlac, kToneFlac + sizeof kToneFlac);
        cut.resize(cut.size() - 40); // the second of its two blocks, and with it the loop
        const Entry dying{write("dying.flac", cut), 5200, 5290, 1}, good{folder / "ramp.wav", {}, {}, 1};
        Player player;
        std::atomic<bool> leave{false};
        std::atomic<unsigned> mixes{0};
        std::thread device([&] {
            std::vector<std::int16_t> out(2 * 40000); // the whole of the dying song
            while (!leave) { player.mix(out.data(), 40000, 192000); ++mixes; }
        });
        const auto heard = [&](unsigned count) { for (const unsigned from = mixes; mixes - from < count;) std::this_thread::yield(); };
        bool lost = false, gave_out = false;
        for (int round = 0; round < 300 && !lost; ++round) {
            require(player.play(dying), "its beginning plays");
            for (const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(round % 60 * 10); std::chrono::steady_clock::now() < until;) {}
            require(player.play(good), "the next song plays");
            heard(3);
            lost = !player.playing();
        }
        player.play(dying);
        // The worker finds the end when it gets processor time; empty buffers do not wait for it.
        for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10); !gave_out && std::chrono::steady_clock::now() < until;) {
            heard(1);
            gave_out = !player.playing();
        }
        leave = true;
        device.join();
        require(!lost, "a song that starts stays on");
        require(gave_out, "a song that gives out is over");
    }
    { // Missing, damaged and foreign files are refused, and what plays goes on.
        Player player;
        player.set_gain(1);
        require(player.play({folder / "ramp.wav", {}, {}, 1}), "plays");
        write("text.ogg", "not a sound file at all", 23);
        write("empty.flac", "", 0);
        write("cut.wav", ramp_wav(100).data(), 44);
        for (const char* bad : {"text.ogg", "empty.flac", "missing.wav", "cut.wav"}) require(!player.play({folder / bad, {}, {}, 1}), "refused");
        require(player.playing() && listen(player, 4800)[2 * 4000 + 1] > 4900, "the song before it goes on");
        damage("broken.flac", kToneFlac, sizeof kToneFlac);
        damage("broken.ogg", kToneOgg, sizeof kToneOgg);
        const auto wav = ramp_wav(3000, 48000, 100, 2000);
        damage("broken.wav", wav.data(), 200);
        // A comment block whose first text claims to be longer than any file.
        std::vector<unsigned char> boast(kToneFlac, kToneFlac + sizeof kToneFlac);
        std::fill_n(boast.begin() + 46, 4, (unsigned char)255);
        const auto boasting = open(write("boast.flac", boast));
        require(boasting && boasting->loop.start == 0 && boasting->loop.end == 0 && boasting->length == 5292, "comments that overrun their block are passed over");
        // A song that breaks off in the middle starts again from what there is.
        std::vector<unsigned char> half(kToneFlac, kToneFlac + sizeof kToneFlac);
        std::memset(half.data() + half.size() / 2, 0, half.size() / 2);
        if (player.play({write("half.flac", half), {}, {}, 1})) listen(player, 48000);
    }
    { // The folder: names, order of kinds, and the list with its rules.
        const fs::path music = folder / "music";
        require(!find(music, kMenu), "no folder is no music");
        fs::create_directories(music / "pack");
        const auto file = [&](const char* name) { std::ofstream(music / name) << "x"; };
        file("menu.wav"); file("menu.ogg"); file("circuit-3.flac"); file("pack/a.ogg");
        require(find(music, kMenu)->file.filename() == "menu.ogg" && find(music, kCircuit + 2)->file.filename() == "circuit-3.flac", "files by name");
        require(!find(music, kResults) && !find(music, -1) && !find(music, kPlaces), "nothing for the rest");
        std::ofstream(music / "music.json") << R"({"menu": {"file": "pack/a.ogg", "loop_start": 5, "loop_end": 99, "volume": 0.5},
            "circuit-1": "pack/a.ogg", "circuit-2": "../outside.ogg", "results": {"file": "C:/x.ogg", "volume": 9}, "circuit-4": 7})";
        const auto menu = find(music, kMenu);
        require(menu && menu->file.filename() == "a.ogg" && menu->loop_start == 5 && menu->loop_end == 99 && menu->volume == 0.5f, "an entry with marks");
        require(find(music, kCircuit) && find(music, kCircuit)->file.filename() == "a.ogg", "a plain entry");
        require(!find(music, kCircuit + 1) && !find(music, kCircuit + 3), "no file outside the folder, and no nonsense");
        require(find(music, kCircuit + 2)->file.filename() == "circuit-3.flac", "names still work beside a list");
        std::ofstream(music / "music.json") << "{ broken";
        require(find(music, kMenu)->file.filename() == "menu.ogg", "a broken list is ignored");
    }
    fs::remove_all(folder);
    std::puts("PASS music stream");
}
