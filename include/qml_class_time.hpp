#pragma once
#include <QAbstractListModel>
#include <QJsonObject>
#include <QJsonArray>
#include <QVector>

class ClassTimeListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
public:
    enum Roles { LessonTimeIdRole = Qt::UserRole + 1, ActionRole, DataRole };
    Q_ENUM(Roles)

    explicit ClassTimeListModel(QObject* parent=nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        if (parent.isValid()) return 0;
        return m_items.size();
    }
    int count() const { return m_items.size(); }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) return {};
        const auto& o = m_items.at(index.row());
        switch (role) {
            case LessonTimeIdRole: return o.value("id");
            case ActionRole:       return o.value("action");
            case DataRole:         return o.value("data");
        }
        return {};
    }

    QHash<int, QByteArray> roleNames() const override {
        return {
            { LessonTimeIdRole, "id" },
            { ActionRole,       "action" },
            { DataRole,         "data" }
        };
    }

Q_SIGNALS:
    void countChanged();

public Q_SLOTS:
    void upsert(const QJsonObject& obj) {
        QString id = obj.value("id").toString();
        QString action = obj.value("action").toString();

        if (action == "delete") {
            removeById(id);
            return;
        }

        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("id").toString() == id) {
                m_items[i] = obj;
                Q_EMIT dataChanged(index(i,0), index(i,0), {LessonTimeIdRole,ActionRole,DataRole});
                return;
            }
        }
        beginInsertRows({}, 0, 0);
        m_items.insert(0, obj);
        endInsertRows();
        Q_EMIT countChanged();
    }

    void reset(const QJsonArray& arr) {
        beginResetModel();
        m_items.clear();
        for (auto v : arr) m_items.push_back(v.toObject());
        endResetModel();
        Q_EMIT countChanged();
    }

    bool removeById(const QString& id) {
        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("id").toString() == id) {
                beginRemoveRows({}, i, i);
                m_items.removeAt(i);
                endRemoveRows();
                Q_EMIT countChanged();
                return true;
            }
        }
        return false;
    }

private:
    QVector<QJsonObject> m_items;
};
