#pragma once
#include <QAbstractListModel>
#include <QModelIndex>
#include <QJsonArray>
#include <QJsonObject>
#include <QVector>
#include <QVariantMap>
#include <QVariantList>
#include <QObject>
#include <log.hpp>

class GroupListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
public:
    enum Roles { GroupIdRole = Qt::UserRole + 1, VideoIdRole, AudioIdRole, ClientIdRole, IsLocalRole };
    Q_ENUM(Roles)

    explicit GroupListModel(QObject* parent=nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        if (parent.isValid()) return 0;
        return m_items.size();
    }

    int count() const { return m_items.size(); } 

    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) return {};
        const auto& o = m_items.at(index.row());
        switch (role) {
            case GroupIdRole:  return o.value("groupId");
            case VideoIdRole:  return o.value("video_id");
            case AudioIdRole:  return o.value("audio_id");
            case ClientIdRole: return o.value("clientId");
            case IsLocalRole: return o.value("isLocal");
        }
        return {};
    }

    QHash<int, QByteArray> roleNames() const override {
        return {
            { GroupIdRole,  "groupId"  },
            { VideoIdRole,  "video_id" },
            { AudioIdRole,  "audio_id" },
            { ClientIdRole, "clientId" },
            { IsLocalRole, "isLocal" }
        };
    }
    
    Q_INVOKABLE QVariantMap get(int row) const {
        QVariantMap map;
        if (row < 0 || row >= m_items.size())
            return map;
        const auto& o = m_items.at(row);
        map["groupId"]  = o.value("groupId").toVariant();
        map["video_id"] = o.value("video_id").toVariant();
        map["audio_id"] = o.value("audio_id").toVariant();
        map["clientId"] = o.value("clientId").toVariant();
        return map;
    }

    Q_INVOKABLE bool moveRow(int from, int to) {
        if (from < 0 || from >= m_items.size() || to < 0 || to >= m_items.size())
            return false;
        if (from == to) return false;

        beginMoveRows({}, from, from, {}, (from < to) ? to + 1 : to);
        m_items.move(from, to);
        endMoveRows();
        return true;
    }

    Q_INVOKABLE QVariantMap findByGroupId(const QString& groupId) const {
        for (const auto& item : m_items) {
            if (item.value("groupId").toString() == groupId) {
                return item.toVariantMap();
            }
        }
        return {};
    }

    Q_INVOKABLE QVariantMap findByProducerId(const QString& producerId) const {
        for (const auto& item : m_items) {
            if (item.value("video_id").toString() == producerId || item.value("audio_id").toString() == producerId) {
                return item.toVariantMap();
            }
        }
        return {};
    }

Q_SIGNALS:
    void countChanged();
    void videoIdChanged(int groupId, QString oldValue, QString newValue);
    void audioIdChanged(int groupId, QString oldValue, QString newValue);
    void clientIdChanged(int groupId, QString newValue);

public Q_SLOTS:
    // QML에서 JS 배열로 호출할 수 있는 버전
    void resetGroups(const QVariantList& arr) {
        beginResetModel();
        m_items.clear();
        m_items.reserve(arr.size());
        for (const auto& v : arr)
            m_items.push_back(QJsonObject::fromVariantMap(v.toMap()));
        endResetModel();
        Q_EMIT countChanged(); 
    }

    // C++에서 QJsonArray로도 연결하고 싶으면 오버로드 유지
    void resetGroups(const QJsonArray& arr) {
        beginResetModel();
        m_items.clear();
        m_items.reserve(arr.size());
        for (const auto& v : arr) m_items.push_back(v.toObject());
        endResetModel();
        Q_EMIT countChanged(); 
    }

    // QML에서 JS 객체로 호출 가능
    void upsert(const QVariantMap& map) {
        upsertJson(QJsonObject::fromVariantMap(map));
    }

    // C++에서 QJsonObject로도 연결 가능
    void upsert(const QJsonObject& obj) {
        upsertJson(obj);
    }

    bool removeById(const int id) {
        LOGI("removeById", "gid: " << id << "size: " << m_items.size());
        for (int i=0;i<m_items.size();++i) {
            LOGI("remove cmp", "val: " << m_items[i].value("groupId").toInt() << "gid: "<< id << "res:" << (m_items[i].value("groupId").toInt() == id));
            if (m_items[i].value("groupId").toInt() == id) {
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
    void upsertJson(const QJsonObject& objIn) {
        QJsonObject obj = objIn;
        if (!obj.contains("isLocal"))
            obj["isLocal"] = false;
        LOGI("upsertJson", QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString());
        QJsonValue v = obj.value("groupId");
        if (v.isUndefined() || v.isNull())
            return;

        const int id = v.toInt();
        LOGI("upsertJson", "gid:" << id);

        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("groupId").toInt() == id) {
                LOGI("upsertJson", "try to Edit: " << id);
                const auto old = m_items[i];
                m_items[i] = obj;

                QVector<int> roles;
                if (old.value("video_id")  != obj.value("video_id"))  
                {
                    roles << VideoIdRole;
                    Q_EMIT videoIdChanged(id, old.value("video_id").toString(), obj.value("video_id").toString());
                }
                if (old.value("audio_id")  != obj.value("audio_id"))  
                {
                    roles << AudioIdRole;
                    Q_EMIT audioIdChanged(id, old.value("audio_id").toString(), obj.value("audio_id").toString());
                }
                if (old.value("clientId")  != obj.value("clientId"))  
                {
                    roles << ClientIdRole;
                    Q_EMIT clientIdChanged(id, obj.value("clientId").toString());
                }
                const auto idx = index(i, 0);
                if (!roles.isEmpty())
                    Q_EMIT dataChanged(idx, idx, roles);
                return;
            }
        }
        const int pos = 0; // 최신을 앞에 붙이려면 0, 뒤에 붙이려면 m_items.size()
        LOGI("upsertJson", "try to insert new: " << id);
        beginInsertRows({}, pos, pos);
        m_items.insert(pos, obj);
        endInsertRows();
        Q_EMIT countChanged();
    }

private:
    QVector<QJsonObject> m_items;
};
