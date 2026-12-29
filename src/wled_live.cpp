/*
 * Matter WiFi WLED Bridge - Live Updates from WLED Implementation
 */

#include "wled_live.h"

#include <Arduino.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>

static const uint32_t SETUP_TIMEOUT_MS = 5000;
static const uint32_t HEARTBEAT_MS = 10000;
static const uint32_t SILENCE_TIMEOUT_MS = 25000;

// Shorter messages are answers to the heartbeat ("pong"), not state
static const uint32_t MIN_STATE_LENGTH = 16;

// Limits the time one device can keep the main loop busy
static const uint8_t MAX_READS_PER_POLL = 8;

static const char END_OF_HEADERS[] = "\r\n\r\n";

static bool wouldBlock() {
  return errno == EAGAIN || errno == EWOULDBLOCK;
}

void WledLiveLink::enter(Stage next, uint32_t nowMs) {
  stage = next;
  stageStartMs = nowMs;
}

void WledLiveLink::connect(const char* host, uint16_t port, uint32_t nowMs) {
  close();

  char service[6];
  snprintf(service, sizeof(service), "%u", port);
  addrinfo hints = {};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* address = nullptr;
  if (getaddrinfo(host, service, &hints, &address) != 0 || !address) return;

  sock = socket(address->ai_family, address->ai_socktype, 0);
  if (sock >= 0) {
    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
    if (::connect(sock, address->ai_addr, address->ai_addrlen) == 0 || errno == EINPROGRESS) {
      snprintf(hostHeader, sizeof(hostHeader), "%s:%u", host, port);
      enter(CONNECTING, nowMs);
    } else {
      close();
    }
  }
  freeaddrinfo(address);
}

void WledLiveLink::close() {
  if (sock >= 0) ::close(sock);
  sock = -1;
  stage = IDLE;
}

bool WledLiveLink::sendUpgradeRequest() {
  char request[256];
  // The key only has to be 16 bytes in base64. It protects against confused
  // proxies, not against anything on a home network.
  int length = snprintf(request, sizeof(request),
                        "GET /ws HTTP/1.1\r\n"
                        "Host: %s\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: Upgrade\r\n"
                        "Sec-WebSocket-Key: d2xlZC1tYXR0ZXItYnJnZQ==\r\n"
                        "Sec-WebSocket-Version: 13\r\n"
                        "\r\n",
                        hostHeader);
  return send(sock, request, length, 0) == length;
}

bool WledLiveLink::sendFrame(uint8_t opcode, const char* text) {
  uint8_t frame[6 + 16];
  size_t length = strlen(text);
  frame[0] = 0x80 | opcode;
  frame[1] = 0x80 | length;                          // clients have to mask
  uint32_t mask = esp_random();
  memcpy(&frame[2], &mask, 4);
  for (size_t i = 0; i < length; i++) frame[6 + i] = text[i] ^ frame[2 + i % 4];
  ssize_t total = 6 + length;
  return send(sock, frame, total, 0) == total;
}

void WledLiveLink::checkConnected(uint32_t nowMs) {
  fd_set writable;
  FD_ZERO(&writable);
  FD_SET(sock, &writable);
  timeval noWait = {};
  if (select(sock + 1, nullptr, &writable, nullptr, &noWait) <= 0) return;

  int error = 0;
  socklen_t size = sizeof(error);
  getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &size);
  if (error != 0 || !sendUpgradeRequest()) {
    close();
    return;
  }
  handshakeMatched = 0;
  statusLength = 0;
  memset(statusLine, 0, sizeof(statusLine));
  enter(HANDSHAKE, nowMs);
}

// Returns the number of bytes that belong to the HTTP response
size_t WledLiveLink::readHandshake(const uint8_t* data, size_t length, uint32_t nowMs) {
  for (size_t i = 0; i < length; i++) {
    if (statusLength < sizeof(statusLine) - 1) statusLine[statusLength++] = data[i];
    if (data[i] == END_OF_HEADERS[handshakeMatched]) handshakeMatched++;
    else handshakeMatched = data[i] == END_OF_HEADERS[0] ? 1 : 0;
    if (END_OF_HEADERS[handshakeMatched] != '\0') continue;

    if (strcmp(statusLine, "HTTP/1.1 101") != 0) {
      close();
      return length;
    }
    scanner.reset();
    lastHeartbeatMs = nowMs;
    enter(OPEN, nowMs);
    return i + 1;
  }
  return length;
}

bool WledLiveLink::readFrames(const uint8_t* data, size_t length) {
  bool changed = false;
  while (length > 0 && stage == OPEN) {
    WebSocketFrameScanner::Frame frame;
    bool complete;
    size_t used = scanner.scan(data, length, frame, complete);
    data += used;
    length -= used;
    if (!complete) continue;
    if (frame.opcode == WS_OP_CLOSE) close();
    if (frame.opcode == WS_OP_PING && !sendFrame(WS_OP_PONG, "")) close();
    if (frame.opcode <= WS_OP_BINARY && frame.length >= MIN_STATE_LENGTH) changed = true;
  }
  return changed;
}

bool WledLiveLink::receive(uint32_t nowMs) {
  bool changed = false;
  uint8_t buffer[512];
  for (uint8_t i = 0; i < MAX_READS_PER_POLL && sock >= 0; i++) {
    ssize_t received = recv(sock, buffer, sizeof(buffer), MSG_DONTWAIT);
    if (received < 0 && wouldBlock()) break;
    if (received <= 0) {
      close();
      break;
    }
    lastReceivedMs = nowMs;
    size_t used = stage == HANDSHAKE ? readHandshake(buffer, received, nowMs) : 0;
    if (stage == OPEN && readFrames(buffer + used, received - used)) changed = true;
  }
  return changed;
}

bool WledLiveLink::poll(uint32_t nowMs) {
  if (stage == IDLE) return false;
  if (stage == CONNECTING) checkConnected(nowMs);

  bool changed = stage >= HANDSHAKE && receive(nowMs);
  if ((stage == CONNECTING || stage == HANDSHAKE) && nowMs - stageStartMs >= SETUP_TIMEOUT_MS) {
    close();
  }
  if (stage == OPEN) {
    if (nowMs - lastReceivedMs >= SILENCE_TIMEOUT_MS) {
      close();
    } else if (nowMs - lastHeartbeatMs >= HEARTBEAT_MS) {
      lastHeartbeatMs = nowMs;
      if (!sendFrame(WS_OP_TEXT, "p")) close();
    }
  }
  return changed;
}
