#include "stdafx.h"
#include "SkillPointCheckPatch.h"
#include "Memory.h"
#include <cstring>
#include <iostream>

namespace SkillPointCheckPatch {
    namespace {
        //BeiDou.exe (image base 0x400000) 反汇编验证:
        //0x8ACF1A 是「技能加点时校验各转 SP 上限」的函数。
        //0x8AD006: skillId = [ebx]; jobPrefix = skillId / 10000
        //0x8AD016: jobPrefix % 100 == 0 -> 跳过检测(一转职业 100/200/...)
        //0x8AD02B: jobPrefix % 10 == 0 -> 0x8AD17F (0xdb6 "1转技能点不足")
        //0x8AD032: jobPrefix % 10 == 1 -> 0x8AD0E9 (0xdb5 "2转技能点不足")
        //0x8AD039: jobPrefix % 10 == 2 -> 0x8AD03F (0xdb7 "3转技能点不足")
        //          jobPrefix % 10 >= 3 -> 跳过检测
        //
        //每个分支先 movzx eax,al 取等级(0x47465d 解出的密文 byte)，再用写死的冒险家
        //基准算上限: 档0=1+3*(lv-30)，档1=1+3*(lv-70)，档2=3*(lv-119)。
        //双刀 430/431/432 与龙神 2210/2211/2212 正好落进这三档，但它们的 SP
        //起算等级不同，低等级时上限为负 -> 必然误报「X转技能点不足」。
        constexpr DWORD PATCH_TIER0 = 0x008AD200; // movzx eax,al; lea eax,[eax+eax*2-0x59] (7B)
        constexpr DWORD PATCH_TIER1 = 0x008AD155; // movzx eax,al; lea eax,[eax+eax*2-0xd1] (10B)
        constexpr DWORD PATCH_TIER2 = 0x008AD0AB; // movzx eax,al; sub eax,0x77; lea eax,[eax+eax*2] (9B)

        constexpr unsigned char TIER0_OLD[7] = {0x0f, 0xb6, 0xc0, 0x8d, 0x44, 0x40, 0xa7};
        constexpr unsigned char TIER1_OLD[10] = {0x0f, 0xb6, 0xc0, 0x8d, 0x84, 0x40, 0x2f, 0xff, 0xff, 0xff};
        constexpr unsigned char TIER2_OLD[9] = {0x0f, 0xb6, 0xc0, 0x83, 0xe8, 0x77, 0x8d, 0x04, 0x40};

        DWORD g_tier0Ret = PATCH_TIER0 + sizeof(TIER0_OLD);
        DWORD g_tier1Ret = PATCH_TIER1 + sizeof(TIER1_OLD);
        DWORD g_tier2Ret = PATCH_TIER2 + sizeof(TIER2_OLD);

        // 上限 = firstSp + 3*(level - base)。
        // 冒险家原版: 档0 1+3*(lv-30) / 档1 1+3*(lv-70) / 档2 3+3*(lv-120)=3*(lv-119)。
        // base 是该职业 SP 池的起算等级（通常与转职等级一致，双刀 430 例外：
        // 服务端 prepareBladeDarkJob 按 1+3*(lv-10) 补足，所以基准是 10）。
        struct SpRule { int job; int base; int firstSp; };
        static const SpRule RULES[] = {
            //冒险家一转（job%100==0，客户端不检测，仅记录）
            {100, 10, 1}, {200, 8, 1}, {300, 10, 1}, {400, 10, 1}, {500, 10, 1},
            //冒险家二转（job%10==0 -> 客户端档0）
            {110, 30, 1}, {120, 30, 1}, {130, 30, 1}, {210, 30, 1}, {220, 30, 1}, {230, 30, 1},
            {310, 30, 1}, {320, 30, 1}, {410, 30, 1}, {420, 30, 1}, {510, 30, 1}, {520, 30, 1},
            //冒险家三转（job%10==1 -> 客户端档1）
            {111, 70, 1}, {121, 70, 1}, {131, 70, 1}, {211, 70, 1}, {221, 70, 1}, {231, 70, 1},
            {311, 70, 1}, {321, 70, 1}, {411, 70, 1}, {421, 70, 1}, {511, 70, 1}, {521, 70, 1},
            //冒险家四转（job%10==2 -> 客户端档2）
            {112, 120, 3}, {122, 120, 3}, {132, 120, 3}, {212, 120, 3}, {222, 120, 3}, {232, 120, 3},
            {312, 120, 3}, {322, 120, 3}, {412, 120, 3}, {422, 120, 3}, {512, 120, 3}, {522, 120, 3},
            //GM/超级GM：900 会被客户端跳过，910 进入 tier0
            {910, 1, 3},
            //冒险家之外可能带 %10==1 技能前缀的基础职业；客户端只在 tier1 校验，给足避免低等级误报
            {2001, 1, 3},
            //骑士团
            {1100, 10, 1}, {1200, 10, 1}, {1300, 10, 1}, {1400, 10, 1}, {1500, 10, 1},
            {1110, 30, 1}, {1210, 30, 1}, {1310, 30, 1}, {1410, 30, 1}, {1510, 30, 1},
            {1111, 70, 1}, {1211, 70, 1}, {1311, 70, 1}, {1411, 70, 1}, {1511, 70, 1},
            {1112, 120, 3}, {1212, 120, 3}, {1312, 120, 3}, {1412, 120, 3}, {1512, 120, 3},
            //战神
            {2100, 10, 1}, {2110, 30, 1}, {2111, 70, 1}, {2112, 120, 3},
            //龙神：孵化 10，各阶段 20/30/40/50/60/80/100/120/160；每阶段独立 SP 池送 3 点。
            //只有 2210(%10=0)/2211(%10=1)/2212(%10=2) 会进入客户端检测，其余阶段 %10>=3 直接跳过。
            {2200, 10, 3}, {2210, 20, 3}, {2211, 30, 3}, {2212, 40, 3},
            {2213, 50, 3}, {2214, 60, 3}, {2215, 80, 3}, {2216, 100, 3}, {2217, 120, 3}, {2218, 160, 3},
            //暗影双刀：20/30/55/70/120 成长，但 430-434 共用 remainingSp[0]，
            //服务端 prepareBladeDarkJob 按 1+3*(lv-10) 补点。三档统一按 10 起算，
            //否则把全部 SP 投进 431/432 技能时客户端会误报。433/434 的 %10>=3 本就不检测。
            {430, 10, 1}, {431, 10, 1}, {432, 10, 1}, {433, 10, 1}, {434, 10, 1},
        };

