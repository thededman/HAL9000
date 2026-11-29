#include "mac_screen.h"

#include "friend_screens.h"
#include "hal_solo.h"
#include "hal_subtitle.h"

namespace macui {
namespace {

uint16_t rgb(int r, int g, int b) { return lgfx::color565(uint8_t(r), uint8_t(g), uint8_t(b)); }

constexpr int kMargin = 28;
constexpr int kTextX = 136;  // where the words start, to the right of who is speaking
constexpr size_t kCols = 62;  // characters to a row of words (a full answer is three rows)

void rows(lgfx::LovyanGFX& f, const std::string& text, int y, size_t most, uint16_t ink) {
  f.setTextDatum(top_left);
  f.setTextColor(ink);
  const auto lines = hal::subtitleRows(text, kCols, most);
  for (size_t i = 0; i < lines.size(); ++i) f.drawString(lines[i].c_str(), kTextX, y + int(i) * 24, &fonts::FreeSans9pt7b);
}

void label(lgfx::LovyanGFX& f, const char* who, int y, uint16_t ink) {
  f.setTextDatum(top_left);
  f.setTextColor(ink);
  f.drawString(who, kMargin, y + 3, &fonts::Font2);
}

}  // namespace

uint16_t colour() { return rgb(176, 136, 255); }

void draw(lgfx::LovyanGFX& f, const View& v, uint32_t nowMs) {
  const uint16_t dim = rgb(96, 92, 124), rule = rgb(40, 38, 56);
  f.fillScreen(rgb(5, 5, 9));

  // Along the top: his name, and how loud the room is to him.
  f.setTextDatum(top_left);
  f.setTextColor(colour());
  f.drawString(hal::kMacName, kMargin, 20, &fonts::FreeSansBold12pt7b);
  const int meterW = 120, meterX = kWidth - kMargin - meterW, meterY = 30;
  f.setTextDatum(top_right);
  if (v.micLevel < 0) {
    f.setTextColor(rgb(224, 72, 60));
    f.drawString("MICROPHONE OFF", kWidth - kMargin, 24, &fonts::Font2);
  } else {
    f.setTextColor(dim);
    f.drawString("MIC", meterX - 10, 24, &fonts::Font2);
    f.drawRect(meterX, meterY, meterW, 8, rule);
    const int lit = v.micLevel >= 64 ? meterW - 2 : (meterW - 2) * v.micLevel / 64;  // quiet rooms still show
    if (lit > 0) f.fillRect(meterX + 1, meterY + 1, lit, 6, v.hearing ? colour() : dim);
  }
  f.drawFastHLine(kMargin, 58, kWidth - 2 * kMargin, rule);

  friendui::lens(f, kWidth / 2, 200, 118, v.drive);

  // Under the eye: what he is doing.
  std::string status = v.status;
  if (v.thinking) status += std::string(1 + (nowMs / 400) % 3, '.');
  f.setTextDatum(top_center);
  f.setTextColor(v.attentive ? rgb(240, 240, 248) : dim);
  f.drawString(status.c_str(), kWidth / 2, 338, &fonts::FreeSans12pt7b);

  // Below: what Dave asked, and what he said to it.
  f.drawFastHLine(kMargin, 378, kWidth - 2 * kMargin, rule);
  if (v.typingNow || !v.typing.empty()) {
    label(f, "ASK", 392, rgb(240, 240, 248));
    rows(f, v.typing + ((nowMs / 500) % 2 ? "_" : " "), 392, 2, rgb(240, 240, 248));
  } else {
    if (!v.asked.empty()) {
      label(f, "DAVE", 392, dim);
      rows(f, v.asked, 392, 1, rgb(168, 166, 190));
    }
    if (!v.said.empty()) {
      label(f, hal::kMacName, 420, colour());
      rows(f, v.said, 420, 3, rgb(240, 240, 248));
    }
  }
}

}  // namespace macui
