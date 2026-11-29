#include <unity.h>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "hal_config.h"
#include "hal_door.h"
#include "hal_sha256.h"

void setUp() {}
void tearDown() {}

static std::string hexOf(const std::array<uint8_t, 32>& d) { return hal::toHex(d.data(), d.size()); }

// ---- the hash (checked against the standard's own examples, and Python's library) ----

void test_sha256() {
  TEST_ASSERT_EQUAL_STRING("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", hexOf(hal::sha256("")).c_str());
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hexOf(hal::sha256("abc")).c_str());
  TEST_ASSERT_EQUAL_STRING("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
                           hexOf(hal::sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")).c_str());
  TEST_ASSERT_EQUAL_STRING("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
                           hexOf(hal::sha256(std::string(1000000, 'a'))).c_str());
}

void test_hmac() {  // RFC 4231, cases 1, 2, 3 and 6
  TEST_ASSERT_EQUAL_STRING("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
                           hexOf(hal::hmacSha256(std::string(20, '\x0b'), "Hi There")).c_str());
  TEST_ASSERT_EQUAL_STRING("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
                           hexOf(hal::hmacSha256("Jefe", "what do ya want for nothing?")).c_str());
  TEST_ASSERT_EQUAL_STRING("773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe",
                           hexOf(hal::hmacSha256(std::string(20, '\xaa'), std::string(50, '\xdd'))).c_str());
  TEST_ASSERT_EQUAL_STRING("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
                           hexOf(hal::hmacSha256(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First")).c_str());
}

void test_hex() {
  std::string bytes;
  TEST_ASSERT_TRUE(hal::fromHex("00ff10Ab", &bytes));
  TEST_ASSERT_EQUAL(4, int(bytes.size()));
  TEST_ASSERT_EQUAL_STRING("00ff10ab", hal::toHex(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()).c_str());
  for (const char* bad : {"0", "0g", "zz", " 00"}) TEST_ASSERT_FALSE(hal::fromHex(bad, &bytes));
  TEST_ASSERT_TRUE(hal::sameBytes("abc", "abc"));
  TEST_ASSERT_FALSE(hal::sameBytes("abc", "abd"));
  TEST_ASSERT_FALSE(hal::sameBytes("abc", "abcd"));
  TEST_ASSERT_TRUE(hal::sameBytes("", ""));
}

// ---- the proof that a press comes from HAL Zero ----

static const std::string kKey = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
static const std::string kNonce = "00112233445566778899aabbccddeeff";
static const uint8_t kRandom[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};

void test_proof_matches_the_reference() {  // (the values Python's hmac gives for the same key, nonce and button)
  TEST_ASSERT_EQUAL_STRING("c67dc3c86796bc506cb66a188630322626d09a11aac8134d269b5727178cb7bd", hal::doorProof(kKey, kNonce, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("869e815a681ab2875d0cae01de254aa2c1d20d2e7dfafefafb2ab861d1727579", hal::doorProof(kKey, kNonce, 2).c_str());
  TEST_ASSERT_EQUAL_STRING("", hal::doorProof("short", kNonce, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("", hal::doorProof(kKey, "nonsense", 1).c_str());
  TEST_ASSERT_EQUAL_STRING("", hal::doorProof(kKey, kNonce, 3).c_str());
}

void test_keys() {
  TEST_ASSERT_TRUE(hal::validDoorKey(kKey));
  for (const std::string& bad : {std::string(""), std::string(63, 'a'), std::string(65, 'a'), std::string(64, 'g'),
                                 std::string(64, 'A'), std::string(64, '0')})  // (all zeros is no key at all)
    TEST_ASSERT_FALSE_MESSAGE(hal::validDoorKey(bad), bad.c_str());
}

void test_lines() {
  TEST_ASSERT_EQUAL_STRING(("NONCE " + kNonce).c_str(), hal::doorNonceLine(kNonce).c_str());
  std::string nonce;
  TEST_ASSERT_TRUE(hal::parseDoorNonce("NONCE " + kNonce, &nonce));
  TEST_ASSERT_EQUAL_STRING(kNonce.c_str(), nonce.c_str());
  TEST_ASSERT_TRUE(hal::parseDoorNonce("NONCE " + kNonce + "\r", &nonce));
  for (const std::string& bad : {std::string("NONCE"), "NONCE " + kNonce.substr(1), "NONCE " + kNonce + "00", "nonce " + kNonce,
                                 "NONCE " + std::string(32, 'G'), std::string("")})
    TEST_ASSERT_FALSE_MESSAGE(hal::parseDoorNonce(bad, &nonce), bad.c_str());
  TEST_ASSERT_EQUAL_STRING(("PRESS 2 " + hal::doorProof(kKey, kNonce, 2)).c_str(), hal::doorPressLine(2, hal::doorProof(kKey, kNonce, 2)).c_str());
}

// ---- the board's side: who may press, and how often ----

static std::string press(hal::DoorGate& gate, int button, uint32_t now, const std::string& key = kKey) {
  std::string nonce;
  hal::parseDoorNonce(gate.greet(kRandom, now), &nonce);
  return hal::doorPressLine(button, hal::doorProof(key, nonce, button));
}

void test_a_true_press_is_pressed() {
  hal::DoorGate gate(kKey);
  TEST_ASSERT_TRUE(gate.ready());
  TEST_ASSERT_EQUAL_STRING(("NONCE " + kNonce).c_str(), gate.greet(kRandom, 1000).c_str());
  hal::DoorGate::Verdict v = gate.onLine(hal::doorPressLine(1, hal::doorProof(kKey, kNonce, 1)), 1200);
  TEST_ASSERT_EQUAL(1, v.press);
  TEST_ASSERT_EQUAL_STRING("OK 1", v.reply.c_str());
  v = gate.onLine(press(gate, 2, 10000), 10100);
  TEST_ASSERT_EQUAL(2, v.press);
  TEST_ASSERT_EQUAL_STRING("OK 2", v.reply.c_str());
}

void test_a_number_is_good_once_and_not_for_long() {
  hal::DoorGate gate(kKey);
  const std::string line = press(gate, 1, 1000);
  TEST_ASSERT_EQUAL(1, gate.onLine(line, 1100).press);
  hal::DoorGate::Verdict again = gate.onLine(line, 9000);  // the same line, replayed by someone who overheard it
  TEST_ASSERT_EQUAL(0, again.press);
  TEST_ASSERT_EQUAL_STRING("NO stale", again.reply.c_str());
  const std::string late = press(gate, 1, 20000);
  hal::DoorGate::Verdict v = gate.onLine(late, 20000 + hal::DoorGate::kNonceMs + 1);
  TEST_ASSERT_EQUAL(0, v.press);
  TEST_ASSERT_EQUAL_STRING("NO stale", v.reply.c_str());
  // A line with no greeting before it.
  hal::DoorGate fresh(kKey);
  TEST_ASSERT_EQUAL_STRING("NO stale", fresh.onLine(hal::doorPressLine(1, hal::doorProof(kKey, kNonce, 1)), 500).reply.c_str());
}

void test_the_wrong_key_presses_nothing_and_five_tries_lock_it() {
  hal::DoorGate gate(kKey);
  const std::string wrong = std::string(63, 'a') + "b";
  uint32_t now = 1000;
  for (int i = 0; i < hal::DoorGate::kStrikes; ++i) {
    hal::DoorGate::Verdict v = gate.onLine(press(gate, 1, now, wrong), now + 10);
    TEST_ASSERT_EQUAL(0, v.press);
    TEST_ASSERT_EQUAL_STRING("NO key", v.reply.c_str());
    now += 1000;
  }
  // Locked: even the right key is refused for a minute.
  hal::DoorGate::Verdict v = gate.onLine(press(gate, 1, now), now + 10);
  TEST_ASSERT_EQUAL(0, v.press);
  TEST_ASSERT_EQUAL_STRING("NO locked", v.reply.c_str());
  now += hal::DoorGate::kLockMs + 1000;
  TEST_ASSERT_EQUAL(1, gate.onLine(press(gate, 1, now), now + 10).press);
  // A good press wipes the slate: four wrong ones after it don't lock.
  for (int i = 0; i < hal::DoorGate::kStrikes - 1; ++i) {
    now += 4000;
    gate.onLine(press(gate, 1, now, wrong), now + 10);
  }
  now += 4000;
  TEST_ASSERT_EQUAL(2, gate.onLine(press(gate, 2, now), now + 10).press);
}

void test_proof_for_one_button_does_not_press_the_other() {
  hal::DoorGate gate(kKey);
  std::string nonce;
  hal::parseDoorNonce(gate.greet(kRandom, 1000), &nonce);
  hal::DoorGate::Verdict v = gate.onLine(hal::doorPressLine(2, hal::doorProof(kKey, nonce, 1)), 1100);
  TEST_ASSERT_EQUAL(0, v.press);
  TEST_ASSERT_EQUAL_STRING("NO key", v.reply.c_str());
}

void test_presses_are_spaced_out() {
  hal::DoorGate gate(kKey);
  TEST_ASSERT_EQUAL(1, gate.onLine(press(gate, 1, 1000), 1100).press);
  hal::DoorGate::Verdict v = gate.onLine(press(gate, 2, 2000), 2100);  // a second later: the remote is still sending
  TEST_ASSERT_EQUAL(0, v.press);
  TEST_ASSERT_EQUAL_STRING("NO busy", v.reply.c_str());
  TEST_ASSERT_EQUAL(2, gate.onLine(press(gate, 2, 1100 + hal::DoorGate::kRestMs), 1100 + hal::DoorGate::kRestMs + 50).press);
}

void test_nonsense_and_a_board_with_no_key() {
  hal::DoorGate gate(kKey);
  gate.greet(kRandom, 1000);
  for (const char* line : {"", "PRESS", "PRESS 1", "PRESS 3 00", "OPEN 1 abc", "PRESS one two", "press 1 00"}) {
    hal::DoorGate::Verdict v = gate.onLine(line, 1100);
    TEST_ASSERT_EQUAL_MESSAGE(0, v.press, line);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("NO what", v.reply.c_str(), line);
    gate.greet(kRandom, 1100);
  }
  hal::DoorGate none("");
  TEST_ASSERT_FALSE(none.ready());
  hal::DoorGate::Verdict v = none.onLine(hal::doorPressLine(1, std::string(64, '0')), 100);
  TEST_ASSERT_EQUAL(0, v.press);
  TEST_ASSERT_EQUAL_STRING("NO unset", v.reply.c_str());
}

// ---- what counts as being told to press ----

static const hal::DoorNames kNames = {{"the pod bay doors", "Sam's workshop"}};

void test_a_command_is_a_verb_and_the_doors_name() {
  for (const char* said : {"Open the pod bay doors", "open the pod bay doors.", "Open the pod bay doors, HAL.", "Please open the pod bay doors",
                           "HAL, open the pod bay doors please", "Close the pod bay doors", "shut the pod bay doors", "open pod bay doors",
                           "Open the pod bay door", "OPEN THE POD BAY DOORS!", "Can you open the pod bay doors?",
                           "Hey HAL, open the pod-bay doors"})
    TEST_ASSERT_EQUAL_MESSAGE(1, hal::doorCommand(said, kNames), said);
  for (const char* said : {"Open Sam's workshop", "open sams workshop", "Open Sam\xE2\x80\x99s workshop.", "close sam's workshop please",
                           "open the Sam's workshop"})
    TEST_ASSERT_EQUAL_MESSAGE(2, hal::doorCommand(said, kNames), said);
}

void test_anything_else_is_just_talk() {
  for (const char* said : {"", "open", "the pod bay doors", "What are the pod bay doors?", "Don't open the pod bay doors",
                           "Never open the pod bay doors", "I said open the pod bay doors", "Open the pod bay doors tomorrow",
                           "open the door", "open the garage", "Should I open the pod bay doors?", "open the pod bay doors and Sam's workshop",
                           "Tell me about opening the pod bay doors", "open the pod", "open sam", "close everything"})
    TEST_ASSERT_EQUAL_MESSAGE(0, hal::doorCommand(said, kNames), said);
}

void test_a_door_with_no_name_is_never_pressed() {
  const hal::DoorNames one = {{"the pod bay doors", ""}};
  TEST_ASSERT_EQUAL(1, hal::doorCommand("open the pod bay doors", one));
  TEST_ASSERT_EQUAL(0, hal::doorCommand("open", one));
  TEST_ASSERT_EQUAL(0, hal::doorCommand("open the", one));
  const hal::DoorNames none = {{"", ""}};
  TEST_ASSERT_EQUAL(0, hal::doorCommand("open the pod bay doors", none));
  const hal::DoorNames same = {{"the garage", "the garage"}};  // two doors can't share a name: the first has it
  TEST_ASSERT_EQUAL(1, hal::doorCommand("open the garage", same));
}

// A door asked for by a name he doesn't have (or misheard): he should say so, not bluff.
void test_a_door_he_doesnt_have() {
  TEST_ASSERT_TRUE(hal::doorUnknown("open the front door", kNames));        // it speaks of a door
  TEST_ASSERT_TRUE(hal::doorUnknown("Hey HAL, close the garage please", kNames));
  TEST_ASSERT_TRUE(hal::doorUnknown("open the gate", kNames));
  TEST_ASSERT_TRUE(hal::doorUnknown("open Dan's workshop", kNames));        // half of a name he does have
  TEST_ASSERT_TRUE(hal::doorUnknown("open the bay", kNames));
  // A door he has is a command, not an unknown; and talk is talk.
  TEST_ASSERT_FALSE(hal::doorUnknown("open the pod bay doors", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("open Sam's workshop", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("should I open the pod bay doors tomorrow", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("what is a pod bay door", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("open the comms screen", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("close the argument", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("press on", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("open", kNames));
  TEST_ASSERT_FALSE(hal::doorUnknown("", kNames));
  TEST_ASSERT_EQUAL_STRING("NO DOOR BY THAT NAME, DAVE", hal::kDoorUnknownBanner);
}

// ---- what the board answered, and what HAL Zero makes of it ----

void test_what_the_board_answered() {
  TEST_ASSERT_EQUAL_STRING("", hal::doorRefusal("OK 1", 1).c_str());
  TEST_ASSERT_EQUAL_STRING("", hal::doorRefusal("OK 2\r", 2).c_str());
  TEST_ASSERT_EQUAL_STRING("garbled", hal::doorRefusal("OK 2", 1).c_str());  // the other button: not what was asked
  for (const char* why : {"key", "stale", "busy", "locked", "what", "unset"})
    TEST_ASSERT_EQUAL_STRING(why, hal::doorRefusal(std::string("NO ") + why, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("garbled", hal::doorRefusal("NO because I said so", 1).c_str());
  TEST_ASSERT_EQUAL_STRING("garbled", hal::doorRefusal("", 1).c_str());
  TEST_ASSERT_EQUAL_STRING("garbled", hal::doorRefusal("HTTP/1.1 200 OK", 1).c_str());
}

void test_banners() {
  TEST_ASSERT_EQUAL_STRING("THE POD BAY DOORS: BUTTON PRESSED", hal::doorBanner("the pod bay doors", "").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR BOARD ISN'T ANSWERING", hal::doorBanner("the pod bay doors", "offline").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR BOARD ISN'T ANSWERING", hal::doorBanner("the pod bay doors", "silent").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR BOARD DOESN'T KNOW MY KEY", hal::doorBanner("x", "key").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR BOARD HAS NO KEY YET", hal::doorBanner("x", "unset").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR WAS PRESSED A MOMENT AGO", hal::doorBanner("x", "busy").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR BOARD IS LOCKED FOR A MINUTE", hal::doorBanner("x", "locked").c_str());
  TEST_ASSERT_EQUAL_STRING("THE DOOR BOARD DIDN'T UNDERSTAND", hal::doorBanner("x", "garbled").c_str());
}

// The brain is only ever told what has already happened, and asked to say so: by the time it
// hears of a door, the button has been pressed or it hasn't.
void test_what_the_brain_is_asked_to_say() {
  TEST_ASSERT_EQUAL_STRING(
      "Dave said: \"open the pod bay doors\". You have just pressed the button for the pod bay doors and it is moving. "
      "Tell him it is done, in one short line.",
      hal::doorNote("open the pod bay doors", "the pod bay doors", "").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "Dave said: \"open the pod bay doors\". You tried to press the button for the pod bay doors, but its board did "
      "not answer, so nothing moved. Tell him exactly that, in one short line.",
      hal::doorNote("open the pod bay doors", "the pod bay doors", "offline").c_str());
  TEST_ASSERT_TRUE(hal::doorNote("x", "y", "silent").find("did not answer") != std::string::npos);
  TEST_ASSERT_TRUE(hal::doorNote("x", "y", "busy").find("pressed a moment ago") != std::string::npos);
  TEST_ASSERT_TRUE(hal::doorNote("x", "y", "locked").find("locked for a minute") != std::string::npos);
  TEST_ASSERT_TRUE(hal::doorNote("x", "y", "key").find("refused") != std::string::npos);
  TEST_ASSERT_EQUAL_STRING(
      "Dave said: \"open the front door\". You pressed nothing: you work no door by that name. "
      "Tell him exactly that, in one short line.",
      hal::doorUnknownNote("open the front door").c_str());
  // What Dave said is quoted plainly (no quote marks or line breaks of his own) and cut short,
  // so the whole note always fits the brain's 300 characters.
  TEST_ASSERT_TRUE(hal::doorUnknownNote("open \"the\"\n door").find("\"open the door\"") != std::string::npos);
  for (const char* why : {"", "offline", "silent", "key", "unset", "busy", "locked", "stale", "what", "garbled"})
    TEST_ASSERT_TRUE(hal::doorNote(std::string(400, 's'), std::string(40, 'n'), why).size() <= 300);
  TEST_ASSERT_TRUE(hal::doorUnknownNote(std::string(400, 's')).size() <= 300);
}

// ---- how a pin reaches its button ----

void test_a_pin_is_let_go_between_presses_whatever_the_wiring() {
  using hal::DoorPin;
  using hal::DoorWiring;
  // Between presses it drives nothing: a pin held at 0 V is a button held down on a remote
  // wired direct, which is how a door came to be pressed at every power-on.
  TEST_ASSERT_TRUE(hal::doorPinFor(DoorWiring::Opto, false) == DoorPin::LetGo);
  TEST_ASSERT_TRUE(hal::doorPinFor(DoorWiring::Direct, false) == DoorPin::LetGo);
  // A press: high lights an optocoupler; 0 V is the button itself on a remote wired direct.
  TEST_ASSERT_TRUE(hal::doorPinFor(DoorWiring::Opto, true) == DoorPin::High);
  TEST_ASSERT_TRUE(hal::doorPinFor(DoorWiring::Direct, true) == DoorPin::Low);
}

void test_the_wiring_is_told_over_usb() {
  hal::DoorWiring w = hal::DoorWiring::Opto;
  TEST_ASSERT_TRUE(hal::parseDoorWiringLine("HALDOOR WIRING direct", &w));
  TEST_ASSERT_TRUE(w == hal::DoorWiring::Direct);
  TEST_ASSERT_TRUE(hal::parseDoorWiringLine("HALDOOR WIRING opto", &w));
  TEST_ASSERT_TRUE(w == hal::DoorWiring::Opto);
  w = hal::DoorWiring::Direct;
  for (const char* bad : {"HALDOOR WIRING", "HALDOOR WIRING ", "HALDOOR WIRING relay", "HALDOOR WIRING Direct",
                          "HALDOOR WIRING direct ", "haldoor wiring direct", "HALDOOR TEST 1", "WIRING direct", ""}) {
    TEST_ASSERT_FALSE_MESSAGE(hal::parseDoorWiringLine(bad, &w), bad);
  }
  TEST_ASSERT_TRUE(w == hal::DoorWiring::Direct);  // a line that isn't one changes nothing
  TEST_ASSERT_TRUE(hal::parseDoorWiringLine("HALDOOR WIRING opto", nullptr));
  TEST_ASSERT_EQUAL_STRING("HALDOOR WIRING direct", hal::doorWiringLine(hal::DoorWiring::Direct).c_str());
  TEST_ASSERT_EQUAL_STRING("HALDOOR WIRING opto", hal::doorWiringLine(hal::DoorWiring::Opto).c_str());
  TEST_ASSERT_EQUAL_STRING("direct", hal::doorWiringName(hal::DoorWiring::Direct));
  hal::DoorWiring word = hal::DoorWiring::Direct;
  TEST_ASSERT_TRUE(hal::parseDoorWiring("opto", &word) && word == hal::DoorWiring::Opto);
  TEST_ASSERT_FALSE(hal::parseDoorWiring("", &word));
}

// ---- settings ----

void test_door_settings() {
  hal::Config c = hal::parseConfig("", nullptr);
  TEST_ASSERT_FALSE(hal::doorReady(c));
  TEST_ASSERT_EQUAL(9001, c.doorPort);
  TEST_ASSERT_EQUAL(600, c.doorPressMs);
  TEST_ASSERT_EQUAL(900, hal::parseConfig("door_press_ms=900\n", nullptr).doorPressMs);
  TEST_ASSERT_EQUAL(600, hal::parseConfig("door_press_ms=60000\n", nullptr).doorPressMs);  // nobody holds a button for a minute
  std::vector<std::string> warnings;
  c = hal::parseConfig("door_host=hal-door.local\ndoor_key=" + kKey + "\ndoor1=the pod bay doors\ndoor2=Sam's workshop\n", &warnings);
  TEST_ASSERT_EQUAL(0, int(warnings.size()));
  TEST_ASSERT_TRUE(hal::doorReady(c));
  TEST_ASSERT_EQUAL_STRING("hal-door.local", c.doorHost.c_str());
  TEST_ASSERT_EQUAL_STRING("the pod bay doors", c.doorName[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Sam's workshop", c.doorName[1].c_str());
  // No key, no host or no names: not ready. A bad key is refused, and the warning never repeats it.
  TEST_ASSERT_FALSE(hal::doorReady(hal::parseConfig("door_host=hal-door.local\ndoor1=the garage\n", nullptr)));
  TEST_ASSERT_FALSE(hal::doorReady(hal::parseConfig("door_key=" + kKey + "\ndoor1=the garage\n", nullptr)));
  TEST_ASSERT_FALSE(hal::doorReady(hal::parseConfig("door_host=hal-door.local\ndoor_key=" + kKey + "\n", nullptr)));
  warnings.clear();
  c = hal::parseConfig("door_host=hal-door.local\ndoor_key=notakeyatall\ndoor1=the garage\n", &warnings);
  TEST_ASSERT_FALSE(hal::doorReady(c));
  TEST_ASSERT_EQUAL(1, int(warnings.size()));
  TEST_ASSERT_TRUE(warnings[0].find("notakeyatall") == std::string::npos);
  warnings.clear();
  c = hal::parseConfig("door1=" + std::string(60, 'x') + "\ndoor_port=80\n", &warnings);
  TEST_ASSERT_EQUAL_STRING("", c.doorName[0].c_str());
  TEST_ASSERT_EQUAL(9001, c.doorPort);
  TEST_ASSERT_EQUAL(2, int(warnings.size()));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_sha256);
  RUN_TEST(test_hmac);
  RUN_TEST(test_hex);
  RUN_TEST(test_proof_matches_the_reference);
  RUN_TEST(test_keys);
  RUN_TEST(test_lines);
  RUN_TEST(test_a_true_press_is_pressed);
  RUN_TEST(test_a_number_is_good_once_and_not_for_long);
  RUN_TEST(test_the_wrong_key_presses_nothing_and_five_tries_lock_it);
  RUN_TEST(test_proof_for_one_button_does_not_press_the_other);
  RUN_TEST(test_presses_are_spaced_out);
  RUN_TEST(test_nonsense_and_a_board_with_no_key);
  RUN_TEST(test_a_command_is_a_verb_and_the_doors_name);
  RUN_TEST(test_anything_else_is_just_talk);
  RUN_TEST(test_a_door_with_no_name_is_never_pressed);
  RUN_TEST(test_a_door_he_doesnt_have);
  RUN_TEST(test_what_the_board_answered);
  RUN_TEST(test_banners);
  RUN_TEST(test_what_the_brain_is_asked_to_say);
  RUN_TEST(test_a_pin_is_let_go_between_presses_whatever_the_wiring);
  RUN_TEST(test_the_wiring_is_told_over_usb);
  RUN_TEST(test_door_settings);
  return UNITY_END();
}
