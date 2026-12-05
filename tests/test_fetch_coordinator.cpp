#include <cassert>
#include <cstdint>
#include <iostream>

#include "fetch_coordinator.h"

namespace {

void testBasicSubmitClaimComplete() {
  using namespace fetch;

  FetchCoordinator coord;
  assert(!coord.isBusy());
  assert(!coord.isInFlight());
  assert(!coord.hasPending());

  FetchRequest req = {1, false, false, false, RequestReason::ManualPage};
  assert(coord.submit(req));
  assert(coord.isBusy());
  assert(coord.hasPending());
  assert(!coord.isInFlight());

  FetchRequest job{};
  assert(coord.claimNextJob(job));
  assert(job.pageIndex == 1);
  assert(!job.forceFetch);
  assert(coord.isBusy());
  assert(coord.isInFlight());
  assert(!coord.hasPending());

  // Cannot claim while already in flight.
  FetchRequest second{};
  assert(!coord.claimNextJob(second));

  coord.recordJobFinished(JobOutcome::Updated, true, true, -62, 850, 5000);
  assert(!coord.isBusy());
  assert(coord.hasCompletion());
  assert(coord.hasActivityOrCompletion());
  assert(coord.consecutiveFailures() == 0);

  FetchCompletion done{};
  assert(coord.consumeCompletion(done));
  assert(!coord.hasCompletion());
  assert(!coord.hasActivityOrCompletion());
  assert(done.hasCompletion);
  assert(done.lastPageIndex == 1);
  assert(done.completedPageMask == pageBit(1));
  assert(done.updatedPageMask == pageBit(1));
  assert(done.anyUpdated);
  assert(!done.anyFailed);
  assert(!done.forceFullRefresh);
  assert(!done.switchPageOnComplete);
  assert(done.wifiAttempted);
  assert(done.wifiConnected);
  assert(done.wifiRssi == -62);
  assert(done.lastElapsedMs == 850);
  assert(done.lastCompletedMs == 5000);

  // Consuming again returns false.
  assert(!coord.consumeCompletion(done));
}

void testDuplicateSuppressionAndFlagPromotion() {
  using namespace fetch;

  FetchCoordinator coord;
  assert(coord.submit({0, false, false, false, RequestReason::PeriodicRefresh}));
  FetchRequest job{};
  assert(coord.claimNextJob(job));

  // Another non-forced request for the same page while in flight is suppressed.
  assert(!coord.submit({0, false, false, false, RequestReason::ManualPage}));
  assert(!coord.hasPending());

  // Promoting forceFullRefresh on the same in-flight page carries through when it finishes.
  assert(!coord.submit({0, false, true, false, RequestReason::ManualPage}));
  assert(!coord.hasPending());

  // A forced fetch IS stronger than a non-forced in-flight fetch, so it queues.
  assert(coord.submit({0, true, true, false, RequestReason::ForceRefresh}));
  assert(coord.hasPending());

  // Submitting another non-forced request for the same pending page preserves forceFetch/fullRefresh.
  assert(coord.submit({0, false, false, false, RequestReason::PeriodicRefresh}));
  coord.recordJobFinished(JobOutcome::Updated, true, true, -55, 600, 1000);

  FetchRequest next{};
  assert(coord.claimNextJob(next));
  assert(next.pageIndex == 0);
  assert(next.forceFetch);
  assert(next.forceFullRefresh);

  // While a forced fetch is in flight, a non-forced request for the same page is suppressed.
  assert(!coord.submit({0, false, false, false, RequestReason::PeriodicRefresh}));
  assert(!coord.hasPending());

  coord.recordJobFinished(JobOutcome::Updated, true, true, -55, 700, 1700);
  FetchCompletion done{};
  assert(coord.consumeCompletion(done));
  assert(done.forceFullRefresh);
  assert(done.anyUpdated);
  assert(done.lastCompletedMs == 1700);
}

void testPageSwitchSupersedesPendingAndCancelsAutoCycle() {
  using namespace fetch;

  FetchCoordinator coord;
  // Auto-cycle starts fetching page 1 with switchPageOnComplete=true.
  assert(coord.submit({1, false, false, true, RequestReason::AutoCycle}));
  FetchRequest job{};
  assert(coord.claimNextJob(job));
  assert(job.switchPageOnComplete);

  // User taps manually while auto-cycle fetch is in flight: cancel auto-cycle switch and request page 2.
  coord.cancelAutoCycleSwitch();
  assert(coord.submit({2, false, false, false, RequestReason::ManualPage}));
  // User rapidly taps again to page 0 before page 1 finishes: pending replaces page 2 with page 0.
  assert(coord.submit({0, false, false, false, RequestReason::ManualPage}));

  // Page 1 finishes — cache was updated, but switchPageOnComplete MUST be false!
  coord.recordJobFinished(JobOutcome::Updated, true, true, -60, 900, 2000);

  FetchCompletion done1{};
  assert(coord.consumeCompletion(done1));
  assert(done1.updatedPageMask == pageBit(1));
  assert(!done1.switchPageOnComplete);
  assert(done1.switchTargetPage == -1);

  // Next claimed job is page 0 (page 2 was superseded).
  FetchRequest next{};
  assert(coord.claimNextJob(next));
  assert(next.pageIndex == 0);
  assert(!next.switchPageOnComplete);
}

void testCancelPendingAutoCycleDropsIt() {
  using namespace fetch;

  FetchCoordinator coord;
  assert(coord.submit({1, false, false, true, RequestReason::AutoCycle}));
  assert(coord.hasPending());

  coord.cancelAutoCycleSwitch();
  assert(!coord.hasPending());
  assert(!coord.isBusy());
}

void testFailureTrackingAndMultipleCompletionsAccumulate() {
  using namespace fetch;

  FetchCoordinator coord;
  assert(coord.submit({0, false, false, false, RequestReason::PeriodicRefresh}));
  FetchRequest job{};
  assert(coord.claimNextJob(job));
  coord.recordJobFinished(JobOutcome::Failed, true, true, -70, 2000, 3000);
  assert(coord.consecutiveFailures() == 1);

  assert(coord.submit({1, false, false, true, RequestReason::AutoCycle}));
  assert(coord.claimNextJob(job));
  coord.recordJobFinished(JobOutcome::Updated, true, true, -65, 500, 3500);
  assert(coord.consecutiveFailures() == 0);

  // Both page 0 (failed) and page 1 (updated) are preserved before Core 1 drains.
  FetchCompletion done{};
  assert(coord.consumeCompletion(done));
  assert(done.completedPageMask == (pageBit(0) | pageBit(1)));
  assert(done.updatedPageMask == pageBit(1));
  assert(done.anyUpdated);
  assert(done.anyFailed);
  assert(done.switchPageOnComplete);
  assert(done.switchTargetPage == 1);
  assert(done.lastPageIndex == 1);
}

void testParkAndReleaseForSleep() {
  using namespace fetch;

  FetchCoordinator coord;
  assert(coord.submit({0, false, false, false, RequestReason::PeriodicRefresh}));
  FetchRequest job{};
  assert(coord.claimNextJob(job));
  assert(coord.submit({1, false, false, false, RequestReason::ManualPage}));
  assert(coord.hasPending());

  // Requesting park drops pending work and blocks new submissions.
  coord.requestPark();
  assert(coord.isParkRequested());
  assert(!coord.hasPending());
  assert(coord.isInFlight());
  assert(coord.isBusy());
  assert(!coord.submit({2, false, false, false, RequestReason::ManualPage}));

  // Aborting in-flight job for park leaves coordinator clean and idle with no bogus failure.
  coord.recordJobFinished(JobOutcome::AbortedForPark, false, false, 0, 100, 4000);
  assert(!coord.isBusy());
  assert(coord.consecutiveFailures() == 0);
  FetchCompletion done{};
  assert(!coord.consumeCompletion(done));

  // Releasing park allows submissions again.
  coord.releasePark();
  assert(!coord.isParkRequested());
  assert(coord.submit({0, false, false, false, RequestReason::ManualPage}));
  assert(coord.claimNextJob(job));
  assert(job.pageIndex == 0);
}

}  // namespace

int main() {
  testBasicSubmitClaimComplete();
  testDuplicateSuppressionAndFlagPromotion();
  testPageSwitchSupersedesPendingAndCancelsAutoCycle();
  testCancelPendingAutoCycleDropsIt();
  testFailureTrackingAndMultipleCompletionsAccumulate();
  testParkAndReleaseForSleep();
  std::cout << "test_fetch_coordinator: all assertions passed\n";
  return 0;
}
