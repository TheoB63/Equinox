#pragma once

// ─── Build configuration ───────────────────────────────────────────────
#if !defined(EQN_BUILD_DEBUG) && !defined(EQN_BUILD_RELEASE) && !defined(EQN_BUILD_DIST)
    #error "No EQN_BUILD_* configuration defined — premake5.lua must set one"
#endif

// ─── Derived feature flags ─────────────────────────────────────────────

// Vulkan validation layers + VK_EXT_debug_utils messenger.
#if !defined(EQN_ENABLE_VALIDATION)
    #if defined(EQN_BUILD_DEBUG)
        #define EQN_ENABLE_VALIDATION 1
    #else
        #define EQN_ENABLE_VALIDATION 0
    #endif
#endif

// SPIRV-Cross shader reflection. Currently always-on; centralized here
// so a future Dist config can drop reflection without touching call sites.
#if !defined(EQN_SPIRV_CROSS_ENABLED)
    #define EQN_SPIRV_CROSS_ENABLED 1
#endif
