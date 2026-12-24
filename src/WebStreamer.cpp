#define GST_USE_UNSTABLE_API 1

#include "WebStreamer.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

#if __has_include(<QtGui/qpa/qwindowsysteminterface.h>)
#include <QtGui/qpa/qwindowsysteminterface.h>
#define WEBSTREAM_QPA 1
#else
#define WEBSTREAM_QPA 0
#endif

#include <chrono>

#ifdef WEBSTREAM_TLS
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#endif

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>

#include <gst/app/gstappsrc.h>
#include <gst/gst.h>
#include <gst/sdp/sdp.h>
#include <gst/video/video.h>
#include <gst/webrtc/webrtc.h>

namespace {

struct GstObjectDeleter {
    void operator()(gpointer p) const noexcept { gst_object_unref(p); }
};

template<typename T>
using GstRef = std::unique_ptr<T, GstObjectDeleter>;

using GstElementRef = GstRef<GstElement>;
using GstBusRef = GstRef<GstBus>;

struct GstPromiseDeleter {
    void operator()(GstPromise *p) const noexcept { gst_promise_unref(p); }
};
using GstPromiseRef = std::unique_ptr<GstPromise, GstPromiseDeleter>;

struct GstSdpDescriptionDeleter {
    void operator()(GstWebRTCSessionDescription *p) const noexcept
    {
        gst_webrtc_session_description_free(p);
    }
};
using GstSdpDescriptionRef =
    std::unique_ptr<GstWebRTCSessionDescription, GstSdpDescriptionDeleter>;

struct GstSdpMessageDeleter {
    void operator()(GstSDPMessage *p) const noexcept { gst_sdp_message_free(p); }
};
using GstSdpMessageRef = std::unique_ptr<GstSDPMessage, GstSdpMessageDeleter>;

struct GstBufferDeleter {
    void operator()(GstBuffer *p) const noexcept { gst_buffer_unref(p); }
};
using GstBufferRef = std::unique_ptr<GstBuffer, GstBufferDeleter>;

struct GstEventDeleter {
    void operator()(GstEvent *p) const noexcept { gst_event_unref(p); }
};
using GstEventRef = std::unique_ptr<GstEvent, GstEventDeleter>;

struct GstCapsDeleter {
    void operator()(GstCaps *p) const noexcept { gst_caps_unref(p); }
};
using GstCapsRef = std::unique_ptr<GstCaps, GstCapsDeleter>;

struct GFreeDeleter {
    void operator()(gpointer p) const noexcept { g_free(p); }
};
using GCharRef = std::unique_ptr<gchar, GFreeDeleter>;

struct GErrorDeleter {
    void operator()(GError *p) const noexcept { g_error_free(p); }
};
using GErrorRef = std::unique_ptr<GError, GErrorDeleter>;

bool isTextInput(const QObject *obj)
{
    for (const QMetaObject *mo = obj ? obj->metaObject() : nullptr; mo; mo = mo->superClass()) {
        const QByteArray name = mo->className();
        if (name == "QQuickTextInput" || name == "QQuickTextEdit")
            return true;
    }
    return false;
}

}

class WebStreamer::Impl : public QObject
{
public:
    explicit Impl(WebStreamer *facade);
    ~Impl() override;

    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;

    void attach(QQuickWindow *window);
    bool start(quint16 port);
    void shutdown();

    void setEnabled(bool on);
    bool enabled() const { return m_enabled; }
    void setTlsFiles(const QString &certificatePath, const QString &keyPath);
    bool usingTls() const
    {
#ifdef WEBSTREAM_TLS
        return !m_tlsCert.isNull();
#else
        return false;
#endif
    }

    QString state() const { return m_state; }
    int fps() const { return m_fps; }
    QString url() const { return m_url; }
    bool peerConnected() const { return m_peerConnected; }

private:
    std::unique_ptr<QTcpServer> makeServer();

    struct Candidate
    {
        int mline = 0;
        QByteArray candidate;
    };

    struct PeerSession
    {
        Impl *self = nullptr;
        QString id;
        GstElementRef pipeline;
        GstElementRef appsrc;
        GstElementRef webrtcbin;
        GstWebRTCDataChannel *channel = nullptr;
        std::atomic<bool> channelOpen{false};
        std::thread pusher;
        bool pusherRun = false;
        std::mutex candMutex;
        std::vector<Candidate> localCandidates;
        bool peerConnected = false;
        qint64 lastFrameId = 0;
        QSize capsSize;

        ~PeerSession()
        {
            if (channel)
                g_object_unref(channel);
        }
    };

    void onClientConnected();
    void onClientReadyRead();
    void onClientDisconnected();
    void handleRequest(QTcpSocket *sock, const QByteArray &method,
                       const QString &path, const QUrlQuery &query,
                       const QByteArray &body);
    static void sendHttp(QTcpSocket *sock, const QByteArray &status,
                         const QByteArray &contentType, const QByteArray &body);

