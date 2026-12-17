#pragma once

enum class RoundMode : int
{
  Competition = 0,
  LegacyAllTargets = 1,
  ReactionDrill = 2
};

constexpr bool roundModeIsSelectable(int mode)
{
  return mode == static_cast<int>(RoundMode::Competition) ||
    mode == static_cast<int>(RoundMode::ReactionDrill);
}

constexpr bool roundModePublishesEvents(RoundMode mode)
{
  return mode != RoundMode::ReactionDrill;
}

constexpr bool roundModeStartsPhoneTraining(RoundMode mode, bool phonePaired, bool pcConnected)
{
  return mode != RoundMode::ReactionDrill && phonePaired && !pcConnected;
}

constexpr bool roundModeUsesLocalResult(RoundMode mode, bool phoneTraining)
{
  return mode == RoundMode::ReactionDrill || phoneTraining;
}

constexpr bool roundModeAllowsResultReview(RoundMode mode)
{
  return mode != RoundMode::ReactionDrill;
}
