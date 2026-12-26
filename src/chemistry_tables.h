// The patterns and state machines of mhchem, taken from KaTeX's contrib/mhchem/mhchem.js (version 3.3.0). Only included by chemistry.cpp.
// Copyright (c) 2011-2015 The MathJax Consortium, (c) 2015-2018 Martin Hensel. Licensed under the Apache License 2.0, see third_party/mhchem.
// Changed: rewritten from JavaScript to C++, with the names of patterns, states and actions resolved when compiling.
#pragma once
#include <array>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace mhchem {

#define SMALL_GREEK "alpha|beta|gamma|delta|epsilon|zeta|eta|theta|iota|kappa|lambda|mu|nu|xi|omicron|pi|rho|sigma|tau|upsilon|phi|chi|psi|omega"
#define ALL_GREEK SMALL_GREEK "|Gamma|Delta|Theta|Lambda|Xi|Pi|Sigma|Upsilon|Phi|Psi|Omega"
#define END_OF_COMMAND R"((?:\s+|\{\}|(?![a-zA-Z])))"

// ---- Patterns ----

struct Edge { // where a group begins or ends: plain text or a pattern
    std::string_view text;
    bool is_pattern = false;
    constexpr Edge(const char *plain = "") : text(plain) {}
    constexpr Edge(const char *pattern, bool) : text(pattern), is_pattern(true) {}
};
constexpr Edge kCommand{R"(\\[a-zA-Z]+\{)", true}, kBeforeBrace{R"((?=\{))", true};

struct Pattern {
    enum Kind : uint8_t { Regex, Groups, Aggregation, Amount, Formula, Number } kind = Regex; // Number: gives all groups
    std::string_view name, regex;
    Edge before, begin, end, after;     // Groups: `before` and `after` are not part of what is found
    Edge before2, begin2, end2, after2; // the second group, if there is one
    bool joined = false;                // both groups are given as one text
};

constexpr Pattern regex(std::string_view name, std::string_view text) { return {.name = name, .regex = text}; }
constexpr Pattern groups(std::string_view name, Edge before, Edge begin, Edge end, Edge after, Edge before2 = "", Edge begin2 = "", Edge end2 = "", Edge after2 = "", bool joined = false) {
    return {.kind = Pattern::Groups, .name = name, .before = before, .begin = begin, .end = end, .after = after, .before2 = before2, .begin2 = begin2, .end2 = end2, .after2 = after2, .joined = joined};
}

