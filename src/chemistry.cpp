// A port of mhchem 3.3.0 as it comes with KaTeX: runs its state machines and writes what they find as LaTeX.
// Copyright (c) 2011-2015 The MathJax Consortium, (c) 2015-2018 Martin Hensel. Licensed under the Apache License 2.0, see third_party/mhchem.
// Changed: rewritten in C++; LaTeX is written at once instead of from a list of objects; \color{red} without a group works.
#include "chemistry.h"
#include "chemistry_tables.h"
#include "pattern.h"

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

namespace {

using namespace mhchem;

constexpr size_t kMaxSource = 2000;
constexpr int kMaxDepth = 30, kMaxIdleSteps = 10;

enum class Machine : uint8_t { Ce, A, O, Text, Pq, Bd, Oxidation, TexMath, TexMathTight, Decimal, Pu, Pu2, PuDecimal };
constexpr std::span<const Transition> kMachines[] = {kCe, kA, kO, kText, kPq, kBd, kOxidation, kTexMath, kTexMathTight, kDecimal, kPu, kPu2, kPuDecimal};

struct Found { std::vector<std::string> parts; std::string_view rest; };

struct Pieces { // LaTeX, one for each thing that was recognized
    std::vector<std::string> items;
    bool escaped = false; // contains & or \\, which must not end up in braces
    void add(std::string item) { items.push_back(std::move(item)); }
    void add(Pieces other) {
        std::ranges::move(other.items, std::back_inserter(items));
        escaped |= other.escaped;
    }
    std::string joined() const { std::string out; for (const std::string &i : items) out += i; return out; }
};

struct Buffer {
    std::string a, b, p, o, q, d; // amount, then what stands left above, left below, in the middle, right below and right above
    std::string r, rdt, rd, rqt, rq; // arrow, and the kind and text of its labels
    std::string rm, text;
    enum { Plain, Kv, Oxidation } d_type = Plain;
    bool space_before = false, begins_with_bond = false;
    int parentheses = 0;
    void clear() { const bool bond = begins_with_bond; const int level = parentheses; *this = {}; begins_with_bond = bond; parentheses = level; }
};

bool matches(PatternId id, std::string_view text) { return match_start(kPatterns[id.index].regex, text).has_value(); }
bool matches_all(PatternId id, std::string_view text) { const auto m = match_start(kPatterns[id.index].regex, text); return m && m->whole.size() == text.size(); }

void replace_all(std::string &text, std::string_view from, std::string_view to) { for (size_t at = text.find(from); at != text.npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to); }
std::string without_dollars(std::string text) { std::erase(text, '$'); return text; }
std::string command(std::string_view name, std::string_view argument) { return std::string(name).append("{").append(argument).append("}"); }
std::string in_any_style(const std::string &fraction) { return "\\mathchoice{\\textstyle" + fraction + "}{" + fraction + "}{" + fraction + "}{" + fraction + "}"; }

template <size_t N> std::optional<std::string> look_up(const std::pair<std::string_view, std::string_view> (&table)[N], std::string_view name) {
    const auto found = std::ranges::find(table, name, &std::pair<std::string_view, std::string_view>::first);
    return found == std::end(table) ? std::nullopt : std::optional(std::string(found->second));
}

constexpr std::pair<std::string_view, std::string_view> kArrows[] = {
    {"->", "rightarrow"}, {"→", "rightarrow"}, {"⟶", "rightarrow"}, {"<-", "leftarrow"}, {"<->", "leftrightarrow"}, {"<-->", "rightleftarrows"}, {"<=>", "rightleftharpoons"}, {"⇌", "rightleftharpoons"}, {"<=>>", "rightequilibrium"}, {"<<=>", "leftequilibrium"}};
constexpr std::pair<std::string_view, std::string_view> kBonds[] = {
    {"-", "{-}"}, {"1", "{-}"}, {"=", "{=}"}, {"2", "{=}"}, {"#", "{\\equiv}"}, {"3", "{\\equiv}"}, {"~", "{\\tripledash}"}, {"~-", "{\\mathrlap{\\raisebox{-.1em}{$-$}}\\raisebox{.1em}{$\\tripledash$}}"},
    {"~=", "{\\mathrlap{\\raisebox{-.2em}{$-$}}\\mathrlap{\\raisebox{.2em}{$\\tripledash$}}-}"}, {"~--", "{\\mathrlap{\\raisebox{-.2em}{$-$}}\\mathrlap{\\raisebox{.2em}{$\\tripledash$}}-}"}, {"-~-", "{\\mathrlap{\\raisebox{-.2em}{$-$}}\\mathrlap{\\raisebox{.2em}{$-$}}\\tripledash}"},
    {"...", "{{\\cdot}{\\cdot}{\\cdot}}"}, {"....", "{{\\cdot}{\\cdot}{\\cdot}{\\cdot}}"}, {"->", "{\\rightarrow}"}, {"<-", "{\\leftarrow}"}, {"<", "{<}"}, {">", "{>}"}};
constexpr std::pair<std::string_view, std::string_view> kOperators[] = {
    {"+", " {}+{} "}, {"-", " {}-{} "}, {"=", " {}={} "}, {"<", " {}<{} "}, {">", " {}>{} "}, {"<<", " {}\\ll{} "}, {">>", " {}\\gg{} "}, {"\\pm", " {}\\pm{} "}, {"\\approx", " {}\\approx{} "}, {"$\\approx$", " {}\\approx{} "},
    {"v", " \\downarrow{} "}, {"(v)", " \\downarrow{} "}, {"^", " \\uparrow{} "}, {"(^)", " \\uparrow{} "}};

class Chemist {
public:
    std::optional<std::string> run(std::string_view source, Machine machine) {
        const Pieces pieces = go(source, machine);
        if (failed_) return {};
        const std::string latex = pieces.joined();
        return pieces.escaped || latex.empty() ? latex : "{" + latex + "}";
    }

private:
    // ---- Patterns ----

