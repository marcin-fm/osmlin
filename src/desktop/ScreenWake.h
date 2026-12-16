#pragma once

#include <QObject>
#include <QTimer>

class ApplicationProfiles;

class ScreenWakeBackend
{
public:
    virtual ~ScreenWakeBackend() = default;
    virtual bool acquire() = 0;
    virtual void release() = 0;
};

class ScreenWake : public QObject
{
    Q_OBJECT
public:
    ScreenWake(ApplicationProfiles &profiles, ScreenWakeBackend &backend, QObject *parent = nullptr);
    ~ScreenWake() override;
    void setVisible(bool visible);
    void instruction();
    void clearInstruction();
    void interaction();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resetTimersAndRefresh();
    void refresh();
    ApplicationProfiles &m_profiles;
    ScreenWakeBackend &m_backend;
    QTimer m_interactionTimer;
    QTimer m_instructionTimer;
    bool m_visible = false;
    bool m_held = false;
};

class DesktopScreenWake : public ScreenWakeBackend
{
public:
    ~DesktopScreenWake() override;
    bool acquire() override;
    void release() override;
private:
    unsigned int m_cookie = 0;
    bool m_held = false;
    bool m_sessionManager = false;
};
