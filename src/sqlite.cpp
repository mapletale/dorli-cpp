#include "sqlite.h"

#include <sqlite3.h>

namespace dorli {

namespace {

[[noreturn]] void fail_of(sqlite3* db) { throw SqliteError(db ? sqlite3_errmsg(db) : "out of memory"); }

}  // namespace

Query::~Query() {
    sqlite3_reset(statement_);
    sqlite3_clear_bindings(statement_);
}

Query& Query::operator<<(std::string_view text) {
    const char* data = text.data() ? text.data() : "";
    if (sqlite3_bind_text64(statement_, ++given_, data, text.size(), SQLITE_TRANSIENT, SQLITE_UTF8) != SQLITE_OK) {
        fail_of(sqlite3_db_handle(statement_));
    }
    return *this;
}

Query& Query::operator<<(std::int64_t number) {
    if (sqlite3_bind_int64(statement_, ++given_, number) != SQLITE_OK) fail_of(sqlite3_db_handle(statement_));
    return *this;
}

Query& Query::operator<<(double number) {
    if (sqlite3_bind_double(statement_, ++given_, number) != SQLITE_OK) fail_of(sqlite3_db_handle(statement_));
    return *this;
}

bool Query::next() {
    const int result = sqlite3_step(statement_);
    if (result == SQLITE_ROW) return true;
    if (result != SQLITE_DONE) fail_of(sqlite3_db_handle(statement_));
    return false;
}

std::string Query::text(int column) const {
    const auto* data = reinterpret_cast<const char*>(sqlite3_column_text(statement_, column));
    return data ? std::string(data, static_cast<std::size_t>(sqlite3_column_bytes(statement_, column))) : std::string();
}

std::int64_t Query::number(int column) const { return sqlite3_column_int64(statement_, column); }

double Query::real(int column) const { return sqlite3_column_double(statement_, column); }

Database::Database(const Path& path, Use use) {
    sqlite3* db = nullptr;
    const std::u8string name = path.u8string();
    const int result = sqlite3_open_v2(reinterpret_cast<const char*>(name.c_str()), &db,
                                       use == Use::reading ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    db_ = std::shared_ptr<sqlite3>(db, sqlite3_close_v2);
    if (result != SQLITE_OK) fail();
    if (use == Use::reading) return;
    // The library is locked by the program as a whole, so the file is never shared, not even on a network disk.
    execute(use == Use::making ? "PRAGMA journal_mode = OFF; PRAGMA synchronous = FULL"
                               : "PRAGMA locking_mode = EXCLUSIVE; PRAGMA journal_mode = WAL; PRAGMA synchronous = FULL");
}

void Database::fail() const { fail_of(db_.get()); }

void Database::execute(const std::string& sql) {
    if (sqlite3_exec(db_.get(), sql.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK) fail();
}

Query Database::query(const std::string& sql) {
    auto& found = statements_[sql];
    if (!found) {
        sqlite3_stmt* statement = nullptr;
        if (sqlite3_prepare_v2(db_.get(), sql.c_str(), static_cast<int>(sql.size()), &statement, nullptr) != SQLITE_OK) {
            fail();
        }
        found = std::shared_ptr<sqlite3_stmt>(statement, sqlite3_finalize);
    }
    return Query(found.get());
}

void Database::begin() {
    if (sqlite3_get_autocommit(db_.get())) execute("BEGIN");
}

void Database::commit() {
    if (!sqlite3_get_autocommit(db_.get())) execute("COMMIT");
}

}  // namespace dorli
