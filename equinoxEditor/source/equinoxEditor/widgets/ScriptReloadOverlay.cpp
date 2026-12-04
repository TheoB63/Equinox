#include "eqnepch.h"
#include "equinoxEditor/widgets/ScriptReloadOverlay.h"

#include "equinoxEditor/Editor.h"
#include "equinoxEditor/EditorColors.h"
#include "equinoxEditor/widgets/Icons.h"
#include "equinox/resources/FileSystem.h"
#include "equinox/scripting/ScriptEngine.h"



#include <cmath>
#include <cstdio>

namespace Equinox
{
    namespace
    {
        constexpr float k_SuccessDisplayDuration = 3.2f;
        constexpr float k_SuccessFadeDuration    = 0.8f;

        ImU32 ColorWithAlpha(const ImVec4& col, float alphaScale)
        {
            return ImGui::ColorConvertFloat4ToU32({
                col.x, col.y, col.z, std::clamp(col.w * alphaScale, 0.0f, 1.0f)
            });
        }

        // Smooth vector arc spinner (Unity / Rider style) drawn directly via ImDrawList
        void DrawSpinner(ImDrawList* drawList, ImVec2 center, float radius, float thickness, ImU32 color)
        {
            const float time = static_cast<float>(ImGui::GetTime());
            const int numSegments = 28;
            const float startAngle = time * 5.8f;
            const float sweep = 1.6f + 2.4f * (0.5f + 0.5f * std::sin(time * 3.4f));

            drawList->PathClear();
            drawList->PathArcTo(center, radius, startAngle, startAngle + sweep, numSegments);
            drawList->PathStroke(color, 0, thickness);
        }
    }

    void ScriptReloadOverlay::Draw()
    {
        if (!FileSystem::HasProject())
            return;

        DrawFloatingToast();
    }