constexpr Pattern kPatterns[] = {
    regex("empty", R"($)"), regex("else", R"(.)"), regex("else2", R"(.)"), regex("space", R"(\s)"), regex("space A", R"(\s(?=[A-Z\\$]))"), regex("space$", R"(\s$)"), regex("a-z", R"([a-z])"), regex("x", R"(x)"), regex("x$", R"(x$)"), regex("i$", R"(i$)"),
    regex("letters", R"((?:[a-zA-Zα-ωΑ-Ω?@]|(?:\\(?:)" ALL_GREEK ")" END_OF_COMMAND "))+"), regex("\\greek", R"(\\(?:)" ALL_GREEK ")" END_OF_COMMAND),
    regex("one lowercase latin letter $", R"((?:([a-z])(?:$|[^a-zA-Z]))$)"), regex("$one lowercase latin letter$ $", R"(\$(?:([a-z])(?:$|[^a-zA-Z]))\$$)"),
    regex("one lowercase greek letter $", R"((?:\$?[α-ω]\$?|\$?\\(?:)" SMALL_GREEK R"()\s*\$?))" END_OF_COMMAND "$"),
    regex("digits", R"([0-9]+)"), regex("-9.,9", R"([+\-]?(?:[0-9]+(?:[,.][0-9]+)?|[0-9]*(?:\.[0-9]+)))"), regex("-9.,9 no missing 0", R"([+\-]?[0-9]+(?:[.,][0-9]+)?)"),
    {.kind = Pattern::Number, .name = "(-)(9.,9)(e)(99)", .regex = R"((\+\-|\+\/\-|\+|\-|\\pm\s?)?([0-9]+(?:[,.][0-9]+)?|[0-9]*(?:\.[0-9]+))?(\((?:[0-9]+(?:[,.][0-9]+)?|[0-9]*(?:\.[0-9]+))\))?(?:([eE]|\s*(\*|x|\\times|×)\s*10\^)([+\-]?[0-9]+|\{[+\-]?[0-9]+\}))?)"},
    {.kind = Pattern::Number, .name = "(-)(9)^(-9)", .regex = R"((\+\-|\+\/\-|\+|\-|\\pm\s?)?([0-9]+(?:[,.][0-9]+)?|[0-9]*(?:\.[0-9]+)?)\^([+\-]?[0-9]+|\{[+\-]?[0-9]+\}))"},
    {.kind = Pattern::Aggregation, .name = "state of aggregation $", .begin = {R"(\([a-z]{1,3}(?=[\),]))", true}, .end = ")"},
    regex("_{(state of aggregation)}$", R"(_\{(\([a-z]{1,3}\))\})"), regex("{[(", R"((?:\\\{|\[|\())"), regex(")]}", R"((?:\)|\]|\\\}))"), regex(", ", R"([,;]\s*)"), regex(",", R"([,;])"), regex(".", R"([.])"), regex(". ", R"(([.⋅·•])\s*)"), regex("...", R"(\.\.\.(?=$|[^.]))"), regex("* ", R"(([*])\s*)"),
    groups("^{(...)}", "^{", "", "", "}"), groups("^($...$)", "^", "$", "$", ""), regex("^a", R"(\^([0-9]+|[^\\_]))"), groups("^\\x{}{}", "^", kCommand, "}", "", "", "{", "}", "", true), groups("^\\x{}", "^", kCommand, "}", ""), regex("^\\x", R"(\^(\\[a-zA-Z]+)\s*)"), regex("^(-1)", R"(\^(-?\d+))"), regex("'", R"(')"),
    groups("_{(...)}", "_{", "", "", "}"), groups("_($...$)", "_", "$", "$", ""), regex("_9", R"(_([+\-]?[0-9]+|[^\\]))"), groups("_\\x{}{}", "_", kCommand, "}", "", "", "{", "}", "", true), groups("_\\x{}", "_", kCommand, "}", ""), regex("_\\x", R"(_(\\[a-zA-Z]+)\s*)"), regex("^_", R"((?:\^(?=_)|\_(?=\^)|[\^_]$))"),
    regex("{}", R"(\{\})"), groups("{...}", "", "{", "}", ""), groups("{(...)}", "{", "", "", "}"), groups("$...$", "", "$", "$", ""), groups("${(...)}$", "${", "", "", "}$"), groups("$(...)$", "$", "", "", "$"),
    regex("=<>", R"([=<>])"), regex("#", R"([#≡])"), regex("+", R"(\+)"), regex("-$", R"(-(?=[\s_},;\]/]|$|\([a-z]+\)))"), regex("-9", R"(-(?=[0-9]))"), regex("- orbital overlap", R"(-(?=(?:[spd]|sp)(?:$|[\s,;\)\]\}])))"), regex("-", R"(-)"),
    regex("pm-operator", R"((?:\\pm|\$\\pm\$|\+-|\+\/-))"), regex("operator", R"((?:\+|(?:[\-=<>]|<<|>>|\\approx|\$\\approx\$)(?=\s|$|-?[0-9])))"), regex("arrowUpDown", R"((?:v|\(v\)|\^|\(\^\))(?=$|[\s,;\)\]\}]))"),
    groups("\\bond{(...)}", "\\bond{", "", "", "}"), regex("->", R"((?:<->|<-->|->|<-|<=>>|<<=>|<=>|[→⟶⇌]))"), regex("CMT", R"([CMT](?=\[))"), groups("[(...)]", "[", "", "", "]"), regex("1st-level escape", R"((&|\\\\|\\hline)\s*)"), regex("\\,", R"((?:\\[,\ ;:]))"),
    groups("\\x{}{}", "", kCommand, "}", "", "", "{", "}", "", true), groups("\\x{}", "", kCommand, "}", ""), regex("\\ca", R"(\\ca(?:\s+|(?![a-zA-Z])))"), regex("\\x", R"((?:\\[a-zA-Z]+\s*|\\[_&{}%]))"), regex("orbital", R"((?:[0-9]{1,2}[spdfgh]|[0-9]{0,2}sp)(?=$|[^a-zA-Z]))"), regex("others", R"([\/~|])"),
    groups("\\frac{(...)}", "\\frac{", "", "", "}", "{", "", "", "}"), groups("\\overset{(...)}", "\\overset{", "", "", "}", "{", "", "", "}"), groups("\\underset{(...)}", "\\underset{", "", "", "}", "{", "", "", "}"), groups("\\underbrace{(...)}", "\\underbrace{", "", "", "}_", "{", "", "", "}"),
    groups("\\color{(...)}0", "\\color{", "", "", "}"), groups("\\color{(...)}{(...)}1", "\\color{", "", "", "}", "{", "", "", "}"), groups("\\color(...){(...)}2", "\\color", "\\", "", kBeforeBrace, "{", "", "", "}"), groups("\\ce{(...)}", "\\ce{", "", "", "}"),
    regex("oxidation$", R"((?:[+-][IVX]+|\\pm\s*0|\$\\pm\$\s*0)$)"), regex("d-oxidation$", R"((?:[+-]?\s?[IVX]+|\\pm\s*0|\$\\pm\$\s*0)$)"), regex("roman numeral", R"([IVX]+)"), regex("1/2$", R"([+\-]?(?:[0-9]+|\$[a-z]\$|[a-z])\/[0-9]+(?:\$[a-z]\$|[a-z])?$)"),
    {.kind = Pattern::Amount, .name = "amount"}, {.kind = Pattern::Amount, .name = "amount2"}, regex("(KV letters),", R"((?:[A-Z][a-z]{0,2}|i)(?=,))"),
    {.kind = Pattern::Formula, .name = "formula$", .regex = R"((?:[a-z]|(?:[0-9\ \+\-\,\.\(\)]+[a-z])+[0-9\ \+\-\,\.\(\)]*|(?:[a-z][0-9\ \+\-\,\.\(\)]+)+[a-z]?)$)"},
    regex("uprightEntities", R"((?:pH|pOH|pC|pK|iPr|iBu)(?=$|[^a-zA-Z]))"), regex("/", R"(\s*(\/)\s*)"), regex("//", R"(\s*(\/\/)\s*)"), regex("*", R"(\s*[*.]\s*)"),
};

