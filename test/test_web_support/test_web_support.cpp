#include <unity.h>
#include "web_body.h"
#include "web_settings_validation.h"
#include "browser_update.h"
#include "web_template.h"
#include "web_request_queue.h"
#include "restart_timer.h"
#include <memory>
#include <cstring>
#ifndef PROGMEM
#define PROGMEM
#endif
#include "training_page.h"

void setUp() {}
void tearDown() {}

void test_fragmented_json_is_complete_and_terminated()
{
  WebBody body;
  TEST_ASSERT_TRUE(body.append(reinterpret_cast<const unsigned char *>("{\"action\":"), 10, 0, 17));
  TEST_ASSERT_TRUE(body.append(reinterpret_cast<const unsigned char *>("\"stop\"}"), 7, 10, 17));
  TEST_ASSERT_EQUAL_STRING("{\"action\":\"stop\"}", body.bytes);
  TEST_ASSERT_EQUAL_UINT32(17, body.size);
}

void test_body_rejects_oversize_out_of_order_and_changed_length()
{
  WebBody body;
  const unsigned char data[] = "abc";
  TEST_ASSERT_FALSE(body.append(data, 3, 0, 513));
  TEST_ASSERT_FALSE(body.append(data, 3, 1, 3));
  TEST_ASSERT_TRUE(body.append(data, 2, 0, 3));
  TEST_ASSERT_FALSE(body.append(data, 1, 2, 4));
  TEST_ASSERT_FALSE(body.append(data, 2, 2, 3));
  TEST_ASSERT_EQUAL_STRING("ab", body.bytes);
}

void test_template_preserves_css_and_streams_owned_replacements()
{
  std::vector<WebTemplateValue> values{{"NAME", "long replacement"}, {"EMPTY", ""}};
  WebTemplate stream("width:100%;%NAME%:%EMPTY%:50%:%UNKNOWN%:%", values);
  values[0].value = "changed";
  std::string actual;
  unsigned char chunk[3];
  size_t count;
  while ((count = stream.read(chunk, sizeof(chunk))) != 0)
  {
    actual.append(reinterpret_cast<char *>(chunk), count);
  }
  TEST_ASSERT_EQUAL_STRING("width:100%;long replacement::50%:%UNKNOWN%:%", actual.c_str());
}

void test_bug042_template_escapes_html_for_untrusted_values()
{
  std::vector<WebTemplateValue> values{
    {"DEVICE_NAME", "Bay \"1\" <script>alert('x')&</script>", true},
    {"WIFI_SSID", "Range<5>&'Guest'\"WiFi\"", true},
    {"TRUSTED", "<b>OK &amp; &#9881;</b>"}
  };
  WebTemplate stream("<input value=\"%DEVICE_NAME%\"><div>%WIFI_SSID%</div>%TRUSTED%", values);
  std::string actual;
  unsigned char chunk[5];
  size_t count;
  while ((count = stream.read(chunk, sizeof(chunk))) != 0)
  {
    actual.append(reinterpret_cast<char *>(chunk), count);
  }
  TEST_ASSERT_EQUAL_STRING(
    "<input value=\"Bay &quot;1&quot; &lt;script&gt;alert(&#39;x&#39;)&amp;&lt;/script&gt;\">"
    "<div>Range&lt;5&gt;&amp;&#39;Guest&#39;&quot;WiFi&quot;</div>"
    "<b>OK &amp; &#9881;</b>",
    actual.c_str());
}

void test_queue_is_bounded_and_preserves_order_across_wrap()
{
  WebRequestQueue<int, 2> queue;
  TEST_ASSERT_TRUE(queue.push(7));
  TEST_ASSERT_TRUE(queue.push(9));
  TEST_ASSERT_FALSE(queue.push(11));
  int value = 0;
  TEST_ASSERT_TRUE(queue.pop(value));
  TEST_ASSERT_EQUAL_INT(7, value);
  TEST_ASSERT_TRUE(queue.push(11));
  TEST_ASSERT_TRUE(queue.pop(value));
  TEST_ASSERT_EQUAL_INT(9, value);
  TEST_ASSERT_TRUE(queue.pop(value));
  TEST_ASSERT_EQUAL_INT(11, value);
  TEST_ASSERT_FALSE(queue.pop(value));
}

void test_queue_releases_consumed_request_and_expiry_wraps()
{
  WebRequestQueue<std::shared_ptr<int>, 2> queue;
  std::shared_ptr<int> item = std::make_shared<int>(1);
  std::weak_ptr<int> observer = item;
  queue.push(item);
  item.reset();
  queue.pop(item);
  item.reset();
  TEST_ASSERT_TRUE(observer.expired());
  TEST_ASSERT_FALSE(webRequestExpired(0x000002e6, 0xffffff00));
  TEST_ASSERT_TRUE(webRequestExpired(0x000002e8, 0xffffff00));
}

