#ifndef CEST_UTILS_DIFF_HPP
#define CEST_UTILS_DIFF_HPP

#include <algorithm>
#include <cstddef>
#include <string>

namespace cest::detail {

/// Strings longer than this get a positioned diff instead of just being
/// printed.
inline constexpr std::size_t DiffStringThreshold = 40;
/// Printed values longer than this are cut with a `… (N more)` marker.
inline constexpr std::size_t MaxValueLength = 500;
/// Characters shown on each side of the first difference of a long string.
inline constexpr std::size_t DiffContext = 20;

inline constexpr const char *Ellipsis = "\xE2\x80\xA6"; // U+2026

/// True for the continuation bytes of a UTF-8 sequence.
inline bool isUtf8Continuation(char c) {
  return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

/// Cuts `text` to at most `max` bytes (never in the middle of a UTF-8
/// character) and appends `… (N more)` where N is the number of bytes dropped.
inline std::string truncateValue(const std::string &text,
                                 std::size_t max = MaxValueLength) {
  if (text.size() <= max)
    return text;
  std::size_t cut = max;
  while (cut > 0 && isUtf8Continuation(text[cut]))
    --cut;
  return text.substr(0, cut) + Ellipsis + " (" +
         std::to_string(text.size() - cut) + " more)";
}

/// Makes control characters visible so a diff line stays on one line.
inline std::string escapeForDiff(const std::string &text) {
  std::string out;
  for (char c : text) {
    switch (c) {
    case '\n':
      out += "\\n";
      break;
    case '\r':
      out += "\\r";
      break;
    case '\t':
      out += "\\t";
      break;
    default:
      out += c;
    }
  }
  return out;
}

/// Number of characters (not bytes) in an already-escaped string.
inline std::size_t displayWidth(const std::string &text) {
  std::size_t width = 0;
  for (char c : text)
    if (!isUtf8Continuation(c))
      ++width;
  return width;
}

/// Index of the first byte at which the two strings differ (the length of the
/// shorter one when one is a prefix of the other).
inline std::size_t firstDifference(const std::string &a, const std::string &b) {
  const std::size_t n = (std::min)(a.size(), b.size());
  std::size_t i = 0;
  while (i < n && a[i] == b[i])
    ++i;
  return i;
}

/// Splits `text` at '\n'; a trailing newline does not add an empty line.
inline std::string lineAt(const std::string &text, std::size_t line) {
  std::size_t start = 0;
  for (std::size_t l = 0; l < line; ++l) {
    const std::size_t nl = text.find('\n', start);
    if (nl == std::string::npos)
      return std::string();
    start = nl + 1;
  }
  const std::size_t end = text.find('\n', start);
  return text.substr(start, end == std::string::npos ? end : end - start);
}

/**
 * @brief Describes where two strings differ, for strings long enough that
 *        reading both in full is tedious. Returns an empty string for short
 *        strings (the plain `expect(a).toBe(b)` line is enough there).
 *
 * Multi-line strings are compared line by line and the first differing line
 * is shown; single-line strings are shown around the first differing
 * character with a caret under it.
 */
inline std::string stringDiff(const std::string &actual,
                              const std::string &expected) {
  if (actual.size() <= DiffStringThreshold &&
      expected.size() <= DiffStringThreshold &&
      actual.find('\n') == std::string::npos &&
      expected.find('\n') == std::string::npos)
    return std::string();

  const std::size_t at = firstDifference(actual, expected);
  std::size_t line = 0;
  std::size_t lineStart = 0;
  for (std::size_t i = 0; i < at; ++i) {
    if (actual[i] == '\n') {
      ++line;
      lineStart = i + 1;
    }
  }
  while (lineStart > 0 && lineStart < actual.size() &&
         isUtf8Continuation(actual[lineStart]))
    --lineStart;
  const std::size_t column = at - lineStart + 1;

  std::string out = "first difference at index " + std::to_string(at) +
                    " (line " + std::to_string(line + 1) + ", column " +
                    std::to_string(column) + ")";

  const bool multiLine = actual.find('\n') != std::string::npos ||
                         expected.find('\n') != std::string::npos;
  if (multiLine) {
    out += "\n  - expected: " +
           truncateValue(escapeForDiff(lineAt(expected, line)), 200) +
           "\n  + received: " +
           truncateValue(escapeForDiff(lineAt(actual, line)), 200);
    return out;
  }

  // One line: show a window around the difference, with a caret under it.
  std::size_t from = at > DiffContext ? at - DiffContext : 0;
  while (from > 0 && isUtf8Continuation(actual[from]))
    --from;
  const auto window = [&](const std::string &s) {
    std::size_t to = (std::min)(s.size(), at + DiffContext);
    while (to < s.size() && isUtf8Continuation(s[to]))
      ++to;
    std::string w;
    if (from > 0)
      w += Ellipsis;
    w += escapeForDiff(s.substr((std::min)(from, s.size()), to - from));
    if (to < s.size())
      w += Ellipsis;
    return w;
  };

  const std::string expectedLine = "  expected: \"" + window(expected) + "\"";
  const std::string receivedLine = "  received: \"" + window(actual) + "\"";
  const std::size_t caret =
      13 + (from > 0 ? 1 : 0) +
      displayWidth(escapeForDiff(actual.substr(from, at - from)));
  out += "\n" + expectedLine + "\n" + receivedLine + "\n" +
         std::string(caret, ' ') + "^";
  return out;
}

} // namespace cest::detail

#endif // CEST_UTILS_DIFF_HPP
