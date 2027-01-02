/* The layout of the Batch Spoofer tab read back from what a frame drew. A headless ImGui
   context clips nothing: the vertices of the draw lists are what a window would show, cut off
   at its edge by the renderer. So the frame of the main window (UiRoot, at the size of the
   display) is searched for ink below the tab bar: the quads of the glyphs, the filled shapes of
   the inputs. The tab is drawn into that window, and the window keeps 16 px between its border
   and its content (CODE-29); before it did, whatever ended at the edge of the content ended on
   the border: that is how the labels of the "Metadata variation" block came to touch it, and
   the hint under "Base time" followed its field at the plain row spacing, under a field as wide
   as the window. A glyph is identified by the texture coordinates of its quad, which gives a
   line its text and the exact top of its line box; so the lines of the block are told from the
   rest of the tab by their text, from the title of the block to the title of the section after
   it. The frames of CI (gui-first-frame) show the same under Xvfb; here it is a number, at
   window sizes CI never opens. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/ui/appearance.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/panels/appearance_panel.hpp>
#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/ui/panels/presets_panel.hpp>
#include <aw/spoofiq/ui/ui.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using aw::spoofiq::tests::support::ScopedEnv;
using aw::spoofiq::tests::support::TempDir;
using aw::spoofiq::ui::BatchSpooferPanel;

/* A window size, with the UI scale the Appearance tab can give its text. */
struct Case {
    const char* name;
    float width;
    float height;
    float ui_scale;
};

/* A line of text as drawn: the code points of its glyphs, spaces left out (they draw nothing),
   and its line box: a line of the font tall, as wide as the ink. */
struct TextLine {
    std::vector<unsigned int> text;
    ImRect box;
    ImU32 color = 0;
};

struct Glyph {
    ImRect quad;
    const ImFontGlyph* glyph;
    ImU32 color;
};

/* One triangle of the frame, by what its texture coordinates sample. */
struct Shape {
    ImRect rect;
    ImVec2 uv; // of the first corner
    ImU32 color;
    bool filled; // the white pixel: the background of a frame, of a button, of a grabber
    bool text;   // the font: a glyph, by its upper triangle
};

