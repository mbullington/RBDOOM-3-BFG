/*
===========================================================================

Doom 3 BFG Edition GPL Source Code
Copyright (C) 1993-2012 id Software LLC, a ZeniMax Media company.
Copyright (C) 2012-2013 Robert Beckebans
Copyright (C) 2013 Daniel Gibson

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
#include "precompiled.h"
#pragma hdrstop

#include "../Scheduler.h"

#include <SDL2/SDL_thread.h>
#include <SDL2/SDL_mutex.h>

/*
========================
Sys_Createthread
========================
*/
threadHandle_t Sys_CreateThread(xthread_t function, void* parms,
                                xthreadPriority priority, const char* name,
                                core_t core, int stackSize, bool suspended) {
  SDL_Thread* handle = SDL_CreateThread(function, name, parms);
  // NOTE: Unlike before, we don't set the thread affinity and let the OS deal
  // with scheduling
  return handle;
}

/*
========================
Sys_DestroyThread
========================
*/
void Sys_DestroyThread(threadHandle_t threadHandle) {
  if (threadHandle == 0) {
    return;
  }

  SDL_DetachThread(threadHandle);
  threadHandle = 0;
}

/*
========================
Sys_Yield
========================
*/
void Sys_Yield() {
  if (id::scheduler->InTask()) {
    Sys_RelaxCPU();
  }

  sched_yield();
}

/*
================================================================================================

        Signal

================================================================================================
*/

namespace id {
struct Signal {
 public:
  SDL_mutex* mutex;
  SDL_cond* cond;

  bool manual_reset;  // Does 'signaled' need to be reset manually?
  bool signaled;      // Is the signal in a signaled state?
  int waiting;        // Are there threads waiting on the signal?
};
}  // namespace id

/*
========================
Sys_SignalCreate
========================
*/
void Sys_SignalCreate(signalHandle_t& handle, bool manualReset) {
  handle = new id::Signal;
  handle->mutex = SDL_CreateMutex();
  handle->cond = SDL_CreateCond();

  handle->manual_reset = manualReset;
  handle->signaled = false;
  handle->waiting = 0;
}

/*
========================
Sys_SignalDestroy
========================
*/
void Sys_SignalDestroy(signalHandle_t& handle) {
  SDL_DestroyMutex(handle->mutex);
  SDL_DestroyCond(handle->cond);
  delete handle;
}

/*
========================
Sys_SignalRaise
========================
*/
void Sys_SignalRaise(signalHandle_t& handle) {
  SDL_LockMutex(handle->mutex);
  handle->signaled = handle->waiting == 0 || handle->manual_reset;
  SDL_UnlockMutex(handle->mutex);
  SDL_CondBroadcast(handle->cond);
}

/*
========================
Sys_SignalClear
========================
*/
void Sys_SignalClear(signalHandle_t& handle) {
  SDL_LockMutex(handle->mutex);
  handle->signaled = false;
  SDL_UnlockMutex(handle->mutex);
}

/*
========================
Sys_SignalWait
========================
*/
bool Sys_SignalWait(signalHandle_t& handle, int timeout) {
  if (id::scheduler->InTask()) {
    common->FatalError(
        "Cannot use operating system thread sync within task; use locks "
        "instead.");
  }

  SDL_LockMutex(handle->mutex);

  if (handle->signaled) {
    if (!handle->manual_reset) {
      handle->signaled = false;
    }

    SDL_UnlockMutex(handle->mutex);
    return true;
  }

  handle->waiting++;

  if (timeout == -1) {
    SDL_CondWait(handle->cond, handle->mutex);
  } else {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout / 1000;
    ts.tv_nsec += (timeout % 1000) * 1000000;
    SDL_CondWaitTimeout(handle->cond, handle->mutex, ts.tv_nsec / 1000000);
  }

  bool ok = handle->signaled;
  handle->waiting--;
  SDL_UnlockMutex(handle->mutex);
  return ok;
}

/*
================================================================================================

        Mutex

================================================================================================
*/

/*
========================
Sys_MutexCreate
========================
*/
void Sys_MutexCreate(mutexHandle_t& handle) { handle = SDL_CreateMutex(); }

/*
========================
Sys_MutexDestroy
========================
*/
void Sys_MutexDestroy(mutexHandle_t& handle) { SDL_DestroyMutex(handle); }

/*
========================
Sys_MutexLock
========================
*/
bool Sys_MutexLock(mutexHandle_t& handle, bool blocking) {
  if (id::scheduler->InTask()) {
    common->FatalError(
        "Cannot use operating system thread sync within task; use locks "
        "instead.");
  }

  if (blocking) {
    SDL_LockMutex(handle);
  } else {
    if (SDL_TryLockMutex(handle) != 0) {
      return false;
    }
  }

  return true;
}

/*
========================
Sys_MutexUnlock
========================
*/
void Sys_MutexUnlock(mutexHandle_t& handle) {
  if (id::scheduler->InTask()) {
    common->FatalError(
        "Cannot use operating system thread sync within task; use locks "
        "instead.");
  }

  SDL_UnlockMutex(handle);
}

/*
================================================================================================

        Interlocked Integer

================================================================================================
*/

/*
========================
Sys_InterlockedIncrement
========================
*/
interlockedInt_t Sys_InterlockedIncrement(interlockedInt_t& value) {
  return __sync_add_and_fetch(&value, 1);
}

/*
========================
Sys_InterlockedDecrement
========================
*/
interlockedInt_t Sys_InterlockedDecrement(interlockedInt_t& value) {
  return __sync_sub_and_fetch(&value, 1);
}

/*
========================
Sys_InterlockedAdd
========================
*/
interlockedInt_t Sys_InterlockedAdd(interlockedInt_t& value,
                                    interlockedInt_t i) {
  return __sync_add_and_fetch(&value, i);
}

/*
========================
Sys_InterlockedSub
========================
*/
interlockedInt_t Sys_InterlockedSub(interlockedInt_t& value,
                                    interlockedInt_t i) {
  return __sync_sub_and_fetch(&value, i);
}

/*
========================
Sys_InterlockedExchange
========================
*/
interlockedInt_t Sys_InterlockedExchange(interlockedInt_t& value,
                                         interlockedInt_t exchange) {
  return __sync_val_compare_and_swap(&value, value, exchange);
}

/*
========================
Sys_InterlockedCompareExchange
========================
*/
interlockedInt_t Sys_InterlockedCompareExchange(interlockedInt_t& value,
                                                interlockedInt_t comparand,
                                                interlockedInt_t exchange) {
  return __sync_val_compare_and_swap(&value, comparand, exchange);
}

/*
================================================================================================

        Interlocked Pointer

================================================================================================
*/

/*
========================
Sys_InterlockedExchangePointer
========================
*/
void* Sys_InterlockedExchangePointer(void*& ptr, void* exchange) {
  return __sync_val_compare_and_swap(&ptr, ptr, exchange);
}

/*
========================
Sys_InterlockedCompareExchangePointer
========================
*/
void* Sys_InterlockedCompareExchangePointer(void*& ptr, void* comparand,
                                            void* exchange) {
  return __sync_val_compare_and_swap(&ptr, comparand, exchange);
}
