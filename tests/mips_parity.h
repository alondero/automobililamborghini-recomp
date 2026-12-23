// Compares recovered system-library source with the ROM where the recompiler
// cannot: code that uses device registers, coprocessor 0 or the caches. A small
// VR4300 interpreter runs the original words and the compiled guest C on equal
// memory. It logs every device access, coprocessor write, cache operation and
// service call in order, each with a digest of memory at that moment, and
// compares the logs, all memory outside the stack, and the result.
// docs/system-library-source.md says what this does and does not prove.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "library_code.inc"  // tests/build_library_code.py: compiled guest bytes and the symbol tables

namespace mips {

constexpr uint32_t kRam = 0x80000000u, kRamSize = 0x00900000u, kGuestCode = 0x80801000u;
// The original's own thread stacks lie elsewhere; this one is the caller's.
constexpr uint32_t kStackTop = 0x807ff000u, kStackLow = 0x807f8000u, kReturn = 0xdead0000u;

struct Random {
    uint32_t state;
    uint32_t next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    unsigned below(unsigned n) { return (next() >> 4) % n; }
    int between(int low, int high) { return low + static_cast<int>(below(static_cast<unsigned>(high - low + 1))); }
    bool chance(unsigned percent) { return below(100) < percent; }
    uint32_t pick(std::initializer_list<uint32_t> values) { return values.begin()[below(static_cast<unsigned>(values.size()))]; }
};

// One visible action. `kind` is load/store + width for uncached or device
// addresses, "mfc0"/"mtc0"/"cache"/"tlb..."/"eret", or the called service.
struct Event {
    std::string kind;
    std::vector<uint32_t> values;
    uint64_t memory;
    bool operator==(const Event& o) const { return kind == o.kind && values == o.values && memory == o.memory; }
};

struct Machine {
    using Service = std::function<void(Machine&)>;
    std::vector<uint8_t> ram;  // big-endian, as on the console
    std::set<uint32_t> pages;  // 4 KB pages written since the last reset
    uint64_t r[32]{}, hi = 0, lo = 0;
    uint32_t f[32]{}, fcr31 = 0, cop0[32]{};
    bool condition = false, returned_by_eret = false;
    uint64_t digest = 0;
    std::vector<Event> events;
    std::map<uint32_t, Service> services;                 // calls by original address
    std::function<uint32_t(Machine&, uint32_t)> device;   // value of a device register read
    std::function<uint32_t(Machine&, int)> status;        // value of a coprocessor 0 read; default: last write
    Random random{1};
    std::map<uint32_t, std::array<bool, 2>>* outcomes = nullptr;
    uint32_t last_page = 0;
    uint32_t body_low = 0, body_high = 0;