        static const SpRule DEFAULT_RULES[3] = {{0, 30, 1}, {0, 70, 1}, {0, 120, 3}};

        void Report(const char* name, const char* state) {
            std::cout << "[SkillPointCheckPatch] " << name << ": " << state << std::endl;
        }

        bool BytesMatch(DWORD addr, const unsigned char* expected, size_t count) {
            return std::memcmp(reinterpret_cast<const void*>(addr), expected, count) == 0;
        }

        bool AllNop(DWORD addr, size_t count) {
            const unsigned char* p = reinterpret_cast<const unsigned char*>(addr);
            for (size_t i = 0; i < count; ++i) {
                if (p[i] != 0x90) return false;
            }
            return true;
        }
    }

    //cdecl: 栈自右向左压 jobPrefix, tier, level。
    extern "C" int __cdecl SpCheck_CalcLimit(int jobPrefix, int tier, int level) {
        SpRule rule = DEFAULT_RULES[tier];
        for (const auto& entry : RULES) {
            if (entry.job == jobPrefix) {
                rule = entry;
                break;
            }
        }
        int limit = rule.firstSp + 3 * (level - rule.base);
        return limit > 0 ? limit : 0;
    }

    namespace {
        //cave 进入时 eax = 0x47465d 返回值，只有 al 有效（等级）。
        //覆盖的指令含 movzx eax,al，必须在 cave 里重做。
        //[ebp-4] 在 0x8ACFEB 被写成当前技能对象，[skill] 是 skillId。
        //栈: push ecx / push edx 保存现场；push level / push tier / push jobPrefix -> call(cdecl) -> add esp,12 -> pop edx / pop ecx。
        __declspec(naked) void Tier0Cave() {
            __asm {
                push ecx                          ; 0x47465d 返回值后 ecx/edx 仍被原流程使用
                push edx
                movzx eax, al
                push eax                          ; level (arg3)
                push 0                            ; tier  (arg2)
                mov ecx, dword ptr [ebp-4]        ; 当前技能对象
                mov edx, dword ptr [ecx]          ; skillId
                mov eax, edx
                xor edx, edx
                mov ecx, 10000
                div ecx                           ; eax = jobPrefix
                push eax                          ; jobPrefix (arg1)
                call SpCheck_CalcLimit
                add esp, 12
                pop edx
                pop ecx
                jmp dword ptr [g_tier0Ret]
            }
        }

        __declspec(naked) void Tier1Cave() {
            __asm {
                push ecx                          ; 0x47465d 返回值后 ecx/edx 仍被原流程使用
                push edx
                movzx eax, al
                push eax
                push 1
                mov ecx, dword ptr [ebp-4]
                mov edx, dword ptr [ecx]
                mov eax, edx
                xor edx, edx
                mov ecx, 10000
                div ecx
                push eax
                call SpCheck_CalcLimit
                add esp, 12
                pop edx
                pop ecx
                jmp dword ptr [g_tier1Ret]
            }
        }

        __declspec(naked) void Tier2Cave() {
            __asm {
                push ecx                          ; 0x47465d 返回值后 ecx/edx 仍被原流程使用
                push edx
                movzx eax, al
                push eax
                push 2
                mov ecx, dword ptr [ebp-4]
                mov edx, dword ptr [ecx]
                mov eax, edx
                xor edx, edx
                mov ecx, 10000
                div ecx
                push eax
                call SpCheck_CalcLimit
                add esp, 12
                pop edx
                pop ecx
                jmp dword ptr [g_tier2Ret]
            }
        }
    }

    void Install(bool enable) {
        if (!enable) {
            Report("disabled", "by config.ini, original 30/70/120 caps kept");
            return;
        }

        struct Site {
            DWORD addr;
            const unsigned char* oldBytes;
            size_t oldLen;
            void* cave;
            const char* name;
        };
        const Site sites[] = {
            {PATCH_TIER0, TIER0_OLD, sizeof(TIER0_OLD), reinterpret_cast<void*>(Tier0Cave), "tier0 (1转提示)"},
            {PATCH_TIER1, TIER1_OLD, sizeof(TIER1_OLD), reinterpret_cast<void*>(Tier1Cave), "tier1 (2转提示)"},
            {PATCH_TIER2, TIER2_OLD, sizeof(TIER2_OLD), reinterpret_cast<void*>(Tier2Cave), "tier2 (3转提示)"},
        };

        for (const auto& site : sites) {
            if (BytesMatch(site.addr, site.oldBytes, site.oldLen)) {
                Memory::CodeCave(site.cave, site.addr, static_cast<int>(site.oldLen));
                Report(site.name, "patched");
            } else if (AllNop(site.addr, site.oldLen)) {
                Report(site.name, "already patched");
            } else {
                Report(site.name, "SKIPPED: unexpected bytes (wrong EXE?)");
            }
        }
    }
}