    static std::optional<size_t> edge(const Edge &e, std::string_view text) { // the length of what matches
        if (!e.is_pattern) return text.starts_with(e.text) ? std::optional(e.text.size()) : std::nullopt;
        const auto m = match_start(e.text, text);
        return m ? std::optional(m->whole.size()) : std::nullopt;
    }

    std::optional<Found> group(std::string_view input, const Edge &before, const Edge &begin, const Edge &end, const Edge &after) {
        const auto skipped = edge(before, input);
        if (!skipped) return {};
        input.remove_prefix(*skipped);
        const auto opening = edge(begin, input);
        if (!opening) return {};
        const Edge &closing = end.text.empty() ? after : end;
        int braces = 0;
        for (size_t at = *opening; at < input.size(); at++) {
            const auto closed = braces ? std::nullopt : edge(closing, input.substr(at));
            if (closed) return Found{{std::string(input.substr(0, end.text.empty() ? at : at + *closed))}, input.substr(at + *closed)};
            if (input[at] == '{') braces++;
            if (input[at] == '}' && --braces < 0) { failed_ = true; return {}; }
        }
        return {};
    }

    std::optional<Found> find(uint8_t index, std::string_view input) {
        const Pattern &p = kPatterns[index];
        switch (p.kind) {
            case Pattern::Groups: {
                auto first = group(input, p.before, p.begin, p.end, p.after);
                if (!first || (p.before2.text.empty() && p.begin2.text.empty())) return first;
                auto second = group(first->rest, p.before2, p.begin2, p.end2, p.after2);
                if (!second) return {};
                if (p.joined) return Found{{first->parts[0] + second->parts[0]}, second->rest};
                return Found{{first->parts[0], second->parts[0]}, second->rest};
            }
            case Pattern::Aggregation: {
                if (auto state = group(input, p.before, p.begin, p.end, p.after); state && match_start(kAfterAggregation, state->rest)) return state;
                return whole(kCrystalSystem, input);
            }
            case Pattern::Amount: {
                if (auto amount = whole(kAmount, input)) return amount;
                const auto math = group(input, "", "$", "$", "");
                const auto amount = math ? match_start(kMathAmount, math->parts[0]) : std::nullopt;
                return amount ? std::optional(Found{{std::string(amount->whole)}, input.substr(amount->whole.size())}) : std::nullopt;
            }
            case Pattern::Formula: return match_start(R"(\([a-z]+\)$)", input) ? std::nullopt : whole(p.regex, input);
            case Pattern::Number: {
                const auto m = match_start(p.regex, input);
                if (!m || m->whole.empty()) return {};
                return Found{{m->groups.begin(), m->groups.end()}, input.substr(m->whole.size())};
            }
            case Pattern::Regex: break;
        }
        const auto m = match_start(p.regex, input);
        if (!m) return {};
        return Found{{std::string(m->groups[0].empty() ? m->whole : m->groups[0])}, input.substr(m->whole.size())};
    }

