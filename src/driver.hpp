#pragma once

#include "app.hpp"

#include <string>

// Plays a script of keys and clicks against the real window, for tests. Input goes straight
// into Dear ImGui: it doesn't touch the mouse or keyboard. Only in builds with HOCHO_TOOLS.
//
//   open <path>            key <ctrl+shift+f>     type <text>       paste <text>
//   click <text on screen's x> <y>                move <x> <y>      ctrlclick <x> <y>
//   wait <frames>          settle (jobs and builds are done)        shot <file.bmp>
//   external <path> <text> (write a file as another program would, then come to the front)
//   line <number>         (go there in the active file)             repeat <count> <command>
//   measure <name>        (time the frames that got input, until done)     done
//   monkey <count> <seed> (random keys and clicks, checking that all stays in order)
//   close, split          (the active file, without asking)
//   memory <name>         (note how much is in use)
//   remove <path>         (delete a file as another program would)
//   expect <what> <value>  with what: file line column text modified tabs panes errors
//                          warnings exit status selection underlined hits completion hint
//                          folded picked disk rows lines preview
//   # a comment

// Read a script. Returns false if it can't be read.
bool driver_start(const std::string& script, const std::string& report);

// Before each ImGui::NewFrame: put in the next input.
void driver_update(AppState& state);

// After each frame: how long all of its work took, without waiting for the screen.
void driver_add_frame(double milliseconds);

// The file to save this frame's picture to, or empty.
std::string driver_take_shot();

bool driver_is_finished();

// How many expectations weren't met.
int driver_failure_count();
