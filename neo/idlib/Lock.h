/*
===========================================================================

Doom 3 BFG Edition GPL Source Code
Copyright (C) 1993-2012 id Software LLC, a ZeniMax Media company.
Copyright (C) 2024 Michael Bullington

This file is part of the Doom 3 BFG Edition GPL Source Code ("Doom 3 BFG Edition
Source Code").

Doom 3 BFG Edition Source Code is free software: you can redistribute it and/or
modify it under the terms of the GNU General Public License as published by the
Free Software Foundation, either version 3 of the License, or (at your option)
any later version.

Doom 3 BFG Edition Source Code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 BFG Edition Source Code.  If not, see
<http://www.gnu.org/licenses/>.

In addition, the Doom 3 BFG Edition Source Code is also subject to certain
additional terms. You should have received a copy of these additional terms
immediately following the terms and conditions of the GNU General Public License
which accompanied the Doom 3 BFG Edition Source Code.  If not, please request a
copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional
terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite
120, Rockville, Maryland 20850 USA.

===========================================================================
*/
#pragma once

#include <SDL2/SDL_atomic.h>

namespace id {

struct lock_t {
 private:
  int value = 0;

 public:
  int Get() { return SDL_AtomicGet((SDL_atomic_t*)this); }
};

inline void Sys_RelaxCPU() {
#if defined(__SSE2__)  // AMD and Intel
  _mm_pause();
#elif defined(__i386__) || defined(__x86_64__)
  asm volatile("pause");
#elif defined(__aarch64__)
  asm volatile("wfe");
#elif defined(__armel__) || defined(__ARMEL__)
  asm volatile("nop" ::
                   : "memory");  // default operation - does nothing =>
                                 // Might lead to passive spinning.
#elif defined(__arm__) || defined(__aarch64__)  // arm big endian / arm64
  __asm__ __volatile__("yield" ::: "memory");
#elif defined(__ia64__)                         // IA64
  __asm__ __volatile__("hint @pause");
#elif defined(__powerpc__) || defined(__ppc__) || defined(__PPC__)  // PowerPC
  __asm__ __volatile__("or 27,27,27" ::: "memory");
#else  // everything else.
  asm volatile("nop" ::
                   : "memory");  // default operation - does nothing =>
                                 // Might lead to passive spinning.
#endif
}

struct LockScope {
 public:
  LockScope(lock_t* lock) {
    this->lock = lock;

    // Basic spinlock implementation
    // interesting reads:
    // https://software.intel.com/en-us/articles/a-common-construct-to-avoid-the-contention-of-threads-architecture-agnostic-spin-wait-loops
    // https://rigtorp.se/spinlock/
    while (1) {
      if (SDL_AtomicSet((SDL_atomic_t*)this->lock, 1) == 0) {
        return;
      }

      while (SDL_AtomicGet((SDL_atomic_t*)this->lock)) {
        Sys_RelaxCPU();
      }
    }
  }

  ~LockScope() { SDL_AtomicSet((SDL_atomic_t*)this->lock, 0); }

 private:
  lock_t* lock;
};

}  // namespace id