    static std::optional<Found> whole(std::string_view pattern, std::string_view input) {
        const auto m = match_start(pattern, input);
        return m ? std::optional(Found{{std::string(m->whole)}, input.substr(m->whole.size())}) : std::nullopt;
    }

    // ---- Machines ----

    Pieces go(std::string_view input, Machine machine) {
        Pieces out;
        if (input.empty() || failed_) return out;
        if (++depth_ > kMaxDepth) { failed_ = true; return out; }
        Buffer buffer;
        uint8_t state = 0;
        size_t last_size = input.size();
        for (int idle = 0; !failed_; idle++) {
            if (input.size() != last_size) { idle = 0; last_size = input.size(); }
            if (idle > kMaxIdleSteps) failed_ = true;
            else if (step(input, state, buffer, machine, out)) break;
        }
        depth_--;
        return out;
    }

    bool step(std::string_view &input, uint8_t &state, Buffer &buffer, Machine machine, Pieces &out) { // true at the end
        const uint32_t bit = 1u << state;
        for (const Transition &t : kMachines[(size_t)machine]) {
            if (!(t.states.bits & bit)) continue;
            for (const uint8_t pattern : std::span(t.patterns.indices).first(t.patterns.count)) {
                const auto found = find(pattern, input);
                if (failed_) return true;
                if (!found) continue;
                for (const ChemistryStep &a : t.actions) if (a.what != Do::Nothing) perform(a, found->parts, buffer, machine, out);
                if (t.next.index != kSameState) state = t.next.index;
                if (input.empty() || failed_) return true;
                if (!t.revisit) input = found->rest;
                if (!t.go_on) return false;
            }
        }
        return false;
    }

    // ---- Actions ----

    std::string inner(std::string_view text, Machine machine) { return go(text, machine).joined(); }

    template <size_t N> void add_known(Pieces &out, const std::pair<std::string_view, std::string_view> (&table)[N], std::string_view name) {
        if (auto latex = look_up(table, name)) out.add(std::move(*latex));
        else failed_ = true;
    }

