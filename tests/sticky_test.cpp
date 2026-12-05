#include "check.h"
#include "sticky.h"

int main() {
  using sticky::due;
  using sticky::Timing;

  Timing t;
  t.delay_s = 10;
  t.max_messages = 5;
  t.last_post_ms = 0;

  // Nobody has said anything since the post: nothing to do
  CHECK(!due(t, 1000000));

  // Someone spoke, but the channel isn't quiet yet
  t.pending = 1;
  t.last_activity_ms = 100000;
  CHECK(!due(t, 105000));
  CHECK(!due(t, 109999));
  // Quiet for the full delay
  CHECK(due(t, 110000));

  // A busy channel reposts after max_messages, even without a quiet moment
  t.pending = 4;
  t.last_activity_ms = 109990;
  CHECK(!due(t, 110000));
  t.pending = 5;
  CHECK(due(t, 110000));

  // Never twice within the minimum gap, whatever the counts are
  t.last_post_ms = 109000;
  CHECK(!due(t, 110000));
  CHECK(due(t, 109000 + sticky::kMinGapMs));

  // Longer delays wait longer
  Timing slow;
  slow.delay_s = 60;
  slow.max_messages = 100;
  slow.pending = 3;
  slow.last_activity_ms = 1000000;
  CHECK(!due(slow, 1059999));
  CHECK(due(slow, 1060000));

  // Text helpers
  CHECK(sticky::unescape_newlines("a\\nb\\n\\nc") == "a\nb\n\nc");
  CHECK(sticky::unescape_newlines("no breaks") == "no breaks");
  CHECK(sticky::preview("short", 50) == "short");
  CHECK(sticky::preview("one\ntwo", 50) == "one two");
  CHECK(sticky::preview("abcdef", 3) == "abc...");
  CHECK(sticky::preview("abc", 3) == "abc");
  CHECK(sticky::preview("ñññññ", 2) == "ññ..."); // counts characters, not bytes
  CHECK(sticky::preview("", 5).empty());

  std::cout << "sticky_test passed" << std::endl;
}
