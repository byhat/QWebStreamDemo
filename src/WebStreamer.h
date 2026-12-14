#pragma once

#include <QObject>
#include <QQuickWindow>
#include <QString>
#include <cstddef>

class WebStreamer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(int fps READ fps NOTIFY fpsChanged)
    Q_PROPERTY(QString url READ url NOTIFY urlChanged)
    Q_PROPERTY(bool peerConnected READ peerConnected NOTIFY peerConnectedChanged)
    Q_PROPERTY(bool streamingEnabled READ streamingEnabled WRITE setStreamingEnabled NOTIFY streamingEnabledChanged)

public:
    explicit WebStreamer(QObject *parent = nullptr);
    ~WebStreamer() override;

    void attach(QQuickWindow *window);
    bool start(quint16 port = 8080);
    void shutdown();
    void setTlsFiles(const QString &certificatePath, const QString &keyPath);

    QString state() const;
    int fps() const;
    QString url() const;
    bool peerConnected() const;
    bool streamingEnabled() const;

public slots:

    void setStreamingEnabled(bool on);

signals:
    void stateChanged();
    void fpsChanged();
    void urlChanged();
    void peerConnectedChanged();
    void streamingEnabledChanged();

private:
    class Impl;

    static constexpr std::size_t kImplSize = 768;
    static constexpr std::size_t kImplAlign = 16;
    alignas(kImplAlign) std::byte m_impl[kImplSize];

    Impl *d() noexcept;
    const Impl *d() const noexcept;
};