    QByteArray createSession(const QByteArray &offerSdp, QString *idOut, QString *errorOut);
    void removeSession(const QString &id);
    PeerSession *findSession(const QString &id);
    void recomputeStatus();
    static void forceKeyframe(PeerSession &s);
    void onIceStateChanged(PeerSession *s, gint state);
    static void iceCandidateCb(GstElement *self, guint mline, gchar *candidate, gpointer user);
    static void dataChannelCb(GstElement *self, GstWebRTCDataChannel *channel, gpointer user);
    static void dcOpenCb(GstWebRTCDataChannel *channel, gpointer user);
    static void dcMessageCb(GstWebRTCDataChannel *channel, gchar *data, gpointer user);
    static void dcClosedCb(GstWebRTCDataChannel *channel, gpointer user);
    static void iceStateCb(GObject *obj, GParamSpec *pspec, gpointer user);
    static GstBusSyncReply busSyncCb(GstBus *bus, GstMessage *msg, gpointer user);

    void captureTick();
    void pusherLoop(PeerSession *s);
    void statsTick();

    void handleInputMessage(const QByteArray &json);

    void sendToSession(PeerSession *s, const QByteArray &json);
    void sendToViewers(const QByteArray &json);
    void sendImeState(PeerSession *only = nullptr);

    void setState(const QString &s);
    void setFps(int v);
    void setPeerConnected(bool v);

    WebStreamer *m_facade;
    QQuickWindow *m_window = nullptr;
    bool m_gstOk = false;
    std::unique_ptr<QTcpServer> m_server;
#ifdef WEBSTREAM_TLS
    QSslCertificate m_tlsCert;
    QSslKey m_tlsKey;
#endif
    QHash<QTcpSocket *, QByteArray> m_rx;
    QByteArray m_indexHtml;

    std::vector<std::unique_ptr<PeerSession>> m_sessions;
    int m_sessionCounter = 0;

    QTimer m_captureTimer;
    QTimer m_statsTimer;
    std::mutex m_imgMutex;
    std::condition_variable m_frameCv;
    QImage m_latestFrame;
    qint64 m_frameId = 0;
    std::atomic<int> m_capturedFrames{0};
    std::atomic<bool> m_capturePending{false};

    int m_streamW = 0;
    int m_streamH = 0;

    quint16 m_port = 8080;
    quint16 m_preferredPort = 8080;
    bool m_enabled = false;
    QString m_state = "idle";
    QString m_url;
    int m_fps = 0;
    bool m_peerConnected = false;
    bool m_imeActive = false;
};

WebStreamer::Impl::Impl(WebStreamer *facade)
    : QObject(facade)
    , m_facade(facade)
{
    GError *rawErr = nullptr;
    m_gstOk = gst_init_check(nullptr, nullptr, &rawErr);
    GErrorRef gstErr{ rawErr };
    if (!m_gstOk) {
        qWarning().noquote() << "webstream: gst_init failed:"
                             << (gstErr ? gstErr->message : "?");
        setState(QStringLiteral("unavailable"));
        return;
    }

    QFile f(QStringLiteral(":/webstream/www/index.html"));
    if (f.open(QIODevice::ReadOnly))
        m_indexHtml = f.readAll();

    connect(&m_captureTimer, &QTimer::timeout, this, &Impl::captureTick);
    connect(&m_statsTimer, &QTimer::timeout, this, &Impl::statsTick);
    m_captureTimer.setInterval(40);
    m_statsTimer.setInterval(1000);

    if (auto *gui = qGuiApp) {
        connect(gui, &QGuiApplication::focusObjectChanged, this, [this](QObject *focus) {
            const bool on = isTextInput(focus);
            if (on == m_imeActive)
                return;
            m_imeActive = on;
            sendImeState();
        });
    }
}

WebStreamer::Impl::~Impl()
{
    shutdown();
}

void WebStreamer::Impl::shutdown()
{
    m_captureTimer.stop();
    m_statsTimer.stop();
    while (!m_sessions.empty())
        removeSession(m_sessions.front()->id);
    const QList<QTcpSocket *> sockets = m_rx.keys();
    for (QTcpSocket *sock : sockets)
        sock->abort();
    m_rx.clear();
    m_server.reset();
    setFps(0);
    setPeerConnected(false);
    m_enabled = false;
    setState(QStringLiteral("idle"));
}

void WebStreamer::Impl::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    if (on)
        start(m_preferredPort);
    else
        shutdown();
}

void WebStreamer::Impl::setTlsFiles(const QString &certificatePath, const QString &keyPath)
{
#ifdef WEBSTREAM_TLS
    if (certificatePath.isEmpty() && keyPath.isEmpty()) {
        if (m_tlsCert.isNull())
            return;
        m_tlsCert = QSslCertificate();
        m_tlsKey = QSslKey();
    } else {
        QFile certFile(certificatePath);
        if (!certFile.open(QIODevice::ReadOnly)) {
            setState(QStringLiteral("error: tls: cannot read %1").arg(certificatePath));
            return;
        }
        const QList<QSslCertificate> chain = QSslCertificate::fromData(certFile.readAll());
        if (chain.isEmpty() || chain.first().isNull()) {
            setState(QStringLiteral("error: tls: no certificate in %1").arg(certificatePath));
            return;
        }
        QFile keyFile(keyPath);
        if (!keyFile.open(QIODevice::ReadOnly)) {
            setState(QStringLiteral("error: tls: cannot read %1").arg(keyPath));
            return;
        }
        const QByteArray keyData = keyFile.readAll();
        QSslKey key(keyData, QSsl::Rsa, QSsl::Pem);
        if (key.isNull())
            key = QSslKey(keyData, QSsl::Ec, QSsl::Pem);
        if (key.isNull()) {
            setState(QStringLiteral("error: tls: unsupported private key"));
            return;
        }
        m_tlsCert = chain.first();
        m_tlsKey = key;
    }

    if (m_server && m_server->isListening()) {
        const quint16 port = m_preferredPort;
        shutdown();
        start(port);
        emit m_facade->streamingEnabledChanged();
    }
#else
    Q_UNUSED(certificatePath)
    Q_UNUSED(keyPath)
    setState(QStringLiteral("error: built without TLS support (WEBSTREAM_TLS)"));
#endif
}

