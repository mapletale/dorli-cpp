#pragma once

#include <functional>
#include <string_view>
#include <system_error>

#include "disk.h"

using dorli::Disk;
using dorli::DiskError;
using dorli::Path;

struct Killed {};       // not an error of the disk: nothing in the program may catch it

// Counts the steps that change the disk. At the step number stop the program ends, or the disk fails.
class FaultyDisk : public Disk {
public:
    enum class Fault { none, killed, error_once, full };
    int steps = 0, stop = 0;
    Fault fault = Fault::none;

    void write(const Path& p, std::string_view data, bool durable) override {
        step(p, true, [&] { Disk::write(p, data.substr(0, data.size() / 2), false); });
        Disk::write(p, data, durable);
    }
    void append(const Path& p, std::string_view data, bool durable) override {
        step(p, true, [&] { Disk::append(p, data.substr(0, data.size() / 2), false); });
        Disk::append(p, data, durable);
    }
    void replace(const Path& a, const Path& b) override {
        step(b);
        Disk::replace(a, b);
    }
    void remove(const Path& p) override {
        step(p);
        Disk::remove(p);
    }
    void make_dirs(const Path& p) override {
        step(p);
        Disk::make_dirs(p);
    }
    void link(const Path& a, const Path& b) override {
        step(b);
        Disk::link(a, b);
    }

private:
    void step(const Path& p, bool needs_room = false, const std::function<void()>& halfway = {}) {
        ++steps;
        if (fault == Fault::none || steps < stop) return;
        if (fault == Fault::killed) {
            if (steps == stop && halfway) halfway();
            throw Killed{};
        }
        if (steps == stop || (fault == Fault::full && needs_room)) {
            if (halfway) halfway();
            throw DiskError(std::make_error_code(std::errc::no_space_on_device), p);
        }
    }
};
