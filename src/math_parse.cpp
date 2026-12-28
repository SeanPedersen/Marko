// Recursive descent over the source. Whatever is not known makes the whole formula fail, so that it is shown as it was typed.
#include "math_parse.h"
#include "chemistry.h"
#include "math_commands.h"
#include "math_macros.h"
#include "text.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <utility>

namespace {

constexpr int kMaxDepth = 60;
constexpr size_t kMaxSource = 20000, kMaxNodes = kNoMath - 1;
constexpr char16_t kPrime = 0x2032, kNoBreakSpace = 0xA0;

MathClass class_of(SymbolGroup group) {
    switch (group) {
        case SymbolGroup::Bin: return MathClass::Bin;
        case SymbolGroup::Rel: return MathClass::Rel;
        case SymbolGroup::Open: return MathClass::Open;
        case SymbolGroup::Close: return MathClass::Close;
        case SymbolGroup::Punct: return MathClass::Punct;
        case SymbolGroup::Inner: return MathClass::Inner;
        default: return MathClass::Ord;
    }
}

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_blank(char c) { return c == ' ' || c == '\n' || c == '\t'; }
template <size_t N> bool contains(const std::string_view (&list)[N], std::string_view name) { return std::ranges::find(list, name) != std::end(list); }

std::optional<uint32_t> parse_color(std::string_view name) { // "red", "#f00", "#ff0000" or "ff0000"
    constexpr uint32_t kOpaque = 0xFF000000;
    if (const uint32_t *known = lookup(kColors, name)) return kOpaque | *known;
    const bool marked = name.starts_with('#');
    const std::string_view digits = name.substr(marked ? 1 : 0);
    uint32_t value = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (error != std::errc{} || end != digits.data() + digits.size()) return {};
    if (digits.size() == 6) return kOpaque | value;
    if (digits.size() != 3 || !marked) return {};
    const uint32_t red = value >> 8, green = value >> 4 & 0xF, blue = value & 0xF;
    return kOpaque | red * 0x110000 | green * 0x1100 | blue * 0x11;
}

class Parser {
public:
    explicit Parser(std::string_view latex) : source_(latex) {}

    MathTree run() {
        if (source_.size() > kMaxSource) return {};
        const MathIndex root = row();
        if (failed_ || at_ < source_.size()) return {};
        tree_.root = root;
        return std::move(tree_);
    }

private:
    // ---- Tokens ----

    void skip_spaces() {
        while (at_ < source_.size()) {
            if (source_[at_] == '%') at_ = std::min(source_.find('\n', at_), source_.size());
            else if (is_blank(source_[at_])) at_++;
            else return;
        }
    }

    std::string_view token_at(size_t at) const { // a command or a character; empty at the end
        if (at >= source_.size()) return {};
        const std::string_view rest = std::string_view(source_).substr(at);
        if (rest[0] != '\\' || rest.size() == 1) return rest.substr(0, decode_utf8(rest, 0).length);
        size_t end = 1;
        if (rest[1] == '@') end++; // only in macros of our own
        while (end < rest.size() && is_letter(rest[end])) end++;
        return rest.substr(0, end > 1 ? end : 1 + decode_utf8(rest, 1).length);
    }

    std::string_view peek() { skip_spaces(); return token_at(at_); }
    std::string_view take() { const std::string_view token = peek(); at_ += token.size(); return token; }
    bool take_if(std::string_view wanted) { if (peek() != wanted) return false; at_ += wanted.size(); return true; }

    MathIndex fail() { failed_ = true; at_ = source_.size(); return kNoMath; }

    size_t end_of_argument(size_t from) const { // of a group with its braces or a single token
        if (from >= source_.size() || source_[from] != '{') return token_at(from).size() + from;
        int depth = 0;
        for (size_t at = from; at < source_.size(); at++) {
            if (source_[at] == '\\') at++;
            else if (source_[at] == '{') depth++;
            else if (source_[at] == '}' && --depth == 0) return at + 1;
        }
        return from;
    }