void test_update_requires_idle_reservation_and_one_matching_upload()
{
  BrowserUpdateSession update;
  TEST_ASSERT_FALSE(update.reserve(7, 100, false));
  TEST_ASSERT_FALSE(update.claim(7, 100));
  TEST_ASSERT_TRUE(update.reserve(7, 100, true));
  TEST_ASSERT_FALSE(update.reserve(8, 101, true));
  TEST_ASSERT_FALSE(update.claim(8, 101));
  TEST_ASSERT_TRUE(update.claim(7, 101));
  TEST_ASSERT_FALSE(update.claim(7, 102));
  TEST_ASSERT_TRUE(update.acceptChunk(7, 0, 512, 102));
  TEST_ASSERT_FALSE(update.acceptChunk(8, 512, 20, 103));
  TEST_ASSERT_FALSE(update.acceptChunk(7, 0, 20, 103));
  TEST_ASSERT_TRUE(update.acceptChunk(7, 512, 20, 103));
  update.finish(false);
  TEST_ASSERT_FALSE(update.acceptChunk(7, 532, 20, 104));
  update.reset();
  TEST_ASSERT_EQUAL_UINT32(0, update.lease());
  TEST_ASSERT_TRUE(update.reserve(8, 105, true));
}

void test_update_inactivity_and_success_have_distinct_lifetimes()
{
  BrowserUpdateSession update;
  TEST_ASSERT_TRUE(update.reserve(7, 0xfffffff0, true));
  TEST_ASSERT_FALSE(update.expired(0xfffffff0 + uint32_t(14999)));
  TEST_ASSERT_TRUE(update.expired(0xfffffff0 + uint32_t(15000)));
  TEST_ASSERT_FALSE(update.claim(7, 0xfffffff0 + uint32_t(15000)));
  update.reset();
  TEST_ASSERT_TRUE(update.reserve(8, 10, true));
  TEST_ASSERT_TRUE(update.claim(8, 11));
  update.finish(true);
  TEST_ASSERT_FALSE(update.expired(20000));
  TEST_ASSERT_FALSE(update.reserve(9, 20000, true));
}

void test_late_chunk_cannot_revive_upload_before_timeout_tick()
{
  BrowserUpdateSession update;
  const uint32_t start = 0xffffff00U;
  TEST_ASSERT_TRUE(update.reserve(7, start, true));
  TEST_ASSERT_TRUE(update.claim(7, start));
  TEST_ASSERT_TRUE(update.acceptChunk(7, 0, 512, start + 14999U));
  TEST_ASSERT_TRUE(update.acceptChunk(7, 512, 512, start + 29998U));
  TEST_ASSERT_FALSE(update.acceptChunk(7, 1024, 20, start + 44998U));
  TEST_ASSERT_TRUE(update.expired(start + 44998U));
  TEST_ASSERT_FALSE(update.acceptChunk(7, 1024, 20, start + 44999U));
}

