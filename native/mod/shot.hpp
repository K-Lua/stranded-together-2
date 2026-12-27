// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A picture of the running game, also on a desktop nobody sees: read back from the swapchain when a frame is presented.
#include "common.hpp"
namespace st2::shot {
bool Setup();
void Take(const std::wstring& path);   // .bmp; done with a later frame
int Done();                            // pictures written so far
}
