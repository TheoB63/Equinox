#pragma once

namespace Equinox
{
    // Unity-style bottom-right script compilation
    class ScriptReloadOverlay
    {
    public:
        // Draw floating bottom-right status toast (spinner while compiling, green badge
        // on success with smooth fade-out, red badge on failure
        static void Draw();

    private:
        static void DrawFloatingToast();

        static inline bool s_ErrorDismissed = false;
    };
}
