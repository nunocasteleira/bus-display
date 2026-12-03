#include "text_utils.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

bool isUtf8Continuation(unsigned char byte) {
  return (byte & 0xC0u) == 0x80u;
}

bool isDigit(char c) {
  return c >= '0' && c <= '9';
}

bool parseDigits(const char* s, size_t count, int& value) {
  int acc = 0;
  for (size_t i = 0; i < count; ++i) {
    if (!isDigit(s[i])) {
      return false;
    }
    acc = acc * 10 + (s[i] - '0');
  }
  value = acc;
  return true;
}

bool isLeapYear(int year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int daysInMonth(int year, int month) {
  static constexpr int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) {
    return 0;
  }
  if (month == 2 && isLeapYear(year)) {
    return 29;
  }
  return DAYS[month - 1];
}

// Howard Hinnant's civil-to-days algorithm (days since 1970-01-01).
int64_t daysFromCivil(int y, int m, int d) {
  y -= (m <= 2) ? 1 : 0;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2u) / 5u +
                       static_cast<unsigned>(d) - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

// Extracts the civil year from days since 1970-01-01.
int civilYearFromDays(int64_t z) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
  int y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
  const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
  const unsigned mp = (5u * doy + 2u) / 153u;
  const unsigned m = mp + (mp < 10u ? 3u : static_cast<unsigned>(-9));
  y += (m <= 2u) ? 1 : 0;
  return y;
}

// Day of week where 0 = Sunday .. 6 = Saturday (1970-01-01 was Thursday = 4).
int weekdayFromDays(int64_t z) {
  int64_t w = (z + 4) % 7;
  return static_cast<int>(w < 0 ? w + 7 : w);
}

int lastSundayOfMonth(int year, int month) {
  int lastDay = daysInMonth(year, month);
  int weekday = weekdayFromDays(daysFromCivil(year, month, lastDay));
  return lastDay - weekday;
}

}  // namespace

size_t prevUtf8Boundary(const char* str, size_t len) {
  if (str == nullptr || len == 0) {
    return 0;
  }
  size_t pos = len - 1;
  while (pos > 0 && isUtf8Continuation(static_cast<unsigned char>(str[pos]))) {
    --pos;
  }
  return pos;
}

size_t copyUtf8Safe(char* dst, size_t dstSize, const char* src) {
  if (dst == nullptr || dstSize == 0) {
    return 0;
  }
  if (src == nullptr) {
    dst[0] = '\0';
    return 0;
  }

  size_t srcLen = std::strlen(src);
  if (srcLen < dstSize) {
    std::memcpy(dst, src, srcLen + 1);
    return srcLen;
  }

  size_t len = dstSize - 1;
  if (isUtf8Continuation(static_cast<unsigned char>(src[len]))) {
    len = prevUtf8Boundary(src, len);
  }
  std::memcpy(dst, src, len);
  dst[len] = '\0';
  return len;
}

void truncateUtf8ToWidth(
  const char* input,
  char* out,
  size_t outSize,
  int maxWidth,
  TextWidthFn measureWidth,
  void* ctx,
  const char* ellipsis
) {
  if (out == nullptr || outSize == 0) {
    return;
  }
  out[0] = '\0';

  if (input == nullptr || input[0] == '\0' || maxWidth <= 0 || measureWidth == nullptr ||
      outSize == 1) {
    return;
  }

  size_t inputLen = std::strlen(input);
  size_t len = copyUtf8Safe(out, outSize, input);
  if (len == inputLen && measureWidth(out, ctx) <= maxWidth) {
    return;
  }

  const char* ell = (ellipsis != nullptr) ? ellipsis : "";
  size_t ellLen = std::strlen(ell);
  bool useEllipsis = (ellLen > 0 && ellLen < outSize && measureWidth(ell, ctx) <= maxWidth);

  if (useEllipsis) {
    size_t maxPrefixBytes = outSize - 1 - ellLen;
    if (len > maxPrefixBytes) {
      len = maxPrefixBytes;
      if (isUtf8Continuation(static_cast<unsigned char>(input[len]))) {
        len = prevUtf8Boundary(input, len);
      }
    }

    while (true) {
      size_t trimLen = len;
      while (trimLen > 0 && input[trimLen - 1] == ' ') {
        --trimLen;
      }
      std::memcpy(out, input, trimLen);
      std::memcpy(out + trimLen, ell, ellLen + 1);
      if (measureWidth(out, ctx) <= maxWidth) {
        return;
      }
      if (len == 0) {
        out[0] = '\0';
        return;
      }
      len = prevUtf8Boundary(input, len);
    }
  }

  // Fallback when ellipsis itself does not fit in maxWidth / outSize.
  while (len > 0) {
    std::memcpy(out, input, len);
    out[len] = '\0';
    if (measureWidth(out, ctx) <= maxWidth) {
      return;
    }
    len = prevUtf8Boundary(input, len);
  }
  out[0] = '\0';
}

