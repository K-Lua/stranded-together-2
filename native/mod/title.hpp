#pragma once
#include <string>
// The title menu. It is no place of its own: the newest save is loaded already and one state bit holds it behind the menu.
namespace st2::title {
bool Setup();
void Frame();
void Start(const std::string& how);   // as soon as the menu is there
bool Ready();      // the menu is on the screen
bool Continue();   // what choosing "Continue" does
bool Leave();      // what choosing a save does before that save is asked for
}
