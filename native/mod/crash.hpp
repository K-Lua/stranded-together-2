#pragma once
// Our own crash report: a small dump and a text beside the log. Nothing is sent anywhere.
namespace st2::crash {
void Install();   // after the game installed its own handlers
}
