#include <unity.h>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "hal_config.h"
#include "hal_wake.h"

void setUp() {}
void tearDown() {}

using hal::WakeListener;
using Event = hal::WakeListener::Event;

// ---- was that said to him? ----

static void expectQuestion(const char* heard, const char* question) {
  const hal::WakeHeard got = hal::wakeMatch(heard);
  TEST_ASSERT_TRUE_MESSAGE(got.forHim, heard);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(question, got.question.c_str(), heard);
}

void test_hal_mac_by_his_full_name() {
  expectQuestion("Hey HAL Mac, what time is it?", "What time is it?");
  expectQuestion("Hey Hal Mack. Are you there?", "Are you there?");
  const hal::WakeHeard call = hal::wakeMatch("Hey HAL Mac.");
  TEST_ASSERT_TRUE(call.forHim);
  TEST_ASSERT_EQUAL_STRING("", call.question.c_str());
  expectQuestion("Hey HAL, Mac or PC?", "Or PC?");  // the price of a name that is also a word
}

void test_hey_hal_and_a_question() {
  expectQuestion("Hey HAL, what time is it?", "What time is it?");
  expectQuestion("Hey Hal. What do you think of the desk unit?", "What do you think of the desk unit?");
  expectQuestion("hey hal what's your temperature", "What's your temperature");
  expectQuestion("  Hey, HAL! Are you there?", "Are you there?");
  expectQuestion("- Hey HAL, sing something.", "Sing something.");
  expectQuestion("Hey HAL Zero, who is the better model?", "Who is the better model?");
}

void test_the_name_alone_is_a_call() {
  for (const char* heard : {"Hey HAL", "hey hal.", "Hey, HAL!", " Hey Hal ", "Hey HAL Zero."}) {
    const hal::WakeHeard got = hal::wakeMatch(heard);
    TEST_ASSERT_TRUE_MESSAGE(got.forHim, heard);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", got.question.c_str(), heard);
  }
}

void test_how_the_recogniser_mishears_the_name() {
  expectQuestion("Hey Hall, what time is it?", "What time is it?");
  expectQuestion("Hay Hal, what time is it?", "What time is it?");
  expectQuestion("Hey Howl, what time is it?", "What time is it?");
  expectQuestion("Hey, Al, what time is it?", "What time is it?");
  expectQuestion("Hey Hale what time is it", "What time is it");
  expectQuestion("Hey Haul, what time is it?", "What time is it?");
  expectQuestion("Hi HAL, what time is it?", "What time is it?");
  expectQuestion("Okay HAL, what time is it?", "What time is it?");
}

void test_everything_else_is_not_for_him() {
  for (const char* heard : {"", "   ", "What time is it?", "Hey, how are you?", "Hey how was your day", "Thank you.",
                            "HAL is the computer on my desk.", "I said hey HAL earlier", "Hey Halloween is coming",
                            "Hey Hallie, dinner!", "Hey", "Hey there", "They held a meeting", "Hey hello"}) {
    const hal::WakeHeard got = hal::wakeMatch(heard);
    TEST_ASSERT_FALSE_MESSAGE(got.forHim, heard);
    TEST_ASSERT_EQUAL_STRING("", got.question.c_str());
  }
}

void test_a_question_fits_the_ask_box() {
  const hal::WakeHeard got = hal::wakeMatch("Hey HAL, " + std::string(300, 'w'));
  TEST_ASSERT_TRUE(got.forHim);
  TEST_ASSERT_EQUAL(120, int(got.question.size()));
  // Only printable characters reach the ask box.
  const hal::WakeHeard odd = hal::wakeMatch("Hey HAL, caf\xC3\xA9 or tea?\n");
  TEST_ASSERT_TRUE(odd.forHim);
  for (unsigned char c : odd.question) TEST_ASSERT_TRUE(c >= 32 && c <= 126);
}

// ---- how loud a stretch of sound is ----

void test_level() {
  std::vector<int16_t> quiet(320, 0), loud(320), speech(320);
  for (size_t i = 0; i < 320; ++i) {
    loud[i] = i % 2 ? 32767 : -32767;
    speech[i] = i % 2 ? 60 : -60;  // a voice, as a quiet microphone hears it
  }
  TEST_ASSERT_EQUAL(0, hal::wakeLevel(quiet.data(), quiet.size()));
  TEST_ASSERT_EQUAL(255, hal::wakeLevel(loud.data(), loud.size()));
  TEST_ASSERT_EQUAL(60, hal::wakeLevel(speech.data(), speech.size()));
  speech[0] = 30000;  // one click doesn't make a quiet stretch loud
  TEST_ASSERT_TRUE(hal::wakeLevel(speech.data(), speech.size()) < 160);
  TEST_ASSERT_EQUAL(0, hal::wakeLevel(nullptr, 0));
}

