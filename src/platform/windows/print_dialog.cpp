// Windows has no print dialog that takes a PDF, so the caller falls back to the PDF viewer (Edge, unless the user chose another).
#include "../print_dialog.h"

#include <utility>

struct PrintDialog::Native { std::string pdf; };

PrintDialog::PrintDialog() : native_(std::make_unique<Native>()) {}
PrintDialog::~PrintDialog() = default;
intptr_t PrintDialog::handle() const { return kNoHandle; }

bool PrintDialog::open(std::string_view pdf, std::string_view) {
    native_->pdf = pdf;
    return false;
}

PrintDialog::Result PrintDialog::update() { return Result::Failed; }
std::string PrintDialog::take_pdf() { return std::exchange(native_->pdf, {}); }
void PrintDialog::close() { native_->pdf.clear(); }
