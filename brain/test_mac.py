"""HAL Mac: the HAL on the computer itself. He answers Dave alone, and is in no conversation
among the others; and when two HALs hear the same words, only one of them is told."""
import unittest

from . import cast, persona, voice
from .clips import ClipStore
from .core import Brain
from .fakes import FakeEars, FakeProvider, FakeVoice, make_wav
from .memory import ChatMemory
from .shared_ears import HUSH, WINDOW, SharedEars, same_words
from .test_server import ServerCase


class HalMacTest(unittest.TestCase):
    def test_he_is_known_but_apart_from_the_five(self):
        mac = cast.member("mac")
        self.assertEqual((mac.name, mac.kind, mac.voice), ("HAL Mac", "voice", "mac"))
        self.assertNotIn("mac", cast.ORDER)
        self.assertEqual(len(cast.MEMBERS), 5)
        self.assertEqual([m.id for m in cast.EVERYONE], list(cast.ORDER) + ["mac"])

    def test_he_is_in_no_conversation(self):
        for ids in (("zero", "mac"), ("mac", "desk", "nano")):
            with self.assertRaises(ValueError):
                cast.check_cast(ids)
        with self.assertRaises(ValueError):
            cast.parse_cast("zero,desk,mac")

    def test_what_he_is_told(self):
        prompt = persona.system_prompt("mac", ["CPU 12 percent"], today="Saturday 28 November 2026")
        self.assertIn("You are HAL Mac", prompt)
        self.assertIn("Never quote a film", prompt)
        self.assertIn("CPU 12 percent", prompt)
        self.assertNotIn("[SHOW", prompt)  # he has no screens to bring up
        self.assertEqual(persona.split_show("Certainly. [SHOW wall]", "mac"), ("Certainly.", None))

    def test_his_lines_are_cleaned_like_anyone_s(self):
        self.assertEqual(persona.clean("HAL Mac: All is in order, Dave."), "All is in order, Dave.")
        self.assertTrue(persona.OWN_WORDS["mac"].endswith("."))
        self.assertFalse(persona.is_film_line(persona.OWN_WORDS["mac"]))

    def test_he_has_a_voice_of_his_own(self):
        tool = voice._make_voice()
        tone = tool.VOICES["mac"]
        self.assertEqual((tone.model, tone.rate, tone.codec), (tool.VOICE, tool.RATE, tool.CODEC))
        self.assertNotEqual(tone, tool.VOICES["desk"])
        self.assertNotEqual(tone, tool.VOICES["zero"])

    def test_he_answers_and_remembers_his_own_talk_only(self):
        provider, spoken = FakeProvider(["Everything is in order, Dave.", "Reply for Zero."]), FakeVoice()
        brain = Brain(provider, spoken, FakeEars(), ClipStore(), ChatMemory())
        line = brain.ask("mac", [], "How is the computer?")
        self.assertEqual((line.who, line.text), ("mac", "Everything is in order, Dave."))
        self.assertEqual(spoken.said, [("mac", "Everything is in order, Dave.")])
        brain.ask("zero", [], "And you?")
        system, messages = provider.calls[1]
        self.assertIn("You are HAL Zero", system)
        self.assertEqual(messages, [{"role": "user", "content": "And you?"}])  # nothing of HAL Mac's talk
        self.assertEqual(len(brain.memory.history("mac")), 2)


class SameWordsTest(unittest.TestCase):
    def test_two_microphones_one_remark(self):
        self.assertTrue(same_words("Hey HAL, what time is it?", "hey hal what time is it"))
        self.assertTrue(same_words("Hey HAL, what's the time in Tokyo right now?", "HAL, what's the time in Tokyo right now"))
        self.assertTrue(same_words("Hey HAL.", "Hey, Al!"))  # a bare call, spelt two ways
        self.assertFalse(same_words("Hey HAL, what time is it?", "Could you pass me the long screwdriver"))


