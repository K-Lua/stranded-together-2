#include "report.hpp"

#include <array>

#include "ini.hpp"

namespace st2 {
namespace {
constexpr std::uint64_t kMaxLog = 4u << 20;     // of each log, the end: the zip is not packed, and chats take 10 MB

bool Digit(char c) { return c >= '0' && c <= '9'; }

std::string RedactCodes(const std::string& s) {
    std::string out;
    std::size_t i = 0;
    while (i < s.size()) {
        if (i + 5 <= s.size() && SameText(std::string_view(s).substr(i, 5), "DST2-")) {
            out += "DST2-(removed)";
            while (i < s.size() && std::string_view(" \t\r\n\"'<>,").find(s[i]) == std::string_view::npos) ++i;
        } else out += s[i++];
    }
    return out;
}

// 7656119xxxxxxxxxx -> ...1234
std::string RedactAccounts(const std::string& s) {
    std::string out;
    std::size_t i = 0;
    while (i < s.size()) {
        std::size_t n = 0;
        while (i + n < s.size() && Digit(s[i + n])) ++n;
        if (n == 17 && s.compare(i, 4, "7656") == 0) out += "..." + s.substr(i + 13, 4);
        else if (n) out += s.substr(i, n);
        else { out += s[i]; n = 1; }
        i += n;
    }
    return out;
}

// C:\Users\Name\..., also with / or doubled backslashes.
std::string RedactUser(const std::string& s) {
    const auto slash = [](char c) { return c == '\\' || c == '/'; };
    std::string out;
    std::size_t i = 0;
    while (i < s.size()) {
        const bool at = i && slash(s[i - 1]) && SameText(std::string_view(s).substr(i, 5), "users") && i + 5 < s.size() && slash(s[i + 5]);
        if (!at) { out += s[i++]; continue; }
        out += s.substr(i, 5);
        i += 5;
        while (i < s.size() && slash(s[i])) out += s[i++];
        out += "(user)";
        while (i < s.size() && std::string_view("\\/\r\n\"':;*?<>|").find(s[i]) == std::string_view::npos) ++i;
    }
    return out;
}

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
void Put(std::string& o, std::uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) o += static_cast<char>(v >> 8 * i & 255); }

}  // namespace

std::string Redact(std::string text, const std::vector<std::string>& secrets) {
    text = RedactCodes(text);
    for (const std::string& s : secrets) {
        if (s.size() < 6) continue;
        for (std::size_t at = 0; (at = text.find(s, at)) != text.npos;) text.replace(at, s.size(), "(removed)");
    }
    return RedactUser(RedactAccounts(text));
}

std::string RedactIni(std::string_view text) {
    Ini ini = Ini::Parse(text);
    for (const char* key : {"secret", "token"})
        if (!ini.Get("session", key).empty()) ini.Set("session", key, "(removed)");
    return ini.Text();
}

std::string MakeZip(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string body, directory;
    for (const auto& [name, data] : files) {
        const auto size = static_cast<std::uint32_t>(data.size()), at = static_cast<std::uint32_t>(body.size());
        std::string common;             // the part both headers share
        Put(common, 20, 2);             // version
        Put(common, 0x800, 2);          // names are UTF-8
        Put(common, 0, 2);              // stored
        Put(common, 0, 2);              // time
        Put(common, 0x21, 2);           // date: 1980-01-01
        Put(common, Crc32(data), 4);
        Put(common, size, 4);
        Put(common, size, 4);
        Put(common, static_cast<std::uint32_t>(name.size()), 2);
        Put(common, 0, 2);              // extra
        Put(body, 0x04034b50, 4);
        body += common + name + data;
        Put(directory, 0x02014b50, 4);
        Put(directory, 20, 2);
        directory += common;
        Put(directory, 0, 2);           // comment
        Put(directory, 0, 2);           // disk
        Put(directory, 0, 2);
        Put(directory, 0, 4);
        Put(directory, at, 4);
        directory += name;
    }
    const auto at = static_cast<std::uint32_t>(body.size()), count = static_cast<std::uint32_t>(files.size());
    body += directory;
    Put(body, 0x06054b50, 4);
    Put(body, 0, 4);
    Put(body, count, 2);
    Put(body, count, 2);
    Put(body, static_cast<std::uint32_t>(directory.size()), 4);
    Put(body, at, 4);
    Put(body, 0, 2);
    return body;
}

fs::path MakeReport(const std::vector<ReportFolder>& from, const std::string& about, const std::vector<std::string>& secrets, const std::string& stamp) {
    std::vector<std::string> hide = secrets;
    std::vector<std::string> inis;
    for (const ReportFolder& f : from) {
        inis.push_back(ReadFile(f.instance / L"st2.ini").value_or(""));
        for (const char* key : {"secret", "token"}) hide.push_back(Ini::Parse(inis.back()).Get("session", key));
    }
    std::vector<std::pair<std::string, std::string>> files{{"about.txt", Redact(about, hide)}};
    for (std::size_t i = 0; i < from.size(); ++i) {
        const auto& [folder, instance] = from[i];
        if (!inis[i].empty()) files.emplace_back(folder + "st2.ini", Redact(RedactIni(inis[i]), hide));
        for (const char* name : {"status.json", "st2.log", "st2.prev.log"})
            if (const auto text = ReadTail(instance / name, kMaxLog)) files.emplace_back(folder + name, Redact(*text, hide));
        // Only the text beside a crash dump: the dump is a piece of the game's memory, and the secret can be in it.
        for (const fs::path& p : FilesIn(instance / L"crash"))
            if (SameText(PathText(p.extension()), ".txt"))
                if (const auto text = ReadTail(p, 256u << 10)) files.emplace_back(folder + "crash/" + PathText(p.filename()), Redact(*text, hide));
    }
    const fs::path zip = from.at(0).instance / L"reports" / Wide("st2-report-" + stamp + ".zip");
    return WriteFile(zip, MakeZip(files)) ? zip : fs::path();
}

} // namespace st2
