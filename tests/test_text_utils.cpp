#include <cstdio>
#include <cstring>
#include <string>

#include "text_utils.h"

namespace {

int gFailures = 0;

void expectTrue(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "FAIL [line %d]: expected true: %s\n", line, expr);
    ++gFailures;
  }
}

void expectEqStr(const char* actual, const char* expected, const char* label, int line) {
  if (std::strcmp(actual, expected) != 0) {
    std::fprintf(stderr, "FAIL [line %d] %s: expected \"%s\", got \"%s\"\n",
                 line, label, expected, actual);
    ++gFailures;
  }
}

#define EXPECT_TRUE(cond) expectTrue((cond), #cond, __LINE__)
#define EXPECT_STREQ(actual, expected) expectEqStr((actual), (expected), #actual, __LINE__)

// Validates that `s` contains no truncated or invalid UTF-8 sequences.
bool isValidUtf8(const char* s) {
  const auto* p = reinterpret_cast<const unsigned char*>(s);
  while (*p != '\0') {
    if (*p < 0x80) {
      ++p;
    } else if ((*p & 0xE0) == 0xC0) {
      if ((p[1] & 0xC0) != 0x80) return false;
      p += 2;
    } else if ((*p & 0xF0) == 0xE0) {
      if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return false;
      p += 3;
    } else if ((*p & 0xF8) == 0xF0) {
      if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80) return false;
      p += 4;
    } else {
      return false;
    }
  }
  return true;
}

// Monospace width mock: 10px per UTF-8 codepoint.
int measureCodepointsX10(const char* text, void*) {
  int count = 0;
  for (const auto* p = reinterpret_cast<const unsigned char*>(text); *p != '\0'; ++p) {
    if ((*p & 0xC0) != 0x80) {
      ++count;
    }
  }
  return count * 10;
}

void testCopyUtf8Safe() {
  char buf[16];

  // Exact fit
  copyUtf8Safe(buf, sizeof(buf), "Sta. Luzia");
  EXPECT_STREQ(buf, "Sta. Luzia");

  // Cut mid 2-byte UTF-8 character 'ã' (0xC3 0xA3) in "João" (5 bytes)
  char small4[4];
  copyUtf8Safe(small4, sizeof(small4), "João");
  EXPECT_TRUE(isValidUtf8(small4));
  EXPECT_STREQ(small4, "Jo");

  // Exact room for "Joã" (4 bytes + NUL = 5)
  char small5[5];
  copyUtf8Safe(small5, sizeof(small5), "João");
  EXPECT_TRUE(isValidUtf8(small5));
  EXPECT_STREQ(small5, "Joã");

  // Cut mid 3-byte UTF-8 character '€' (0xE2 0x82 0xAC)
  char small3[3];
  copyUtf8Safe(small3, sizeof(small3), "€10");
  EXPECT_TRUE(isValidUtf8(small3));
  EXPECT_STREQ(small3, "");

  // Null source
  copyUtf8Safe(buf, sizeof(buf), nullptr);
  EXPECT_STREQ(buf, "");
}