std::unique_ptr<QTcpServer> WebStreamer::Impl::makeServer()
{
#ifdef WEBSTREAM_TLS
    if (!m_tlsCert.isNull()) {
        auto *ssl = new QSslServer;
        QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
        cfg.setLocalCertificate(m_tlsCert);
        cfg.setPrivateKey(m_tlsKey);
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
        ssl->setSslConfiguration(cfg);
        return std::unique_ptr<QTcpServer>(ssl);
    }
#endif
    return std::make_unique<QTcpServer>();
}

void WebStreamer::Impl::attach(QQuickWindow *window)
{
    m_window = window;
}

bool WebStreamer::Impl::start(quint16 port)
{
    if (!m_gstOk) {
        setState(QStringLiteral("unavailable"));
        return false;
    }
    if (m_server && m_server->isListening())
        return true;

    if (m_window) {
        const qreal dpr = m_window->devicePixelRatio();
        m_streamW = qRound(m_window->width() * dpr);
        m_streamH = qRound(m_window->height() * dpr);
    }
    if (m_streamW < 2 || m_streamH < 2) {
        m_streamW = 800;
        m_streamH = 520;
    }

    m_server = makeServer();
    connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, this, &Impl::onClientConnected);
    for (quint16 p = port; p < port + 16; ++p) {
        if (m_server->listen(QHostAddress::Any, p)) {
            m_port = p;
            break;
        }
    }
    if (!m_server->isListening()) {
        m_server.reset();
        setState(QStringLiteral("error: ports %1+ busy").arg(port));
        return false;
    }
    m_preferredPort = m_port;
    m_enabled = true;
    m_captureTimer.start();
    m_statsTimer.start();

    QString addr = QStringLiteral("localhost");
    for (const QHostAddress &a : QNetworkInterface::allAddresses()) {
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback()) {
            addr = a.toString();
            break;
        }
    }
    m_url = QStringLiteral("%1://%2:%3")
                .arg(usingTls() ? QStringLiteral("https") : QStringLiteral("http"), addr)
                .arg(m_port);
    emit m_facade->urlChanged();
    setState(QStringLiteral("waiting"));
    qInfo().noquote() << "webstream: open in a browser" << m_url;
    return true;
}

void WebStreamer::Impl::setState(const QString &s)
{
    if (s == m_state)
        return;
    m_state = s;
    emit m_facade->stateChanged();
}

void WebStreamer::Impl::setFps(int v)
{
    if (v == m_fps)
        return;
    m_fps = v;
    emit m_facade->fpsChanged();
}

void WebStreamer::Impl::setPeerConnected(bool v)
{
    if (v == m_peerConnected)
        return;
    m_peerConnected = v;
    emit m_facade->peerConnectedChanged();
}

void WebStreamer::Impl::onClientConnected()
{
    if (!m_server)
        return;
    while (auto *sock = m_server->nextPendingConnection()) {
        connect(sock, &QTcpSocket::readyRead, this, &Impl::onClientReadyRead);
        connect(sock, &QTcpSocket::disconnected, this, &Impl::onClientDisconnected);
    }
}

void WebStreamer::Impl::onClientDisconnected()
{
    auto *sock = qobject_cast<QTcpSocket *>(sender());
    m_rx.remove(sock);
    sock->deleteLater();
}

