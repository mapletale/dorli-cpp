#define PCRE2_CODE_UNIT_WIDTH 32
#include "regex.h"

#include <pcre2.h>

#include <stdexcept>

namespace dorli {

namespace {

static_assert(sizeof(PCRE2_UCHAR) == sizeof(char32_t));

const PCRE2_UCHAR* units(const char32_t* s) { return reinterpret_cast<const PCRE2_UCHAR*>(s); }

constexpr std::uint32_t steps = 20'000'000;

}  // namespace

Regex::Regex(std::string_view pattern, std::string_view options) {
    // No PCRE2_UTF: a text may have lone surrogates, and in 32-bit units nothing has to be decoded.
    std::uint32_t flags = PCRE2_UCP;
    for (const char c : options) flags |= c == 'i' ? PCRE2_CASELESS : c == 's' ? PCRE2_DOTALL : PCRE2_MULTILINE;
    const std::unique_ptr<pcre2_compile_context, decltype(&pcre2_compile_context_free)> context(
        pcre2_compile_context_create(nullptr), pcre2_compile_context_free);
    pcre2_set_newline(context.get(), PCRE2_NEWLINE_LF);
    const Text p = from_utf8(pattern);
    int error = 0;
    PCRE2_SIZE at = 0;
    pcre2_code* code = pcre2_compile(units(p.data()), p.size(), flags, &error, &at, context.get());
    if (!code) throw std::logic_error("bad regular expression: " + std::string(pattern));
    code_ = std::shared_ptr<void>(code, [](void* c) { pcre2_code_free(static_cast<pcre2_code*>(c)); });
}

std::optional<Match> Regex::find(TextView text, std::size_t from, bool at_start) const {
    const auto* code = static_cast<const pcre2_code*>(code_.get());
    const std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)> data(
        pcre2_match_data_create_from_pattern(code, nullptr), pcre2_match_data_free);
    const std::unique_ptr<pcre2_match_context, decltype(&pcre2_match_context_free)> context(
        pcre2_match_context_create(nullptr), pcre2_match_context_free);
    if (!data || !context) throw std::bad_alloc();
    pcre2_set_match_limit(context.get(), steps);
    static constexpr char32_t nothing[1] = {};
    const int n = pcre2_match(code, units(text.data() ? text.data() : nothing), text.size(), from,
                              at_start ? PCRE2_ANCHORED : 0, data.get(), context.get());
    if (n < 0) return std::nullopt;
    const std::uint32_t groups = pcre2_get_ovector_count(data.get());
    const PCRE2_SIZE* bounds = pcre2_get_ovector_pointer(data.get());
    Match m{text, std::vector<std::size_t>(2 * std::size_t{groups}, TextView::npos)};
    for (std::size_t i = 0; i < 2 * static_cast<std::size_t>(n); ++i) {
        if (bounds[i] != PCRE2_UNSET) m.bounds[i] = bounds[i];
    }
    return m;
}

Text Regex::replace(TextView text, const std::function<Text(const Match&)>& with) const {
    Text out;
    std::size_t from = 0;
    while (const auto m = search(text, from)) {
        out += text.substr(from, m->start() - from);
        out += with(*m);
        from = m->end();
        if (m->end() == m->start()) {           // an empty match
            if (from == text.size()) break;
            out += text[from++];
        }
    }
    return out += text.substr(from);
}

Text Regex::replace(TextView text, TextView with) const {
    return replace(text, [&](const Match&) { return Text(with); });
}

std::vector<Text> Regex::split(TextView text) const {
    std::vector<Text> out;
    std::size_t from = 0;
    while (const auto m = search(text, from)) {
        if (m->end() == m->start()) break;
        out.emplace_back(text.substr(from, m->start() - from));
        from = m->end();
    }
    out.emplace_back(text.substr(from));
    return out;
}

}  // namespace dorli
