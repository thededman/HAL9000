// HAL Mac: the HAL on the computer itself (docs/SETUP.md, step 12). A window with his eye.
// While it is open so is his microphone: say "Hey HAL" and a question, and he asks the AI
// brain on this same machine and says the answer. Everything he decides is in
// lib/hal_core/src/hal_solo.h; this file is the microphone, the speaker, the window and the
// line to the brain. The microphone, speaker, window and brain line are HAL Zero's own
// (src/linux/), used as they are.
#include <M5GFX.h>
#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../linux/brain_client.h"
#include "../linux/mic.h"
#include "../linux/sdl_audio.h"
#include "../linux/sdl_io.h"
#include "friend_screens.h"
#include "hal_config.h"
#include "hal_http.h"
#include "hal_log.h"
#include "hal_recording.h"
#include "hal_solo.h"
#include "hal_version.h"
#include "hal_wake.h"
#include "hal_wav.h"
#include "mac_screen.h"

namespace {

uint32_t stamp(uint32_t t) { return t ? t : 1; }

std::string readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

bool savePng(M5Canvas& c, const std::string& path) {
  size_t len = 0;
  void* png = c.createPng(&len, 0, 0, c.width(), c.height());
  if (!png) return false;
  FILE* f = std::fopen(path.c_str(), "wb");
  const bool ok = f && std::fwrite(png, 1, len, f) == len;
  if (f) std::fclose(f);
  free(png);
  return ok;
}

// Where his settings live unless --root says otherwise.
std::string defaultRoot() {
  const char* home = std::getenv("HOME");
  const std::string base = home && *home ? home : ".";
#ifdef __APPLE__
  return base + "/Library/Application Support/HAL Mac";
#else
  return base + "/.config/hal-mac";
#endif
}

// What he knows without being told: the time on this computer's clock.
std::string facts() {
  const std::time_t t = std::time(nullptr);
  char clock[16] = "";
  if (const std::tm* local = std::localtime(&t)) std::strftime(clock, sizeof clock, "%H:%M", local);
  return std::string("time: ") + clock;
}

// The states of his window, as pictures (for the guide, and for looking before running).
int shots(const std::string& dir) {
  M5Canvas frame;
  frame.setColorDepth(16);
  frame.createSprite(macui::kWidth, macui::kHeight);
  struct Shot { const char* name; macui::View view; };
  std::vector<Shot> all;
  macui::View v;
  v.status = "LISTENING FOR \"HEY HAL\"";
  v.micLevel = 6;
  v.drive = 0.2f;
  all.push_back({"listening", v});
  v.status = "YES, DAVE?";
  v.attentive = v.hearing = true;
  v.micLevel = 40;
  v.drive = 0.6f;
  all.push_back({"called", v});
  v = macui::View();
  v.status = "THINKING";
  v.attentive = v.thinking = true;
  v.asked = "What is the tallest mountain in the solar system?";
  v.micLevel = 5;
  v.drive = 0.5f;
  all.push_back({"thinking", v});
  v.status = "";
  v.attentive = v.thinking = false;
  v.said = "Olympus Mons, on Mars, Dave: about twenty-two kilometres from base to summit. I keep the figure "
           "handy. The smaller HALs would have to look it up.";
  v.drive = 0.85f;
  all.push_back({"speaking", v});
  v = macui::View();
  v.status = "MICROPHONE OFF";
  v.drive = 0.05f;
  all.push_back({"muted", v});
  v = macui::View();
  v.status = "THE BRAIN ISN'T RUNNING, DAVE";
  v.micLevel = 4;
  v.drive = 0.2f;
  all.push_back({"trouble", v});
  v = macui::View();
  v.status = "LISTENING FOR \"HEY HAL\"";
  v.typing = "how long until midnight";
  v.typingNow = true;
  v.micLevel = 4;
  v.drive = 0.2f;
  all.push_back({"typing", v});
  int bad = 0;
  for (const Shot& shot : all) {
    macui::draw(frame, shot.view, 900);
    const std::string path = dir + "/hal-mac-" + shot.name + ".png";
    const bool ok = savePng(frame, path);
    halLog("%s %s", ok ? "wrote" : "FAILED (mkdir it?)", path.c_str());
    bad += ok ? 0 : 1;
  }
  return bad ? 1 : 0;
}

// His eye by itself, as a square picture: the app's icon is made from it (tools/hal_mac.sh).
int icon(const std::string& path) {
  M5Canvas tile;
  tile.setColorDepth(16);
  if (!tile.createSprite(1024, 1024)) return 1;
  tile.fillScreen(lgfx::color565(5, 5, 9));
  friendui::lens(tile, 512, 512, 400, 0.45f);
  return savePng(tile, path) ? 0 : 1;
}

struct Args {
  std::string root, brainHost, ask, wakeFile, shotsDir, logFile, iconFile;
  int brainPort = 0, scale = 1, seconds = 0;
  bool fullscreen = false, muted = false, help = false, bad = false;
};

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 < argc) return argv[++i];
      a.bad = true;
      return "";
    };
    if (arg == "--root") a.root = value();
    else if (arg == "--brain") a.brainHost = value();
    else if (arg == "--port") a.brainPort = std::atoi(value().c_str());
    else if (arg == "--scale") a.scale = std::atoi(value().c_str());
    else if (arg == "--fullscreen") a.fullscreen = true;
    else if (arg == "--mute") a.muted = true;
    else if (arg == "--ask") a.ask = value();
    else if (arg == "--wake-file") a.wakeFile = value();
    else if (arg == "--seconds") a.seconds = std::atoi(value().c_str());
    else if (arg == "--shots") a.shotsDir = value();
    else if (arg == "--log") a.logFile = value();
    else if (arg == "--icon") a.iconFile = value();
    else if (arg == "--help" || arg == "-h") a.help = true;
    else if (arg.rfind("-psn_", 0) == 0) continue;  // (an old Finder's way of saying hello)
    else a.bad = true;
  }
  if (a.scale < 1 || a.scale > 4) a.scale = 1;
  return a;
}

