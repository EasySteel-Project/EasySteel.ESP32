#pragma once

#include <cstdint>

/// Non-blocking reconnect backoff policy for managed Wi-Fi STA sessions.
class WifiReconnectPolicy
{
public:
  explicit WifiReconnectPolicy(uint32_t retryIntervalMs = 5000)
    : retryIntervalMs_(retryIntervalMs)
  {
  }

  void setManaged(bool managed)
  {
    managed_ = managed;
    if (!managed_)
    {
      hasTimestamp_ = false;
    }
  }

  bool isManaged() const
  {
    return managed_;
  }

  void onConnected()
  {
    hasTimestamp_ = false;
  }

  void onDisconnected(uint32_t now)
  {
    lastAttemptMs_ = now;
    hasTimestamp_ = true;
  }

  bool shouldAttemptReconnect(uint32_t now, bool connected, bool allowed)
  {
    if (!managed_ || connected || !allowed)
    {
      return false;
    }

    if (!hasTimestamp_)
    {
      lastAttemptMs_ = now;
      hasTimestamp_ = true;
      return false;
    }

    if (static_cast<uint32_t>(now - lastAttemptMs_) < retryIntervalMs_)
    {
      return false;
    }

    lastAttemptMs_ = now;
    return true;
  }

private:
  uint32_t retryIntervalMs_;
  uint32_t lastAttemptMs_ = 0;
  bool managed_ = false;
  bool hasTimestamp_ = false;
};
