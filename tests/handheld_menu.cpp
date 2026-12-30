// The handheld's own page of settings and the frame around the focused button
// (src/runtime/handheld_menu.h), in ImGui frames nothing draws; with a file's
// name, the page is drawn into it (a PPM).
#include "runtime/handheld_menu.h"
#include "ui/draw_raster.h"

#include <imgui.h>

#include <cstdio>
#include <string>
#include <utility>

using mscharged::runtime::HandheldMenu;

namespace {
int failures = 0, checks = 0;
void Check(bool ok, const std::string& what)
{
    ++checks;
    if (ok) return;
    ++failures;
    std::fprintf(stderr, "handheld_menu: %s\n", what.c_str());
}
}

int main(int argc, char** argv)
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {640.0f, 480.0f};
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad; // as MenuInput::Capture
    ImFont* font = io.Fonts->AddFontFromFileTTF(MSCHARGED_TEST_FONT, 24.0f);
    mscharged::ui::Picture atlas;
    unsigned char* pixels = nullptr;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &atlas.width, &atlas.height);
    atlas.rgba.assign(pixels, pixels + std::size_t(atlas.width) * atlas.height * 4);
    io.Fonts->SetTexID(mscharged::ui::PictureTexture(atlas));
    HandheldMenu menu;
    const auto page = [&](const std::string& language) {
        const bool de = language == "de";
        menu.SetPage("RECHARGED", {{"Cel shading", de ? "AN" : "ON"},
                                   {de ? "Umrisse" : "Outlines", de ? "AN" : "ON"},
                                   {de ? "Umrissstärke" : "Outline thickness", "100%"},
                                   {de ? "Einfache Texturen" : "Simple textures", de ? "AN" : "ON"},
                                   {de ? "Auflösung im Spiel" : "Match resolution", de ? "Voll" : "Full"},
                                   {de ? "Eine sehr lange Beschriftung, die sonst in den Wert liefe" : "Performance numbers",
                                    de ? "AUS" : "OFF"},
                                   {"Back to the game", {}}, {"QUIT RECHARGED", {}}},
                     "D-pad: choose and change   A: next   B: back");
    };
    const auto frame = [&](ImGuiKey key = ImGuiKey_None, const char* file = nullptr) {
        if (key != ImGuiKey_None) io.AddKeyEvent(key, true);
        ImGui::NewFrame();
        ImDrawList* list = ImGui::GetForegroundDrawList();
        menu.Draw(list, font, {0, 0, 640, 480});
        ImGui::Render();
        if (file)
            if (FILE* out = std::fopen(file, "wb")) {
                const auto drawn = mscharged::ui::Rasterize(*list, 640, 480);
                std::fprintf(out, "P6\n640 480\n255\n");
                for (std::size_t n = 0; n < drawn.rgba.size(); n += 4) {
                    const int alpha = drawn.rgba[n + 3];
                    for (int c = 0; c < 3; ++c)
                        std::fputc((drawn.rgba[n + c] * alpha + (c == 1 ? 120 : 60) * (255 - alpha)) / 255, out);
                }
                std::fclose(out);
            }
        if (key != ImGuiKey_None) {
            io.AddKeyEvent(key, false);
            ImGui::NewFrame();
            ImGui::EndFrame();
        }
    };
    page("en");
    frame(ImGuiKey_GamepadFaceDown);
    Check(menu.LastPlaced().empty() && !menu.TakeChange(), "A closed page draws or takes a button");
    menu.Open();
    for (const char* language : {"en", "de"}) {
        page(language);
        frame();
        Check(menu.LastPlaced().size() == 8, "Not every item is drawn");
        for (std::size_t n = 0; n < menu.LastPlaced().size(); ++n) {
            const auto& at = menu.LastPlaced()[n];
            Check(at.label_right - at.label_left > 40 && at.label_left > 0, "An item without its label");
            Check(n >= 6 || at.label_right < at.value_left, "A label runs into its value");
            Check(at.value_right < 640, "A value off the picture");
        }
    }
    page("en");
    using Change = std::pair<int, int>;
    frame(ImGuiKey_GamepadDpadDown);
    frame(ImGuiKey_GamepadDpadDown);
    Check(!menu.TakeChange(), "Moving changes something");
    frame(ImGuiKey_GamepadDpadRight);
    Check(menu.TakeChange() == Change(2, 1), "Right does not raise the thickness");
    Check(!menu.TakeChange(), "A change told twice");
    frame(ImGuiKey_GamepadDpadLeft);
    Check(menu.TakeChange() == Change(2, -1), "Left does not lower it");
    frame(ImGuiKey_GamepadFaceDown);
    Check(menu.TakeChange() == Change(2, 0), "A does not press the item");
    frame(ImGuiKey_None, argc > 1 ? argv[1] : nullptr);
    for (int n = 0; n < 3; ++n) frame(ImGuiKey_GamepadDpadUp); // round the top
    frame(ImGuiKey_GamepadDpadRight);
    Check(!menu.TakeChange(), "Right presses a button without a value");
    frame(ImGuiKey_GamepadFaceDown);
    Check(menu.TakeChange() == Change(7, 0), "Up does not go round to the last item");
    Check(!menu.TakeBack(), "Back without B");
    frame(ImGuiKey_GamepadFaceRight);
    Check(menu.TakeBack() && !menu.TakeBack(), "B is not back, once");

    ChargedMenuSnapshot game{};
    game.fe_height = 448, game.fe_width = 640;
    Check(!mscharged::runtime::MenuFocusShown(game), "A focus without one");
    game.focus[0].shown = 1;
    const float x[4] = {-110, -110, -10, -10}, y[4] = {60, 20, 20, 60};
    for (int n = 0; n < 4; ++n) game.focus[0].x[n] = x[n], game.focus[0].y[n] = y[n];
    Check(mscharged::runtime::MenuFocusShown(game), "The focus is not seen");
    ImGui::NewFrame();
    ImDrawList* list = ImGui::GetForegroundDrawList();
    mscharged::runtime::DrawMenuFocus(list, game, {0, 0, 640, 480}, 0.0);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (const auto& vertex : list->VtxBuffer) {
        x0 = std::min(x0, vertex.pos.x), x1 = std::max(x1, vertex.pos.x);
        y0 = std::min(y0, vertex.pos.y), y1 = std::max(y1, vertex.pos.y);
    }
    ImGui::Render();
    // The button is at 210..310 across and 176..219 down on this picture.
    Check(x0 > 195 && x0 < 210 && x1 > 310 && x1 < 325 && y0 > 160 && y0 < 176 && y1 > 218 && y1 < 235,
          "The frame is not around the button");
    if (failures) return 1;
    std::printf("Handheld menu: %d checks passed\n", checks);
    return 0;
}
