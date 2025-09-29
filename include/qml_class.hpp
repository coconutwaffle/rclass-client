#pragma once
#include <QAbstractListModel>
#include <QJsonObject>
#include <QJsonArray>
#include <QVector>
#include <log.hpp>

class ClassListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
public:
    enum Roles {
        ClassIdRole = Qt::UserRole + 1,
        ClassNameRole,
        CreatorIdRole,
        AliveRole,
        MinPartRole,
        MaxNoAppearRole,
        StartLateRole,
        EarlyExitRole,
        ActionRole,
        DataRole
    };
    Q_ENUM(Roles)

    explicit ClassListModel(QObject* parent=nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        if (parent.isValid()) return 0;
        return m_items.size();
    }
    int count() const { return m_items.size(); }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) return {};
        const auto& o = m_items.at(index.row());
        switch (role) {
            case ClassIdRole:      return o.value("class_id");
            case ClassNameRole:    return o.value("class_name");
            case CreatorIdRole:    return o.value("creator_id");
            case AliveRole:        return o.value("alive");
            case MinPartRole:      return o.value("min_part");
            case MaxNoAppearRole:  return o.value("max_noappear");
            case StartLateRole:    return o.value("start_late");
            case EarlyExitRole:    return o.value("early_exit");
            case ActionRole:       return o.value("action");
            case DataRole:         return o.value("data");
        }
        return {};
    }

    QHash<int, QByteArray> roleNames() const override {
        return {
            { ClassIdRole,      "class_id" },
            { ClassNameRole,    "class_name" },
            { CreatorIdRole,    "creator_id" },
            { AliveRole,        "alive" },
            { MinPartRole,      "min_part" },
            { MaxNoAppearRole,  "max_noappear" },
            { StartLateRole,    "start_late" },
            { EarlyExitRole,    "early_exit" },
            { ActionRole,       "action" },
            { DataRole,         "data" }
        };
    }
    Q_INVOKABLE QJsonObject get(int row) const {
        if (row < 0 || row >= m_items.size()) return {};
        return m_items.at(row);
    }

Q_SIGNALS:
    void countChanged();

public Q_SLOTS:
    void upsert(const QJsonObject& obj) {
        QString jsonStr = QString::fromUtf8(
            QJsonDocument(obj).toJson(QJsonDocument::Compact)
        );
        QString id = obj.value("class_id").toString();
        QString action = obj.value("action").toString();

        if (action == "delete") {

            removeById(id);
            return;
        }

        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("class_id").toString() == id) {
                m_items[i] = obj;
                Q_EMIT dataChanged(index(i,0), index(i,0), {ClassIdRole,ActionRole,DataRole});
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
        for (auto v : arr) {
            m_items.push_back(v.toObject());
        } 
        endResetModel();
        Q_EMIT countChanged();
    }

    bool removeById(const QString& id) {
        for (int i=0;i<m_items.size();++i) {
            QString currentId = m_items[i].value("class_id").toString();
            LOGI("ClassListModel::removeById", "try id: " << currentId.toStdString());

            if (currentId == id) {
                beginRemoveRows({}, i, i);
                m_items.removeAt(i);
                endRemoveRows();
                LOGI("ClassListModel::removeById", "deleted id: " << id.toStdString());
                Q_EMIT countChanged();
                return true;
            }
        }
        return false;
    }

private:
    QVector<QJsonObject> m_items;
};
