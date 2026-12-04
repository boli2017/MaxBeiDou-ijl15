#pragma once

namespace BladeDarkCastPolicy {
    enum Route {
        Original = 0,
        Melee = 1,
        Buff = 2,
        Movement = 3
    };

    // Route every active Blade Dark skill (430-434) into an existing v83
    // handler. The four passives (4300000, 4310000, 4330001, 4340001)
    // must stay on the original path.
    inline Route GetRoute(int skillId) {
        switch (skillId) {
        // Close-range attack packets -> native melee branch at 0x9690AE.
        case 4301001: // Triple Stab
        case 4311002: // Fatal Blow
        case 4311003: // Slash Storm
        case 4321001: // Tornado Rush (attack)
        case 4321002: // Flash Bang
        case 4331000: // Bloody Storm
        case 4331003: // Death Owl
        case 4331004: // Upper Stab
        case 4331005: // Flying Assaulter
        case 4341002: // Final Cut
        case 4341003: // Monster Bomb
        case 4341004: // Sudden Raid
        case 4341005: // Chain Attack
            return Melee;

        // Self-state / buff packets -> native buff branch at 0x969275.
        case 4301002: // Dual Blade Booster
        case 4311001: // Shadow Agility
        case 4321000: // Tornado Rush (start)
        case 4331002: // Mirror Image
        case 4341000: // Maple Warrior
        case 4341006: // Puppet Summon
        case 4341007: // Thorns
        case 4341008: // Hero's Will
            return Buff;

        // Movement/flash-jump packets -> native dash branch at 0x9691AC.
        // Buff routing only plays the sound and never produces a jump.
        case 4321003: // Shadow Dash
            return Movement;

        default:
            return Original;
        }
    }

    // Stable bit index for one-time "first dispatch" logging (0..21).
    // Returns -1 for skills that are not bridged.
    inline int LogBit(int skillId) {
        switch (skillId) {
        case 4301001: return 0;
        case 4301002: return 1;
        case 4311001: return 2;
        case 4311002: return 3;
        case 4311003: return 4;
        case 4321000: return 5;
        case 4321001: return 6;
        case 4321002: return 7;
        case 4321003: return 8;
        case 4331000: return 9;
        case 4331002: return 10;
        case 4331003: return 11;
        case 4331004: return 12;
        case 4331005: return 13;
        case 4341000: return 14;
        case 4341002: return 15;
        case 4341003: return 16;
        case 4341004: return 17;
        case 4341005: return 18;
        case 4341006: return 19;
        case 4341007: return 20;
        case 4341008: return 21;
        default: return -1;
        }
    }

    inline bool SameAction(const wchar_t* left, const wchar_t* right) {
        if (!left || !right) return false;
        while (*left && *left == *right) {
            ++left;
            ++right;
        }
        return *left == *right;
    }

    // All dual-blade attack actions are absent from the v83 action registry.
    // Fall back to the registered stabO1 (index 16) only for those names.
    // Buff actions already registered (alert/alert2/alert3) return -1 so the
    // original mapper resolves them to their real indices.
    inline int GetActionFallback(const wchar_t* name) {
        if (!name) return -1;
        if (SameAction(name, L"tripleStab") || SameAction(name, L"fatalBlow")
            || SameAction(name, L"slashStorm1") || SameAction(name, L"slashStorm2")
            || SameAction(name, L"tornadoRush") || SameAction(name, L"flashBang")
            || SameAction(name, L"bloodyStorm") || SameAction(name, L"owlDead")
            || SameAction(name, L"upperStab") || SameAction(name, L"flyingAssaulter")
            || SameAction(name, L"finalCut") || SameAction(name, L"finalCutPrepare")
            || SameAction(name, L"monsterBombPrepare") || SameAction(name, L"monsterBombThrow")
            || SameAction(name, L"suddenRaid") || SameAction(name, L"chainAttack")
            || SameAction(name, L"chainPull")) {
            return 16;
        }
        return -1;
    }
}