constexpr std::string_view kAmount = R"((?:(?:(?:\([+\-]?[0-9]+\/[0-9]+\)|[+\-]?(?:[0-9]+|\$[a-z]\$|[a-z])\/[0-9]+|[+\-]?[0-9]+[.,][0-9]+|[+\-]?\.[0-9]+|[+\-]?[0-9]+)(?:[a-z](?=\s*[A-Z]))?)|[+\-]?[a-z](?=\s*[A-Z])|\+(?!\s)))";
constexpr std::string_view kMathAmount = R"(\$(?:\(?[+\-]?(?:[0-9]*[a-z]?[+\-])?[0-9]*[a-z](?:[+\-][0-9]*[a-z]?)?\)?|\+|-)\$$)";
constexpr std::string_view kAfterAggregation = R"((?:$|[\s,;\)\]\}]))", kCrystalSystem = R"((?:\((?:\\ca\s?)?\$[amothc]\$\)))";

#undef SMALL_GREEK
#undef ALL_GREEK
#undef END_OF_COMMAND

consteval uint8_t pattern_index(std::string_view name) {
    for (size_t i = 0; i < std::size(kPatterns); i++) if (kPatterns[i].name == name) return (uint8_t)i;
    throw "no such pattern";
}

struct PatternId { uint8_t index; consteval PatternId(const char *name) : index(pattern_index(name)) {} };

struct PatternList { // "a|b"
    std::array<uint8_t, 6> indices{};
    uint8_t count = 0;
    consteval PatternList(const char *names) {
        for (std::string_view rest = names;;) {
            const size_t bar = rest.find('|');
            indices[count++] = pattern_index(rest.substr(0, bar));
            if (bar == rest.npos) return;
            rest.remove_prefix(bar + 1);
        }
    }
};

// ---- States ----

constexpr std::string_view kStates[] = {"0", "1", "2", "3", "a", "as", "b", "p", "bp", "o", "q", "d", "D", "qd", "qD", "dq", "r", "rt", "rd", "rdt", "rdq", "c0", "f", "!f", "/"};
constexpr uint8_t kSameState = 0xFF;

