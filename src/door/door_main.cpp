// The door board (optional): a plain ESP32 dev board wired to the two buttons of a garage door
// remote that is already programmed. When HAL Zero proves a press is his, it "presses" a
// button for a moment through an optocoupler, exactly as a finger would. docs/SETUP.md has the
// wiring; lib/hal_core/src/hal_door.h has every rule about who may ask and when it refuses.
//
// It has no screen and no SD card. Its settings (the Wi-Fi network, and the key it shares with
// HAL Zero) live in its flash and arrive over USB from tools/door_setup.py, the same way a
// friend's do (hal_friendsetup.h). Neither the password nor the key ever comes back out.
//
// What it does not do: it listens to nobody without the key, it knows nothing of the AI brain,
// and it cannot tell whether a door is open or shut. A remote only toggles.
#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_system.h>

#include <string>

#include "../hal_log_arduino.h"
#include "hal_config.h"
#include "hal_door.h"
#include "hal_friendsetup.h"
#include "hal_log.h"
#include "hal_version.h"

namespace {

// The wiring: each pin drives the LED side of an optocoupler (through 330 ohms) whose other
// side sits across one button of the remote. HIGH presses, LOW lets go.
constexpr int kButtonPin[hal::kDoorButtons] = {26, 27};
constexpr int kLedPin = 2;  // the dev board's own blue light: on while a button is held

constexpr char kHost[] = "hal-door";
constexpr uint32_t kRejoinMs = 20000;  // how often Wi-Fi is tried again while it won't join
constexpr uint32_t kCallerMs = 5000;   // how long a caller has to send his one line
constexpr size_t kLineMax = 96;        // "PRESS 1 " and 64 hex characters is 72

hal::Config cfg;
hal::DoorGate gate{""};
WiFiServer* server = nullptr;
WiFiClient caller;
uint32_t callerAt = 0;
std::string callerLine, serialLine;
bool serialOverflow = false, wifiAsked = false, wasJoined = false;
uint32_t wifiAskedAt = 0;
int presses = 0;
hal::DoorWiring wiring = hal::DoorWiring::Opto;  // how the pins reach the buttons (hal_door.h); told over USB, and kept

// A pin as an input drives nothing at all: no optocoupler lights, and a button wired straight
// to it is not held. That is how every pin is left between presses, and the first thing done
// at power-on. When it does drive, its level is set before its output is switched on.
void setPin(int pin, hal::DoorPin to) {
  if (to == hal::DoorPin::LetGo) {
    pinMode(pin, INPUT);
    return;
  }
  digitalWrite(pin, to == hal::DoorPin::High ? HIGH : LOW);
  pinMode(pin, OUTPUT);
  digitalWrite(pin, to == hal::DoorPin::High ? HIGH : LOW);
}

void letGo() {
  for (int pin : kButtonPin) setPin(pin, hal::DoorPin::LetGo);
  digitalWrite(kLedPin, LOW);
}

// Hold one button down for a moment. Nothing else happens meanwhile, and both pins are let go
// before and after, so no button is ever held longer than this, nor two at once.
void press(int button) {
  letGo();
  digitalWrite(kLedPin, HIGH);
  setPin(kButtonPin[button - 1], hal::doorPinFor(wiring, true));
  delay(uint32_t(cfg.doorPressMs));
  letGo();
  ++presses;
}

void loadSettings() {
  Preferences prefs;
  prefs.begin("hal", false);  // (not read-only: the first time, there is nothing to open until this makes it)
  const String text = prefs.isKey("config") ? prefs.getString("config", "") : String();
  const String wired = prefs.isKey("wiring") ? prefs.getString("wiring", "") : String();
  prefs.end();
  cfg = hal::parseConfig(text.c_str(), nullptr);
  gate = hal::DoorGate(cfg.doorKey);
  if (!hal::parseDoorWiring(wired.c_str(), &wiring)) wiring = hal::DoorWiring::Opto;
}

void joinWifi(uint32_t now) {
  if (cfg.wifiSsid.empty()) return;
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(kHost);
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
  WiFi.setSleep(false);  // it runs from a USB supply, and should answer at once
  wifiAsked = true;
  wifiAskedAt = now;
  halLog("wifi: joining '%s'", cfg.wifiSsid.c_str());
}

// A line from the USB port: its settings, a question about it, or a test press. Whoever holds
// the USB cable holds the remote too, so a test press over USB needs no key; nothing that
// arrives over the network is ever read here.
void onSerialLine(const std::string& raw, uint32_t now) {
  std::string line = raw;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (hal::isFriendQuery(line)) {
    const bool joined = WiFi.status() == WL_CONNECTED;
    Serial.println((hal::friendAnswer("door", hal::kHalVersion, !cfg.wifiSsid.empty(), joined ? WiFi.localIP().toString().c_str() : "") +
                    " key=" + (gate.ready() ? "set" : "none") + " presses=" + std::to_string(presses) + " wiring=" +
                    hal::doorWiringName(wiring))
                       .c_str());
    return;
  }
  // How the pins reach the buttons is a fact about the soldering, so it is told here, at the
  // USB port, apart from the Wi-Fi and the key, and it outlasts them.
  hal::DoorWiring told;
  if (hal::parseDoorWiringLine(line, &told)) {
    letGo();
    Preferences prefs;
    prefs.begin("hal", false);
    const bool kept = prefs.putString("wiring", hal::doorWiringName(told)) > 0;
    prefs.end();
    if (kept) wiring = told;
    halLog("door: wiring %s", kept ? hal::doorWiringName(wiring) : "could not be kept");
    Serial.println(kept ? hal::doorWiringLine(wiring).c_str() : "HALDOOR WIRING BAD");
    return;
  }
  if (line == "HALDOOR TEST 1" || line == "HALDOOR TEST 2") {
    const int button = line.back() - '0';
    halLog("door: button %d pressed for a test over USB", button);
    press(button);
    Serial.println(("HALDOOR OK " + std::to_string(button)).c_str());
    return;
  }
  const hal::FriendSetup setup = hal::parseFriendSetup(line);
  if (!setup.mine) return;
  // Settings without a usable key are refused whole: a board that joins Wi-Fi but obeys nobody
  // looks set up and isn't.
  const bool usable = setup.ok && hal::validDoorKey(hal::parseConfig(setup.text, nullptr).doorKey);
  bool kept = false;
  if (usable) {
    Preferences prefs;
    prefs.begin("hal", false);
    kept = prefs.putString("config", setup.text.c_str()) > 0;
    prefs.end();
  }
  Serial.println(kept ? "HALCFG OK" : "HALCFG BAD");
  if (!kept) return;
  loadSettings();
  halLog("door: new settings kept");
  if (server) {  // (the port may have changed)
    caller.stop();
    server->end();
    delete server;
    server = nullptr;
  }
  WiFi.disconnect();
  joinWifi(now);
}

void pumpSerial(uint32_t now) {
  while (Serial.available() > 0) {
    const char c = char(Serial.read());
    if (c == '\n') {
      if (!serialOverflow) onSerialLine(serialLine, now);
      serialLine.clear();
      serialOverflow = false;
    } else if (serialLine.size() < 2 * hal::kFriendSetupMax + 16) {
      serialLine.push_back(c);
    } else {
      serialOverflow = true;  // far too long to be for it: dropped at its end
    }
  }
}

void hangUp() {
  caller.stop();
  callerLine.clear();
}

void answer(const std::string& reply) {
  caller.print((reply + "\n").c_str());
  caller.flush();
}

// One caller at a time, one line from him, one answer, and he is hung up on.
void pumpCallers(uint32_t now) {
  if (!caller) {
    caller = server->accept();
    if (!caller) return;
    caller.setNoDelay(true);
    callerAt = now;
    callerLine.clear();
    uint8_t random[16];
    esp_fill_random(random, sizeof random);  // (true random numbers while the radio is on)
    answer(gate.greet(random, now));
    return;
  }
  if (!caller.connected() || now - callerAt > kCallerMs) return hangUp();
  while (caller.available() > 0) {
    const char c = char(caller.read());
    if (c != '\n') {
      if (callerLine.size() >= kLineMax) {  // nothing of his is that long
        answer("NO what");
        return hangUp();
      }
      callerLine.push_back(c);
      continue;
    }
    const std::string from = caller.remoteIP().toString().c_str();
    const hal::DoorGate::Verdict verdict = gate.onLine(callerLine, now);
    if (verdict.press) {
      halLog("door: button %d pressed for %s", verdict.press, from.c_str());
      press(verdict.press);
    } else {
      halLog("door: refused %s (%s)", from.c_str(), verdict.reply.c_str());
    }
    answer(verdict.reply);
    return hangUp();
  }
}

}  // namespace

