#pragma once
// HAL opens the garage (optional): a plain ESP32 board presses the buttons of a garage door
// remote that is already programmed, when HAL Zero tells it to. Here are the parts that need no
// hardware: which spoken words are a command, how HAL Zero proves a press is his, and when the
// board refuses.
//
// The board can open a house, so it obeys nothing but a proof made with a key only it and HAL
// Zero hold (tools/door_setup.py puts it in both). One line each way over TCP, port 9001:
//
//   board:     NONCE <32 hex>           a number used once, fresh for every connection
//   HAL Zero:  PRESS <1|2> <64 hex>     HMAC-SHA256(key, "PRESS <button> <nonce>")
//   board:     OK <button>   or   NO <why>     (key, stale, busy, locked, what, unset)
//
// Someone listening on the network sees a proof that is good for that one number only; guessing
// costs a minute's lock after five wrong tries. And nothing an AI model writes can ever reach
// here: HAL Zero matches the command in what was heard or typed, exactly, before the brain is
// asked anything.
#include <cstddef>
#include <cstdint>
#include <string>

namespace hal {

constexpr int kDoorPort = 9001;
constexpr int kDoorButtons = 2;

// The shared key: 32 bytes as 64 lower-case hex characters (and not all zeros).
bool validDoorKey(const std::string& keyHex);

// ---- what was said ----

struct DoorNames {
  std::string name[kDoorButtons];  // what each button's door is called ("the pod bay doors"); "" = not in use
};
// Which button a sentence asks for: 1 or 2, or 0 when it isn't a command. A command is a verb
// (open, close, shut, press, toggle, raise, lower) and a door's name and nothing else, give or
// take "please", "HAL", "the" and a plural. A remote only toggles, so "open" and "close" press
// the same button.
int doorCommand(const std::string& said, const DoorNames& names);
// A sentence shaped like a command, for a door he doesn't have: it speaks of a door, garage or
// gate, or uses part of a name he does have (a name misheard). Nothing is pressed; he says he
// knows no such door, so that the AI never claims to have opened one.
bool doorUnknown(const std::string& said, const DoorNames& names);
constexpr char kDoorUnknownBanner[] = "NO DOOR BY THAT NAME, DAVE";
// What the AI brain is asked, so he can say a line about it (300 characters at most).
std::string doorUnknownNote(const std::string& said);

// ---- the exchange ----

std::string doorNonceLine(const std::string& nonceHex);
bool parseDoorNonce(const std::string& line, std::string* nonceHex);
// The proof for pressing `button` (1 or 2) under this nonce; "" if the key, nonce or button is no good.
std::string doorProof(const std::string& keyHex, const std::string& nonceHex, int button);
std::string doorPressLine(int button, const std::string& proofHex);

// ---- HAL Zero's side: what came of it ----

// What the board's answer means for a press of `button`: "" when it pressed, else why not: the
// board's own word (key, stale, busy, locked, what, unset) or "garbled". HAL Zero adds two of
// his own: "offline" (nothing took the call) and "silent" (it took the call and said nothing).
std::string doorRefusal(const std::string& reply, int button);
// What his screen says about it.
std::string doorBanner(const std::string& name, const std::string& why);
// What the AI brain is asked, so he can say a line about it (300 characters at most). Only
// ever what has already happened: by the time the brain hears of a door, the button has been
// pressed or it hasn't, and all it can do is say so.
std::string doorNote(const std::string& said, const std::string& name, const std::string& why);

// ---- the board's side ----

class DoorGate {
 public:
  static constexpr uint32_t kNonceMs = 10000;  // a number is good for this long, and once
  static constexpr uint32_t kRestMs = 3000;    // between presses: the remote is still sending
  static constexpr uint32_t kLockMs = 60000;   // after kStrikes wrong proofs in a row
  static constexpr int kStrikes = 5;

  explicit DoorGate(std::string keyHex) : key_(std::move(keyHex)) {}
  bool ready() const { return validDoorKey(key_); }

  // Someone connected: the line to greet them with. `random`: 16 bytes nobody could guess.
  std::string greet(const uint8_t random[16], uint32_t nowMs);
  struct Verdict {
    int press = 0;      // the button to press now (1 or 2), or 0: press nothing
    std::string reply;  // what to answer
  };
  Verdict onLine(const std::string& line, uint32_t nowMs);

 private:
  std::string key_, nonce_;
  uint32_t nonceAt_ = 0, pressedAt_ = 0, lockedAt_ = 0;
  bool pressed_ = false, locked_ = false;
  int strikes_ = 0;
};

// How a button pin reaches its button on the remote.
//  Opto:   through an optocoupler, which closes across the button (the guide's wiring, and the
//          only one for a remote that keeps its own battery). The pin goes high to press.
//  Direct: straight to the button's contact, on a remote that runs from the board's own 3.3 V
//          and whose button reads "pressed" at 0 V. The pin is pulled to 0 V to press.
// Between presses the pin is let go altogether, driving nothing, whichever wiring it is. A pin
// held at 0 V would be a button held down on a remote wired direct (found on the real thing,
// 2026-11-29: the door was pressed at every power-on). Let go, a board that has just
// restarted, or one told the wrong wiring, holds no button: the worst a wrong setting can do
// is a press that does nothing.
enum class DoorWiring { Opto, Direct };
enum class DoorPin { LetGo, High, Low };  // an input driving nothing; driven to 3.3 V; driven to 0 V

DoorPin doorPinFor(DoorWiring wiring, bool pressing);
const char* doorWiringName(DoorWiring wiring);                    // "opto" or "direct"
bool parseDoorWiring(const std::string& word, DoorWiring* out);   // false for any other word
// Over the board's USB port only: "HALDOOR WIRING direct" (or "opto"). Answered with the same line.
bool parseDoorWiringLine(const std::string& line, DoorWiring* out);
std::string doorWiringLine(DoorWiring wiring);

}  // namespace hal
