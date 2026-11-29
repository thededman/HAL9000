#include <unity.h>

#include <string>

#include "hal_solo.h"

void setUp() {}
void tearDown() {}

using hal::Solo;
using State = hal::Solo::State;

// Someone speaks, and the recogniser says what it was.
static hal::SoloDo say(Solo& hal, const char* heard, uint32_t now) {
  const hal::SoloDo sent = hal.onSaid(now);
  TEST_ASSERT_TRUE_MESSAGE(sent.check, heard);
  return hal.onHeard(heard, now + 400);
}

void test_hey_hal_and_a_question_is_asked() {
  Solo hal;
  TEST_ASSERT_EQUAL_STRING("LISTENING FOR \"HEY HAL\"", hal.status(0).c_str());
  const hal::SoloDo out = say(hal, "Hey HAL, what time is it?", 5000);
  TEST_ASSERT_EQUAL_STRING("What time is it?", out.ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Thinking);
  TEST_ASSERT_EQUAL_STRING("What time is it?", hal.asked().c_str());
  TEST_ASSERT_EQUAL_STRING("THINKING", hal.status(5500).c_str());
  TEST_ASSERT_TRUE(hal.deaf(5500));
}

void test_he_says_the_answer_and_listens_again() {
  Solo hal;
  say(hal, "Hey HAL, what time is it?", 5000);
  const hal::SoloDo out = hal.onAnswer("Ten past four, Dave.", 7000);
  TEST_ASSERT_TRUE(out.speak);
  TEST_ASSERT_TRUE(hal.state() == State::Speaking);
  TEST_ASSERT_EQUAL_STRING("Ten past four, Dave.", hal.said().c_str());
  TEST_ASSERT_EQUAL_STRING("", hal.status(7100).c_str());  // his words are on the screen instead
  TEST_ASSERT_TRUE(hal.deaf(8000));                        // he doesn't listen to himself
  hal.onVoiceEnded(9000);
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  TEST_ASSERT_TRUE(hal.deaf(9000 + Solo::kSettleMs - 1));  // ... nor to the room for a moment after
  hal.tick(9000 + Solo::kSettleMs);
  TEST_ASSERT_FALSE(hal.deaf(9000 + Solo::kSettleMs));
  TEST_ASSERT_EQUAL_STRING("Ten past four, Dave.", hal.said().c_str());  // it stays up until the next question
}

