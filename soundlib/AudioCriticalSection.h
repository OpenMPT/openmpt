/*
 * AudioCriticalSection.h
 * ----------------------
 * Purpose: Implementation of OpenMPT's global mutex for access to CSoundFile.
 * Notes  : (currently none)
 * Authors: OpenMPT Devs
 * The OpenMPT source code is released under the BSD license. Read LICENSE for more details.
 */

#pragma once

#include "openmpt/all/BuildSettings.hpp"

#include "mpt/base/macros.hpp"
#include "mpt/mutex/mutex.hpp"

#include <utility>



OPENMPT_NAMESPACE_BEGIN



#if defined(MODPLUG_TRACKER)



namespace mpt {
class recursive_mutex_with_lock_count;
} // namespace mpt

namespace Tracker { // implemented in mptrack/Mptrack.cpp
mpt::recursive_mutex_with_lock_count & GetGlobalMutexRef();
} // namespace Tracker

using GlobalMutexType = mpt::recursive_mutex_with_lock_count;



inline GlobalMutexType & GlobalAudioMutex()
{
	return Tracker::GetGlobalMutexRef();
}



#else // MODPLUG_TRACKER



struct NoMutex
{
	constexpr NoMutex() noexcept = default;
	NoMutex(const NoMutex &) = delete;
	NoMutex & operator=(const NoMutex &) = delete;
	constexpr void lock() noexcept
	{
		return;
	}
	constexpr bool try_lock() noexcept
	{
		return true;
	}
	constexpr void unlock() noexcept
	{
		return;
	}
};

using GlobalMutexType = NoMutex;

extern GlobalMutexType GlobalAudioMutexInstance;



inline GlobalMutexType & GlobalAudioMutex()
{
	return GlobalAudioMutexInstance;
}



#endif // MODPLUG_TRACKER



class GlobalAudioMutexGuard
	: private mpt::saturating_unique_lock<GlobalMutexType>
{

public:
	
	explicit inline GlobalAudioMutexGuard()
		: mpt::saturating_unique_lock<GlobalMutexType>{GlobalAudioMutex()}
	{
		return;
	}

	explicit inline GlobalAudioMutexGuard(mpt::defer_lock_t)
		: mpt::saturating_unique_lock<GlobalMutexType>{GlobalAudioMutex(), mpt::defer_lock}
	{
		return;
	}

	GlobalAudioMutexGuard(GlobalAudioMutexGuard &) = delete;

	GlobalAudioMutexGuard(GlobalAudioMutexGuard && other) noexcept = default;

	GlobalAudioMutexGuard & operator=(GlobalAudioMutexGuard &) = delete;

	GlobalAudioMutexGuard & operator=(GlobalAudioMutexGuard && other) noexcept = default;

	inline void Enter()
	{
		set_locked();
	}

	inline void Leave()
	{
		set_unlocked();
	}

	~GlobalAudioMutexGuard() = default;

};



using CriticalSection = GlobalAudioMutexGuard;



OPENMPT_NAMESPACE_END
