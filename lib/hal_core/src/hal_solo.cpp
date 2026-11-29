#include "hal_solo.h"

#include "hal_wake.h"

namespace hal {
namespace {

bool past(uint32_t now, uint32_t at) { return static_cast<int32_t>(now - at) >= 0; }
uint32_t stamp(uint32_t t) { return t ? t : 1; }  // 0 means "not set"

// A question as it may be shown and sent: printable, one line, no longer than the ask box takes.
std::string tidy(const std::string& text) {
  std::string out;
  for (char c : text) {
    if (out.size() >= Solo::kMaxQuestion) break;
    const unsigned char u = static_cast<unsigned char>(c);
    if (u >= 0x20 && u < 0x7f) out += c;
    else if (c == '\n' || c == '\t') out += ' ';
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  size_t lead = 0;
  while (lead < out.size() && out[lead] == ' ') ++lead;
  return out.substr(lead);
}

}  // namespace

std::string soloTrouble(const std::string& error) {
  if (error.empty() || error == "cancelled") return "";
  if (error == "offline") return "THE BRAIN ISN'T RUNNING, DAVE";
  if (error == "timeout") return "THE BRAIN IS TAKING TOO LONG, DAVE";
  if (error == "bad-key") return "THE BRAIN DOESN'T KNOW MY KEY";
  if (error == "no-model") return "THE BRAIN HAS NO MODEL TO THINK WITH";
  if (error == "no-ears") return "THE BRAIN HAS NO EARS SET UP";
  return "SOMETHING WENT WRONG IN THE BRAIN (" + error + ")";
}

void Solo::rest(uint32_t now) {
  state_ = State::Listening;
  calledUntil_ = 0;
  deafUntil_ = stamp(now + kSettleMs);
}

void Solo::setMuted(bool muted, uint32_t now) {
  if (muted == muted_) return;
  muted_ = muted;
  if (state_ == State::Called) state_ = State::Listening;
  calledUntil_ = 0;
  if (!muted) deafUntil_ = stamp(now + kSettleMs);  // (the click of the key is not a remark)
}

bool Solo::deaf(uint32_t now) const {
  if (muted_ || !mic_ || !brain_) return true;
  if (state_ == State::Thinking || state_ == State::Speaking) return true;
  return deafUntil_ != 0 && !past(now, deafUntil_);
}

SoloDo Solo::onSaid(uint32_t now) {
  SoloDo out;
  if (deaf(now) || checking_) return out;  // one at a time
  if (checkedAt_ && !past(now, checkedAt_ + kFlurryMs)) return out;
  checking_ = true;
  checkFollows_ = state_ == State::Called && !past(now, calledUntil_);
  checkedAt_ = stamp(now);
  out.check = true;
  out.follow = checkFollows_;
  return out;
}

SoloDo Solo::question(const std::string& text, uint32_t now) {
  SoloDo out;
  if (!brain_ || state_ == State::Thinking || state_ == State::Speaking) return out;  // he can't take one now
  asked_ = text;
  said_.clear();
  trouble_.clear();
  state_ = State::Thinking;
  calledUntil_ = 0;
  out.ask = text;
  (void)now;
  return out;
}

SoloDo Solo::onHeard(const std::string& heard, uint32_t now) {
  const bool follows = checkFollows_;
  checking_ = checkFollows_ = false;
  if (muted_) return {};  // switched off while it was being checked: it is dropped unread
  const WakeHeard match = wakeMatch(heard);
  if (!match.forHim && !follows) {
    // Not said to him: dropped, and its words kept nowhere. He does say that he heard
    // something, so that Dave can tell "didn't hear me" from "didn't hear his name".
    if (!tidy(heard).empty()) missedUntil_ = stamp(now + kMissedMs);
    return {};
  }
  missedUntil_ = 0;
  const std::string text = tidy(match.forHim ? match.question : heard);
  if (text.empty()) {
    if (!match.forHim) return {};  // he was waiting for a question and there was nothing in it
    if (state_ != State::Listening && state_ != State::Called) return {};
    state_ = State::Called;
    calledUntil_ = now + kCalledMs;
    trouble_.clear();
    return {};
  }
  return question(text, now);
}

SoloDo Solo::onUnheard(const std::string& error, uint32_t now) {
  checking_ = checkFollows_ = false;
  // Nobody is known to have asked him anything, so only a brain that is plainly not there is
  // worth a line: otherwise he would complain at every cough.
  if (error == "offline" || error == "bad-key") {
    trouble_ = soloTrouble(error);
    troubleUntil_ = now + kTroubleMs;
  }
  return {};
}

SoloDo Solo::onTyped(const std::string& text, uint32_t now) {
  const std::string tidied = tidy(text);
  return tidied.empty() ? SoloDo{} : question(tidied, now);
}

SoloDo Solo::onAnswer(const std::string& text, uint32_t now) {
  SoloDo out;
  if (state_ != State::Thinking) return out;  // he was told never mind: it is not said
  said_ = text;
  state_ = State::Speaking;
  out.speak = true;
  (void)now;
  return out;
}

SoloDo Solo::onFailed(const std::string& error, uint32_t now) {
  if (state_ != State::Thinking) return {};
  trouble_ = soloTrouble(error);
  troubleUntil_ = now + kTroubleMs;
  rest(now);
  return {};
}

SoloDo Solo::onVoiceEnded(uint32_t now) {
  if (state_ == State::Speaking) rest(now);
  return {};
}

SoloDo Solo::onTap(uint32_t now) {
  SoloDo out;
  if (state_ == State::Speaking) out.hush = true;
  else if (state_ == State::Thinking) out.drop = true;
  else if (state_ != State::Called) return out;
  rest(now);
  return out;
}

void Solo::tick(uint32_t now) {
  if (state_ == State::Called && past(now, calledUntil_)) {  // he was called, and nothing followed
    state_ = State::Listening;
    calledUntil_ = 0;
  }
  if (deafUntil_ && past(now, deafUntil_)) deafUntil_ = 0;
  if (!trouble_.empty() && past(now, troubleUntil_)) trouble_.clear();
  if (missedUntil_ && past(now, missedUntil_)) missedUntil_ = 0;
}

std::string Solo::status(uint32_t now) const {
  (void)now;
  if (!brain_) return "NO BRAIN IN MY SETTINGS";
  if (state_ == State::Thinking) return "THINKING";
  if (state_ == State::Speaking) return "";
  if (!trouble_.empty()) return trouble_;
  if (!mic_) return "NO MICROPHONE";
  if (muted_) return "MICROPHONE OFF";
  if (silent_) return "I HEAR ONLY SILENCE: MAY I USE THE MICROPHONE?";
  if (state_ == State::Called) return "YES, DAVE?";
  if (missedUntil_) return "I HEARD THAT, BUT NOT \"HEY HAL\"";
  return "LISTENING FOR \"HEY HAL\"";
}

}  // namespace hal
