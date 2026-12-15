/* SPDX-License-Identifier: BSL-1.0 OR BSD-3-Clause */

#ifndef MPT_BASE_DETECT_LIBCXX_HPP
#define MPT_BASE_DETECT_LIBCXX_HPP



#include "mpt/base/detect_compiler.hpp"
#include "mpt/base/detect_os.hpp"

#if MPT_CXX_AT_LEAST(20)
#include <version>
#else // !C++20
#include <array>
#endif // C++20



#define MPT_LIBCXX_MAKE_VERSION3(major, minor, patch) ((major)*10000 + (minor)*100 + (patch))



// order of checks is important!
#if MPT_COMPILER_GENERIC
#define MPT_LIBCXX_GENERIC 1
#elif defined(_LIBCPP_VERSION)
#define MPT_LIBCXX_LLVM                               1
#if (_LIBCPP_VERSION >= 160000)
#define MPT_LIBCXX_LLVM_VERSION                       _LIBCPP_VERSION
#define MPT_LIBCXX_LLVM_VERSION_MAJOR                 (_LIBCPP_VERSION / 10000)
#define MPT_LIBCXX_LLVM_VERSION_MINOR                 ((_LIBCPP_VERSION / 100) % 100)
#define MPT_LIBCXX_LLVM_VERSION_PATCH                 (_LIBCPP_VERSION % 100)
#else
#define MPT_LIBCXX_LLVM_VERSION_MAJOR                 (_LIBCPP_VERSION / 1000)
#define MPT_LIBCXX_LLVM_VERSION_MINOR                 ((_LIBCPP_VERSION / 100) % 10)
#define MPT_LIBCXX_LLVM_VERSION_PATCH                 (_LIBCPP_VERSION % 100)
#define MPT_LIBCXX_LLVM_VERSION                       ((MPT_LIBCXX_LLVM_VERSION_MAJOR * 10000) + (MPT_LIBCXX_LLVM_VERSION_MINOR * 100) + MPT_LIBCXX_LLVM_VERSION_PATCH)
#endif
#define MPT_LIBCXX_LLVM_AT_LEAST(major, minor, patch) (MPT_LIBCXX_LLVM_VERSION >= MPT_LIBCXX_MAKE_VERSION3((major), (minor), (patch)))
#define MPT_LIBCXX_LLVM_BEFORE(major, minor, patch)   (MPT_LIBCXX_LLVM_VERSION < MPT_LIBCXX_MAKE_VERSION3((major), (minor), (patch)))
#elif defined(__GLIBCXX__) || defined(__GLIBCPP__)
#define MPT_LIBCXX_GNU                 1
#define MPT_LIBCXX_GNU_VERSION         _GLIBCXX_RELEASE
#define MPT_LIBCXX_GNU_AT_LEAST(major) (MPT_LIBCXX_GNU_VERSION >= (major))
#define MPT_LIBCXX_GNU_BEFORE(major)   (MPT_LIBCXX_GNU_VERSION < (major))
#elif MPT_COMPILER_MSVC
#define MPT_LIBCXX_MS 1
#elif MPT_COMPILER_CLANG && MPT_OS_WINDOWS
#define MPT_LIBCXX_MS 1
#else
#define MPT_LIBCXX_GENERIC 1
#endif

#ifndef MPT_LIBCXX_GENERIC
#define MPT_LIBCXX_GENERIC 0
#endif
#ifndef MPT_LIBCXX_LLVM
#define MPT_LIBCXX_LLVM                               0
#define MPT_LIBCXX_LLVM_VERSION                       0
#define MPT_LIBCXX_LLVM_AT_LEAST(major, minor, patch) 0
#define MPT_LIBCXX_LLVM_BEFORE(major, minor, patch)   0
#endif
#ifndef MPT_LIBCXX_GNU
#define MPT_LIBCXX_GNU                 0
#define MPT_LIBCXX_GNU_VERSION         0
#define MPT_LIBCXX_GNU_AT_LEAST(major) 0
#define MPT_LIBCXX_GNU_BEFORE(major)   0
#endif
#ifndef MPT_LIBCXX_MS
#define MPT_LIBCXX_MS 0
#endif



#endif // MPT_BASE_DETECT_LIBCXX_HPP