    void ScriptReloadOverlay::DrawFloatingToast()
    {
        const ScriptStatusSnapshot snap = ScriptEngine::GetStatusSnapshot();

        // Reset dismissal whenever a new compile starts
        if (snap.State == ScriptBuildState::Compiling)
            s_ErrorDismissed = false;

        bool visible = false;
        float alpha = 1.0f;

        if (snap.State == ScriptBuildState::Compiling)
        {
            visible = true;
        }
        else if (snap.State == ScriptBuildState::Succeeded)
        {
            if (snap.SecondsSinceCompletion < k_SuccessDisplayDuration)
            {
                visible = true;
                const float remaining = k_SuccessDisplayDuration - snap.SecondsSinceCompletion;
                if (remaining < k_SuccessFadeDuration)
                    alpha = std::clamp(remaining / k_SuccessFadeDuration, 0.0f, 1.0f);
            }
        }
        else if (snap.State == ScriptBuildState::Failed && !s_ErrorDismissed)
        {
            visible = true;
        }

        if (!visible)
            return;

        char titleBuf[128]{};
        char subBuf[160]{};
        ImVec4 accentColor = EditorColors::InfoBlue;
        const char* statusIcon = ICON_FA_CODE;

        if (snap.State == ScriptBuildState::Compiling)
        {
            std::snprintf(titleBuf, sizeof(titleBuf), "Compiling C++ Scripts...");
            std::snprintf(subBuf, sizeof(subBuf), "MSBuild x64  •  %.1fs", snap.ElapsedSeconds);
            accentColor = EditorColors::InfoBlue;
        }
        else if (snap.State == ScriptBuildState::Succeeded)
        {
            const u32 warns = snap.GetWarningCount();
            std::snprintf(titleBuf, sizeof(titleBuf), "Scripts Reloaded");
            if (warns > 0)
                std::snprintf(subBuf, sizeof(subBuf), "%.2fs  •  %u active  •  %u warning(s)",
                              snap.ElapsedSeconds, snap.LoadedScriptCount, warns);
            else
                std::snprintf(subBuf, sizeof(subBuf), "%.2fs  •  %u script(s) active",
                              snap.ElapsedSeconds, snap.LoadedScriptCount);
            accentColor = EditorColors::SuccessGreen;
            statusIcon = ICON_FA_CIRCLE_CHECK;
        }
        else // Failed
        {
            const u32 errs = snap.GetErrorCount();
            std::snprintf(titleBuf, sizeof(titleBuf), "Script Build Failed (%u error%s)",
                          errs, errs == 1 ? "" : "s");
            std::snprintf(subBuf, sizeof(subBuf), "Check console for errors  •  Ctrl+R to retry");
            accentColor = EditorColors::ErrorRed;
            statusIcon = ICON_FA_TRIANGLE_EXCLAMATION;
        }

        if (ImFont* mainFont = Editor::GetMainFont())
            ImGui::PushFont(mainFont);

        const ImVec2 titleSize = ImGui::CalcTextSize(titleBuf);
        const ImVec2 subSize   = ImGui::CalcTextSize(subBuf);
        const float iconAreaW  = 34.0f;
        const float padX       = 14.0f;
        const float padY       = 10.0f;
        const float cardW      = std::max(titleSize.x, subSize.x) + iconAreaW + padX * 2.5f;
        const float cardH      = titleSize.y + subSize.y + padY * 2.0f + 4.0f;

        ImGuiViewport* vp = ImGui::GetMainViewport();
        const float margin = 18.0f;
        const ImVec2 pos = {
            vp->WorkPos.x + vp->WorkSize.x - cardW - margin,
            vp->WorkPos.y + vp->WorkSize.y - cardH - margin
        };

        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ cardW, cardH }, ImGuiCond_Always);
        ImGui::SetNextWindowViewport(vp->ID);
        ImGui::SetNextWindowBgAlpha(0.0f);

        ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoDocking |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav |
            ImGuiWindowFlags_NoMove;

        if (snap.State == ScriptBuildState::Compiling)
            flags |= ImGuiWindowFlags_NoInputs;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

        if (ImGui::Begin("##ScriptReloadToast", nullptr, flags))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 pMin = pos;
            const ImVec2 pMax = { pos.x + cardW, pos.y + cardH };

            // Drop shadow + card background + accent border
            dl->AddRectFilled(
                { pMin.x + 2.0f, pMin.y + 3.0f },
                { pMax.x + 2.0f, pMax.y + 3.0f },
                IM_COL32(0, 0, 0, static_cast<int>(110 * alpha)),
                8.0f);

            dl->AddRectFilled(
                pMin, pMax,
                IM_COL32(24, 26, 31, static_cast<int>(242 * alpha)),
                8.0f);

            dl->AddRect(
                pMin, pMax,
                ColorWithAlpha(accentColor, 0.85f * alpha),
                8.0f, 0, 1.5f);

            // Left accent bar
            dl->AddRectFilled(
                { pMin.x, pMin.y + 6.0f },
                { pMin.x + 3.5f, pMax.y - 6.0f },
                ColorWithAlpha(accentColor, alpha),
                2.0f);

            const ImVec2 iconCenter = { pMin.x + padX + 12.0f, (pMin.y + pMax.y) * 0.5f };

            if (snap.State == ScriptBuildState::Compiling)
            {
                // Subtle background ring + animated rotating arc
                dl->AddCircle(iconCenter, 9.5f, IM_COL32(90, 110, 140, static_cast<int>(70 * alpha)), 24, 2.2f);
                DrawSpinner(dl, iconCenter, 9.5f, 2.4f, ColorWithAlpha(accentColor, alpha));

                // Animated shimmer bar at bottom of toast
                const float t = std::fmod(static_cast<float>(ImGui::GetTime()) * 1.35f, 1.0f);
                const float barW = cardW * 0.35f;
                const float barStart = pMin.x + (cardW - barW) * (0.5f + 0.5f * std::sin(t * 6.2831853f));
                dl->AddLine(
                    { barStart, pMax.y - 1.5f },
                    { barStart + barW, pMax.y - 1.5f },
                    ColorWithAlpha(accentColor, alpha),
                    2.0f);
            }
            else
            {
                if (ImFont* faFont = Editor::GetFASolid())
                {
                    const ImVec2 glyphSize = faFont->CalcTextSizeA(faFont->FontSize, FLT_MAX, 0.0f, statusIcon);
                    dl->AddText(
                        faFont,
                        faFont->FontSize,
                        { iconCenter.x - glyphSize.x * 0.5f, iconCenter.y - glyphSize.y * 0.5f },
                        ColorWithAlpha(accentColor, alpha),
                        statusIcon);
                }
            }

            // Title & subtitle text
            const float textX = pMin.x + padX + iconAreaW;
            dl->AddText(
                { textX, pMin.y + padY },
                IM_COL32(235, 238, 245, static_cast<int>(255 * alpha)),
                titleBuf);

            dl->AddText(
                { textX, pMin.y + padY + titleSize.y + 3.0f },
                IM_COL32(160, 166, 178, static_cast<int>(240 * alpha)),
                subBuf);

            // Click interaction when Succeeded or Failed
            if (snap.State != ScriptBuildState::Compiling)
            {
                ImGui::InvisibleButton("##ToastHitbox", { cardW, cardH });
                if (ImGui::IsItemHovered())
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
                    s_ErrorDismissed = true;
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && snap.State == ScriptBuildState::Failed)
                    s_ErrorDismissed = true;
            }
        }
        ImGui::End();

        ImGui::PopStyleVar(2);
        if (Editor::GetMainFont())
            ImGui::PopFont();
    }
}
