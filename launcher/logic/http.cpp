// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The mod's winhttp.dll lies beside the launcher, so Windows' own must not be imported by name: it is loaded from System32 and looked at
// before it is used. The mod's file would do no harm here, but it has nothing to do in this program.
#include "http.hpp"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>

namespace st2 {
namespace {

constexpr wchar_t kAgent[] = L"StrandedTogether2";      // GitHub wants a name. It gets no version, no language, no cookie

struct Api {
    fs::path path;                                      // empty: not usable
    DWORD error = 0;
    decltype(&::WinHttpOpen) Open;
    decltype(&::WinHttpConnect) Connect;
    decltype(&::WinHttpOpenRequest) OpenRequest;
    decltype(&::WinHttpSetOption) SetOption;
    decltype(&::WinHttpSetTimeouts) SetTimeouts;
    decltype(&::WinHttpSendRequest) SendRequest;
    decltype(&::WinHttpReceiveResponse) ReceiveResponse;
    decltype(&::WinHttpQueryHeaders) QueryHeaders;
    decltype(&::WinHttpReadData) ReadData;
    decltype(&::WinHttpCloseHandle) CloseHandle;
    decltype(&::WinHttpCrackUrl) CrackUrl;

    Api() {
        wchar_t file[MAX_PATH]{}, system[MAX_PATH]{};
        const HMODULE m = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) { error = GetLastError(); return; }
        std::error_code ec;
        if (!GetModuleFileNameW(m, file, MAX_PATH) || !GetSystemDirectoryW(system, MAX_PATH) || !fs::equivalent(file, fs::path(system) / L"winhttp.dll", ec)) { error = ERROR_BAD_PATHNAME; return; }
        const auto get = [&](auto& f, const char* name) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)))) != nullptr; };
        if (get(Open, "WinHttpOpen") && get(Connect, "WinHttpConnect") && get(OpenRequest, "WinHttpOpenRequest") && get(SetOption, "WinHttpSetOption") &&
            get(SetTimeouts, "WinHttpSetTimeouts") && get(SendRequest, "WinHttpSendRequest") && get(ReceiveResponse, "WinHttpReceiveResponse") &&
            get(QueryHeaders, "WinHttpQueryHeaders") && get(ReadData, "WinHttpReadData") && get(CloseHandle, "WinHttpCloseHandle") && get(CrackUrl, "WinHttpCrackUrl")) path = file;
        else error = ERROR_PROC_NOT_FOUND;
    }
};
const Api& System() { static const Api& api = *new Api; return api; }      // never taken down: a thread may still use it at the end

struct Handle {
    HINTERNET h;
    explicit Handle(HINTERNET x) : h(x) {}
    ~Handle() { if (h) System().CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

NetResult Failed(DWORD e) {
    switch (e) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: case ERROR_WINHTTP_CANNOT_CONNECT: case ERROR_WINHTTP_TIMEOUT: case ERROR_WINHTTP_CONNECTION_ERROR: return {NetError::offline, e};
    case ERROR_WINHTTP_SECURE_FAILURE: case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID: case ERROR_WINHTTP_SECURE_INVALID_CA: return {NetError::clock_or_certificate, e};
    default: return {NetError::system, e};
    }
}

struct WinHttp final : Http {
    NetResult Get(const std::string& url, std::uint64_t max, std::string& body, Progress& p) override {
        body.clear();
        p.bytes = 0;
        const Api& api = System();
        if (api.path.empty()) return {NetError::system, api.error};
        const std::wstring address = Wide(url);
        URL_COMPONENTS parts{};
        parts.dwStructSize = sizeof parts;
        parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!api.CrackUrl(address.c_str(), 0, 0, &parts)) return {NetError::system, GetLastError()};
        const std::wstring host(parts.lpszHostName, parts.dwHostNameLength), path = std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) + std::wstring(parts.lpszExtraInfo, parts.dwExtraInfoLength);
        const bool local = host == L"127.0.0.1", secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
        if (!secure && !local) return {NetError::system, ERROR_WINHTTP_UNRECOGNIZED_SCHEME};

        const Handle session(api.Open(kAgent, local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session.h) return {NetError::system, GetLastError()};
        api.SetTimeouts(session.h, 5000, 5000, 10000, 15000);
        const Handle connection(api.Connect(session.h, host.c_str(), parts.nPort, 0));
        if (!connection.h) return Failed(GetLastError());
        const Handle request(api.OpenRequest(connection.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
        if (!request.h) return Failed(GetLastError());
        // A zip of a release lies on another host of GitHub, so redirects are followed, but never from https to http.
        DWORD no_downgrade = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP, no_cookies = WINHTTP_DISABLE_COOKIES;
        if (!api.SetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &no_downgrade, sizeof no_downgrade) || !api.SetOption(request.h, WINHTTP_OPTION_DISABLE_FEATURE, &no_cookies, sizeof no_cookies))
            return {NetError::system, GetLastError()};
        if (p.cancel) return {NetError::cancelled};
        if (!api.SendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !api.ReceiveResponse(request.h, nullptr)) return Failed(GetLastError());

        DWORD status = 0, size = sizeof status;
        if (!api.QueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return Failed(GetLastError());
        if (status != 200) return {status == 403 || status == 429 ? NetError::limited : status == 404 ? NetError::not_found : NetError::server, status};
        wchar_t text[32]{};
        size = sizeof text - sizeof *text;
        const bool known = api.QueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, text, &size, WINHTTP_NO_HEADER_INDEX) != FALSE;
        const std::uint64_t total = known ? _wcstoui64(text, nullptr, 10) : 0;
        if (total > max) return {NetError::too_big};
        std::string piece(64u << 10, '\0');
        for (DWORD got = 1; got;) {
            if (p.cancel) return {NetError::cancelled};
            if (!api.ReadData(request.h, piece.data(), static_cast<DWORD>(piece.size()), &got)) return {NetError::offline, GetLastError()};
            if (body.size() + got > max) return {NetError::too_big};
            body.append(piece, 0, got);
            p.bytes = body.size();
        }
        return known && body.size() != total ? NetResult{NetError::offline} : NetResult{};
    }
};

}  // namespace

std::shared_ptr<Http> SystemHttp() { return std::make_shared<WinHttp>(); }
fs::path HttpModule() { return System().path; }

} // namespace st2
