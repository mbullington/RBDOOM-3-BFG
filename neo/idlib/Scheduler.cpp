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
#include "precompiled.h"
#pragma hdrstop

#include <SDL2/SDL_cpuinfo.h>

#include "Scheduler.h"
#include "Lock.h"
#include "ArenaAlloc.h"
#include "Thread.h"

namespace id {

namespace impl {
struct SchedulerJob_t;

typedef id::ArenaPtr<SchedulerJob_t, MAX_FIBERS> SchedulerJobArenaPtr;
typedef id::ArenaEntry<SchedulerJob_t, MAX_FIBERS> SchedulerJobArenaEntry;
typedef id::ArenaAlloc<SchedulerJob_t, MAX_FIBERS> SchedulerJobArenaAlloc;

typedef void (*thread_init_cb_t)(int thread_index, int threads);

struct SchedulerJob_t {
  jobFn_t fn;
  void* data;

  uint32_t tag;
  SchedulerJobArenaPtr waitingOn;
};

struct SchedulerThread;

struct SchedulerImpl {
  friend struct SchedulerThread;

 public:
  SchedulerImpl(int max_threads, thread_init_cb_t thread_init_cb);
  ~SchedulerImpl();

  SchedulerJobArenaPtr Submit(const jobFn_t fn, void* data,
                              uint32_t tag = UINT32_MAX);
  void Await(SchedulerJobArenaPtr job);

  bool InJob();
  bool IsCompleted(SchedulerJobArenaPtr job) { return job.IsValid(); }

  void SetThreadFlags(int thread_index, uint32_t flags) {}

 private:
  lock_t jobLock;
  idSysSignal jobsAvailable;

  // All jobs live in the job arena, and can optionally be queued or pending.
  //
  // Queued: No dependencies, ready to run.
  // Pending: Waiting on a dependency to complete.
  SchedulerJobArenaAlloc jobArena;
  idList<SchedulerJobArenaPtr> jobsQueued;
  idList<SchedulerJobArenaPtr> jobsPending;

  // A list of threads and their associated flags are maintained here so we can
  // reap them in the destructor.
  idList<SchedulerThread> threads;
  idHashIndex threadFlags;
};

struct SchedulerThread : public idSysThread {
  SchedulerThread(SchedulerImpl* impl, int thread_index, int threads,
                  thread_init_cb_t thread_init_cb) {
    this->thread_index = thread_index;
    this->threads = threads;

    this->thread_init_cb = thread_init_cb;
  }

  virtual int Run() {
    this->thread_init_cb(this->thread_index, this->threads);

    // We need to wait for jobs to be available.
    while (true) {
      // Wait for jobs to be available.
      impl->jobsAvailable.Wait();

      // Check if we have any jobs to run.
      SchedulerJobArenaPtr job;
      {
        id::LockScope lock(&impl->jobLock);

        // Check if we have any jobs to run.
        if (impl->jobsQueued.Num() > 0) {
          job = impl->jobsQueued[0];
          // TODO: Check for flags.
          impl->jobsQueued.RemoveIndex(0);
        }
      }

      // If we have a job, run it.
      if (job.IsValid()) {
        job->fn(job->data);
      }
    }

    return 0;
  }

 private:
  SchedulerImpl* impl;

  int thread_index;
  int threads;

  thread_init_cb_t thread_init_cb;
};

SchedulerImpl::SchedulerImpl(int max_threads, thread_init_cb_t thread_init_cb) {
  id::LockScope lock(&this->jobLock);

  // Create all our threads.
  for (int i = 0; i < max_threads; i++) {
    this->threads.Append(SchedulerThread(this, i, max_threads, thread_init_cb));
    SchedulerThread& thread = *this->threads.end();

    thread.StartThread("SchedulerThread", CORE_ANY);
  }
}

}  // namespace impl

Scheduler* scheduler = NULL;

void SchedulerThreadInit(int thread_index, int threads) {
  // Intialize the thread's allocator.
  Mem_ThreadLocalInit();

  bool combinedRenderTags = threads <= 4;
  if (combinedRenderTags) {
    if (thread_index == threads - 1) {
      scheduler->impl->SetThreadFlags(
          thread_index, TAG_RENDERER_FRONTEND | TAG_RENDERER_BACKEND);
    } else {
      if (thread_index == threads - 1) {
        scheduler->impl->SetThreadFlags(thread_index, TAG_RENDERER_FRONTEND);
      }

      if (thread_index == threads - 2) {
        scheduler->impl->SetThreadFlags(thread_index, TAG_RENDERER_BACKEND);
      }
    }
  }
}

Scheduler::Scheduler() {
  // Per https://fabiensanglard.net/doom3_bfg/threading.php, there are three
  // "serialized" threads:
  //
  // 1. The main thread / render backend
  // 2. Game logic / render frontend
  // 3. High frequency joystick input
  //
  // Over time, it would be nice to "not to have a main thread," but this may
  // require a lot of refactoring.
  //
  // The Minimum-Viable-Product right now is constructing backend Vulkan
  // command buffers using the task scheduler--and replacing id's
  // ParallelJobList. This is a good first step.
  int threads = Max(SDL_GetCPUCount() - 3, 2);
  this->impl = new impl::SchedulerImpl(threads, SchedulerThreadInit);
}

Scheduler::~Scheduler() { free(this->impl); }

jobListHandle_t Scheduler::Submit(taskTags_t tag, jobFn_t fn, void* data) {
  auto ptr = this->impl->Submit(fn, data, tag);
  return {
      .ptr = ptr,
      .deleted = false,
  };
}

void Scheduler::Await(jobListHandle_t handle) {
  if (handle.deleted) {
    return;
  }

  this->impl->Await(handle.ptr);
  handle.deleted = true;
}

bool Scheduler::IsCompleted(jobListHandle_t handle) {
  if (handle.deleted) {
    return true;
  }

  if (handle.ptr.IsValid()) {
    handle.deleted = true;
    return false;
  }

  return false;
}

bool Scheduler::InTask() { return this->impl->InJob(); }

}  // namespace id