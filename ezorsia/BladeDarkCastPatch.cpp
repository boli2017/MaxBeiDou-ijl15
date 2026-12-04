#include "stdafx.h"
#include "BladeDarkCastPatch.h"
#include "BladeDarkCastPolicy.h"
#include "Memory.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <iostream>

namespace BladeDarkCastPatch {
    namespace {
        // Verified against BeiDou.exe SHA256 1198fa57...facf2e7d4df.
        // The seventh-tab EXE changes data only; these instructions are identical.
        constexpr DWORD DISPATCH_ADDR = 0x0096821B;
        constexpr DWORD ACTION_LOOKUP_ADDR = 0x004A8D14;
        constexpr unsigned char DISPATCH_ENTRY[] = { 0xB8, 0xCD, 0xD5, 0x4D, 0x00, 0x3B, 0xF0 };
        constexpr unsigned char ACTION_ENTRY[] = { 0x56, 0x57, 0x33, 0xFF, 0xBE, 0x20, 0xC6, 0xBE, 0x00 };
        constexpr unsigned char MELEE_ENTRY[] = { 0xFF, 0x75, 0xEC, 0x8B, 0xCB, 0xFF, 0x75, 0xF0 };
        constexpr unsigned char BUFF_ENTRY[] = { 0xFF, 0x75, 0xE8, 0x8B, 0x4D, 0xF0 };
        constexpr unsigned char MOVEMENT_ENTRY[] = { 0xFF, 0x75, 0xE8, 0x8B, 0x4D, 0xF0, 0xE8, 0xA0, 0xCF, 0xDF };

        // Native in-function branches: use the existing EBP frame and locals.
        // Melee: 0x969465 -> 0x950921. Buff: weapon check then flags=2 -> 0x969E21.
        // Movement: the same weapon check then flags=1 -> 0x969E21, the path
        // used natively by Dash (5001005). Buff routing of 4321003 only plays
        // its sound and never produces the jump.
        DWORD meleeBranch = 0x009690AE;
        DWORD buffBranch = 0x00969275;
        DWORD movementBranch = 0x009691AC;
        void* originalDispatch = reinterpret_cast<void*>(DISPATCH_ADDR);

        // The argument is the one-DWORD _bstr_t wrapper passed by value, NOT BSTR.
        // Original lookup consumes this Data reference on success AND failure.
        struct ActionNameData {
            const wchar_t* wide;
            char* narrow;
            unsigned long references;
        };
        static_assert(sizeof(void*) == 4, "BladeDarkCastPatch requires Release Win32");
        static_assert(sizeof(ActionNameData) == 12, "Unexpected _bstr_t Data layout");
        using ActionLookup = int (__cdecl*)(ActionNameData*);
        ActionLookup originalActionLookup = reinterpret_cast<ActionLookup>(ACTION_LOOKUP_ADDR);
        bool installed = false;
        volatile LONG loggedRoutes = 0;
        volatile LONG loggedAction = 0;
        volatile LONG loggedAny = 0;
        volatile LONG logLock = 0;

        // The game GUI has no stdout, and CreateConsole() is disabled in dllmain.
        // Write diagnostics to a file in the client working directory instead.
        void Log(const char* format, ...) {
            while (InterlockedCompareExchange(&logLock, 1, 0) != 0) {
                // Another thread is writing; spin briefly.
            }
            FILE* file = nullptr;
            if (fopen_s(&file, "BladeDarkCastPatch.log", "a") == 0 && file) {
                char line[512];
                va_list args;
                va_start(args, format);
                vsprintf_s(line, sizeof(line), format, args);
                va_end(args);
                std::fprintf(file, "%s\n", line);
                std::fclose(file);
            }
            InterlockedExchange(&logLock, 0);
        }

        bool Matches(DWORD address, const unsigned char* expected, size_t count) {
            return std::memcmp(reinterpret_cast<const void*>(address), expected, count) == 0;
        }

        void LogSignature(const char* label, DWORD address,
                const unsigned char* expected, size_t count) {
            if (Matches(address, expected, count)) {
                Log("%s: OK", label);
                return;
            }
            char actual[64] = {0};
            size_t pos = 0;
            for (size_t i = 0; i < count && i < 16; ++i) {
                const unsigned char b = *reinterpret_cast<const unsigned char*>(address + i);
                pos += std::snprintf(actual + pos, sizeof(actual) - pos, "%02X ", b);
            }
            Log("%s: MISMATCH at 0x%08X actual=[%s]", label, address, actual);
        }

        int __cdecl GetRoute(int skillId) {
            const auto route = BladeDarkCastPolicy::GetRoute(skillId);
            // Record the first few skills reaching this dispatch node regardless
            // of route. If a cast key produces no line at all, the failure is
            // earlier (key binding, learned level, HP/MP or state checks).
            const LONG seen = InterlockedIncrement(&loggedAny);
            if (seen <= 20) {
                Log("dispatch seen #%d: skill=%d route=%d", seen, skillId, static_cast<int>(route));
            }
            if (route != BladeDarkCastPolicy::Original) {
                const int index = BladeDarkCastPolicy::LogBit(skillId);
                if (index >= 0) {
                    const LONG bit = 1L << index;
                    if ((InterlockedOr(&loggedRoutes, bit) & bit) == 0) {
                        const char* name = route == BladeDarkCastPolicy::Melee ? "melee"
                            : (route == BladeDarkCastPolicy::Buff ? "buff" : "movement");
                        Log("first dispatch: skill=%d route=%s", skillId, name);
                        std::cout << "[BladeDarkCastPatch] first dispatch: skill=" << skillId
                            << " route=" << name << std::endl;
                    }
                }
            }
            return route;
        }

