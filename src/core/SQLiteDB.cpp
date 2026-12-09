#include "SQLiteDB.h"
#include "core/ArchiveGuard.h"
#include <cstring>
#include <sstream>

SQLiteDB::SQLiteDB()
    : db_(nullptr),
      lastErrorCode_(SQLITE_OK),
      lastExtendedErrorCode_(SQLITE_OK)
{
}

SQLiteDB::~SQLiteDB()
{
    Close();
}

bool SQLiteDB::Open(const std::string& file,bool readOnly)
{
    Close();
    ClearError();
    int flags = 0;
    if (readOnly)
    {
        flags = SQLITE_OPEN_READONLY;
    }
    else
    {
        // 读写模式：
        // 数据库存在 -> 正常打开
        // 数据库不存在 -> 自动创建
        flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    }

    int rc = sqlite3_open_v2(file.c_str(),&db_,flags,nullptr);
    if (rc != SQLITE_OK)
    {
        SetError("sqlite3_open_v2");
        Close();
        return false;
    }
    sqlite3_extended_result_codes(db_,1);
    if (!SetBusyTimeout(5000))
    {
        Close();
        return false;
    }
    return true;
}

void SQLiteDB::Close()
{
    if (!db_)
    {
        return;
    }
    int rc =sqlite3_close_v2(db_);
    if (rc == SQLITE_OK)
    {
        db_ = nullptr;
    }
}

bool SQLiteDB::IsOpen() const
{
    return db_ != nullptr;
}

bool SQLiteDB::SetBusyTimeout(int milliseconds)
{
    if (!db_)
    {
        SetCustomError("SetBusyTimeout: database is not open");
        return false;
    }
    int rc =sqlite3_busy_timeout(db_,milliseconds);
    if (rc != SQLITE_OK)
    {
        SetError("sqlite3_busy_timeout");
        return false;
    }
    return true;
}

bool SQLiteDB::EnableForeignKeys(bool enable)
{
    return Execute(enable? "PRAGMA foreign_keys=ON;": "PRAGMA foreign_keys=OFF;");
}

bool SQLiteDB::EnableWAL()
{
    Row row;
    bool found = false;
    if (!QueryOne("PRAGMA journal_mode=WAL;",row,found))
    {
        return false;
    }
    if (!found)
    {
        SetCustomError("EnableWAL: PRAGMA journal_mode returned no result");
        return false;
    }
    auto it =row.find("journal_mode");
    if (it == row.end())
    {
        SetCustomError("EnableWAL: journal_mode column not found");
        return false;
    }
    std::string mode =ToString(it->second);
    if (mode != "wal" && mode != "WAL")
    {
        SetCustomError("EnableWAL: journal mode is " + mode);
        return false;
    }
    return true;
}

bool SQLiteDB::Prepare(const std::string& sql,sqlite3_stmt** stmt)
{
    if (!db_)
    {
        SetCustomError("Prepare: database is not open");
        return false;
    }
    if (!stmt)
    {
        SetCustomError("Prepare: stmt is null");
        return false;
    }
    *stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_,sql.c_str(),-1,stmt,nullptr);
    if (rc != SQLITE_OK)
    {
        SetError("sqlite3_prepare_v2");
        return false;
    }
    return true;
}

bool SQLiteDB::BindValue(sqlite3_stmt* stmt,int index,const Value& value)
{
    int rc = SQLITE_ERROR;
    if (std::holds_alternative<std::monostate>(value))
    {
        rc =sqlite3_bind_null(stmt,index);
    }
    else if (std::holds_alternative<int>(value))
    {
        rc =sqlite3_bind_int(stmt,index,std::get<int>(value));
    }
    else if (std::holds_alternative<int64_t>(value))
    {
        rc =
            sqlite3_bind_int64(
                stmt,
                index,
                static_cast<sqlite3_int64>(
                    std::get<int64_t>(value)
                )
            );
    }

    else if (std::holds_alternative<double>(value))
    {
        rc =
            sqlite3_bind_double(
                stmt,
                index,
                std::get<double>(value)
            );
    }

    else if (std::holds_alternative<std::string>(value))
    {
        const auto& str =
            std::get<std::string>(value);


        rc =
            sqlite3_bind_text(
                stmt,
                index,
                str.c_str(),
                static_cast<int>(str.size()),
                SQLITE_TRANSIENT
            );
    }

    else if (std::holds_alternative<Blob>(value))
    {
        const auto& blob =
            std::get<Blob>(value);


        rc =
            sqlite3_bind_blob(
                stmt,
                index,

                blob.empty()
                    ? nullptr
                    : blob.data(),

                static_cast<int>(
                    blob.size()
                ),

                SQLITE_TRANSIENT
            );
    }


    if (rc != SQLITE_OK)
    {
        SetError("sqlite3_bind");
        return false;
    }


    return true;
}


