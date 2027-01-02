#ifndef AW_SPOOFIQ_UI_ERROR_DIALOG_HPP
#define AW_SPOOFIQ_UI_ERROR_DIALOG_HPP

#include <string>
#include <functional>

namespace aw::spoofiq::ui {

class ErrorDialog {
public:
    static void show(const std::string& title, const std::string& message);
    static void render(); // Call from main render loop
    static bool is_open();

    /* Closes the notice and forgets its title and message, as at startup: the state is static,
       so without this it would outlive whatever opened it. Nothing in the application calls
       this; the tests do, before and after a case, so that no case starts with a notice another
       one left open. It draws no frame and needs no ImGui context: the window ImGui opened for
       the notice goes with the ImGui context. */
    static void reset();

private:
    static inline bool open_ = false;
    static inline std::string title_;
    static inline std::string message_;
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_ERROR_DIALOG_HPP