    [[noreturn]] void stop(const char* why, uint32_t pc, uint32_t word = 0) const {
        std::fprintf(stderr, "interpreter: %s at %08x word %08x\n", why, pc, word);
        std::exit(3);
    }
    static uint64_t sign(uint32_t v) { return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v))); }
    uint32_t arg(int i) { return i < 4 ? static_cast<uint32_t>(r[4 + i]) : word(static_cast<uint32_t>(r[29]) + 4 * i); }
    // A stack address differs between two compilers, so logs only say it is one.
    static uint32_t portable(uint32_t v) { return v >= kStackLow && v < kStackTop ? 0x57ac0000u : v; }
    void log(std::string kind, std::vector<uint32_t> values) {
        for (uint32_t& v : values) v = portable(v);
        events.push_back({std::move(kind), std::move(values), digest});
    }
    // Logs a service call with `count` arguments; for use in stand-ins.
    void call(const char* name, int count) {
        std::vector<uint32_t> values;
        for (int i = 0; i < count; ++i) values.push_back(arg(i));
        log(name, values);
    }
    void result(uint32_t v) { r[2] = sign(v); }

    // Fixture access: no log entry.
    static uint32_t offset(uint32_t a) { return a & 0x1fffffffu; }
    uint32_t load(uint32_t a, int size) const {
        uint32_t v = 0;
        if (offset(a) + size > kRamSize) stop("fixture address", a);
        for (int i = 0; i < size; ++i) v = v << 8 | ram[offset(a) + i];
        return v;
    }
    static uint64_t mix(uint32_t a, uint8_t v) {
        uint64_t h = (static_cast<uint64_t>(a) << 8 | v) * 0x9e3779b97f4a7c15ull;
        return (h ^ h >> 31) * 0xbf58476d1ce4e5b9ull;
    }
    void put(uint32_t a, uint32_t v, int size) {
        if (offset(a) + size > kRamSize) stop("fixture address", a);
        if (pages.empty() || last_page != offset(a) >> 12) pages.insert(last_page = offset(a) >> 12);
        for (int i = 0; i < size; ++i) {
            const uint32_t at = offset(a) + i;
            const uint8_t next = static_cast<uint8_t>(v >> 8 * (size - 1 - i));
            if (at < offset(kStackLow) || at >= offset(kStackTop) + 0x40) digest += mix(at, next) - mix(at, ram[at]);
            ram[at] = next;
        }
    }
    uint32_t word(uint32_t a) const { return load(a, 4); }
    int half(uint32_t a) const { return static_cast<int16_t>(load(a, 2)); }
    int byte(uint32_t a) const { return static_cast<int>(load(a, 1)); }
    void set_word(uint32_t a, uint32_t v) { put(a, v, 4); }
    void set_half(uint32_t a, uint32_t v) { put(a, v, 2); }
    void set_byte(uint32_t a, uint32_t v) { put(a, v, 1); }

    static bool cached(uint32_t a) { return a >= kRam && a < kRam + kRamSize; }
    static bool uncached(uint32_t a) { return a >= 0xa0000000u && a < 0xa0000000u + kRamSize; }
    uint32_t read(uint32_t a, int size, uint32_t pc) {
        if (a & (size - 1)) stop("unaligned load", pc, a);
        if (cached(a)) return load(a, size);
        if (a < 0xa0000000u || a >= 0xc0000000u) stop("load outside memory", pc, a);
        const uint32_t v = uncached(a) ? load(a, size) : device ? device(*this, a) : 0;
        log("load" + std::to_string(size), {a, v});
        return v;
    }
    void write(uint32_t a, uint32_t v, int size, uint32_t pc) {
        if (a & (size - 1)) stop("unaligned store", pc, a);
        if (cached(a)) return put(a, v, size);
        if (a < 0xa0000000u || a >= 0xc0000000u) stop("store outside memory", pc, a);
        if (uncached(a)) put(a, v, size);
        log("store" + std::to_string(size), {a, size == 4 ? v : v & ((1u << 8 * size) - 1)});
    }

    float single(int i) const { return std::bit_cast<float>(f[i]); }
    double real(int i) const { return std::bit_cast<double>(static_cast<uint64_t>(f[i | 1]) << 32 | f[i & ~1]); }
    void set_real(int i, double v) {
        const uint64_t b = std::bit_cast<uint64_t>(v);
        f[i | 1] = static_cast<uint32_t>(b >> 32);
        f[i & ~1] = static_cast<uint32_t>(b);
    }

    static bool in_original(uint32_t pc) {
        for (const LibraryFunction& f : library_functions) if (pc >= f.original && pc < f.original + f.size) return true;
        return false;
    }
    static uint32_t original_of(uint32_t pc) {
        for (const LibraryFunction& f : library_functions) if (pc == f.guest) return f.original;
        return pc;
    }
    void run(uint32_t entry);
    bool step(uint32_t pc, uint32_t& next);
    void cop1(uint32_t i, uint32_t pc);
};