consteval uint8_t state_index(std::string_view name) {
    for (size_t i = 0; i < std::size(kStates); i++) if (kStates[i] == name) return (uint8_t)i;
    throw "no such state";
}

struct State { uint8_t index = kSameState; constexpr State() = default; consteval State(const char *name) : index(state_index(name)) {} };

struct StateSet { // "0|1|2", or "*" for all
    uint32_t bits = 0;
    consteval StateSet(const char *names) {
        if (std::string_view(names) == "*") { bits = ~0u; return; }
        for (std::string_view rest = names;;) {
            const size_t bar = rest.find('|');
            bits |= 1u << state_index(rest.substr(0, bar));
            if (bar == rest.npos) return;
            rest.remove_prefix(bar + 1);
        }
    }
};

// ---- Actions ----

enum class Do : uint8_t {
    Nothing, Output, AddA, AddB, AddP, AddO, AddQ, AddD, AddRm, AddText, Insert, InsertText, Copy, Rm, Text, BracedText, TexMath, TexMathTight, Bond, ColorSwitch, Ce, Half, Decimal,
    OAfterD, SetDKv, ChargeOrBond, MinusAfter, AToO, SpaceBefore, NoSpaceBefore, BeginsWithBond, NotWithBond, OpenParenthesis, CloseParenthesis, Aggregation, Comma, Oxidation, Fraction, Overset, Underset, Underbrace, Color,
    SetR, SetRdt, SetRd, SetRqt, SetRq, Operator, Roman, TightOperator, ENumber, PowerNumber, Space, Dot, Power, OutputWhole, OutputDecimals,
};
struct ChemistryStep { Do what = Do::Nothing; std::string_view option = {}; };

struct Transition {
    PatternList patterns;
    StateSet states;
    std::array<ChemistryStep, 4> actions{};
    State next{};
    bool revisit = false, go_on = false; // revisit: what matched is not used up; go_on: later lines are tried as well
};

constexpr std::string_view kEntityFollows = "1", kAmountFollows = "2"; // for Do::Output

// ---- Machines ----

