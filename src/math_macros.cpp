// See math_macros.h. None of these may lead back to itself. Names with "@" are known to the parser only.
#include "math_macros.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace {

constexpr std::pair<std::string_view, std::string_view> kMacros[] = {
    {"\\ne", "\\mathrel{\\@not=}"}, {"\\neq", "\\mathrel{\\@not=}"}, {"≠", "\\mathrel{\\@not=}"}, {"\\not", "\\@not"}, {"\\notin", "\\mathrel{\\mathord{\\in}\\@back/\\@one}"}, {"∉", "\\notin"}, {"\\notni", "\\@not\\ni"},
    {"\\cdots", "\\@cdots"}, {"\\dotsb", "\\@cdots"}, {"\\dotsm", "\\@cdots"}, {"\\dotsi", "\\!\\@cdots"}, {"\\dotsc", "\\ldots"}, {"\\dotso", "\\ldots"}, {"\\dotsx", "\\ldots\\,"}, {"…", "\\ldots"}, {"\\vdots", "{\\varvdots\\rule{0pt}{15pt}}"}, {"⋮", "\\vdots"},
    {"\\implies", "\\;\\Longrightarrow\\;"}, {"\\impliedby", "\\;\\Longleftarrow\\;"}, {"\\iff", "\\;\\Longleftrightarrow\\;"},
    // Operators
    {"\\liminf", "\\operatorname*{lim\\,inf}"}, {"\\limsup", "\\operatorname*{lim\\,sup}"}, {"\\injlim", "\\operatorname*{inj\\,lim}"}, {"\\projlim", "\\operatorname*{proj\\,lim}"}, {"\\argmin", "\\operatorname*{arg\\,min}"}, {"\\argmax", "\\operatorname*{arg\\,max}"}, {"\\plim", "\\mathop{\\operatorname{plim}}\\limits"},
    {"\\varlimsup", "\\operatorname*{\\overline{lim}}"}, {"\\varliminf", "\\operatorname*{\\underline{lim}}"}, {"\\varinjlim", "\\operatorname*{\\underrightarrow{lim}}"}, {"\\varprojlim", "\\operatorname*{\\underleftarrow{lim}}"},
    {"\\bmod", "\\@one\\mathbin{\\mathrm{mod}}\\@one"}, {"\\pmod", "\\quad(\\mathrm{mod}\\,\\,#1)"}, {"\\pod", "\\quad(#1)"}, {"\\mod", "\\quad\\mathrm{mod}\\,\\,#1"},
    {"\\bra", "\\mathinner{\\langle{#1}|}"}, {"\\ket", "\\mathinner{|{#1}\\rangle}"}, {"\\braket", "\\mathinner{\\langle{#1}\\rangle}"}, {"\\Bra", "\\left\\langle#1\\right|"}, {"\\Ket", "\\left|#1\\right\\rangle"},
    // Colons
    {"\\colon", "\\@one\\@one\\mathord{:}\\,\\,"}, {"\\vcentcolon", "\\mathrel{\\mathop:}"}, {"\\ratio", "\\vcentcolon"}, {"\\dblcolon", "\\mathrel{\\vcentcolon\\mathrel{\\mkern-.9mu}\\vcentcolon}"}, {"\\coloncolon", "\\dblcolon"},
    {"\\coloneqq", "\\mathrel{\\vcentcolon\\mathrel{\\mkern-1.2mu}=}"}, {"\\colonequals", "\\coloneqq"}, {"≔", "\\coloneqq"}, {"\\eqqcolon", "\\mathrel{=\\mathrel{\\mkern-1.2mu}\\vcentcolon}"}, {"≕", "\\eqqcolon"}, {"\\coloneq", "\\mathrel{\\vcentcolon\\mathrel{\\mkern-1.2mu}\\mathrel{-}}"},
    // Room, boxes and piles
    {"\\hphantom", "\\smash{\\phantom{#1}}"}, {"\\mathstrut", "\\vphantom{(}"}, {"\\strut", "\\rule[-3.5pt]{0pt}{12pt}"}, {"\\llap", "\\mathllap{\\textrm{#1}}"}, {"\\rlap", "\\mathrlap{\\textrm{#1}}"}, {"\\clap", "\\mathclap{\\textrm{#1}}"},
    {"\\boxed", "\\fbox{$\\displaystyle{#1}$}"}, {"\\substack", "\\begin{subarray}{c}#1\\end{subarray}"}, {"\\underbar", "\\underline{\\text{#1}}"}, {"\\enskip", "\\enspace"}, {"\\nobreakspace", "~"},
    {"\\tripledash", "{\\vphantom{-}\\raisebox{2.56mu}{$\\mkern2mu\\tiny\\text{-}\\mkern1mu\\text{-}\\mkern1mu\\text{-}\\mkern2mu$}}"},
    // Letters
    {"\\N", "\\mathbb{N}"}, {"\\natnums", "\\mathbb{N}"}, {"\\Z", "\\mathbb{Z}"}, {"\\R", "\\mathbb{R}"}, {"\\reals", "\\mathbb{R}"}, {"\\Reals", "\\mathbb{R}"}, {"\\Q", "\\mathbb{Q}"}, {"\\Complex", "\\mathbb{C}"}, {"\\cnums", "\\mathbb{C}"}, {"\\Bbbk", "\\mathbb{k}"},
    {"\\imath", "\\@imath"}, {"\\jmath", "\\@jmath"}, {"ℬ", "\\mathscr{B}"}, {"ℰ", "\\mathscr{E}"}, {"ℱ", "\\mathscr{F}"}, {"ℋ", "\\mathscr{H}"}, {"ℐ", "\\mathscr{I}"}, {"ℒ", "\\mathscr{L}"}, {"ℳ", "\\mathscr{M}"}, {"ℛ", "\\mathscr{R}"},
    {"\\varGamma", "\\mathit{\\Gamma}"}, {"\\varDelta", "\\mathit{\\Delta}"}, {"\\varTheta", "\\mathit{\\Theta}"}, {"\\varLambda", "\\mathit{\\Lambda}"}, {"\\varXi", "\\mathit{\\Xi}"}, {"\\varPi", "\\mathit{\\Pi}"}, {"\\varSigma", "\\mathit{\\Sigma}"}, {"\\varUpsilon", "\\mathit{\\Upsilon}"}, {"\\varPhi", "\\mathit{\\Phi}"}, {"\\varPsi", "\\mathit{\\Psi}"}, {"\\varOmega", "\\mathit{\\Omega}"},
    {"\\Alpha", "\\mathrm{A}"}, {"\\Beta", "\\mathrm{B}"}, {"\\Chi", "\\mathrm{X}"}, {"\\Epsilon", "\\mathrm{E}"}, {"\\Eta", "\\mathrm{H}"}, {"\\Iota", "\\mathrm{I}"}, {"\\Kappa", "\\mathrm{K}"}, {"\\Mu", "\\mathrm{M}"}, {"\\Nu", "\\mathrm{N}"}, {"\\Omicron", "\\mathrm{O}"}, {"\\Rho", "\\mathrm{P}"}, {"\\Tau", "\\mathrm{T}"}, {"\\Zeta", "\\mathrm{Z}"},
    // Other names of symbols
    {"\\lang", "\\langle"}, {"\\rang", "\\rangle"}, {"\\infin", "\\infty"}, {"\\degree", "^\\circ"}, {"°", "^\\circ"}, {"−", "-"}, {"\\empty", "\\emptyset"}, {"\\exist", "\\exists"}, {"\\isin", "\\in"}, {"\\sdot", "\\cdot"}, {"\\bull", "\\bullet"}, {"\\plusmn", "\\pm"}, {"\\sub", "\\subset"}, {"\\sube", "\\subseteq"}, {"\\supe", "\\supseteq"}, {"\\real", "\\Re"}, {"\\image", "\\Im"}, {"\\weierp", "\\wp"}, {"\\alef", "\\aleph"}, {"\\thetasym", "\\vartheta"},
    {"\\larr", "\\leftarrow"}, {"\\rarr", "\\rightarrow"}, {"\\harr", "\\leftrightarrow"}, {"\\lrarr", "\\leftrightarrow"}, {"\\uarr", "\\uparrow"}, {"\\darr", "\\downarrow"}, {"\\lArr", "\\Leftarrow"}, {"\\Larr", "\\Leftarrow"}, {"\\rArr", "\\Rightarrow"}, {"\\Rarr", "\\Rightarrow"}, {"\\hArr", "\\Leftrightarrow"}, {"\\Harr", "\\Leftrightarrow"}, {"\\uArr", "\\Uparrow"}, {"\\dArr", "\\Downarrow"},
    {"\\ulcorner", "\\@ulcorner"}, {"\\urcorner", "\\@urcorner"}, {"\\llcorner", "\\@llcorner"}, {"\\lrcorner", "\\@lrcorner"}, {"\\gvertneqq", "\\@gvertneqq"}, {"\\lvertneqq", "\\@lvertneqq"}, {"\\ngeqq", "\\@ngeqq"}, {"\\ngeqslant", "\\@ngeqslant"}, {"\\nleqq", "\\@nleqq"}, {"\\nleqslant", "\\@nleqslant"}, {"\\nshortmid", "\\@nshortmid"}, {"\\nshortparallel", "\\@nshortparallel"}, {"\\nsubseteqq", "\\@nsubseteqq"}, {"\\nsupseteqq", "\\@nsupseteqq"}, {"\\varsubsetneq", "\\@varsubsetneq"}, {"\\varsubsetneqq", "\\@varsubsetneqq"}, {"\\varsupsetneq", "\\@varsupsetneq"}, {"\\varsupsetneqq", "\\@varsupsetneqq"},
};

} // namespace

const std::string_view *find_math_macro(std::string_view name) {
    if (name.empty() || (name[0] != '\\' && (unsigned char)name[0] < 0x80)) return nullptr;
    const auto found = std::ranges::find(kMacros, name, &std::pair<std::string_view, std::string_view>::first);
    return found == std::end(kMacros) ? nullptr : &found->second;
}
