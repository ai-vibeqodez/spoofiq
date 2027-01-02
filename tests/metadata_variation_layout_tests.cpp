/* The layout of the Batch Spoofer tab read back from what a frame drew. A headless ImGui
   context clips nothing: the vertices of the draw lists are what a window would show, cut off
   at its edge by the renderer. So the frame of the main window (UiRoot, at the size of the
   display) is searched for ink below the tab bar: the quads of the glyphs, the filled shapes of
   the inputs. The main window has no padding of its own and the tab is drawn into it, so
   whatever ends at the edge of the content ends on the window border: that is how the labels
   of the "Metadata variation" block came to touch the border, and the hint under "Base time"
   followed its field at the plain row spacing, under a field as wide as the window. A glyph is
   identified by the texture coordinates of its quad, which gives a line its text and the exact
   top of its line box; so the lines of the block are told from the rest of the tab by their
   text, from the title of the block to the title of the section after it. The frames of CI
   (gui-first-frame) show the same under Xvfb; here it is a number, at window sizes CI never
   opens. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/ui/appearance.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/ui.hpp>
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

/* Where the content of the tabs begins: under the tab bar. The bar is UiRoot's, not the tab's:
   at a width its four tabs do not fit, it scrolls them, and its arrows end on the border. */
float tab_content_top(const ImGuiWindow& main) {
    ImGuiContext& g = *GImGui;
    float top = main.WorkRect.Min.y;
    for (int n = 0; n < g.TabBars.GetMapSize(); ++n) {
        const ImGuiTabBar* bar = g.TabBars.TryGetMapData(n);
        if (bar != nullptr && bar->Window == &main) {
            top = std::max(top, bar->BarRect.Max.y);
        }
    }
    return top;
}

/* The triangles the frame drew in the main window and its children below `top`. A headless
   context has no renderer, so nothing is cut off yet: an item that does not fit the window
   ends beyond its edge here. By the texture coordinates of its corners: a filled shape samples
   the white pixel, an anti-aliased line (a separator, the line under the tabs) the line
   texture, a glyph the font. Lines run from edge to edge by design and end, anti-aliased, half
   a pixel beyond each end: they are left out. A glyph is two triangles, and its upper one
   spans the whole quad: it stands for both. */
std::vector<Shape> shapes_of(const ImGuiWindow& main, float top) {
    ImGuiContext& g = *GImGui;
    const ImVec2 white = main.DrawList->_Data->TexUvWhitePixel;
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
                if (line) {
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
    const auto top = [scale](const Glyph& glyph) { return glyph.quad.Min.y - glyph.glyph->Y0 * scale; };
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

} // namespace

TEST_CASE("The Metadata variation block of the Batch Spoofer tab stays inside the window and off its own hint",
          "[ui][layout][batch-panel]") {
    TempDir dir("tab_layout");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DeltaTime = 1.0f / 60.0f;
    REQUIRE(aw::spoofiq::ui::FontManager::instance().initialize("en"));

    aw::spoofiq::ui::AppContext context;
    /* Every control of the block on show: the radius and shift sliders included. */
    context.settings().metadata_variation.randomize_gps = true;
    context.settings().metadata_variation.shift_timestamp = true;

    aw::spoofiq::PanelRegistry registry;
    registry.register_panel(std::make_shared<BatchSpooferPanel>(context));
    aw::spoofiq::UiRoot root(registry);

    /* The look of the application without its window: the dark theme with the saved appearance;
       the frame padding of the main window is pushed by UiRoot itself. */
    ImGui::StyleColorsDark();
    aw::spoofiq::ui::apply_saved_appearance(context.settings());
    const ImGuiStyle& style = ImGui::GetStyle();
    const float margin = style.ItemSpacing.x; // what text keeps from the border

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

            /* Nothing of the tab's content runs over either edge of the window (a glyph may
               overhang its box by a pixel): the frames of full-width inputs end on the edges. */
            CHECK(ink.all.Min.x >= left - 1.0f);
            CHECK(ink.all.Max.x <= right);
            CHECK(ink.block.Min.x >= left - 1.0f);
            CHECK(ink.block.Max.x <= right);
            /* The text of the block keeps a margin from the right border: the labels that
               labeled widgets draw next to their input, and the hints. On the left the tab
               begins on the border. */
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
    ImGui::DestroyContext();
}
