#ifndef FETCH_COORDINATOR_H
#define FETCH_COORDINATOR_H

#include <cstdint>

namespace fetch {

enum class RequestReason : uint8_t {
  ManualPage,
  AutoCycle,
  PeriodicRefresh,
  ForceRefresh,
  WifiReconnect
};

enum class JobOutcome : uint8_t {
  NotNeeded,
  Updated,
  Failed,
  SkippedOffline,
  AbortedForPark
};

struct FetchRequest {
  int pageIndex = 0;
  bool forceFetch = false;
  bool forceFullRefresh = false;
  bool switchPageOnComplete = false;
  RequestReason reason = RequestReason::PeriodicRefresh;
};

struct FetchCompletion {
  bool hasCompletion = false;
  int lastPageIndex = -1;
  uint32_t completedPageMask = 0;
  uint32_t updatedPageMask = 0;
  bool anyUpdated = false;
  bool anyFailed = false;
  bool forceFullRefresh = false;
  bool switchPageOnComplete = false;
  int switchTargetPage = -1;
  bool wifiAttempted = false;
  bool wifiConnected = false;
  int wifiRssi = 0;
  uint32_t lastElapsedMs = 0;
  uint32_t lastCompletedMs = 0;
};

inline uint32_t pageBit(int pageIndex) {
  if (pageIndex < 0 || pageIndex >= 32) {
    return 0;
  }
  return static_cast<uint32_t>(1u) << pageIndex;
}

// Pure, host-testable coordination state machine shared between Core 1 (UI /
// touch / power policy) and Core 0 (FreeRTOS HTTPS fetch worker).
// On ESP32, all calls are guarded by a single FreeRTOS mutex held for only a
// few microseconds; no network or display I/O ever runs under the lock.
class FetchCoordinator {
 public:
  // Submits a fetch request from Core 1.
  // Returns true if the worker should be woken (new or updated pending work),
  // false if suppressed (parked or already covered by the active in-flight job).
  bool submit(const FetchRequest& req) {
    if (parkRequested_) {
      return false;
    }

    // If no pending job is queued and the active in-flight job already covers
    // this exact page with equal-or-stronger flags, avoid a redundant fetch.
    if (inFlight_ && !hasPending_ && activeJob_.pageIndex == req.pageIndex) {
      bool activeCoversFetch = activeJob_.forceFetch || !req.forceFetch;
      if (activeCoversFetch) {
        if (req.forceFullRefresh) {
          activeJob_.forceFullRefresh = true;
        }
        if (req.switchPageOnComplete) {
          activeJob_.switchPageOnComplete = true;
        }
        return false;
      }
    }

    if (hasPending_ && pendingJob_.pageIndex == req.pageIndex) {
      pendingJob_.forceFetch = pendingJob_.forceFetch || req.forceFetch;
      pendingJob_.forceFullRefresh = pendingJob_.forceFullRefresh || req.forceFullRefresh;
      pendingJob_.switchPageOnComplete =
          pendingJob_.switchPageOnComplete || req.switchPageOnComplete;
      pendingJob_.reason = req.reason;
      return true;
    }

    pendingJob_ = req;
    hasPending_ = true;
    return true;
  }

  // Cancels any pending or in-flight auto-cycle page switch so a stale
  // background auto-cycle cannot yank the screen away after manual user input.
  void cancelAutoCycleSwitch() {
    if (inFlight_) {
      activeJob_.switchPageOnComplete = false;
    }
    if (hasPending_) {
      if (pendingJob_.reason == RequestReason::AutoCycle) {
        hasPending_ = false;
      } else {
        pendingJob_.switchPageOnComplete = false;
      }
    }
    completion_.switchPageOnComplete = false;
    completion_.switchTargetPage = -1;
  }

  // Called by Core 0 worker to claim the next queued job.
  bool claimNextJob(FetchRequest& outJob) {
    if (parkRequested_ || inFlight_ || !hasPending_) {
      return false;
    }
    activeJob_ = pendingJob_;
    hasPending_ = false;
    inFlight_ = true;
    outJob = activeJob_;
    return true;
  }

  // Called by Core 0 worker after completing the active job.
  // Reads the latest flags from activeJob_ (which Core 1 may have updated via
  // cancelAutoCycleSwitch() or forceFullRefresh promotion while in flight).
  void recordJobFinished(
      JobOutcome outcome,
      bool wifiAttempted,
      bool wifiConnected,
      int wifiRssi,
      uint32_t elapsedMs,
      uint32_t nowMs) {
    if (!inFlight_) {
      return;
    }

    FetchRequest finished = activeJob_;
    inFlight_ = false;

    if (outcome == JobOutcome::AbortedForPark) {
      return;
    }

    uint32_t bit = pageBit(finished.pageIndex);
    completion_.hasCompletion = true;
    completion_.lastPageIndex = finished.pageIndex;
    completion_.completedPageMask |= bit;
    if (outcome == JobOutcome::Updated) {
      completion_.updatedPageMask |= bit;
      completion_.anyUpdated = true;
      consecutiveFailures_ = 0;
    } else if (outcome == JobOutcome::Failed) {
      completion_.anyFailed = true;
      consecutiveFailures_++;
    }
    if (finished.forceFullRefresh) {
      completion_.forceFullRefresh = true;
    }
    if (finished.switchPageOnComplete) {
      completion_.switchPageOnComplete = true;
      completion_.switchTargetPage = finished.pageIndex;
    }
    if (wifiAttempted) {
      completion_.wifiAttempted = true;
      completion_.wifiConnected = wifiConnected;
      if (wifiConnected) {
        completion_.wifiRssi = wifiRssi;
      }
    }
    completion_.lastElapsedMs = elapsedMs;
    completion_.lastCompletedMs = nowMs;
  }

  // Called by Core 1 to atomically drain accumulated completion events.
  bool consumeCompletion(FetchCompletion& out) {
    if (!completion_.hasCompletion) {
      return false;
    }
    out = completion_;
    completion_ = FetchCompletion{};
    return true;
  }

  // Parking controls for Light Sleep, overnight standby, and low-battery cutoff.
  void requestPark() {
    parkRequested_ = true;
    hasPending_ = false;
  }

  void releasePark() {
    parkRequested_ = false;
  }

  bool isParkRequested() const { return parkRequested_; }
  bool isInFlight() const { return inFlight_; }
  bool hasPending() const { return hasPending_; }
  bool hasCompletion() const { return completion_.hasCompletion; }
  bool isBusy() const { return inFlight_ || hasPending_; }
  bool hasActivityOrCompletion() const { return inFlight_ || hasPending_ || completion_.hasCompletion; }

  unsigned int consecutiveFailures() const { return consecutiveFailures_; }
  void resetConsecutiveFailures() { consecutiveFailures_ = 0; }

 private:
  bool inFlight_ = false;
  bool hasPending_ = false;
  bool parkRequested_ = false;
  FetchRequest activeJob_{};
  FetchRequest pendingJob_{};
  FetchCompletion completion_{};
  unsigned int consecutiveFailures_ = 0;
};

}  // namespace fetch

#endif  // FETCH_COORDINATOR_H
