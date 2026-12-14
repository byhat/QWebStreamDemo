#include "WebStreamer.h"

#include <new>

class WebStreamer::Impl
{
public:
    explicit Impl(WebStreamer *facade)
        : m_facade(facade)
    {
    }

    void attach(QQuickWindow *) {}
    bool start(quint16) { return false; }
    void shutdown() {}
    void setTlsFiles(const QString &, const QString &) {}

    void setEnabled(bool) {}
    bool enabled() const { return false; }

    QString state() const { return QStringLiteral("unavailable"); }
    int fps() const { return 0; }
    QString url() const { return QString(); }
    bool peerConnected() const { return false; }

private:
    WebStreamer *m_facade;
};

WebStreamer::WebStreamer(QObject *parent)
    : QObject(parent)
{
    static_assert(sizeof(Impl) <= kImplSize, "bump WebStreamer::kImplSize");
    static_assert(alignof(Impl) <= kImplAlign, "bump WebStreamer::kImplAlign");
    new (static_cast<void *>(m_impl)) Impl(this);
}

WebStreamer::~WebStreamer()
{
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
bool WebStreamer::start(quint16 port) { return d()->start(port); }
void WebStreamer::shutdown() { d()->shutdown(); }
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