void WebStreamer::Impl::onClientReadyRead()
{
    auto *sock = qobject_cast<QTcpSocket *>(sender());
    QByteArray &buf = m_rx[sock];
    buf += sock->readAll();

    const int headerEnd = buf.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (buf.size() > 64 * 1024)
            sock->abort();
        return;
    }
    const QByteArray header = buf.left(headerEnd);

    int contentLength = 0;
    static const QRegularExpression re(
        QStringLiteral("content-length:\\s*(\\d+)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(QString::fromLatin1(header));
    if (m.hasMatch())
        contentLength = m.captured(1).toInt();

    const int bodyStart = headerEnd + 4;
    if (buf.size() < bodyStart + contentLength)
        return;

    const QByteArray body = buf.mid(bodyStart, contentLength);
    m_rx.remove(sock);

    const QList<QByteArray> requestLine = header.left(header.indexOf('\r')).split(' ');
    if (requestLine.size() < 2) {
        sock->abort();
        return;
    }

    const QString target = QString::fromUtf8(requestLine.at(1));
    const QString path = target.section('?', 0, 0);
    const QUrlQuery query(target.section('?', 1));

    handleRequest(sock, requestLine.at(0), path, query, body);
}

void WebStreamer::Impl::handleRequest(QTcpSocket *sock, const QByteArray &method,
                                      const QString &path, const QUrlQuery &query,
                                      const QByteArray &body)
{
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        sendHttp(sock, "200 OK", "text/html; charset=utf-8", m_indexHtml);
        return;
    }

    if (method == "POST" && path == "/offer") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString sdp = req.value("sdp").toString();
        if (sdp.isEmpty()) {
            sendHttp(sock, "400 Bad Request", "application/json", R"({"error":"no sdp"})");
            return;
        }

        setState(QStringLiteral("negotiating"));
        QString error, id;
        const QByteArray answer = createSession(sdp.toUtf8(), &id, &error);
        if (id.isEmpty()) {
            setState(QStringLiteral("error: %1").arg(error));
            sendHttp(sock, "500 Internal Server Error", "application/json",
                     QJsonDocument(QJsonObject{ { "error", error } }).toJson(QJsonDocument::Compact));
            recomputeStatus();
            return;
        }

        recomputeStatus();
        sendHttp(sock, "200 OK", "application/json",
                 QJsonDocument(QJsonObject{ { "type", QStringLiteral("answer") },
                                             { "sdp", QString::fromUtf8(answer) },
                                             { "id", id } })
                     .toJson(QJsonDocument::Compact));
    } else if (method == "POST" && path == "/ice") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        PeerSession *s = findSession(req.value("id").toString());
        if (!s) {
            sendHttp(sock, "404 Not Found", "application/json", R"({"error":"no session"})");
            return;
        }
        const int mline = req.value("sdpMLineIndex").toInt();
        const QByteArray cand = req.value("candidate").toString().toUtf8();
        if (!cand.isEmpty())
            g_signal_emit_by_name(s->webrtcbin.get(), "add-ice-candidate",
                                  (guint)mline, cand.constData());
        sendHttp(sock, "200 OK", "application/json", "{}");
    } else if (method == "GET" && path == "/ice") {
        PeerSession *s = findSession(query.queryItemValue(QStringLiteral("id")));
        if (!s) {
            sendHttp(sock, "404 Not Found", "application/json", R"({"error":"no session"})");
            return;
        }
        QJsonArray arr;
        {
            std::lock_guard<std::mutex> lk(s->candMutex);
            for (const Candidate &c : s->localCandidates)
                arr.append(QJsonObject{ { "candidate", QString::fromUtf8(c.candidate) },
                                         { "sdpMLineIndex", c.mline } });
        }
        sendHttp(sock, "200 OK", "application/json",
                 QJsonDocument(QJsonObject{ { "candidates", arr } }).toJson(QJsonDocument::Compact));
    } else {
        sendHttp(sock, "404 Not Found", "text/plain", "not found");
    }
}

void WebStreamer::Impl::sendHttp(QTcpSocket *sock, const QByteArray &status,
                                 const QByteArray &contentType, const QByteArray &body)
{
    QByteArray resp = "HTTP/1.1 " + status + "\r\n"
                      "Content-Type: " + contentType + "\r\n"
                      "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
                      "Cache-Control: no-store\r\n"
                      "Connection: close\r\n"
                      "\r\n";
    resp += body;
    sock->write(resp);
    sock->flush();
    sock->disconnectFromHost();
}

