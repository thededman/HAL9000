#pragma once
// HAL Mac: a HAL by himself, on the computer the brain runs on. While his window is open so is
// his microphone. What is said near it goes to the brain's speech recogniser on the same
// machine to be checked for "Hey HAL" (hal_wake.h); the question that follows is put to the
// brain as his, and he says the answer. He conducts nobody and is in no conversation.
//
// Here is everything he decides, with no microphone, network or screen: what each event leads
// to, when he is deaf, and what his window says. src/mac/main.cpp does as it is told.
#include <cstdint>
#include <string>

#include "hal_cast.h"

namespace hal {

constexpr char kMacName[] = "HAL MAC";  // as his window shows it (the brain knows him as kMacId, hal_cast.h)

// What the program must do now.
struct SoloDo {
  bool check = false;  // send what was just said to be checked for his name ...
  bool follow = false;  // ... saying that it follows a call by name
  std::string ask;     // put this question to the brain
  bool speak = false;  // play the answer that has just arrived
  bool hush = false;   // stop his voice
  bool drop = false;   // drop whatever is in flight with the brain
};

class Solo {
 public:
  enum class State {
    Listening,  // waiting to be spoken to
    Called,     // "Hey HAL" by itself: the next thing said is the question
    Thinking,   // a question is with the brain
    Speaking,   // he is saying the answer
  };
  static constexpr uint32_t kCalledMs = 8000;   // how long he waits for the question after a bare call
  static constexpr uint32_t kSettleMs = 800;    // deaf this long after he was busy, while the room settles
  static constexpr uint32_t kFlurryMs = 1000;   // recordings are sent no closer together than this
  static constexpr uint32_t kTroubleMs = 7000;  // how long a line about trouble stays up
  static constexpr uint32_t kMissedMs = 4000;   // how long he says that he heard something not said to him
  static constexpr size_t kMaxQuestion = 120;   // as "Hey HAL" allows (hal_wake.h)

  void setBrain(bool setUp) { brain_ = setUp; }   // false: no brain in his settings, so nothing can be asked
  void setMicrophone(bool found) { mic_ = found; }  // false: there is none, or macOS won't let him use it
  // true: the microphone is open but gives nothing at all, not even the sound of a room. That is
  // what macOS hands an app it has not been told may listen.
  void setSilent(bool silent) { silent_ = silent; }
  void setMuted(bool muted, uint32_t now);         // Dave has switched his microphone off (or on again)
  bool muted() const { return muted_; }

  SoloDo onSaid(uint32_t now);                               // someone has just finished saying something
  SoloDo onHeard(const std::string& heard, uint32_t now);    // ... and this is what it was
  SoloDo onUnheard(const std::string& error, uint32_t now);  // ... or it couldn't be checked
  SoloDo onTyped(const std::string& question, uint32_t now);  // a question that was not spoken (--ask)
  SoloDo onAnswer(const std::string& text, uint32_t now);    // his answer has arrived, with its sound
  SoloDo onFailed(const std::string& error, uint32_t now);   // no answer came: "offline", "timeout", ...
  SoloDo onVoiceEnded(uint32_t now);                         // he has finished speaking
  SoloDo onTap(uint32_t now);                                // Space, or a click: stop, or never mind
  void tick(uint32_t now);

  State state() const { return state_; }
  // Not listening right now: what the microphone hears is thrown away. (He doesn't listen to
  // himself, nor while a question is being answered, nor with his microphone off.)
  bool deaf(uint32_t now) const;
  const std::string& asked() const { return asked_; }  // Dave's last question, as it was heard
  const std::string& said() const { return said_; }    // his answer to it ("" until it arrives)
  std::string status(uint32_t now) const;              // the one line under his name

 private:
  SoloDo question(const std::string& text, uint32_t now);
  void rest(uint32_t now);

  State state_ = State::Listening;
  bool brain_ = true, mic_ = true, muted_ = false, silent_ = false;
  bool checking_ = false, checkFollows_ = false;
  uint32_t checkedAt_ = 0;     // when the last recording was sent (0: never)
  uint32_t calledUntil_ = 0;
  uint32_t deafUntil_ = 0;     // 0: not settling
  std::string asked_, said_, trouble_;
  uint32_t troubleUntil_ = 0;
  uint32_t missedUntil_ = 0;   // 0: nothing was lately heard that wasn't for him
};

// What his window says when the brain gives no answer; "" for nothing worth saying.
std::string soloTrouble(const std::string& error);

}  // namespace hal
