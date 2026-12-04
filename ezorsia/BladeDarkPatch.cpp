#include "stdafx.h"
#include "BladeDarkPatch.h"
#include "Memory.h"
#include <cstring>
#include <iostream>

namespace BladeDarkPatch {
    namespace {
        // 已在 BeiDou.exe（image base 0x400000）上反汇编验证：
        // 0x00BE2C68 是技能窗口页签数量的 int，原值 5。
        // 0x8AD5A2 用 index < 此值决定页签是否可用。
        // 434 的页为 0/400/430/431/432/433/434，共 7 页。
        constexpr DWORD SKILL_TAB_ADDR = 0x00BE2C68;
        constexpr DWORD TAB_OLD = 5;
        constexpr DWORD TAB_EVAN = 6;
        constexpr DWORD TAB_NEW = 7;

        constexpr DWORD JOB_NAME_ADDR = 0x004A77EF;
        constexpr unsigned char JOB_NAME_ENTRY[] = {
            0xB8, 0x70, 0x27, 0xA8, 0x00, 0xE8, 0x9F, 0x93, 0x5B, 0x00
        };
        constexpr int FIRST_BLADE_DARK_JOB = 430;
        constexpr const char* BLADE_DARK_JOB_NAMES[] = {
            "\xBC\xFB\xCF\xB0\xB5\xB6\xBF\xCD", // 见习刀客
            "\xCB\xAB\xB5\xB6\xBF\xCD",         // 双刀客
            "\xCB\xAB\xB5\xB6\xCF\xC0",         // 双刀侠
            "\xD1\xAA\xB5\xB6",                 // 血刀
            "\xB0\xB5\xD3\xB0\xCB\xAB\xB5\xB6"  // 暗影双刀
        };

        using GetJobName = const char* (__cdecl*)(int);
        GetJobName originalGetJobName = reinterpret_cast<GetJobName>(JOB_NAME_ADDR);

        const char* __cdecl GetJobNameHook(int jobId) {
            constexpr int jobCount = sizeof(BLADE_DARK_JOB_NAMES) / sizeof(BLADE_DARK_JOB_NAMES[0]);
            if (jobId >= FIRST_BLADE_DARK_JOB && jobId < FIRST_BLADE_DARK_JOB + jobCount) {
                return BLADE_DARK_JOB_NAMES[jobId - FIRST_BLADE_DARK_JOB];
            }
            return originalGetJobName(jobId);
        }

        void Report(const char* name, const char* state) {
            std::cout << "[BladeDarkPatch] " << name << ": " << state << std::endl;
        }
    }

    void Install(bool enable) {
        if (!enable) {
            Report("disabled", "by config.ini, no memory patched");
            return;
        }

        // 0x4A8C4F 以职业名查找结果判定职业是否存在，再按职业 ID 生成技能分页。
        if (std::memcmp(reinterpret_cast<const void*>(JOB_NAME_ADDR), JOB_NAME_ENTRY, sizeof(JOB_NAME_ENTRY)) != 0) {
            Report("job name lookup", "SKIPPED: unexpected bytes (wrong EXE or already hooked)");
            return;
        }
        if (!Memory::SetHook(true, reinterpret_cast<void**>(&originalGetJobName),
                reinterpret_cast<void*>(GetJobNameHook))) {
            Report("job name lookup", "hook failed");
            return;
        }
        Report("job name lookup", "registered jobs 430-434");

        const DWORD tab = *reinterpret_cast<const DWORD*>(SKILL_TAB_ADDR);
        if (tab == TAB_OLD || tab == TAB_EVAN) {
            Memory::WriteInt(SKILL_TAB_ADDR, TAB_NEW);
            Report("skill tab count", "5/6 -> 7 at 0xBE2C68");
        } else if (tab == TAB_NEW) {
            Report("skill tab count", "already 7");
        } else {
            Report("skill tab count", "SKIPPED: unexpected value (wrong EXE?)");
        }
    }
}
