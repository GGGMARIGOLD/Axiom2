#include "db.hpp"

namespace axiom {

Db::Db(const std::string& path) {
  int rc = sqlite3_open_v2(path.c_str(), &h_,
                           SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                           nullptr);
  if (rc != SQLITE_OK) {
    std::string msg = h_ ? sqlite3_errmsg(h_) : "cannot open database";
    sqlite3_close(h_);
    throw DbError(msg, rc);
  }
  sqlite3_busy_timeout(h_, 5000);
  exec("PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON; PRAGMA synchronous=NORMAL;");
}

Db::~Db() { sqlite3_close(h_); }

void Db::exec(const std::string& sql) {
  char* err = nullptr;
  int rc = sqlite3_exec(h_, sql.c_str(), nullptr, nullptr, &err);
  if (rc != SQLITE_OK) {
    std::string msg = err ? err : "sqlite error";
    sqlite3_free(err);
    throw DbError(msg, rc);
  }
}

Stmt::Stmt(Db& db, const char* sql) {
  int rc = sqlite3_prepare_v2(db.handle(), sql, -1, &s_, nullptr);
  if (rc != SQLITE_OK) throw DbError(sqlite3_errmsg(db.handle()), rc);
}

Stmt::~Stmt() { sqlite3_finalize(s_); }

Stmt& Stmt::bi(int idx, int64_t v) {
  sqlite3_bind_int64(s_, idx, v);
  return *this;
}

Stmt& Stmt::bt(int idx, const std::string& v) {
  sqlite3_bind_text(s_, idx, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
  return *this;
}

Stmt& Stmt::bnull(int idx) {
  sqlite3_bind_null(s_, idx);
  return *this;
}

bool Stmt::step() {
  int rc = sqlite3_step(s_);
  if (rc == SQLITE_ROW) return true;
  if (rc == SQLITE_DONE) return false;
  throw DbError(sqlite3_errmsg(sqlite3_db_handle(s_)), sqlite3_extended_errcode(sqlite3_db_handle(s_)));
}

std::string Stmt::t(int col) const {
  auto p = sqlite3_column_text(s_, col);
  return p ? std::string(reinterpret_cast<const char*>(p), sqlite3_column_bytes(s_, col)) : "";
}

}  // namespace axiom
