import sys, sqlite3, re
import traceback
import msgpack
import json

from PyQt5.QtWidgets import (
    QApplication, QWidget, QVBoxLayout, QHBoxLayout,
    QListWidget, QTableWidget, QTableWidgetItem,
    QLabel, QPushButton, QSplitter, QMessageBox,
    QMenu, QInputDialog,
    QDialog,
    QPlainTextEdit,
    QFileDialog
)

from PyQt5.QtCore import Qt

def blob_to_text(value, truncate=True):

    if not isinstance(value, (bytes, bytearray)):
        return str(value)

    try:
        obj = msgpack.unpackb(
            value,
            raw=False,
            strict_map_key=False
        )

        text = json.dumps(
            obj,
            ensure_ascii=False,
            indent=2,
            default=str
        )

        if truncate and len(text) > 300:
            return text[:300] + "\n......"

        return text

    except Exception:

        try:
            return f"<MessagePack {type(obj).__name__}>"
        except:
            return f"<BLOB {len(value)} bytes>"


class TextViewerDialog(QDialog):

    def __init__(self, text, parent=None):
        super().__init__(parent)

        self.setWindowTitle("大字段查看器")
        self.resize(400, 300)

        self.editor = QPlainTextEdit()
        self.editor.setPlainText(text)

        self.btn_export = QPushButton("导出TXT")
        self.btn_copy = QPushButton("复制全部")
        self.btn_close = QPushButton("关闭")

        btn_layout = QHBoxLayout()
        btn_layout.addWidget(self.btn_export)
        btn_layout.addWidget(self.btn_copy)
        btn_layout.addStretch()
        btn_layout.addWidget(self.btn_close)

        layout = QVBoxLayout(self)
        layout.addWidget(self.editor)
        layout.addLayout(btn_layout)

        self.btn_export.clicked.connect(self.export_txt)
        self.btn_copy.clicked.connect(self.copy_all)
        self.btn_close.clicked.connect(self.accept)

    def copy_all(self):

        QApplication.clipboard().setText(
            self.editor.toPlainText()
        )

        QMessageBox.information(
            self,
            "提示",
            "内容已复制到剪贴板"
        )

    def export_txt(self):

        path, _ = QFileDialog.getSaveFileName(
            self,
            "导出TXT",
            "data.txt",
            "Text Files (*.txt)"
        )

        if not path:
            return

        with open(path, "w", encoding="utf-8") as f:
            f.write(self.editor.toPlainText())

        QMessageBox.information(
            self,
            "完成",
            "已导出TXT"
        )


