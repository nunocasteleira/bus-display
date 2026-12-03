#include <cstdio>
#include <cstdint>

#include "runtime_utils.h"

namespace {

int gFailures = 0;

void expectTrue(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "FAIL [line %d]: expected true: %s\n", line, expr);
    ++gFailures;
  }
}

void expectEqInt(int actual, int expected, const char* label, int line) {
  if (actual != expected) {
    std::fprintf(stderr, "FAIL [line %d] %s: expected %d, got %d\n",
                 line, label, expected, actual);
    ++gFailures;
  }
}

void expectEqU32(uint32_t actual, uint32_t expected, const char* label, int line) {
  if (actual != expected) {
    std::fprintf(stderr, "FAIL [line %d] %s: expected %u, got %u\n",
                 line, label, expected, actual);
    ++gFailures;
  }
}

#define EXPECT_TRUE(cond) expectTrue((cond), #cond, __LINE__)
#define EXPECT_EQ(actual, expected) expectEqInt((actual), (expected), #actual, __LINE__)
#define EXPECT_EQ_U32(actual, expected) expectEqU32((actual), (expected), #actual, __LINE__)

void testRssiToWifiBars() {
  // Disconnected must always yield 0 bars, even when ESP32 returns RSSI == 0
  EXPECT_EQ(rssiToWifiBars(false, 0), 0);
  EXPECT_EQ(rssiToWifiBars(false, -40), 0);

  // Connected but non-negative RSSI (invalid/associating) -> 0 bars
  EXPECT_EQ(rssiToWifiBars(true, 0), 0);
  EXPECT_EQ(rssiToWifiBars(true, 10), 0);

  // Connected valid RSSI thresholds
  EXPECT_EQ(rssiToWifiBars(true, -45), 4);
  EXPECT_EQ(rssiToWifiBars(true, -54), 4);
  EXPECT_EQ(rssiToWifiBars(true, -55), 3);
  EXPECT_EQ(rssiToWifiBars(true, -64), 3);
  EXPECT_EQ(rssiToWifiBars(true, -65), 2);
  EXPECT_EQ(rssiToWifiBars(true, -74), 2);
  EXPECT_EQ(rssiToWifiBars(true, -75), 1);
  EXPECT_EQ(rssiToWifiBars(true, -84), 1);
  EXPECT_EQ(rssiToWifiBars(true, -85), 0);
  EXPECT_EQ(rssiToWifiBars(true, -95), 0);
}

void testIsIntervalElapsed() {
  EXPECT_TRUE(!isIntervalElapsed(1000, 500, 1000));
  EXPECT_TRUE(isIntervalElapsed(1500, 500, 1000));
  EXPECT_TRUE(isIntervalElapsed(2000, 500, 1000));

  // 32-bit millis() wrap-around (after ~49.7 days)
  uint32_t nearMax = 0xFFFFF000u;
  uint32_t wrapped = 0x00001000u;  // 0x2000 == 8192 ms later
  EXPECT_TRUE(!isIntervalElapsed(wrapped, nearMax, 10000));
  EXPECT_TRUE(isIntervalElapsed(wrapped, nearMax, 8192));
  EXPECT_TRUE(isIntervalElapsed(wrapped, nearMax, 5000));
}

void testComputeRetryIntervalMs() {
  const uint32_t base = 30000;
  const uint32_t cap = 300000;

  EXPECT_EQ_U32(computeRetryIntervalMs(base, 0, cap), 30000);
  EXPECT_EQ_U32(computeRetryIntervalMs(base, 1, cap), 30000);
  EXPECT_EQ_U32(computeRetryIntervalMs(base, 2, cap), 60000);
  EXPECT_EQ_U32(computeRetryIntervalMs(base, 3, cap), 120000);
  EXPECT_EQ_U32(computeRetryIntervalMs(base, 4, cap), 240000);
  EXPECT_EQ_U32(computeRetryIntervalMs(base, 5, cap), 300000);
  EXPECT_EQ_U32(computeRetryIntervalMs(base, 100, cap), 300000);
}

void testPageNavigation() {
  EXPECT_EQ(nextPageIndex(0, 2), 1);
  EXPECT_EQ(nextPageIndex(1, 2), 0);
  EXPECT_EQ(prevPageIndex(0, 2), 1);
  EXPECT_EQ(prevPageIndex(1, 2), 0);
  EXPECT_EQ(nextPageIndex(0, 1), 0);
  EXPECT_EQ(prevPageIndex(0, 1), 0);
}

}  // namespace

int main() {
  testRssiToWifiBars();
  testIsIntervalElapsed();
  testComputeRetryIntervalMs();
  testPageNavigation();

  if (gFailures > 0) {
    std::fprintf(stderr, "%d test(s) failed.\n", gFailures);
    return 1;
  }
  std::printf("All runtime_utils tests passed.\n");
  return 0;
}
