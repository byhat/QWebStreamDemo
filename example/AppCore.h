#pragma once

#include <QColor>
#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QTimer>

class WebStreamer;

class AppCore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int counter READ counter WRITE setCounter NOTIFY counterChanged)
    Q_PROPERTY(QString message READ message WRITE setMessage NOTIFY messageChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(QString uptime READ uptime NOTIFY uptimeChanged)
    Q_PROPERTY(QStringList log READ log NOTIFY logChanged)
    Q_PROPERTY(bool tlsAvailable READ tlsAvailable NOTIFY tlsAvailableChanged)

public:
    explicit AppCore(QObject *parent = nullptr);

    int counter() const;
    void setCounter(int v);
    QString message() const;
    void setMessage(const QString &m);
    QColor accent() const;
    void setAccent(const QColor &c);
    QString uptime() const;
    QStringList log() const;
    bool tlsAvailable() const { return !m_tlsCert.isEmpty(); }

    Q_INVOKABLE void bump(int by = 1);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void randomAccent();
    Q_INVOKABLE void pushLog(const QString &line);
    Q_INVOKABLE void applyConfig(int port, bool https);

    void setStreamer(WebStreamer *streamer);
    void setTlsPaths(const QString &certificatePath, const QString &keyPath);

signals:
    void counterChanged();
    void messageChanged();
    void accentChanged();
    void uptimeChanged();
    void logChanged();
    void tlsAvailableChanged();

private:
    void tick();

    int m_counter = 0;
    QString m_message = "Hello from C++!";
    QColor m_accent = QColor("#6ec18e");
    const qint64 m_startedAt = QDateTime::currentMSecsSinceEpoch();
    QStringList m_log;
    QTimer m_tickTimer;
    WebStreamer *m_streamer = nullptr;
    QString m_tlsCert;
    QString m_tlsKey;
};
