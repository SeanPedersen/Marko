// Recursive descent over the source. Whatever is not known makes the whole formula fail, so that it is shown as it was typed.
#include "math_parse.h"
#include "text.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace {

constexpr int kMaxDepth = 60;
constexpr size_t kMaxSource = 20000, kMaxNodes = kNoMath - 1;
constexpr char16_t kPrime = 0x2032, kNoBreakSpace = 0xA0;

template <typename T> using Named = std::pair<std::string_view, T>;

template <typename T, size_t N> const T *lookup(const Named<T> (&table)[N], std::string_view name) {
    const auto found = std::ranges::find(table, name, &Named<T>::first);
    return found == std::end(table) ? nullptr : &found->second;
}

// Commands that stand for other LaTeX, as in KaTeX. None of them may lead back to itself.
constexpr Named<std::string_view> kMacros[] = {
    {"\\ne", "\\mathrel{\\@not=}"}, {"\\neq", "\\mathrel{\\@not=}"}, {"≠", "\\mathrel{\\@not=}"}, {"\\not", "\\@not"}, {"\\notin", "\\mathrel{\\mathord{\\in}\\@back/\\@one}"}, {"∉", "\\notin"},
    {"\\cdots", "\\@cdots"}, {"\\dotsb", "\\@cdots"}, {"\\dotsm", "\\@cdots"}, {"\\dotsi", "\\!\\@cdots"}, {"\\dots", "\\ldots"}, {"\\dotsc", "\\ldots"}, {"\\dotso", "\\ldots"}, {"…", "\\ldots"},
    {"\\implies", "\\;\\Longrightarrow\\;"}, {"\\impliedby", "\\;\\Longleftarrow\\;"}, {"\\iff", "\\;\\Longleftrightarrow\\;"},
    {"\\liminf", "\\operatorname*{lim\\,inf}"}, {"\\limsup", "\\operatorname*{lim\\,sup}"}, {"\\argmin", "\\operatorname*{arg\\,min}"}, {"\\argmax", "\\operatorname*{arg\\,max}"},
    {"\\N", "\\mathbb{N}"}, {"\\Z", "\\mathbb{Z}"}, {"\\R", "\\mathbb{R}"}, {"\\Q", "\\mathbb{Q}"}, {"\\Complex", "\\mathbb{C}"},
    {"\\bmod", "\\@one\\mathbin{\\mathrm{mod}}\\@one"}, {"\\pmod", "\\quad(\\mathrm{mod}\\,\\,#1)"}, {"\\colon", "\\@one\\@one\\mathord{:}\\,\\,"}, {"\\coloneqq", "\\mathrel{:=}"},
    {"\\imath", "\\@imath"}, {"\\jmath", "\\@jmath"}, {"\\bra", "\\mathinner{\\langle{#1}|}"}, {"\\ket", "\\mathinner{|{#1}\\rangle}"}, {"\\braket", "\\mathinner{\\langle{#1}\\rangle}"}, {"\\lang", "\\langle"}, {"\\rang", "\\rangle"}, {"\\infin", "\\infty"}, {"\\degree", "^\\circ"}, {"°", "^\\circ"}, {"−", "-"},
};

constexpr std::string_view kNames[] = {"\\arccos", "\\arcsin", "\\arctan", "\\arg", "\\cos", "\\cosec", "\\cosh", "\\cot", "\\coth", "\\csc", "\\deg", "\\dim", "\\exp", "\\hom", "\\ker", "\\lg", "\\ln", "\\log", "\\sec", "\\sin", "\\sinh", "\\tan", "\\tanh"};
constexpr std::string_view kNamesWithLimits[] = {"\\det", "\\gcd", "\\inf", "\\lim", "\\max", "\\min", "\\Pr", "\\sup"};
constexpr std::string_view kIntegrals[] = {"\\int", "\\iint", "\\iiint", "\\oint", "∫", "∬", "∭", "∮"}; // big, but their limits stay at the side

struct Spacing { float amount = 0; bool in_mu = true; };
constexpr Named<Spacing> kSpaces[] = {
    {"\\,", {3}}, {"\\thinspace", {3}}, {"\\:", {4}}, {"\\>", {4}}, {"\\medspace", {4}}, {"\\;", {5}}, {"\\thickspace", {5}}, {"\\!", {-3}}, {"\\negthinspace", {-3}}, {"\\negmedspace", {-4}}, {"\\negthickspace", {-5}},
    {"\\@one", {1}}, {"\\@back", {-10}}, {"\\enspace", {0.5f, false}}, {"\\quad", {1, false}}, {"\\qquad", {2, false}}};