        int __cdecl ActionLookupHook(ActionNameData* name) {
            // Capture before the original consumes the reference. Never read name afterwards.
            const int fallback = BladeDarkCastPolicy::GetActionFallback(name ? name->wide : nullptr);
            const int result = originalActionLookup(name);
            if (result < 0 && fallback >= 0) {
                if (InterlockedExchange(&loggedAction, 1) == 0) {
                    Log("action fallback: using registered stabO1 (index %d)", fallback);
                    std::cout << "[BladeDarkCastPatch] using registered stabO1 compatibility animation" << std::endl;
                }
                return fallback;
            }
            return result;
        }

        __declspec(naked) void DispatchHook() {
            __asm {
                // ESI = real skill ID. Preserve the caller's EBP frame, locals and stack.
                pushfd
                pushad
                push esi
                call GetRoute
                add esp, 4
                mov dword ptr [esp + 28], eax
                popad
                popfd
                cmp eax, 1
                je melee
                cmp eax, 2
                je buff
                cmp eax, 3
                je movement
                // Trampoline replays mov eax,5101005; original cmp replaces flags.
                jmp dword ptr [originalDispatch]
            melee:
                jmp dword ptr [meleeBranch]
            buff:
                jmp dword ptr [buffBranch]
            movement:
                jmp dword ptr [movementBranch]
            }
        }
    }

    void Install(bool bladeDarkPatch, bool bladeDarkCastPatch) {
        const bool enable = bladeDarkPatch && bladeDarkCastPatch;
        Log("Install: BladeDarkPatch=%d BladeDarkCastPatch=%d effective=%d installed=%d",
            static_cast<int>(bladeDarkPatch), static_cast<int>(bladeDarkCastPatch),
            static_cast<int>(enable), static_cast<int>(installed));
        std::cout << "[BladeDarkCastPatch] Install called: BladeDarkPatch=" << bladeDarkPatch
            << " BladeDarkCastPatch=" << bladeDarkCastPatch << std::endl;
        if (!enable || installed) return;

        LogSignature("dispatch signature", DISPATCH_ADDR, DISPATCH_ENTRY, sizeof(DISPATCH_ENTRY));
        LogSignature("action signature", ACTION_LOOKUP_ADDR, ACTION_ENTRY, sizeof(ACTION_ENTRY));
        LogSignature("melee target", meleeBranch, MELEE_ENTRY, sizeof(MELEE_ENTRY));
        LogSignature("buff target", buffBranch, BUFF_ENTRY, sizeof(BUFF_ENTRY));
        LogSignature("movement target", movementBranch, MOVEMENT_ENTRY, sizeof(MOVEMENT_ENTRY));
        if (!Matches(DISPATCH_ADDR, DISPATCH_ENTRY, sizeof(DISPATCH_ENTRY))
            || !Matches(ACTION_LOOKUP_ADDR, ACTION_ENTRY, sizeof(ACTION_ENTRY))
            || !Matches(meleeBranch, MELEE_ENTRY, sizeof(MELEE_ENTRY))
            || !Matches(buffBranch, BUFF_ENTRY, sizeof(BUFF_ENTRY))
            || !Matches(movementBranch, MOVEMENT_ENTRY, sizeof(MOVEMENT_ENTRY))) {
            Log("SKIPPED: unexpected EXE bytes or existing hooks");
            std::cout << "[BladeDarkCastPatch] SKIPPED: unexpected EXE bytes or existing hooks" << std::endl;
            return;
        }
        if (!Memory::SetHook(true, reinterpret_cast<void**>(&originalActionLookup),
                reinterpret_cast<void*>(ActionLookupHook))) {
            Log("action lookup hook failed");
            std::cout << "[BladeDarkCastPatch] action lookup hook failed" << std::endl;
            return;
        }
        if (!Memory::SetHook(true, &originalDispatch, reinterpret_cast<void*>(DispatchHook))) {
            const bool restored = Memory::SetHook(false, reinterpret_cast<void**>(&originalActionLookup),
                reinterpret_cast<void*>(ActionLookupHook));
            Log("dispatch hook failed; action rollback=%d", static_cast<int>(restored));
            std::cout << "[BladeDarkCastPatch] dispatch hook failed; action hook rollback="
                << (restored ? "ok" : "failed") << std::endl;
            return;
        }
        installed = true;
        Log("bridge installed: 22 active skills (13 melee / 8 buff / 1 movement)");
        std::cout << "[BladeDarkCastPatch] experimental bridge installed: "
            "22 active Blade Dark skills routed (13 melee / 8 buff / 1 movement); "
            "original skill IDs and native state/weapon/MP checks retained" << std::endl;
    }
}
