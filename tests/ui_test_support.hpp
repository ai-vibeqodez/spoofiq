#ifndef AW_SPOOFIQ_TESTS_UI_TEST_SUPPORT_HPP
#define AW_SPOOFIQ_TESTS_UI_TEST_SUPPORT_HPP

/* What the tests of the interface need next to the batch helpers (batch_test_support.hpp): a
   Dear ImGui context that goes with the scope, and the state the application keeps in statics
   put back the way a fresh process has it, before a case and after it, whatever way the case
   ended. The application has one context and one of each singleton for its whole run; the
   suite has its cases run in one process, and in whichever order Catch2 is told to run them
   (--order rand). ErrorDialog keeps its notice in static members, I18n its active language and
   its locales, FontManager the language of the last atlas and a switch that waits, the logger
   its console mirror and its buffer. A case used to start with whatever the case before had
   left: the notice of a missing folder dialog, open for the rest of the run (the one that
   failed in random order), a font manager whose last atlas was another language. So nothing is
   left: a case that draws a frame takes HeadlessUi, one that only needs a context
   ImGuiContextScope, one that touches the singletons SharedStateScope, and none of them calls
   ImGui::CreateContext() by hand. Header-only on purpose, like batch_test_support.hpp. */

#include "batch_test_support.hpp"

#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

namespace aw::spoofiq::tests::support {

/* The state the application keeps in statics, as a fresh process has it: no notice open
   (ErrorDialog), the six embedded locales with English active (I18n: a locale a case
   registered is gone, and so is one of SPOOFIQ_LOCALE_DIR, which no test uses), no language
   switch waiting (FontManager), the log mirror of the CLI off and the console buffer empty
   (Logger). The language of the last atlas is FontManager's state too, but only a rebuild
   sets it back and that needs a context: restore_english() does it, and ImGuiContextScope
   calls it at its end while it still has one. With no ImGui context current a waiting switch
   is only forgotten here; with one it is applied to that context's atlas, so ImGuiContextScope
   calls this with its own context current and never with the one of before. */
inline void reset_shared_state() {
    ui::ErrorDialog::reset();

    auto& i18n = core::I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();
    static_cast<void>(i18n.set_language("en"));

    static_cast<void>(ui::FontManager::instance().apply_pending());

    Logger::init();
    Logger::enable_console_output(false);
    Logger::console_sink()->clear_logs();
}

/* reset_shared_state() here and again at the end of the scope, also when an assertion fails:
   what a case changed is nobody else's. For a case that needs no ImGui context. */
class SharedStateScope {
public:
    SharedStateScope() { reset_shared_state(); }
    ~SharedStateScope() { reset_shared_state(); }
    SharedStateScope(const SharedStateScope&) = delete;
    SharedStateScope& operator=(const SharedStateScope&) = delete;
};

/* English the last language again while an ImGui context is current: the language of the last
   atlas and the font it was built from are FontManager's state, not the context's, and only a
   rebuild sets them back. Afterwards they are English's, as after the first frame of the
   application, and not empty as before it: nothing reads them before a rebuild of its own. A
   switch the case asked for and never applied would otherwise wait for the next context.
   Nothing is built when the case left English and asked for nothing. */
inline void restore_english() {
    ui::FontManager& fonts = ui::FontManager::instance();
    if (fonts.apply_pending() || fonts.language() != "en") {
        static_cast<void>(fonts.initialize("en"));
    }
}

/* A Dear ImGui context, current and gone with the scope, also when an assertion fails: a
   context that outlived its case stayed current, and the case after drew into it. It writes
   no imgui.ini and no log file. CreateContext() makes the context of before current again
   when there was one, so this one is made current by hand, and that one gets its place back
   at the end. */
class ImGuiContextScope {
public:
    ImGuiContextScope() {
        previous_ = ImGui::GetCurrentContext();
        context_ = ImGui::CreateContext();
        ImGui::SetCurrentContext(context_);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        reset_shared_state();
    }
    ~ImGuiContextScope() {
        restore_english();
        ImGui::DestroyContext(context_);
        ImGui::SetCurrentContext(previous_);
        reset_shared_state();
    }
    ImGuiContextScope(const ImGuiContextScope&) = delete;
    ImGuiContextScope& operator=(const ImGuiContextScope&) = delete;

private:
    ImGuiContext* previous_ = nullptr;
    ImGuiContext* context_ = nullptr;
};

/* ImGuiContextScope with the atlas of English, built by FontManager as the application builds
   it: without a renderer backend nothing else builds it, and a frame asserts on an atlas that
   is not built. `display_size` is the display the frames are drawn for. */
class HeadlessUi : public ImGuiContextScope {
public:
    explicit HeadlessUi(ImVec2 display_size = ImVec2(1280.0f, 720.0f)) {
        ImGui::GetIO().DisplaySize = display_size;
        REQUIRE(ui::FontManager::instance().initialize("en"));
    }
    HeadlessUi(const HeadlessUi&) = delete;
    HeadlessUi& operator=(const HeadlessUi&) = delete;
};

} // namespace aw::spoofiq::tests::support

#endif // AW_SPOOFIQ_TESTS_UI_TEST_SUPPORT_HPP