// ============================================================
// Bind全部参数
// ============================================================

bool SQLiteDB::BindParams(
    sqlite3_stmt* stmt,
    const Params& params)
{
    if (!stmt)
    {
        SetCustomError(
            "BindParams: stmt is null"
        );

        return false;
    }


    int expected =
        sqlite3_bind_parameter_count(stmt);


    if (expected !=
        static_cast<int>(params.size()))
    {
        std::ostringstream oss;

        oss
            << "BindParams: parameter count mismatch. "
            << "SQL expects "
            << expected
            << ", provided "
            << params.size();


        SetCustomError(
            oss.str()
        );

        return false;
    }


    for (size_t i = 0;
         i < params.size();
         ++i)
    {
        // SQLite参数从1开始
        int index =
            static_cast<int>(i) + 1;


        if (!BindValue(
            stmt,
            index,
            params[i]))
        {
            return false;
        }
    }


    return true;
}


// ============================================================
// Execute - 无参数
// ============================================================

bool SQLiteDB::Execute(
    const std::string& sql)
{
    Params empty;

    return Execute(
        sql,
        empty
    );
}
// ============================================================
// Execute - 参数化
// ============================================================

bool SQLiteDB::Execute(
    const std::string& sql,
    const Params& params)
{
    ClearError();

    sqlite3_stmt* stmt = nullptr;

    if (!Prepare(
        sql,
        &stmt))
    {
        return false;
    }

    bool success = false;

    do
    {
        if (!BindParams(
            stmt,
            params))
        {
            break;
        }

        while (true)
        {
            int rc =sqlite3_step(stmt);
            if (rc == SQLITE_ROW)
            {
                continue;
            }

            if (rc == SQLITE_DONE)
            {
                success = true;

                // 写语句（含 DDL/BEGIN/COMMIT）-> 通知存档守卫置脏，
                // 由主循环的 ArchiveGuard::Tick() 合并成一次重签。
                // 只读语句 / 没 arm 时这里只花一次分支判断。
                if (!sqlite3_stmt_readonly(stmt))
                    ArchiveGuard::MarkDirty();

                break;
            }

            SetError("Execute sqlite3_step");

            break;
        }

    } while (false);

    sqlite3_finalize(stmt);

    return success;
}


// ============================================================
// 读取一列
// ============================================================

SQLiteDB::Value SQLiteDB::ReadColumn(
    sqlite3_stmt* stmt,
    int column)
{
    int type =
        sqlite3_column_type(
            stmt,
            column
        );


    switch (type)
    {

    case SQLITE_INTEGER:
    {
        return static_cast<int64_t>(
            sqlite3_column_int64(
                stmt,
                column
            )
        );
    }


    case SQLITE_FLOAT:
    {
        return sqlite3_column_double(
            stmt,
            column
        );
    }


    case SQLITE_TEXT:
    {
        const unsigned char* text =
            sqlite3_column_text(
                stmt,
                column
            );


        int bytes =
            sqlite3_column_bytes(
                stmt,
                column
            );


        if (!text)
        {
            return std::string();
        }


        return std::string(
            reinterpret_cast<const char*>(text),
            static_cast<size_t>(bytes)
        );
    }


    case SQLITE_BLOB:
    {
        const void* data =
            sqlite3_column_blob(
                stmt,
                column
            );


        int bytes =
            sqlite3_column_bytes(
                stmt,
                column
            );


        Blob blob;


        if (data && bytes > 0)
        {
            const unsigned char* begin =
                static_cast<const unsigned char*>(
                    data
                );


            blob.assign(
                begin,
                begin + bytes
            );
        }


        return blob;
    }


    case SQLITE_NULL:
    default:
    {
        return std::monostate{};
    }

    }
}


// ============================================================
// 读取一行
// ============================================================

