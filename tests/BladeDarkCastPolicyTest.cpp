#include "../ezorsia/BladeDarkCastPolicy.h"
#include <cassert>
#include <initializer_list>

int main() {
    using namespace BladeDarkCastPolicy;
    const int meleeSkills[] = {4301001, 4311002, 4311003, 4321001, 4321002,
        4331000, 4331003, 4331004, 4331005, 4341002, 4341003, 4341004, 4341005};
    const int buffSkills[] = {4301002, 4311001, 4321000, 4331002,
        4341000, 4341006, 4341007, 4341008};
    const int movementSkills[] = {4321003};
    for (int skill : meleeSkills) assert(GetRoute(skill) == Melee);
    for (int skill : buffSkills) assert(GetRoute(skill) == Buff);
    for (int skill : movementSkills) assert(GetRoute(skill) == Movement);

    // Existing jobs, the four passives and unknown IDs stay on the original path.
    for (int skill : {0, 4001334, 4201002, 2201001, 4300000, 4310000, 4330001,
            4340001, 4301999, 9999999}) {
        assert(GetRoute(skill) == Original);
    }

    // Logging bits are unique across all bridged skills.
    unsigned mask = 0;
    for (int skill : meleeSkills) {
        const int bit = LogBit(skill);
        assert(bit >= 0 && bit < 32);
        assert((mask & (1u << bit)) == 0);
        mask |= 1u << bit;
    }
    for (int skill : buffSkills) {
        const int bit = LogBit(skill);
        assert(bit >= 0 && bit < 32);
        assert((mask & (1u << bit)) == 0);
        mask |= 1u << bit;
    }
    for (int skill : movementSkills) {
        const int bit = LogBit(skill);
        assert(bit >= 0 && bit < 32);
        assert((mask & (1u << bit)) == 0);
        mask |= 1u << bit;
    }
    for (int skill : {0, 4300000, 9999999}) assert(LogBit(skill) == -1);

    // Buff actions are already registered and must resolve through the original mapper.
    assert(GetActionFallback(nullptr) == -1);
    for (const wchar_t* action : {L"", L"stabO1", L"alert", L"alert2", L"alert3",
            L"walk1", L"tripleStabExtra", L"triple", L"TripleStab"}) {
        assert(GetActionFallback(action) == -1);
    }

    // Dual-blade attack actions are missing from the v83 registry.
    for (const wchar_t* action : {L"tripleStab", L"fatalBlow", L"slashStorm1",
            L"slashStorm2", L"tornadoRush", L"flashBang", L"bloodyStorm",
            L"owlDead", L"upperStab", L"flyingAssaulter", L"finalCut",
            L"finalCutPrepare", L"monsterBombPrepare", L"monsterBombThrow",
            L"suddenRaid", L"chainAttack", L"chainPull"}) {
        assert(GetActionFallback(action) == 16);
    }
}