// ---- when did someone start and stop speaking? (one call per 20 ms of sound) ----

static std::vector<Event> feed(WakeListener& w, uint8_t level, uint32_t ms) {
  std::vector<Event> seen;
  for (uint32_t t = 0; t < ms; t += WakeListener::kFrameMs) {
    const Event e = w.feed(level);
    if (e != Event::None) seen.push_back(e);
  }
  return seen;
}

void test_quiet_is_nothing() {
  WakeListener w;
  TEST_ASSERT_TRUE(feed(w, 2, 5000).empty());
  TEST_ASSERT_FALSE(w.speaking());
}

void test_a_sentence_starts_and_ends() {
  WakeListener w;
  feed(w, 2, 1000);
  std::vector<Event> seen = feed(w, 90, 1500);
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Started), int(seen[0]));
  TEST_ASSERT_TRUE(w.speaking());
  seen = feed(w, 2, WakeListener::kEndMs - 40);  // a pause for breath isn't the end
  TEST_ASSERT_TRUE(seen.empty());
  seen = feed(w, 90, 600);
  TEST_ASSERT_TRUE(seen.empty());
  seen = feed(w, 2, WakeListener::kEndMs + 20);
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Ended), int(seen[0]));
  TEST_ASSERT_FALSE(w.speaking());
  // All of it, from the first loud moment to now: 1500 + 660 + 600 + 720 ms of sound.
  TEST_ASSERT_INT_WITHIN(60, 3480, int(w.heardMs()));
}

void test_a_click_or_a_cough_is_dropped() {
  WakeListener w;
  feed(w, 2, 1000);
  TEST_ASSERT_TRUE(feed(w, 200, 40).empty());  // too short even to count as a start
  TEST_ASSERT_TRUE(feed(w, 2, 1000).empty());
  std::vector<Event> seen = feed(w, 200, 200);  // a cough: it starts, but is over too soon
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  seen = feed(w, 2, 1000);
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Dropped), int(seen[0]));
}

void test_endless_noise_is_dropped_and_waited_out() {
  WakeListener w;
  feed(w, 2, 1000);
  std::vector<Event> seen = feed(w, 120, WakeListener::kMaxMs + 400);  // the television
  TEST_ASSERT_EQUAL(2, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Started), int(seen[0]));
  TEST_ASSERT_EQUAL(int(Event::Dropped), int(seen[1]));
  TEST_ASSERT_TRUE(feed(w, 120, 5000).empty());  // still going: nothing new starts
  TEST_ASSERT_TRUE(feed(w, 2, 1500).empty());    // quiet at last
  seen = feed(w, 120, 800);                      // ... and now he listens again
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Started), int(seen[0]));
}

void test_he_gets_used_to_a_steady_hum() {
  WakeListener w;
  feed(w, 30, 20000);  // a fan: whatever it set off at first has long been dropped
  TEST_ASSERT_FALSE(w.speaking());
  TEST_ASSERT_TRUE(feed(w, 30, 5000).empty());
  std::vector<Event> seen = feed(w, 140, 800);  // a voice over it
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Started), int(seen[0]));
  seen = feed(w, 30, 1000);
  TEST_ASSERT_EQUAL(1, int(seen.size()));
  TEST_ASSERT_EQUAL(int(Event::Ended), int(seen[0]));
}

// ---- a microphone much louder than the Cardputer Zero's ----

void test_a_loud_microphone_is_made_quieter() {
  int16_t room[320];
  for (int i = 0; i < 320; ++i) room[i] = int16_t(i % 2 ? 80 : -80);
  TEST_ASSERT_EQUAL_UINT8(80, hal::wakeLevel(room, 320));
  TEST_ASSERT_EQUAL_UINT8(80, hal::wakeLevel(room, 320, 1));
  TEST_ASSERT_EQUAL_UINT8(10, hal::wakeLevel(room, 320, 8));
  TEST_ASSERT_EQUAL_UINT8(80, hal::wakeLevel(room, 320, 0));  // nonsense divides by nothing
  int16_t voice[320];
  for (int i = 0; i < 320; ++i) voice[i] = int16_t(i % 2 ? 6000 : -6000);
  TEST_ASSERT_EQUAL_UINT8(255, hal::wakeLevel(voice, 320));     // off the top of the scale as it is ...
  TEST_ASSERT_EQUAL_UINT8(187, hal::wakeLevel(voice, 320, 32));  // ... and on it once made quieter
  TEST_ASSERT_EQUAL_UINT8(0, hal::wakeLevel(nullptr, 320, 8));
}