inline void Machine::cop1(uint32_t i, uint32_t pc) {
    const int fmt = i >> 21 & 31, ft = i >> 16 & 31, fs = i >> 11 & 31, fd = i >> 6 & 31, op = i & 63;
    const auto to_word = [&](double v, int mode) {
        if (mode == 0) v = std::nearbyint(v);
        else if (mode == 1) v = std::trunc(v);
        else if (mode == 2) v = std::ceil(v);
        else v = std::floor(v);
        if (!(v >= -2147483648.0 && v <= 2147483647.0)) {
            fcr31 |= 0x40;  // invalid operation; the unsigned conversions test it
            return 0x7fffffffu;
        }
        return static_cast<uint32_t>(static_cast<int32_t>(v));
    };
    if (fmt == 20) {
        const int32_t v = static_cast<int32_t>(f[fs]);
        if (op == 32) f[fd] = std::bit_cast<uint32_t>(static_cast<float>(v));
        else if (op == 33) set_real(fd, v);
        else stop("cop1.w", pc, i);
        return;
    }
    if (fmt == 21) {
        const int64_t v = static_cast<int64_t>(static_cast<uint64_t>(f[fs | 1]) << 32 | f[fs & ~1]);
        if (op == 32) f[fd] = std::bit_cast<uint32_t>(static_cast<float>(v));
        else if (op == 33) set_real(fd, static_cast<double>(v));
        else stop("cop1.l", pc, i);
        return;
    }
    if (fmt != 16 && fmt != 17) stop("cop1 format", pc, i);
    const bool wide = fmt == 17;
    const double a = wide ? real(fs) : single(fs), b = wide ? real(ft) : single(ft);
    const auto set = [&](double d, float s) {
        if (wide) set_real(fd, d);
        else f[fd] = std::bit_cast<uint32_t>(s);
    };
    const float sa = wide ? 0.0f : single(fs), sb = wide ? 0.0f : single(ft);
    switch (op) {
    case 0: set(a + b, sa + sb); break;
    case 1: set(a - b, sa - sb); break;
    case 2: set(a * b, sa * sb); break;
    case 3: set(a / b, sa / sb); break;
    case 4: set(std::sqrt(a), std::sqrt(sa)); break;
    case 5: set(std::fabs(a), std::fabs(sa)); break;
    case 6: if (wide) { const uint32_t h = f[fs | 1], l = f[fs & ~1]; f[fd | 1] = h; f[fd & ~1] = l; } else f[fd] = f[fs]; break;
    case 7: set(-a, -sa); break;
    case 12: f[fd] = to_word(a, 0); break;
    case 13: f[fd] = to_word(a, 1); break;
    case 14: f[fd] = to_word(a, 2); break;
    case 15: f[fd] = to_word(a, 3); break;
    case 32: f[fd] = std::bit_cast<uint32_t>(static_cast<float>(a)); break;
    case 33: set_real(fd, a); break;
    case 36: f[fd] = to_word(a, static_cast<int>(fcr31 & 3)); break;
    default:
        if (op < 48) stop("cop1 operation", pc, i);
        condition = ((op & 4) && a < b) || ((op & 2) && a == b) || ((op & 1) && (std::isnan(a) || std::isnan(b)));
    }
}