QByteArray WebStreamer::Impl::createSession(const QByteArray &offerSdp, QString *idOut,
                                            QString *errorOut)
{
    auto s = std::make_unique<PeerSession>();
    s->self = this;
    s->id = QStringLiteral("s%1").arg(++m_sessionCounter);

    static const QRegularExpression ptRe(QStringLiteral("a=rtpmap:(\\d+) VP8/90000"));
    const auto ptMatch = ptRe.match(QString::fromUtf8(offerSdp));
    if (!ptMatch.hasMatch()) {
        *errorOut = QStringLiteral("the offer carries no VP8");
        return {};
    }
    const int vp8Pt = ptMatch.captured(1).toInt();

    const int bitrate = qMax(2000000, m_streamW * m_streamH * 5);
    const QString pipelineDesc = QStringLiteral(
                                    "appsrc name=framesrc is-live=true block=true do-timestamp=true format=time "
                                    "max-bytes=24000000 "
                                    "caps=video/x-raw,format=BGRA,width=%1,height=%2,framerate=25/1 "
                                    "! videoconvert "
                                    "! video/x-raw,format=I420 "
                                    "! vp8enc name=enc deadline=1 cpu-used=5 target-bitrate=%3 "
                                    "  error-resilient=1 keyframe-max-dist=250 threads=4 "
                                    "! rtpvp8pay pt=%4 "
                                    "! application/x-rtp,media=video,encoding-name=VP8,payload=%4,clock-rate=90000 "
                                    "! webrtcbin name=wsink bundle-policy=max-bundle latency=30")
                                    .arg(m_streamW)
                                    .arg(m_streamH)
                                    .arg(bitrate)
                                    .arg(vp8Pt);

    GstElement *rawPipeline = nullptr;
    {
        GError *raw = nullptr;
        rawPipeline = gst_parse_launch(pipelineDesc.toUtf8().constData(), &raw);
        GErrorRef err{ raw };
        if (!rawPipeline) {
            *errorOut = QString::fromUtf8(err ? err->message : "gst_parse_launch");
            return {};
        }
    }
    s->pipeline.reset(rawPipeline);

    s->appsrc.reset(gst_bin_get_by_name(GST_BIN(s->pipeline.get()), "framesrc"));
    s->webrtcbin.reset(gst_bin_get_by_name(GST_BIN(s->pipeline.get()), "wsink"));

    g_signal_connect(s->webrtcbin.get(), "on-ice-candidate", G_CALLBACK(&Impl::iceCandidateCb), s.get());
    g_signal_connect(s->webrtcbin.get(), "on-data-channel", G_CALLBACK(&Impl::dataChannelCb), s.get());
    g_signal_connect(s->webrtcbin.get(), "notify::ice-connection-state",
                     G_CALLBACK(&Impl::iceStateCb), s.get());
    {
        GstBusRef bus{ gst_element_get_bus(s->pipeline.get()) };
        gst_bus_set_sync_handler(bus.get(), &Impl::busSyncCb, s.get(), nullptr);
    }

    gst_element_set_state(s->pipeline.get(), GST_STATE_PLAYING);

    {
        std::lock_guard<std::mutex> lk(m_imgMutex);
        s->pusherRun = true;
    }
    s->pusher = std::thread(&Impl::pusherLoop, this, s.get());

    auto abortSession = [this, &s] {
        {
            std::lock_guard<std::mutex> lk(m_imgMutex);
            s->pusherRun = false;
        }
        m_frameCv.notify_all();
        if (s->pusher.joinable())
            s->pusher.join();
        if (s->pipeline)
            gst_element_set_state(s->pipeline.get(), GST_STATE_NULL);
        s->webrtcbin.reset();
        s->appsrc.reset();
        s->pipeline.reset();
    };

    GstSDPMessage *rawMsg = nullptr;
    if (gst_sdp_message_new_from_text(offerSdp.constData(), &rawMsg) != GST_SDP_OK) {
        *errorOut = QStringLiteral("failed to parse the SDP offer");
        abortSession();
        return {};
    }
    GstSdpMessageRef msg{ rawMsg };
    GstSdpDescriptionRef offer{
        gst_webrtc_session_description_new(GST_WEBRTC_SDP_TYPE_OFFER, msg.release()) };

    {
        GstPromiseRef promise{ gst_promise_new() };
        g_signal_emit_by_name(s->webrtcbin.get(), "set-remote-description",
                              offer.get(), promise.get());
        if (gst_promise_wait(promise.get()) != GST_PROMISE_RESULT_REPLIED) {
            *errorOut = QStringLiteral("set-remote-description failed");
            abortSession();
            return {};
        }
    }

    GstSdpDescriptionRef answer;
    {
        GstPromiseRef promise{ gst_promise_new() };
        g_signal_emit_by_name(s->webrtcbin.get(), "create-answer", nullptr, promise.get());
        gst_promise_wait(promise.get());
        GstWebRTCSessionDescription *rawAnswer = nullptr;
        if (const GstStructure *reply = gst_promise_get_reply(promise.get()))
            gst_structure_get(const_cast<GstStructure *>(reply), "answer",
                              GST_TYPE_WEBRTC_SESSION_DESCRIPTION, &rawAnswer, nullptr);
        answer.reset(rawAnswer);
    }
    if (!answer) {
        *errorOut = QStringLiteral("webrtcbin gave no answer");
        abortSession();
        return {};
    }

    GCharRef answerText{ gst_sdp_message_as_text(answer->sdp) };
    const QByteArray answerSdp{ answerText.get() };

    {
        GstPromiseRef promise{ gst_promise_new() };
        g_signal_emit_by_name(s->webrtcbin.get(), "set-local-description",
                              answer.get(), promise.get());
        if (gst_promise_wait(promise.get()) != GST_PROMISE_RESULT_REPLIED
            || !answerSdp.contains("a=fingerprint") || !answerSdp.contains("m=video")) {
            *errorOut = QStringLiteral("set-local-description failed");
            abortSession();
            return {};
        }
    }

    *idOut = s->id;
    m_sessions.push_back(std::move(s));
    return answerSdp;
}

WebStreamer::Impl::PeerSession *WebStreamer::Impl::findSession(const QString &id)
{
    for (auto &s : m_sessions)
        if (s->id == id)
            return s.get();
    return nullptr;
}

void WebStreamer::Impl::removeSession(const QString &id)
{
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        if ((*it)->id != id)
            continue;
        PeerSession &s = **it;

        if (s.pipeline) {
            {
                GstPromiseRef promise{ gst_promise_new() };
                g_signal_emit_by_name(s.webrtcbin.get(), "close", promise.get());
                gst_promise_wait(promise.get());
            }
            gst_element_set_state(s.pipeline.get(), GST_STATE_NULL);
            GstBusRef bus{ gst_element_get_bus(s.pipeline.get()) };
            gst_bus_set_sync_handler(bus.get(), nullptr, nullptr, nullptr);
        }
        {
            std::lock_guard<std::mutex> lk(m_imgMutex);
            s.pusherRun = false;
        }
        m_frameCv.notify_all();
        if (s.pusher.joinable())
            s.pusher.join();

        m_sessions.erase(it);
        recomputeStatus();
        return;
    }
}