    std::string raw_group() { // what is between the braces, unread
        skip_spaces();
        const size_t begin = at_, end = end_of_argument(begin);
        if (end <= begin + 1 || source_[begin] != '{') { fail(); return {}; }
        at_ = end;
        return source_.substr(begin + 1, end - begin - 2);
    }

    std::optional<MathLength> length() { // "2em", "{-.5 pt}"
        const bool braces = take_if("{");
        skip_spaces();
        const bool negative = at_ < source_.size() && source_[at_] == '-';
        if (negative || (at_ < source_.size() && source_[at_] == '+')) at_++;
        skip_spaces();
        constexpr size_t kUnitSize = 2;
        const size_t digits = std::min(source_.find_first_not_of("0123456789.", at_), source_.size()) - at_;
        float amount = 0;
        const char *const first = source_.data() + at_;
        if (!digits || std::from_chars(first, first + digits, amount).ptr != first + digits) { fail(); return {}; }
        at_ += digits;
        skip_spaces();
        const MathLength *unit = lookup(kUnits, std::string_view(source_).substr(at_, kUnitSize));
        if (!unit) { fail(); return {}; }
        at_ += kUnitSize;
        if (braces && !take_if("}")) { fail(); return {}; }
        constexpr float kMost = 500; // nothing sensible is longer
        return MathLength{unit->unit, std::min(amount * unit->amount, kMost) * (negative ? -1.0f : 1.0f)};
    }

    // ---- Macros ----

    void replace(size_t size, std::string text) { // of the source from here on
        if (source_.size() + text.size() > kMaxSource) { fail(); return; }
        if (!text.empty() && is_letter(text.back()) && at_ + size < source_.size() && is_letter(source_[at_ + size])) text += ' ';
        source_.replace(at_, size, text);
    }

    void expand(std::string_view token, std::string_view replacement) {
        size_t size = token.size(); // `token` points into the source
        std::string text(replacement);
        if (const size_t place = text.find("#1"); place != text.npos) {
            const size_t begin = source_.find_first_not_of(" \n\t", at_ + size), end = begin == source_.npos ? begin : end_of_argument(begin);
            if (begin == source_.npos || end == begin) { fail(); return; }
            const bool braces = source_[begin] == '{';
            const std::string argument = braces ? source_.substr(begin + 1, end - begin - 2) : source_.substr(begin, end - begin);
            text.replace(place, 2, (is_letter(text[place - 1]) ? " " : "") + argument + (is_letter(argument.empty() ? ' ' : argument.back()) ? " " : ""));
            size = end - at_;
        }
        replace(size, std::move(text));
    }

    void expand_chemistry(bool units) {
        const size_t before = at_;
        take();
        const std::string formula = raw_group();
        if (failed_) return;
        const auto latex = chemistry_to_latex(formula, units);
        if (!latex) { fail(); return; }
        const size_t size = at_ - before;
        at_ = before;
        replace(size, latex->empty() ? "{}" : *latex);
    }

    std::string_view meaning_of_dots() { // on the line after a comma, raised after a sign
        const size_t next = source_.find_first_not_of(" \n\t", at_ + std::string_view("\\dots").size());
        const MathSymbol *symbol = next == source_.npos ? nullptr : find_math_symbol(token_at(next));
        return symbol && (symbol->group == SymbolGroup::Bin || symbol->group == SymbolGroup::Rel) ? "\\@cdots" : "\\ldots";
    }

    // ---- Structure ----

    MathIndex add(const MathNode &node) {
        if (tree_.nodes.size() >= kMaxNodes) return fail();
        tree_.nodes.push_back(node);
        return (MathIndex)(tree_.nodes.size() - 1);
    }

    struct List { // siblings in order
        MathIndex first = kNoMath, last = kNoMath;
        void push(MathTree &tree, MathIndex node) {
            if (node == kNoMath) return;
            if (tree.nodes[node].spliced) node = tree.nodes[node].first;
            if (node == kNoMath) return;
            if (first == kNoMath) first = node; else tree.nodes[last].next = node;
            for (last = node; tree.nodes[last].next != kNoMath;) last = tree.nodes[last].next;
        }
    };

