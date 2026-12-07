#pragma once
namespace concurrency {
struct Lock {};
struct LockGuard { explicit LockGuard(Lock *) {} };
}