void WebStreamer::Impl::recomputeStatus()
{
    bool any = false;
    bool anyConnected = false;
    for (const auto &s : m_sessions) {
        any = true;
        anyConnected = anyConnected || s->peerConnected;
    }
    setPeerConnected(anyConnected);
    if (!any && m_state != "idle" && !m_state.startsWith("error"))
        setState(QStringLiteral("waiting"));
    else if (any)
        setState(QStringLiteral("streaming"));
}

void WebStreamer::Impl::forceKeyframe(PeerSession &s)
{
    GstElementRef enc{ s.pipeline ? gst_bin_get_by_name(GST_BIN(s.pipeline.get()), "enc")
                                   : nullptr };
    if (!enc)
        return;
    GstEventRef ev{ gst_video_event_new_upstream_force_key_unit(GST_CLOCK_TIME_NONE, TRUE, 0) };
    gst_element_send_event(enc.get(), ev.release());
}

void WebStreamer::Impl::iceCandidateCb(GstElement *, guint mline, gchar *candidate, gpointer user)
{
    auto *s = static_cast<PeerSession *>(user);
    std::lock_guard<std::mutex> lk(s->candMutex);
    s->localCandidates.push_back(Candidate{ (int)mline, QByteArray(candidate) });
}

void WebStreamer::Impl::dataChannelCb(GstElement *, GstWebRTCDataChannel *channel, gpointer user)
{
    auto *s = static_cast<PeerSession *>(user);
    g_object_ref(channel);
    g_signal_connect(channel, "on-open", G_CALLBACK(&Impl::dcOpenCb), user);
    g_signal_connect(channel, "on-message-string", G_CALLBACK(&Impl::dcMessageCb), user);
    g_signal_connect(channel, "on-close", G_CALLBACK(&Impl::dcClosedCb), user);
    QMetaObject::invokeMethod(s->self->m_facade,
                              [impl = s->self, s, channel] {
                                  s->channel = channel;
                                  if (impl->m_imeActive)
                                      impl->sendImeState(s);
                              },
                              Qt::QueuedConnection);
}

void WebStreamer::Impl::dcOpenCb(GstWebRTCDataChannel *, gpointer user)
{
    static_cast<PeerSession *>(user)->channelOpen.store(true);
}

void WebStreamer::Impl::dcMessageCb(GstWebRTCDataChannel *, gchar *data, gpointer user)
{
    auto *s = static_cast<PeerSession *>(user);
    const QByteArray msg(data);
    QMetaObject::invokeMethod(s->self->m_facade,
                              [impl = s->self, msg] { impl->handleInputMessage(msg); },
                              Qt::QueuedConnection);
}

void WebStreamer::Impl::dcClosedCb(GstWebRTCDataChannel *, gpointer user)
{
    auto *s = static_cast<PeerSession *>(user);
    const QString id = s->id;
    QMetaObject::invokeMethod(s->self->m_facade,
                              [impl = s->self, id] { impl->removeSession(id); },
                              Qt::QueuedConnection);
}

void WebStreamer::Impl::iceStateCb(GObject *obj, GParamSpec *, gpointer user)
{
    gint state = 0;
    g_object_get(obj, "ice-connection-state", &state, nullptr);
    auto *s = static_cast<PeerSession *>(user);
    QMetaObject::invokeMethod(s->self->m_facade,
                              [impl = s->self, id = s->id, state] {
                                  if (PeerSession *sess = impl->findSession(id))
                                      impl->onIceStateChanged(sess, state);
                              },
                              Qt::QueuedConnection);
}

void WebStreamer::Impl::onIceStateChanged(PeerSession *s, gint state)
{
    switch ((GstWebRTCICEConnectionState)state) {
    case GST_WEBRTC_ICE_CONNECTION_STATE_CONNECTED:
    case GST_WEBRTC_ICE_CONNECTION_STATE_COMPLETED:
        if (!s->peerConnected) {
            s->peerConnected = true;
            recomputeStatus();
        }
        forceKeyframe(*s);
        break;
    case GST_WEBRTC_ICE_CONNECTION_STATE_FAILED:
    case GST_WEBRTC_ICE_CONNECTION_STATE_CLOSED:
        removeSession(s->id);
        break;
    default:
        break;
    }
}

GstBusSyncReply WebStreamer::Impl::busSyncCb(GstBus *, GstMessage *msg, gpointer user)
{
    auto *s = static_cast<PeerSession *>(user);
    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
        GErrorRef err;
        GCharRef debug;
        {
            GError *rawErr = nullptr;
            gchar *rawDebug = nullptr;
            gst_message_parse_error(msg, &rawErr, &rawDebug);
            err.reset(rawErr);
            debug.reset(rawDebug);
        }
        const QString text = QStringLiteral("error: %1 (%2)")
                                 .arg(QString::fromUtf8(err ? err->message : "?"),
                                      QString::fromUtf8(debug ? debug.get() : "-"));
        qWarning().noquote() << "webstream GST" << text;
        QMetaObject::invokeMethod(s->self->m_facade,
                                  [impl = s->self, id = s->id, text] {
                                      impl->setState(text);
                                      impl->removeSession(id);
                                  },
                                  Qt::QueuedConnection);
        break;
    }
    case GST_MESSAGE_WARNING: {
        GErrorRef err;
        GCharRef debug;
        {
            GError *rawErr = nullptr;
            gchar *rawDebug = nullptr;
            gst_message_parse_warning(msg, &rawErr, &rawDebug);
            err.reset(rawErr);
            debug.reset(rawDebug);
        }
        qWarning().noquote() << "webstream GST warning:"
                             << (err ? err->message : "?")
                             << (debug ? debug.get() : "-");
        break;
    }
    default:
        break;
    }
    return GST_BUS_DROP;
}

