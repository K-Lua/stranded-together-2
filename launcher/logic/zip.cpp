// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The reader and the decoder come from the launcher of the first mod. Layouts: PKWARE's APPNOTE and RFC 1951.
#include "zip.hpp"

#include <algorithm>
#include <array>

#include "util.hpp"

namespace st2 {
namespace {

std::uint32_t Byte(std::string_view s, std::size_t at) { return static_cast<unsigned char>(s[at]); }
std::uint32_t Get2(std::string_view s, std::size_t at) { return Byte(s, at) | Byte(s, at + 1) << 8; }
std::uint32_t Get4(std::string_view s, std::size_t at) { return Get2(s, at) | Get2(s, at + 2) << 16; }

struct Code {
    std::uint16_t count[16]{}, symbols[288]{};      // how many codes of each length, and the symbols in the order of their codes

    // 0: all codes are used, above 0: some are not, below 0: there are more than fit.
    int Build(const std::uint8_t* lengths, int n) {
        std::ranges::fill(count, std::uint16_t{0});
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        int left = 1;
        for (int len = 1; len < 16; ++len) if ((left = left * 2 - count[len]) < 0) return left;
        std::uint16_t next[17]{};
        for (int len = 1; len < 16; ++len) next[len + 1] = static_cast<std::uint16_t>(next[len] + count[len]);
        for (int i = 0; i < n; ++i) if (lengths[i]) symbols[next[lengths[i]]++] = static_cast<std::uint16_t>(i);
        return left;
    }
    // Some codes may be unused only where a single code of one bit is all there is.
    bool Good(const std::uint8_t* lengths, int n) { const int left = Build(lengths, n); return left == 0 || (left > 0 && count[0] + count[1] == n); }
};

struct Decoder {
    std::string_view in;
    std::string& out;
    std::size_t max, at = 0;
    std::uint32_t bits = 0;
    int have = 0;
    bool ok = true;                                 // false: the data ended too early

    std::uint32_t Take(int n) {
        while (have < n) {
            if (at >= in.size()) { ok = false; return 0; }
            bits |= Byte(in, at++) << have;
            have += 8;
        }
        const std::uint32_t v = bits & ((1u << n) - 1);
        bits >>= n;
        have -= n;
        return v;
    }
    int Symbol(const Code& c) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= static_cast<int>(Take(1));
            if (!ok) return -1;
            const int n = c.count[len];
            if (code - first < n) return c.symbols[index + code - first];
            index += n;
            first = (first + n) * 2;
            code *= 2;
        }
        return -1;
    }
    bool Stored() {
        bits = 0;
        have = 0;
        if (in.size() - at < 4) return false;
        const std::uint32_t n = Get2(in, at);
        if (n != (~Get2(in, at + 2) & 0xFFFF) || in.size() - at - 4 < n || max - out.size() < n) return false;
        out += in.substr(at + 4, n);
        at += 4 + n;
        return true;
    }
    bool Data(const Code& literal, const Code& distance) {
        static constexpr std::uint16_t kLength[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr std::uint8_t kLengthBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr std::uint16_t kDistance[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        for (;;) {
            int s = Symbol(literal);
            if (s < 0) return false;
            if (s == 256) return true;
            if (s < 256) {
                if (out.size() >= max) return false;
                out += static_cast<char>(s);
                continue;
            }
            if ((s -= 257) >= 29) return false;
            const std::size_t n = kLength[s] + Take(kLengthBits[s]);
            if ((s = Symbol(distance)) < 0 || s >= 30) return false;
            const std::size_t back = kDistance[s] + Take(s < 4 ? 0 : s / 2 - 1);
            if (!ok || back > out.size() || max - out.size() < n) return false;
            for (std::size_t i = 0; i < n; ++i) out += out[out.size() - back];
        }
    }
    bool Fixed() {
        static const auto codes = [] {
            std::array<Code, 2> c;
            std::uint8_t lengths[288];
            for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            c[0].Build(lengths, 288);
            std::fill_n(lengths, 30, std::uint8_t{5});
            c[1].Build(lengths, 30);
            return c;
        }();
        return Data(codes[0], codes[1]);
    }
    bool Dynamic() {
        static constexpr std::uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int literals = static_cast<int>(Take(5)) + 257, distances = static_cast<int>(Take(5)) + 1, n = static_cast<int>(Take(4)) + 4;
        if (!ok || literals > 286 || distances > 30) return false;
        std::uint8_t lengths[320]{};
        for (int i = 0; i < n; ++i) lengths[kOrder[i]] = static_cast<std::uint8_t>(Take(3));
        Code code, literal, distance;
        if (!ok || code.Build(lengths, 19) != 0) return false;
        std::ranges::fill(lengths, std::uint8_t{0});
        for (int i = 0; i < literals + distances;) {
            const int s = Symbol(code);
            if (s < 0 || (s == 16 && !i)) return false;
            if (s < 16) { lengths[i++] = static_cast<std::uint8_t>(s); continue; }
            const std::uint8_t value = s == 16 ? lengths[i - 1] : std::uint8_t{0};
            int times = s == 16 ? 3 + static_cast<int>(Take(2)) : s == 17 ? 3 + static_cast<int>(Take(3)) : 11 + static_cast<int>(Take(7));
            if (!ok || times > literals + distances - i) return false;
            while (times--) lengths[i++] = value;
        }
        return lengths[256] && literal.Good(lengths, literals) && distance.Good(lengths + literals, distances) && Data(literal, distance);
    }
    bool Run() {
        for (bool last = false; !last;) {
            last = Take(1) != 0;
            const std::uint32_t kind = Take(2);
            if (!ok || !(kind == 0 ? Stored() : kind == 1 ? Fixed() : kind == 2 && Dynamic())) return false;
        }
        return true;
    }
};

// A relative path that Windows makes exactly there: no drive, no "..", no backslash, no device name, nothing it would quietly change.
bool SafeName(std::string_view name) {
    if (name.empty() || name.size() > 240) return false;
    for (const char c : name) if (c < 0x20 || c > 0x7E || std::string_view("\\:*?\"<>|").find(c) != std::string_view::npos) return false;
    for (std::size_t from = 0; from <= name.size();) {
        const std::size_t to = std::min(name.find('/', from), name.size());
        const std::string_view part = name.substr(from, to - from);
        if (part.empty() || part.back() == '.' || part.back() == ' ') return false;
        const std::string base = Lower(part.substr(0, part.find('.')));
        if (base == "con" || base == "prn" || base == "aux" || base == "nul") return false;
        if (base.size() == 4 && (base.starts_with("com") || base.starts_with("lpt")) && base[3] >= '0' && base[3] <= '9') return false;
        from = to + 1;
    }
    return true;
}

}  // namespace

std::uint32_t Crc32(std::string_view data) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t v = n;
            for (int b = 0; b < 8; ++b) v = v & 1 ? v >> 1 ^ 0xEDB88320u : v >> 1;
            t[n] = v;
        }
        return t;
    }();
    std::uint32_t c = ~0u;
    for (const char ch : data) c = table[(c ^ static_cast<unsigned char>(ch)) & 255] ^ c >> 8;
    return ~c;
}

