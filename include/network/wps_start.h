#pragma once

// Driver startup errors do not guarantee a later WPS event.
template<typename Enable, typename Start, typename Recover>
void startWpsOrRecover(Enable enable, Start start, Recover recover)
{
  if (!enable() || !start()) { recover(); }
}