void WebStreamer::Impl::captureTick()
{
    if (m_sessions.empty() || !m_window)
        return;

    // QQuickWindow::grabWindow() is a synchronous GPU/DWM readback: on
    // Windows it stalls the GUI thread for up to ~1s per call on some driver
    // stacks, which freezes the UI and throttles the stream to ~1fps.
    // QQuickItem::grabToImage() on the window's content item renders to an
    // FBO on the render thread and delivers the frame through ready(),
    // keeping the GUI thread responsive. Ticks are skipped while a grab is
    // in flight - the pipeline only ever needs the latest frame. The
    // connection context is `this`, so a grab completing after shutdown()
    // (or after Impl destruction) never touches freed state.
    if (m_capturePending.exchange(true))
        return;

    QSharedPointer<QQuickItemGrabResult> result =
            m_window->contentItem()->grabToImage(QSize());
    if (!result) {
        m_capturePending.store(false);
        return;
    }

    QObject::connect(result.data(), &QQuickItemGrabResult::ready, this,
                     [this, result]() {
        m_capturePending.store(false);
        QImage img = result->image();
        if (img.isNull())
            return;

        m_streamW = img.width();
        m_streamH = img.height();

        img = img.convertToFormat(QImage::Format_ARGB32);

        {
            std::lock_guard<std::mutex> lk(m_imgMutex);
            m_latestFrame = std::move(img);
            ++m_frameId;
        }
        m_capturedFrames.fetch_add(1, std::memory_order_relaxed);
        m_frameCv.notify_all();
    });
}

void WebStreamer::Impl::pusherLoop(PeerSession *s)
{
    for (;;) {
        QImage frame;
        {
            std::unique_lock<std::mutex> lk(m_imgMutex);
            m_frameCv.wait(lk, [&] {
                return !s->pusherRun
                       || (m_frameId != s->lastFrameId && !m_latestFrame.isNull());
            });
            if (!s->pusherRun)
                return;
            frame = m_latestFrame;
            s->lastFrameId = m_frameId;
        }

        const gsize size = (gsize)frame.sizeInBytes();

        if (frame.size() != s->capsSize) {
            GstCapsRef caps{ gst_caps_new_simple("video/x-raw",
                                                "format", G_TYPE_STRING, "BGRA",
                                                "width", G_TYPE_INT, frame.width(),
                                                "height", G_TYPE_INT, frame.height(),
                                                "framerate", GST_TYPE_FRACTION, 25, 1,
                                                nullptr) };
            gst_app_src_set_caps(GST_APP_SRC(s->appsrc.get()), caps.get());
            forceKeyframe(*s);
            s->capsSize = frame.size();
        }

        GstBufferRef buffer{ gst_buffer_new_and_alloc(size) };
        gst_buffer_fill(buffer.get(), 0, frame.constBits(), size);
        gst_app_src_push_buffer(GST_APP_SRC(s->appsrc.get()), buffer.release());
    }
}

void WebStreamer::Impl::statsTick()
{
    setFps(m_sessions.empty() ? 0 : m_capturedFrames.exchange(0));
}

namespace {

Qt::KeyboardModifiers keyMods(int mask)
{
    Qt::KeyboardModifiers m;
    if (mask & 1)
        m |= Qt::ShiftModifier;
    if (mask & 2)
        m |= Qt::ControlModifier;
    if (mask & 4)
        m |= Qt::AltModifier;
    return m;
}

Qt::MouseButtons mouseButtons(int mask)
{
    Qt::MouseButtons m;
    if (mask & 1)
        m |= Qt::LeftButton;
    if (mask & 2)
        m |= Qt::RightButton;
    if (mask & 4)
        m |= Qt::MiddleButton;
    return m;
}

Qt::Key specialKey(const QString &name)
{
    static const QHash<QString, Qt::Key> table = {
        { QStringLiteral("Backspace"), Qt::Key_Backspace },
        { QStringLiteral("Tab"), Qt::Key_Tab },
        { QStringLiteral("Enter"), Qt::Key_Return },
        { QStringLiteral("Escape"), Qt::Key_Escape },
        { QStringLiteral("ArrowLeft"), Qt::Key_Left },
        { QStringLiteral("ArrowRight"), Qt::Key_Right },
        { QStringLiteral("ArrowUp"), Qt::Key_Up },
        { QStringLiteral("ArrowDown"), Qt::Key_Down },
        { QStringLiteral("Home"), Qt::Key_Home },
        { QStringLiteral("End"), Qt::Key_End },
        { QStringLiteral("PageUp"), Qt::Key_PageUp },
        { QStringLiteral("PageDown"), Qt::Key_PageDown },
        { QStringLiteral("Delete"), Qt::Key_Delete },
    };
    return table.value(name, Qt::Key(0));
}
}

void WebStreamer::Impl::sendToSession(PeerSession *s, const QByteArray &json)
{
    if (s->channel && s->channelOpen.load())
        gst_webrtc_data_channel_send_string(s->channel, json.constData());
}