constexpr Transition kCe[] = {
    {"empty", "*", {{{Do::Output}}}},
    {.patterns = "else", .states = "0|1|2", .actions = {{{Do::NotWithBond}}}, .revisit = true, .go_on = true},
    {"oxidation$", "0", {{{Do::Oxidation}}}},
    {"CMT", "r", {{{Do::SetRdt}}}, "rt"},
    {"CMT", "rd", {{{Do::SetRqt}}}, "rdt"},
    {"arrowUpDown", "0|1|2|as", {{{Do::NoSpaceBefore}, {Do::Output}, {Do::Operator}}}, "1"},
    {"uprightEntities", "0|1|2", {{{Do::AddO}, {Do::Output}}}, "1"},
    {"orbital", "0|1|2|3", {{{Do::AddO}}}, "o"},
    {"->", "0|1|2|3", {{{Do::SetR}}}, "r"},
    {"->", "a|as", {{{Do::Output}, {Do::SetR}}}, "r"},
    {"->", "*", {{{Do::Output}, {Do::SetR}}}, "r"},
    {"+", "o", {{{Do::SetDKv}}}, "d"},
    {"+", "d|D", {{{Do::AddD}}}, "d"},
    {"+", "q", {{{Do::AddD}}}, "qd"},
    {"+", "qd|qD", {{{Do::AddD}}}, "qd"},
    {"+", "dq", {{{Do::Output}, {Do::AddD}}}, "d"},
    {"+", "3", {{{Do::NoSpaceBefore}, {Do::Output}, {Do::Operator}}}, "0"},
    {"amount", "0|2", {{{Do::AddA}}}, "a"},
    {"pm-operator", "0|1|2|a|as", {{{Do::NoSpaceBefore}, {Do::Output}, {Do::Operator, "\\pm"}}}, "0"},
    {"operator", "0|1|2|a|as", {{{Do::NoSpaceBefore}, {Do::Output}, {Do::Operator}}}, "0"},
    {"-$", "o|q", {{{Do::ChargeOrBond}, {Do::Output}}}, "qd"},
    {"-$", "d", {{{Do::AddD}}}, "d"},
    {"-$", "D", {{{Do::Output}, {Do::Bond, "-"}}}, "3"},
    {"-$", "q", {{{Do::AddD}}}, "qd"},
    {"-$", "qd", {{{Do::AddD}}}, "qd"},
    {"-$", "qD|dq", {{{Do::Output}, {Do::Bond, "-"}}}, "3"},
    {"-9", "3|o", {{{Do::Output}, {Do::Insert, "\\text{-}"}}}, "3"},
    {"- orbital overlap", "o|d", {{{Do::Output}, {Do::Insert, "\\text{-}"}}}, "2"},
    {"-", "0|1|2", {{{Do::Output, kEntityFollows}, {Do::BeginsWithBond}, {Do::Bond, "-"}}}, "3"},
    {"-", "3", {{{Do::Bond, "-"}}}},
    {"-", "a", {{{Do::Output}, {Do::Insert, "\\text{-}"}}}, "2"},
    {"-", "as", {{{Do::Output, kAmountFollows}, {Do::Bond, "-"}}}, "3"},
    {"-", "b", {{{Do::AddB}}}},
    {"-", "o|q", {{{Do::MinusAfter}}}, "2"},
    {"-", "d|qd|dq", {{{Do::MinusAfter, "d"}}}, "2"},
    {"-", "D|qD|p", {{{Do::Output}, {Do::Bond, "-"}}}, "3"},
    {"amount2", "1|3", {{{Do::AddA}}}, "a"},
    {"letters", "0|1|2|3|a|as|b|p|bp|o", {{{Do::AddO}}}, "o"},
    {"letters", "q|dq", {{{Do::Output}, {Do::AddO}}}, "o"},
    {"letters", "d|D|qd|qD", {{{Do::OAfterD}}}, "o"},
    {"digits", "o", {{{Do::AddQ}}}, "q"},
    {"digits", "d|D", {{{Do::AddQ}}}, "dq"},
    {"digits", "q", {{{Do::Output}, {Do::AddO}}}, "o"},
    {"digits", "a", {{{Do::AddO}}}, "o"},
    {"space A", "b|p|bp"},
    {"space", "a", {}, "as"},
    {"space", "0", {{{Do::NoSpaceBefore}}}},
    {"space", "1|2", {{{Do::SpaceBefore}}}},
    {"space", "r|rt|rd|rdt|rdq", {{{Do::Output}}}, "0"},
    {"space", "*", {{{Do::Output}, {Do::SpaceBefore}}}, "1"},
    {"1st-level escape", "1|2", {{{Do::Output}, {Do::InsertText, "escape"}}}},
    {"1st-level escape", "*", {{{Do::Output}, {Do::InsertText, "escape"}}}, "0"},
    {"[(...)]", "r|rt", {{{Do::SetRd}}}, "rd"},
    {"[(...)]", "rd|rdt", {{{Do::SetRq}}}, "rdq"},
    {"...", "o|d|D|dq|qd|qD", {{{Do::Output}, {Do::Bond, "..."}}}, "3"},
    {"...", "*", {{{Do::Output, kEntityFollows}, {Do::Insert, "\\ldots "}}}, "1"},
    {". |* ", "*", {{{Do::Output}, {Do::Insert, "\\,{\\cdot}\\,"}}}, "1"},
    {"state of aggregation $", "*", {{{Do::Output}, {Do::Aggregation}}}, "1"},
    {"{[(", "a|as|o", {{{Do::AddO}, {Do::Output}, {Do::OpenParenthesis}}}, "2"},
    {"{[(", "0|1|2|3", {{{Do::AddO}, {Do::Output}, {Do::OpenParenthesis}}}, "2"},
    {"{[(", "*", {{{Do::Output}, {Do::AddO}, {Do::Output}, {Do::OpenParenthesis}}}, "2"},
    {")]}", "0|1|2|3|b|p|bp|o", {{{Do::AddO}, {Do::CloseParenthesis}}}, "o"},
    {")]}", "a|as|d|D|q|qd|qD|dq", {{{Do::Output}, {Do::AddO}, {Do::CloseParenthesis}}}, "o"},
    {", ", "*", {{{Do::Output}, {Do::Comma}}}, "0"},
    {"^_", "*"},
    {"^{(...)}|^($...$)", "0|1|2|as", {{{Do::AddB}}}, "b"},
    {"^{(...)}|^($...$)", "p", {{{Do::AddB}}}, "bp"},
    {"^{(...)}|^($...$)", "3|o", {{{Do::SetDKv}}}, "D"},
    {"^{(...)}|^($...$)", "q", {{{Do::AddD}}}, "qD"},
    {"^{(...)}|^($...$)", "d|D|qd|qD|dq", {{{Do::Output}, {Do::AddD}}}, "D"},
    {"^a|^\\x{}{}|^\\x{}|^\\x|'", "0|1|2|as", {{{Do::AddB}}}, "b"},
    {"^a|^\\x{}{}|^\\x{}|^\\x|'", "p", {{{Do::AddB}}}, "bp"},
    {"^a|^\\x{}{}|^\\x{}|^\\x|'", "3|o", {{{Do::SetDKv}}}, "d"},
    {"^a|^\\x{}{}|^\\x{}|^\\x|'", "q", {{{Do::AddD}}}, "qd"},
    {"^a|^\\x{}{}|^\\x{}|^\\x|'", "d|qd|D|qD", {{{Do::AddD}}}},
    {"^a|^\\x{}{}|^\\x{}|^\\x|'", "dq", {{{Do::Output}, {Do::AddD}}}, "d"},
    {"_{(state of aggregation)}$", "d|D|q|qd|qD|dq", {{{Do::Output}, {Do::AddQ}}}, "q"},
    {"_{(...)}|_($...$)|_9|_\\x{}{}|_\\x{}|_\\x", "0|1|2|as", {{{Do::AddP}}}, "p"},
    {"_{(...)}|_($...$)|_9|_\\x{}{}|_\\x{}|_\\x", "b", {{{Do::AddP}}}, "bp"},
    {"_{(...)}|_($...$)|_9|_\\x{}{}|_\\x{}|_\\x", "3|o", {{{Do::AddQ}}}, "q"},
    {"_{(...)}|_($...$)|_9|_\\x{}{}|_\\x{}|_\\x", "d|D", {{{Do::AddQ}}}, "dq"},
    {"_{(...)}|_($...$)|_9|_\\x{}{}|_\\x{}|_\\x", "q|qd|qD|dq", {{{Do::Output}, {Do::AddQ}}}, "q"},
    {"=<>", "0|1|2|3|a|as|o|q|d|D|qd|qD|dq", {{{Do::Output, kAmountFollows}, {Do::Bond}}}, "3"},
    {"#", "0|1|2|3|a|as|o", {{{Do::Output, kAmountFollows}, {Do::Bond, "#"}}}, "3"},
    {"{}", "*", {{{Do::Output, kEntityFollows}}}, "1"},
    {"{...}", "0|1|2|3|a|as|b|p|bp", {{{Do::AddO}}}, "o"},
    {"{...}", "o|d|D|q|qd|qD|dq", {{{Do::Output}, {Do::AddO}}}, "o"},
    {"$...$", "a", {{{Do::AddA}}}},
    {"$...$", "0|1|2|3|as|b|p|bp|o", {{{Do::AddO}}}, "o"},
    {"$...$", "as|o", {{{Do::AddO}}}},
    {"$...$", "q|d|D|qd|qD|dq", {{{Do::Output}, {Do::AddO}}}, "o"},
    {"\\bond{(...)}", "*", {{{Do::Output, kAmountFollows}, {Do::Bond}}}, "3"},
    {"\\frac{(...)}", "*", {{{Do::Output, kEntityFollows}, {Do::Fraction}}}, "3"},
    {"\\overset{(...)}", "*", {{{Do::Output, kAmountFollows}, {Do::Overset}}}, "3"},
    {"\\underset{(...)}", "*", {{{Do::Output, kAmountFollows}, {Do::Underset}}}, "3"},
    {"\\underbrace{(...)}", "*", {{{Do::Output, kAmountFollows}, {Do::Underbrace}}}, "3"},
    {"\\color{(...)}{(...)}1|\\color(...){(...)}2", "*", {{{Do::Output, kAmountFollows}, {Do::Color}}}, "3"},
    {"\\color{(...)}0", "*", {{{Do::Output, kAmountFollows}, {Do::ColorSwitch}}}},
    {"\\ce{(...)}", "*", {{{Do::Output, kAmountFollows}, {Do::Ce}}}, "3"},
    {"\\,", "*", {{{Do::Output, kEntityFollows}, {Do::Copy}}}, "1"},
    {"\\x{}{}|\\x{}|\\x", "0|1|2|3|a|as|b|p|bp|o|c0", {{{Do::AddO}, {Do::Output}}}, "3"},
    {"\\x{}{}|\\x{}|\\x", "*", {{{Do::Output}, {Do::AddO}, {Do::Output}}}, "3"},
    {"others", "*", {{{Do::Output, kEntityFollows}, {Do::Copy}}}, "3"},
    {"else2", "a", {{{Do::AToO}}}, "o", true},
    {"else2", "as", {{{Do::Output}, {Do::SpaceBefore}}}, "1", true},
    {"else2", "r|rt|rd|rdt|rdq", {{{Do::Output}}}, "0", true},
    {"else2", "*", {{{Do::Output}, {Do::Copy}}}, "3"},
};

