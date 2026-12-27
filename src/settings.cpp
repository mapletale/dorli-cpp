#include "settings.h"

namespace dorli {

namespace {

// Calls visit(name, field) for every setting.
template <typename S, typename Visit>
void each(S& s, const Visit& visit) {
    visit("language", s.language);
    visit("theme", s.theme);
    visit("bold", s.bold);
    visit("key_bar", s.key_bar);
    visit("mouse", s.mouse);
    visit("sort", s.sort);
    visit("sort_reverse", s.sort_reverse);
    visit("browser", s.browser);
    visit("details", s.details);
    visit("virtual", s.virtual_library);
    visit("justify", s.justify);
    visit("page_width", s.page_width);
    visit("pages", s.pages);
    visit("highlight", s.highlight);
    visit("online", s.online);
    visit("sources_off", s.sources_off);
    visit("dictionaries_off", s.dictionaries_off);
    visit("google_key", s.google_key);
}

void take(const Json& value, std::string& to) {
    if (value.is_string()) to = value;
}
void take(const Json& value, bool& to) {
    if (value.is_boolean()) to = value;
}
void take(const Json& value, int& to) {
    if (value.is_number_integer()) to = value;
}
void take(const Json& value, std::vector<std::string>& to) {
    if (!value.is_array()) return;
    to.clear();
    for (const Json& v : value) {
        if (v.is_string()) to.push_back(v);
    }
}

}  // namespace

Settings Settings::load(const Path& file) {
    Settings out;
    try {
        const auto data = parse_json(read_file(file));
        if (data && data->is_object()) out.other_ = *data;
    } catch (const DiskError&) {        // the first start
    }
    each(out, [&](const char* name, auto& field) {
        if (const auto i = out.other_.find(name); i != out.other_.end()) take(*i, field);
    });
    return out;
}

bool Settings::save(Disk& disk, const Path& file) const {
    Json data = other_;
    each(*this, [&](const char* name, const auto& field) { data[name] = field; });
    try {
        disk.make_dirs(file.parent_path());
        write_atomic(disk, file, dump_json(data));
        return true;
    } catch (const DiskError&) {
        return false;
    }
}

Path settings_file() {
    constexpr const char* name = "settings.json";
    if (!environment("DORLI_DATA").empty()) return data_dir() / name;
#ifdef _WIN32
    Path base = environment("APPDATA");
    if (base.empty()) base = home_dir();
#else
    Path base = environment("XDG_CONFIG_HOME");
    if (base.empty()) base = home_dir() / ".config";
#endif
    return base / "dorlib-cpp" / name;
}

}  // namespace dorli