void test_what_is_not_said_to_him_is_dropped() {
  Solo hal;
  const hal::SoloDo out = say(hal, "Could you pass me the long screwdriver", 5000);
  TEST_ASSERT_EQUAL_STRING("", out.ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  TEST_ASSERT_EQUAL_STRING("", hal.asked().c_str());  // kept nowhere
  // For a moment he says that he heard something, though not what: Dave can tell a missed
  // name from a deaf microphone.
  TEST_ASSERT_EQUAL_STRING("I HEARD THAT, BUT NOT \"HEY HAL\"", hal.status(5500).c_str());
  hal.tick(5400 + Solo::kMissedMs);
  TEST_ASSERT_EQUAL_STRING("LISTENING FOR \"HEY HAL\"", hal.status(5400 + Solo::kMissedMs).c_str());
  // A noise with no words in it is not worth a line, and his name clears the line at once.
  hal.onSaid(12000);
  hal.onHeard("", 12400);
  TEST_ASSERT_EQUAL_STRING("LISTENING FOR \"HEY HAL\"", hal.status(12500).c_str());
  say(hal, "Pass me the screwdriver", 14000);
  say(hal, "Hey HAL.", 16000);
  TEST_ASSERT_EQUAL_STRING("YES, DAVE?", hal.status(16500).c_str());
}

void test_called_by_name_he_waits_for_the_question() {
  Solo hal;
  hal::SoloDo out = say(hal, "Hey HAL.", 5000);
  TEST_ASSERT_EQUAL_STRING("", out.ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Called);
  TEST_ASSERT_EQUAL_STRING("YES, DAVE?", hal.status(5500).c_str());
  // The next thing said is the question, whatever its first words, and is sent as a follow-up.
  const hal::SoloDo sent = hal.onSaid(8000);
  TEST_ASSERT_TRUE(sent.check);
  TEST_ASSERT_TRUE(sent.follow);
  out = hal.onHeard("What's the capital of Peru?", 8400);
  TEST_ASSERT_EQUAL_STRING("What's the capital of Peru?", out.ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Thinking);
}

void test_a_call_with_nothing_after_it_lapses() {
  Solo hal;
  say(hal, "Hey HAL.", 5000);
  hal.tick(5400 + Solo::kCalledMs - 1);
  TEST_ASSERT_TRUE(hal.state() == State::Called);
  hal.tick(5400 + Solo::kCalledMs);
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  const hal::SoloDo sent = hal.onSaid(20000);
  TEST_ASSERT_FALSE(sent.follow);
  TEST_ASSERT_EQUAL_STRING("", hal.onHeard("What's the capital of Peru?", 20400).ask.c_str());
}

void test_a_follow_up_with_nothing_in_it_changes_nothing() {
  Solo hal;
  say(hal, "Hey HAL.", 5000);
  hal.onSaid(7000);
  TEST_ASSERT_EQUAL_STRING("", hal.onHeard("", 7400).ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Called);
}

void test_one_recording_at_a_time_and_not_in_a_flurry() {
  Solo hal;
  TEST_ASSERT_TRUE(hal.onSaid(5000).check);
  TEST_ASSERT_FALSE(hal.onSaid(5300).check);  // the first is still being checked
  hal.onHeard("the weather is nice", 5400);
  TEST_ASSERT_FALSE(hal.onSaid(5000 + Solo::kFlurryMs - 1).check);
  TEST_ASSERT_TRUE(hal.onSaid(5000 + Solo::kFlurryMs).check);
}

void test_nothing_is_sent_while_he_is_busy_or_switched_off() {
  Solo hal;
  say(hal, "Hey HAL, what time is it?", 5000);
  TEST_ASSERT_FALSE(hal.onSaid(6000).check);  // thinking
  hal.onAnswer("Ten past four, Dave.", 7000);
  TEST_ASSERT_FALSE(hal.onSaid(8000).check);  // speaking
  hal.onVoiceEnded(9000);
  hal.tick(12000);
  hal.setMuted(true, 12000);
  TEST_ASSERT_TRUE(hal.deaf(12500));
  TEST_ASSERT_FALSE(hal.onSaid(12500).check);
  TEST_ASSERT_EQUAL_STRING("MICROPHONE OFF", hal.status(12500).c_str());
  hal.setMuted(false, 13000);
  TEST_ASSERT_TRUE(hal.deaf(13000 + Solo::kSettleMs - 1));  // the key's click is not a remark
  TEST_ASSERT_TRUE(hal.onSaid(13000 + Solo::kSettleMs).check);
}

void test_muted_while_a_recording_is_checked_drops_it() {
  Solo hal;
  hal.onSaid(5000);
  hal.setMuted(true, 5100);
  TEST_ASSERT_EQUAL_STRING("", hal.onHeard("Hey HAL, what time is it?", 5400).ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
}

void test_a_tap_stops_him_or_calls_it_off() {
  Solo hal;
  say(hal, "Hey HAL, tell me about Jupiter.", 5000);
  hal::SoloDo out = hal.onTap(6000);  // never mind
  TEST_ASSERT_TRUE(out.drop);
  TEST_ASSERT_FALSE(out.hush);
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  TEST_ASSERT_FALSE(hal.onAnswer("It is very large, Dave.", 6500).speak);  // an answer that comes anyway is not said
  hal.tick(9000);
  say(hal, "Hey HAL, tell me about Jupiter.", 9000);
  hal.onAnswer("It is very large, Dave.", 10000);
  out = hal.onTap(10500);  // that will do
  TEST_ASSERT_TRUE(out.hush);
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  hal.tick(13000);
  say(hal, "Hey HAL.", 13000);
  TEST_ASSERT_FALSE(hal.onTap(14000).hush);  // called, then waved away
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  TEST_ASSERT_FALSE(hal.onTap(20000).hush);  // nothing to stop
  TEST_ASSERT_FALSE(hal.onTap(20000).drop);
}

void test_trouble_is_said_plainly_and_passes() {
  Solo hal;
  say(hal, "Hey HAL, what time is it?", 5000);
  hal.onFailed("offline", 6500);
  TEST_ASSERT_TRUE(hal.state() == State::Listening);
  TEST_ASSERT_EQUAL_STRING("THE BRAIN ISN'T RUNNING, DAVE", hal.status(7000).c_str());
  hal.tick(6500 + Solo::kTroubleMs);
  TEST_ASSERT_EQUAL_STRING("LISTENING FOR \"HEY HAL\"", hal.status(6500 + Solo::kTroubleMs).c_str());
  TEST_ASSERT_EQUAL_STRING("THE BRAIN IS TAKING TOO LONG, DAVE", hal::soloTrouble("timeout").c_str());
  TEST_ASSERT_EQUAL_STRING("THE BRAIN DOESN'T KNOW MY KEY", hal::soloTrouble("bad-key").c_str());
  TEST_ASSERT_EQUAL_STRING("SOMETHING WENT WRONG IN THE BRAIN (bad-reply)", hal::soloTrouble("bad-reply").c_str());
  TEST_ASSERT_EQUAL_STRING("", hal::soloTrouble("cancelled").c_str());
}

void test_a_recording_that_cannot_be_checked_is_quiet_unless_the_brain_is_gone() {
  Solo hal;
  hal.onSaid(5000);
  hal.onUnheard("timeout", 9000);  // nobody is known to have asked anything
  TEST_ASSERT_EQUAL_STRING("LISTENING FOR \"HEY HAL\"", hal.status(9000).c_str());
  TEST_ASSERT_TRUE(hal.onSaid(10000).check);  // and he goes on listening
  hal.onUnheard("offline", 10100);
  TEST_ASSERT_EQUAL_STRING("THE BRAIN ISN'T RUNNING, DAVE", hal.status(10200).c_str());
}

void test_a_typed_question_is_asked_too() {
  Solo hal;
  const hal::SoloDo out = hal.onTyped("  what is the\ttallest mountain? \n", 1000);
  TEST_ASSERT_EQUAL_STRING("what is the tallest mountain?", out.ask.c_str());
  TEST_ASSERT_TRUE(hal.state() == State::Thinking);
  TEST_ASSERT_EQUAL_STRING("", hal.onTyped("and the second?", 1500).ask.c_str());  // one at a time
  TEST_ASSERT_EQUAL_STRING("", Solo().onTyped("   ", 0).ask.c_str());
}

void test_a_question_is_kept_printable_and_short() {
  Solo hal;
  hal.onSaid(5000);
  hal.onHeard("Hey HAL.", 5400);
  hal.onSaid(7000);
  const std::string heard = std::string("caf\xc3\xa9 ") + std::string(300, 'x');
  const hal::SoloDo out = hal.onHeard(heard, 7400);
  TEST_ASSERT_EQUAL_UINT(Solo::kMaxQuestion, out.ask.size());
  TEST_ASSERT_EQUAL_STRING("caf xxx", out.ask.substr(0, 7).c_str());
}

void test_without_a_brain_or_a_microphone_he_says_so() {
  Solo hal;
  hal.setMicrophone(false);
  TEST_ASSERT_EQUAL_STRING("NO MICROPHONE", hal.status(0).c_str());
  TEST_ASSERT_TRUE(hal.deaf(0));
  TEST_ASSERT_FALSE(hal.onSaid(1000).check);
  TEST_ASSERT_EQUAL_STRING("what time is it", hal.onTyped("what time is it", 1000).ask.c_str());  // typing still works
  // Open, but not a sound from it: macOS has not been told he may listen.
  Solo unheard;
  unheard.setSilent(true);
  TEST_ASSERT_EQUAL_STRING("I HEAR ONLY SILENCE: MAY I USE THE MICROPHONE?", unheard.status(0).c_str());
  unheard.setMuted(true, 0);
  TEST_ASSERT_EQUAL_STRING("MICROPHONE OFF", unheard.status(0).c_str());  // switched off says so first
  unheard.setMuted(false, 0);
  unheard.setSilent(false);
  TEST_ASSERT_EQUAL_STRING("LISTENING FOR \"HEY HAL\"", unheard.status(0).c_str());
  Solo other;
  other.setBrain(false);
  TEST_ASSERT_EQUAL_STRING("NO BRAIN IN MY SETTINGS", other.status(0).c_str());
  TEST_ASSERT_FALSE(other.onSaid(1000).check);
  TEST_ASSERT_EQUAL_STRING("", other.onTyped("what time is it", 1000).ask.c_str());
}

void test_time_wrapping_round_changes_nothing() {
  Solo hal;
  const uint32_t late = 0xFFFFFF00u;  // 256 ms before the clock wraps
  say(hal, "Hey HAL.", late - 400);
  TEST_ASSERT_TRUE(hal.state() == State::Called);
  hal.tick(late + 1000);  // past the wrap, well inside the wait
  TEST_ASSERT_TRUE(hal.state() == State::Called);
  TEST_ASSERT_TRUE(hal.onSaid(late + 2000).follow);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_hey_hal_and_a_question_is_asked);
  RUN_TEST(test_he_says_the_answer_and_listens_again);
  RUN_TEST(test_what_is_not_said_to_him_is_dropped);
  RUN_TEST(test_called_by_name_he_waits_for_the_question);
  RUN_TEST(test_a_call_with_nothing_after_it_lapses);
  RUN_TEST(test_a_follow_up_with_nothing_in_it_changes_nothing);
  RUN_TEST(test_one_recording_at_a_time_and_not_in_a_flurry);
  RUN_TEST(test_nothing_is_sent_while_he_is_busy_or_switched_off);
  RUN_TEST(test_muted_while_a_recording_is_checked_drops_it);
  RUN_TEST(test_a_tap_stops_him_or_calls_it_off);
  RUN_TEST(test_trouble_is_said_plainly_and_passes);
  RUN_TEST(test_a_recording_that_cannot_be_checked_is_quiet_unless_the_brain_is_gone);
  RUN_TEST(test_a_typed_question_is_asked_too);
  RUN_TEST(test_a_question_is_kept_printable_and_short);
  RUN_TEST(test_without_a_brain_or_a_microphone_he_says_so);
  RUN_TEST(test_time_wrapping_round_changes_nothing);
  return UNITY_END();
}