constexpr Transition kA[] = {
    {"empty", "*"},
    {"1/2$", "0", {{{Do::Half}}}},
    {"else", "0", {}, "1", true},
    {"$(...)$", "*", {{{Do::TexMathTight}}}, "1"},
    {",", "*", {{{Do::Insert, "{,}"}}}},
    {"else2", "*", {{{Do::Copy}}}},
};

constexpr Transition kO[] = {
    {"empty", "*"},
    {"1/2$", "0", {{{Do::Half}}}},
    {"else", "0", {}, "1", true},
    {"letters", "*", {{{Do::Rm}}}},
    {"\\ca", "*", {{{Do::Insert, "{\\sim}"}}}},
    {"\\x{}{}|\\x{}|\\x", "*", {{{Do::Copy}}}},
    {"${(...)}$|$(...)$", "*", {{{Do::TexMath}}}},
    {"{(...)}", "*", {{{Do::BracedText}}}},
    {"else2", "*", {{{Do::Copy}}}},
};

constexpr Transition kText[] = {
    {"empty", "*", {{{Do::Output}}}},
    {"{...}", "*", {{{Do::AddText}}}},
    {"${(...)}$|$(...)$", "*", {{{Do::TexMath}}}},
    {"\\greek", "*", {{{Do::Output}, {Do::Rm}}}},
    {"\\,|\\x{}{}|\\x{}|\\x", "*", {{{Do::Output}, {Do::Copy}}}},
    {"else", "*", {{{Do::AddText}}}},
};

