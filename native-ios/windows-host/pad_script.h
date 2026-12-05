#ifndef ORRE_WINDOWS_PAD_SCRIPT_H
#define ORRE_WINDOWS_PAD_SCRIPT_H

#include "xd_pad.h"
#include <string_view>
#include <vector>

class OrrePadScript {
public:
    bool load(std::string_view contents, size_t &error_entry);
    OrrePadSample sample(uint64_t read) const;

private:
    struct Entry {
        uint64_t first, end;
        OrrePadSample sample;
    };
    std::vector<Entry> entries_;
};

#endif