constexpr Named<MathStyle> kStyles[] = {{"\\displaystyle", MathStyle::Display}, {"\\textstyle", MathStyle::Text}, {"\\scriptstyle", MathStyle::Script}, {"\\scriptscriptstyle", MathStyle::ScriptScript}};

constexpr Named<MathClass> kClasses[] = {{"\\mathord", MathClass::Ord}, {"\\mathop", MathClass::Op}, {"\\mathbin", MathClass::Bin}, {"\\mathrel", MathClass::Rel}, {"\\mathopen", MathClass::Open}, {"\\mathclose", MathClass::Close}, {"\\mathpunct", MathClass::Punct}, {"\\mathinner", MathClass::Inner}};

struct Fraction { bool bar = true; char16_t left = 0, right = 0; bool own_style = false; MathStyle style = MathStyle::Display; };
constexpr Named<Fraction> kFractions[] = {
    {"\\frac", {}}, {"\\dfrac", {.own_style = true}}, {"\\tfrac", {.own_style = true, .style = MathStyle::Text}},
    {"\\binom", {.bar = false, .left = '(', .right = ')'}}, {"\\dbinom", {.bar = false, .left = '(', .right = ')', .own_style = true}}, {"\\tbinom", {.bar = false, .left = '(', .right = ')', .own_style = true, .style = MathStyle::Text}}};

constexpr Named<MathFont> kAlphabets[] = {{"\\mathrm", MathFont::Main}, {"\\mathbf", MathFont::MainBold}, {"\\bold", MathFont::MainBold}, {"\\mathnormal", MathFont::Italic}, {"\\mathcal", MathFont::Calligraphic}, {"\\mathbb", MathFont::Ams}, {"\\Bbb", MathFont::Ams}};
constexpr Named<MathFont> kTexts[] = {{"\\text", MathFont::Main}, {"\\textrm", MathFont::Main}, {"\\textnormal", MathFont::Main}, {"\\mbox", MathFont::Main}, {"\\textbf", MathFont::MainBold}};

constexpr std::string_view kAccents[] = {"\\acute", "\\grave", "\\ddot", "\\tilde", "\\bar", "\\breve", "\\check", "\\hat", "\\vec", "\\dot", "\\mathring"};

struct Sized { uint8_t level = 0; MathClass cls = MathClass::Ord; };
constexpr Named<Sized> kSized[] = {
    {"\\big", {1}}, {"\\Big", {2}}, {"\\bigg", {3}}, {"\\Bigg", {4}},
    {"\\bigl", {1, MathClass::Open}}, {"\\Bigl", {2, MathClass::Open}}, {"\\biggl", {3, MathClass::Open}}, {"\\Biggl", {4, MathClass::Open}},
    {"\\bigr", {1, MathClass::Close}}, {"\\Bigr", {2, MathClass::Close}}, {"\\biggr", {3, MathClass::Close}}, {"\\Biggr", {4, MathClass::Close}},
    {"\\bigm", {1, MathClass::Rel}}, {"\\Bigm", {2, MathClass::Rel}}, {"\\biggm", {3, MathClass::Rel}}, {"\\Biggm", {4, MathClass::Rel}}};

