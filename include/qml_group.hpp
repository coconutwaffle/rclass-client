#include <QAbstractListModel>
#include <QModelIndex>


class GroupListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { GroupIdRole = Qt::UserRole + 1, VideoIdRole, AudioIdRole, ClientIdRole };
    Q_ENUM(Roles)

    explicit GroupListModel(QObject* parent=nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        if (parent.isValid()) return 0;
        return m_items.size();
    }
    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid()) return {};
        const auto& o = m_items.at(index.row());
        switch (role) {
            case GroupIdRole:  return o.value("groupId");
            case VideoIdRole:  return o.value("video_id");
            case AudioIdRole:  return o.value("audio_id");
            case ClientIdRole: return o.value("clientId");
        }
        return {};
    }
    QHash<int, QByteArray> roleNames() const override {
        return {
            { GroupIdRole,  "groupId"  },
            { VideoIdRole,  "video_id" },
            { AudioIdRole,  "audio_id" },
            { ClientIdRole, "clientId" }
        };
    }

    // ----- GUI 스레드에서만 호출 -----
    void setFromJsonArray(const QJsonArray& arr) {
        beginResetModel();
        m_items.clear();
        m_items.reserve(arr.size());
        for (const auto& v : arr) m_items.push_back(v.toObject());
        endResetModel();
    }
    void upsert(const QJsonObject& obj) {
        const auto id = obj.value("groupId").toString();
        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("groupId").toString() == id) {
                m_items[i] = obj;
                const auto idx = index(i);
                Q_EMIT dataChanged(idx, idx);
                return;
            }
        }
        const int pos = m_items.size();
        beginInsertRows({}, pos, pos);
        m_items.push_back(obj);
        endInsertRows();
    }
    bool removeById(const QString& id) {
        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("groupId").toString() == id) {
                beginRemoveRows({}, i, i);
                m_items.removeAt(i);
                endRemoveRows();
                return true;
            }
        }
        return false;
    }

private:
    QVector<QJsonObject> m_items;
};