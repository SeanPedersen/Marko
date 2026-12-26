// Printing the open document: made into a PDF, which the desktop's print dialog takes.
#include "app.h"
#include "file_store.h"
#include "paths.h"
#include "platform/system.h"
#include "print_layout.h"
#include "text.h"

#include <filesystem>

bool App::can_print() const { return has_document() && !showing_board(); }

void App::print() {
    if (!can_print() || !window_) return;
    const std::string name(file_name(editor_.path()));
    const bool opened = print_dialog_.open(document_as_pdf(editor_.doc, fonts_, settings().typeface, name, usual_paper()), name);
    fonts_.forget_outlines();
    if (!opened) show_pdf();
}

void App::update_print() {
    switch (print_dialog_.update()) {
        case PrintDialog::Result::Waiting: return;
        case PrintDialog::Result::Closed: return print_dialog_.close();
        case PrintDialog::Result::Failed: return show_pdf();
    }
}

// Desktops without a print dialog for all programs still have a PDF viewer that can print.
void App::show_pdf() {
    const std::string directory = state_directory(), path = join_path(directory, "print.pdf");
    std::error_code ignored;
    std::filesystem::create_directories(directory, ignored);
    size_t hash = 0;
    std::string error;
    const std::string pdf = print_dialog_.take_pdf();
    if (pdf.empty() || !write_text_file(path, pdf, {}, hash, error)) return notify("Printing did not work");
    open_externally(path);
    notify("Opened as a PDF; print it from there");
}
