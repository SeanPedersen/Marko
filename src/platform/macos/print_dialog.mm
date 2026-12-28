// The print panel of macOS. It stays in front of the window, so `open` returns when the user is done.
#include "../print_dialog.h"

#import <Cocoa/Cocoa.h>
#import <PDFKit/PDFKit.h>

#include <utility>

namespace {

// Loaded on demand, because linking PDFKit would slow down every start.
PDFDocument *open_document(std::string_view pdf) {
    [[NSBundle bundleWithPath:@"/System/Library/Frameworks/PDFKit.framework"] load];
    return [[NSClassFromString(@"PDFDocument") alloc] initWithData:[NSData dataWithBytes:pdf.data() length:pdf.size()]];
}

} // namespace

struct PrintDialog::Native { std::string pdf; };

PrintDialog::PrintDialog() : native_(std::make_unique<Native>()) {}
PrintDialog::~PrintDialog() = default;
intptr_t PrintDialog::handle() const { return kNoHandle; }

bool PrintDialog::open(std::string_view pdf, std::string_view title) {
    @autoreleasepool {
        PDFDocument *document = open_document(pdf);
        NSPrintInfo *paper = [NSPrintInfo.sharedPrintInfo copy];
        paper.topMargin = paper.bottomMargin = paper.leftMargin = paper.rightMargin = 0; // the pages have their own
        NSPrintOperation *operation = [document printOperationForPrintInfo:paper scalingMode:kPDFPrintPageScaleDownToFit autoRotate:NO];
        if (!operation) { native_->pdf = pdf; return false; }
        operation.jobTitle = [[NSString alloc] initWithBytes:title.data() length:title.size() encoding:NSUTF8StringEncoding];
        [operation runOperation];
        return true;
    }
}

PrintDialog::Result PrintDialog::update() { return Result::Closed; }
std::string PrintDialog::take_pdf() { return std::exchange(native_->pdf, {}); }
void PrintDialog::close() { native_->pdf.clear(); }