    void perform(const ChemistryStep &action, const std::vector<std::string> &parts, Buffer &b, Machine machine, Pieces &out) {
        const std::string &m = parts[0];
        const std::string_view option = action.option, kind = option.empty() ? std::string_view(m) : option;
        const auto both = [&](std::string_view name) { out.add(command(name, inner(parts[0], Machine::Ce)) + "{" + inner(parts[1], Machine::Ce) + "}"); };
        switch (action.what) {
            case Do::Nothing: return;
            case Do::Output: return output(b, machine, option, out);
            case Do::AddA: b.a += m; return;
            case Do::AddB: b.b += m; return;
            case Do::AddP: b.p += m; return;
            case Do::AddO: b.o += m; return;
            case Do::AddQ: b.q += m; return;
            case Do::AddD: b.d += m; return;
            case Do::AddRm: b.rm += m; return;
            case Do::AddText: b.text += m; return;
            case Do::Insert: return out.add(std::string(option));
            case Do::InsertText:
                if (option == "escape") { out.add(m + " "); out.escaped = true; }
                else out.add("{" + m + "}\\mkern1mu ");
                return;
            case Do::Copy: return out.add(m);
            case Do::Rm: return out.add(command("\\mathrm", m));
            case Do::Text: return out.add(go(m, Machine::Text));
            case Do::BracedText:
                out.add("{");
                out.add(go(m, Machine::Text));
                return out.add("}");
            case Do::TexMath: return out.add(go(m, Machine::TexMath));
            case Do::TexMathTight: return out.add(go(m, Machine::TexMathTight));
            case Do::Bond: return add_known(out, kBonds, kind);
            case Do::ColorSwitch: return out.add(command("\\color", m));
            case Do::Ce: return out.add(go(m, Machine::Ce));
            case Do::Half: return half(m, out);
            case Do::Decimal: return out.add(go(m, Machine::Decimal));
            case Do::OAfterD: {
                std::string mass = matches_all("digits", b.d) ? std::exchange(b.d, {}) : std::string{}; // belongs to what follows
                output(b, machine, {}, out);
                if (!mass.empty()) b.b = std::move(mass);
                b.o += m;
                return;
            }
            case Do::SetDKv:
                b.d = m;
                b.d_type = Buffer::Kv;
                return;
            case Do::ChargeOrBond:
                if (!b.begins_with_bond) { b.d = m; return; }
                output(b, machine, {}, out);
                return add_known(out, kBonds, "-");
            case Do::MinusAfter: return minus_after(m, option == "d", b, machine, out);
            case Do::AToO: b.o = std::exchange(b.a, {}); return;
            case Do::SpaceBefore: b.space_before = true; return;
            case Do::NoSpaceBefore: b.space_before = false; return;
            case Do::BeginsWithBond: b.begins_with_bond = true; return;
            case Do::NotWithBond: b.begins_with_bond = false; return;
            case Do::OpenParenthesis: b.parentheses++; return;
            case Do::CloseParenthesis: b.parentheses--; return;
            case Do::Aggregation: return out.add((machine == Machine::Ce ? "\\mskip2mu " : "\\mskip1mu ") + inner(m, Machine::O));
            case Do::Comma: {
                const std::string sign = m.substr(0, m.find_last_not_of(" \t\n") + 1);
                return out.add("{" + sign + (sign != m && b.parentheses == 0 ? "}\\mkern6mu " : "}\\mkern3mu "));
            }
            case Do::Oxidation:
                out.add("{");
                out.add(go(m, Machine::Oxidation));
                return out.add("}");
            case Do::Fraction: return both("\\frac");
            case Do::Overset: return both("\\overset");
            case Do::Underset: return both("\\underset");
            case Do::Underbrace: return out.add(command("\\underbrace", inner(parts[0], Machine::Ce)) + "_{" + inner(parts[1], Machine::Ce) + "}");
            case Do::Color: return out.add("{" + command("\\color", parts[0]) + "{" + inner(parts[1], machine) + "}}");
            case Do::SetR: b.r = m; return;
            case Do::SetRdt: b.rdt = m; return;
            case Do::SetRd: b.rd = m; return;
            case Do::SetRqt: b.rqt = m; return;
            case Do::SetRq: b.rq = m; return;
            case Do::Operator: return add_known(out, kOperators, kind);
            case Do::Roman: return out.add(command("\\mathrm", m));
            case Do::TightOperator: b.o += "{" + m + "}"; return;
            case Do::ENumber: return e_number(parts, out);
            case Do::PowerNumber:
                add_sign(m, out);
                out.add(go(parts[1], Machine::PuDecimal));
                return out.add("^{" + parts[2] + "}");
            case Do::Space: return out.add(machine == Machine::Pu ? "~" : "\\mkern3mu ");
            case Do::Dot: return out.add("\\mkern1mu{\\cdot}\\mkern1mu ");
            case Do::Power: b.rm += "^{" + m + "}"; return;
            case Do::OutputWhole: return digit_groups(std::exchange(b.text, {}), true, out);
            case Do::OutputDecimals: return digit_groups(std::exchange(b.text, {}), false, out);
        }
    }

    static void half(std::string m, Pieces &out) { // "1/2", "-n/2x"
        if (m.starts_with('+') || m.starts_with('-')) {
            out.add(m.substr(0, 1));
            m.erase(0, 1);
        }
        const auto n = match_start(R"(([0-9]+|\$[a-z]\$|[a-z])\/([0-9]+)(\$[a-z]\$|[a-z])?$)", m);
        if (!n) return;
        out.add(in_any_style("\\frac{" + without_dollars(std::string(n->groups[0])) + "}{" + std::string(n->groups[1]) + "}"));
        if (!n->groups[2].empty()) out.add(without_dollars(std::string(n->groups[2])) + " ");
    }

