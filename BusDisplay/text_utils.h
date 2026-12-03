#ifndef TEXT_UTILS_H
#define TEXT_UTILS_H

#include <cstddef>

// Callback that measures the rendered width of a NUL-terminated UTF-8 string.
using TextWidthFn = int (*)(const char* text, void* ctx);

// Steps back one complete UTF-8 codepoint from byte offset `len` in `str`.
size_t prevUtf8Boundary(const char* str, size_t len);

// Copies up to `dstSize - 1` bytes from `src` into `dst`, never splitting a
// multi-byte UTF-8 sequence. Always NUL-terminates when `dstSize > 0`.
// Returns the byte length written to `dst`.
size_t copyUtf8Safe(char* dst, size_t dstSize, const char* src);

// Truncates UTF-8 `input` into `out` so that `measureWidth(out, ctx) <= maxWidth`,
// cutting only on valid UTF-8 codepoint boundaries and appending `ellipsis` when
// truncated. Uses ASCII "..." by default so Latin text aligns cleanly in
// lgfxJapanGothic fonts.
void truncateUtf8ToWidth(
  const char* input,
  char* out,
  size_t outSize,
  int maxWidth,
  TextWidthFn measureWidth,
  void* ctx = nullptr,
  const char* ellipsis = "..."
);

// Parses an ISO-8601 timestamp (e.g. "2026-01-17T18:24:36+00:00" or "...Z")
// and formats it as "HH:MM" in Europe/Lisbon local time (WET/WEST with EU DST
// rules: last Sunday of March 01:00 UTC -> last Sunday of October 01:00 UTC).
// Returns true on success; on failure writes "" to `out` and returns false.
bool formatPortoTime(const char* isoTimestamp, char* out, size_t outSize);

#endif  // TEXT_UTILS_H
