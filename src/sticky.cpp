#include "sticky.h"

namespace sticky {

bool due(const Timing &t, int64_t now_ms) {
  if (t.pending <= 0)
    return false; // nothing has been said since the last post
  if (now_ms - t.last_post_ms < kMinGapMs)
    return false;
  if (t.pending >= t.max_messages)
    return true; // a busy channel: don't wait for a quiet moment
  return now_ms - t.last_activity_ms >= static_cast<int64_t>(t.delay_s) * 1000;
}

std::string unescape_newlines(std::string text) {
  size_t pos = 0;
  while ((pos = text.find("\\n", pos)) != std::string::npos) {
    text.replace(pos, 2, "\n");
    ++pos;
  }
  return text;
}

std::string preview(const std::string &text, size_t max_chars) {
  std::string out;
  size_t chars = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(text[i]);
    bool lead = (c & 0xC0) != 0x80; // start of a UTF-8 character
    if (lead && chars == max_chars)
      return out + "...";
    if (lead)
      ++chars;
    out += (c == '\n' || c == '\r') ? ' ' : static_cast<char>(c);
  }
  return out;
}

} // namespace sticky
