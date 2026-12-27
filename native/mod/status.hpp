// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include "common.hpp"
namespace st2::status {
std::string Make();       // the whole of status.json
void Frame(double tick_ms);
}
