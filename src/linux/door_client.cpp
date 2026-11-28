#include "door_client.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>

#include "hal_door.h"

namespace {

using Clock = std::chrono::steady_clock;

int msLeft(Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
  return left > 0 ? static_cast<int>(left) : 0;
}

// Wait for the socket in tenths of a second, so quitting never waits long for a dead board.
bool waitFor(int fd, short what, Clock::time_point deadline, const std::atomic<bool>& quit) {
  while (!quit) {
    const int left = msLeft(deadline);
    if (left == 0) return false;
    pollfd p{fd, what, 0};
    if (::poll(&p, 1, std::min(left, 100)) == 1) return true;
  }
  return false;
}

// A non-blocking socket connected to host:port, or -1.
int connectTo(const std::string& host, int port, int timeoutMs, const std::atomic<bool>& quit) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) return -1;
  const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
  int fd = -1;
  for (addrinfo* a = res; a && fd < 0 && !quit; a = a->ai_next) {
    const int s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (s < 0) continue;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
    int rc = connect(s, a->ai_addr, a->ai_addrlen);
    if (rc != 0 && errno == EINPROGRESS && waitFor(s, POLLOUT, deadline, quit)) {
      int err = 0;
      socklen_t len = sizeof err;
      if (getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) rc = 0;
    }
    if (rc == 0) {
      int one = 1;
      setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
#ifdef SO_NOSIGPIPE
      setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
      fd = s;
    } else {
      close(s);
    }
  }
  freeaddrinfo(res);
  return fd;
}

// One line from the board (without its newline): false if it didn't come in time, or was too
// long to be one of its lines.
bool readLine(int fd, int timeoutMs, const std::atomic<bool>& quit, std::string* line) {
  const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
  line->clear();
  while (waitFor(fd, POLLIN, deadline, quit)) {
    char c = 0;
    const ssize_t n = recv(fd, &c, 1, 0);
    if (n == 0) return false;  // it hung up
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
      return false;
    }
    if (c == '\n') return true;
    if (line->size() >= 96) return false;
    line->push_back(c);
  }
  return false;
}

bool sendLine(int fd, std::string line) {
  line.push_back('\n');
  return send(fd, line.data(), line.size(), 0) == static_cast<ssize_t>(line.size());  // (far smaller than any buffer)
}

std::string call(const std::string& host, int port, const std::string& keyHex, int button, const std::atomic<bool>& quit) {
  const int fd = connectTo(host, port, DoorClient::kConnectMs, quit);
  if (fd < 0) return "offline";
  std::string line, nonce, why = "silent";
  if (readLine(fd, DoorClient::kNonceMs, quit, &line)) {
    if (!hal::parseDoorNonce(line, &nonce)) why = "garbled";  // whatever answered there, it isn't the door board
    else if (sendLine(fd, hal::doorPressLine(button, hal::doorProof(keyHex, nonce, button))) &&
             readLine(fd, DoorClient::kReplyMs, quit, &line))
      why = hal::doorRefusal(line, button);
  }
  close(fd);
  return why;
}

}  // namespace

DoorClient::~DoorClient() {
  quit_ = true;
  if (worker_.joinable()) worker_.join();
}

bool DoorClient::press(const std::string& host, int port, const std::string& keyHex, int button) {
  if (busy_.exchange(true)) return false;
  if (worker_.joinable()) worker_.join();  // (the last call's thread: it has finished)
  std::signal(SIGPIPE, SIG_IGN);           // a board that hangs up mid-send is an error, not a crash
  worker_ = std::thread(&DoorClient::run, this, host, port, keyHex, button);
  return true;
}

void DoorClient::run(std::string host, int port, std::string keyHex, int button) {
  const std::string why = call(host, port, keyHex, button, quit_);
  std::lock_guard<std::mutex> lock(mu_);
  button_ = button;
  why_ = why;
  done_ = true;
}

bool DoorClient::poll(int* button, std::string* why) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!done_) return false;
  done_ = false;
  *button = button_;
  *why = why_;
  busy_ = false;
  return true;
}
