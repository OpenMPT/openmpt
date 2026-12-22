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
#else // !MPT_MUTEX_STD
#include <utility>
#endif // MPT_MUTEX_STD
#if MPT_MUTEX_WIN32
#include <windows.h>
#endif // MPT_MUTEX_WIN32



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

template <typename T>
using unique_lock = std::unique_lock<T>;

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
	lock_guard & operator=(const lock_guard &) = delete;
	~lock_guard() {
		m_mutex.unlock();
	}
};

//struct operation_not_permitted {};
//struct operation_would_deadlock {};

template <typename mutex_type>
class unique_lock {

private:
	mutex_type * m_mutex = nullptr;
	bool m_locked = false;

public:
	unique_lock(unique_lock && other) noexcept
		: m_mutex{nullptr} {
		other.swap(*this);
	}
	unique_lock(const unique_lock &) = delete;
	unique_lock & operator=(const unique_lock &) = delete;
	explicit unique_lock(mutex_type & m)
		: m_mutex(&m) {
		m_mutex->lock();
		m_locked = true;
	}
	unique_lock(mutex_type & m, mpt::defer_lock_t) noexcept
		: m_mutex(&m) {
		return;
	}
	unique_lock(mutex_type & m, mpt::try_to_lock_t)
		: m_mutex(&m) {
		m_locked = m_mutex->try_lock();
	}
	unique_lock(mutex_type & m, mpt::adopt_lock_t)
		: m_mutex(&m) {
		m_locked = true;
	}
	unique_lock & operator=(unique_lock && other) noexcept
	{
		if (this == &other) {
			return *this;
		}
		unique_lock{std::move(other)}.swap(*this);
		return *this;
	}
	void swap(unique_lock & other) noexcept {
		using std::swap;
		swap(m_mutex, other.m_mutex);
		swap(m_locked, other.m_locked);
	}
	bool owns_lock() const noexcept {
		return m_locked;
	}
	explicit operator bool() const noexcept {
		return owns_lock();
	}
	void lock() {
		ensure_lockable();
		m_mutex->lock();
		m_locked = true;
	}
	bool try_lock() {
		ensure_lockable();
		m_locked = m_mutex->try_lock();
		return m_locked;
	}
	void unlock() {
		ensure_unlockable();
		m_mutex->unlock();
		m_locked = false;
	}
	[[nodiscard]] mutex_type * mutex() const noexcept {
		return m_mutex;
	}
	mutex_type * release() noexcept {
		mutex_type * result = m_mutex;
		m_mutex = nullptr;
		m_locked = false;
		return result;
	}
	~unique_lock() {
		if (m_locked) {
			m_mutex->unlock();
			m_locked = false;
		}
	}

private:
	void ensure_lockable() const
	{
		// intentionally left empty to avoid dependencies on system_error
		//if (!m_mutex) {
		//	throw operation_not_permitted{};
		//}
		//if (m_locked) {
		//	throw operation_would_deadlock{};
		//}
	}
	void ensure_unlockable() const
	{
		// intentionally left empty to avoid dependencies on system_error
		//if (!m_mutex) {
		//	throw operation_not_permitted{};
		//}
		//if (!m_locked) {
		//	throw operation_not_permitted{};
		//}
	}

};

#endif // MPT_MUTEX_STD



template <typename mutex_type>
class saturating_unique_lock
	: private mpt::unique_lock<mutex_type>
{

public:

	explicit inline saturating_unique_lock(mutex_type & m)
		: mpt::unique_lock<mutex_type>{m}
	{
		return;
	}

	inline saturating_unique_lock(mutex_type & m, mpt::defer_lock_t)
		: mpt::unique_lock<mutex_type>{m, mpt::defer_lock}
	{
		return;
	}

	inline saturating_unique_lock(mutex_type & m, mpt::try_to_lock_t)
		: mpt::unique_lock<mutex_type>{m, mpt::try_to_lock}
	{
		return;
	}

	inline saturating_unique_lock(mutex_type & m, mpt::adopt_lock_t)
		: mpt::unique_lock<mutex_type>{m, mpt::adopt_lock}
	{
		return;
	}

	saturating_unique_lock(saturating_unique_lock &) = delete;

	saturating_unique_lock(saturating_unique_lock && other) noexcept = default;

	saturating_unique_lock & operator=(saturating_unique_lock &) = delete;

	saturating_unique_lock & operator=(saturating_unique_lock && other) noexcept = default;

	inline void set_locked()
	{
		if(!mpt::unique_lock<mutex_type>::owns_lock())
		{
			mpt::unique_lock<mutex_type>::lock();
		}
	}

	inline void set_unlocked()
	{
		if(mpt::unique_lock<mutex_type>::owns_lock())
		{
			mpt::unique_lock<mutex_type>::unlock();
		}
	}

	~saturating_unique_lock() = default;

};



} // namespace MPT_INLINE_NS
} // namespace mpt



#endif // MPT_MUTEX_MUTEX_HPP
