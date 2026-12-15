// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// A minimal, thread-safe HTTP client built on libcurl. Internal to the model
// router; most users never call it directly.

#ifndef SWARMS_HTTP_H_
#define SWARMS_HTTP_H_

#include <map>
#include <string>
#include <vector>

#include "swarms/status.h"

namespace swarms {

struct HttpRequest {
  std::string url;
  // Header lines, each formatted as "Name: value".
  std::vector<std::string> headers;
  std::string body;
  double timeout_seconds = 600.0;
};

struct HttpResponse {
  int status_code = 0;
  std::string body;
  // Response headers keyed by lowercase name.
  std::map<std::string, std::string> headers;
};

// Sends `request` as an HTTP POST. Any HTTP status, including 4xx and 5xx,
// counts as success here; the caller interprets it. Returns
// DEADLINE_EXCEEDED on timeout and UNAVAILABLE when the server cannot be
// reached. Safe to call from many threads at once.
StatusOr<HttpResponse> HttpPost(const HttpRequest& request);

}  // namespace swarms

#endif  // SWARMS_HTTP_H_