// Runs the instruction at pc. A branch or jump also runs its delay slot.
// Returns false when control leaves by eret.
inline bool Machine::step(uint32_t pc, uint32_t& next) {
    const uint32_t i = load(pc, 4);
    const int op = i >> 26, rs = i >> 21 & 31, rt = i >> 16 & 31, rd = i >> 11 & 31, sa = i >> 6 & 31, fn = i & 63;
    const int32_t imm = static_cast<int16_t>(i);
    const uint32_t ea = static_cast<uint32_t>(r[rs]) + static_cast<uint32_t>(imm);
    const uint32_t s = static_cast<uint32_t>(r[rs]), t = static_cast<uint32_t>(r[rt]);
    next = pc + 4;
    const auto set = [&](int d, uint64_t v) { if (d) r[d] = v; };
    const auto delay = [&] {
        uint32_t ignored;
        if (!step(pc + 4, ignored)) stop("eret in a delay slot", pc);
        if (ignored != pc + 8) stop("branch in a delay slot", pc);
    };
    const auto branch = [&](bool taken, bool likely) {
        if (outcomes && pc >= body_low && pc < body_high) (*outcomes)[pc][taken] = true;
        if (taken || !likely) delay();
        next = taken ? pc + 4 + static_cast<uint32_t>(imm * 4) : pc + 8;
    };
    const int64_t ls = static_cast<int64_t>(r[rs]), lt = static_cast<int64_t>(r[rt]);
    switch (op) {
    case 0:
        switch (fn) {
        case 0: set(rd, sign(t << sa)); break;
        case 2: set(rd, sign(t >> sa)); break;
        case 3: set(rd, sign(static_cast<uint32_t>(static_cast<int32_t>(t) >> sa))); break;
        case 4: set(rd, sign(t << (s & 31))); break;
        case 6: set(rd, sign(t >> (s & 31))); break;
        case 7: set(rd, sign(static_cast<uint32_t>(static_cast<int32_t>(t) >> (s & 31)))); break;
        case 8: delay(); next = s; break;
        case 9: set(rd, sign(pc + 8)); delay(); next = s; break;
        case 13: stop("break", pc, i);
        case 15: break;
        case 16: set(rd, hi); break;
        case 17: hi = r[rs]; break;
        case 18: set(rd, lo); break;
        case 19: lo = r[rs]; break;
        case 20: set(rd, r[rt] << (s & 63)); break;
        case 22: set(rd, r[rt] >> (s & 63)); break;
        case 23: set(rd, static_cast<uint64_t>(lt >> (s & 63))); break;
        case 24: { const int64_t p = static_cast<int64_t>(static_cast<int32_t>(s)) * static_cast<int32_t>(t);
            lo = sign(static_cast<uint32_t>(p)); hi = sign(static_cast<uint32_t>(p >> 32)); break; }
        case 25: { const uint64_t p = static_cast<uint64_t>(s) * t;
            lo = sign(static_cast<uint32_t>(p)); hi = sign(static_cast<uint32_t>(p >> 32)); break; }
        case 26: if (!t) stop("division by zero", pc);
            lo = sign(static_cast<uint32_t>(static_cast<int64_t>(static_cast<int32_t>(s)) / static_cast<int32_t>(t)));
            hi = sign(static_cast<uint32_t>(static_cast<int64_t>(static_cast<int32_t>(s)) % static_cast<int32_t>(t))); break;
        case 27: if (!t) stop("division by zero", pc);
            lo = sign(s / t); hi = sign(s % t); break;
        case 28: { const __int128 p = static_cast<__int128>(ls) * lt; lo = static_cast<uint64_t>(p); hi = static_cast<uint64_t>(p >> 64); break; }
        case 29: { const unsigned __int128 p = static_cast<unsigned __int128>(r[rs]) * r[rt];
            lo = static_cast<uint64_t>(p); hi = static_cast<uint64_t>(p >> 64); break; }
        case 30: if (!lt || (ls == INT64_MIN && lt == -1)) stop("ddiv", pc);
            lo = static_cast<uint64_t>(ls / lt); hi = static_cast<uint64_t>(ls % lt); break;
        case 31: if (!r[rt]) stop("ddivu", pc);
            { const uint64_t n = r[rs], d = r[rt]; lo = n / d; hi = n % d; } break;
        case 32: case 33: set(rd, sign(s + t)); break;
        case 34: case 35: set(rd, sign(s - t)); break;
        case 36: set(rd, r[rs] & r[rt]); break;
        case 37: set(rd, r[rs] | r[rt]); break;
        case 38: set(rd, r[rs] ^ r[rt]); break;
        case 39: set(rd, ~(r[rs] | r[rt])); break;
        case 42: set(rd, ls < lt); break;
        case 43: set(rd, r[rs] < r[rt]); break;
        case 44: case 45: set(rd, r[rs] + r[rt]); break;
        case 46: case 47: set(rd, r[rs] - r[rt]); break;
        // Traps guard divisions; the ones that would fire are not compared.
        case 52: if (r[rs] == r[rt]) stop("trap", pc, i); break;
        case 56: set(rd, r[rt] << sa); break;
        case 58: set(rd, r[rt] >> sa); break;
        case 59: set(rd, static_cast<uint64_t>(lt >> sa)); break;
        case 60: set(rd, r[rt] << (sa + 32)); break;
        case 62: set(rd, r[rt] >> (sa + 32)); break;
        case 63: set(rd, static_cast<uint64_t>(lt >> (sa + 32))); break;
        default: stop("special", pc, i);
        }
        break;
    case 1: {
        const bool negative = ls < 0;
        if (rt & 0x10) set(31, sign(pc + 8));
        if ((rt & ~0x13) != 0) stop("regimm", pc, i);
        branch((rt & 1) ? !negative : negative, (rt & 2) != 0);
        break;
    }
    case 2: case 3:
        if (op == 3) set(31, sign(pc + 8));
        delay();
        next = (pc & 0xf0000000u) | (i & 0x03ffffffu) << 2;
        break;
    case 4: case 20: branch(r[rs] == r[rt], op == 20); break;
    case 5: case 21: branch(r[rs] != r[rt], op == 21); break;
    case 6: case 22: branch(ls <= 0, op == 22); break;
    case 7: case 23: branch(ls > 0, op == 23); break;
    case 8: case 9: set(rt, sign(ea)); break;
    case 10: set(rt, ls < imm); break;
    case 11: set(rt, r[rs] < static_cast<uint64_t>(static_cast<int64_t>(imm))); break;
    case 12: set(rt, r[rs] & (i & 0xffff)); break;
    case 13: set(rt, r[rs] | (i & 0xffff)); break;
    case 14: set(rt, r[rs] ^ (i & 0xffff)); break;
    case 15: set(rt, sign(i << 16)); break;
    case 16:
        if (rs == 0) {
            const uint32_t v = status ? status(*this, rd) : cop0[rd];
            log("mfc0", {static_cast<uint32_t>(rd), v});
            set(rt, sign(v));
        } else if (rs == 4) {
            cop0[rd] = t;
            log("mtc0", {static_cast<uint32_t>(rd), t});
        } else if (rs == 16 && fn == 24) {
            log("eret", {});
            returned_by_eret = true;
            return false;
        } else if (rs == 16 && (fn == 1 || fn == 2 || fn == 6 || fn == 8)) {
            log(fn == 1 ? "tlbr" : fn == 2 ? "tlbwi" : fn == 6 ? "tlbwr" : "tlbp", {});
        } else stop("cop0", pc, i);
        break;
    case 17:
        if (rs == 0) set(rt, sign(f[rd]));
        else if (rs == 1) set(rt, static_cast<uint64_t>(f[rd | 1]) << 32 | f[rd & ~1]);
        else if (rs == 4) f[rd] = t;
        else if (rs == 5) { f[rd | 1] = static_cast<uint32_t>(r[rt] >> 32); f[rd & ~1] = t; }
        else if (rs == 2) { log("cfc1", {static_cast<uint32_t>(rd)}); set(rt, sign(fcr31)); }
        else if (rs == 6) { log("ctc1", {static_cast<uint32_t>(rd), t}); fcr31 = t; }
        else if (rs == 8) branch((rt & 1) ? condition : !condition, (rt & 2) != 0);
        else cop1(i, pc);
        break;
    case 24: case 25: set(rt, r[rs] + static_cast<uint64_t>(static_cast<int64_t>(imm))); break;
    case 32: set(rt, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(read(ea, 1, pc))))); break;
    case 33: set(rt, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(read(ea, 2, pc))))); break;
    case 34: { const int n = ea & 3; const uint32_t v = read(ea & ~3u, 4, pc);
        set(rt, sign(n ? (v << 8 * n) | (t & ((1u << 8 * n) - 1)) : v)); break; }
    case 35: set(rt, sign(read(ea, 4, pc))); break;
    case 36: set(rt, read(ea, 1, pc)); break;
    case 37: set(rt, read(ea, 2, pc)); break;
    case 38: { const int n = 3 - static_cast<int>(ea & 3); const uint32_t v = read(ea & ~3u, 4, pc);
        set(rt, sign(n ? (v >> 8 * n) | (t & ~(0xffffffffu >> 8 * n)) : v)); break; }
    case 39: set(rt, read(ea, 4, pc)); break;
    case 40: write(ea, t & 0xff, 1, pc); break;
    case 41: write(ea, t & 0xffff, 2, pc); break;
    case 42: { const int n = ea & 3; const uint32_t v = read(ea & ~3u, 4, pc);
        write(ea & ~3u, n ? (t >> 8 * n) | (v & ~(0xffffffffu >> 8 * n)) : t, 4, pc); break; }
    case 43: write(ea, t, 4, pc); break;
    case 46: { const int n = 3 - static_cast<int>(ea & 3); const uint32_t v = read(ea & ~3u, 4, pc);
        write(ea & ~3u, n ? (t << 8 * n) | (v & ((1u << 8 * n) - 1)) : t, 4, pc); break; }
    case 47: log("cache", {static_cast<uint32_t>(rt), ea}); break;
    case 49: f[rt] = read(ea, 4, pc); break;
    case 53: f[rt | 1] = read(ea, 4, pc); f[rt & ~1] = read(ea + 4, 4, pc); break;
    case 55: { const uint64_t h = read(ea, 4, pc); set(rt, h << 32 | read(ea + 4, 4, pc)); break; }
    case 57: write(ea, f[rt], 4, pc); break;
    case 61: write(ea, f[rt | 1], 4, pc); write(ea + 4, f[rt & ~1], 4, pc); break;
    case 63: write(ea, static_cast<uint32_t>(r[rt] >> 32), 4, pc); write(ea + 4, t, 4, pc); break;
    default: stop("operation", pc, i);
    }
    return true;
}