class SQLiteViewer(QWidget):
    def __init__(self, db_file='game.db'):
        super().__init__()
        self.db_file = db_file
        self.page_size = 1000
        self.current_page = 1
        self.current_table = None
        self.init_ui()
        self.load_tables()

    def init_ui(self):
        self.setWindowTitle('SQLite 表浏览器 - stocks.db')
        self.resize(1000, 500)

        self.table_list = QListWidget()
        self.table_list.itemClicked.connect(self.on_table_changed)
        self.table_list.setContextMenuPolicy(Qt.CustomContextMenu)
        self.table_list.customContextMenuRequested.connect(self.show_table_menu)

        self.add_btn = QPushButton('+')
        self.add_btn.setFixedSize(24, 24)
        self.add_btn.setToolTip('创建新年份表')
        self.add_btn.clicked.connect(self.create_year_table)

        left_top = QHBoxLayout()
        left_top.addWidget(QLabel('数据表'))
        left_top.addStretch()
        left_top.addWidget(self.add_btn)

        left_layout = QVBoxLayout()
        left_layout.addLayout(left_top)
        left_layout.addWidget(self.table_list)

        self.table_view = QTableWidget()
        self.table_view.setSelectionBehavior(QTableWidget.SelectRows)
        self.table_view.setEditTriggers(QTableWidget.NoEditTriggers)
        self.table_view.cellDoubleClicked.connect(self.on_cell_double_click)

        self.status_lbl = QLabel('请先选择一个表')
        self.prev_btn = QPushButton('上一页')
        self.next_btn = QPushButton('下一页')
        self.del_row_btn = QPushButton('删除行')
        self.edit_btn   = QPushButton('修改')
        self.export_row_btn = QPushButton('导出行(C++)')
        self.export_row_btn.clicked.connect(self.export_current_row)
        
        self.prev_btn.clicked.connect(self.prev_page)
        self.next_btn.clicked.connect(self.next_page)
        self.del_row_btn.clicked.connect(self.delete_current_row)
        self.edit_btn.clicked.connect(self.enter_edit_mode)

        nav_layout = QHBoxLayout()
        nav_layout.addWidget(self.prev_btn)
        nav_layout.addWidget(self.next_btn)
        nav_layout.addWidget(self.del_row_btn)
        nav_layout.addWidget(self.edit_btn)
        nav_layout.addWidget(self.export_row_btn)
        nav_layout.addStretch()
        nav_layout.addWidget(self.status_lbl)


        self.test_btn = QPushButton('更新自增ID')
        self.test_btn.clicked.connect(self.debug_sqlite_sequence)
        nav_layout.addWidget(self.test_btn)

        right_layout = QVBoxLayout()
        right_layout.addWidget(self.table_view)
        right_layout.addLayout(nav_layout)

        splitter = QSplitter(Qt.Horizontal)
        left_w = QWidget(); left_w.setLayout(left_layout)
        right_w = QWidget(); right_w.setLayout(right_layout)
        splitter.addWidget(left_w)
        splitter.addWidget(right_w)
        splitter.setStretchFactor(1, 3)

        main_layout = QHBoxLayout(self)
        main_layout.addWidget(splitter)


    # ---------- 导出整行为 C++ 代码 ----------

    @staticmethod
    def _cpp_escape(data: bytes) -> str:
        """把字节转成 C++ 字符串字面量（非 ASCII 用 \\xXX，彻底避免编码问题）"""
        parts = []
        for b in data:
            c = chr(b)
            if c in ('"', '\\'):
                parts.append('\\' + c)
            elif 32 <= b < 127:
                parts.append(c)
            else:
                parts.append(f'\\x{b:02x}')
        return '"' + ''.join(parts) + '"'

    @staticmethod
    def _safe_name(name):
        """中文列名转成可用于C++标识符的名字"""
        m = re.match(r'[A-Za-z_][A-Za-z0-9_]*', str(name))
        return m.group(0) if m else f'Col{abs(hash(str(name))) % 10000}'

    @staticmethod
    def _cpp_string_literal(data: bytes) -> str:
        """长字符串分段拼接，避免超过 MSVC 单行 65535 字节限制"""
        chunks = []
        step = 2000
        for i in range(0, len(data), step):
            chunks.append(SQLiteViewer._cpp_escape(data[i:i + step]))
        if not chunks:
            return '""'
        return '\n        '.join(chunks)

    def export_current_row(self):
        if not self.current_table:
            QMessageBox.warning(self, '提示', '请先选择一个表')
            return
        row = self.table_view.currentRow()
        if row < 0:
            QMessageBox.warning(self, '提示', '请先单击选中要导出的行')
            return

        rowid = self.table_view.item(row, 0).data(Qt.UserRole)
        if rowid is None:
            QMessageBox.warning(self, '提示', '无法定位该行 rowid')
            return

        try:
            with sqlite3.connect(self.db_file) as conn:
                cur = conn.execute(
                    f'SELECT rowid,* FROM [{self.current_table}] WHERE rowid=?',
                    (rowid,))
                rec = cur.fetchone()
                headers = [d[0] for d in cur.description][1:]  # 去掉 rowid
                types = {r[1]: r[2].lower()
                         for r in conn.execute(f'PRAGMA table_info([{self.current_table}])')}
        except Exception as e:
            QMessageBox.critical(self, '错误', f'读取行失败：\n{e}')
            return
        if rec is None:
            QMessageBox.warning(self, '提示', '该行已不存在')
            return
        values = rec[1:]

        # ---- 拼 SQL（和你 C++ 示例同格式）----
        col_lines = ',\n        '.join(headers)
        q_lines   = ',\n        '.join('?' for _ in headers)
        sql = (f'INSERT INTO "{self.current_table}"\n    (\n        {col_lines}\n    )\n'
               f'    VALUES\n    (\n        {q_lines}\n    )\n    ')

        # ---- 拼 params ----
        param_lines = []
        blob_blocks = []   # 收集blob的解码内容，放到文件末尾
        blob_idx = 0

        for name, v in zip(headers, values):
            t = types.get(name, 'text')
            if v is None:
                param_lines.append(f'    params.push_back((long long)0);  // {name} = NULL(用0代替)')
            elif isinstance(v, (bytes, bytearray)):
                blob_idx += 1
                # 参数行：留占位，由C++自己组装
                param_lines.append(
                    f'    // TODO: {name} = BLOB {len(v)} bytes，请用下面【BLOB #{blob_idx} 解码内容】自行组装\n'
                    f'    // params.push_back(Build{self._safe_name(name)}());'
                )
                # 解码blob内容（复用你已有的逻辑）
                try:
                    obj = msgpack.unpackb(bytes(v), raw=False, strict_map_key=False)
                    decoded = json.dumps(obj, ensure_ascii=False, indent=2, default=str)
                except Exception:
                    try:
                        decoded = v.decode('utf-8', errors='replace')
                    except Exception:
                        decoded = f'<无法解码, {len(v)} 字节>'

                block = (
                    f'\n/* ===== BLOB #{blob_idx}  字段: {name}  原始大小: {len(v)} 字节 =====\n'
                    f'解码内容（JSON格式，供C++组装参考）:\n'
                    f'{decoded}\n'
                    f'===== BLOB #{blob_idx} 结束 ===== */\n'
                )
                blob_blocks.append(block)
            elif t in ('integer', 'int'):
                param_lines.append(f'    params.push_back((long long){v});  // {name}')
            elif t in ('real', 'float', 'double'):
                param_lines.append(f'    params.push_back((double){v!r});  // {name}')
            else:
                s = str(v).encode('utf-8')
                param_lines.append(
                    f'    params.push_back(std::string(\n        '
                    f'{self._cpp_string_literal(s)}\n    ));  // {name}')

        # ---- 生成最终代码 ----
        text = (
            '// ===== 由 SQLite 表浏览器导出 =====\n'
            '// 表: {tbl}   rowid: {rid}\n'
            '// 字符串字面量为 \\x 转义的 UTF-8 原始字节，不依赖源文件编码。\n\n'
            'SQLiteDB::Params params;\n'
            '{params}\n'
            'std::string sql =\n'
            '    "{sql}";\n'
            '\n// 执行\n// bool ok = db.Execute(sql, params);\n'
            '{blobs}'
        ).format(
            tbl=self.current_table, rid=rowid,
            params='\n'.join(param_lines),
            sql=sql.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n'),
            blobs='\n'.join(blob_blocks)
        )
        # ---- 保存 ----
        path, _ = QFileDialog.getSaveFileName(
            self, '导出行为C++代码',
            f'row_{rowid}.cpp', 'C++ Files (*.cpp);;Text Files (*.txt)')
        if not path:
            return
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        QMessageBox.information(self, '完成', f'已导出：\n{path}')



    def debug_sqlite_sequence(self):
        """
        单独对 sqlite_sequence 做 UPDATE，把异常打印到控制台，
        不经过 Qt 信号槽，方便看见 traceback。
        """
        import traceback
        sql = "UPDATE sqlite_sequence SET seq = 5 WHERE name = 'Purchases'"
        try:
            with sqlite3.connect(self.db_file) as conn:
                cur = conn.cursor()
                cur.execute(sql)
                conn.commit()
                rows = cur.rowcount
            QMessageBox.information(self, '结果', f'更新完成，影响行数：{rows}')
        except Exception as e:
            # 关键：把异常打到控制台
            traceback.print_exc()
            QMessageBox.critical(self, 'DEBUG 异常', str(e))

    def on_cell_double_click(self, r, c):

        item = self.table_view.item(r, c)

        if not item:
            return

        text = item.data(Qt.UserRole + 1)

        if text is None:
            text = item.text()

        dlg = TextViewerDialog(
            text,
            self
        )

        dlg.exec_()

    def enter_edit_mode(self):
        if self.table_view.state() == QTableWidget.EditingState:
            return
        idx = self.table_view.currentIndex()
        if idx.isValid():
            self.table_view.edit(idx)

    def delete_current_row(self):
        if not self.current_table:
            return
        row = self.table_view.currentRow()
        if row < 0:
            QMessageBox.warning(self, '提示', '请先单击选中要删除的行')
            return
        try:
            with sqlite3.connect(self.db_file) as conn:
                offset = (self.current_page - 1) * self.page_size + row
                rid = conn.execute(
                    f"SELECT rowid FROM [{self.current_table}] LIMIT 1 OFFSET {offset}"
                ).fetchone()
                if not rid:
                    raise RuntimeError('未找到对应行')
                conn.execute(
                    f"DELETE FROM [{self.current_table}] WHERE rowid=?", rid)
            QMessageBox.information(self, '成功', '已删除选中行')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'删除失败：\n{e}')

    def load_tables(self):
        try:
            with sqlite3.connect(self.db_file) as conn:
                cursor = conn.execute(
                    "SELECT name FROM sqlite_master WHERE type='table' ORDER BY name")
                tables = [row[0] for row in cursor.fetchall()]
            self.table_list.clear()
            self.table_list.addItems(tables)
            if not tables:
                QMessageBox.information(self, '提示', '数据库里没有表！')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'无法打开数据库：\n{e}')

    def load_table_data(self):
        if not self.current_table:
            return

        try:
            with sqlite3.connect(self.db_file) as conn:
                cur = conn.execute(
                    f'SELECT rowid,* FROM "{self.current_table}" '
                    f'LIMIT {self.page_size} '
                    f'OFFSET {(self.current_page - 1) * self.page_size}'
                )

                rows = cur.fetchall()

                headers = [d[0] for d in cur.description]

            self.table_view.clear()
            self.table_view.setColumnCount(len(headers))
            self.table_view.setHorizontalHeaderLabels(headers)
            self.table_view.setRowCount(len(rows))

            for r, row in enumerate(rows):
                for c, value in enumerate(row):


                    full_text = blob_to_text(
                        value,
                        truncate=False
                    )

                    show_text = blob_to_text(
                        value,
                        truncate=True
                    )

                    item = QTableWidgetItem(show_text)

                    item.setData(
                        Qt.UserRole + 1,
                        full_text
                    )

                    if c == 0:
                        item.setData(Qt.UserRole, row[0])

                    self.table_view.setItem(r, c, item)

            self.status_lbl.setText(
                f'表: {self.current_table}  页:{self.current_page}'
            )


        except Exception as e:
            traceback.print_exc()
            QMessageBox.critical(
                self,
                '错误',
                str(e)
            )

    def on_table_changed(self, item):
        self.current_table = item.text()
        self.current_page = 1
        self.load_table_data()

    def show_table_menu(self, pos):
        item = self.table_list.itemAt(pos)
        if item is None:
            return

        table_name = item.text()
        self._menu = QMenu(self)
        act_delete = self._menu.addAction('删除该表')
        action = self._menu.exec_(self.table_list.mapToGlobal(pos))
        
        if action == act_delete:
            self.delete_table(table_name)

    def delete_table(self, table_name):
        reply = QMessageBox.question(
            self, '确认删除',
            f'确定要永久删除表 "{table_name}" 吗？此操作不可恢复！',
            QMessageBox.Yes | QMessageBox.No
        )
        if reply != QMessageBox.Yes:
            return

        try:
            with sqlite3.connect(self.db_file) as conn:
                conn.execute(f'DROP TABLE "{table_name}"')
            QMessageBox.information(self, '成功', f'表 {table_name} 已删除')
            self.load_tables()
            self.current_table = None
            self.table_view.clear()
            self.status_lbl.setText('请先选择一个表')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'删除失败：\n{e}')

    def create_year_table(self):
        year, ok = QInputDialog.getText(self, '创建年份表', '请输入 4 位年份：')
        if not ok or not year.strip():
            return
        if not re.fullmatch(r'\d{4}', year.strip()):
            QMessageBox.warning(self, '格式错误', '需输入 4 位数字，如 2024')
            return

        year = year.strip()
        try:
            table_name = f"stock_prices_{year}"
            with sqlite3.connect(self.db_file) as conn:
                sql_create = f'''CREATE TABLE IF NOT EXISTS "{table_name}" (
                    stock_code TEXT,
                    date TEXT,
                    open REAL,
                    high REAL,
                    low REAL,
                    close REAL,
                    amplitude REAL,
                    pct_change REAL,
                    change REAL,
                    qfq_open REAL,
                    qfq_high REAL,
                    qfq_low REAL,
                    qfq_close REAL,
                    qfq_amplitude REAL,
                    qfq_pct_change REAL,
                    qfq_change REAL,
                    hfq_open REAL,
                    hfq_high REAL,
                    hfq_low REAL,
                    hfq_close REAL,
                    hfq_amplitude REAL,
                    hfq_pct_change REAL,
                    hfq_change REAL,
                    turnover REAL,
                    volume INTEGER,
                    amount REAL
                )'''
                conn.execute(sql_create)
            QMessageBox.information(self, '提示', f'表 {year} 已创建')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'创建失败：\n{e}')
        finally:
            self.load_tables()

    def fmt_amount(self, value):
        try:
            v = float(value)
        except (ValueError, TypeError):
            return str(value)
        if abs(v) >= 1e8:
            return f"{v / 1e8:.2f}亿"
        elif abs(v) >= 1e4:
            return f"{v / 1e4:.2f}万"
        else:
            return f"{v:.0f}"

    def _column_types(self, table):
        if hasattr(self, '_col_types_cache') and self._col_types_cache[0] == table:
            return self._col_types_cache[1]
        with sqlite3.connect(self.db_file) as conn:
            cur = conn.execute(f"SELECT * FROM [{table}] LIMIT 1")
            names = [d[0] for d in cur.description]
            types = {row[1]: row[2].lower()
                     for row in conn.execute(f"PRAGMA table_info([{table}])")}
            col_types = [types.get(n, 'text') for n in names]
        self._col_types_cache = (table, col_types)
        return col_types
    
    def _load_sqlite_sequence_safe(self):
        try:
            with sqlite3.connect(self.db_file) as conn:
                rows = conn.execute("SELECT name,seq FROM sqlite_sequence").fetchall()
            self.table_view.clear()
            self.table_view.setColumnCount(2)
            self.table_view.setRowCount(len(rows))
            self.table_view.setHorizontalHeaderLabels(['表名', 'seq'])
            self.table_view.setEditTriggers(QTableWidget.NoEditTriggers)
            for r, (name, seq) in enumerate(rows):
                self.table_view.setItem(r, 0, QTableWidgetItem(name))
                self.table_view.setItem(r, 1, QTableWidgetItem(str(seq)))
            self.status_lbl.setText('系统表 sqlite_sequence（只读）')
            self.prev_btn.setEnabled(False)
            self.next_btn.setEnabled(False)
        except Exception as e:
            QMessageBox.critical(self, '错误', f'加载 sqlite_sequence 失败：\n{e}')

    def on_cell_changed(self, r, c):
        if c == 0:
            return
        item = self.table_view.item(r, 0)
        rowid = item.data(Qt.UserRole)

        col_en = [d[0] for d in
                  sqlite3.connect(self.db_file)
                  .execute(f"SELECT rowid,* FROM [{self.current_table}] LIMIT 1")
                  .description][c]
        new_val = self.table_view.item(r, c).text()
        col_type = self._column_types(self.current_table)[c]

        try:
            if col_type in ('real', 'float'):
                new_val = float(new_val)
            elif col_type in ('integer', 'int'):
                new_val = int(new_val)
            with sqlite3.connect(self.db_file) as conn:
                conn.execute(
                    f"UPDATE [{self.current_table}] SET [{col_en}]=? WHERE rowid=?",
                    (new_val, rowid))
        except Exception as e:
            print(e)
            QMessageBox.warning(self, '保存失败', str(e))

    def prev_page(self):
        if self.current_page > 1:
            self.current_page -= 1
            self.load_table_data()


    def next_page(self):
        self.current_page += 1
        self.load_table_data()


if __name__ == '__main__':
    app = QApplication(sys.argv)
    viewer = SQLiteViewer()
    viewer.show()
    sys.exit(app.exec_())