    MathIndex row_of(const List &list, MathClass cls = MathClass::Ord) { return add({.kind = MathKind::Row, .cls = cls, .first = list.first}); }
    MathIndex in_style(MathStyle style, MathIndex content) {
        List list;
        list.push(tree_, add({.kind = MathKind::Style, .cls = MathClass::None, .style = style}));
        list.push(tree_, content);
        return row_of(list);
    }

    // The contents of `content` in a colour, or hidden, but as a part of the row around it.
    MathIndex painted(uint32_t color, bool is_group) {
        const uint32_t around = std::exchange(color_, color);
        const MathIndex content = argument();
        color_ = around;
        if (failed_) return kNoMath;
        List list;
        list.push(tree_, add({.kind = MathKind::Paint, .cls = MathClass::None, .color = color}));
        list.push(tree_, is_group ? tree_.nodes[content].first : content);
        list.push(tree_, add({.kind = MathKind::Paint, .cls = MathClass::None, .color = around}));
        const MathIndex row = row_of(list);
        if (!failed_) tree_.nodes[row].spliced = true;
        return row;
    }

    static bool ends_row(std::string_view token) { return token.empty() || token == "}" || token == "&" || token == "\\\\" || token == "\\right" || token == "\\end" || token == "\\cr"; }

    // Up to a closing brace, \right, `stop` or the like, none of which are taken.
    MathIndex row(std::string_view stop = {}) {
        if (++depth_ > kMaxDepth) return fail();
        const auto alphabet = alphabet_;
        const uint32_t color = color_;
        List list;
        MathIndex result = kNoMath;
        while (!failed_ && result == kNoMath) {
            const std::string_view token = peek();
            if (ends_row(token) || token == stop) break;
            if (const auto *fraction = lookup(kInfixes, token)) {
                take();
                const MathIndex above = row_of(list), below = row(stop);
                result = failed_ ? kNoMath : add({.kind = MathKind::Row, .first = fraction_of(*fraction, above, below)});
            } else if (!switches(token, list)) list.push(tree_, with_scripts());
        }
        alphabet_ = alphabet;
        color_ = color;
        depth_--;
        return failed_ ? kNoMath : result != kNoMath ? result : row_of(list);
    }

    bool switches(std::string_view token, List &list) { // commands that hold for the rest of the row
        if (token[0] != '\\') return false;
        if (contains(kIgnored, token)) { take(); return true; }
        if (const auto *alphabet = lookup(kAlphabetSwitches, token)) { take(); alphabet_ = *alphabet; return true; }
        if (const auto size = std::ranges::find(kSizes, token); size != std::end(kSizes)) {
            take();
            list.push(tree_, add({.kind = MathKind::Size, .cls = MathClass::None, .level = (uint8_t)(size - std::begin(kSizes) + 1)}));
            return true;
        }
        if (token != "\\color") return false;
        take();
        const auto color = parse_color(raw_group());
        if (!color) { fail(); return true; }
        color_ = *color;
        list.push(tree_, add({.kind = MathKind::Paint, .cls = MathClass::None, .color = *color}));
        return true;
    }

