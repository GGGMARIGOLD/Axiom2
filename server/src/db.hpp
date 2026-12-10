// Thin, safe wrapper over SQLite. Every query goes through prepared
// statements with bound parameters, so user input never becomes SQL.
#pragma once
#include <sqlite3.h>

#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>

namespace axiom {

struct DbError : std::runtime_error {
  int code;
  DbError(const std::string& m, int c) : std::runtime_error(m), code(c) {}
  bool is_constraint() const { return (code & 0xFF) == SQLITE_CONSTRAINT; }
};

class Db {
 public:
  explicit Db(const std::string& path);
  ~Db();
  Db(const Db&) = delete;
  Db& operator=(const Db&) = delete;

  void exec(const std::string& sql);
  int64_t last_id() const { return sqlite3_last_insert_rowid(h_); }
  int changes() const { return sqlite3_changes(h_); }
  sqlite3* handle() const { return h_; }

  // One connection shared by all request threads; callers hold this lock
  // for the duration of a unit of work. Recursive so helpers can nest.
  std::recursive_mutex mu;

 private:
  sqlite3* h_ = nullptr;
};

class Stmt {
 public:
  Stmt(Db& db, const char* sql);
  ~Stmt();
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;

  Stmt& bi(int idx, int64_t v);
  Stmt& bt(int idx, const std::string& v);
  Stmt& bnull(int idx);

  // Returns true when a row is available, false when finished.
  bool step();
  // Run to completion (for INSERT/UPDATE/DELETE).
  void run() { while (step()) {} }

  int64_t i(int col) const { return sqlite3_column_int64(s_, col); }
  std::string t(int col) const;
  bool is_null(int col) const { return sqlite3_column_type(s_, col) == SQLITE_NULL; }

 private:
  sqlite3_stmt* s_ = nullptr;
};

using Lock = std::lock_guard<std::recursive_mutex>;

}  // namespace axiom
