#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QHash>
#include <QStringList>

class QDBusServiceWatcher;

class BackgroundNotifications : public QObject
{
    Q_OBJECT
public:
    explicit BackgroundNotifications(const QDBusConnection &bus = QDBusConnection::sessionBus(), QObject *parent = nullptr);
    ~BackgroundNotifications() override;
    Q_INVOKABLE void update(const QString &operation, const QString &title, const QString &text,
                            const QStringList &actions, int progress = -1);
    Q_INVOKABLE void remove(const QString &operation);
    Q_INVOKABLE void showResult(const QString &title, const QString &text);
signals:
    void action(const QString &operation, const QString &action);
    void unavailable(const QString &message);
    void available();
private slots:
    void invoked(uint id, const QString &action);
    void closed(uint id, uint reason);
private:
    struct Entry {
        uint id = 0;
        bool pending = false;
        bool dirty = false;
        bool active = false;
        QString title, text;
        QStringList actions;
        int progress = -1;
    };
    void send(const QString &operation);
    void reportAvailability();
    QDBusConnection m_bus;
    QHash<QString, Entry> m_entries;
    QDBusServiceWatcher *m_serviceWatcher;
    quint64 m_ownerGeneration = 0;
};