void setup() {
  // The buttons first, before anything can go wrong: let go of both. (As inputs they drive
  // nothing, which is also how the chip leaves these two pins while it starts up.)
  for (int pin : kButtonPin) setPin(pin, hal::DoorPin::LetGo);
  pinMode(kLedPin, OUTPUT);
  digitalWrite(kLedPin, LOW);
  Serial.begin(115200);
  halLogNeverWaits();
  loadSettings();
  halLog("door board %s, wifi %s, key %s, wiring %s", hal::kHalVersion, cfg.wifiSsid.empty() ? "not set up" : "set up",
         gate.ready() ? "set" : "not set (it will press for nobody): tools/door_setup.py", hal::doorWiringName(wiring));
  joinWifi(millis());
}

void loop() {
  const uint32_t now = millis();
  pumpSerial(now);

  // Wi-Fi: the radio rejoins by itself; if it hasn't for a while, it is asked again.
  const bool joined = WiFi.status() == WL_CONNECTED;
  if (joined && !wasJoined) halLog("wifi: joined as %s", WiFi.localIP().toString().c_str());
  if (!joined && wifiAsked && now - wifiAskedAt > kRejoinMs) joinWifi(now);
  wasJoined = joined;
  if (joined && !server) {
    MDNS.end();
    if (MDNS.begin(kHost)) MDNS.addService("hal-door", "tcp", uint16_t(cfg.doorPort));
    server = new WiFiServer(uint16_t(cfg.doorPort));
    server->begin();
    server->setNoDelay(true);
    halLog("door: listening as %s.local, port %d", kHost, cfg.doorPort);
  }
  if (server && joined) pumpCallers(now);
  delay(5);
}
