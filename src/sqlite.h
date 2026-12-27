// A thin layer over SQLite.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "disk.h"

struct sqlite3;
struct sqlite3_stmt;

namespace dorli {

class SqliteError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One run of a statement: it is made ready for the next one when this object goes away.
class Query {
public:
    explicit Query(sqlite3_stmt* statement) : statement_(statement) {}
    ~Query();
    Query(const Query&) = delete;
    Query& operator=(const Query&) = delete;

    // Give the values in their order.
    Query& operator<<(std::string_view text);
    Query& operator<<(std::int64_t number);
    Query& operator<<(int number) { return *this << std::int64_t{number}; }
    Query& operator<<(double number);

    // Goes to the next row; false after the last one.
    bool next();
    void run() {
        while (next()) {
        }
    }
    std::string text(int column) const;
    std::int64_t number(int column) const;
    double real(int column) const;

private:
    sqlite3_stmt* statement_;
    int given_ = 0;
};

class Database {
public:
    enum class Use {
        alone,              // only this program uses the file while it is open
        reading,            // the file is there and does not change
        making,             // a new file; if anything goes wrong, it is thrown away
    };
    explicit Database(const Path& path, Use use = Use::alone);

    void execute(const std::string& sql);           // one or several statements without values
    // sql is prepared once. Only one Query of the same text may live at a time.
    Query query(const std::string& sql);

    void begin();                                   // nothing if a transaction is open already
    void commit();

private:
    [[noreturn]] void fail() const;

    std::shared_ptr<sqlite3> db_;
    std::map<std::string, std::shared_ptr<sqlite3_stmt>> statements_;
};

}  // namespace dorli
