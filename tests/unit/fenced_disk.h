#pragma once

#include <system_error>

#include "disk.h"

// For the tests with random keys: they may choose any folder, even "/", and the program may be told to delete what is
// there. Nothing outside the folder of the test is changed.
struct FencedDisk : dorli::Disk {
    explicit FencedDisk(dorli::Path folder) : home(std::move(folder)) {}

    void write(const dorli::Path& p, std::string_view data, bool durable) override {
        try_it(p);
        Disk::write(p, data, durable);
    }
    void append(const dorli::Path& p, std::string_view data, bool durable) override {
        try_it(p);
        Disk::append(p, data, durable);
    }
    void replace(const dorli::Path& a, const dorli::Path& b) override {
        try_it(a);
        try_it(b);
        Disk::replace(a, b);
    }
    void remove(const dorli::Path& p) override {
        try_it(p);
        Disk::remove(p);
    }
    void make_dirs(const dorli::Path& p) override {
        try_it(p);
        Disk::make_dirs(p);
    }
    void link(const dorli::Path& a, const dorli::Path& b) override {
        try_it(b);
        Disk::link(a, b);
    }

protected:
    virtual void try_it(const dorli::Path& p) {
        const dorli::Path inside = p.lexically_normal().lexically_relative(home);
        if (inside.empty() || *inside.begin() == "..") throw dorli::DiskError(std::make_error_code(std::errc::permission_denied), p);
    }

private:
    dorli::Path home;
};
