// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/http.h"

#include <curl/curl.h>

#include <cctype>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "swarms/status.h"

namespace swarms {
namespace {

constexpr char kUserAgent[] = "swarms.cpp/0.1";

struct CurlEasyDeleter {
  void operator()(CURL* handle) const { curl_easy_cleanup(handle); }
};
struct CurlSlistDeleter {
  void operator()(curl_slist* list) const { curl_slist_free_all(list); }
};

// libcurl must be initialized once, before any thread uses it.
bool EnsureCurlInitialized() {
  static const bool kInitialized =
      curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
  return kInitialized;
}

std::string_view Trim(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text[0]))) {
    text.remove_prefix(1);
  }
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.back()))) {
    text.remove_suffix(1);
  }
  return text;
}

size_t AppendBody(char* data, size_t size, size_t count, void* user_data) {
  static_cast<std::string*>(user_data)->append(data, size * count);
  return size * count;
}

size_t AppendHeader(char* data, size_t size, size_t count, void* user_data) {
  auto* headers = static_cast<std::map<std::string, std::string>*>(user_data);
  const std::string_view line(data, size * count);
  const size_t colon = line.find(':');
  if (colon != std::string_view::npos) {
    std::string name(Trim(line.substr(0, colon)));
    for (char& c : name) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    (*headers)[name] = std::string(Trim(line.substr(colon + 1)));
  }
  return size * count;
}

}  // namespace

StatusOr<HttpResponse> HttpPost(const HttpRequest& request) {
  if (!EnsureCurlInitialized()) {
    return InternalError("curl_global_init failed");
  }
  std::unique_ptr<CURL, CurlEasyDeleter> curl(curl_easy_init());
  if (curl == nullptr) return InternalError("curl_easy_init failed");

  std::unique_ptr<curl_slist, CurlSlistDeleter> headers;
  for (const std::string& header : request.headers) {
    curl_slist* appended = curl_slist_append(headers.get(), header.c_str());
    if (appended == nullptr) return InternalError("curl_slist_append failed");
    headers.release();  // Now owned by `appended`.
    headers.reset(appended);
  }

  HttpResponse response;
  CURL* handle = curl.get();
  curl_easy_setopt(handle, CURLOPT_URL, request.url.c_str());
  curl_easy_setopt(handle, CURLOPT_POST, 1L);
  curl_easy_setopt(handle, CURLOPT_POSTFIELDS, request.body.data());
  curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE_LARGE,
                   static_cast<curl_off_t>(request.body.size()));
  curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers.get());
  curl_easy_setopt(handle, CURLOPT_USERAGENT, kUserAgent);
  curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");
  const long timeout_ms =  // NOLINT(runtime/int): libcurl's type.
      static_cast<long>(request.timeout_seconds * 1000);  // NOLINT
  curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, timeout_ms);
  // Signals are not thread-safe; disable them for multi-threaded use.
  curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, AppendBody);
  curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response.body);
  curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, AppendHeader);
  curl_easy_setopt(handle, CURLOPT_HEADERDATA, &response.headers);

  const CURLcode result = curl_easy_perform(handle);
  if (result == CURLE_OPERATION_TIMEDOUT) {
    return DeadlineExceededError("request to " + request.url + " timed out");
  }
  if (result != CURLE_OK) {
    return UnavailableError("request to " + request.url +
                            " failed: " + curl_easy_strerror(result));
  }
  long status_code = 0;  // NOLINT(runtime/int): libcurl's type.
  curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status_code);
  response.status_code = static_cast<int>(status_code);
  return response;
}

}  // namespace swarms