void testTruncateUtf8ToWidth() {
  char out[64];

  // Fits without truncation
  truncateUtf8ToWidth("Aliados", out, sizeof(out), 100, measureCodepointsX10);
  EXPECT_STREQ(out, "Aliados");

  // Portuguese accents: "Aliados - H.S.João" has 18 codepoints (180px).
  // maxWidth = 170px -> fits 14 codepoints + "..." (17 codepoints = 170px)
  truncateUtf8ToWidth("Aliados - H.S.João", out, sizeof(out), 170, measureCodepointsX10);
  EXPECT_TRUE(isValidUtf8(out));
  EXPECT_STREQ(out, "Aliados - H.S....");

  // Sweep every width from 0 to 200px across accented Portuguese text to ensure valid UTF-8
  const char* headsign = "Praça da República – São João";
  for (int w = 0; w <= 320; w += 5) {
    truncateUtf8ToWidth(headsign, out, sizeof(out), w, measureCodepointsX10);
    EXPECT_TRUE(isValidUtf8(out));
    EXPECT_TRUE(measureCodepointsX10(out, nullptr) <= w);
  }

  // Trailing spaces trimmed before ellipsis: "Boavista   Casa" (maxWidth 110 -> "Boavista...")
  truncateUtf8ToWidth("Boavista   Casa", out, sizeof(out), 110, measureCodepointsX10);
  EXPECT_STREQ(out, "Boavista...");

  // Non-positive maxWidth -> empty string
  truncateUtf8ToWidth("Boavista", out, sizeof(out), 0, measureCodepointsX10);
  EXPECT_STREQ(out, "");
  truncateUtf8ToWidth("Boavista", out, sizeof(out), -20, measureCodepointsX10);
  EXPECT_STREQ(out, "");

  // Width smaller than ellipsis ("..." = 30px) -> truncates without ellipsis
  truncateUtf8ToWidth("São João", out, sizeof(out), 20, measureCodepointsX10);
  EXPECT_TRUE(isValidUtf8(out));
  EXPECT_STREQ(out, "Sã");
}

void testFormatPortoTime() {
  char out[16];

  // Winter (WET = UTC+0)
  EXPECT_TRUE(formatPortoTime("2026-01-17T18:24:36+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "18:24");

  // Summer (WEST = UTC+1)
  EXPECT_TRUE(formatPortoTime("2026-07-15T18:24:36+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "19:24");

  // Summer midnight rollover
  EXPECT_TRUE(formatPortoTime("2026-07-15T23:30:00+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "00:30");

  // Exact spring-forward boundary (2026-03-29 01:00 UTC)
  EXPECT_TRUE(formatPortoTime("2026-03-29T00:59:59+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "00:59");
  EXPECT_TRUE(formatPortoTime("2026-03-29T01:00:00+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "02:00");

  // Exact fall-back boundary (2026-10-25 01:00 UTC)
  EXPECT_TRUE(formatPortoTime("2026-10-25T00:59:59+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "01:59");
  EXPECT_TRUE(formatPortoTime("2026-10-25T01:00:00+00:00", out, sizeof(out)));
  EXPECT_STREQ(out, "01:00");

  // 'Z' suffix and fractional seconds
  EXPECT_TRUE(formatPortoTime("2026-08-01T10:05:12.456Z", out, sizeof(out)));
  EXPECT_STREQ(out, "11:05");

  // Non-UTC input offset already in +01:00 during summer -> stays 18:24
  EXPECT_TRUE(formatPortoTime("2026-07-15T18:24:36+01:00", out, sizeof(out)));
  EXPECT_STREQ(out, "18:24");

  // Cross-year offset adjustment (2026-12-31 23:30 -02:00 == 2027-01-01 01:30 UTC -> WET 01:30)
  EXPECT_TRUE(formatPortoTime("2026-12-31T23:30:00-02:00", out, sizeof(out)));
  EXPECT_STREQ(out, "01:30");

  // Invalid / malformed inputs
  const char* invalidInputs[] = {
    nullptr,
    "",
    "null",
    "2026-01-17",
    "2026-01-17 18:24:36",
    "2026-13-01T10:00:00Z",
    "2026-02-29T10:00:00Z",
    "2026-01-17T25:00:00Z",
    "2026-01-17T18:24:36+00:00extra",
  };
  for (const char* bad : invalidInputs) {
    EXPECT_TRUE(!formatPortoTime(bad, out, sizeof(out)));
    EXPECT_STREQ(out, "");
  }
}

}  // namespace

int main() {
  testCopyUtf8Safe();
  testTruncateUtf8ToWidth();
  testFormatPortoTime();

  if (gFailures > 0) {
    std::fprintf(stderr, "%d test(s) failed.\n", gFailures);
    return 1;
  }
  std::printf("All text_utils tests passed.\n");
  return 0;
}
