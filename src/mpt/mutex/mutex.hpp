/* SPDX-License-Identifier: BSL-1.0 OR BSD-3-Clause */

#ifndef MPT_MUTEX_MUTEX_HPP
#define MPT_MUTEX_MUTEX_HPP



#include "mpt/base/detect.hpp"
#include "mpt/base/namespace.hpp"


#if !MPT_PLATFORM_MULTITHREADED
#define MPT_MUTEX_NONE 1
#elif defined(MPT_LIBCXX_QUIRK_NO_STD_THREAD)
#define MPT_MUTEX_WIN32 1
#else
#define MPT_MUTEX_STD 1
#endif

#ifndef MPT_MUTEX_STD
#define MPT_MUTEX_STD 0
#endif
#ifndef MPT_MUTEX_WIN32
#define MPT_MUTEX_WIN32 0
#endif
#ifndef MPT_MUTEX_NONE
#define MPT_MUTEX_NONE 0
#endif

#if MPT_MUTEX_STD
#include <mutex>
#ifdef MPT_LIBCXX_QUIRK_COMPLEX_STD_MUTEX
#include <shared_mutex>
#include <type_traits>
#endif
#elif MPT_MUTEX_WIN32
#include <windows.h>
#endif // MPT_MUTEX



namespace mpt {
inline namespace MPT_INLINE_NS {



#if MPT_MUTEX_STD

#ifdef MPT_LIBCXX_QUIRK_COMPLEX_STD_MUTEX
using mutex = std::conditional<sizeof(std::shared_mutex) < sizeof(std::mutex), std::shared_mutex, std::mutex>::type;
#else
using mutex = std::mutex;
#endif
using recursive_mutex = std::recursive_mutex;

#elif MPT_MUTEX_WIN32

#if MPT_WINNT_AT_LEAST(MPT_WIN_VISTA)

// compatible with c++11 std::mutex, can eventually be replaced without touching any usage site
class mutex {
private:
	SRWLOCK impl = SRWLOCK_INIT;

public:
	mutex() = default;
	~mutex() = default;
	void lock() {
		AcquireSRWLockExclusive(&impl);
	}
	bool try_lock() {
		return TryAcquireSRWLockExclusive(&impl) ? true : false;
	}
	void unlock() {
		ReleaseSRWLockExclusive(&impl);
	}
};

#else // !_WIN32_WINNT_VISTA

// compatible with c++11 std::mutex, can eventually be replaced without touching any usage site
class mutex {
private:
	CRITICAL_SECTION impl;

public:
	mutex() {
		InitializeCriticalSection(&impl);
	}
	~mutex() {
		DeleteCriticalSection(&impl);
	}
	void lock() {
		EnterCriticalSection(&impl);
	}
	bool try_lock() {
		return TryEnterCriticalSection(&impl) ? true : false;
	}
	void unlock() {
		LeaveCriticalSection(&impl);
	}
};

#endif // _WIN32_WINNT_VISTA

// compatible with c++11 std::recursive_mutex, can eventually be replaced without touching any usage site
class recursive_mutex {
private:
	CRITICAL_SECTION impl;

public:
	recursive_mutex() {
		InitializeCriticalSection(&impl);
	}
	~recursive_mutex() {
		DeleteCriticalSection(&impl);
	}
	void lock() {
		EnterCriticalSection(&impl);
	}
	bool try_lock() {
		return TryEnterCriticalSection(&impl) ? true : false;
	}
	void unlock() {
		LeaveCriticalSection(&impl);
	}
};

#else // MPT_MUTEX_NONE

class mutex {
public:
	mutex() {
		return;
	}
	~mutex() {
		return;
	}
	void lock() {
		return;
	}
	bool try_lock() {
		return true;
	}
	void unlock() {
		return;
	}
};

class recursive_mutex {
public:
	recursive_mutex() {
		return;
	}
	~recursive_mutex() {
		return;
	}
	void lock() {
		return;
	}
	bool try_lock() {
		return true;
	}
	void unlock() {
		return;
	}
};

#endif // MPT_MUTEX



#if MPT_MUTEX_STD

using defer_lock_t = std::defer_lock_t;
using try_to_lock_t = std::try_to_lock_t;
using adopt_lock_t = std::adopt_lock_t;

inline constexpr mpt::defer_lock_t defer_lock{};
inline constexpr mpt::try_to_lock_t try_to_lock{};
inline constexpr mpt::adopt_lock_t adopt_lock{};

template <typename T>
using lock_guard = std::lock_guard<T>;

#else // !MPT_MUTEX_STD

struct defer_lock_t { explicit defer_lock_t() = default; };
struct try_to_lock_t { explicit try_to_lock_t() = default; };
struct adopt_lock_t { explicit adopt_lock_t() = default; };

inline constexpr mpt::defer_lock_t defer_lock{};
inline constexpr mpt::try_to_lock_t try_to_lock{};
inline constexpr mpt::adopt_lock_t adopt_lock{};

template <typename mutex_type>
class lock_guard {
private:
	mutex_type & m_mutex;
public:
	explicit lock_guard(mutex_type & m)
		: m_mutex(m) {
		m_mutex.lock();
	}
	lock_guard(mutex_type & m, mpt::adopt_lock_t)
		: m_mutex(m) {
		return;
	}
	lock_guard(const lock_guard &) = delete;
	lock_gurad & operator=(const lock_guard &) = delete;
	~lock_guard() {
		m_mutex.unlock();
	}
};

#endif // MPT_MUTEX_STD



} // namespace MPT_INLINE_NS
} // namespace mpt



#endif // MPT_MUTEX_MUTEX_HPP
