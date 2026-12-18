// Included after the kit's wide profile implementation so both use the
// same INI parser and filesystem overlay.
#include "ansi_profile.h"

#include <cstdlib>

namespace {
struct AnsiProfileLookup {
    bool found = false;
    std::string value;
    std::vector<std::string> names;
};

AnsiProfileLookup lookup_ansi_profile(uint32_t file, uint32_t section, uint32_t key)
{
    AnsiProfileLookup result;
    ProfileFile ini;
    if (!file || !profile_read(gm_str(file), ini)) {
        set_last_error(2); // ERROR_FILE_NOT_FOUND
        return result;
    }
    const std::string wanted_section = section ? gm_str(section) : "";
    const std::string wanted_key = key ? gm_str(key) : "";
    std::string current, name, value;
    for (const auto &line : ini.lines) {
        if (profile_section(line, current)) {
            if (!section)
                result.names.push_back(current);
            continue;
        }
        if (!section || !equal_name(current, wanted_section) || !profile_key(line, name, value))
            continue;
        if (!key)
            result.names.push_back(name);
        else if (equal_name(name, wanted_key)) {
            result.found = true;
            result.value = std::move(value);
            break;
        }
    }
    return result;
}
} // namespace

void vita_get_private_profile_int(X86 *cpu)
{
    const auto section = arg(cpu, 0), key = arg(cpu, 1);
    const auto result = section && key ? lookup_ansi_profile(arg(cpu, 3), section, key)
                                       : AnsiProfileLookup{};
    if (!result.found || result.value.empty()) {
        set_eax(cpu, arg(cpu, 2));
        return;
    }
    const char *value = result.value.c_str();
    const char *digits = value + (*value == '-' || *value == '+');
    const int base = digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X') ? 16 : 10;
    set_eax(cpu, static_cast<uint32_t>(std::strtoll(value, nullptr, base)));
}

void vita_get_private_profile_string(X86 *cpu)
{
    const auto out = arg(cpu, 3), cap = arg(cpu, 4);
    if (!out || !cap || !gm_valid(out, cap)) {
        set_eax(cpu, 0);
        return;
    }
    const auto section = arg(cpu, 0), key = arg(cpu, 1);
    const auto result = lookup_ansi_profile(arg(cpu, 5), section, key);
    if (section && key) {
        std::string fallback = arg(cpu, 2) ? gm_str(arg(cpu, 2)) : "";
        const auto last = fallback.find_last_not_of(' ');
        fallback.resize(last == std::string::npos ? 0 : last + 1);
        const auto &text = result.found ? result.value : fallback;
        set_eax(cpu, gm_put_str(out, text.c_str(), cap));
        return;
    }
    wr8(out, 0);
    if (cap == 1) {
        set_eax(cpu, 0);
        return;
    }
    uint32_t used = 0;
    for (const auto &name : result.names) {
        if (name.size() >= cap - used - 1) {
            gm_put_str(out + used, name.c_str(), cap - used - 1);
            wr8(out + cap - 1, 0);
            set_eax(cpu, cap - 2);
            return;
        }
        used += gm_put_str(out + used, name.c_str(), cap - used) + 1;
    }
    wr8(out + used, 0);
    if (!used)
        wr8(out + 1, 0);
    set_eax(cpu, used);
}
