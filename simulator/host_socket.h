#pragma once

#include <cstdint>
#include <cstddef>
#include <cerrno>

// Small integer handles keep the firmware interface independent of SOCKET width.
struct ConnectSocket
{
  static int open(uint32_t address, uint16_t port);
  static int poll(int handle);
  static void close(int handle);
};

constexpr int MSG_DONTWAIT = 0;
int lwip_send(int handle, const void* data, size_t length, int flags);
