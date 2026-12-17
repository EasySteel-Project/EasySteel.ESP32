#include <unity.h>
#include <array>
#include <memory>
#include <string>
#include "web_transport.cpp"
#include "mock_globals.cpp"

void setUp() { g_mockMillis = 100; }
void tearDown() { TEST_ASSERT_EQUAL_UINT32(0, WebRequest::liveCount.load()); }

void test_response_publishes_status_and_body_only_after_loop_completion()
{
  std::shared_ptr<WebRequest> job = std::make_shared<WebRequest>();
  DeferredWebResponse response(job);
  AsyncWebServerRequest socket;
  response._respond(&socket);
  TEST_ASSERT_EQUAL_INT(0, socket.status);
  TEST_ASSERT_FALSE(response._finished());
  job->send(409, "application/json", "{\"error\":\"busy\"}");
  job->ready.store(true);
  response._ack(&socket, 0, 0);
  TEST_ASSERT_EQUAL_INT(409, socket.status);
  TEST_ASSERT_EQUAL_STRING("{\"error\":\"busy\"}", socket.body.c_str());
  response._ack(&socket, socket.body.length(), 0);
  TEST_ASSERT_TRUE(response._finished());
  TEST_ASSERT_EQUAL_INT(1, socket.starts);
}

void test_disconnect_cancels_request_without_dangling_loop_data()
{
  std::shared_ptr<WebRequest> job = std::make_shared<WebRequest>();
  job->body = "owned request data";
  {
    DeferredWebResponse response(job);
    TEST_ASSERT_FALSE(job->cancelled.load());
  }
  TEST_ASSERT_TRUE(job->cancelled.load());
  TEST_ASSERT_EQUAL_STRING("owned request data", job->body.c_str());
  // A response completed concurrently with disconnect is still owned until job release.
  job->send(202, "application/json", "{}");
  job->ready.store(true);
}

void test_unprocessed_request_times_out_once_and_ignores_late_response()
{
  std::shared_ptr<WebRequest> job = std::make_shared<WebRequest>();
  DeferredWebResponse response(job);
  AsyncWebServerRequest socket;
  response._respond(&socket);
  g_mockMillis = 2100;
  response._ack(&socket, 0, 0);
  TEST_ASSERT_EQUAL_INT(503, socket.status);
  TEST_ASSERT_TRUE(job->cancelled.load());
  job->send(200, "text/plain", "too late");
  job->ready.store(true);
  response._ack(&socket, 1, 0);
  TEST_ASSERT_EQUAL_INT(503, socket.status);
  TEST_ASSERT_EQUAL_INT(1, socket.starts);
}

void test_repeated_disconnects_and_timeouts_release_all_queued_requests()
{
  constexpr size_t capacity = 4;
  constexpr size_t maxBodySize = 512;
  WebRequestQueue<std::shared_ptr<WebRequest>, capacity> queue;

  for (size_t batch = 0; batch < 128; ++batch)
  {
    std::array<AsyncWebServerRequest, capacity> sockets;
    std::array<std::unique_ptr<DeferredWebResponse>, capacity> responses;
    std::array<std::string, capacity> payloads;

    for (size_t slot = 0; slot < capacity; ++slot)
    {
      const size_t bodySize = 1 + ((batch * capacity + slot) * 31) % maxBodySize;
      payloads[slot].assign(bodySize, static_cast<char>('a' + slot));
      auto job = std::make_shared<WebRequest>();
      job->body = payloads[slot].c_str();
      TEST_ASSERT_TRUE(queue.push(job));
      responses[slot] = std::make_unique<DeferredWebResponse>(job);
      responses[slot]->_respond(&sockets[slot]);
    }
    TEST_ASSERT_FALSE(queue.push(std::make_shared<WebRequest>()));

    // Drop half the responses while their request data is still queued.
    responses[0].reset();
    responses[2].reset();
    g_mockMillis += 1999;
    for (size_t slot = 1; slot < capacity; slot += 2)
    {
      responses[slot]->_ack(&sockets[slot], 0, 0);
      TEST_ASSERT_EQUAL_INT(0, sockets[slot].starts);
    }
    ++g_mockMillis;
    for (size_t slot = 1; slot < capacity; slot += 2)
    {
      responses[slot]->_ack(&sockets[slot], 0, 0);
      TEST_ASSERT_EQUAL_INT(503, sockets[slot].status);
    }

    TEST_ASSERT_EQUAL_UINT32(capacity, WebRequest::liveCount.load());
    for (size_t slot = 0; slot < capacity; ++slot)
    {
      std::shared_ptr<WebRequest> job;
      TEST_ASSERT_TRUE(queue.pop(job));
      TEST_ASSERT_TRUE(job->cancelled.load());
      TEST_ASSERT_EQUAL_STRING(payloads[slot].c_str(), job->body.c_str());
      if (responses[slot])
      {
        // Simulate the loop publishing a result after the timeout won.
        job->send(200, "text/plain", "too late");
        job->ready.store(true);
        responses[slot]->_ack(&sockets[slot], sockets[slot].body.length(), 0);
        TEST_ASSERT_EQUAL_INT(503, sockets[slot].status);
        TEST_ASSERT_EQUAL_INT(1, sockets[slot].starts);
        TEST_ASSERT_TRUE(responses[slot]->_finished());
        responses[slot].reset();
      }
      else
      {
        TEST_ASSERT_EQUAL_INT(0, sockets[slot].starts);
      }
    }
    std::shared_ptr<WebRequest> remaining;
    TEST_ASSERT_FALSE(queue.pop(remaining));
    TEST_ASSERT_EQUAL_UINT32(0, WebRequest::liveCount.load());
  }
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_response_publishes_status_and_body_only_after_loop_completion);
  RUN_TEST(test_disconnect_cancels_request_without_dangling_loop_data);
  RUN_TEST(test_unprocessed_request_times_out_once_and_ignores_late_response);
  RUN_TEST(test_repeated_disconnects_and_timeouts_release_all_queued_requests);
  return UNITY_END();
}
