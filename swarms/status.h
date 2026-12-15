// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// Error handling without exceptions, following the Google C++ Style Guide.
//
// Every fallible operation in swarms.cpp returns a `Status` or a
// `StatusOr<T>`. The API mirrors a small subset of absl::Status so that the
// code reads the same way it would inside a Google codebase:
//
//   swarms::StatusOr<std::string> reply = agent.Run("Plan a launch.");
//   if (!reply.ok()) {
//     std::cerr << reply.status() << "\n";
//     return 1;
//   }
//   std::cout << *reply << "\n";

#ifndef SWARMS_STATUS_H_
#define SWARMS_STATUS_H_

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace swarms {

// Canonical error codes, numbered like google.rpc.Code and absl::StatusCode.
enum class StatusCode {
  kOk = 0,
  kCancelled = 1,
  kUnknown = 2,
  kInvalidArgument = 3,
  kDeadlineExceeded = 4,
  kNotFound = 5,
  kAlreadyExists = 6,
  kPermissionDenied = 7,
  kResourceExhausted = 8,
  kFailedPrecondition = 9,
  kAborted = 10,
  kOutOfRange = 11,
  kUnimplemented = 12,
  kInternal = 13,
  kUnavailable = 14,
  kDataLoss = 15,
  kUnauthenticated = 16,
};

// Returns the name of `code`, such as "INVALID_ARGUMENT".
std::string_view StatusCodeToString(StatusCode code);

// The result of an operation: either OK, or an error code with a message.
// Copyable and movable.
class Status {
 public:
  // Creates an OK status.
  Status() = default;
  Status(StatusCode code, std::string message);

  Status(const Status&) = default;
  Status& operator=(const Status&) = default;
  Status(Status&&) = default;
  Status& operator=(Status&&) = default;

  bool ok() const { return code_ == StatusCode::kOk; }
  StatusCode code() const { return code_; }
  const std::string& message() const { return message_; }

  // Returns "OK" or "<CODE>: <message>".
  std::string ToString() const;

  friend bool operator==(const Status& a, const Status& b) {
    return a.code_ == b.code_ && a.message_ == b.message_;
  }

 private:
  StatusCode code_ = StatusCode::kOk;
  std::string message_;
};

std::ostream& operator<<(std::ostream& os, const Status& status);

// Convenience constructors, named after their absl counterparts.
inline Status OkStatus() { return Status(); }
Status InvalidArgumentError(std::string message);
Status NotFoundError(std::string message);
Status PermissionDeniedError(std::string message);
Status UnauthenticatedError(std::string message);
Status ResourceExhaustedError(std::string message);
Status FailedPreconditionError(std::string message);
Status DeadlineExceededError(std::string message);
Status UnavailableError(std::string message);
Status InternalError(std::string message);
Status UnknownError(std::string message);

// Holds either a value of type `T` or a non-OK `Status` explaining why the
// value is absent. Accessing the value of a non-OK `StatusOr` aborts the
// program, so always check `ok()` first.
//
// Like absl::StatusOr, `StatusOr<T>` converts implicitly from both `T` and
// `Status`, so a function can `return value;` or `return status;`. The two
// are interchangeable representations of one result, which is the case the
// style guide allows for implicit conversion.
template <typename T>
class StatusOr {
 public:
  // Holds an error. Constructing from an OK status is a programming error
  // and yields an INTERNAL status instead.
  StatusOr(Status status)  // NOLINT(runtime/explicit)
      : status_(std::move(status)) {
    if (status_.ok()) {
      status_ = Status(StatusCode::kInternal,
                       "StatusOr constructed from an OK status");
    }
  }

  // Holds a value.
  StatusOr(const T& value) : value_(value) {}  // NOLINT(runtime/explicit)
  StatusOr(T&& value)                          // NOLINT(runtime/explicit)
      : value_(std::move(value)) {}

  StatusOr(const StatusOr&) = default;
  StatusOr& operator=(const StatusOr&) = default;
  StatusOr(StatusOr&&) = default;
  StatusOr& operator=(StatusOr&&) = default;

  bool ok() const { return status_.ok(); }
  const Status& status() const { return status_; }

  const T& value() const& {
    CheckOk();
    return *value_;
  }
  T& value() & {
    CheckOk();
    return *value_;
  }
  T&& value() && {
    CheckOk();
    return std::move(*value_);
  }

  const T& operator*() const& { return value(); }
  T& operator*() & { return value(); }
  T&& operator*() && { return std::move(*this).value(); }
  const T* operator->() const { return &value(); }
  T* operator->() { return &value(); }

 private:
  void CheckOk() const {
    if (!status_.ok()) {
      std::fprintf(stderr, "StatusOr::value() called on an error: %s\n",
                   status_.ToString().c_str());
      std::abort();
    }
  }

  Status status_;
  std::optional<T> value_;
};

}  // namespace swarms

#endif  // SWARMS_STATUS_H_