void SQLiteDB::ReadRow(
    sqlite3_stmt* stmt,
    Row& row)
{
    row.clear();


    int columnCount =
        sqlite3_column_count(stmt);


    for (int i = 0;
         i < columnCount;
         ++i)
    {
        const char* columnName =
            sqlite3_column_name(
                stmt,
                i
            );


        std::string name =
            columnName
                ? columnName
                : "";


        row[name] =
            ReadColumn(
                stmt,
                i
            );
    }
}


// ============================================================
// Query - 无参数
// ============================================================

bool SQLiteDB::Query(
    const std::string& sql,
    Rows& rows)
{
    Params empty;

    return Query(
        sql,
        empty,
        rows
    );
}


// ============================================================
// Query - 参数化
// ============================================================

bool SQLiteDB::Query(
    const std::string& sql,
    const Params& params,
    Rows& rows)
{
    ClearError();

    rows.clear();


    sqlite3_stmt* stmt = nullptr;


    if (!Prepare(
        sql,
        &stmt))
    {
        return false;
    }


    bool success = false;


    do
    {
        if (!BindParams(
            stmt,
            params))
        {
            break;
        }


        while (true)
        {
            int rc =
                sqlite3_step(stmt);


            if (rc == SQLITE_ROW)
            {
                Row row;

                ReadRow(
                    stmt,
                    row
                );


                rows.emplace_back(
                    std::move(row)
                );


                continue;
            }


            if (rc == SQLITE_DONE)
            {
                success = true;
                break;
            }


            SetError("Query sqlite3_step");

            break;
        }

    } while (false);


    sqlite3_finalize(stmt);


    return success;
}


// ============================================================
// QueryOne - 无参数
// ============================================================

bool SQLiteDB::QueryOne(
    const std::string& sql,
    Row& row,
    bool& found)
{
    Params empty;

    return QueryOne(
        sql,
        empty,
        row,
        found
    );
}


// ============================================================
// QueryOne - 参数化
// ============================================================

bool SQLiteDB::QueryOne(
    const std::string& sql,
    const Params& params,
    Row& row,
    bool& found)
{
    ClearError();

    row.clear();

    found = false;


    sqlite3_stmt* stmt = nullptr;


    if (!Prepare(
        sql,
        &stmt))
    {
        return false;
    }


    bool success = false;


    do
    {
        if (!BindParams(
            stmt,
            params))
        {
            break;
        }


        int rc =
            sqlite3_step(stmt);


        if (rc == SQLITE_ROW)
        {
            ReadRow(
                stmt,
                row
            );

            found = true;
            success = true;

            break;
        }


        if (rc == SQLITE_DONE)
        {

            found = false;
            success = true;

            break;
        }


        SetError("QueryOne sqlite3_step");

    } while (false);


    sqlite3_finalize(stmt);


    return success;
}


// ============================================================
// BEGIN
// ============================================================

bool SQLiteDB::Begin()
{
    return Execute(
        "BEGIN TRANSACTION;"
    );
}


// ============================================================
// BEGIN IMMEDIATE
// ============================================================

bool SQLiteDB::BeginImmediate()
{
    return Execute(
        "BEGIN IMMEDIATE;"
    );
}


// ============================================================
// COMMIT
// ============================================================

bool SQLiteDB::Commit()
{
    return Execute(
        "COMMIT;"
    );
}


// ============================================================
// ROLLBACK
// ============================================================

bool SQLiteDB::Rollback()
{
    return Execute(
        "ROLLBACK;"
    );
}


// ============================================================
// Transaction状态
// ============================================================

bool SQLiteDB::IsInTransaction() const
{
    if (!db_)
    {
        return false;
    }

    return sqlite3_get_autocommit(db_) == 0;
}


// ============================================================
// LastInsertId
// ============================================================

int64_t SQLiteDB::LastInsertId() const
{
    if (!db_)
    {
        return 0;
    }


    return static_cast<int64_t>(
        sqlite3_last_insert_rowid(
            db_
        )
    );
}


// ============================================================
// Changes
// ============================================================

int64_t SQLiteDB::Changes() const
{
    if (!db_)
    {
        return 0;
    }


    return static_cast<int64_t>(
        sqlite3_changes64(
            db_
        )
    );
}


// ============================================================
// TotalChanges
// ============================================================

int64_t SQLiteDB::TotalChanges() const
{
    if (!db_)
    {
        return 0;
    }


    return static_cast<int64_t>(
        sqlite3_total_changes64(
            db_
        )
    );
}


// ============================================================
// integrity_check
// ============================================================

