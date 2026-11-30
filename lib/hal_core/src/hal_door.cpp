#include "hal_door.h"

#include <cctype>
#include <vector>

#include "hal_sha256.h"

namespace hal {
namespace {

bool lowerHex(const std::string& s, size_t length) {
  if (s.size() != length) return false;
  for (char c : s)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  return true;
}

// A sentence as lower-case words: apostrophes vanish ("Sam's" is "sams"), anything else that
// isn't a letter or digit parts words ("pod-bay" is two), and other alphabets are dropped.
std::vector<std::string> words(const std::string& text) {
  std::vector<std::string> out;
  std::string word;
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c == '\'' || c >= 128) continue;  // (a curly apostrophe is three such bytes)
    if (std::isalnum(c)) {
      word.push_back(static_cast<char>(std::tolower(c)));
    } else if (!word.empty()) {
      out.push_back(word);
      word.clear();
    }
  }
  if (!word.empty()) out.push_back(word);
  return out;
}

bool in(const std::string& word, std::initializer_list<const char*> list) {
  for (const char* candidate : list)
    if (word == candidate) return true;
  return false;
}

// A door's name as it is compared: no "the" or "my" in front, and each word without its plural.
std::vector<std::string> nameOf(std::vector<std::string> w) {
  while (!w.empty() && in(w.front(), {"the", "my", "our"})) w.erase(w.begin());
  for (std::string& word : w)
    if (word.size() > 3 && word.back() == 's' && word[word.size() - 2] != 's') word.pop_back();
  return w;
}

// The door a sentence asks for, if it is shaped like a command: a verb, then a name.
bool askedFor(const std::string& said, std::vector<std::string>* asked) {
  std::vector<std::string> w = words(said);
  // "Hey HAL, can you ... please": the courtesies at either end.
  for (bool again = true; again && !w.empty();) {
    again = false;
    if (in(w.front(), {"hey", "hal", "please", "now", "ok", "okay"})) {
      w.erase(w.begin());
      again = true;
    } else if (w.size() >= 2 && in(w[0], {"can", "could", "would", "will"}) && w[1] == "you") {
      w.erase(w.begin(), w.begin() + 2);
      again = true;
    }
  }
  while (!w.empty() && in(w.back(), {"please", "hal", "now", "dave"})) w.pop_back();
  if (w.size() < 2 || !in(w.front(), {"open", "close", "shut", "press", "toggle", "raise", "lower"})) return false;
  w.erase(w.begin());
  *asked = nameOf(w);
  return !asked->empty();
}

}  // namespace

bool validDoorKey(const std::string& keyHex) {
  return lowerHex(keyHex, 64) && keyHex.find_first_not_of('0') != std::string::npos;
}

bool doorUnknown(const std::string& said, const DoorNames& names) {
  std::vector<std::string> asked;
  if (!askedFor(said, &asked) || doorCommand(said, names)) return false;
  for (const std::string& word : asked) {
    if (in(word, {"door", "garage", "gate"})) return true;
    if (word.size() < 3 || in(word, {"the", "and", "our"})) continue;
    for (const std::string& name : names.name)
      for (const std::string& part : nameOf(words(name)))
        if (part == word) return true;
  }
  return false;
}

int doorCommand(const std::string& said, const DoorNames& names) {
  std::vector<std::string> asked;
  if (!askedFor(said, &asked)) return 0;
  for (int button = 0; button < kDoorButtons; ++button) {
    const std::vector<std::string> name = nameOf(words(names.name[button]));
    if (!name.empty() && name == asked) return button + 1;
  }
  return 0;
}

std::string doorNonceLine(const std::string& nonceHex) { return "NONCE " + nonceHex; }

bool parseDoorNonce(const std::string& raw, std::string* nonceHex) {
  std::string line = raw;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line.compare(0, 6, "NONCE ") != 0 || !lowerHex(line.substr(6), 32)) return false;
  *nonceHex = line.substr(6);
  return true;
}

std::string doorProof(const std::string& keyHex, const std::string& nonceHex, int button) {
  std::string key;
  if (!validDoorKey(keyHex) || !lowerHex(nonceHex, 32) || button < 1 || button > kDoorButtons || !fromHex(keyHex, &key)) return "";
  const auto mac = hmacSha256(key, "PRESS " + std::to_string(button) + " " + nonceHex);
  return toHex(mac.data(), mac.size());
}

std::string doorPressLine(int button, const std::string& proofHex) { return "PRESS " + std::to_string(button) + " " + proofHex; }

std::string doorRefusal(const std::string& raw, int button) {
  std::string line = raw;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line == "OK " + std::to_string(button)) return "";
  if (line.compare(0, 3, "NO ") == 0 && in(line.substr(3), {"key", "stale", "busy", "locked", "what", "unset"})) return line.substr(3);
  return "garbled";
}

