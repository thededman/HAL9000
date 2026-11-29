#pragma once
// HAL Mac's window: his eye, one line saying what he is doing, Dave's question and his answer.
// An original design, drawn by the same code in the window and in the previews
// (hal-mac --shots DIR).
#include <M5GFX.h>

#include <cstdint>
#include <string>

namespace macui {

constexpr int kWidth = 800, kHeight = 500;

struct View {
  std::string status;      // the line under his eye ("" while his answer is on the screen)
  bool attentive = false;  // he has been called, or is thinking: the line is drawn bright
  bool thinking = false;   // ... with dots that come and go
  std::string asked;       // Dave's question, as it was heard
  std::string said;        // his answer
  std::string typing;      // a question being typed (shown in place of the last one heard)
  bool typingNow = false;  // ... even when nothing has been typed yet
  float drive = 0.0f;      // 0..1: how hot his eye is
  int micLevel = -1;       // 0..255: how loud the room is right now; -1: his microphone is off or missing
  bool hearing = false;    // someone is speaking (the meter takes his colour)
};

uint16_t colour();  // his colour wherever his name is shown: violet
void draw(lgfx::LovyanGFX& f, const View& v, uint32_t nowMs);

}  // namespace macui
