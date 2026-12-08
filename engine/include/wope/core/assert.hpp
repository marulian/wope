#pragma once

/**
 * @file assert.hpp
 * @brief Assertion and verification macro placeholders.
 *
 * TODO(Phase 1): Wire into Logger output and platform debugger trap (e.g., SDL_TriggerBreakpoint).
 */

#include <cassert>

#ifndef NDEBUG
    #define WOPE_ASSERT(condition, message) assert((condition) && (message))
#else
    #define WOPE_ASSERT(condition, message) ((void)0)
#endif

#define WOPE_VERIFY(condition, message) \
    do {                                \
        if (!(condition)) {             \
            WOPE_ASSERT(false, message);\
        }                               \
    } while (false)
