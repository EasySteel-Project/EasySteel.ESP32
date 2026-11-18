#include <unity.h>
#include "tcp_outgoing_queue.h"
#include "tcp_outgoing_queue.cpp"

void setUp(void)
{
    tcpOutgoingQueueClear();
}

void tearDown(void) {}

void test_queue_preserves_partial_message_until_fully_consumed(void)
{
    const char payload[] = "abcdef";
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush(payload, 6, TcpMessageKind::Live));

    TcpOutgoingView view = {};
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_UINT32(6, view.length);

    TcpOutgoingCompletion completion = {};
    TEST_ASSERT_FALSE(tcpOutgoingQueueConsume(2, completion));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_UINT32(4, view.length);
    TEST_ASSERT_EQUAL_MEMORY("cdef", view.data, 4);

    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(4, completion));
    TEST_ASSERT_EQUAL_INT(
      static_cast<int>(TcpMessageKind::Live),
      static_cast<int>(completion.kind));
    TEST_ASSERT_EQUAL_UINT32(0, tcpOutgoingQueueGetCount());
}

void test_result_completion_retains_metadata(void)
{
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush(
      "result", 6, TcpMessageKind::ConfirmedResult, "run-42"));

    TcpOutgoingCompletion completion = {};
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(6, completion));
    TEST_ASSERT_EQUAL_INT(
      static_cast<int>(TcpMessageKind::ConfirmedResult),
      static_cast<int>(completion.kind));
    TEST_ASSERT_EQUAL_STRING("run-42", completion.runId);
}

void test_queue_has_bounded_capacity(void)
{
    for (int index = 0; index < 16; index++)
        TEST_ASSERT_TRUE(tcpOutgoingQueuePush("x", 1, TcpMessageKind::Live));

    TEST_ASSERT_FALSE(tcpOutgoingQueuePush("x", 1, TcpMessageKind::Live));
    TEST_ASSERT_EQUAL_UINT32(16, tcpOutgoingQueueGetCount());
}

void test_control_message_uses_reserved_slot_and_has_priority(void)
{
    for (int index = 0; index < 16; index++)
    {
        TEST_ASSERT_TRUE(tcpOutgoingQueuePush("live", 4, TcpMessageKind::Live));
    }

    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("pong", 4, TcpMessageKind::Control));
    TEST_ASSERT_EQUAL_UINT32(17, tcpOutgoingQueueGetCount());

    TcpOutgoingView view = {};
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_MEMORY("pong", view.data, 4);

    TcpOutgoingCompletion completion = {};
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(4, completion));
    TEST_ASSERT_EQUAL_INT(
      static_cast<int>(TcpMessageKind::Control),
      static_cast<int>(completion.kind));
    TEST_ASSERT_EQUAL_UINT32(16, tcpOutgoingQueueGetCount());
}

void test_control_waits_for_partial_result_before_taking_priority(void)
{
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush(
      "result\n", 7, TcpMessageKind::ConfirmedResult, "run-42"));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("live\n", 5, TcpMessageKind::Live));
    TcpOutgoingCompletion completion = {};
    TEST_ASSERT_FALSE(tcpOutgoingQueueConsume(2, completion));

    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("pong\n", 5, TcpMessageKind::Control));
    TcpOutgoingView view = {};
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_UINT32(5, view.length);
    TEST_ASSERT_EQUAL_MEMORY("sult\n", view.data, 5);
    TEST_ASSERT_FALSE(tcpOutgoingQueueConsume(2, completion));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_UINT32(3, view.length);
    TEST_ASSERT_EQUAL_MEMORY("lt\n", view.data, 3);
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(3, completion));
    TEST_ASSERT_EQUAL_STRING("run-42", completion.runId);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(TcpMessageKind::ConfirmedResult),
      static_cast<int>(completion.kind));

    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_MEMORY("pong\n", view.data, 5);
    TEST_ASSERT_FALSE(tcpOutgoingQueueConsume(2, completion));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_UINT32(3, view.length);
    TEST_ASSERT_EQUAL_MEMORY("ng\n", view.data, 3);
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(3, completion));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(TcpMessageKind::Control),
      static_cast<int>(completion.kind));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_MEMORY("live\n", view.data, 5);
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(5, completion));
    TEST_ASSERT_EQUAL_UINT32(0, tcpOutgoingQueueGetCount());
}

void test_pong_burst_keeps_partial_frame_and_latest_sequence()
{
    TcpOutgoingView view = {};
    TcpOutgoingCompletion completion = {};
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("pong1\n", 6, TcpMessageKind::Control));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("pong2\n", 6, TcpMessageKind::Control));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_MEMORY("pong2\n", view.data, 6);
    TEST_ASSERT_FALSE(tcpOutgoingQueueConsume(4, completion));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("pong3\n", 6, TcpMessageKind::Control));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePush("pong4\n", 6, TcpMessageKind::Control));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_UINT32(2, view.length);
    TEST_ASSERT_EQUAL_MEMORY("2\n", view.data, 2);
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(2, completion));
    TEST_ASSERT_TRUE(tcpOutgoingQueuePeek(view));
    TEST_ASSERT_EQUAL_MEMORY("pong4\n", view.data, 6);
    TEST_ASSERT_TRUE(tcpOutgoingQueueConsume(6, completion));
    TEST_ASSERT_FALSE(tcpOutgoingQueuePeek(view));
}

int main(int argc, char **argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_pong_burst_keeps_partial_frame_and_latest_sequence);
    RUN_TEST(test_queue_preserves_partial_message_until_fully_consumed);
    RUN_TEST(test_result_completion_retains_metadata);
    RUN_TEST(test_queue_has_bounded_capacity);
    RUN_TEST(test_control_message_uses_reserved_slot_and_has_priority);
    RUN_TEST(test_control_waits_for_partial_result_before_taking_priority);
    return UNITY_END();
}