    MathIndex with_scripts() {
        const std::string_view token = peek();
        const bool bare = token == "^" || token == "_" || token == "'";
        const MathIndex base = bare ? kNoMath : atom();
        MathIndex above = kNoMath, below = kNoMath;
        List primes;
        while (!failed_) {
            const std::string_view next = peek();
            if (next == "'") { take(); primes.push(tree_, add({.kind = MathKind::Symbol, .cp = kPrime})); }
            else if (next == "^" && above == kNoMath) { take(); above = argument(); }
            else if (next == "_" && below == kNoMath) { take(); below = argument(); }
            else if (next == "\\limits" || next == "\\nolimits") {
                if (base == kNoMath || tree_.nodes[base].cls != MathClass::Op) return fail();
                tree_.nodes[base].limits = tree_.nodes[base].always_limits = take() == "\\limits";
            } else if (const auto *macro = find_math_macro(next); macro && macro->starts_with('^')) expand(next, *macro);
            else if (next == "^" || next == "_") return fail(); // twice
            else break;
        }
        if (primes.first != kNoMath) {
            primes.push(tree_, above);
            above = row_of(primes);
        }
        if (failed_ || (above == kNoMath && below == kNoMath)) return base;
        return add({.kind = MathKind::Scripts, .cls = base == kNoMath ? MathClass::Ord : tree_.nodes[base].cls, .first = base, .second = above, .third = below});
    }

    MathIndex group(MathClass cls = MathClass::Ord) { // after its opening brace
        const MathIndex inside = row();
        if (failed_ || !take_if("}")) return fail();
        tree_.nodes[inside].cls = cls;
        return inside;
    }

    MathIndex argument() { // a group or a single symbol
        const std::string_view token = peek();
        if (ends_row(token) || token == "^" || token == "_") return fail();
        if (++depth_ > kMaxDepth) return fail();
        const MathIndex result = atom();
        depth_--;
        return result;
    }

    MathIndex optional_argument() { // in square brackets
        if (!take_if("[")) return kNoMath;
        const MathIndex inside = row("]");
        return take_if("]") ? inside : fail();
    }

    MathIndex atom() {
        const std::string_view token = peek();
        if (const auto *macro = find_math_macro(token)) { expand(token, *macro); return again(); }
        if (token == "\\dots") { expand(token, meaning_of_dots()); return again(); }
        if (token == "\\ce" || token == "\\pu") { expand_chemistry(token == "\\pu"); return again(); }
        take();
        if (token == "{") return group();
        if (token == "~" || token == "\\ " || token == "\\space" || token == "\\\n") return add({.kind = MathKind::Symbol, .cls = MathClass::None, .cp = kNoBreakSpace});
        if (!token.empty() && token[0] == '\\') if (const MathIndex known = command(token); known != kNoMath || failed_) return known;
        const MathSymbol *symbol = find_math_symbol(token);
        return symbol && symbol->group != SymbolGroup::Accent ? add(node_for(token, *symbol)) : fail();
    }

    MathIndex again() { return failed_ || peek().empty() ? fail() : atom(); }

    MathNode node_for(std::string_view token, const MathSymbol &symbol) const {
        MathNode node{.kind = MathKind::Symbol, .cls = class_of(symbol.group), .font = symbol.ams ? MathFont::Ams : MathFont::Main, .cp = symbol.cp};
        if (symbol.group == SymbolGroup::BigOp || token == "\\smallint") {
            node.kind = MathKind::BigOp;
            node.cls = MathClass::Op;
            node.level = token == "\\smallint";
            node.limits = !node.level && !contains(kIntegrals, token);
            return node;
        }
        const bool letter = symbol.group == SymbolGroup::Letter, bold = alphabet_ == MathFont::BoldItalic;
        if (letter && math_metrics(MathFont::Italic, symbol.cp)) node.font = MathFont::Italic;
        if (bold && math_metrics(MathFont::MainBold, symbol.cp)) node.font = MathFont::MainBold;
        if (alphabet_ && (letter || (symbol.group == SymbolGroup::Ord && !bold)) && math_metrics(*alphabet_, symbol.cp)) node.font = *alphabet_;
        node.upright = node.font == MathFont::TextItalic;
        node.overlaps = token == "\\@not";
        return node;
    }

    // ---- Commands ----

