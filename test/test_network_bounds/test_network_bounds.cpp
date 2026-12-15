#include <unity.h>
#include "tcp_receive_budget.h"
#include "device_identity.h"
#include "tcp_negotiation.h"
#include "wifi_reconnect_policy.h"
#include "tcp_line_framer.cpp"
#include "fixed_json_allocator.h"
#include <string>
#include <limits>

void setUp() {}
void tearDown() {}

struct Source
{
  std::string text;
  size_t position = 0;
  bool continuous = false;
  int available() { return continuous || position < text.size(); }
  int read() { return continuous ? 'x' : text[position++]; }
};

void test_continuous_sender_returns_after_budget_and_fragmented_frames_survive()
{
  Source flood; flood.continuous = true;
  size_t count = 0;
  tcpReceiveBudget(flood, [&](char) { count++; });
  TEST_ASSERT_EQUAL(512, count);
  Source finite; finite.text = "{\"event\":\"ping\"}\n";
  TcpLineFramer framer;
  std::string completed;
  auto consume = [&](char value) {
    const char* json = nullptr; size_t length = 0;
    if (framer.push(value, json, length) == TcpLineFrameResult::Complete) { completed.assign(json, length); }
  };
  tcpReceiveBudget(finite, consume, 5);
  TEST_ASSERT_TRUE(completed.empty());
  tcpReceiveBudget(finite, consume);
  TEST_ASSERT_EQUAL_STRING("{\"event\":\"ping\"}", completed.c_str());
}

void test_arena_bounds_growth_alignment_and_exhaustion()
{
  FixedJsonAllocator<512> arena;
  void* memory = arena.allocate(4);
  TEST_ASSERT_NOT_NULL(memory);
  TEST_ASSERT_EQUAL(0, reinterpret_cast<uintptr_t>(memory) % alignof(std::max_align_t));
  memcpy(memory, "abc", 4);
  void* grown = arena.reallocate(memory, 16);
  TEST_ASSERT_NOT_NULL(grown);
  TEST_ASSERT_EQUAL_STRING("abc", static_cast<char*>(grown));
  TEST_ASSERT_NULL(arena.allocate(std::numeric_limits<size_t>::max()));
  arena.reset();
  JsonDocument document(&arena);
  deserializeJson(document, "{\"value\":1}");
  TEST_ASSERT_TRUE(document.overflowed());
}

void test_devices_with_identical_suffix_have_distinct_ids()
{
  const uint8_t first[] = {0x10, 0x02, 0x03, 0x04, 0xab, 0xcd};
  const uint8_t second[] = {0x11, 0x02, 0x03, 0x04, 0xab, 0xcd};
  char id[16];
  formatDeviceId(first, id);
  TEST_ASSERT_EQUAL_STRING("ES_10020304ABCD", id);
  formatDeviceId(second, id);
  TEST_ASSERT_EQUAL_STRING("ES_11020304ABCD", id);
}

void test_delayed_negotiation_survives_rollover_and_still_times_out()
{
  const uint32_t start = UINT32_MAX - 99;
  TEST_ASSERT_FALSE(tcpNegotiationExpired(4900, start));
  TEST_ASSERT_FALSE(tcpNegotiationExpired(9899, start));
  TEST_ASSERT_TRUE(tcpNegotiationExpired(9900, start));
}

void test_wifi_reconnect_policy_throttles_respects_idle_and_survives_rollover()
{
  WifiReconnectPolicy policy(5000);
  TEST_ASSERT_FALSE(policy.shouldAttemptReconnect(10000, false, true));

  policy.setManaged(true);
  policy.onDisconnected(UINT32_MAX - 999);
  TEST_ASSERT_FALSE(policy.shouldAttemptReconnect(3999, false, true));
  TEST_ASSERT_FALSE(policy.shouldAttemptReconnect(4000, false, false));
  TEST_ASSERT_TRUE(policy.shouldAttemptReconnect(4000, false, true));
  TEST_ASSERT_FALSE(policy.shouldAttemptReconnect(8999, false, true));
  TEST_ASSERT_TRUE(policy.shouldAttemptReconnect(9000, false, true));

  policy.onConnected();
  TEST_ASSERT_FALSE(policy.shouldAttemptReconnect(20000, true, true));
  TEST_ASSERT_FALSE(policy.shouldAttemptReconnect(20000, false, true));
  TEST_ASSERT_TRUE(policy.shouldAttemptReconnect(25000, false, true));
}

#include "wps_start.h"

void test_wps_start_errors_recover_without_waiting_for_driver_event()
{
  for (int failure = 0; failure <= 2; ++failure)
  {
    bool started = false, recovered = false;
    startWpsOrRecover([&] { return failure != 1; },
      [&] { started = true; return failure != 2; }, [&] { recovered = true; });
    TEST_ASSERT_EQUAL(failure != 1, started);
    TEST_ASSERT_EQUAL(failure != 0, recovered);
  }
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_wps_start_errors_recover_without_waiting_for_driver_event);
  RUN_TEST(test_devices_with_identical_suffix_have_distinct_ids);
  RUN_TEST(test_delayed_negotiation_survives_rollover_and_still_times_out);
  RUN_TEST(test_wifi_reconnect_policy_throttles_respects_idle_and_survives_rollover);
  RUN_TEST(test_continuous_sender_returns_after_budget_and_fragmented_frames_survive);
  RUN_TEST(test_arena_bounds_growth_alignment_and_exhaustion);
  return UNITY_END();
}
