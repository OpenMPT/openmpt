/*
 * AudioCriticalSection.cpp
 * ------------------------
 * Purpose: Implementation of OpenMPT's global mutex section for access to CSoundFile.
 * Notes  : (currently none)
 * Authors: OpenMPT Devs
 * The OpenMPT source code is released under the BSD license. Read LICENSE for more details.
 */

#include "stdafx.h"

#include "AudioCriticalSection.h"

#include "mpt/base/detect_compiler.hpp"
#include "mpt/base/macros.hpp"



OPENMPT_NAMESPACE_BEGIN



#if defined(MODPLUG_TRACKER)



MPT_MSVC_WORKAROUND_LNK4221(AudioCriticalSection)



#else // !MODPLUG_TRACKER



#if MPT_COMPILER_CLANG && MPT_CXX_BEFORE(20)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wglobal-constructors"
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#endif  // MPT_COMPILER_CLANG
MPT_CONSTINIT GlobalMutexType GlobalAudioMutexInstance{};
#if MPT_COMPILER_CLANG && MPT_CXX_BEFORE(20)
#pragma clang diagnostic pop
#endif  // MPT_COMPILER_CLANG



#endif // MODPLUG_TRACKER



OPENMPT_NAMESPACE_END
