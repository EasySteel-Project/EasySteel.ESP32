#pragma once

#include "Arduino.h"

// Single owner, matching how tcp_client.cpp transfers a connected socket.
class WiFiClient
{
public:
  WiFiClient() = default;
  explicit WiFiClient(int socket) : socket_(socket) {}
  ~WiFiClient() { stop(); }
  WiFiClient(const WiFiClient&) = delete;
  WiFiClient& operator=(const WiFiClient&) = delete;
  WiFiClient& operator=(WiFiClient&& other)
  {
    stop();
    socket_ = other.socket_;
    other.socket_ = -1;
    return *this;
  }
  explicit operator bool() const { return socket_ >= 0; }
  bool connected();
  void stop();
  int fd() const { return socket_; }
  int available();
  int read();
  size_t write(const uint8_t* buffer, size_t length);

private:
  int socket_ = -1;
};