    // Empty without failure if `name` is a plain symbol.
    MathIndex command(std::string_view name) {
        if (const auto *space = lookup(kSpaces, name)) return add({.kind = MathKind::Space, .cls = MathClass::None, .length = *space});
        if (const auto *style = lookup(kStyles, name)) return add({.kind = MathKind::Style, .cls = MathClass::None, .style = *style});
        if (const auto *fraction = lookup(kFractions, name)) {
            const MathIndex above = argument(), below = failed_ ? kNoMath : argument();
            return fraction_of(*fraction, above, below);
        }
        if (name == "\\sqrt") {
            const MathIndex index = optional_argument();
            return failed_ ? kNoMath : add({.kind = MathKind::Root, .first = argument(), .second = index});
        }
        if (name == "\\left") return fenced();
        if (name == "\\middle") {
            const auto cp = fences_ ? delimiter() : std::nullopt;
            return cp ? add({.kind = MathKind::Middle, .cls = MathClass::None, .cp = *cp}) : fail();
        }
        if (const auto *sized = lookup(kSized, name)) {
            const auto cp = delimiter();
            return cp ? add({.kind = MathKind::Delimiter, .cls = sized->cls, .level = sized->level, .cp = *cp}) : fail();
        }
        if (const auto *cls = lookup(kClasses, name)) {
            const MathIndex inside = argument();
            return failed_ ? kNoMath : add({.kind = MathKind::Row, .cls = *cls, .first = inside});
        }
        if (const auto *alphabet = lookup(kAlphabets, name)) {
            const auto around = std::exchange(alphabet_, *alphabet);
            const MathIndex inside = argument();
            alphabet_ = around;
            return failed_ || *alphabet != MathFont::BoldItalic ? inside : add({.kind = MathKind::Row, .cls = class_like(inside), .first = inside});
        }
        if (const auto *font = lookup(kTexts, name)) return text(*font);
        if (name == "\\operatorname") return operator_name();
        if (contains(kNames, name)) return spelled(name.substr(1), false);
        if (contains(kNamesWithLimits, name)) return spelled(name.substr(1), true);
        if (name == "\\overline" || name == "\\underline") return add({.kind = name == "\\overline" ? MathKind::Overline : MathKind::Underline, .first = argument()});
        if (contains(kAccents, name)) {
            const MathSymbol *accent = find_math_symbol(name);
            return accent ? add({.kind = MathKind::Accent, .cp = accent->cp, .first = argument()}) : fail();
        }
        if (name == "\\begin") return environment();
        return box_command(name);
    }

    // Things that grow sideways, boxes, colours and room.
    MathIndex box_command(std::string_view name) {
        if (const auto *arrow = lookup(kArrows, name)) {
            const MathIndex below = optional_argument();
            return failed_ ? kNoMath : add({.kind = MathKind::Arrow, .cls = MathClass::Rel, .stretch = *arrow, .first = argument(), .second = below});
        }
        if (const auto *wide = lookup(kWide, name)) {
            const bool brace = wide->stretch >= MathStretch::OverBrace && wide->stretch <= MathStretch::UnderBracket;
            return add({.kind = MathKind::Wide, .cls = brace ? MathClass::Inner : MathClass::Ord, .stretch = wide->stretch, .below = wide->below, .first = argument()});
        }
        if (name == "\\overset" || name == "\\underset" || name == "\\stackrel") return stacked(name);
        if (name == "\\phantom") return painted(kHiddenColor, peek() == "{");
        if (name == "\\vphantom") return add({.kind = MathKind::Box, .level = MathBox::kNoWidth, .first = painted(kHiddenColor, peek() == "{")});
        if (const auto *box = lookup(kBoxes, name)) return add({.kind = MathKind::Box, .level = *box, .first = argument()});
        if (name == "\\smash") return smash();
        if (name == "\\raisebox") {
            const auto raise = length();
            return raise ? add({.kind = MathKind::Box, .first = text_box(), .raise = *raise}) : fail();
        }
        if (name == "\\kern" || name == "\\mkern" || name == "\\hskip" || name == "\\mskip" || name == "\\hspace") {
            if (name == "\\hspace") take_if("*");
            const auto amount = length();
            return amount ? add({.kind = MathKind::Space, .cls = MathClass::None, .length = *amount}) : fail();
        }
        if (name == "\\rule") return rule();
        if (const auto *stroke = lookup(kStrokes, name)) return add({.kind = MathKind::Enclosed, .enclosure = *stroke, .first = argument()});
        if (name == "\\fbox") return add({.kind = MathKind::Enclosed, .enclosure = MathEnclosure::Frame, .first = text_box()});
        if (name == "\\colorbox" || name == "\\fcolorbox") {
            const bool framed = name == "\\fcolorbox";
            const auto line = framed ? parse_color(raw_group()) : std::optional(kInheritColor), fill = failed_ ? std::nullopt : parse_color(raw_group());
            return line && fill ? add({.kind = MathKind::Enclosed, .enclosure = framed ? MathEnclosure::Frame : MathEnclosure::Fill, .first = text_box(), .color = *fill, .line_color = *line}) : fail();
        }
        if (name == "\\textcolor") {
            const auto color = parse_color(raw_group());
            return color && !failed_ ? painted(*color, peek() == "{") : fail();
        }
        if (name == "\\mathchoice") {
            constexpr int kChoices = 4;
            List list;
            for (int i = 0; i < kChoices && !failed_; i++) list.push(tree_, argument());
            return failed_ ? kNoMath : add({.kind = MathKind::Choice, .first = list.first});
        }
        return kNoMath;
    }