bool SQLiteDB::IntegrityCheck(
    std::string& result)
{
    result.clear();


    Row row;
    bool found = false;


    if (!QueryOne(
        "PRAGMA integrity_check;",
        row,
        found))
    {
        return false;
    }


    if (!found)
    {
        SetCustomError(
            "IntegrityCheck: no result"
        );

        return false;
    }


    auto it =
        row.find("integrity_check");


    if (it == row.end())
    {
        SetCustomError(
            "IntegrityCheck: result column not found"
        );

        return false;
    }


    result =
        ToString(
            it->second
        );


    return true;
}


// ============================================================
// VACUUM
// ============================================================

bool SQLiteDB::Vacuum()
{
    return Execute(
        "VACUUM;"
    );
}


// ============================================================
// Error
// ============================================================

void SQLiteDB::SetError(
    const std::string& where)
{
    if (!db_)
    {
        lastErrorCode_ =
            SQLITE_ERROR;

        lastExtendedErrorCode_ =
            SQLITE_ERROR;

        lastError_ =
            where +
            ": database is null";

        return;
    }


    lastErrorCode_ =
        sqlite3_errcode(db_);


    lastExtendedErrorCode_ =
        sqlite3_extended_errcode(db_);


    const char* message =
        sqlite3_errmsg(db_);


    lastError_ =
        where +
        ": " +
        (message ? message : "unknown");
}


// ============================================================
// Custom Error
// ============================================================

void SQLiteDB::SetCustomError(
    const std::string& error)
{
    lastErrorCode_ =
        SQLITE_ERROR;

    lastExtendedErrorCode_ =
        SQLITE_ERROR;

    lastError_ =
        error;
}


// ============================================================
// Clear Error
// ============================================================

void SQLiteDB::ClearError()
{
    lastErrorCode_ =
        SQLITE_OK;

    lastExtendedErrorCode_ =
        SQLITE_OK;

    lastError_.clear();
}


// ============================================================
// Get Error
// ============================================================

const std::string&
SQLiteDB::LastError() const
{
    return lastError_;
}


int SQLiteDB::LastErrorCode() const
{
    return lastErrorCode_;
}


int SQLiteDB::LastExtendedErrorCode() const
{
    return lastExtendedErrorCode_;
}


// ============================================================
// Value helpers
// ============================================================

bool SQLiteDB::IsNull(
    const Value& value)
{
    return std::holds_alternative<
        std::monostate
    >(value);
}


// ============================================================
// ToInt
// ============================================================

int SQLiteDB::ToInt(
    const Value& value,
    int defaultValue)
{
    if (auto p =
        std::get_if<int>(&value))
    {
        return *p;
    }


    if (auto p =
        std::get_if<int64_t>(&value))
    {
        return static_cast<int>(*p);
    }


    if (auto p =
        std::get_if<double>(&value))
    {
        return static_cast<int>(*p);
    }


    return defaultValue;
}


// ============================================================
// ToInt64
// ============================================================

int64_t SQLiteDB::ToInt64(
    const Value& value,
    int64_t defaultValue)
{
    if (auto p =
        std::get_if<int64_t>(&value))
    {
        return *p;
    }


    if (auto p =
        std::get_if<int>(&value))
    {
        return static_cast<int64_t>(*p);
    }


    if (auto p =
        std::get_if<double>(&value))
    {
        return static_cast<int64_t>(*p);
    }


    return defaultValue;
}


// ============================================================
// ToDouble
// ============================================================

double SQLiteDB::ToDouble(
    const Value& value,
    double defaultValue)
{
    if (auto p =
        std::get_if<double>(&value))
    {
        return *p;
    }


    if (auto p =
        std::get_if<int>(&value))
    {
        return static_cast<double>(*p);
    }


    if (auto p =
        std::get_if<int64_t>(&value))
    {
        return static_cast<double>(*p);
    }


    return defaultValue;
}


// ============================================================
// ToString
// ============================================================

std::string SQLiteDB::ToString(
    const Value& value,
    const std::string& defaultValue)
{
    if (auto p =
        std::get_if<std::string>(&value))
    {
        return *p;
    }


    return defaultValue;
}


// ============================================================
// ToBlob
// ============================================================

SQLiteDB::Blob SQLiteDB::ToBlob(
    const Value& value)
{
    if (auto p =
        std::get_if<Blob>(&value))
    {
        return *p;
    }


    return {};
}