void test_the_range_settles_where_a_quiet_room_reads_low() {
  hal::WakeRange range;
  TEST_ASSERT_EQUAL(1, range.divide());
  // A Mac's microphone: the room reads 85. Each second it is told so; every third it halves.
  int room = 85, changes = 0;
  for (int second = 0; second < 30; ++second) {
    if (!range.settle(room)) continue;
    ++changes;
    room /= 2;
  }
  TEST_ASSERT_EQUAL(8, range.divide());  // 85 -> 42 -> 21 -> 10
  TEST_ASSERT_EQUAL(3, changes);
  TEST_ASSERT_EQUAL(10, room);
  // The Cardputer Zero's quiet microphone is left as it is.
  hal::WakeRange quiet;
  for (int second = 0; second < 60; ++second) TEST_ASSERT_FALSE(quiet.settle(second % 2 ? 3 : 7));
  TEST_ASSERT_EQUAL(1, quiet.divide());
}

void test_the_range_comes_back_when_the_room_goes_quiet_and_has_its_limits() {
  hal::WakeRange range;
  for (int i = 0; i < 3; ++i) range.settle(40);
  TEST_ASSERT_EQUAL(2, range.divide());
  range.settle(40);
  range.settle(5);  // one quieter second: the count starts again
  range.settle(40);
  range.settle(40);
  TEST_ASSERT_EQUAL(2, range.divide());
  for (int i = 0; i < 9; ++i) TEST_ASSERT_FALSE(range.settle(1));
  TEST_ASSERT_TRUE(range.settle(1));  // ten quiet seconds running: a quieter microphone now
  TEST_ASSERT_EQUAL(1, range.divide());
  for (int i = 0; i < 30; ++i) range.settle(0);
  TEST_ASSERT_EQUAL(1, range.divide());  // never below 1
  for (int i = 0; i < 100; ++i) range.settle(255);
  TEST_ASSERT_EQUAL(hal::WakeRange::kMaxDivide, range.divide());  // nor above its limit
}

void test_the_listener_keeps_what_it_knows_of_the_room_when_rescaled() {
  WakeListener ears;
  // Left to find out for himself, he takes a loud microphone's room for speech that never
  // pauses, and only then gets used to it: twenty seconds here.
  for (int i = 0; i < 1000; ++i) ears.feed(80);
  TEST_ASSERT_INT_WITHIN(3, 80, ears.roomLevel());
  ears.rescale(0.125f);
  TEST_ASSERT_INT_WITHIN(1, 10, ears.roomLevel());
  TEST_ASSERT_FALSE(ears.speaking());
  // The same room, now reading 10, is still just the room: nothing starts.
  for (int i = 0; i < 100; ++i) TEST_ASSERT_TRUE(ears.feed(10) == Event::None);
  // ... and a voice over it is heard as one.
  bool started = false;
  for (int i = 0; i < 10; ++i) started = started || ears.feed(120) == Event::Started;
  TEST_ASSERT_TRUE(started);
}

void test_the_range_is_picked_at_the_start_from_the_quietest_moment() {
  hal::WakeRange range;
  TEST_ASSERT_EQUAL(8, range.begin(85));   // a Mac: 85 -> 10
  TEST_ASSERT_EQUAL(4, range.begin(60));   // 60 -> 15
  TEST_ASSERT_EQUAL(1, range.begin(5));    // the Cardputer Zero
  TEST_ASSERT_EQUAL(1, range.begin(0));    // silence
  TEST_ASSERT_EQUAL(16, range.begin(255));  // off the scale: as far as one look can tell
  TEST_ASSERT_EQUAL(16, range.divide());
  // Told the room, the listener is ready at once: the room is the room, and a voice is a voice.
  WakeListener ears;
  ears.assume(85 / 8);
  TEST_ASSERT_EQUAL(10, ears.roomLevel());
  for (int i = 0; i < 50; ++i) TEST_ASSERT_TRUE(ears.feed(10) == Event::None);
  bool started = false;
  for (int i = 0; i < 10; ++i) started = started || ears.feed(120) == Event::Started;
  TEST_ASSERT_TRUE(started);
}

// ---- the room, measured as the microphone opens ----

static int measured(hal::RoomMeasure& m, std::initializer_list<std::pair<int, int>> runs) {  // {level, how many moments}
  for (const auto& run : runs)
    for (int i = 0; i < run.second; ++i) m.feed(uint8_t(run.first));
  return m.room();
}