std::string doorBanner(const std::string& name, const std::string& why) {
  if (why.empty()) {
    std::string banner;
    for (char c : name) banner.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return banner + ": BUTTON PRESSED";
  }
  if (why == "offline" || why == "silent") return "THE DOOR BOARD ISN'T ANSWERING";
  if (why == "key") return "THE DOOR BOARD DOESN'T KNOW MY KEY";
  if (why == "unset") return "THE DOOR BOARD HAS NO KEY YET";
  if (why == "busy") return "THE DOOR WAS PRESSED A MOMENT AGO";
  if (why == "locked") return "THE DOOR BOARD IS LOCKED FOR A MINUTE";
  return "THE DOOR BOARD DIDN'T UNDERSTAND";
}

namespace {

// What Dave said, as it is quoted to the brain: plain, on one line, and not too long.
std::string quoted(const std::string& said) {
  std::string out;
  for (char c : said) {
    if (c == '"' || static_cast<unsigned char>(c) < 32) continue;
    if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
    out.push_back(c);
  }
  if (out.size() > 80) out.resize(80);
  return "Dave said: \"" + out + "\". ";
}

}  // namespace

std::string doorNote(const std::string& said, const std::string& name, const std::string& why) {
  if (why.empty())
    return quoted(said) + "You have just pressed the button for " + name + " and it is moving. Tell him it is done, in one short line.";
  const char* what = why == "offline" || why == "silent" ? "its board did not answer"
                     : why == "busy"                     ? "it was pressed a moment ago"
                     : why == "locked"                   ? "its board is locked for a minute"
                                                         : "its board refused you";
  return quoted(said) + "You tried to press the button for " + name + ", but " + what +
         ", so nothing moved. Tell him exactly that, in one short line.";
}

std::string doorUnknownNote(const std::string& said) {
  return quoted(said) + "You pressed nothing: you work no door by that name. Tell him exactly that, in one short line.";
}

std::string DoorGate::greet(const uint8_t random[16], uint32_t nowMs) {
  nonce_ = toHex(random, 16);
  nonceAt_ = nowMs;
  return doorNonceLine(nonce_);
}

DoorGate::Verdict DoorGate::onLine(const std::string& raw, uint32_t nowMs) {
  Verdict out;
  std::string line = raw;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (!ready()) {
    out.reply = "NO unset";  // no key was ever given to this board: it presses for nobody
    return out;
  }
  // PRESS <1|2> <64 hex>, exactly.
  const bool shaped = line.size() == 8 + 64 && line.compare(0, 6, "PRESS ") == 0 && (line[6] == '1' || line[6] == '2') &&
                      line[7] == ' ' && lowerHex(line.substr(8), 64);
  if (!shaped) {
    out.reply = "NO what";
    return out;
  }
  const int button = line[6] - '0';
  const std::string nonce = nonce_;
  nonce_.clear();  // whatever happens next, that number has been used
  if (locked_ && nowMs - lockedAt_ < kLockMs) {
    out.reply = "NO locked";
    return out;
  }
  locked_ = false;
  if (nonce.empty() || nowMs - nonceAt_ > kNonceMs) {
    out.reply = "NO stale";
    return out;
  }
  if (!sameBytes(line.substr(8), doorProof(key_, nonce, button))) {
    if (++strikes_ >= kStrikes) {
      locked_ = true;
      lockedAt_ = nowMs;
      strikes_ = 0;
    }
    out.reply = "NO key";
    return out;
  }
  strikes_ = 0;
  if (pressed_ && nowMs - pressedAt_ < kRestMs) {
    out.reply = "NO busy";
    return out;
  }
  pressed_ = true;
  pressedAt_ = nowMs;
  out.press = button;
  out.reply = "OK " + std::to_string(button);
  return out;
}

DoorPin doorPinFor(DoorWiring wiring, bool pressing) {
  if (!pressing) return DoorPin::LetGo;
  return wiring == DoorWiring::Direct ? DoorPin::Low : DoorPin::High;
}

const char* doorWiringName(DoorWiring wiring) { return wiring == DoorWiring::Direct ? "direct" : "opto"; }

bool parseDoorWiring(const std::string& word, DoorWiring* out) {
  if (word != "opto" && word != "direct") return false;
  if (out) *out = word == "direct" ? DoorWiring::Direct : DoorWiring::Opto;
  return true;
}

bool parseDoorWiringLine(const std::string& line, DoorWiring* out) {
  static const std::string kHead = "HALDOOR WIRING ";
  return line.compare(0, kHead.size(), kHead) == 0 && parseDoorWiring(line.substr(kHead.size()), out);
}

std::string doorWiringLine(DoorWiring wiring) { return std::string("HALDOOR WIRING ") + doorWiringName(wiring); }

}  // namespace hal
