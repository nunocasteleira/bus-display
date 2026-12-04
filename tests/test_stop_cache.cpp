#include <cstdio>
#include <cstdint>
#include <cstring>

#include "stop_cache.h"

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

void testInitialEmptySlotIsStale() {
  StopSlot slot = {};
  EXPECT_TRUE(isStopStale(slot, 0, 30000));
  EXPECT_TRUE(isStopStale(slot, 1000, 30000));

  PageData page = {};
  EXPECT_TRUE(!pageHasCachedData(page));
  EXPECT_TRUE(isPageStale(page, 1000, 30000));
}

void testFreshAndStaleTransitions() {
  StopSlot slot = {};
  std::strcpy(slot.schedule.stopName, "PARQUE DA PRELADA");
  recordStopSuccess(slot, 10000);

  EXPECT_TRUE(slot.hasData);
  EXPECT_TRUE(!slot.lastFetchFailed);
  EXPECT_TRUE(!isStopStale(slot, 10000, 30000));
  EXPECT_TRUE(!isStopStale(slot, 39999, 30000));
  EXPECT_TRUE(isStopStale(slot, 40000, 30000));
  EXPECT_TRUE(isStopStale(slot, 55000, 30000));
}

void testFailurePreservesCachedSchedule() {
  StopSlot slot = {};
  std::strcpy(slot.schedule.stopName, "PARQUE DA PRELADA");
  recordStopSuccess(slot, 5000);

  recordStopFailure(slot);
  EXPECT_TRUE(slot.hasData);
  EXPECT_TRUE(slot.lastFetchFailed);
  EXPECT_STREQ(slot.schedule.stopName, "PARQUE DA PRELADA");
  EXPECT_TRUE(!isStopStale(slot, 20000, 30000));
  EXPECT_TRUE(isStopStale(slot, 35000, 30000));
}

void testIndependentLeftAndRightPageStaleness() {
  PageData page = {};
  recordStopSuccess(page.left, 10000);
  EXPECT_TRUE(pageHasCachedData(page));
  // Right stop still has no data -> page is stale
  EXPECT_TRUE(isPageStale(page, 15000, 30000));

  recordStopSuccess(page.right, 15000);
  EXPECT_TRUE(!isPageStale(page, 39999, 30000));
  // Left expires at 40000 while right is still fresh until 45000
  EXPECT_TRUE(isStopStale(page.left, 40000, 30000));
  EXPECT_TRUE(!isStopStale(page.right, 40000, 30000));
  EXPECT_TRUE(isPageStale(page, 40000, 30000));
}

void testMillisWrapAroundStaleness() {
  StopSlot slot = {};
  recordStopSuccess(slot, 0xFFFFE000u);  // ~8.192s before wrap
  EXPECT_TRUE(!isStopStale(slot, 0x00002000u, 30000));  // 16.384s elapsed
  EXPECT_TRUE(isStopStale(slot, 0x00006000u, 30000));   // 32.768s elapsed
}

}  // namespace

int main() {
  testInitialEmptySlotIsStale();
  testFreshAndStaleTransitions();
  testFailurePreservesCachedSchedule();
  testIndependentLeftAndRightPageStaleness();
  testMillisWrapAroundStaleness();

  if (gFailures > 0) {
    std::fprintf(stderr, "%d test(s) failed.\n", gFailures);
    return 1;
  }
  std::printf("All stop_cache tests passed.\n");
  return 0;
}