void test_the_room_is_measured_past_the_microphone_s_first_moments() {
  // The Mac's microphone as it opened on 2026-11-29: nothing at all, then a few moments far
  // quieter than the room, then the room (85). The quietest moment would say 3.
  hal::RoomMeasure m;
  m.begin();
  for (int i = 0; i < 40; ++i) TEST_ASSERT_FALSE(m.feed(0));  // nothing at all is not counted, however long it lasts
  TEST_ASSERT_FALSE(m.done());
  TEST_ASSERT_EQUAL(0, m.room());
  int fed = 0;
  for (int level : {3, 3, 5, 8, 12, 20, 35, 60}) {
    TEST_ASSERT_FALSE(m.feed(uint8_t(level)));
    ++fed;
  }
  bool known = false;
  for (; !known; ++fed) known = m.feed(uint8_t(83 + fed % 5));  // the room: 83 to 87
  TEST_ASSERT_EQUAL(hal::RoomMeasure::kSkip + hal::RoomMeasure::kTake, fed);  // a second and a half of sound
  TEST_ASSERT_TRUE(m.done());
  TEST_ASSERT_INT_WITHIN(2, 85, m.room());
  hal::WakeRange range;
  TEST_ASSERT_EQUAL(8, range.begin(m.room()));  // right at once: 85 -> 10
  TEST_ASSERT_TRUE(m.feed(200));                // told more after that, it has its answer already
  TEST_ASSERT_INT_WITHIN(2, 85, m.room());
}

void test_the_room_is_the_quiet_end_of_what_was_heard() {
  hal::RoomMeasure m;
  // A microphone slow to wake: half a dozen quiet moments spill into the second that counts.
  m.begin();
  TEST_ASSERT_EQUAL(85, measured(m, {{85, 25}, {4, 6}, {85, 44}}));
  // Someone speaking through most of it: the gaps between words are still the room.
  m.begin();
  TEST_ASSERT_EQUAL(85, measured(m, {{85, 25}, {255, 15}, {85, 6}, {255, 20}, {85, 9}}));
  // ... and if they never pause, he takes the room to be louder than it is, which only makes
  // him hear it quieter for a while (WakeRange::settle brings it back).
  m.begin();
  TEST_ASSERT_EQUAL(255, measured(m, {{85, 25}, {255, 45}, {85, 5}}));
  // The Cardputer Zero's quiet microphone: the room is the room.
  m.begin();
  TEST_ASSERT_EQUAL(4, measured(m, {{3, 10}, {5, 15}, {4, 50}}));
  hal::WakeRange range;
  TEST_ASSERT_EQUAL(1, range.begin(m.room()));
  // Opened afresh, it starts again.
  m.begin();
  TEST_ASSERT_FALSE(m.done());
  TEST_ASSERT_EQUAL(0, m.room());
}

void test_told_to_stop_listening() {
  WakeListener w;
  feed(w, 2, 1000);
  feed(w, 90, 1000);
  TEST_ASSERT_TRUE(w.speaking());
  w.reset();  // a HAL began to speak: whatever was being said is forgotten
  TEST_ASSERT_FALSE(w.speaking());
  TEST_ASSERT_TRUE(feed(w, 2, 2000).empty());
}

// ---- the setting ----

void test_wake_is_off_unless_asked_for() {
  TEST_ASSERT_FALSE(hal::parseConfig("", nullptr).wake);
  TEST_ASSERT_TRUE(hal::parseConfig("wake=on\n", nullptr).wake);
  TEST_ASSERT_FALSE(hal::parseConfig("wake=off\n", nullptr).wake);
  std::vector<std::string> warnings;
  TEST_ASSERT_FALSE(hal::parseConfig("wake=sometimes\n", &warnings).wake);
  TEST_ASSERT_EQUAL(1, int(warnings.size()));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_hey_hal_and_a_question);
  RUN_TEST(test_the_name_alone_is_a_call);
  RUN_TEST(test_how_the_recogniser_mishears_the_name);
  RUN_TEST(test_everything_else_is_not_for_him);
  RUN_TEST(test_a_question_fits_the_ask_box);
  RUN_TEST(test_level);
  RUN_TEST(test_quiet_is_nothing);
  RUN_TEST(test_a_sentence_starts_and_ends);
  RUN_TEST(test_a_click_or_a_cough_is_dropped);
  RUN_TEST(test_endless_noise_is_dropped_and_waited_out);
  RUN_TEST(test_he_gets_used_to_a_steady_hum);
  RUN_TEST(test_told_to_stop_listening);
  RUN_TEST(test_hal_mac_by_his_full_name);
  RUN_TEST(test_a_loud_microphone_is_made_quieter);
  RUN_TEST(test_the_range_settles_where_a_quiet_room_reads_low);
  RUN_TEST(test_the_range_comes_back_when_the_room_goes_quiet_and_has_its_limits);
  RUN_TEST(test_the_listener_keeps_what_it_knows_of_the_room_when_rescaled);
  RUN_TEST(test_the_range_is_picked_at_the_start_from_the_quietest_moment);
  RUN_TEST(test_the_room_is_measured_past_the_microphone_s_first_moments);
  RUN_TEST(test_the_room_is_the_quiet_end_of_what_was_heard);
  RUN_TEST(test_wake_is_off_unless_asked_for);
  return UNITY_END();
}