    void minus_after(const std::string &m, bool after_d, Buffer &b, Machine machine, Pieces &out) { // a hyphen or a bond
        const bool orbital = matches("orbital", b.o), latin = matches("one lowercase latin letter $", b.o);
        const bool hyphen = m == "-" && (matches_all("orbital", b.o) || matches("one lowercase greek letter $", b.o) || latin || matches("$one lowercase latin letter$ $", b.o));
        if (hyphen && b.a.empty() && b.b.empty() && b.p.empty() && b.d.empty() && b.q.empty() && !orbital && latin) b.o = "$" + b.o + "$";
        const bool charge = !hyphen && after_d && matches_all("digits", b.d);
        if (charge) b.d += m;
        output(b, machine, {}, out);
        if (hyphen) out.add("\\text{-}");
        else if (!charge) add_known(out, kBonds, m);
    }

    static void add_sign(const std::string &sign, Pieces &out) {
        if (sign == "+-" || sign == "+/-") out.add("\\pm ");
        else if (!sign.empty()) out.add(sign);
    }

    void e_number(const std::vector<std::string> &parts, Pieces &out) { // sign, number, uncertainty, "e" or "* 10^", its sign, exponent
        const std::string &number = parts[1], &uncertainty = parts[2], &times = parts[3], &times_sign = parts[4], &exponent = parts[5];
        add_sign(parts[0], out);
        if (!number.empty()) {
            out.add(go(number, Machine::PuDecimal));
            if (uncertainty.find_first_of(",.") != uncertainty.npos) out.add(go(uncertainty, Machine::PuDecimal));
            else if (!uncertainty.empty()) out.add(uncertainty);
            const std::string &sign = times_sign.empty() ? times : times_sign;
            if (!sign.empty()) out.add(sign == "e" || sign.starts_with('*') ? "\\cdot " : "\\times ");
        }
        if (!times.empty()) out.add("10^{" + exponent + "}");
    }

    static void digit_groups(const std::string &digits, bool whole, Pieces &out) { // of three, from the decimal point on
        constexpr size_t kGroup = 3, kUngrouped = 4;
        if (digits.size() <= kUngrouped) return out.add(digits);
        const size_t odd = digits.size() % kGroup;
        for (size_t at = 0, size = whole && odd ? odd : kGroup; at < digits.size(); at += size, size = kGroup) {
            if (at) out.add("\\mkern2mu ");
            out.add(digits.substr(at, size));
        }
    }

    // ---- What has been collected ----

    void output(Buffer &b, Machine machine, std::string_view follows, Pieces &out) {
        switch (machine) {
            case Machine::Ce:
                if (b.r.empty()) entity(b, follows, out);
                else arrow(b, out);
                return b.clear();
            case Machine::Text:
                if (!b.text.empty()) out.add(text(std::exchange(b.text, {})));
                return;
            case Machine::Pu: return unit(b, out);
            case Machine::Pu2:
                if (b.rm.empty()) return;
                if (const auto braced = group(b.rm, "{", "", "", "}"); braced && braced->rest.empty()) out.add(go(braced->parts[0], Machine::Pu));
                else if (!failed_) out.add(command("\\mathrm", b.rm));
                b.rm.clear();
                return;
            default:
                if (!b.o.empty()) out.add(std::exchange(b.o, {}) + " ");
        }
    }

    static std::string text(std::string content) {
        if (content.find_first_of("^_") == content.npos) return command("\\text", content);
        if (const size_t space = content.find(' '); space != content.npos) content.replace(space, 1, "~");
        if (const size_t hyphen = content.find('-'); hyphen != content.npos) content.replace(hyphen, 1, "\\text{-}");
        return command("\\mathrm", content);
    }

    void arrow(Buffer &b, Pieces &out) {
        const auto label = [&](const std::string &kind, const std::string &content) {
            if (kind == "M") return inner(content, Machine::TexMath);
            if (kind == "T") return text(content);
            return inner(content, Machine::Ce);
        };
        const std::string above = label(b.rdt, b.rd), below = label(b.rqt, b.rq);
        const auto name = look_up(kArrows, b.r);
        if (!name) { failed_ = true; return; }
        out.add("\\x" + *name + (below.empty() ? "" : "[{" + below + "}]") + "{" + above + "}");
    }

