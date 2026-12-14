#include "AppCore.h"

#include "WebStreamer.h"

#include <QRandomGenerator>

AppCore::AppCore(QObject *parent)
    : QObject(parent)
{
    connect(&m_tickTimer, &QTimer::timeout, this, &AppCore::tick);
    m_tickTimer.start(1000);

    pushLog(QStringLiteral("AppCore registered in QML"));
}

int AppCore::counter() const { return m_counter; }

void AppCore::setCounter(int v)
{
    if (v == m_counter)
        return;
    m_counter = v;
    emit counterChanged();
}

QString AppCore::message() const { return m_message; }

void AppCore::setMessage(const QString &m)
{
    if (m == m_message)
        return;
    m_message = m;
    emit messageChanged();
}

QColor AppCore::accent() const { return m_accent; }

void AppCore::setAccent(const QColor &c)
{
    if (c == m_accent)
        return;
    m_accent = c;
    emit accentChanged();
}

QString AppCore::uptime() const
{
    const qint64 s = (QDateTime::currentMSecsSinceEpoch() - m_startedAt) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

QStringList AppCore::log() const { return m_log; }

void AppCore::bump(int by)
{
    setCounter(m_counter + by);
    pushLog(QStringLiteral("bump(%1) from QML -> counter = %2").arg(by).arg(m_counter));
}

void AppCore::reset()
{
    setCounter(0);
    pushLog(QStringLiteral("reset() from QML"));
}

void AppCore::randomAccent()
{
    setAccent(QColor::fromHsl(QRandomGenerator::global()->bounded(360), 170, 120));
    pushLog(QStringLiteral("randomAccent() -> %1").arg(m_accent.name()));
}

void AppCore::pushLog(const QString &line)
{
    m_log.prepend(QStringLiteral("[%1] %2").arg(uptime(), line));
    while (m_log.size() > 30)
        m_log.removeLast();
    emit logChanged();
}

void AppCore::tick()
{
    emit uptimeChanged();
}

void AppCore::applyConfig(int port, bool https)
{
    if (!m_streamer)
        return;
    m_streamer->shutdown();
    m_streamer->setTlsFiles(https ? m_tlsCert : QString(), https ? m_tlsKey : QString());
    m_streamer->start(quint16(port));
    pushLog(QStringLiteral("config: %1 on port %2").arg(https ? "https" : "http").arg(port));
}

void AppCore::setStreamer(WebStreamer *streamer)
{
    m_streamer = streamer;
}

void AppCore::setTlsPaths(const QString &certificatePath, const QString &keyPath)
{
    m_tlsCert = certificatePath;
    m_tlsKey = keyPath;
    emit tlsAvailableChanged();
}