void WebStreamer::Impl::sendToViewers(const QByteArray &json)
{
    for (auto &s : m_sessions)
        sendToSession(s.get(), json);
}

void WebStreamer::Impl::sendImeState(PeerSession *only)
{
    const QByteArray json = QJsonDocument(
        QJsonObject{ { "t", QStringLiteral("ime") }, { "on", m_imeActive } })
        .toJson(QJsonDocument::Compact);
    if (only)
        sendToSession(only, json);
    else
        sendToViewers(json);
}

void WebStreamer::Impl::handleInputMessage(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString type = o.value("t").toString();
    if (!m_window || (type != "m" && type != "w" && type != "k"))
        return;

    const QPointF local(o.value("x").toDouble() * m_window->width(),
                        o.value("y").toDouble() * m_window->height());
    const QPointF global = m_window->mapToGlobal(local.toPoint());
    const int modsMask = o.value("m").toInt();

    if (type == "m") {
        const QString e = o.value("e").toString();
        const int b = o.value("b").toInt();
        const bool isMove = (e == "move");
        const Qt::MouseButton button = (isMove || b < 0) ? Qt::NoButton
                                       : (b == 1)        ? Qt::MiddleButton
                                       : (b == 2)        ? Qt::RightButton
                                                         : Qt::LeftButton;
        const Qt::MouseButtons buttons = mouseButtons(o.value("btns").toInt());
#if WEBSTREAM_QPA
        const QEvent::Type et = isMove ? QEvent::MouseMove
                              : e == "up" ? QEvent::MouseButtonRelease
                                          : QEvent::MouseButtonPress;
        const quint64 ts = quint64(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        QWindowSystemInterface::handleMouseEvent(m_window, ts, local, global, buttons,
                                                 button, et, keyMods(modsMask));
#else
        const QEvent::Type et = e == "down" ? QEvent::MouseButtonPress
                              : e == "up"   ? QEvent::MouseButtonRelease
                              : e == "dbl"  ? QEvent::MouseButtonDblClick
                                            : QEvent::MouseMove;
        if (et == QEvent::MouseButtonDblClick) {
            QMouseEvent press(QEvent::MouseButtonPress, local, local, global, button,
                              buttons | button, keyMods(modsMask));
            QCoreApplication::sendEvent(m_window, &press);
        }
        QMouseEvent ev(et, local, local, global, button, buttons, keyMods(modsMask));
        QCoreApplication::sendEvent(m_window, &ev);
#endif
    } else if (type == "w") {
        const QPoint angle(o.value("dx").toInt(), o.value("dy").toInt());
        QWheelEvent ev(local, global, QPoint(0, 0), angle,
                       mouseButtons(o.value("btns").toInt()), keyMods(modsMask),
                       Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(m_window, &ev);
    } else {
        const QString e = o.value("e").toString();
        const QString keyName = o.value("k").toString();
        int key = 0;
        QString text;
        if (const Qt::Key sk = specialKey(keyName)) {
            key = (int)sk;
            if (keyName == QStringLiteral("Enter"))
                text = QStringLiteral("\r");
        } else if (keyName.size() == 1) {
            key = keyName.at(0).toUpper().unicode();
            text = keyName;
        } else {
            return;
        }
        QKeyEvent ev(e == "down" ? QEvent::KeyPress : QEvent::KeyRelease,
                     key, keyMods(modsMask), text, o.value("r").toBool(), 1);
        QCoreApplication::sendEvent(m_window, &ev);
    }
}

WebStreamer::WebStreamer(QObject *parent)
    : QObject(parent)
{
    static_assert(sizeof(Impl) <= kImplSize, "bump WebStreamer::kImplSize");
    static_assert(alignof(Impl) <= kImplAlign, "bump WebStreamer::kImplAlign");
    new (static_cast<void *>(m_impl)) Impl(this);
}

WebStreamer::~WebStreamer()
{
    d()->shutdown();
    d()->~Impl();
}

WebStreamer::Impl *WebStreamer::d() noexcept
{
    return std::launder(reinterpret_cast<Impl *>(m_impl));
}

const WebStreamer::Impl *WebStreamer::d() const noexcept
{
    return std::launder(reinterpret_cast<const Impl *>(m_impl));
}

void WebStreamer::attach(QQuickWindow *window) { d()->attach(window); }
bool WebStreamer::start(quint16 port)
{
    const bool ok = d()->start(port);
    emit streamingEnabledChanged();
    return ok;
}
void WebStreamer::shutdown()
{
    d()->shutdown();
    emit streamingEnabledChanged();
}
void WebStreamer::setTlsFiles(const QString &certificatePath, const QString &keyPath)
{
    d()->setTlsFiles(certificatePath, keyPath);
}

QString WebStreamer::state() const { return d()->state(); }
int WebStreamer::fps() const { return d()->fps(); }
QString WebStreamer::url() const { return d()->url(); }
bool WebStreamer::peerConnected() const { return d()->peerConnected(); }
bool WebStreamer::streamingEnabled() const { return d()->enabled(); }

void WebStreamer::setStreamingEnabled(bool on)
{
    d()->setEnabled(on);
    emit streamingEnabledChanged();
}