    void entity(Buffer &b, std::string_view follows, Pieces &out) {
        const bool nothing_beside = b.q.empty() && b.d.empty() && b.b.empty() && b.p.empty();
        if (b.a.empty() && b.o.empty() && nothing_beside && follows.empty()) return;
        if (b.space_before) out.add("~");
        if (b.o.empty() && nothing_beside && follows != kAmountFollows) b.o = std::exchange(b.a, {});
        else if (b.o.empty() && b.q.empty() && b.d.empty() && !(b.b.empty() && b.p.empty())) {
            b.o = std::exchange(b.a, {});
            b.d = std::exchange(b.b, {});
            b.q = std::exchange(b.p, {});
        } else if (!b.o.empty() && b.d_type == Buffer::Kv) {
            if (matches("d-oxidation$", b.d)) b.d_type = Buffer::Oxidation;
            else if (b.q.empty()) b.d_type = Buffer::Plain;
        }
        const std::string amount = inner(b.a, Machine::A), left_up = inner(b.b, Machine::Bd), left_down = inner(b.p, Machine::Pq), middle = inner(b.o, Machine::O), down = inner(b.q, Machine::Pq), up = inner(b.d, b.d_type == Buffer::Oxidation ? Machine::Oxidation : Machine::Bd);
        constexpr std::string_view kHigh = "{\\vphantom{X}}"; // scripts stand where they would beside a capital
        const auto guarded = [](const std::string &s) { return s.starts_with('+') || s.starts_with('-') ? "{" + s + "}" : s; };
        std::string s;
        if (!amount.empty()) s += guarded(amount) + "\\,";
        if (!left_up.empty() || !left_down.empty()) {
            s += std::string(kHigh) + "^{\\hphantom{" + left_up + "}}_{\\hphantom{" + left_down + "}}";
            s += std::string(kHigh) + "^{\\smash[t]{\\vphantom{2}}\\mathllap{" + left_up + "}}_{\\vphantom{2}\\mathllap{\\smash[t]{" + left_down + "}}}";
        }
        s += guarded(middle);
        const std::string upper = up.empty() ? "" : "^{" + up + "}", lower = down.empty() ? "" : "_{\\smash[t]{" + down + "}}";
        const auto apart = [&](const std::string &script) { if (!script.empty()) s.append(kHigh).append(script); };
        if (b.d_type == Buffer::Kv) apart(upper + lower);
        else if (b.d_type == Buffer::Oxidation) { apart(upper); apart(lower); }
        else { apart(lower); apart(upper); }
        out.add(std::move(s));
    }

    void unit(Buffer &b, Pieces &out) {
        for (std::string *part : {&b.d, &b.q}) {
            if (const auto braced = group(*part, "{", "", "", "}"); braced && braced->rest.empty()) *part = std::string(braced->parts[0]);
            for (const char *const scale : {"C", "F"}) for (const char *const degree : {"°", "^o", "^{o}"}) replace_all(*part, std::string(degree) + scale, std::string("{}^{\\circ}") + scale);
        }
        if (b.q.empty()) out.add(go(b.d, Machine::Pu2));
        else {
            Pieces above = go(b.d, Machine::Pu), below = go(b.q, Machine::Pu);
            if (b.o == "//") out.add(in_any_style("\\frac{" + above.joined() + "}{" + below.joined() + "}"));
            else {
                const bool wide = above.items.size() > 1 || below.items.size() > 1;
                out.add(std::move(above));
                out.add(wide ? "\\,/\\," : "/");
                out.add(std::move(below));
            }
        }
        b.clear();
    }

    int depth_ = 0;
    bool failed_ = false;
};

std::string normalized(std::string_view source) { // one space between words, and plain signs
    std::string out;
    for (const char c : source) {
        const bool blank = c == ' ' || c == '\n' || c == '\t' || c == '\r';
        if (!blank) out += c;
        else if (!out.ends_with(' ')) out += ' ';
    }
    for (const char *const dash : {"−", "–", "—", "‐"}) replace_all(out, dash, "-");
    replace_all(out, "…", "...");
    return out;
}

} // namespace

std::optional<std::string> chemistry_to_latex(std::string_view source, bool units) {
    if (source.size() > kMaxSource) return {};
    return Chemist().run(normalized(source), units ? Machine::Pu : Machine::Ce);
}
