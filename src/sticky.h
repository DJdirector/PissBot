#pragma once
// Timing rules for sticky messages (no Discord dependency, so they are unit
// tested). A sticky is reposted when the channel has been quiet for a while,
// or when enough messages have piled up in a busy channel.
#include <cstdint>
#include <string>

namespace sticky {

constexpr int kDefaultDelaySeconds = 10;
constexpr int kMinDelaySeconds = 3;
constexpr int kMaxDelaySeconds = 3600;
constexpr int kDefaultMaxMessages = 10;
constexpr int kMinMaxMessages = 1;
constexpr int kMaxMaxMessages = 100;
constexpr int kMaxPerGuild = 50;
// Never post twice in a channel closer together than this (Discord allows
// about 5 messages per 5 seconds per channel).
constexpr int64_t kMinGapMs = 3000;

struct Timing {
  int delay_s = kDefaultDelaySeconds;
  int max_messages = kDefaultMaxMessages;
  int pending = 0;              // messages since the sticky was last posted
  int64_t last_activity_ms = 0; // when the latest of them arrived
  int64_t last_post_ms = 0;     // when the sticky was last posted
};

// True when the sticky should be reposted now.
bool due(const Timing &t, int64_t now_ms);

// Slash command options are one line, so "\n" in the text becomes a new line.
std::string unescape_newlines(std::string text);

// The first `max_chars` characters of text on one line, with "..." when cut.
std::string preview(const std::string &text, size_t max_chars);

} // namespace sticky
