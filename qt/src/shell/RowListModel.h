/*
 * xournal-qt: a list model whose rows are read as a whole again and again (from files, each second or after a change):
 * replaceRows() tells the view only what differs. What is the same at the beginning and at the end stays, so a row that
 * is written in, dragged or played keeps its item, and the view does not jump.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include <QAbstractListModel>

namespace xqt {

class RowListModel: public QAbstractListModel {
protected:
    using QAbstractListModel::QAbstractListModel;

    /// `rows` (what rowCount() and data() read) become `next`. `same(a, b)`: the same row, maybe with other contents
    /// (`==` compares those). The rows between those that stay come and go as one block.
    template <typename Row, typename Same>
    void replaceRows(std::vector<Row>& rows, std::vector<Row> next, Same same) {
        const auto begin = [](std::vector<Row>& v, size_t i) { return v.begin() + static_cast<std::ptrdiff_t>(i); };
        const size_t most = std::min(rows.size(), next.size());
        size_t head = 0;
        while (head < most && same(rows[head], next[head])) {
            ++head;
        }
        size_t tail = 0;
        while (tail < most - head && same(rows[rows.size() - 1 - tail], next[next.size() - 1 - tail])) {
            ++tail;
        }
        if (const size_t end = rows.size() - tail; head < end) {
            beginRemoveRows({}, static_cast<int>(head), static_cast<int>(end) - 1);
            rows.erase(begin(rows, head), begin(rows, end));
            endRemoveRows();
        }
        if (const size_t end = next.size() - tail; head < end) {
            beginInsertRows({}, static_cast<int>(head), static_cast<int>(end) - 1);
            rows.insert(begin(rows, head), begin(next, head), begin(next, end));
            endInsertRows();
        }
        for (size_t i = 0; i < rows.size(); ++i) {
            const bool other = !(rows[i] == next[i]);
            rows[i] = std::move(next[i]);  // (also what `==` leaves out)
            if (other) {
                const QModelIndex at = index(static_cast<int>(i));
                Q_EMIT dataChanged(at, at);
            }
        }
    }
};

}  // namespace xqt
