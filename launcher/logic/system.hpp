// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The few things we ask Windows for.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "util.hpp"

namespace st2 {

void RandomBytes(std::uint8_t* out, std::size_t n);

std::uint32_t FindProcess(const wchar_t* exe_name);                        // 0: not running
std::optional<bool> ProgramRuns(const wchar_t* exe_name);                  // nullopt: Windows does not say
bool ProcessRuns(std::uint32_t pid, const fs::path& exe);                  // this process number, and really this program
// Starts a program with our environment plus `env`. 0: it did not start (LastErrorText says why). `keep`: the caller gets the handle and closes it.
std::uint32_t StartProgram(const fs::path& exe, const std::wstring& arguments, const std::vector<std::pair<std::wstring, std::wstring>>& env, void** keep = nullptr);
std::uint64_t FreeCommit();                                                // bytes that programs can still ask for: memory and page file

struct LanAddress { std::string ip, adapter; };
std::vector<LanAddress> LanAddresses();                                    // the most likely one first

// Who signed a program: the subject of its certificate, when Windows accepts the signature. Empty: not signed, or not to be trusted.
// Nothing is asked over the network.
std::string Signer(const fs::path& file);

fs::path DocumentsFolder();
fs::path LocalAppData();
fs::path OwnFolder();                                                      // where the launcher is

} // namespace st2
