#pragma once

#include <cstdint>

inline bool tcpNegotiationExpired(uint32_t now, uint32_t connectedAt)
{
  return static_cast<uint32_t>(now - connectedAt) >= 10000;
}
