#include "round_settings.h"
#include <unity.h>
#include "scoring_rules.h"
#include "scoring_rules.cpp"

void test_round_settings_keep_last_valid_delay_and_are_independent()
{
    RoundSettings first;
    RoundSettings second;
    TEST_ASSERT_EQUAL_INT(MAX_TARGETS, first.targetCount);
    TEST_ASSERT_TRUE(first.setPreparationDelay(30));
    TEST_ASSERT_FALSE(first.setPreparationDelay(31));
    TEST_ASSERT_FALSE(first.setPreparationDelay(-1));
    TEST_ASSERT_EQUAL_INT(30, first.preparationDelay);
    TEST_ASSERT_EQUAL_INT(0, second.preparationDelay);
    TEST_ASSERT_TRUE(first.setPreparationDelay(0));
}

void setUp(void) {}
void tearDown(void) {}

void test_unconfigured_hits_do_not_reduce_missed_target_count(void)
{
    bool hitMask[MAX_TARGETS] = {};
    hitMask[1] = true;
    hitMask[3] = true;
    hitMask[4] = true;

    TEST_ASSERT_EQUAL_INT(1, scoringRulesCalculateMissedTargets(3, hitMask, RoundMode::Competition));
}

void test_missed_target_count_handles_supported_boundaries(void)
{
    bool hitMask[MAX_TARGETS] = {};
    TEST_ASSERT_EQUAL_INT(0, scoringRulesCalculateMissedTargets(1, hitMask, RoundMode::Competition));
    TEST_ASSERT_EQUAL_INT(4, scoringRulesCalculateMissedTargets(5, hitMask, RoundMode::Competition));

    hitMask[1] = true;
    hitMask[2] = true;
    hitMask[3] = true;
    hitMask[4] = true;
    TEST_ASSERT_EQUAL_INT(0, scoringRulesCalculateMissedTargets(5, hitMask, RoundMode::Competition));
}

void test_only_configured_targets_are_recorded_outside_reaction_drill(void)
{
    TEST_ASSERT_TRUE(scoringRulesShouldRecordTarget(0, 3, RoundMode::Competition));
    TEST_ASSERT_TRUE(scoringRulesShouldRecordTarget(2, 3, RoundMode::Competition));
    TEST_ASSERT_FALSE(scoringRulesShouldRecordTarget(3, 3, RoundMode::Competition));
    TEST_ASSERT_TRUE(scoringRulesShouldRecordTarget(4, 3, RoundMode::ReactionDrill));
    TEST_ASSERT_FALSE(scoringRulesShouldRecordTarget(-1, 3, RoundMode::ReactionDrill));
    TEST_ASSERT_FALSE(scoringRulesShouldRecordTarget(MAX_TARGETS, 3, RoundMode::ReactionDrill));
}

void test_only_stop_plate_ends_competition_and_any_accepted_hit_ends_drill(void)
{
    TEST_ASSERT_TRUE(scoringRulesHitEndsRound(0, RoundMode::Competition));
    TEST_ASSERT_FALSE(scoringRulesHitEndsRound(1, RoundMode::Competition));
    TEST_ASSERT_TRUE(scoringRulesHitEndsRound(0, RoundMode::ReactionDrill));
    TEST_ASSERT_TRUE(scoringRulesHitEndsRound(MAX_TARGETS - 1, RoundMode::ReactionDrill));
}

void test_reaction_drill_always_scores_zero_missed_targets(void)
{
    bool emptyMask[MAX_TARGETS] = {};
    TEST_ASSERT_EQUAL_INT(0, scoringRulesCalculateMissedTargets(5, emptyMask, RoundMode::ReactionDrill));

    bool singleHitMask[MAX_TARGETS] = {};
    singleHitMask[2] = true;
    TEST_ASSERT_EQUAL_INT(0, scoringRulesCalculateMissedTargets(5, singleHitMask, RoundMode::ReactionDrill));

    bool stopHitMask[MAX_TARGETS] = {};
    stopHitMask[0] = true;
    TEST_ASSERT_EQUAL_INT(0, scoringRulesCalculateMissedTargets(5, stopHitMask, RoundMode::ReactionDrill));
}

void test_final_score_caps_time_without_overflow()
{
    TEST_ASSERT_EQUAL(4250, scoringRulesFinalTime(1250, 1));
    TEST_ASSERT_EQUAL(30000, scoringRulesFinalTime(29000, 1));
    TEST_ASSERT_EQUAL(30000, scoringRulesFinalTime(30010, 0));
    TEST_ASSERT_EQUAL(30000, scoringRulesFinalTime(1000, 2147483647));
    TEST_ASSERT_EQUAL(1000, scoringRulesFinalTime(1000, -1));
}

int main(int argc, char **argv)
{
    UNITY_BEGIN();
    RUN_TEST(test_round_settings_keep_last_valid_delay_and_are_independent);
    RUN_TEST(test_final_score_caps_time_without_overflow);
    RUN_TEST(test_unconfigured_hits_do_not_reduce_missed_target_count);
    RUN_TEST(test_missed_target_count_handles_supported_boundaries);
    RUN_TEST(test_only_configured_targets_are_recorded_outside_reaction_drill);
    RUN_TEST(test_only_stop_plate_ends_competition_and_any_accepted_hit_ends_drill);
    RUN_TEST(test_reaction_drill_always_scores_zero_missed_targets);
    return UNITY_END();
}
