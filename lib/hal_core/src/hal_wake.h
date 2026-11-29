#pragma once
// "Hey HAL": speaking to HAL Zero without holding a key (off unless wake=on, or switched on
// in his menu). His microphone stays open; when someone speaks, what they said is sent to the
// speech recogniser on the computer, and if it begins with "Hey HAL" the rest is a question
// for him. Said by itself, "Hey HAL" makes him listen for the question that follows.
//
// Here are the two judgements that need no microphone: when someone started and stopped
// speaking (from how loud each moment was), and whether what was heard was said to him.
#include <cstddef>
#include <cstdint>
#include <string>

namespace hal {

struct WakeHeard {
  bool forHim = false;   // it began with "Hey HAL" (as the recogniser spells it, on a good day or a bad one)
  std::string question;  // what followed, ready for the ask box: printable, 120 characters at most. "" = only his name
};
WakeHeard wakeMatch(const std::string& heard);

// How loud a stretch of 16-bit samples is, 0..255: the mean size of a sample, so a quiet
// microphone still tells a voice from a room. (Anything louder than 255 is just "loud".)
uint8_t wakeLevel(const int16_t* samples, size_t n);
// The same with the sound made `divide` times quieter first (1 changes nothing).
uint8_t wakeLevel(const int16_t* samples, size_t n, int divide);

// A computer's microphone is far louder than the Cardputer Zero's: a quiet room read 60 to 90
// on a Mac where the Cardputer reads 2 to 7 (measured 2026-11-29). That leaves the listener
// little room between the room and the top of its scale. WakeRange picks how many times
// quieter to make the sound so that a quiet room reads low. Told how the room reads about
// once a second, while nobody is speaking, it says when the divisor has changed.
// How loud a room reads through a microphone that has just been opened, so that WakeRange can
// be set at once (WakeRange::begin) and not found out over half a minute. A microphone does
// not start with the room. A Mac's gives nothing at all at first, then some moments far
// quieter than the room, before real sound arrives (2026-11-29: the quietest moment of its
// first second read 3, in a room that reads 85). So moments of nothing are not counted, the
// first half second of sound is let go by, and of the second after that the room is taken to
// be the quiet end: the tenth quietest moment of fifty, which a few stray quiet moments do
// not move, nor someone speaking for most of it.
class RoomMeasure {
 public:
  static constexpr int kSkip = 25;  // moments of sound let go by while the microphone wakes (half a second)
  static constexpr int kTake = 50;  // moments then listened to (a second)
  static constexpr int kRank = 10;  // the room is the tenth quietest of those
  void begin();                     // the microphone has just been opened
  bool feed(uint8_t level);         // the next 20 ms of sound, as it comes; true once the room is known
  bool done() const { return taken_ >= kTake; }
  int room() const;                 // once done: how the room reads, as it comes (0 before)

 private:
  int skipped_ = 0, taken_ = 0;
  uint8_t heard_[kTake] = {};
};

class WakeRange {
 public:
  static constexpr int kTooLoud = 16;    // the room reads this or more, three times running: make it half as loud
  static constexpr int kTooQuiet = 2;    // ... this or less, ten times running: twice as loud again
  static constexpr int kMaxDivide = 64;
  int divide() const { return divide_; }
  // At the start: `room` is how the room reads through the microphone as it comes
  // (RoomMeasure). Picks the divisor in one go and returns it.
  int begin(int room);
  bool settle(int roomLevel);  // true: divide() has just changed (WakeListener::rescale follows)

 private:
  int divide_ = 1, loud_ = 0, quiet_ = 0;
};

// Fed the loudness of each 20 ms of sound, says when someone began to speak and when they
// had finished. It gets used to steady noise (a fan), ignores clicks and coughs, and gives
// up on sound that never pauses (a television) until there has been quiet again.
class WakeListener {
 public:
  static constexpr uint32_t kFrameMs = 20;
  static constexpr uint32_t kStartMs = 60;    // this long loud without a break: someone is speaking
  static constexpr uint32_t kEndMs = 700;     // this long quiet: they have finished
  static constexpr uint32_t kMinMs = 350;     // less speech than this was a click or a cough
  static constexpr uint32_t kMaxMs = 9000;    // more than this without a pause is not a question for him

  enum class Event {
    None,
    Started,  // someone began to speak (kStartMs ago)
    Ended,    // ... and has finished: the last heardMs() of sound is what they said
    Dropped,  // it wasn't speech to him after all (too short, or it never paused)
  };
  Event feed(uint8_t level);  // the next kFrameMs of sound
  void reset();               // stop listening to whatever is being said (a HAL began to speak)
  // The sound is about to arrive `factor` times as loud (0.5: half as loud): what he knows of
  // the room is scaled to match, and whatever was being said is let go.
  void rescale(float factor);
  // Told how the room reads before he has heard any of it (measured at the start), so that he
  // need not mistake a loud microphone's room for nine seconds of speech while he finds out.
  void assume(int roomLevel);
  bool speaking() const { return state_ == State::Speaking; }
  uint32_t heardMs() const { return heardFrames_ * kFrameMs; }  // after Ended: from the first loud moment to now
  int roomLevel() const { return static_cast<int>(floor_ + 0.5f); }  // how loud the room is with nobody speaking
  int speechLevel() const { return threshold(); }                    // ... and how loud a moment must be to count as speech

 private:
  enum class State { Idle, Speaking, Deaf };
  uint8_t threshold() const;

  State state_ = State::Idle;
  float floor_ = 2.0f;        // how loud the room is with nobody speaking
  uint32_t loudRun_ = 0;      // loud frames in a row (Idle)
  uint32_t heardFrames_ = 0;  // frames since the first loud one (Speaking)
  uint32_t quietRun_ = 0;     // quiet frames in a row (Speaking, Deaf)
};

}  // namespace hal