    MathIndex fraction_of(const FractionKind &kind, MathIndex above, MathIndex below) {
        return failed_ ? kNoMath : add({.kind = MathKind::Fraction, .style = kind.style, .level = kind.continued, .bar = kind.bar, .own_style = kind.own_style, .cp = kind.left, .right = kind.right, .first = above, .second = below});
    }

    MathClass class_like(MathIndex i) const { // of the first thing in a group, if it is a sign
        while (tree_.nodes[i].kind == MathKind::Row && tree_.nodes[i].first != kNoMath) i = tree_.nodes[i].first;
        const MathNode &n = tree_.nodes[i];
        return n.kind == MathKind::Symbol && (n.cls == MathClass::Bin || n.cls == MathClass::Rel) ? n.cls : MathClass::Ord;
    }

    MathIndex stacked(std::string_view name) {
        const bool above = name != "\\underset", relation = name == "\\stackrel"; // `name` is gone once an argument has been read
        const MathIndex small = argument(), base = failed_ ? kNoMath : argument();
        if (failed_) return kNoMath;
        const MathClass cls = relation ? MathClass::Rel : class_like(base);
        const MathIndex op = add({.kind = MathKind::Row, .cls = MathClass::Op, .level = !relation, .always_limits = true, .first = base});
        return add({.kind = MathKind::Scripts, .cls = cls, .first = op, .second = above ? small : kNoMath, .third = above ? kNoMath : small});
    }

    MathIndex smash() {
        uint8_t dropped = MathBox::kNoHeight | MathBox::kNoDepth;
        if (take_if("[")) {
            const std::string_view side = take();
            if ((side != "t" && side != "b") || !take_if("]")) return fail();
            dropped = side == "t" ? MathBox::kNoHeight : MathBox::kNoDepth;
        }
        return add({.kind = MathKind::Box, .level = dropped, .first = argument()});
    }

    MathIndex rule() {
        std::optional<MathLength> raise = MathLength{};
        if (take_if("[")) {
            raise = length();
            if (failed_ || !take_if("]")) return fail();
        }
        const auto width = length(), height = failed_ ? std::nullopt : length();
        return width && height && raise ? add({.kind = MathKind::Rule, .length = *width, .height = *height, .raise = *raise}) : fail();
    }

    std::optional<char16_t> delimiter() { // 0 for ".", which shows nothing
        const std::string_view token = take();
        if (token == ".") return 0;
        if (token == "<" || token == "\\lt" || token == "\\lang") return u'⟨';
        if (token == ">" || token == "\\gt" || token == "\\rang") return u'⟩';
        const MathSymbol *symbol = token.empty() ? nullptr : find_math_symbol(token);
        return symbol && kDelimiters.contains(symbol->cp) ? std::optional(symbol->cp) : std::nullopt;
    }

