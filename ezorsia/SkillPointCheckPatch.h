#pragma once

namespace SkillPointCheckPatch {
    // 适配客户端「X转技能点不足」检测中各职业的转职等级。
    // enable=true: 用职业转职等级表计算 SP 上限（冒险家保持原版行为）。
    // enable=false: 保留客户端原样（冒险家 30/70/120 基准，双刀/龙神会误报）。
    void Install(bool enable);
}
