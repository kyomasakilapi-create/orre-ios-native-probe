#include "pad_script.h"

#include <charconv>
#include <string_view>

namespace {
std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == value.npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

std::string_view take(std::string_view &text, char separator) {
    const auto index = text.find(separator);
    const auto part = text.substr(0, index);
    text = index == text.npos ? std::string_view{} : text.substr(index + 1);
    return trim(part);
}

template<class T>
bool number(std::string_view text, T &value, int base = 10) {
    if (base == 16 && text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
        text.remove_prefix(2);
    if (text.empty()) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, base);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}
}

bool OrrePadScript::load(std::string_view contents, size_t &error_entry) {
    if (contents.substr(0, 3) == "\xef\xbb\xbf") contents.remove_prefix(3);
    std::vector<Entry> entries;
    error_entry = 0;
    while (!contents.empty()) {
        auto line = take(contents, '\n');
        line = line.substr(0, line.find('#'));
        while (!line.empty()) {
            auto item = take(line, ',');
            if (item.empty()) continue;
            ++error_entry;
            auto range = take(item, ':');
            const auto axes = item.find(':');
            uint32_t bits = 0;
            if (!number(take(item, ':'), bits, 16) || (bits & ~UINT32_C(0x000f1f7f))) return false;
            const bool has_end = range.find('-') != range.npos;
            Entry entry{};
            if (!number(take(range, '-'), entry.first) || !entry.first) return false;
            if (has_end) {
                if (!number(range, entry.end) || entry.first >= entry.end) return false;
            } else {
                if (entry.first > UINT64_MAX - 6) return false;
                entry.end = entry.first + 6;
            }
            if (axes != std::string_view::npos) {
                int x, y;
                if (!number(take(item, ':'), x) || !number(item, y) ||
                    x < -128 || x > 127 || y < -128 || y > 127) return false;
                entry.sample.stick_x = static_cast<int8_t>(x);
                entry.sample.stick_y = static_cast<int8_t>(y);
            }
            auto &sample = entry.sample;
            sample.connected = 1;
            sample.buttons = static_cast<uint16_t>(bits);
            sample.substick_x = static_cast<int8_t>((bits & 0x80000) ? 100 : (bits & 0x40000) ? -100 : 0);
            sample.substick_y = static_cast<int8_t>((bits & 0x10000) ? 100 : (bits & 0x20000) ? -100 : 0);
            sample.left = (bits & ORRE_PAD_L) ? 255 : 0;
            sample.right = (bits & ORRE_PAD_R) ? 255 : 0;
            sample.analog_a = (bits & ORRE_PAD_A) ? 255 : 0;
            sample.analog_b = (bits & ORRE_PAD_B) ? 255 : 0;
            entries.push_back(entry);
        }
    }
    entries_.swap(entries);
    error_entry = 0;
    return true;
}

OrrePadSample OrrePadScript::sample(uint64_t read) const {
    for (const auto &entry : entries_) {
        if (read >= entry.first && read < entry.end) return entry.sample;
    }
    OrrePadSample idle{};
    idle.connected = 1;
    return idle;
}