/* What the frame drew below the tab bar: everything, and the "Metadata variation" block. */
struct Ink {
    ImRect all{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX}; // the content of the tab, anti-aliased lines left out
    ImRect block{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    float text_min_x = FLT_MAX; // the glyphs of the block
    float text_max_x = -FLT_MAX;
    int undecoded = 0;           // glyph quads whose place in the font texture was not found
    std::vector<ImRect> frames;  // one row of input frames of the block at a time (a field, a slider, a checkbox)
    std::vector<TextLine> lines; // the lines of text of the block, top to bottom
    std::vector<TextLine> hints; // those among them in the color of a hint
};

bool intersects(const ImRect& a, const ImRect& b) {
    return a.Min.x < b.Max.x && b.Min.x < a.Max.x && a.Min.y < b.Max.y && b.Min.y < a.Max.y;
}

/* The lower edge of the bar of the main window's tabs, where the content of the tabs begins
   (`lower`), or its upper one, below which the header of the application is drawn. The bar is
   UiRoot's, not the tab's: at a width its four tabs do not fit, it scrolls them, and its arrows
   end on the edge of the content. Without a bar in the window: the top of its work rect. */
float tab_bar_edge(const ImGuiWindow& main, bool lower) {
    ImGuiContext& g = *GImGui;
    float edge = main.WorkRect.Min.y;
    for (int n = 0; n < g.TabBars.GetMapSize(); ++n) {
        const ImGuiTabBar* bar = g.TabBars.TryGetMapData(n);
        if (bar != nullptr && bar->Window == &main) {
            edge = lower ? bar->BarRect.Max.y : bar->BarRect.Min.y;
        }
    }
    return edge;
}

float tab_content_top(const ImGuiWindow& main) {
    return tab_bar_edge(main, true);
}

float tab_bar_top(const ImGuiWindow& main) {
    return tab_bar_edge(main, false);
}

/* The triangles the frame drew in the main window and its children below `top`. A headless
   context has no renderer, so nothing is cut off yet: an item that does not fit the window
   ends beyond its edge here. By the texture coordinates of its corners: a filled shape samples
   the white pixel, an anti-aliased line (a separator, the line under the tabs) the line
   texture, a glyph the font. Lines run from edge to edge by design and end, anti-aliased, half
   a pixel beyond each end: they are left out. A glyph is two triangles, and its upper one
   spans the whole quad: it stands for both. The background of the window is left out as well:
   Begin() fills the window from border to border with it, whatever padding the window has, and
   it is no content of the tab. Neither is the scrollbar of the window, which is there when a
   tab is taller than the window. */
std::vector<Shape> shapes_of(ImGuiWindow& main, float top) {
    ImGuiContext& g = *GImGui;
    const ImVec2 white = main.DrawList->_Data->TexUvWhitePixel;
    const ImU32 background_color = ImGui::GetColorU32(ImGuiCol_WindowBg);
    const ImRect scrollbar = main.ScrollbarY ? ImGui::GetWindowScrollbarRect(&main, ImGuiAxis_Y) : ImRect();
    /* The piece of the font texture that the anti-aliased lines sample, a texel larger on every side. */
    ImRect line_texture{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (int n = 0; n < IM_DRAWLIST_TEX_LINES_WIDTH_MAX + 2; ++n) {
        const ImVec4& row = main.DrawList->_Data->TexUvLines[n];
        line_texture.Min.x = std::min(line_texture.Min.x, std::min(row.x, row.z));
        line_texture.Max.x = std::max(line_texture.Max.x, std::max(row.x, row.z));
        line_texture.Min.y = std::min(line_texture.Min.y, row.y);
        line_texture.Max.y = std::max(line_texture.Max.y, row.y);
    }
    line_texture.Expand(
        ImVec2(2.0f / static_cast<float>(g.IO.Fonts->TexWidth), 2.0f / static_cast<float>(g.IO.Fonts->TexHeight)));

    std::vector<Shape> shapes;
    for (ImGuiWindow* window : g.Windows) {
        /* WasActive is only updated by the next NewFrame(): the frame just rendered is LastFrameActive. */
        if (window->LastFrameActive != g.FrameCount || (window != &main && window->RootWindow != &main)) {
            continue;
        }
        const ImDrawList* draw = window->DrawList;
        for (const ImDrawCmd& command : draw->CmdBuffer) {
            if (command.UserCallback != nullptr) {
                continue;
            }
            for (unsigned int i = 0; i < command.ElemCount; i += 3) {
                const ImDrawVert* corner[3];
                for (int k = 0; k < 3; ++k) {
                    const int index =
                        static_cast<int>(command.IdxOffset) + static_cast<int>(i + static_cast<unsigned int>(k));
                    corner[k] = &draw->VtxBuffer[static_cast<int>(command.VtxOffset) + draw->IdxBuffer[index]];
                }
                /* The transparent half-pixel of an anti-aliased edge is no shape of its own. */
                const bool fringe = (corner[0]->col & IM_COL32_A_MASK) == 0;
                ImRect rect{corner[0]->pos, corner[0]->pos};
                for (int k = 1; k < 3; ++k) {
                    rect.Add(corner[k]->pos);
                }
                if (fringe || rect.Max.y <= top) {
                    continue;
                }
                const bool filled = corner[0]->uv.x == white.x && corner[0]->uv.y == white.y &&
                                    corner[1]->uv.x == white.x && corner[1]->uv.y == white.y &&
                                    corner[2]->uv.x == white.x && corner[2]->uv.y == white.y;
                const bool line = !filled && line_texture.Contains(corner[0]->uv) &&
                                  line_texture.Contains(corner[1]->uv) && line_texture.Contains(corner[2]->uv);
                /* Both triangles of the background cover the whole window, in the color of its
                   background; no item of a tab does. */
                const bool background = filled && corner[0]->col == background_color && rect.Min.x <= main.Pos.x &&
                                        rect.Min.y <= main.Pos.y && rect.Max.x >= main.Rect().Max.x &&
                                        rect.Max.y >= main.Rect().Max.y;
                if (line || background || (main.ScrollbarY && scrollbar.Contains(rect))) {
                    continue;
                }
                const bool text = !filled && corner[0]->uv.y == corner[1]->uv.y;
                shapes.push_back(Shape{rect, corner[0]->uv, corner[0]->col, filled, text});
            }
        }
    }
    return shapes;
}

/* The triangles of one row of input frames, merged: shapes that share their rows (a field and
   the buttons beside it) become one rectangle. */
std::vector<ImRect> merge_rows(std::vector<ImRect> triangles) {
    std::ranges::sort(triangles, {}, [](const ImRect& r) { return r.Min.y; });
    std::vector<ImRect> rows;
    for (const ImRect& triangle : triangles) {
        if (!rows.empty() && triangle.Min.y <= rows.back().Max.y) {
            rows.back().Add(triangle);
        } else {
            rows.push_back(triangle);
        }
    }
    return rows;
}

/* The glyph a quad draws: the texture coordinates of its corners are the glyph's place in the
   font texture. */
const ImFontGlyph* glyph_at(const ImFont& font, const ImVec2& uv) {
    for (const ImFontGlyph& glyph : font.Glyphs) {
        if (glyph.U0 == uv.x && glyph.V0 == uv.y) {
            return &glyph;
        }
    }
    return nullptr;
}

/* The code points of `text`, spaces left out. */
std::vector<unsigned int> code_points(std::string_view text) {
    std::vector<unsigned int> points;
    const char* next = text.data();
    const char* end = next + text.size();
    while (next < end) {
        unsigned int c = 0;
        next += ImTextCharFromUtf8(&c, next, end);
        if (c != ' ') {
            points.push_back(c);
        }
    }
    return points;
}

/* Glyph quads become lines: glyphs whose line box starts at the same height, left to right.
   The quads of a line start lower when a glyph has no ascender; the top of the line box is
   where the quad starts less the glyph's own distance from it. */
std::vector<TextLine> text_lines(std::vector<Glyph> glyphs, float scale, float line_height) {
    /* To a tenth of a pixel: the glyphs of one line each compute their top from their own Y0,
       and land within a rounding error of each other. That is enough to put a sort by it in the
       wrong order, which scrambled every line of text at 130 %. */
    const auto top = [scale](const Glyph& glyph) {
        return std::round((glyph.quad.Min.y - glyph.glyph->Y0 * scale) * 10.0f) / 10.0f;
    };
    std::ranges::sort(glyphs, {}, [](const Glyph& glyph) { return glyph.quad.Min.x; });
    std::ranges::stable_sort(glyphs, {}, top);
    std::vector<TextLine> lines;
    for (const Glyph& glyph : glyphs) {
        const float glyph_top = top(glyph);
        if (!lines.empty() && std::abs(glyph_top - lines.back().box.Min.y) < 0.5f) {
            lines.back().text.push_back(glyph.glyph->Codepoint);
            lines.back().box.Max.x = std::max(lines.back().box.Max.x, glyph.quad.Max.x);
        } else {
            lines.push_back(TextLine{{glyph.glyph->Codepoint},
                                     ImRect(glyph.quad.Min.x, glyph_top, glyph.quad.Max.x, glyph_top + line_height),
                                     glyph.color});
        }
    }
    return lines;
}

std::string describe(const TextLine& line) {
    std::string text;
    for (const unsigned int c : line.text) {
        text += (c < 0x80) ? static_cast<char>(c) : '?';
    }
    return text;
}

/* The first line from `first` on that is the start of a text which may have wrapped: its first
   glyphs, spaces left out, are those of `text`, and there are at least two of them. */
int line_starting_with(const std::vector<TextLine>& lines, std::size_t first, const std::vector<unsigned int>& text) {
    for (std::size_t i = first; i < lines.size(); ++i) {
        const std::vector<unsigned int>& drawn = lines[i].text;
        if (drawn.size() >= 2 && drawn.size() <= text.size() && std::equal(drawn.begin(), drawn.end(), text.begin())) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/* The lines of `hint` among the hint-colored lines, in order: a wrapped line is the next
   stretch of the hint (spaces left out on both sides). */
std::vector<TextLine> lines_of(const std::vector<TextLine>& lines, const std::vector<unsigned int>& hint) {
    std::vector<TextLine> found;
    std::size_t at = 0;
    for (const TextLine& line : lines) {
        const bool next_stretch =
            !line.text.empty() && at + line.text.size() <= hint.size() &&
            std::equal(line.text.begin(), line.text.end(), hint.begin() + static_cast<std::ptrdiff_t>(at));
        if (next_stretch) {
            found.push_back(line);
            at += line.text.size();
        } else if (!found.empty()) {
            break;
        }
    }
    return found;
}

/* What the frame drew, from the line the title of the block is on to the line the title of the
   section after it is on, or to the bottom of the window when that title is not in view; and
   everything, for the edges. Nullopt when the title of the block is not in view either. */
std::optional<Ink> ink_of(const ImGuiWindow& main, const std::vector<Shape>& shapes,
                          const std::vector<unsigned int>& block_title, const std::vector<unsigned int>& next_title) {
    const ImFont& font = *ImGui::GetFont();
    const float scale = ImGui::GetFontSize() / font.FontSize;
    const ImU32 frame_color = ImGui::GetColorU32(ImGuiCol_FrameBg);
    const ImU32 hint_color = ImGui::GetColorU32(ImGuiCol_TextDisabled);

    Ink ink;
    std::vector<Glyph> glyphs;
    for (const Shape& shape : shapes) {
        ink.all.Add(shape.rect);
        if (shape.text) {
            if (const ImFontGlyph* glyph = glyph_at(font, shape.uv)) {
                glyphs.push_back(Glyph{shape.rect, glyph, shape.color});
            } else {
                ++ink.undecoded;
            }
        }
    }
    const std::vector<TextLine> lines = text_lines(std::move(glyphs), scale, ImGui::GetFontSize());
    const int title = line_starting_with(lines, 0, block_title);
    if (title < 0) {
        return std::nullopt;
    }
    /* What is drawn between the two titles is the block. The middle of a shape decides: the
       anti-aliased edges of a frame reach half a pixel into what lies beside it. */
    const int next = line_starting_with(lines, static_cast<std::size_t>(title) + 1, next_title);
    const float block_top = lines[static_cast<std::size_t>(title)].box.Min.y;
    const float block_bottom = next < 0 ? main.WorkRect.Max.y : lines[static_cast<std::size_t>(next)].box.Min.y;

    std::vector<ImRect> frame_triangles;
    for (const Shape& shape : shapes) {
        const float middle = (shape.rect.Min.y + shape.rect.Max.y) * 0.5f;
        if (middle < block_top || middle >= block_bottom) {
            continue;
        }
        ink.block.Add(shape.rect);
        if (shape.text) {
            ink.text_min_x = std::min(ink.text_min_x, shape.rect.Min.x);
            ink.text_max_x = std::max(ink.text_max_x, shape.rect.Max.x);
        } else if (shape.filled && shape.color == frame_color) {
            frame_triangles.push_back(shape.rect);
        }
    }
    ink.frames = merge_rows(std::move(frame_triangles));
    const std::size_t end = (next < 0) ? lines.size() : static_cast<std::size_t>(next);
    for (std::size_t i = static_cast<std::size_t>(title); i < end; ++i) {
        ink.lines.push_back(lines[i]);
        if (lines[i].color == hint_color) {
            ink.hints.push_back(lines[i]);
        }
    }
    return ink;
}

/* The rectangle that contains all of `shapes` that end at or above `above` (every one of them
   by default); empty when there are none. */
ImRect bounds_of(const std::vector<Shape>& shapes, float above = FLT_MAX) {
    ImRect bounds{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const Shape& shape : shapes) {
        if (shape.rect.Max.y <= above) {
            bounds.Add(shape.rect);
        }
    }
    return bounds;
}

/* The button lowest in `shapes`, in the color ImGui fills a button with: the START button of
   the tab, the last item it draws. The pill shape of a button is many triangles, and the step
   buttons of the seed field sit a row above: those whose top lies within a frame height of the
   lowest belong to the button. Nullopt when nothing of a button is drawn. */
std::optional<ImRect> lowest_button(const std::vector<Shape>& shapes, float frame_height) {
    const ImU32 button_color = ImGui::GetColorU32(ImGuiCol_Button);
    float bottom = -FLT_MAX;
    for (const Shape& shape : shapes) {
        if (shape.filled && shape.color == button_color) {
            bottom = std::max(bottom, shape.rect.Max.y);
        }
    }
    if (bottom == -FLT_MAX) {
        return std::nullopt;
    }
    ImRect button{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    const float top = bottom - frame_height;
    for (const Shape& shape : shapes) {
        if (shape.filled && shape.color == button_color && shape.rect.Min.y >= top) {
            button.Add(shape.rect);
        }
    }
    return button;
}

/* An ImGui context with the atlas of English, built by FontManager as the application builds
    it: without a renderer backend nothing else builds it, and a frame asserts on an atlas that
    is not. It goes with the scope. */
struct HeadlessUi {
    HeadlessUi() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DeltaTime = 1.0f / 60.0f;
        io.DisplaySize = ImVec2(1280.0f, 720.0f); // the window the application opens
        REQUIRE(aw::spoofiq::ui::FontManager::instance().initialize("en"));
    }
    ~HeadlessUi() { ImGui::DestroyContext(); }
    HeadlessUi(const HeadlessUi&) = delete;
    HeadlessUi& operator=(const HeadlessUi&) = delete;
};

/* Presses the OK button of the error dialog, as a click would; the frame after it has no
   dialog. The dialog has to be in the frame before: a test may have left the notice of a
   missing folder dialog open (tests/batch_panel_input_tests.cpp), and nothing else closes it;
   while it is open the mouse belongs to its window, not to the main window. */
void press_error_dialog_ok() {
    ImGuiContext& g = *GImGui;
    ImGuiWindow* dialog = nullptr;
    for (ImGuiWindow* window : g.Windows) {
        if (window->LastFrameActive == g.FrameCount && (window->Flags & ImGuiWindowFlags_Modal) != 0) {
            dialog = window;
        }
    }
    REQUIRE(dialog != nullptr);
    ImGui::ActivateItemByID(ImHashStr("###error_ok", 0, dialog->ID));
}

/* The main window and the windows that lie in it, those of the frame just drawn. */
std::vector<const ImGuiWindow*> windows_in_main() {
    ImGuiContext& g = *GImGui;
    std::vector<const ImGuiWindow*> windows;
    const ImGuiWindow* main = ImGui::FindWindowByName("##MainWindow");
    if (main == nullptr) {
        return windows;
    }
    for (ImGuiWindow* window : g.Windows) {
        if (window->LastFrameActive == g.FrameCount && (window == main || window->RootWindow == main)) {
            windows.push_back(window);
        }
    }
    return windows;
}

} // namespace

/* The padding that UiRoot gives the main window (src/ui/ui.cpp): the room between the border of
    the window and everything drawn into it. */
constexpr float kWindowPadding = 16.0f;

TEST_CASE("The Metadata variation block of the Batch Spoofer tab stays inside the window and off its own hint",
          "[ui][layout][batch-panel]") {
    TempDir dir("tab_layout");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    HeadlessUi ui;
    ImGuiIO& io = ImGui::GetIO();

    aw::spoofiq::ui::AppContext context;
    /* Every control of the block on show: the radius and shift sliders included. */
    context.settings().metadata_variation.randomize_gps = true;
    context.settings().metadata_variation.shift_timestamp = true;

    aw::spoofiq::PanelRegistry registry;
    registry.register_panel(std::make_shared<BatchSpooferPanel>(context));
    aw::spoofiq::UiRoot root(registry);

    /* The look of the application without its window: the dark theme with the saved appearance;
       the paddings of the main window and of its frames are pushed by UiRoot itself. */
    ImGui::StyleColorsDark();
    aw::spoofiq::ui::apply_saved_appearance(context.settings());
    const ImGuiStyle& style = ImGui::GetStyle();
    const float margin = style.ItemSpacing.x; // what text keeps from the edge of the content

    const Case cases[]{
        {"1280x720", 1280.0f, 720.0f, 1.0f},          // the window the application opens
        {"1920x1080", 1920.0f, 1080.0f, 1.0f},        // a larger one
        {"900x640", 900.0f, 640.0f, 1.0f},            // a narrow one: the tab scrolls, and still nothing runs over
        {"480x1000", 480.0f, 1000.0f, 1.0f},          // narrower; tall enough for the whole tab, whatever the font
        {"480x1100 at 130 %", 480.0f, 1100.0f, 1.3f}, // wide text: a hint wraps instead of being cut
        {"340x1100 at 130 %", 340.0f, 1100.0f, 1.3f}, // narrower still: a label without room goes above its input
    };

    std::size_t checked = 0;
    for (const std::string language : {"en", "de", "ja"}) {
        /* The atlas and the translations switch together, as between two frames of the application. */
        aw::spoofiq::ui::FontManager::instance().request_language(language);
        REQUIRE(aw::spoofiq::ui::FontManager::instance().apply_pending());
        const std::vector<unsigned int> block_title = code_points(aw::spoofiq::core::tr("batch.section.variation"));
        const std::vector<unsigned int> next_title = code_points(aw::spoofiq::core::tr("batch.section.execution"));
        const std::vector<unsigned int> base_hint = code_points(aw::spoofiq::core::tr("batch.time.base_hint"));

        for (const Case& size : cases) {
            /* The UI scale is the size of all text (apply_ui_scale): what a wide font does to a
               narrow window, whatever font the machine has. */
            context.settings().ui_scale = size.ui_scale;
            aw::spoofiq::ui::apply_saved_appearance(context.settings());
            io.DisplaySize = ImVec2(size.width, size.height);
            /* Two frames: what ImGui remembers from the frame before (the rectangle of the tab
               bar) belongs to the size before a resize. */
            for (int frame = 0; frame < 2; ++frame) {
                ImGui::NewFrame();
                root.render();
                ImGui::Render();
            }

            ImGuiWindow* main = ImGui::FindWindowByName("##MainWindow");
            REQUIRE(main != nullptr);
            const float left = main->WorkRect.Min.x;
            const float right = main->WorkRect.Max.x;
            const std::optional<Ink> found =
                ink_of(*main, shapes_of(*main, tab_content_top(*main)), block_title, next_title);
            INFO(language << " " << size.name);
            REQUIRE(found.has_value());
            const Ink& ink = *found;

            std::string drawn;
            for (const TextLine& line : ink.lines) {
                drawn += " \"" + describe(line) + "\"";
            }
            INFO(language << " " << size.name << ": tab x " << ink.all.Min.x << " .. " << ink.all.Max.x << ", block x "
                          << ink.block.Min.x << " .. " << ink.block.Max.x << ", text of the block x " << ink.text_min_x
                          << " .. " << ink.text_max_x << ", work rect x " << left << " .. " << right << ", "
                          << ink.frames.size() << " frame rows, lines:" << drawn);
            ++checked;

            /* The main window has its padding: Begin() locked it to 16 px, and the work rect, where
               the tabs are drawn, begins a padding in from the left and the top and ends a padding
               before the right border, less the scrollbar of the window where the tab is taller
               than the window (as every one of these tabs is). That the content ends a padding
               above the bottom border, at the end of the scroll, is what the case after this one
               reads. Until CODE-29 the padding was pushed after Begin() and the content ran from
               border to border. */
            const ImRect window = main->Rect();
            INFO(language << " " << size.name << ": window x " << window.Min.x << " .. " << window.Max.x << ", y "
                          << window.Min.y << " .. " << window.Max.y << ", work rect x " << left << " .. " << right
                          << ", y " << main->WorkRect.Min.y << " .. " << main->WorkRect.Max.y);
            CHECK(main->WindowPadding.x == kWindowPadding);
            CHECK(main->WindowPadding.y == kWindowPadding);
            CHECK(std::abs(left - (window.Min.x + kWindowPadding)) <= 0.5f);
            /* On the right the scrollbar of the window comes before the padding when the tab is
               taller than the window: every one of these tabs is. */
            CHECK(std::abs(right - (window.Max.x - kWindowPadding - main->ScrollbarSizes.x)) <= 0.5f);
            CHECK(std::abs(main->WorkRect.Min.y - (window.Min.y + kWindowPadding)) <= 0.5f);
            /* The header, above the tab bar, begins at the padding as well. (The arrows that
               scroll the tab bar in a narrow window are drawn beside the bar, into the padding
               of the window, which is why the check is on the header and not on the frame.) */
            const ImRect header = bounds_of(shapes_of(*main, -FLT_MAX), tab_bar_top(*main));
            INFO("the header's ink starts at x " << header.Min.x << ", y " << header.Min.y);
            CHECK(header.Min.x >= window.Min.x + kWindowPadding - 1.0f);
            CHECK(header.Min.y >= window.Min.y + kWindowPadding);

            /* Nothing of the tab's content runs over either edge of the content (a glyph may
               overhang its box by a pixel): the frames of full-width inputs end on them. */
            CHECK(ink.all.Min.x >= left - 1.0f);
            CHECK(ink.all.Max.x <= right);
            CHECK(ink.block.Min.x >= left - 1.0f);
            CHECK(ink.block.Max.x <= right);
            /* The text of the block keeps a margin from the right edge of the content: the labels
               that labeled widgets draw next to their input, and the hints. On the left the tab
               begins at the padding of the window. */
            CHECK(ink.text_min_x >= left - 1.0f);
            CHECK(ink.text_max_x <= right - margin);
            CHECK(ink.undecoded == 0);

            /* The inputs of the block that are in view are rows of frames: in a window as low as
               640 pixels the block continues below the edge, the Base time field is above it. */
            REQUIRE(ink.frames.size() >= 3); // the checkbox above, the Base time field, the checkbox below
            /* No hint sits on an input, and none reaches the margin. */
            REQUIRE_FALSE(ink.hints.empty());
            for (const TextLine& line : ink.hints) {
                CHECK(line.box.Max.x <= right - margin);
                for (const ImRect& frame : ink.frames) {
                    CHECK_FALSE(intersects(line.box, frame));
                }
            }

            /* The hint under Base time is the whole text. It is more than a row spacing away
               from the field: a hint that follows its field at the plain row spacing lies as near
               to the frame as one row lies to the next, and under a field as wide as the window
               it read as the bottom of the frame. The room is measured from the anti-aliased edge
               of the frame, which lies half a pixel beyond the rectangle ImGui gave it. */
            const std::vector<TextLine> base_lines = lines_of(ink.hints, base_hint);
            REQUIRE_FALSE(base_lines.empty());
            const ImRect& first_line = base_lines.front().box;
            const ImRect* field = nullptr; // the input right above the hint: the Base time field
            for (const ImRect& frame : ink.frames) {
                if (frame.Max.y <= first_line.Min.y && (field == nullptr || frame.Max.y > field->Max.y)) {
                    field = &frame;
                }
            }
            REQUIRE(field != nullptr);
            std::size_t drawn_code_points = 0;
            for (const TextLine& line : base_lines) {
                drawn_code_points += line.text.size();
            }
            CHECK(drawn_code_points == base_hint.size());
            const float gap = first_line.Min.y - field->Max.y;
            INFO("the field above the hint ends at y " << field->Max.y << ", the hint starts at y " << first_line.Min.y
                                                       << ", row spacing " << style.ItemSpacing.y);
            CHECK(gap > style.ItemSpacing.y);
            /* And from what follows it: otherwise the hint, with its room above, reads as the
               caption of the control below. The checkbox "Shift timestamp per file" is that one. */
            const ImRect& last_line = base_lines.back().box;
            const ImRect* below = nullptr;
            for (const ImRect& frame : ink.frames) {
                if (frame.Min.y >= last_line.Max.y && (below == nullptr || frame.Min.y < below->Min.y)) {
                    below = &frame;
                }
            }
            REQUIRE(below != nullptr);
            INFO("the hint ends at y " << last_line.Max.y << ", the control below it starts at y " << below->Min.y);
            CHECK(below->Min.y - last_line.Max.y > style.ItemSpacing.y);
        }
    }
    CHECK(checked == 18);
    aw::spoofiq::core::I18n::instance().set_language("en");
}

/* The padding takes 32 px of the width and of the height of the window from every tab. A tab
   taller than the window is not lost below its edge: the main window, which shows no decoration,
   shows a scrollbar then and only then, in the padding of the window, covering nothing; the
   wheel over the tab scrolls it as well, and at the end of the scroll the START button, the last
   item of the tab, lies whole inside the window and ends at the padding. With the settings of a
   first start, as the frames of CI show the tab, and in the six languages of the interface. */
TEST_CASE("A Batch Spoofer tab taller than the window is reached with the wheel, START whole above the padding",
          "[ui][layout][batch-panel]") {
    TempDir dir("tab_height");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    HeadlessUi ui;
    ImGuiIO& io = ImGui::GetIO();

    aw::spoofiq::ui::AppContext context; // the defaults, as at a first start
    aw::spoofiq::PanelRegistry registry;
    registry.register_panel(std::make_shared<BatchSpooferPanel>(context));
    aw::spoofiq::UiRoot root(registry);
    ImGui::StyleColorsDark();
    aw::spoofiq::ui::apply_saved_appearance(context.settings());

    /* One frame. The height of a frame is read while the main window is still the current
       window, with the frame padding UiRoot pushes for its content. */
    float frame_height = 0.0f;
    const auto frame = [&] {
        ImGui::NewFrame();
        root.render();
        frame_height = ImGui::GetFrameHeight();
        ImGui::Render();
    };

    /* A test before this one may have left the notice of a missing folder dialog open, and while
       the modal is open the wheel would not reach the tab. */
    frame();
    if (aw::spoofiq::ui::ErrorDialog::is_open()) {
        press_error_dialog_ok();
        frame();
        CHECK_FALSE(aw::spoofiq::ui::ErrorDialog::is_open());
    }

    const Case cases[]{
        {"1920x1080", 1920.0f, 1080.0f, 1.0f}, // a large one: the whole tab is in view
        {"1280x720", 1280.0f, 720.0f, 1.0f},   // the window the application opens
        {"900x640", 900.0f, 640.0f, 1.0f},     // a low one
    };

    for (const std::string language : {"en", "de", "ja", "ko", "ru", "zh-CN"}) {
        aw::spoofiq::ui::FontManager::instance().request_language(language);
        REQUIRE(aw::spoofiq::ui::FontManager::instance().apply_pending());

        for (const Case& size : cases) {
            io.DisplaySize = ImVec2(size.width, size.height);
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); // the pointer is outside the window
            frame();
            ImGuiWindow* main = ImGui::FindWindowByName("##MainWindow");
            REQUIRE(main != nullptr);
            /* Where the scroll of the case before ended is not where this one begins. */
            ImGui::SetScrollY(main, 0.0f);
            frame();
            frame();

            const ImRect window = main->Rect();
            const float room = window.Max.y - kWindowPadding; // where the content of the window ends
            const std::vector<Shape> shapes = shapes_of(*main, tab_content_top(*main));
            const float tab_bottom = bounds_of(shapes).Max.y;
            /* On a display the renderer cuts the frame off at the window; here what does not fit
               ends beyond the edge, and an item beyond it entirely is not in the frame at all. */
            const bool taller = main->ScrollMax.y > 0.0f;
            INFO(language << " " << size.name << ": the tab ends at y " << tab_bottom
                          << " and the content of the window at y " << room << ", "
                          << (taller ? "the window scrolls by "
                                     : "the whole tab is in view; the window would scroll by ")
                          << main->ScrollMax.y << " px");
            /* The scrollbar of the window is there when the tab is taller than the window, and
               then only. It is what takes the outer style.ScrollbarSize pixels of the window;
               the content ends a padding before it, as before the bar from the border. */
            CHECK(main->ScrollbarY == taller);
            INFO("scrollbar " << (main->ScrollbarY ? "" : "(none) ") << main->ScrollbarSizes.x << " px wide, content x "
                              << main->WorkRect.Min.x << " .. " << main->WorkRect.Max.x << " of window x "
                              << window.Min.x << " .. " << window.Max.x);
            CHECK(main->ScrollbarSizes.x == (taller ? ImGui::GetStyle().ScrollbarSize : 0.0f));
            CHECK(std::abs(main->WorkRect.Max.x - (window.Max.x - kWindowPadding - main->ScrollbarSizes.x)) <= 0.5f);
            if (taller) {
                /* The bar lies in the padding of the window, and covers nothing: the tab keeps
                   the margin of its text from it. (Without the bar the checks above failed;
                   the rectangle of one that is not there may not be asked for.) */
                if (main->ScrollbarY) {
                    const ImRect bar = ImGui::GetWindowScrollbarRect(main, ImGuiAxis_Y);
                    CHECK(bar.Min.x >= window.Max.x - kWindowPadding);
                    CHECK(std::abs(bar.Max.x - window.Max.x) <= 0.5f);
                    CHECK(bar.Min.y >= window.Min.y);
                    CHECK(bar.Max.y <= window.Max.y + 0.5f);
                    CHECK(bounds_of(shapes_of(*main, -FLT_MAX)).Max.x <= bar.Min.x);
                    CHECK(bounds_of(shapes).Max.x <= bar.Min.x - aw::spoofiq::ui::text_edge_margin());
                }

                /* The wheel over the tab scrolls the window, as it does for the user: the pointer
                   arrives in one frame, the wheel in the next, the scroll in the one after. */
                io.AddMousePosEvent(size.width * 0.5f, window.Min.y + kWindowPadding + 40.0f);
                frame();
                io.AddMouseWheelEvent(0.0f, -1.0f);
                frame();
                frame();
                CHECK(main->Scroll.y > 0.0f);
            } else {
                CHECK(tab_bottom <= room + 1.0f);
            }

            /* The end of the scroll: the START button is whole inside the window, and when the
               tab is taller than the window it is what the scroll ends on. */
            ImGui::SetScrollY(main, main->ScrollMax.y);
            frame();
            frame();
            const std::optional<ImRect> start = lowest_button(shapes_of(*main, -FLT_MAX), frame_height);
            INFO(language << " " << size.name << ": scrolled to " << main->Scroll.y << " of " << main->ScrollMax.y);
            REQUIRE(start.has_value());
            INFO("START x " << start->Min.x << " .. " << start->Max.x << ", y " << start->Min.y << " .. "
                            << start->Max.y << "; window x " << window.Min.x << " .. " << window.Max.x << ", y "
                            << window.Min.y << " .. " << window.Max.y);
            CHECK(start->Min.y >= window.Min.y);
            CHECK(start->Max.y <= room + 1.0f);
            if (taller) {
                CHECK(std::abs(start->Max.y - room) <= 1.0f);
            }
            CHECK(start->Min.x >= window.Min.x + kWindowPadding - 1.0f);
            CHECK(start->Max.x <= window.Max.x - kWindowPadding - main->ScrollbarSizes.x + 1.0f);
        }
    }
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    aw::spoofiq::core::I18n::instance().set_language("en");
}

/* The windows inside the tabs and the dialog keep what they had before the main window got its
   padding: a child window with a border the 16 px that the push following Begin() used to give
   it, and that the one before it still does; the console region none. In the Presets tab nothing
   crosses the edge of the content: inside the Columns() of a wide window ImGui::Separator()
   spans every column to the border of the window, so the lines under the titles of the list and
   of the editor are drawn to the end of their column instead. The error dialog is drawn after
   the pushes are popped and keeps the padding of the theme. */
TEST_CASE("The windows inside the tabs keep their padding and lie inside the content of the window", "[ui][layout]") {
    TempDir dir("tab_windows");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    HeadlessUi ui;
    aw::spoofiq::core::I18n::instance().set_language("en");

    aw::spoofiq::ui::AppContext context;
    aw::spoofiq::PanelRegistry registry;
    registry.register_panel(std::make_shared<BatchSpooferPanel>(context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::PresetsPanel>(context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::ConsolePanel>());
    registry.register_panel(std::make_shared<aw::spoofiq::ui::AppearancePanel>(context));
    aw::spoofiq::UiRoot root(registry);
    ImGui::StyleColorsDark();
    aw::spoofiq::ui::apply_saved_appearance(context.settings());
    const ImVec2 theme_padding = ImGui::GetStyle().WindowPadding; // of a window outside UiRoot's pushes

    const auto frame = [&] {
        ImGui::NewFrame();
        root.render();
        ImGui::Render();
    };
    frame(); // the tab bar exists from the first frame on

    ImGuiContext& g = *GImGui;
    REQUIRE(g.TabBars.GetMapSize() == 1);
    ImGuiTabBar* bar = g.TabBars.GetByIndex(0);
    REQUIRE(bar->Tabs.Size == 4);

    /* UiRoot's tabs after the first: the order of UiRoot::render(). How many windows each of
       them begins inside the main window. */
    std::vector<std::size_t> children_of(static_cast<std::size_t>(bar->Tabs.Size), 0);
    for (int tab = 1; tab < bar->Tabs.Size; ++tab) {
        /* Selected the way ImGuiTabItemFlags_SetSelected does it. */
        bar->NextSelectedTabId = bar->Tabs[tab].ID;
        frame();
        frame();

        ImGuiWindow* main = ImGui::FindWindowByName("##MainWindow");
        REQUIRE(main != nullptr);
        const std::string name = ImGui::TabBarGetTabName(bar, &bar->Tabs[tab]);
        const ImRect content = main->WorkRect;
        const ImRect ink = bounds_of(shapes_of(*main, tab_content_top(*main)));
        INFO(name.substr(0, name.find("###")) << ": ink x " << ink.Min.x << " .. " << ink.Max.x << ", y " << ink.Min.y
                                              << " .. " << ink.Max.y << "; content x " << content.Min.x << " .. "
                                              << content.Max.x << ", y " << content.Min.y << " .. " << content.Max.y);
        /* Nothing of the tab crosses the content, beyond the anti-aliased edge of the border of a
           child window, which lies a pixel outside its rectangle. */
        CHECK(ink.Min.x >= content.Min.x - 1.0f);
        CHECK(ink.Max.x <= content.Max.x + 1.0f);
        CHECK(ink.Max.y <= content.Max.y + 1.0f);

        std::size_t& children = children_of[static_cast<std::size_t>(tab)];
        for (const ImGuiWindow* window : windows_in_main()) {
            if (window == main) {
                continue;
            }
            ++children;
            INFO("'" << window->Name << "' x " << window->Pos.x << " .. " << window->Pos.x + window->Size.x << ", y "
                     << window->Pos.y << " .. " << window->Pos.y + window->Size.y << ", padding "
                     << window->WindowPadding.x << ", " << window->WindowPadding.y);
            /* Inside the content of the window, whole. */
            CHECK(window->Pos.x >= content.Min.x - 0.5f);
            CHECK(window->Pos.x + window->Size.x <= content.Max.x + 0.5f);
            CHECK(window->Pos.y >= content.Min.y - 0.5f);
            CHECK(window->Pos.y + window->Size.y <= content.Max.y + 0.5f);
            /* With a border, the padding of the push that reaches every window begun inside the
               main window; without one, none. */
            if (window->WindowBorderSize > 0.0f) {
                CHECK(window->WindowPadding.x == kWindowPadding);
                CHECK(window->WindowPadding.y == kWindowPadding);
            } else {
                CHECK(window->WindowPadding.x == 0.0f);
                CHECK(window->WindowPadding.y == 0.0f);
            }
        }
    }
    /* The framed lists of the Presets tab, the log region of the console; the Appearance tab is
       drawn into the main window itself. */
    CHECK(children_of[1] >= 2);
    CHECK(children_of[2] == 0);
    CHECK(children_of[3] == 1);

    /* The error dialog. */
    aw::spoofiq::ui::ErrorDialog::show("A title", "A message");
    frame();
    frame();
    const ImGuiWindow* host = ImGui::FindWindowByName("##MainWindow");
    REQUIRE(host != nullptr);
    const ImGuiWindow* dialog = nullptr;
    for (ImGuiWindow* window : g.Windows) {
        if (window->LastFrameActive == g.FrameCount && (window->Flags & ImGuiWindowFlags_Modal) != 0) {
            dialog = window;
        }
    }
    REQUIRE(dialog != nullptr);
    INFO("the dialog x " << dialog->Pos.x << " .. " << dialog->Pos.x + dialog->Size.x << ", y " << dialog->Pos.y
                         << " .. " << dialog->Pos.y + dialog->Size.y);
    CHECK(dialog->WindowPadding.x == theme_padding.x);
    CHECK(dialog->WindowPadding.y == theme_padding.y);
    CHECK(dialog->Pos.x >= host->Rect().Min.x);
    CHECK(dialog->Pos.x + dialog->Size.x <= host->Rect().Max.x);
    CHECK(dialog->Pos.y >= host->Rect().Min.y);
    CHECK(dialog->Pos.y + dialog->Size.y <= host->Rect().Max.y);

    /* Closed again, so that no test after this one starts with the modal in the way. */
    press_error_dialog_ok();
    frame();
    CHECK_FALSE(aw::spoofiq::ui::ErrorDialog::is_open());
}

/* CODE-30. The window the application opens is 1280x720, and the Batch Spoofer tab did not fit
   it at a first start until its spacing was trimmed: it ended at y=744.5 where the content of
   the window ends at y=704, and START, its last item, was below the edge until the window was
   scrolled. Read from a frame at the top of the scroll, with the four tabs of the application
   registered, in the six languages: the tab is not taller than the content of the window, which
   ImGui says by giving the window no scrollbar and nothing to scroll, and nothing the tab draws
   lies outside the content rect of the window: START whole inside it, and everything above it. */
namespace {

/* The frame padding that UiRoot pushes for the content of the main window (src/ui/ui.cpp): what
   the text of a frame keeps from the top and the bottom edge of its frame. */
constexpr float kFramePaddingY = 6.0f;

/* The button lowest in `shapes`, whole: every filled shape in the color ImGui fills a button
   with that reaches into the band of the lowest of them, a frame height tall. The pill of a
   button is many triangles; the step buttons of the seed field sit a row above and end above
   the band. The anti-aliased edge of the pill lies half a pixel outside the rectangle ImGui
   gave it. Nullopt when nothing of a button is drawn. */
std::optional<ImRect> lowest_button_whole(const std::vector<Shape>& shapes, float frame_height) {
    const ImU32 button_color = ImGui::GetColorU32(ImGuiCol_Button);
    float bottom = -FLT_MAX;
    for (const Shape& shape : shapes) {
        if (shape.filled && shape.color == button_color) {
            bottom = std::max(bottom, shape.rect.Max.y);
        }
    }
    if (bottom == -FLT_MAX) {
        return std::nullopt;
    }
    ImRect button{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const Shape& shape : shapes) {
        if (shape.filled && shape.color == button_color && shape.rect.Max.y > bottom - frame_height) {
            button.Add(shape.rect);
        }
    }
    return button;
}

/* Whether one of `lines` has `text` in it, spaces left out on both sides: the label of a slider
   on the row of its switch is part of the line of that row. */
bool a_line_contains(const std::vector<TextLine>& lines, const std::vector<unsigned int>& text) {
    for (const TextLine& line : lines) {
        if (!std::ranges::search(line.text, text).empty()) {
            return true;
        }
    }
    return false;
}

/* The Batch Spoofer tab at 1280x720, in the six languages, with the two switches of the
   "Metadata variation" block as given and everything else as at a first start. */
void check_the_tab_fits_720p(bool vary_gps, bool shift_timestamp) {
    TempDir dir("tab_fits_720p");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    HeadlessUi ui;
    ImGuiIO& io = ImGui::GetIO();

    /* The settings of a first start, as the panel reads them: the two switches live in their
       metadata_variation object, which the panel reads on every frame. */
    aw::spoofiq::ui::AppContext context;
    context.settings().metadata_variation.randomize_gps = vary_gps;
    context.settings().metadata_variation.shift_timestamp = shift_timestamp;

    /* The four tabs of the application, behind the tab bar of UiRoot. */
    aw::spoofiq::PanelRegistry registry;
    registry.register_panel(std::make_shared<BatchSpooferPanel>(context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::PresetsPanel>(context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::AppearancePanel>(context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::ConsolePanel>());
    aw::spoofiq::UiRoot root(registry);
    ImGui::StyleColorsDark();
    aw::spoofiq::ui::apply_saved_appearance(context.settings());

    const auto frame = [&] {
        ImGui::NewFrame();
        root.render();
        ImGui::Render();
    };
    frame(); // the tab bar exists from the first frame on
    ImGuiContext& g = *GImGui;
    REQUIRE(g.TabBars.GetMapSize() == 1);
    ImGuiTabBar* bar = g.TabBars.GetByIndex(0);
    REQUIRE(bar->Tabs.Size == 4);
    /* The Batch Spoofer tab, the first of them: the one the window opens on. */
    const std::string first = ImGui::TabBarGetTabName(bar, &bar->Tabs[0]);
    REQUIRE(first.ends_with("###tab_batch_spoofer"));
    bar->NextSelectedTabId = bar->Tabs[0].ID;

    for (const std::string language : {"en", "de", "ja", "ko", "ru", "zh-CN"}) {
        aw::spoofiq::ui::FontManager::instance().request_language(language);
        REQUIRE(aw::spoofiq::ui::FontManager::instance().apply_pending());

        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); // the pointer is outside the window
        frame();
        ImGuiWindow* main = ImGui::FindWindowByName("##MainWindow");
        REQUIRE(main != nullptr);
        /* At the top of the scroll, where a window that was never scrolled is. */
        ImGui::SetScrollY(main, 0.0f);
        frame();
        frame();

        /* A frame in the content of the main window: a line of text and the padding twice.
           (The size of the font is known to the context from the first frame on.) */
        const float frame_height = ImGui::GetTextLineHeight() + 2.0f * kFramePaddingY;
        /* The content rect of the window, what it shows of the tab: the window less its padding
           and, where ImGui shows one, its scrollbar. Not ImGui's WorkRect: once the window
           scrolls, that is as tall as the content and it moves with the scroll. */
        const ImRect window = main->Rect();
        const ImRect content(
            ImVec2(window.Min.x + kWindowPadding, window.Min.y + kWindowPadding),
            ImVec2(window.Max.x - kWindowPadding - main->ScrollbarSizes.x, window.Max.y - kWindowPadding));
        const std::vector<Shape> shapes = shapes_of(*main, tab_content_top(*main));
        const ImRect tab_ink = bounds_of(shapes);
        const std::optional<ImRect> start = lowest_button_whole(shapes, frame_height);
        INFO(language << ": the tab's ink ends at y " << tab_ink.Max.y << ", the content of the window at y "
                      << content.Max.y << ", scrollbar " << (main->ScrollbarY ? "shown" : "none") << ", scroll max "
                      << main->ScrollMax.y);

        /* The tab is not taller than the content of the window: ImGui shows the scrollbar of
           the window then and only then, and there is nothing to scroll. */
        CHECK(main->ScrollMax.y == 0.0f);
        CHECK_FALSE(main->ScrollbarY);
        CHECK(main->ScrollbarSizes.x == 0.0f);
        CHECK(main->Scroll.y == 0.0f);
        /* So ImGui's work rect, at the top of the scroll, is the content rect: the window less
           its padding on every side, the whole width of the window for the tab. */
        INFO("work rect x " << main->WorkRect.Min.x << " .. " << main->WorkRect.Max.x << ", y " << main->WorkRect.Min.y
                            << " .. " << main->WorkRect.Max.y << " of content x " << content.Min.x << " .. "
                            << content.Max.x << ", y " << content.Min.y << " .. " << content.Max.y << " of window x "
                            << window.Min.x << " .. " << window.Max.x << ", y " << window.Min.y << " .. "
                            << window.Max.y);
        CHECK(std::abs(main->WorkRect.Min.x - content.Min.x) <= 0.5f);
        CHECK(std::abs(main->WorkRect.Max.x - content.Max.x) <= 0.5f);
        CHECK(std::abs(main->WorkRect.Min.y - content.Min.y) <= 0.5f);
        CHECK(std::abs(main->WorkRect.Max.y - content.Max.y) <= 0.5f);

        /* Nothing the tab draws lies outside the content rect: START is its last item, and what
           lies above it ends with it. (An anti-aliased edge lies half a pixel outside its
           rectangle, and a glyph may overhang its box by a pixel.) */
        INFO("the tab's ink x " << tab_ink.Min.x << " .. " << tab_ink.Max.x << ", y " << tab_ink.Min.y << " .. "
                                << tab_ink.Max.y);
        CHECK(tab_ink.Min.x >= content.Min.x - 1.0f);
        CHECK(tab_ink.Max.x <= content.Max.x + 1.0f);
        CHECK(tab_ink.Min.y >= content.Min.y);
        CHECK(tab_ink.Max.y <= content.Max.y + 1.0f);

        /* START whole, inside the content rect: the whole pill, a frame height tall and its
           anti-aliased edge half a pixel outside on either side, not a piece of one cut off at
           the edge of the window. (Beyond the edge entirely, a headless frame does not draw
           it at all.) */
        CHECK(start.has_value());
        if (start.has_value()) {
            INFO("START x " << start->Min.x << " .. " << start->Max.x << ", y " << start->Min.y << " .. "
                            << start->Max.y << ", a frame " << frame_height << " px tall");
            CHECK(start->Min.x >= content.Min.x - 1.0f);
            CHECK(start->Max.x <= content.Max.x + 1.0f);
            CHECK(start->Min.y >= content.Min.y);
            CHECK(start->Max.y <= content.Max.y + 1.0f);
            CHECK(std::abs((start->Max.y - start->Min.y) - (frame_height + 1.0f)) <= 0.5f);
        }

        /* The state is the one asked for: a slider is on show with its switch, and only then. */
        const std::vector<unsigned int> block_title = code_points(aw::spoofiq::core::tr("batch.section.variation"));
        const std::vector<unsigned int> next_title = code_points(aw::spoofiq::core::tr("batch.section.execution"));
        const std::optional<Ink> block = ink_of(*main, shapes, block_title, next_title);
        REQUIRE(block.has_value());
        CHECK(a_line_contains(block->lines, code_points(aw::spoofiq::core::tr("batch.gps.radius"))) == vary_gps);
        CHECK(a_line_contains(block->lines, code_points(aw::spoofiq::core::tr("batch.time.shift_seconds"))) ==
              shift_timestamp);
    }
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    aw::spoofiq::core::I18n::instance().set_language("en");
}

} // namespace

TEST_CASE("The Batch Spoofer tab fits the 1280x720 window at a first start: START whole in view, no scrollbar",
          "[ui][layout][batch-panel]") {
    check_the_tab_fits_720p(false, false);
}

TEST_CASE("The Batch Spoofer tab fits the 1280x720 window with both variation switches on",
          "[ui][layout][batch-panel]") {
    check_the_tab_fits_720p(true, true);
}