inline void Machine::run(uint32_t entry) {
    uint32_t pc = entry;
    for (uint64_t steps = 0; pc != kReturn; ++steps) {
        if (steps > 50'000'000) stop("no end", pc);
        // A stand-in answers for a call that leaves the code under test. Either
        // version may name a function of the same source file by its own address.
        const bool original = pc >= kRam && pc < kGuestCode;
        const auto found = services.find(original ? pc : original_of(pc));
        if (found != services.end() && pc != entry) {
            found->second(*this);
            pc = static_cast<uint32_t>(r[31]);
            continue;
        }
        if (original && !in_original(pc)) stop("call to an address with no stand-in", pc);
        uint32_t next;
        if (!step(pc, next)) return;
        pc = next;
    }
}

enum Result { kNoResult = 0, kInteger = 1, kPair = 2, kFloat = 3, kDouble = 4 };
using Configure = std::function<std::vector<uint32_t>(Machine&, Random&, unsigned)>;

struct Suite {
    std::vector<uint8_t> base;
    explicit Suite(int argc, char** argv) {
        if (argc != 2) { std::cerr << "usage: " << argv[0] << " ROM\n"; std::exit(2); }
        std::ifstream stream(argv[1], std::ios::binary);
        std::vector<uint8_t> rom((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        if (rom.size() < 0x200000) { std::cerr << "Missing or short ROM\n"; std::exit(2); }
        base.assign(kRamSize, 0);
        std::copy_n(rom.begin() + 0x1000, 0x98000 - 0x400, base.begin() + 0x400);  // the program and its data
        std::copy_n(library_code, sizeof(library_code), base.begin() + (kGuestCode - kRam));
    }

    // Runs `cases` on both versions. Every conditional branch of the original
    // must go both ways, except the outcomes in `unreachable` (address, +1 = taken).
    int compare(const char* name, unsigned cases, const Configure& configure,
                const std::set<uint32_t>& unreachable = {}, int result = kNoResult) const {
        const LibraryFunction* function = nullptr;
        for (const LibraryFunction& f : library_functions) if (!std::strcmp(f.name, name)) function = &f;
        if (!function) { std::cerr << name << ": not in the library table\n"; return 1; }
        std::map<uint32_t, std::array<bool, 2>> outcomes;
        size_t total = 0;
        Machine sides[2];
        for (Machine& m : sides) {
            m.body_low = function->original;
            m.body_high = function->original + function->size;
            m.ram = base;
        }
        sides[0].outcomes = &outcomes;
        for (unsigned index = 0; index < cases; ++index) {
            for (int side = 0; side < 2; ++side) {
                Machine& m = sides[side];
                const auto counts = m.outcomes;
                std::vector<uint8_t> memory = std::move(m.ram);
                const std::set<uint32_t> written = std::move(m.pages);
                m = Machine{};
                m.outcomes = counts;
                m.body_low = function->original;
                m.body_high = function->original + function->size;
                for (uint32_t page : written) std::copy_n(&base[page << 12], 0x1000, &memory[page << 12]);
                m.ram = std::move(memory);
                Random random{0x6d2b79f5u ^ (index * 2654435761u + 1u)};
                m.r[29] = Machine::sign(kStackTop);
                m.r[31] = Machine::sign(kReturn);
                const std::vector<uint32_t> arguments = configure(m, random, index);
                for (size_t i = 0; i < arguments.size(); ++i) {
                    if (i < 4) m.r[4 + i] = Machine::sign(arguments[i]);
                    else m.set_word(kStackTop + 4 * static_cast<uint32_t>(i), arguments[i]);
                }
                m.random = random;
                m.digest = 0;
                m.events.clear();
                m.run(side ? function->guest : function->original);
            }
            const Machine &a = sides[0], &b = sides[1];
            total += a.events.size();
            const auto value = [&](const Machine& m) -> uint64_t {
                switch (result) {
                case kInteger: return static_cast<uint32_t>(m.r[2]);
                case kPair: return m.r[2] << 32 | static_cast<uint32_t>(m.r[3]);
                case kFloat: return m.f[0];
                case kDouble: return static_cast<uint64_t>(m.f[1]) << 32 | m.f[0];
                default: return 0;
                }
            };
            bool same = value(a) == value(b) && a.events == b.events;
            if (value(a) != value(b))
                std::cerr << std::hex << "result: original=" << value(a) << " guest=" << value(b) << std::dec << '\n';
            for (size_t i = 0; i < std::max(a.events.size(), b.events.size()); ++i) {
                if (i < a.events.size() && i < b.events.size() && a.events[i] == b.events[i]) continue;
                for (const Machine* m : {&a, &b}) {
                    std::cerr << (m == &a ? "original" : "guest   ") << " event " << i << ": ";
                    if (i < m->events.size()) {
                        std::cerr << m->events[i].kind << std::hex;
                        for (uint32_t v : m->events[i].values) std::cerr << ' ' << v;
                        std::cerr << " memory=" << m->events[i].memory << std::dec;
                    }
                    std::cerr << '\n';
                }
                break;
            }
            int shown = 0;
            const auto differ = [&](uint32_t low, uint32_t high) {
                if (!std::memcmp(&a.ram[low], &b.ram[low], high - low)) return;
                same = false;
                for (uint32_t i = low; i < high && shown < 12; i += 4)
                    if (std::memcmp(&a.ram[i], &b.ram[i], 4)) {
                        std::fprintf(stderr, "RAM %08x original=%08x guest=%08x\n", kRam + i, a.word(kRam + i), b.word(kRam + i));
                        ++shown;
                    }
            };
            // Every other page still equals the common base. Both stack ends are page aligned.
            std::set<uint32_t> written = a.pages;
            written.insert(b.pages.begin(), b.pages.end());
            for (uint32_t page : written) {
                const uint32_t low = page << 12;
                if (kRam + low >= kStackLow && kRam + low < kStackTop) continue;
                differ(low + (kRam + low == kStackTop ? 0x40 : 0), low + 0x1000);
            }
            if (!same) { std::cerr << name << " mismatch in case " << index << '\n'; return 1; }
        }
        int missing = 0, checked = 0;
        for (uint32_t pc = function->original; pc < function->original + function->size; pc += 4) {
            const uint32_t i = sides[0].word(pc), op = i >> 26;
            const bool conditional = op == 1 || (op >= 5 && op <= 7) || (op >= 20 && op <= 23) ||
                (op == 4 && (i >> 16 & 0x3ff) != 0) || (op == 17 && (i >> 21 & 31) == 8);
            if (!conditional) continue;
            for (uint32_t taken = 0; taken < 2; ++taken, ++checked) {
                const bool listed = unreachable.count(pc + taken) != 0;
                if (outcomes[pc][taken] != listed) continue;
                std::cerr << name << (listed ? ": reached an outcome listed as unreachable: " : ": no case reaches branch outcome ")
                          << std::hex << pc << std::dec << (taken ? " taken" : " not taken") << '\n';
                ++missing;
            }
        }
        if (missing) return 1;
        std::cout << name << " parity passed: " << cases << " cases, " << total << " ordered events, "
                  << checked - static_cast<int>(unreachable.size()) << " branch outcomes\n";
        return 0;
    }

};

}  // namespace mips