void usage() {
  std::puts("HAL Mac: the HAL on this computer. Say \"Hey HAL\" and a question.\n"
            "  --root DIR        where his settings are (config.txt); default: his Application Support folder\n"
            "  --brain HOST      the AI brain's address (default: brain_host in his settings, else 127.0.0.1)\n"
            "  --port N          ... and its port (default: brain_port, else 9100)\n"
            "  --scale N         a window N times the size (1 to 4)\n"
            "  --fullscreen      fill the screen\n"
            "  --mute            start with his microphone shut (Tab opens it)\n"
            "  --log FILE        write his log there instead of the terminal\n"
            "  --shots DIR       write pictures of his window's states into DIR, and stop\n"
            "  --icon FILE       write his eye as a square picture (the app's icon is made from it), and stop\n"
            "For trying him without speaking:\n"
            "  --ask \"QUESTION\"  ask it at once (microphone shut), print the answer, stop when he has said it\n"
            "  --wake-file WAV   hear this recording (16 kHz mono 16-bit) in place of the microphone\n"
            "  --seconds N       stop after N seconds\n"
            "Keys: Space stops him; Tab switches his microphone; type a question and press Enter;\n"
            "Esc clears it; closing the window stops him listening.");
}

}  // namespace

int main(int argc, char** argv) {
  const Args args = parse(argc, argv);
  if (args.help || args.bad) {
    usage();
    return args.bad ? 2 : 0;
  }
  if (!args.shotsDir.empty()) return shots(args.shotsDir);
  if (!args.iconFile.empty()) return icon(args.iconFile);

  const std::string root = args.root.empty() ? defaultRoot() : args.root;
  // Opened like any other app there is no terminal to write to: his log goes beside his settings.
  const std::string logFile = !args.logFile.empty() ? args.logFile : argc == 1 ? root + "/hal-mac.log" : "";
  if (!logFile.empty() && !std::freopen(logFile.c_str(), "w", stderr)) std::perror("log");
  std::setvbuf(stderr, nullptr, _IOLBF, 0);
  halLog("HAL Mac %s", hal::kHalVersion);

  std::vector<std::string> warnings;
  const std::string settings = readFile(root + "/config.txt");
  hal::Config cfg = hal::parseConfig(settings, &warnings);
  for (const std::string& w : warnings) halLog("settings: %s", w.c_str());
  if (settings.empty()) halLog("settings: no %s/config.txt (run tools/hal_mac.sh install): trying without", root.c_str());
  const std::string host = !args.brainHost.empty() ? args.brainHost : !cfg.brainHost.empty() ? cfg.brainHost : "127.0.0.1";
  const int port = args.brainPort > 0 ? args.brainPort : cfg.brainPort;

  SdlIo io;
  if (!io.open(macui::kWidth, macui::kHeight, args.fullscreen, args.scale, "HAL Mac", true)) return 1;
  SdlAudio audio;
  if (!audio.begin()) halLog("no speaker: his answers will only be shown");
  audio.setVolume(cfg.volume);
  M5Canvas frame;
  frame.setColorDepth(16);
  frame.createSprite(macui::kWidth, macui::kHeight);

  BrainClient brain;
  brain.setSelf(hal::kMacId);
  brain.start(host, port, cfg.brainKey);
  halLog("brain: %s:%d%s", host.c_str(), port, cfg.brainKey.empty() ? " (no key in his settings)" : "");

  hal::Solo solo;
  hal::WakeListener ears;
  hal::WakeRange range;
  uint32_t rangedAt = 0;
  bool measuring = false;  // the microphone has just been opened: its first second is only measured
  int measured = 0, quietest = 255;
  Mic mic;
  std::vector<int16_t> sound;     // what the microphone has heard lately
  size_t fed = 0;                 // how much of it the listener has been given
  std::vector<int16_t> fileSound;  // --wake-file, played to him at the pace it was recorded
  size_t filePos = 0;
  uint32_t fileAt = 0;
  if (!args.wakeFile.empty()) {
    const std::string file = readFile(args.wakeFile);
    hal::WavInfo info;
    const auto* bytes = reinterpret_cast<const uint8_t*>(file.data());
    if (hal::parseWav(bytes, file.size(), &info) && info.sampleRate == 16000 && info.channels == 1) {
      const auto* samples = reinterpret_cast<const int16_t*>(bytes + info.dataOffset);
      fileSound.assign(samples, samples + info.dataBytes / 2);
    } else {
      halLog("--wake-file: %s isn't a 16 kHz mono 16-bit WAV", args.wakeFile.c_str());
      return 2;
    }
  }
  // His microphone is opened the first time he is to listen, and not before: started with
  // --mute (or with a question to ask and nothing else to do) it stays shut.
  const bool listens = fileSound.empty();
  bool micOpen = false;
  auto openMic = [&]() {
    if (!listens || micOpen) return;
    micOpen = mic.start();
    measuring = micOpen;  // its first second tells him how loud a microphone it is
    measured = 0;
    quietest = 255;
    if (micOpen) return;
    halLog("no microphone (or macOS hasn't been told he may use it): questions can still be typed");
    solo.setMicrophone(false);
  };
  // Switched off, the microphone is let go altogether (macOS's own light goes out with it).
  auto shutMic = [&]() {
    mic.close();
    micOpen = false;
  };
  solo.setMuted(args.muted || !args.ask.empty(), 0);
  if (!solo.muted()) openMic();

  std::vector<uint8_t> answerWav;  // the answer in flight, as sound
  std::string typing;
  bool typingNow = false;
  int micLevel = 0, peak = 0;
  size_t zeroRun = 0;  // samples in a row that were exactly nothing
  bool wasSilent = false;
  uint32_t retriedAt = 0;
  int retries = 0;
  uint32_t spokeAt = 0, notedAt = 0;
  int loudest = 0, loudMoments = 0;
  bool asked = args.ask.empty(), answered = false;
  const uint32_t startedAt = SDL_GetTicks();

  auto act = [&](const hal::SoloDo& todo, uint32_t now) {
    if (todo.hush) audio.stop();
    if (todo.drop) brain.cancel();
    if (!todo.ask.empty()) {
      // (What was asked is on his screen and goes to the brain; it is not written in his log.)
      halLog("a question for him (%u characters)", unsigned(todo.ask.size()));
      brain.ask(hal::kMacId, hal::askBody(facts(), todo.ask));
    }
    if (todo.speak) {
      spokeAt = stamp(now);
      if (answerWav.empty() || !audio.playBytes(answerWav, "his answer")) {
        halLog("no sound for his answer: shown only");
        spokeAt = stamp(now + 4000);  // leave the words up as if he had said them
      }
    }
  };

  KeyInput keys;
  std::vector<BrainEvent> events;
  for (;;) {
    const uint32_t now = SDL_GetTicks();
    io.poll(&keys);
    if (keys.quit) break;
    if (args.seconds > 0 && now - startedAt >= uint32_t(args.seconds) * 1000) break;

    // ---- keys ----
    for (SDL_Keycode key : keys.pressed) {
      if (key == SDLK_TAB) {
        solo.setMuted(!solo.muted(), now);
        zeroRun = 0;
        if (solo.muted()) shutMic();
        else openMic();
        halLog("microphone: %s", solo.muted() ? "switched off" : "switched on");
      } else if (key == SDLK_ESCAPE) {
        if (typingNow) typing.clear(), typingNow = false;
        else act(solo.onTap(now), now);
      } else if (key == SDLK_BACKSPACE) {
        if (!typing.empty()) typing.pop_back();
        if (typing.empty()) typingNow = false;
      } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        if (!typing.empty()) act(solo.onTyped(typing, now), now);
        typing.clear();
        typingNow = false;
      } else if (key == SDLK_SPACE && !typingNow) {
        act(solo.onTap(now), now);
      }
    }
    for (char c : keys.typed) {
      if (c == ' ' && !typingNow) continue;  // Space by itself stops him
      if (typing.size() < hal::Solo::kMaxQuestion) typing += c;
      typingNow = true;
    }
    if (!asked && now - startedAt > 500) {  // --ask
      asked = true;
      act(solo.onTyped(args.ask, now), now);
    }

    // ---- the microphone ----
    if (!fileSound.empty()) {
      if (!fileAt) fileAt = stamp(now);
      const size_t due = size_t(now - fileAt) * 16;  // the samples that would have arrived by now
      for (; filePos < due; ++filePos) sound.push_back(filePos < fileSound.size() ? fileSound[filePos] : 0);
    } else if (micOpen && !solo.muted()) {
      const size_t before = sound.size();
      mic.pump(&sound);
      for (size_t i = before; i < sound.size(); ++i) zeroRun = sound[i] == 0 ? zeroRun + 1 : 0;
    }
    // Three seconds without even the sound of a room: macOS is handing him silence, which is
    // what an app gets that hasn't been told it may listen. He says so, and tries the
    // microphone afresh every few seconds, so that he hears as soon as he is allowed to.
    const bool silent = listens && !solo.muted() && zeroRun >= size_t(3 * hal::Recording::kRate);
    if (silent != wasSilent) halLog(silent ? "the microphone gives only silence (has macOS been told he may use it?)" : "the microphone is heard again");
    wasSilent = silent;
    solo.setSilent(silent);
    if (!silent) retries = 0;
    // (Every three seconds for the first minute, while Dave is likely answering macOS; then
    // four times a minute, so a HAL left unanswered doesn't fill his log.)
    if (silent && now - retriedAt >= (retries < 20 ? 3000u : 15000u)) {
      retriedAt = now;
      ++retries;
      shutMic();
      openMic();
    }
    const size_t frameSamples = hal::Recording::kRate * hal::WakeListener::kFrameMs / 1000;
    if (solo.deaf(now)) {  // nothing he hears now is kept or looked at
      sound.clear();
      fed = 0;
      ears.reset();
      micLevel = 0;
    } else {
      while (sound.size() - fed >= frameSamples) {
        if (measuring) {  // the quietest of the first fifty moments is the room, even if someone is speaking
          const int raw = hal::wakeLevel(&sound[fed], frameSamples);
          fed += frameSamples;
          // (A microphone's first moments are often nothing at all, before any sound arrives:
          // seen on the Mac, 2026-11-29. They say nothing about the room, so they don't count.)
          if (raw == 0) continue;
          if (raw < quietest) quietest = raw;
          if (++measured < 50) continue;
          measuring = false;
          ears.assume(quietest / range.begin(quietest));
          halLog("microphone: a quiet moment reads %d, so he hears it %d time%s quieter", quietest, range.divide(),
                 range.divide() == 1 ? "" : "s");
          continue;
        }
        const int level = hal::wakeLevel(&sound[fed], frameSamples, range.divide());
        const auto event = ears.feed(uint8_t(level));
        fed += frameSamples;
        micLevel = level;
        if (event == hal::WakeListener::Event::Started) peak = 0;
        if (ears.speaking() && level > peak) peak = level;
        if (level > loudest) loudest = level;
        if (level > ears.speechLevel()) ++loudMoments;
        if (event != hal::WakeListener::Event::Ended) continue;
        const hal::SoloDo todo = solo.onSaid(now);
        if (!todo.check) continue;
        const size_t want = size_t(ears.heardMs() + 300) * hal::Recording::kRate / 1000;  // with a little from before
        const size_t from = fed > want ? fed - want : 0;
        hal::Recording said;
        said.start();
        said.append(&sound[from], fed - from);
        std::vector<uint8_t> wav = said.wav();
        if (wav.empty()) {  // loud enough to notice, but nothing in it
          act(solo.onHeard("", now), now);
          continue;
        }
        halLog("heard something (%u ms, as loud as %d in a room at %d)%s", unsigned(said.ms()), peak, ears.roomLevel(),
               todo.follow ? ", after being called" : "");
        brain.hear(std::move(wav), true, todo.follow);
      }
      // With nobody speaking, only the last second is kept (what was said just before he noticed).
      const size_t keep = hal::Recording::kRate;
      if (!ears.speaking() && fed > 3 * keep) {
        sound.erase(sound.begin(), sound.begin() + long(fed - keep));
        fed = keep;
      }
    }
    // A computer's microphone is a loud one: about once a second, with nobody speaking, see
    // whether the sound should be made quieter (or less so) for him. What goes to the speech
    // recogniser is the sound as it was.
    if (!solo.deaf(now) && !ears.speaking() && now - rangedAt >= 1000) {
      rangedAt = stamp(now);
      const int was = range.divide();
      if (range.settle(ears.roomLevel())) {
        ears.rescale(float(was) / float(range.divide()));
        halLog("the room is loud to this microphone: he now hears it %d times quieter", range.divide());
      }
    }
    // How the room sounds to him, every ten seconds: numbers only.
    if (now - notedAt >= 10000) {
      if (notedAt && !solo.deaf(now))
        halLog("the room is at %d; in the last 10 s the loudest moment was %d, and %d moments were over %d (speech)",
               ears.roomLevel(), loudest, loudMoments, ears.speechLevel());
      notedAt = stamp(now);
      loudest = loudMoments = 0;
    }

    // ---- the brain ----
    brain.poll(&events);
    for (BrainEvent& e : events) {
      if (e.wake) {
        if (e.kind == BrainEvent::Kind::Heard) {
          act(solo.onHeard(e.reply.heard, now), now);
        } else {
          halLog("what was said couldn't be checked (%s)", e.error.c_str());
          act(solo.onUnheard(e.error, now), now);
        }
      } else if (e.kind == BrainEvent::Kind::Answer) {
        answerWav = std::move(e.wav);
        if (!args.ask.empty()) {
          std::printf("answer: %s\n", e.reply.text.c_str());
          std::fflush(stdout);
          answered = true;
        }
        act(solo.onAnswer(e.reply.text, now), now);
      } else if (e.kind == BrainEvent::Kind::Failed) {
        halLog("no answer (%s)", e.error.c_str());
        if (!args.ask.empty()) {
          std::printf("brain: %s\n", e.error.c_str());
          std::fflush(stdout);
          answered = true;
        }
        act(solo.onFailed(e.error, now), now);
      }
    }
    events.clear();

    // ---- his voice ----
    if (solo.state() == hal::Solo::State::Speaking && !audio.isPlaying() && int32_t(now - spokeAt) > 250)
      act(solo.onVoiceEnded(now), now);
    solo.tick(now);
    if (!args.ask.empty() && answered && solo.state() == hal::Solo::State::Listening) break;  // --ask: said and done

    // ---- his window ----
    macui::View view;
    view.status = solo.status(now);
    view.thinking = solo.state() == hal::Solo::State::Thinking;
    view.attentive = view.thinking || solo.state() == hal::Solo::State::Called;
    view.asked = solo.asked();
    view.said = solo.said();
    view.typing = typing;
    view.typingNow = typingNow;
    view.micLevel = solo.deaf(now) && solo.state() == hal::Solo::State::Listening ? (solo.muted() ? -1 : 0) : micLevel;
    view.hearing = ears.speaking();
    const float breath = 0.5f + 0.5f * std::sin(float(now % 4000) * 6.2832f / 4000.0f);
    const float quick = 0.5f + 0.5f * std::sin(float(now % 900) * 6.2832f / 900.0f);
    switch (solo.state()) {
      case hal::Solo::State::Speaking: view.drive = 0.25f + 0.75f * float(audio.level()) / 255.0f; break;
      case hal::Solo::State::Thinking: view.drive = 0.35f + 0.35f * quick; break;
      case hal::Solo::State::Called: view.drive = 0.6f; break;
      default: view.drive = solo.muted() ? 0.04f : 0.08f + 0.3f * breath; break;
    }
    macui::draw(frame, view, now);
    io.present(frame);
    SDL_Delay(8);
  }

  halLog("closing");
  brain.stop();
  mic.close();
  audio.close();
  io.close();
  SDL_Quit();
  return 0;
}
