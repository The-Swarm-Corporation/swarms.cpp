// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/llm.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "swarms/http.h"
#include "swarms/json.h"
#include "swarms/providers.h"
#include "swarms/status.h"
#include "swarms/wire_format.h"

namespace swarms {
namespace {

constexpr char kAnthropicVersion[] = "2026-10-21";
constexpr char kAnthropicRefusalFallbackBeta[] =
    "server-side-fallback-2026-07-01";

// Backoff between retries: 0.5s, 1s, 2s, ... capped at 8s, with jitter so
// that agents hitting a rate limit together do not retry together.
constexpr double kInitialBackoffSeconds = 0.5;
constexpr double kMaxBackoffSeconds = 8.0;
// A `retry-after` longer than this is not worth waiting for in-process.
constexpr double kMaxRetryAfterSeconds = 60.0;

// Custom providers added with RegisterProvider().
struct ProviderRegistry {
  std::mutex mu;
  std::map<std::string, CompletionHandler, std::less<>> handlers;
};

ProviderRegistry& Registry() {
  static ProviderRegistry* const kRegistry = new ProviderRegistry();
  return *kRegistry;
}

CompletionHandler FindHandler(std::string_view name) {
  ProviderRegistry& registry = Registry();
  std::lock_guard<std::mutex> lock(registry.mu);
  const auto it = registry.handlers.find(name);
  return it == registry.handlers.end() ? nullptr : it->second;
}

// Where a request goes: a built-in provider or a custom handler.
struct Route {
  std::string provider_name;
  std::string model;
  const ProviderSpec* spec = nullptr;
  CompletionHandler handler;
};

StatusOr<Route> ResolveRoute(const CompletionRequest& request) {
  const std::string& model = request.model;
  if (model.empty()) return InvalidArgumentError("model must not be empty");

  if (!request.provider.empty()) {
    if (CompletionHandler handler = FindHandler(request.provider)) {
      return Route{request.provider, model, nullptr, std::move(handler)};
    }
    const ProviderSpec* spec = FindProvider(request.provider);
    if (spec == nullptr) {
      return InvalidArgumentError("unknown provider \"" + request.provider +
                                  "\"");
    }
    return Route{std::string(spec->name), model, spec, nullptr};
  }

  const size_t slash = model.find('/');
  if (slash != std::string::npos) {
    const std::string prefix = model.substr(0, slash);
    if (CompletionHandler handler = FindHandler(prefix)) {
      return Route{prefix, model.substr(slash + 1), nullptr,
                   std::move(handler)};
    }
  }

  StatusOr<ModelRoute> builtin = ResolveModel(model);
  if (builtin.ok()) {
    return Route{std::string(builtin->provider->name), builtin->model,
                 builtin->provider, nullptr};
  }
  // An unrecognized model with an explicit endpoint is served as-is by an
  // OpenAI-compatible server.
  if (!request.api_base.empty()) {
    const ProviderSpec* spec = FindProvider("openai_like");
    return Route{std::string(spec->name), model, spec, nullptr};
  }
  return builtin.status();
}

Status WithContext(const Route& route, const Status& status) {
  return Status(status.code(), route.provider_name + "/" + route.model + ": " +
                                   status.message());
}

// The outcome of one HTTP round trip.
struct Attempt {
  StatusOr<CompletionResponse> response;
  // Seconds the server asked us to wait before retrying; negative if none.
  double retry_after_seconds = -1.0;
};

Attempt SendOnce(const CompletionRequest& request, const Route& route) {
  const ProviderSpec& spec = *route.spec;
  StatusOr<std::string> base_url = ResolveBaseUrl(spec, request.api_base);
  if (!base_url.ok()) return {base_url.status()};
  const std::string api_key = ResolveApiKey(spec, request.api_key);

  HttpRequest http;
  http.timeout_seconds = request.timeout_seconds;
  http.headers.push_back("Content-Type: application/json");
  Json body;
  if (spec.wire_format == WireFormat::kAnthropic) {
    http.url = *base_url + "/v1/messages";
    if (!api_key.empty()) {
      http.headers.push_back("x-api-key: " + api_key);
    } else if (const char* token = std::getenv("ANTHROPIC_AUTH_TOKEN")) {
      http.headers.push_back(std::string("Authorization: Bearer ") + token);
    } else {
      return {UnauthenticatedError(
          "no API key: set ANTHROPIC_API_KEY or ANTHROPIC_AUTH_TOKEN")};
    }
    http.headers.push_back(std::string("anthropic-version: ") +
                           kAnthropicVersion);
    if (UsesAnthropicRefusalFallback(route.model)) {
      http.headers.push_back(std::string("anthropic-beta: ") +
                             kAnthropicRefusalFallbackBeta);
    }
    body = BuildAnthropicRequestBody(request, route.model);
  } else {
    http.url = *base_url + "/chat/completions";
    if (!api_key.empty()) {
      http.headers.push_back("Authorization: Bearer " + api_key);
    } else if (!spec.key_envs[0].empty()) {
      return {UnauthenticatedError("no API key: set " +
                                   std::string(spec.key_envs[0]))};
    }
    body = BuildOpenAiRequestBody(request, spec.name, route.model);
  }
  for (const std::string& header : request.extra_headers) {
    http.headers.push_back(header);
  }
  http.body = body.Dump();

  StatusOr<HttpResponse> reply = HttpPost(http);
  if (!reply.ok()) return {reply.status()};
  if (reply->status_code < 200 || reply->status_code >= 300) {
    Attempt attempt{StatusFromHttpError(reply->status_code, reply->body)};
    // `retry-after` may also be an HTTP date; only the seconds form is used.
    if (const auto it = reply->headers.find("retry-after");
        it != reply->headers.end()) {
      const std::string& value = it->second;
      int seconds = 0;
      const auto [end, error] =
          std::from_chars(value.data(), value.data() + value.size(), seconds);
      if (error == std::errc() && end == value.data() + value.size()) {
        attempt.retry_after_seconds = seconds;
      }
    }
    return attempt;
  }

  StatusOr<Json> json = Json::Parse(reply->body);
  if (!json.ok()) {
    return {
        UnknownError("malformed response body: " + json.status().message())};
  }
  StatusOr<CompletionResponse> response =
      spec.wire_format == WireFormat::kAnthropic
          ? ParseAnthropicResponseBody(*json)
          : ParseOpenAiResponseBody(*json);
  if (response.ok()) response->provider = route.provider_name;
  return {std::move(response)};
}

double BackoffSeconds(int retry, double retry_after_seconds) {
  if (retry_after_seconds >= 0.0) {
    return std::min(retry_after_seconds, kMaxRetryAfterSeconds);
  }
  thread_local std::minstd_rand random = [] {
    std::random_device seed;
    return std::minstd_rand(seed());
  }();
  std::uniform_real_distribution<double> jitter(0.5, 1.0);
  const double backoff = kInitialBackoffSeconds * (1 << std::min(retry, 4));
  return std::min(backoff, kMaxBackoffSeconds) * jitter(random);
}

CompletionResponse MockResponse(const CompletionRequest& request,
                                const StatusOr<Route>& route) {
  CompletionResponse response;
  response.id = "mock";
  response.model = route.ok() ? route->model : request.model;
  response.provider = route.ok() ? route->provider_name : "mock";
  response.content = *request.mock_response;
  response.finish_reason = "stop";
  return response;
}

}  // namespace

StatusOr<CompletionResponse> Completion(const CompletionRequest& request) {
  StatusOr<Route> route = ResolveRoute(request);
  if (request.mock_response.has_value()) return MockResponse(request, route);
  if (!route.ok()) return route.status();
  if (request.messages.empty()) {
    return WithContext(*route, InvalidArgumentError("messages is empty"));
  }

  if (route->handler) {
    CompletionRequest forwarded = request;
    forwarded.model = route->model;
    return route->handler(forwarded);
  }

  const int max_attempts = 1 + std::max(request.num_retries, 0);
  for (int attempt = 1;; ++attempt) {
    const auto start = std::chrono::steady_clock::now();
    Attempt result = SendOnce(request, *route);
    if (request.verbose) {
      const std::chrono::duration<double> elapsed =
          std::chrono::steady_clock::now() - start;
      const std::string outcome(
          StatusCodeToString(result.response.status().code()));
      std::fprintf(stderr, "[swarms] %s/%s attempt %d: %s in %.2fs\n",
                   route->provider_name.c_str(), route->model.c_str(), attempt,
                   outcome.c_str(), elapsed.count());
    }
    if (result.response.ok()) return std::move(result.response);
    const Status& status = result.response.status();
    if (attempt >= max_attempts || !IsRetryableError(status)) {
      return WithContext(*route, status);
    }
    std::this_thread::sleep_for(std::chrono::duration<double>(
        BackoffSeconds(attempt - 1, result.retry_after_seconds)));
  }
}

void RegisterProvider(std::string_view name, CompletionHandler handler) {
  ProviderRegistry& registry = Registry();
  std::lock_guard<std::mutex> lock(registry.mu);
  registry.handlers.insert_or_assign(std::string(name), std::move(handler));
}

void UnregisterProvider(std::string_view name) {
  ProviderRegistry& registry = Registry();
  std::lock_guard<std::mutex> lock(registry.mu);
  if (const auto it = registry.handlers.find(name);
      it != registry.handlers.end()) {
    registry.handlers.erase(it);
  }
}

}  // namespace swarms
