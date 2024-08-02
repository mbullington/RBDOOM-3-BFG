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

namespace id {

template <class T_, int blockSize>
class ArenaAlloc;

template <class T_, int blockSize>
class ArenaEntry {
  friend class ArenaAlloc<T_, blockSize>;

 public:
  ArenaEntry(T_ data, uint64_t generationNum) {
    data = data;
    generationNum = generationNum;
  }
  ~ArenaEntry() {}

  // returns a pointer to the arena this string was allocated from
  const ArenaAlloc<T_, blockSize>* GetArena() const { return arena; }

 private:
  T_ data;
  const ArenaAlloc<T_, blockSize>* arena;
  const uint64_t generationNum;
};

template <class T_, uint32_t blockSize>
class ArenaPtr {
  friend class ArenaAlloc<T_, blockSize>;

 public:
  ArenaPtr() : entry(NULL), generationNum(0) {}

  ArenaPtr(ArenaEntry<T_, blockSize>* entry)
      : entry(entry), generationNum(entry->generationNum) {}
  ArenaPtr(ArenaPtr<T_, blockSize>& ptr) {
    entry = ptr.entry;
    generationNum = ptr.generationNum;
  }

  bool IsValid() const {
    return entry != NULL && entry->generationNum == generationNum;
  }

  const T_& operator*() const {
    assert(IsValid());
    return *entry->data;
  }

  const T_* operator->() const {
    assert(IsValid());
    return entry->data;
  }

  bool operator==(const ArenaPtr& other) const {
    return generationNum == other.generationNum &&
           entry->data == other.entry->data;
  }

  bool operator!=(const ArenaPtr& other) const {
    return entry->data != other.entry->data ||
           generationNum != other.generationNum;
  }

  void operator=(const ArenaPtr& other) {
    entry = other.entry;
    generationNum = other.generationNum;
  }

 private:
  const ArenaEntry<T_, blockSize>* entry;
  const uint64_t generationNum;
};

// ===============================================================================
// ArenaAlloc is a basic implementation of an arena with generational references
// that builds on idBlockAlloc.
//
// Each entry is given a "generation" number when it is allocated. This number
// is incremented each time the entry is reallocated. This allows users to
// check if their reference is still valid.
// ===============================================================================
template <class T_, int blockSize>
class ArenaAlloc {
  DISALLOW_COPY_AND_ASSIGN(ArenaAlloc);

 public:
  ArenaAlloc();
  size_t Size() const { return blockSize; }

  const ArenaPtr<T_, blockSize> operator[](int index) const {
    return ArenaPtr<T_, blockSize>(arena[index]);
  }

  const ArenaPtr<T_, blockSize> Alloc(const T_&& data);

  void Free(const ArenaPtr<T_, blockSize> arenaPtr);

 private:
  idBlockAlloc<ArenaEntry<T_, blockSize>, blockSize> arena;
};

template <class T_, int blockSize>
const ArenaPtr<T_, blockSize> ArenaAlloc<T_, blockSize>::Alloc(
    const T_&& data) {
  ArenaEntry<T_, blockSize>* entry = arena.Alloc();
  *entry = ArenaEntry<T_, blockSize>(data, entry->generationNum + 1);
}

template <class T_, int blockSize>
void ArenaAlloc<T_, blockSize>::Free(const ArenaPtr<T_, blockSize> arenaPtr) {
  if (!arenaPtr.IsValid()) {
    return;
  }

  assert(arenaPtr.IsValid());
  this->arena.Free(arenaPtr.entry);
}

}  // namespace id