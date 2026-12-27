// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// One thing: getting a file from the internet into memory. Behind an interface, so that tests need no network.
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "util.hpp"

namespace st2 {

enum class NetError { none, offline, clock_or_certificate, limited, not_found, server, too_big, cancelled, system };
struct NetResult {
    NetError what = NetError::none;
    std::uint32_t number = 0;               // Windows' error or the HTTP status, for the log
};
struct Progress { std::atomic<std::uint64_t> bytes{0}; std::atomic<bool> cancel{false}; };

struct Http {
    virtual ~Http() = default;
    virtual NetResult Get(const std::string& url, std::uint64_t max, std::string& body, Progress& p) = 0;
};
// Windows' own winhttp.dll. https only, but for 127.0.0.1. It is loaded with the first Get.
std::shared_ptr<Http> SystemHttp();
fs::path HttpModule();                      // which file that is; empty: it could not be loaded

} // namespace st2
