// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The problem report: one zip with the logs, the status and the settings. No saves, no secrets, no account numbers.
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util.hpp"

namespace st2 {

// Removes join codes, the given secrets, account numbers (all but the last four digits) and the Windows user name in paths.
std::string Redact(std::string text, const std::vector<std::string>& secrets);
std::string RedactIni(std::string_view ini);                                         // also empties secret= and token=
std::string MakeZip(const std::vector<std::pair<std::string, std::string>>& files);  // stored, not compressed

struct ReportFolder { std::string name; fs::path instance; };      // name: goes before its files in the zip, "" or "test-host/"
// Writes <first instance>\reports\st2-report-<stamp>.zip. `about` goes in as about.txt. Empty: it failed (LastErrorText).
fs::path MakeReport(const std::vector<ReportFolder>& from, const std::string& about, const std::vector<std::string>& secrets, const std::string& stamp);

} // namespace st2