class SharedEarsTest(unittest.TestCase):
    def test_one_listener_is_always_told(self):
        ears = SharedEars()
        for at in (0.0, 0.5, 30.0):
            self.assertEqual(ears.settle("zero", at, "Hey HAL, what time is it?"), "Hey HAL, what time is it?")

    def test_the_second_to_hear_the_same_words_is_told_nothing(self):
        ears = SharedEars()
        self.assertEqual(ears.settle("mac", 10.0, "Hey HAL, what time is it?"), "Hey HAL, what time is it?")
        self.assertEqual(ears.settle("zero", 10.9, "Hey Hal what time is it"), "")
        # ... whichever of them it was, and even when the later recording was sent first.
        ears = SharedEars()
        self.assertEqual(ears.settle("zero", 10.9, "Hey HAL, what time is it?"), "Hey HAL, what time is it?")
        self.assertEqual(ears.settle("mac", 10.2, "Hey HAL, what time is it?"), "")

    def test_different_words_or_different_moments_are_two_remarks(self):
        ears = SharedEars()
        ears.settle("mac", 10.0, "Hey HAL, what time is it?")
        self.assertEqual(ears.settle("zero", 10.5, "Could you pass me the long screwdriver"),
                         "Could you pass me the long screwdriver")
        ears = SharedEars()
        ears.settle("mac", 10.0, "Hey HAL, what time is it?")
        self.assertEqual(ears.settle("zero", 10.0 + WINDOW + 0.1, "Hey HAL, what time is it?"), "Hey HAL, what time is it?")

    def test_the_question_after_a_bare_call_goes_to_the_one_who_was_called(self):
        ears = SharedEars()
        self.assertEqual(ears.settle("mac", 10.0, "Hey HAL."), "Hey HAL.")
        self.assertEqual(ears.settle("zero", 10.4, "Hey, Al."), "")
        # Dave's question, three seconds on. HAL Zero's copy arrives first and is told nothing;
        # HAL Mac, who was called, is told.
        self.assertEqual(ears.settle("zero", 13.0, "What time is it?"), "")
        self.assertEqual(ears.settle("mac", 13.3, "What time is it?", follow=True), "What time is it?")
        # A program too old to say it is following still gets its question.
        ears = SharedEars()
        ears.settle("zero", 10.0, "Hey HAL.")
        ears.settle("mac", 10.4, "Hey HAL.")
        self.assertEqual(ears.settle("mac", 13.0, "What time is it?"), "")
        self.assertEqual(ears.settle("zero", 13.3, "What time is it?"), "What time is it?")

    def test_a_follow_up_is_told_even_when_the_other_heard_it_first(self):
        ears = SharedEars()
        ears.settle("mac", 10.0, "Hey HAL.")           # only HAL Mac heard the call
        self.assertEqual(ears.settle("zero", 13.0, "What time is it?"), "What time is it?")  # (not for him: he drops it)
        self.assertEqual(ears.settle("mac", 13.3, "What time is it?", follow=True), "What time is it?")

    def test_the_hush_ends(self):
        ears = SharedEars()
        ears.settle("mac", 10.0, "Hey HAL, what time is it?")
        self.assertEqual(ears.settle("zero", 10.5, "Hey HAL, what time is it?"), "")
        self.assertEqual(ears.settle("zero", 10.5 + HUSH - 0.1, "Hey HAL, are you there?"), "")
        self.assertEqual(ears.settle("zero", 10.5 + HUSH + 0.1, "Hey HAL, are you there?"), "Hey HAL, are you there?")

    def test_nothing_heard_and_nobody_named_change_nothing(self):
        ears = SharedEars()
        self.assertEqual(ears.settle("mac", 10.0, ""), "")
        self.assertEqual(ears.settle("", 10.0, "Hey HAL."), "Hey HAL.")
        self.assertEqual(ears.settle("zero", 10.2, "Hey HAL."), "Hey HAL.")


class HearServerTest(ServerCase):
    def heard(self, path):
        status, body, _ = self.call("POST", path, make_wav(1.0))
        self.assertEqual(status, 200)
        self.assertTrue(body.startswith(b"heard=") and body.endswith(b"\n"), body)
        return body[len(b"heard="):-1].decode()

    def test_two_hals_send_the_same_words_and_one_is_told(self):
        self.ears.text = "Hey HAL, what time is it?"
        self.assertEqual(self.heard("/hear?wake=1&who=mac"), "Hey HAL, what time is it?")
        self.assertEqual(self.heard("/hear?wake=1&who=zero"), "")
        self.assertEqual(self.heard("/hear?wake=1&who=zero&follow=1"), "Hey HAL, what time is it?")

    def test_a_recording_from_the_talk_key_is_never_held_back(self):
        self.ears.text = "What time is it?"
        self.assertEqual(self.heard("/hear?wake=1&who=mac"), "What time is it?")
        self.assertEqual(self.heard("/hear?who=zero"), "What time is it?")  # no wake: he held his key

    def test_hals_that_do_not_say_who_they_are_are_told_apart_by_address(self):
        self.ears.text = "Hey HAL."
        self.assertEqual(self.heard("/hear?wake=1"), "Hey HAL.")
        self.assertEqual(self.heard("/hear?wake=1"), "Hey HAL.")  # the same address: the same HAL
        self.assertEqual(self.heard("/hear?wake=1&who=mac"), "")


if __name__ == "__main__":
    unittest.main()