constexpr std::u16string_view kDelimiters = u"()[]{}⌊⌋⌈⌉∣∥⟨⟩/\\↑↓↕⇑⇓⇕⟮⟯⎰⎱";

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
            else if (source_[at_] == ' ' || source_[at_] == '\n' || source_[at_] == '\t') at_++;
            else return;
        }
    }

    std::string_view peek() { // a command or a character; empty at the end
        skip_spaces();
        if (at_ >= source_.size()) return {};
        const std::string_view rest = std::string_view(source_).substr(at_);
        if (rest[0] != '\\' || rest.size() == 1) return rest.substr(0, decode_utf8(rest, 0).length);
        size_t end = 1;
        if (rest[1] == '@') end++; // only in macros of our own
        while (end < rest.size() && is_letter(rest[end])) end++;
        return rest.substr(0, end > 1 ? end : 1 + decode_utf8(rest, 1).length);
    }

    std::string_view take() { const std::string_view token = peek(); at_ += token.size(); return token; }
    bool take_if(std::string_view wanted) { if (peek() != wanted) return false; at_ += wanted.size(); return true; }

    MathIndex fail() { failed_ = true; at_ = source_.size(); return kNoMath; }

    MathIndex add(const MathNode &node) {
        if (tree_.nodes.size() >= kMaxNodes) return fail();
        tree_.nodes.push_back(node);
        return (MathIndex)(tree_.nodes.size() - 1);
    }

    // ---- Structure ----

    struct List { // siblings in order
        MathIndex first = kNoMath, last = kNoMath;
        void push(MathTree &tree, MathIndex node) {
            if (node == kNoMath) return;
            if (first == kNoMath) first = node; else tree.nodes[last].next = node;
            last = node;
        }
    };

    // Up to a closing brace, \right, `stop` or the end, none of which are taken.
    MathIndex row(std::string_view stop = {}) {
        if (++depth_ > kMaxDepth) return fail();
        List list;
        while (!failed_) {
            const std::string_view token = peek();
            if (token.empty() || token == "}" || token == "\\right" || token == stop) break;
            list.push(tree_, with_scripts());
        }
        depth_--;
        return add({.kind = MathKind::Row, .first = list.first});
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
            } else if (const auto *macro = lookup(kMacros, next); macro && macro->starts_with('^')) expand(next, *macro);
            else if (next == "^" || next == "_") return fail(); // twice
            else break;
        }
        if (primes.first != kNoMath) {
            primes.push(tree_, above);
            above = add({.kind = MathKind::Row, .first = primes.first});
        }
        if (failed_ || (above == kNoMath && below == kNoMath)) return base;
        return add({.kind = MathKind::Scripts, .cls = base == kNoMath ? MathClass::Ord : tree_.nodes[base].cls, .first = base, .second = above, .third = below});
    }

    size_t end_of_argument(size_t from) const { // of a group with its braces or a single token
        if (from >= source_.size() || source_[from] != '{') return Parser(std::string_view(source_).substr(from)).peek().size() + from;
        int depth = 0;
        for (size_t at = from; at < source_.size(); at++) {
            if (source_[at] == '\\') at++;
            else if (source_[at] == '{') depth++;
            else if (source_[at] == '}' && --depth == 0) return at + 1;
        }
        return from;
    }

    void expand(std::string_view token, std::string_view replacement) {
        size_t size = token.size(); // `token` points into the source
        if (source_.size() > kMaxSource) { fail(); return; }
        std::string text(replacement);
        if (const size_t place = text.find("#1"); place != text.npos) {
            const size_t begin = source_.find_first_not_of(" \n\t", at_ + size), end = begin == source_.npos ? begin : end_of_argument(begin);
            if (begin == source_.npos || end == begin) { fail(); return; }
            text.replace(place, 2, "{" + source_.substr(begin, end - begin) + "}");
            size = end - at_;
        }
        if (is_letter(text.back()) && at_ + size < source_.size() && is_letter(source_[at_ + size])) text += ' ';
        source_.replace(at_, size, text);
    }

    MathIndex group(MathClass cls = MathClass::Ord) { // after its opening brace
        const MathIndex inside = row();
        if (failed_ || !take_if("}")) return fail();
        tree_.nodes[inside].cls = cls;
        return inside;
    }

    MathIndex argument() { // a group or a single symbol
        const std::string_view token = peek();
        if (token.empty() || token == "}" || token == "^" || token == "_" || token == "&") return fail();
        if (++depth_ > kMaxDepth) return fail();
        const MathIndex result = atom();
        depth_--;
        return result;
    }

    MathIndex atom() {
        const std::string_view token = peek();
        if (const auto *macro = lookup(kMacros, token)) { expand(token, *macro); return with_scripts_inside_macro(); }
        take();
        if (token == "{") return group();
        if (token == "~" || token == "\\ " || token == "\\space" || token == "\\\n") return add({.kind = MathKind::Symbol, .cls = MathClass::None, .cp = kNoBreakSpace});
        if (token[0] == '\\') if (const MathIndex known = command(token); known != kNoMath || failed_) return known;
        const MathSymbol *symbol = find_math_symbol(token);
        return symbol && symbol->group != SymbolGroup::Accent && token != "\\smallint" ? add(node_for(token, *symbol)) : fail();
    }

    MathIndex with_scripts_inside_macro() { return peek().empty() ? fail() : atom(); }

    MathNode node_for(std::string_view token, const MathSymbol &symbol) const {
        MathNode node{.kind = MathKind::Symbol, .cls = class_of(symbol.group), .font = symbol.ams ? MathFont::Ams : MathFont::Main, .cp = symbol.cp};
        if (symbol.group == SymbolGroup::BigOp) {
            node.kind = MathKind::BigOp;
            node.cls = MathClass::Op;
            node.limits = std::ranges::find(kIntegrals, token) == std::end(kIntegrals);
            return node;
        }
        const bool letter = symbol.group == SymbolGroup::Letter;
        if (letter && math_metrics(MathFont::Italic, symbol.cp)) node.font = MathFont::Italic;
        if (alphabet_ && (letter || symbol.group == SymbolGroup::Ord) && math_metrics(*alphabet_, symbol.cp)) node.font = *alphabet_;
        node.overlaps = token == "\\@not";
        return node;
    }

    // Empty without failure if `name` is a plain symbol.
    MathIndex command(std::string_view name) {
        if (const auto *space = lookup(kSpaces, name)) return add({.kind = MathKind::Space, .cls = MathClass::None, .in_mu = space->in_mu, .amount = space->amount});
        if (const auto *style = lookup(kStyles, name)) return add({.kind = MathKind::Style, .cls = MathClass::None, .style = *style});
        if (const auto *fraction = lookup(kFractions, name)) {
            const MathIndex above = argument(), below = failed_ ? kNoMath : argument();
            return add({.kind = MathKind::Fraction, .style = fraction->style, .bar = fraction->bar, .own_style = fraction->own_style, .cp = fraction->left, .right = fraction->right, .first = above, .second = below});
        }
        if (name == "\\sqrt") return root();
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
            return failed_ ? kNoMath : add({.kind = MathKind::Row, .cls = *cls, .limits = *cls == MathClass::Op, .first = inside});
        }
        if (const auto *alphabet = lookup(kAlphabets, name)) {
            const auto around = std::exchange(alphabet_, *alphabet);
            const MathIndex inside = argument();
            alphabet_ = around;
            return inside;
        }
        if (const auto *font = lookup(kTexts, name)) return text(*font);
        if (name == "\\operatorname") return operator_name();
        if (std::ranges::find(kNames, name) != std::end(kNames)) return spelled(name.substr(1), false);
        if (std::ranges::find(kNamesWithLimits, name) != std::end(kNamesWithLimits)) return spelled(name.substr(1), true);
        if (name == "\\overline" || name == "\\underline") return add({.kind = name == "\\overline" ? MathKind::Overline : MathKind::Underline, .first = argument()});
        if (std::ranges::find(kAccents, name) != std::end(kAccents)) {
            const MathSymbol *accent = find_math_symbol(name);
            return accent ? add({.kind = MathKind::Accent, .cp = accent->cp, .first = argument()}) : fail();
        }
        return kNoMath;
    }

    MathIndex root() {
        MathIndex index = kNoMath;
        if (take_if("[")) {
            index = row("]");
            if (!take_if("]")) return fail();
        }
        return add({.kind = MathKind::Root, .first = argument(), .second = index});
    }

    std::optional<char16_t> delimiter() { // 0 for ".", which shows nothing
        const std::string_view token = take();
        if (token == ".") return 0;
        if (token == "<" || token == "\\lt") return u'⟨';
        if (token == ">" || token == "\\gt") return u'⟩';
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

    MathIndex text(MathFont font) { // in which spaces count
        if (!take_if("{")) return fail();
        List list;
        while (at_ < source_.size() && source_[at_] != '}') {
            if (source_[at_] == '\\') at_++; // "\{", "\_" and the like; commands fail below, as they have no symbol
            const Decoded d = decode_utf8(source_, at_);
            const bool escaped_letter = at_ > 0 && source_[at_ - 1] == '\\' && is_letter(source_[at_]), special = source_[at_] == '$' || source_[at_] == '{';
            char32_t cp = d.cp == ' ' || d.cp == '\n' || d.cp == '~' ? kNoBreakSpace : d.cp;
            if (cp == '\'') cp = 0x2019;
            if (escaped_letter || (special && (at_ == 0 || source_[at_ - 1] != '\\')) || !math_metrics(font, cp)) return fail();
            list.push(tree_, add({.kind = MathKind::Symbol, .font = font, .upright = true, .cp = (char16_t)cp}));
            at_ += d.length;
        }
        if (!take_if("}")) return fail();
        return add({.kind = MathKind::Row, .first = list.first});
    }

    std::string source_; // macros are replaced in place
    size_t at_ = 0;
    MathTree tree_;
    std::optional<MathFont> alphabet_;
    int depth_ = 0, fences_ = 0;
    bool failed_ = false;
};

} // namespace

MathTree parse_math(std::string_view latex) { return Parser(latex).run(); }