bool Inflate(std::string_view packed, std::size_t max, std::string& out) {
    out.clear();
    return Decoder{packed, out, max}.Run();
}

std::string ZipReader::Open(std::string zip) {
    entries_.clear();
    zip_ = std::move(zip);
    const std::string_view z = zip_;
    if (z.size() > kZipPacked) return "too big";
    // The end record is the last thing in the file, but for a comment that has to reach exactly to the end.
    std::size_t end = z.npos;
    for (std::size_t back = 22; back <= z.size() && back <= 22 + 0xFFFF && end == z.npos; ++back)
        if (const std::size_t p = z.size() - back; Get4(z, p) == 0x06054b50 && Get2(z, p + 20) == back - 22) end = p;
    if (end == z.npos) return "not a zip";
    const std::uint32_t count = Get2(z, end + 10), length = Get4(z, end + 12);
    directory_ = Get4(z, end + 16);
    if (Get4(z, end + 4) || Get2(z, end + 8) != count) return "in several parts";
    if (count > kZipEntries) return "too many files";
    if (directory_ > end || length != end - directory_) return "damaged directory";         // zip64 has all ones here
    std::vector<ZipEntry> all;
    std::size_t p = directory_, total = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (end - p < 46 || Get4(z, p) != 0x02014b50) return "damaged directory";
        const std::uint32_t name = Get2(z, p + 28), more = Get2(z, p + 30) + Get2(z, p + 32);
        if (end - p < 46ull + name + more) return "damaged directory";
        ZipEntry e{std::string(z.substr(p + 46, name)), static_cast<std::uint16_t>(Get2(z, p + 10)), Get4(z, p + 16), Get4(z, p + 20), Get4(z, p + 24), Get4(z, p + 42)};
        if (Get2(z, p + 8) & (0x1 | 0x40 | 0x2000)) return "encrypted";
        if (e.method != 0 && e.method != 8) return "unknown packing";
        if (!SafeName(e.name)) return "unsafe name";
        if (std::ranges::any_of(all, [&](const ZipEntry& x) { return SameText(x.name, e.name); })) return "a name twice";
        if (e.size > kZipUnpacked || (total += e.size) > kZipUnpacked) return "too big";    // this also catches zip64
        if (e.at > directory_ || directory_ - e.at < 30) return "damaged directory";
        p += 46ull + name + more;
        all.push_back(std::move(e));
    }
    if (p != end) return "damaged directory";
    entries_ = std::move(all);
    return "";
}

bool ZipReader::Extract(const ZipEntry& e, std::string& out) const {
    const std::string_view z = zip_;
    out.clear();
    if (directory_ < 30 || e.at > directory_ - 30 || Get4(z, e.at) != 0x04034b50 || Get2(z, e.at + 8) != e.method) return false;
    const std::size_t name = Get2(z, e.at + 26), data = e.at + 30 + name + Get2(z, e.at + 28);
    if (z.substr(e.at + 30, name) != e.name || data > directory_ || directory_ - data < e.packed) return false;
    const std::string_view packed = z.substr(data, e.packed);
    if (e.method == 0) out = packed;
    else if (!Inflate(packed, e.size, out)) return false;
    return out.size() == e.size && Crc32(out) == e.crc;
}

} // namespace st2
