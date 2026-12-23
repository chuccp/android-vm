#pragma once

// Host SQLite bridge: guest Android SQLiteDatabase calls are marshalled to the
// host Android process, where real android.database.sqlite.SQLiteDatabase runs.
// Guest threads only block on the native request queue; all host SQLite calls
// happen on the host SqliteBridge lane thread.

#include <cstdint>
#include <string>
#include <vector>

namespace nestvm::runtime {

enum SqliteOp : int32_t {
  kSqliteOpOpen = 1,
  kSqliteOpClose = 2,
  kSqliteOpExecSql = 3,
  kSqliteOpInsert = 4,
  kSqliteOpUpdate = 5,
  kSqliteOpDelete = 6,
  kSqliteOpQuery = 7,
  kSqliteOpStatementExec = 8,
  kSqliteOpStatementInsert = 9,
  kSqliteOpStatementUpdateDelete = 10,
  kSqliteOpStatementQueryLong = 11,
  kSqliteOpStatementQueryString = 12,
  kSqliteOpBegin = 13,
  kSqliteOpEndTransaction = 14,
  kSqliteOpGetVersion = 15,
  kSqliteOpSetVersion = 16,
  kSqliteOpSetWal = 17,
  kSqliteOpSetForeignKeys = 18,
  kSqliteOpDeleteDatabase = 19,
  kSqliteOpIntegrityOk = 20,
  kSqliteOpYield = 21,
  kSqliteOpGetMaximumSize = 22,
  kSqliteOpSetMaximumSize = 23,
  kSqliteOpGetPageSize = 24,
  kSqliteOpSetPageSize = 25,
  // 会话收尾：关闭上一 guest 会话遗留的全部宿主 SQLiteDatabase 与 lane，
  // 否则 60s 空闲回收前再次打开同一 DB 会撞宿主 WAL/排他锁（SQLITE_BUSY）。
  kSqliteOpResetSession = 26,
};

// Host side: take one encoded request (little-endian header + payload).
// Blocks up to timeout_ms when the queue is empty.
bool TakeHostSqliteRequest(std::string* encoded, int timeout_ms = 200);

// Host side: deliver the response bytes for an in-flight request and wake the
// guest thread waiting on it.
void CompleteHostSqliteRequest(uint64_t id, const std::string& response);

// Guest side: enqueue a request for the current guest thread lane and wait for
// its response. Returns false on timeout/unavailable.
bool RequestHostSqlite(int32_t op, const std::string& payload,
                       std::string* response, int timeout_ms = 30000);

// Guest 会话收尾：fail-fast 上一会话仍未完成的 SQLite 请求，并通知宿主
// SqliteBridge 关闭所有遗留的 SQLiteDatabase/lane（不等 60s 空闲超时）。
void ResetHostSqliteSession();

}  // namespace nestvm::runtime