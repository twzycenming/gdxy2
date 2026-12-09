#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <variant>
#include <map>

#include "sqlite3.h"


class SQLiteDB
{
public:

    // ========================================================
    // 参数类型
    // ========================================================

    using Blob = std::vector<unsigned char>;

    // std::monostate 表示 SQL NULL
    using Value = std::variant<
        std::monostate,
        int,
        int64_t,
        double,
        std::string,
        Blob
    >;

    using Params = std::vector<Value>;

    // 查询的一行
    using Row = std::map<std::string, Value>;

    // 多行结果
    using Rows = std::vector<Row>;


public:

    SQLiteDB();

    ~SQLiteDB();


    // 不允许复制，避免 sqlite3* 重复释放
    SQLiteDB(const SQLiteDB&) = delete;

    SQLiteDB& operator=(const SQLiteDB&) = delete;


    // ========================================================
    // 打开 / 关闭
    // ========================================================

    bool Open(
        const std::string& file,
        bool readOnly = false
    );

    void Close();

    bool IsOpen() const;


    // ========================================================
    // 基础设置
    // ========================================================

    bool SetBusyTimeout(int milliseconds);

    bool EnableForeignKeys(bool enable = true);

    bool EnableWAL();


    // ========================================================
    // 执行SQL
    //
    // Execute(sql)
    // 适合固定SQL：
    //
    // CREATE TABLE
    // BEGIN
    // COMMIT
    // VACUUM
    //
    // Execute(sql, params)
    // 用于参数化SQL。
    // ========================================================

    bool Execute(
        const std::string& sql
    );

    bool Execute(
        const std::string& sql,
        const Params& params
    );


    // ========================================================
    // 查询
    // ========================================================

    bool Query(
        const std::string& sql,
        Rows& rows
    );

    bool Query(
        const std::string& sql,
        const Params& params,
        Rows& rows
    );


    // ========================================================
    // 查一行
    //
    // 找到：
    // return true
    // found = true
    //
    // 没找到：
    // return true
    // found = false
    //
    // SQL错误：
    // return false
    // ========================================================

    bool QueryOne(
        const std::string& sql,
        Row& row,
        bool& found
    );

    bool QueryOne(
        const std::string& sql,
        const Params& params,
        Row& row,
        bool& found
    );


    // ========================================================
    // 事务
    // ========================================================

    bool Begin();

    bool BeginImmediate();

    bool Commit();

    bool Rollback();

    bool IsInTransaction() const;


    // ========================================================
    // 常用信息
    // ========================================================

    int64_t LastInsertId() const;

    int64_t Changes() const;

    int64_t TotalChanges() const;


    // ========================================================
    // 数据库维护
    // ========================================================

    bool IntegrityCheck(
        std::string& result
    );

    bool Vacuum();


    // ========================================================
    // 错误
    // ========================================================

    const std::string& LastError() const;

    int LastErrorCode() const;

    int LastExtendedErrorCode() const;


    // ========================================================
    // 工具函数
    // ========================================================

    static bool IsNull(const Value& value);

    static int ToInt(
        const Value& value,
        int defaultValue = 0
    );

    static int64_t ToInt64(
        const Value& value,
        int64_t defaultValue = 0
    );

    static double ToDouble(
        const Value& value,
        double defaultValue = 0.0
    );

    static std::string ToString(
        const Value& value,
        const std::string& defaultValue = ""
    );

    static Blob ToBlob(
        const Value& value
    );


private:

    // ========================================================
    // 内部函数
    // ========================================================

    bool Prepare(
        const std::string& sql,
        sqlite3_stmt** stmt
    );

    bool BindParams(
        sqlite3_stmt* stmt,
        const Params& params
    );

    bool BindValue(
        sqlite3_stmt* stmt,
        int index,
        const Value& value
    );

    Value ReadColumn(
        sqlite3_stmt* stmt,
        int column
    );

    void ReadRow(
        sqlite3_stmt* stmt,
        Row& row
    );

    void SetError(
        const std::string& where
    );

    void SetCustomError(
        const std::string& error
    );

    void ClearError();


private:

    sqlite3* db_;

    std::string lastError_;

    int lastErrorCode_;

    int lastExtendedErrorCode_;
};