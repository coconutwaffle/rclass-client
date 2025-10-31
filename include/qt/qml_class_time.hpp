#pragma once
#include <QAbstractListModel>
#include <QJsonObject>
#include <QJsonArray>
#include <QVector>
#include <log.hpp>

class ClassTimeListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
public:
    enum Roles {
        LessonTimeIdRole = Qt::UserRole + 1,
        TimezoneRole,
        EarlyOpenWindowRole,
        WeekStartRole,
        WeekEndRole,
        StartRole,
        EndRole
    };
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
            case LessonTimeIdRole:    return o.value("lesson_time_id");
            case TimezoneRole:        return o.value("timezone");
            case EarlyOpenWindowRole: return o.value("early_open_window");
            case WeekStartRole:       return o.value("week_start");
            case WeekEndRole:         return o.value("week_end");
            case StartRole:           return o.value("start"); // QJsonObject
            case EndRole:             return o.value("end");   // QJsonObject
        }
        return {};
    }

    QHash<int, QByteArray> roleNames() const override {
        return {
            { LessonTimeIdRole,    "lessonTimeId" },
            { TimezoneRole,        "timezone" },
            { EarlyOpenWindowRole, "earlyOpenWindow" },
            { WeekStartRole,       "weekStart" },
            { WeekEndRole,         "weekEnd" },
            { StartRole,           "start" },
            { EndRole,             "end" }
        };
    }

Q_SIGNALS:
    void countChanged();

public Q_SLOTS:
    void upsert(const QJsonObject& obj) {
        LOGI("ClassTimeListModel::upsert", QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString());
        QJsonObject dataObj = obj.value("data").toObject();
        if (dataObj.isEmpty())
            return;


        QString id = obj.value("class_id").toString();
        QString action = obj.value("action").toString();

        if (action == "delete") {
            removeById(id);
            return;
        }

        // action / class_id 같이 필요한 값 merge
        dataObj["action"] = obj.value("action").toString();
        dataObj["class_id"] = id;

        for (int i=0;i<m_items.size();++i) {
            if (m_items[i].value("lesson_time_id").toString() == id) {
                m_items[i] = dataObj;
                Q_EMIT dataChanged(index(i,0), index(i,0),
                                   {LessonTimeIdRole, TimezoneRole,
                                    EarlyOpenWindowRole, WeekStartRole,
                                    WeekEndRole, StartRole, EndRole});
                return;
            }
        }
        beginInsertRows({}, 0, 0);
        m_items.insert(0, dataObj);
        endInsertRows();
        Q_EMIT countChanged();
    }

    void reset(const QJsonArray& arr) {
        beginResetModel();
        m_items.clear();
        for (auto v : arr) 
        {
            QJsonObject obj = v.toObject();
            QString jsonStr = QString::fromUtf8(
                QJsonDocument(obj).toJson(QJsonDocument::Compact)
            );
            LOGI("ClassTimeListModel::reset", jsonStr.toStdString());
            m_items.push_back(obj);
        }
        endResetModel();
        Q_EMIT countChanged();
    }

    bool removeById(const QString& id) {
        for (int i=0;i<m_items.size();++i) {
            LOGI("ClassTimeListModel::removeById", "id: " << id.toStdString() << ", checking: " << m_items[i].value("lesson_time_id").toString().toStdString());
            if (m_items[i].value("lesson_time_id").toString() == id) {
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
