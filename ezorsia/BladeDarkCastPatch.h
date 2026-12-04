#pragma once

namespace BladeDarkCastPatch {
    // Both switches are logged separately because the bridge requires the
    // job-name/tab patch to be active as well.
    void Install(bool bladeDarkPatch, bool bladeDarkCastPatch);
}