constexpr Transition kPq[] = {
    {"empty", "*"},
    {"state of aggregation $", "*", {{{Do::Aggregation}}}},
    {"i$", "0", {}, "!f", true},
    {"(KV letters),", "0", {{{Do::Rm}}}, "0"},
    {"formula$", "0", {}, "f", true},
    {"1/2$", "0", {{{Do::Half}}}},
    {"else", "0", {}, "!f", true},
    {"${(...)}$|$(...)$", "*", {{{Do::TexMath}}}},
    {"{(...)}", "*", {{{Do::Text}}}},
    {"a-z", "f", {{{Do::TexMath}}}},
    {"letters", "*", {{{Do::Rm}}}},
    {"-9.,9", "*", {{{Do::Decimal}}}},
    {",", "*", {{{Do::InsertText, "comma"}}}},
    {"\\color{(...)}{(...)}1|\\color(...){(...)}2", "*", {{{Do::Color}}}},
    {"\\color{(...)}0", "*", {{{Do::ColorSwitch}}}},
    {"\\ce{(...)}", "*", {{{Do::Ce}}}},
    {"\\,|\\x{}{}|\\x{}|\\x", "*", {{{Do::Copy}}}},
    {"else2", "*", {{{Do::Copy}}}},
};

constexpr Transition kBd[] = {
    {"empty", "*"},
    {"x$", "0", {}, "!f", true},
    {"formula$", "0", {}, "f", true},
    {"else", "0", {}, "!f", true},
    {"-9.,9 no missing 0", "*", {{{Do::Decimal}}}},
    {".", "*", {{{Do::Insert, "\\mkern1mu \\bullet\\mkern1mu "}}}},
    {"a-z", "f", {{{Do::TexMath}}}},
    {"x", "*", {{{Do::Insert, "{\\times}"}}}},
    {"letters", "*", {{{Do::Rm}}}},
    {"'", "*", {{{Do::Insert, "\\prime "}}}},
    {"${(...)}$|$(...)$", "*", {{{Do::TexMath}}}},
    {"{(...)}", "*", {{{Do::Text}}}},
    {"\\color{(...)}{(...)}1|\\color(...){(...)}2", "*", {{{Do::Color}}}},
    {"\\color{(...)}0", "*", {{{Do::ColorSwitch}}}},
    {"\\ce{(...)}", "*", {{{Do::Ce}}}},
    {"\\,|\\x{}{}|\\x{}|\\x", "*", {{{Do::Copy}}}},
    {"else2", "*", {{{Do::Copy}}}},
};