bool formatPortoTime(const char* isoTimestamp, char* out, size_t outSize) {
  if (out == nullptr || outSize == 0) {
    return false;
  }
  out[0] = '\0';

  if (isoTimestamp == nullptr || outSize < 6) {
    return false;
  }

  // Minimum valid form: "YYYY-MM-DDTHH:MM" (16 chars)
  size_t len = std::strlen(isoTimestamp);
  if (len < 16) {
    return false;
  }
  if (isoTimestamp[4] != '-' || isoTimestamp[7] != '-' ||
      (isoTimestamp[10] != 'T' && isoTimestamp[10] != 't') || isoTimestamp[13] != ':') {
    return false;
  }

  int year = 0, month = 0, day = 0, hour = 0, minute = 0;
  if (!parseDigits(isoTimestamp + 0, 4, year) || !parseDigits(isoTimestamp + 5, 2, month) ||
      !parseDigits(isoTimestamp + 8, 2, day) || !parseDigits(isoTimestamp + 11, 2, hour) ||
      !parseDigits(isoTimestamp + 14, 2, minute)) {
    return false;
  }

  if (year < 1970 || year > 9999 || month < 1 || month > 12) {
    return false;
  }
  if (day < 1 || day > daysInMonth(year, month) || hour < 0 || hour > 23 || minute < 0 ||
      minute > 59) {
    return false;
  }

  size_t pos = 16;
  // Optional ":SS"
  if (pos < len && isoTimestamp[pos] == ':') {
    if (pos + 3 > len) {
      return false;
    }
    int second = 0;
    if (!parseDigits(isoTimestamp + pos + 1, 2, second) || second < 0 || second > 60) {
      return false;
    }
    pos += 3;
    // Optional fractional seconds ".sss..."
    if (pos < len && isoTimestamp[pos] == '.') {
      ++pos;
      size_t fracStart = pos;
      while (pos < len && isDigit(isoTimestamp[pos])) {
        ++pos;
      }
      if (pos == fracStart) {
        return false;
      }
    }
  }

  // Optional timezone suffix: "Z", "+HH:MM", "-HH:MM", "+HHMM", "-HHMM"
  int offsetMinutes = 0;
  if (pos < len) {
    char tz = isoTimestamp[pos];
    if (tz == 'Z' || tz == 'z') {
      ++pos;
    } else if (tz == '+' || tz == '-') {
      int sign = (tz == '+') ? 1 : -1;
      ++pos;
      int tzHour = 0, tzMin = 0;
      if (pos + 5 <= len && isoTimestamp[pos + 2] == ':') {
        if (!parseDigits(isoTimestamp + pos, 2, tzHour) ||
            !parseDigits(isoTimestamp + pos + 3, 2, tzMin)) {
          return false;
        }
        pos += 5;
      } else if (pos + 4 <= len) {
        if (!parseDigits(isoTimestamp + pos, 2, tzHour) ||
            !parseDigits(isoTimestamp + pos + 2, 2, tzMin)) {
          return false;
        }
        pos += 4;
      } else {
        return false;
      }
      if (tzHour < 0 || tzHour > 23 || tzMin < 0 || tzMin > 59) {
        return false;
      }
      offsetMinutes = sign * (tzHour * 60 + tzMin);
    } else {
      return false;
    }
  }

  if (pos != len) {
    return false;
  }

  // Convert local timestamp with its parsed offset to UTC minutes since epoch.
  int64_t utcTotalMinutes =
    daysFromCivil(year, month, day) * 1440 + hour * 60 + minute - offsetMinutes;

  int64_t utcDays = utcTotalMinutes >= 0 ? (utcTotalMinutes / 1440)
                                         : ((utcTotalMinutes - 1439) / 1440);
  int utcYear = civilYearFromDays(utcDays);

  // Europe/Lisbon DST: last Sunday of March 01:00 UTC to last Sunday of October 01:00 UTC.
  int64_t dstStartUtcMin = daysFromCivil(utcYear, 3, lastSundayOfMonth(utcYear, 3)) * 1440 + 60;
  int64_t dstEndUtcMin = daysFromCivil(utcYear, 10, lastSundayOfMonth(utcYear, 10)) * 1440 + 60;
  bool isSummerTime = (utcTotalMinutes >= dstStartUtcMin && utcTotalMinutes < dstEndUtcMin);

  int64_t portoMinutes = utcTotalMinutes + (isSummerTime ? 60 : 0);
  int64_t minOfDay = portoMinutes % 1440;
  if (minOfDay < 0) {
    minOfDay += 1440;
  }

  int localHour = static_cast<int>(minOfDay / 60);
  int localMinute = static_cast<int>(minOfDay % 60);
  std::snprintf(out, outSize, "%02d:%02d", localHour, localMinute);
  return true;
}
