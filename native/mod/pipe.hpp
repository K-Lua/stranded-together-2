// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The control pipe (test runs): one command per line, one line of JSON back. Commands run on the game's thread.
#include "common.hpp"
namespace st2::pipe {
void Start();      // if test.pipe is set
void Frame();      // game thread: answers what is waiting
void Stop();
std::string Run(const std::string& line);
}