constexpr Transition kOxidation[] = {
    {"empty", "*"},
    {"roman numeral", "*", {{{Do::Roman}}}},
    {"${(...)}$|$(...)$", "*", {{{Do::TexMath}}}},
    {"else", "*", {{{Do::Copy}}}},
};

constexpr Transition kTexMath[] = {
    {"empty", "*", {{{Do::Output}}}},
    {"\\ce{(...)}", "*", {{{Do::Output}, {Do::Ce}}}},
    {"{...}|\\,|\\x{}{}|\\x{}|\\x", "*", {{{Do::AddO}}}},
    {"else", "*", {{{Do::AddO}}}},
};

constexpr Transition kTexMathTight[] = {
    {"empty", "*", {{{Do::Output}}}},
    {"\\ce{(...)}", "*", {{{Do::Output}, {Do::Ce}}}},
    {"{...}|\\,|\\x{}{}|\\x{}|\\x", "*", {{{Do::AddO}}}},
    {"-|+", "*", {{{Do::TightOperator}}}},
    {"else", "*", {{{Do::AddO}}}},
};

constexpr Transition kDecimal[] = {
    {"empty", "*"},
    {",", "*", {{{Do::Insert, "{,}"}}}},
    {"else", "*", {{{Do::Copy}}}},
};

constexpr Transition kPu[] = {
    {"empty", "*", {{{Do::Output}}}},
    {"space$", "*", {{{Do::Output}, {Do::Space}}}},
    {"{[(|)]}", "0|a", {{{Do::Copy}}}},
    {"(-)(9)^(-9)", "0", {{{Do::PowerNumber}}}, "a"},
    {"(-)(9.,9)(e)(99)", "0", {{{Do::ENumber}}}, "a"},
    {"space", "0|a"},
    {"pm-operator", "0|a", {{{Do::Operator, "\\pm"}}}, "0"},
    {"operator", "0|a", {{{Do::Copy}}}, "0"},
    {"//", "d", {{{Do::AddO}}}, "/"},
    {"/", "d", {{{Do::AddO}}}, "/"},
    {"{...}|else", "0|d", {{{Do::AddD}}}, "d"},
    {"{...}|else", "a", {{{Do::Space}, {Do::AddD}}}, "d"},
    {"{...}|else", "/|q", {{{Do::AddQ}}}, "q"},
};

constexpr Transition kPu2[] = {
    {"empty", "*", {{{Do::Output}}}},
    {"*", "*", {{{Do::Output}, {Do::Dot}}}, "0"},
    {"\\x", "*", {{{Do::AddRm}}}},
    {"space", "*", {{{Do::Output}, {Do::Space}}}, "0"},
    {"^{(...)}|^(-1)", "1", {{{Do::Power}}}},
    {"-9.,9", "0", {{{Do::AddRm}}}, "0"},
    {"-9.,9", "1", {{{Do::Power}}}, "0"},
    {"{...}|else", "*", {{{Do::AddRm}}}, "1"},
};

constexpr Transition kPuDecimal[] = {
    {"empty", "0", {{{Do::OutputWhole}}}},
    {"empty", "o", {{{Do::OutputDecimals}}}},
    {",", "0", {{{Do::OutputWhole}, {Do::Insert, "{,}"}}}, "o"},
    {".", "0", {{{Do::OutputWhole}, {Do::Copy}}}, "o"},
    {"else", "*", {{{Do::AddText}}}},
};

} // namespace mhchem
