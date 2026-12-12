#pragma once

#include "equinox/memory/MemoryTracker.h"
#include "equinox/core/diagnostics/Profiler.h"

// Tracked allocation macros — opt-in, per call-site category tagging.
// Usage:
//   auto* ctx = EQN_NEW(Memory::Category::Rendering, VulkanContext);
//   EQN_DELETE(Memory::Category::Rendering, ctx);
// See docs/development/arch/memory.md for the full policy.
//
// Tracy memory profiling: the global operator new/delete overrides in
// GlobalNewDelete.cpp call TracyAlloc/TracyFree, so the underlying `new`/`delete`
// here is already visible in Tracy's Memory tab. These macros only add the
// engine-side MemoryTracker category counter on top.

// Single object new/delete
#define EQN_NEW(Category, Type, ...)                                                     \
    [&]() -> Type* {                                                                    \
        Type* _eqn_ptr = new Type(__VA_ARGS__);                                          \
        ::Equinox::Memory::MemoryTracker::RecordAlloc(Category, sizeof(Type));             \
        return _eqn_ptr;                                                                 \
    }()

#define EQN_DELETE(Category, ptr)                                                        \
    do {                                                                                \
        if (ptr) {                                                                      \
            ::Equinox::Memory::MemoryTracker::RecordFree(Category, sizeof(*(ptr)));        \
            delete (ptr);                                                               \
            (ptr) = nullptr;                                                            \
        }                                                                               \
    } while(0)

// Raw byte allocation (operator new / operator delete)
#define EQN_ALLOC(Category, size)                                                        \
    [&]() -> void* {                                                                    \
        void* _eqn_ptr = ::operator new(size);                                           \
        ::Equinox::Memory::MemoryTracker::RecordAlloc(Category, size);                     \
        return _eqn_ptr;                                                                 \
    }()

#define EQN_FREE(Category, ptr, size)                                                    \
    do {                                                                                \
        if (ptr) {                                                                      \
            ::Equinox::Memory::MemoryTracker::RecordFree(Category, size);                  \
            ::operator delete(ptr);                                                     \
            (ptr) = nullptr;                                                            \
        }                                                                               \
    } while(0)

// Array new/delete
#define EQN_NEW_ARRAY(Category, Type, count)                                             \
    [&]() -> Type* {                                                                    \
        Type* _eqn_ptr = new Type[count];                                                \
        ::Equinox::Memory::MemoryTracker::RecordAlloc(Category, sizeof(Type) * (count));   \
        return _eqn_ptr;                                                                 \
    }()

#define EQN_DELETE_ARRAY(Category, ptr, count)                                           \
    do {                                                                                \
        if (ptr) {                                                                      \
            ::Equinox::Memory::MemoryTracker::RecordFree(Category, sizeof(*(ptr)) * (count)); \
            delete[] (ptr);                                                             \
            (ptr) = nullptr;                                                            \
        }                                                                               \
    } while(0)