    MathIndex fenced() {
        const auto left = delimiter();
        if (!left) return fail();
        fences_++;
        const MathIndex inside = row();
        fences_--;
        if (!take_if("\\right")) return fail();
        const auto right = delimiter();
        return right ? add({.kind = MathKind::Fenced, .cls = MathClass::Inner, .cp = *left, .right = *right, .first = inside}) : fail();
    }

    MathIndex spelled(std::string_view letters, bool limits) {
        List list;
        for (const char c : letters) list.push(tree_, add({.kind = MathKind::Symbol, .cp = (char16_t)c}));
        return add({.kind = MathKind::Name, .cls = MathClass::Op, .limits = limits, .first = list.first});
    }

    MathIndex operator_name() {
        const bool limits = take_if("*");
        const auto around = std::exchange(alphabet_, MathFont::Main);
        const MathIndex inside = argument();
        alphabet_ = around;
        return failed_ ? kNoMath : add({.kind = MathKind::Name, .cls = MathClass::Op, .limits = limits, .first = inside});
    }

    // ---- Environments ----

    MathIndex environment() {
        const std::string name = raw_group();
        const Environment *const env = lookup(kEnvironments, name);
        if (!env) return fail();
        MathArray array{.gaps = env->gaps, .stretch = env->stretch, .loose = env->loose, .columns = std::string(env->columns)};
        if (env->argument == Environment::Columns) {
            array.columns = raw_group();
            std::erase_if(array.columns, is_blank);
            if (array.columns.find_first_not_of("lcr|:") != array.columns.npos || array.columns.find_first_of("lcr") == array.columns.npos) return fail();
        }
        if (env->argument == Environment::Count) raw_group();
        if (env->argument == Environment::Alignment && take_if("[")) {
            array.columns = std::string(take());
            if ((array.columns != "l" && array.columns != "c" && array.columns != "r") || !take_if("]")) return fail();
        }
        const MathIndex rows = array_rows(name, *env, array);
        if (failed_) return kNoMath;
        tree_.arrays.push_back(std::move(array));
        const MathIndex inside = add({.kind = MathKind::Array, .first = rows, .second = (MathIndex)(tree_.arrays.size() - 1)});
        return env->fenced ? add({.kind = MathKind::Fenced, .cls = MathClass::Inner, .cp = env->left, .right = env->right, .first = inside}) : inside;
    }

    MathIndex array_rows(std::string_view name, const Environment &env, MathArray &array) { // up to and with \end
        List rows;
        array.lines.push_back(lines());
        while (!failed_) {
            List cells;
            size_t count = 0;
            bool empty = false;
            do {
                const MathIndex cell = row();
                if (failed_) return kNoMath;
                empty = tree_.nodes[cell].first == kNoMath;
                const bool is_right_side = env.columns == "rl" && count % 2 == 1; // starts with nothing, so that its first sign gets its room
                if (is_right_side) {
                    const MathIndex nothing = add({.kind = MathKind::Row, .next = tree_.nodes[cell].first});
                    if (!failed_) tree_.nodes[cell].first = nothing;
                }
                cells.push(tree_, in_style(env.style, cell));
                count++;
            } while (take_if("&"));
            if (failed_) return kNoMath;
            const std::string_view token = take();
            if (token == "\\end") {
                if (raw_group() != name) return fail();
                if (!(empty && count == 1 && rows.first != kNoMath)) { rows.push(tree_, row_of(cells)); array.lines.emplace_back(); array.row_gaps.emplace_back(); }
                return rows.first;
            }
            if (token != "\\\\" && token != "\\cr") return fail();
            MathLength gap;
            if (at_ < source_.size() && source_[at_] == '[') {
                take();
                const auto wanted = length();
                if (!wanted || !take_if("]")) return fail();
                gap = *wanted;
            }
            rows.push(tree_, row_of(cells));
            array.row_gaps.push_back(gap);
            array.lines.push_back(lines());
        }
        return kNoMath;
    }

