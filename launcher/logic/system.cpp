// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "system.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <map>

namespace st2 {

void RandomBytes(std::uint8_t* out, std::size_t n) {
    if (BCryptGenRandom(nullptr, out, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) std::abort();  // never a guessable secret
}

static std::optional<std::uint32_t> Look(const wchar_t* exe_name) {
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return std::nullopt;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    std::uint32_t pid = 0;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !pid; ok = Process32NextW(snap, &e))
        if (_wcsicmp(e.szExeFile, exe_name) == 0) pid = e.th32ProcessID;
    if (!pid && GetLastError() != ERROR_NO_MORE_FILES) { CloseHandle(snap); return std::nullopt; }
    CloseHandle(snap);
    return pid;
}
std::uint32_t FindProcess(const wchar_t* exe_name) { return Look(exe_name).value_or(0); }
std::optional<bool> ProgramRuns(const wchar_t* exe_name) {
    const auto pid = Look(exe_name);
    return pid ? std::optional(*pid != 0) : std::nullopt;
}

bool ProcessRuns(std::uint32_t pid, const fs::path& exe) {
    const HANDLE h = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid) : nullptr;
    if (!h) return false;
    wchar_t path[2048];
    DWORD n = 2048;
    std::error_code ec;
    const bool runs = WaitForSingleObject(h, 0) == WAIT_TIMEOUT && QueryFullProcessImageNameW(h, 0, path, &n) && fs::equivalent(path, exe, ec);
    CloseHandle(h);
    return runs;
}

std::uint32_t StartProgram(const fs::path& exe, const std::wstring& arguments, const std::vector<std::pair<std::wstring, std::wstring>>& env, void** keep) {
    struct NoCase { bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; } };
    std::map<std::wstring, std::wstring, NoCase> vars;
    if (wchar_t* all = GetEnvironmentStringsW()) {
        for (const wchar_t* p = all; *p; p += wcslen(p) + 1) {
            const std::wstring v = p;
            const std::size_t eq = v.find(L'=', 1);          // "=C:=C:\..." is a name too
            if (eq != v.npos) vars[v.substr(0, eq)] = v.substr(eq + 1);
        }
        FreeEnvironmentStringsW(all);
    }
    for (const auto& [k, v] : env) vars[k] = v;
    std::wstring block;
    for (const auto& [k, v] : vars) block += k + L'=' + v + L'\0';
    block += L'\0';

    std::wstring command = L"\"" + exe.native() + L"\" " + arguments;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    const std::wstring dir = exe.parent_path().native();
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT, block.data(), dir.c_str(), &si, &pi)) return 0;
    CloseHandle(pi.hThread);
    if (keep) *keep = pi.hProcess;
    else CloseHandle(pi.hProcess);
    return pi.dwProcessId;
}

std::uint64_t FreeCommit() {
    MEMORYSTATUSEX m{sizeof m};
    return GlobalMemoryStatusEx(&m) ? m.ullAvailPageFile : ~0ull;
}

std::vector<LanAddress> LanAddresses() {
    ULONG size = 32768;
    std::vector<std::uint8_t> buffer(size);
    auto* first = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG r = GetAdaptersAddresses(AF_INET, flags, nullptr, first, &size);
    if (r == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        first = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        r = GetAdaptersAddresses(AF_INET, flags, nullptr, first, &size);
    }
    std::vector<LanAddress> with_gateway, others;
    if (r != NO_ERROR) return {};
    for (const auto* a = first; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (const auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            char ip[INET_ADDRSTRLEN]{};
            const auto* in = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
            inet_ntop(AF_INET, &in->sin_addr, ip, sizeof ip);
            if (std::string_view(ip).starts_with("169.254.")) continue;     // no network behind it
            (a->FirstGatewayAddress ? with_gateway : others).push_back({ip, Utf8(a->FriendlyName)});
        }
    }
    with_gateway.insert(with_gateway.end(), others.begin(), others.end());
    return with_gateway;
}

std::string Signer(const fs::path& file) {
    WINTRUST_FILE_INFO info{};
    info.cbStruct = sizeof info;
    info.pcwszFilePath = file.c_str();
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_DATA data{};
    data.cbStruct = sizeof data;
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &info;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    const HWND nobody = static_cast<HWND>(INVALID_HANDLE_VALUE);
    wchar_t subject[1024]{};
    if (WinVerifyTrust(nobody, &action, &data) == ERROR_SUCCESS)
        if (CRYPT_PROVIDER_DATA* from = WTHelperProvDataFromStateData(data.hWVTStateData))
            if (CRYPT_PROVIDER_SGNR* by = WTHelperGetProvSignerFromChain(from, 0, FALSE, 0))
                if (CRYPT_PROVIDER_CERT* cert = WTHelperGetProvCertFromChain(by, 0))
                    CertNameToStrW(X509_ASN_ENCODING, &cert->pCert->pCertInfo->Subject, CERT_X500_NAME_STR, subject, 1024);
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nobody, &action, &data);
    return Utf8(subject);
}

static fs::path Known(const KNOWNFOLDERID& id) {
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    return out;
}
fs::path DocumentsFolder() { return Known(FOLDERID_Documents); }
fs::path LocalAppData() { return Known(FOLDERID_LocalAppData); }

fs::path OwnFolder() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return fs::path(path).parent_path();
}

} // namespace st2
