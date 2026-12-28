// Qt front end for jbl. Bluetooth is handled by the `jbl` background process.
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QStyleHints>
#include <QTcpSocket>
#include <QTimer>
#include <QVariantMap>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status MEMBER m_status NOTIFY changed)
    Q_PROPERTY(QString mode MEMBER m_mode NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER m_busy NOTIFY changed)
public:
    // Disconnect on quit only if this window started the connection.
    void shutdown() {
        if (m_startedHere) QProcess::startDetached("jbl", {"disconnect"});
    }

    Q_INVOKABLE void press(const QString &command) {
        if (m_busy) return;
        m_busy = true;
        show("Switching…");
        send(command, true);
    }
signals:
    void changed();
private:
    void show(const QString &status) { m_status = status; emit changed(); }
    void finish(const QString &status) { m_busy = false; show(status); }

    void send(const QString &command, bool mayConnect) {
        auto *socket = new QTcpSocket(this);
        auto done = [this, socket, command, mayConnect] {
            if (socket->property("done").toBool()) return;
            socket->setProperty("done", true);
            const QString reply = QString::fromUtf8(socket->readAll()).trimmed();
            socket->abort();
            socket->deleteLater();
            if (!reply.isEmpty()) parse(reply);
            else if (mayConnect) start(command);
            else finish("No reply from jbl. Press refresh to retry.");
        };
        connect(socket, &QTcpSocket::connected, socket,
                [socket, command] { socket->write((command + "\n").toUtf8()); });
        connect(socket, &QTcpSocket::disconnected, this, done);
        connect(socket, &QTcpSocket::errorOccurred, this, done);
        QTimer::singleShot(8000, socket, done);
        socket->connectToHost("127.0.0.1", 52555);
    }

    // Not running yet: `jbl connect` searches and starts the background process.
    void start(const QString &command) {
        m_mode.clear();
        show("Searching…");
        m_startedHere = true;  // nothing answered, so the connection is ours
        auto *process = new QProcess(this);
        connect(process, &QProcess::finished, this, [this, process, command](int code) {
            process->deleteLater();
            if (code == 0) send(command, false);
            else { m_startedHere = false; finish("Not found. Open the case and retry."); }
        });
        connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            process->deleteLater();
            finish("The jbl command is not installed.");
        });
        process->start("jbl", {"connect"});
    }

    void parse(const QString &reply) {
        const QString prefix = "Connected. Mode: ";
        if (!reply.startsWith(prefix)) return finish(reply);
        QString name = reply.mid(prefix.size());
        if (name == "Noise cancelling") { m_mode = "anc"; name = "ANC"; }
        else if (name == "Ambient Aware") { m_mode = "ambient"; name = "Ambient"; }
        else if (name == "TalkThru") m_mode = "talkthru";
        else if (name == "Off") m_mode = "off";
        else m_mode.clear();
        finish(name);
    }

    QString m_status = "Ready", m_mode;
    bool m_busy = false, m_startedHere = false;
};

static QString icon(const char *body) {
    const QString svg = QString(R"(<svg xmlns="http://www.w3.org/2000/svg" width="600" height="600" )"
        R"(viewBox="0 0 24 24" fill="none" stroke="#e8eaf0" stroke-width="1.8" stroke-linecap="round" )"
        R"(stroke-linejoin="round">%1</svg>)").arg(body);
    return "data:image/svg+xml;base64," + svg.toUtf8().toBase64();
}

int main(int argc, char *argv[]) {
    QQuickStyle::setStyle("Basic");
    QGuiApplication app(argc, argv);
    app.setDesktopFileName("jbl-gui");
    app.setWindowIcon(QIcon(":/ui/icon.png"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);  // dark title bar where supported
#endif
    Backend backend;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &backend, [&backend] { backend.shutdown(); });
    QQmlApplicationEngine engine;
    auto *context = engine.rootContext();
    context->setContextProperty("backend", &backend);
    context->setContextProperty("names", QVariantMap{
        {"anc", "ANC"}, {"ambient", "Ambient"}, {"talkthru", "TalkThru"}, {"off", "Off"}});
    context->setContextProperty("icons", QVariantMap{
        {"anc", icon(R"X(<path d="M2 12h3l2-6 3 12 2-6h10"/><path d="M15 8l6 8M21 8l-6 8"/>)X")},
        {"ambient", icon(R"X(<circle cx="12" cy="12" r="2.5"/><path d="M7.5 7.5a6.4 6.4 0 000 9M16.5 7.5a6.4 6.4 0 010 9M4.5 4.5a10.6 10.6 0 000 15M19.5 4.5a10.6 10.6 0 010 15"/>)X")},
        {"talkthru", icon(R"X(<path d="M4 5h16v11H10l-5 4v-4H4z"/><path d="M8 10.5h.01M12 10.5h.01M16 10.5h.01"/>)X")},
        {"off", icon(R"X(<path d="M12 3v9"/><path d="M7 6a8 8 0 1010 0"/>)X")},
        {"full", icon(R"X(<path d="M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5"/>)X")},
        {"refresh", icon(R"X(<path d="M20 11a8 8 0 10-2 6"/><path d="M20 4v7h-7"/>)X")}});
    context->setContextProperty("picture", "qrc:/ui/earbuds.png");
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    backend.press("status");
    return app.exec();
}

#include "main.moc"