    std::string lines() {
        std::string out;
        while (true) {
            if (take_if("\\hline")) out += '-';
            else if (take_if("\\hdashline")) out += ':';
            else return out;
        }
    }

    // ---- Text, in which spaces count ----

    MathIndex text_box() { return in_style(MathStyle::Text, text(MathFont::Main)); } // the contents of a box start anew

    MathIndex text(MathFont font) {
        if (!take_if("{") || ++depth_ > kMaxDepth) return fail();
        const uint32_t color = color_;
        const auto alphabet = std::exchange(alphabet_, std::nullopt);
        List list;
        while (!failed_ && at_ < source_.size() && source_[at_] != '}') list.push(tree_, text_piece(font, list));
        alphabet_ = alphabet;
        color_ = color;
        depth_--;
        return !failed_ && take_if("}") ? row_of(list) : fail();
    }

    MathIndex text_piece(MathFont font, List &list) { // nothing if it only changes what follows
        const std::string_view token = token_at(at_);
        if (token == "$") {
            at_++;
            const MathIndex inside = row("$");
            return !failed_ && take_if("$") ? in_style(MathStyle::Text, inside) : fail();
        }
        if (token == "{") return text(font);
        for (const auto &[typed, cp] : {std::pair<std::string_view, char32_t>{"---", 0x2014}, {"--", 0x2013}, {"``", 0x201C}, {"''", 0x201D}})
            if (std::string_view(source_).substr(at_).starts_with(typed)) { at_ += typed.size(); return text_letter(font, cp); }
        if (token[0] != '\\') { at_ += token.size(); return text_letter(font, decode_utf8(token, 0).cp); }
        if (const auto *accent = lookup(kTextAccents, token)) {
            take();
            const bool braces = take_if("{");
            const std::string_view letter = take();
            const MathIndex base = letter.empty() || letter[0] == '\\' ? fail() : text_letter(font, decode_utf8(letter, 0).cp);
            return !failed_ && (!braces || take_if("}")) ? add({.kind = MathKind::Accent, .font = font, .cp = *accent, .first = base}) : fail();
        }
        if (switches(token, list)) return skip_after_command();
        constexpr size_t kEscaped = 2;
        if (token.size() == kEscaped && std::string_view("{}$_%#&").contains(token[1])) { at_ += kEscaped; return text_letter(font, (char32_t)token[1]); }
        const bool is_word = is_letter(token[1]);
        const MathIndex known = atom();
        if (is_word) skip_after_command();
        return known;
    }

    MathIndex skip_after_command() { while (at_ > 0 && is_letter(source_[at_ - 1]) && at_ < source_.size() && is_blank(source_[at_])) at_++; return kNoMath; }

    MathIndex text_letter(MathFont font, char32_t cp) {
        if (is_blank((char)cp) || cp == '~') cp = kNoBreakSpace;
        if (cp == '\'') cp = 0x2019;
        if (cp == '`') cp = 0x2018;
        for (const Accented &a : kAccented) {
            const size_t at = a.letters.find((char16_t)cp);
            if (cp < 0x10000 && at != a.letters.npos) return add({.kind = MathKind::Accent, .font = font, .cp = a.accent, .first = text_letter(font, (char32_t)a.bases[at])});
        }
        const MathFont chosen = math_metrics(font, cp) ? font : MathFont::Main;
        return math_metrics(chosen, cp) ? add({.kind = MathKind::Symbol, .font = chosen, .upright = true, .cp = (char16_t)cp}) : fail();
    }

    std::string source_; // macros are replaced in place
    size_t at_ = 0;
    MathTree tree_;
    std::optional<MathFont> alphabet_;
    uint32_t color_ = kInheritColor;
    int depth_ = 0, fences_ = 0;
    bool failed_ = false;
};

} // namespace

MathTree parse_math(std::string_view latex) { return Parser(latex).run(); }
