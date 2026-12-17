// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// A scriptable in-process model for tests, so agents and workflows run
// without a network or an API key.

#ifndef SWARMS_TESTING_FAKE_LLM_H_
#define SWARMS_TESTING_FAKE_LLM_H_

#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "swarms/llm.h"
#include "swarms/status.h"

namespace swarms {

// Registers itself as provider "fake" for its lifetime. A request for model
// "fake/<id>" is recorded and answered with "<id> output".
//
//   FakeLlm llm;
//   Agent agent({.agent_name = "A", .model_name = "fake/A"});
//   agent.Run("task");  // Returns "A output".
//
// Not copyable or movable. Thread-safe.
class FakeLlm {
 public:
  FakeLlm() {
    RegisterProvider("fake", [this](const CompletionRequest& request) {
      return Handle(request);
    });
  }
  ~FakeLlm() { UnregisterProvider("fake"); }

  FakeLlm(const FakeLlm&) = delete;
  FakeLlm& operator=(const FakeLlm&) = delete;

  // Queues a scripted response for model "fake/<id>". Each request pops the
  // next queued response; when the queue is empty, the default "<id> output"
  // response is returned.
  void EnqueueResponse(std::string id, StatusOr<CompletionResponse> response) {
    std::lock_guard<std::mutex> lock(mu_);
    scripted_responses_[std::move(id)].push_back(std::move(response));
  }

  // Requests for model "fake/<id>" fail with UNAVAILABLE.
  void FailFor(std::string id) {
    std::lock_guard<std::mutex> lock(mu_);
    failing_ids_.insert(std::move(id));
  }

  // Requests for model "fake/<id>" come back with finish reason
  // "content_filter", as when a model declines.
  void RefuseFor(std::string id) {
    std::lock_guard<std::mutex> lock(mu_);
    refusing_ids_.insert(std::move(id));
  }

  // Makes each request wait until `count` requests are in flight at once,
  // failing with DEADLINE_EXCEEDED after five seconds. Proves concurrency.
  void RequireConcurrency(int count) {
    std::lock_guard<std::mutex> lock(mu_);
    rendezvous_count_ = count;
  }

  // Every request received so far, in arrival order. Models have their
  // "fake/" prefix removed.
  std::vector<CompletionRequest> requests() const {
    std::lock_guard<std::mutex> lock(mu_);
    return requests_;
  }

  // The requests for model "fake/<id>".
  std::vector<CompletionRequest> RequestsFor(const std::string& id) const {
    std::vector<CompletionRequest> matches;
    for (CompletionRequest& request : requests()) {
      if (request.model == id) matches.push_back(std::move(request));
    }
    return matches;
  }

 private:
  StatusOr<CompletionResponse> Handle(const CompletionRequest& request) {
    std::unique_lock<std::mutex> lock(mu_);
    requests_.push_back(request);
    if (rendezvous_count_ > 0) {
      ++arrived_;
      arrived_changed_.notify_all();
      const bool everyone_arrived = arrived_changed_.wait_for(
          lock, std::chrono::seconds(5),
          [this] { return arrived_ >= rendezvous_count_; });
      if (!everyone_arrived) {
        return DeadlineExceededError("requests did not run concurrently");
      }
    }
    if (failing_ids_.contains(request.model)) {
      return UnavailableError(request.model + " is down");
    }
    if (auto it = scripted_responses_.find(request.model);
        it != scripted_responses_.end() && !it->second.empty()) {
      StatusOr<CompletionResponse> scripted = std::move(it->second.front());
      it->second.pop_front();
      if (scripted.ok()) {
        if (scripted->model.empty()) scripted->model = request.model;
        if (scripted->provider.empty()) scripted->provider = "fake";
      }
      return scripted;
    }
    CompletionResponse response;
    response.model = request.model;
    response.provider = "fake";
    response.content = request.model + " output";
    response.finish_reason =
        refusing_ids_.contains(request.model) ? "content_filter" : "stop";
    return response;
  }

  mutable std::mutex mu_;
  std::condition_variable arrived_changed_;
  std::vector<CompletionRequest> requests_;
  std::map<std::string, std::deque<StatusOr<CompletionResponse>>>
      scripted_responses_;
  std::set<std::string> failing_ids_;
  std::set<std::string> refusing_ids_;
  int rendezvous_count_ = 0;
  int arrived_ = 0;
};

}  // namespace swarms

#endif  // SWARMS_TESTING_FAKE_LLM_H_
