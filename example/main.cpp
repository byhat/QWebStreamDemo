#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>

#include "AppCore.h"
#include "WebStreamer.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("QWebStream example"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    quint16 port = 8080;
    QString certPath = QStringLiteral(":/webstream-example/certs/cert.pem");
    QString keyPath = QStringLiteral(":/webstream-example/certs/key.pem");
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--tls") && i + 2 < argc) {
            certPath = QString::fromLocal8Bit(argv[i + 1]);
            keyPath = QString::fromLocal8Bit(argv[i + 2]);
            i += 2;
        } else {
            const quint16 p = arg.toUShort();
            if (p)
                port = p;
        }
    }

    QQmlApplicationEngine engine;

    AppCore core;
    WebStreamer streamer;
    core.setStreamer(&streamer);
    core.setTlsPaths(certPath, keyPath);
    qmlRegisterSingletonInstance("Demo", 1, 0, "AppCore", &core);
    qmlRegisterSingletonInstance("Demo", 1, 0, "Streamer", &streamer);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("WebStreamExample"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        streamer.attach(window);
        core.applyConfig(port, false);
    }

    return app.exec();
}
