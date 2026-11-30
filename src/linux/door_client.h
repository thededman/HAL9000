#pragma once
// HAL Zero's call to the door board (lib/hal_core/src/hal_door.h): connect, take the number it
// offers, answer with the proof for one button, and hear whether it pressed. One short call on
// a worker thread, so the eye never waits for a board that is slow or switched off.
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

class DoorClient {
 public:
  static constexpr int kConnectMs = 3000;
  static constexpr int kNonceMs = 2000;
  static constexpr int kReplyMs = 4000;  // the board holds the button down before it answers

  ~DoorClient();
  // Ask the board to press `button` (1 or 2). One call at a time: false while one is under way.
  bool press(const std::string& host, int port, const std::string& keyHex, int button);
  // How the last call ended, once: `why` is "" when the board pressed, else hal::doorRefusal's
  // word, or "offline" (nothing took the call) or "silent" (it took the call and said nothing).
  bool poll(int* button, std::string* why);

 private:
  void run(std::string host, int port, std::string keyHex, int button);
  std::thread worker_;
  std::atomic<bool> busy_{false}, quit_{false};
  std::mutex mu_;
  bool done_ = false;
  int button_ = 0;
  std::string why_;
};
