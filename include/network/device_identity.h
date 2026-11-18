#pragma once

#include <cstdint>
#include <cstdio>

inline void formatDeviceId(const uint8_t (&mac)[6], char (&id)[16])
{
  snprintf(id, sizeof(id), "ES_%02X%02X%02X%02X%02X%02X",
    unsigned(mac[0]), unsigned(mac[1]), unsigned(mac[2]),
    unsigned(mac[3]), unsigned(mac[4]), unsigned(mac[5]));
}