void test_settings_port_validation_rejects_wrap_and_non_numeric_values()
{
  uint16_t port = 53421;
  TEST_ASSERT_TRUE(webSettingsParsePort("1", port));
  TEST_ASSERT_EQUAL_UINT16(1, port);
  TEST_ASSERT_TRUE(webSettingsParsePort("53421", port));
  TEST_ASSERT_EQUAL_UINT16(53421, port);
  TEST_ASSERT_TRUE(webSettingsParsePort("65535", port));
  TEST_ASSERT_EQUAL_UINT16(65535, port);

  port = 12345;
  TEST_ASSERT_FALSE(webSettingsParsePort(nullptr, port));
  TEST_ASSERT_FALSE(webSettingsParsePort("", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("0", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("-1", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("+80", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("65536", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("70000", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("abc", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("80abc", port));
  TEST_ASSERT_FALSE(webSettingsParsePort(" 80", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("80 ", port));
  TEST_ASSERT_FALSE(webSettingsParsePort("999999999999999", port));
  TEST_ASSERT_EQUAL_UINT16(12345, port);
}

void test_settings_delay_validation_rejects_out_of_range_and_non_numeric_values()
{
  int delay = -1;
  TEST_ASSERT_TRUE(webSettingsParsePreparationDelay("0", delay));
  TEST_ASSERT_EQUAL_INT(0, delay);
  TEST_ASSERT_TRUE(webSettingsParsePreparationDelay("10", delay));
  TEST_ASSERT_EQUAL_INT(10, delay);
  TEST_ASSERT_TRUE(webSettingsParsePreparationDelay("30", delay));
  TEST_ASSERT_EQUAL_INT(30, delay);

  delay = 10;
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay(nullptr, delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("-1", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("+5", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("31", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("abc", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("5s", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay(" 5", delay));
  TEST_ASSERT_FALSE(webSettingsParsePreparationDelay("9999999999", delay));
  TEST_ASSERT_EQUAL_INT(10, delay);
}

void test_prep_delay_is_disabled_before_first_state_reply()
{
  const char *select = std::strstr(TRAINING_PAGE, "<select id=\"prep-delay-select\"");
  TEST_ASSERT_NOT_NULL(select);
  const char *end = std::strchr(select, '>');
  const char *disabled = std::strstr(select, " disabled");
  TEST_ASSERT_NOT_NULL(end);
  TEST_ASSERT_NOT_NULL(disabled);
  TEST_ASSERT_TRUE(disabled < end);
}

void test_keep_awake_starts_unpressed()
{
  const char *button = std::strstr(TRAINING_PAGE, "<button id=\"btn-wake\"");
  TEST_ASSERT_NOT_NULL(button);
  const char *end = std::strchr(button, '>');
  const char *off = std::strstr(button, " aria-pressed=\"false\"");
  TEST_ASSERT_NOT_NULL(end);
  TEST_ASSERT_NOT_NULL(off);
  TEST_ASSERT_TRUE(off < end);
}

void test_bug045_settings_commit_skips_device_save_when_delay_fails()
{
  bool deviceSaveCalled = false;
  int appliedDelay = 5;
  const bool ok = webSettingsCommit(
    true,
    appliedDelay,
    12,
    [&]() {
      deviceSaveCalled = true;
      return true;
    },
    [&](int) {
      return false;
    });
  TEST_ASSERT_FALSE(ok);
  TEST_ASSERT_FALSE(deviceSaveCalled);
  TEST_ASSERT_EQUAL_INT(5, appliedDelay);
}

void test_bug045_settings_commit_rolls_back_delay_when_device_save_fails()
{
  int appliedDelay = 5;
  int setDelayCalls = 0;
  const bool ok = webSettingsCommit(
    true,
    appliedDelay,
    12,
    []() { return false; },
    [&](int seconds) {
      ++setDelayCalls;
      appliedDelay = seconds;
      return true;
    });
  TEST_ASSERT_FALSE(ok);
  TEST_ASSERT_EQUAL_INT(2, setDelayCalls);
  TEST_ASSERT_EQUAL_INT(5, appliedDelay);
}

void test_bug045_settings_commit_skips_delay_write_when_unchanged()
{
  bool deviceSaveCalled = false;
  bool setDelayCalled = false;
  const bool ok = webSettingsCommit(
    true,
    5,
    5,
    [&]() {
      deviceSaveCalled = true;
      return true;
    },
    [&](int) {
      setDelayCalled = true;
      return false;
    });
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_TRUE(deviceSaveCalled);
  TEST_ASSERT_FALSE(setDelayCalled);
}

void test_bug045_settings_commit_persists_both_on_success()
{
  bool deviceSaveCalled = false;
  int appliedDelay = 5;
  const bool ok = webSettingsCommit(
    true,
    appliedDelay,
    15,
    [&]() {
      deviceSaveCalled = true;
      return true;
    },
    [&](int seconds) {
      appliedDelay = seconds;
      return true;
    });
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_TRUE(deviceSaveCalled);
  TEST_ASSERT_EQUAL_INT(15, appliedDelay);
}

void test_restart_timer_triggers_across_millis_rollover_sentinel()
{
  RestartTimer timer;
  TEST_ASSERT_FALSE(timer.isPending());
  TEST_ASSERT_FALSE(timer.isDue(0UL));

  // Scheduling at 0xFFFFF830 with a 2000 ms delay wraps (now + 2000) to 0.
  timer.schedule(0xFFFFF830UL, 2000UL);
  TEST_ASSERT_TRUE(timer.isPending());
  TEST_ASSERT_FALSE(timer.isDue(0xFFFFF830UL));
  TEST_ASSERT_FALSE(timer.isDue(0xFFFFFFFFUL));
  TEST_ASSERT_TRUE(timer.isDue(0UL));
  TEST_ASSERT_TRUE(timer.isDue(50UL));
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_restart_timer_triggers_across_millis_rollover_sentinel);
  RUN_TEST(test_bug045_settings_commit_skips_device_save_when_delay_fails);
  RUN_TEST(test_bug045_settings_commit_rolls_back_delay_when_device_save_fails);
  RUN_TEST(test_bug045_settings_commit_skips_delay_write_when_unchanged);
  RUN_TEST(test_bug045_settings_commit_persists_both_on_success);
  RUN_TEST(test_keep_awake_starts_unpressed);
  RUN_TEST(test_prep_delay_is_disabled_before_first_state_reply);
  RUN_TEST(test_settings_port_validation_rejects_wrap_and_non_numeric_values);
  RUN_TEST(test_settings_delay_validation_rejects_out_of_range_and_non_numeric_values);
  RUN_TEST(test_late_chunk_cannot_revive_upload_before_timeout_tick);
  RUN_TEST(test_update_requires_idle_reservation_and_one_matching_upload);
  RUN_TEST(test_update_inactivity_and_success_have_distinct_lifetimes);
  RUN_TEST(test_fragmented_json_is_complete_and_terminated);
  RUN_TEST(test_body_rejects_oversize_out_of_order_and_changed_length);
  RUN_TEST(test_template_preserves_css_and_streams_owned_replacements);
  RUN_TEST(test_bug042_template_escapes_html_for_untrusted_values);
  RUN_TEST(test_queue_is_bounded_and_preserves_order_across_wrap);
  RUN_TEST(test_queue_releases_consumed_request_and_expiry_wraps);
  return UNITY_END();
}
