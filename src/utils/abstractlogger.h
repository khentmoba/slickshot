#pragma once

#include <QString>
#include <QTextStream>

#include <memory>
#include <utility>
#include <vector>

/**
 * @brief A class that allows you to log events to where they need to go.
 *
 * Owns its QTextStreams via std::unique_ptr in a std::vector (QList needs
 * copyable elements), so copying is deleted (a copy of a stream-owning
 * logger would double-free) and moving transfers ownership. Return values
 * from info()/warning()/error() move-construct.
 */
class AbstractLogger
{
public:
    enum Target
    {
        Notification = 0x01,
        Stderr = 0x02,
        LogFile = 0x08,
        String = 0x10,
        Stdout = 0x20,
        Default = Notification | LogFile | Stderr,
    };

    enum Channel
    {
        Info,
        Warning,
        Error
    };

    AbstractLogger(Channel channel = Info, int targets = Default);
    AbstractLogger(QString& str,
                   Channel channel,
                   int additionalTargets = String);
    ~AbstractLogger();

    AbstractLogger(const AbstractLogger&) = delete;
    AbstractLogger& operator=(const AbstractLogger&) = delete;
    AbstractLogger(AbstractLogger&&) noexcept;
    AbstractLogger& operator=(AbstractLogger&&) noexcept;

    // Convenience functions
    static AbstractLogger info(int targets = Default);
    static AbstractLogger warning(int targets = Default);
    static AbstractLogger error(int targets = Default);

    AbstractLogger& sendMessage(const QString& msg, Channel channel);
    AbstractLogger& operator<<(const QString& msg);
    AbstractLogger& addOutputString(QString& str);
    AbstractLogger& attachNotificationPath(const QString& path);
    AbstractLogger& enableMessageHeader(bool enable);

private:
    QString messageHeader(Channel channel, Target target);

    int m_targets;
    Channel m_defaultChannel;
    std::vector<std::unique_ptr<QTextStream>> m_textStreams;
    QString m_notificationPath;
    bool m_enableMessageHeader = true;
};
