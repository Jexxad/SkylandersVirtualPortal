// Licensed under GPLv2 or any later version (part of Azahar)
// Refer to the license.txt file included.

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

#include "citra_qt/virtport_server.h"
#include "common/file_util.h"
#include "core/hle/service/ir/skylanders_portal.h"

namespace {
constexpr quint16 kVirtPortPort = 5678;
constexpr int kSlotCount = 1; // the 3DS portal holds one figure
constexpr int kFigureSize = 0x400;

QByteArray HttpResponse(const QByteArray& body, const QByteArray& content_type = "text/plain",
                        const QByteArray& status = "200 OK") {
    QByteArray response;
    response += "HTTP/1.1 " + status + "\r\n";
    response += "Content-Type: " + content_type + "\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Connection: close\r\n";
    response += "Access-Control-Allow-Origin: *\r\n";
    response += "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
    response += "Access-Control-Allow-Headers: Content-Type, X-Device-Id\r\n\r\n";
    response += body;
    return response;
}

bool ReadRequest(QTcpSocket* socket, QByteArray& request) {
    request += socket->readAll(); // readyRead already fired: the start of the request is waiting
    while (!request.contains("\r\n\r\n")) {
        if (!socket->waitForReadyRead(1500))
            return false;
        request += socket->readAll();
    }

    const qsizetype header_end = request.indexOf("\r\n\r\n");
    int content_length = 0;
    for (const QByteArray& header : request.left(header_end).split('\n')) {
        const qsizetype separator = header.indexOf(':');
        if (separator < 0 ||
            header.left(separator).trimmed().compare("Content-Length", Qt::CaseInsensitive) != 0)
            continue;

        bool valid_length = false;
        content_length = header.mid(separator + 1).trimmed().toInt(&valid_length);
        if (!valid_length || content_length < 0 || content_length > kFigureSize)
            return false;
        break;
    }

    const qsizetype request_size = header_end + 4 + content_length;
    while (request.size() < request_size) {
        if (!socket->waitForReadyRead(1500))
            return false;
        request += socket->readAll();
    }
    return true;
}

Service::IR::SkylandersPortalFigure& Figure() {
    return Service::IR::SkylandersPortalFigure::Instance();
}
} // namespace

class VirtPortTcpServer final : public QTcpServer {
public:
    VirtPortTcpServer() {
        connect(this, &QTcpServer::newConnection, this, &VirtPortTcpServer::Accept);
    }

private:
    // A phone that stops sending heartbeats for 10 seconds loses its figure, like the Cemu bridge.
    void ExpireClaim() {
        if (owner.isEmpty() ||
            QDateTime::currentSecsSinceEpoch() - heartbeats.value(owner) <= 10)
            return;
        if (OurFigureIsOn())
            Figure().Remove();
        heartbeats.remove(owner);
        owner.clear();
    }

    bool CanUseSlot(const QString& device_id) const {
        return owner.isEmpty() || owner == device_id || device_id.isEmpty();
    }

    void Claim(const QString& device_id) {
        if (device_id.isEmpty())
            return;
        owner = device_id;
        heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
    }

    static QString DumpPath() {
        const QString dir =
            QDir(QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::UserDir)))
                .filePath(QStringLiteral("Skylanders/VirtPort"));
        QDir().mkpath(dir);
        return QDir(dir).filePath(QStringLiteral("Slot0.dump"));
    }

    static bool OurFigureIsOn() {
        return Figure().Present() && Figure().Path() == DumpPath().toStdString();
    }

    void Accept() {
        while (QTcpSocket* socket = nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { Handle(socket); },
                Qt::SingleShotConnection);
            connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
        }
    }

    void Handle(QTcpSocket* socket) {
        QByteArray request;
        if (!ReadRequest(socket, request)) {
            socket->disconnectFromHost();
            return;
        }

        const QList<QByteArray> lines = request.split('\n');
        const QByteArray first = lines.isEmpty() ? QByteArray() : lines.first().trimmed();
        const QList<QByteArray> parts = first.split(' ');
        const QByteArray method = parts.value(0);
        const QByteArray target = parts.value(1);
        const QUrl url(QString::fromLatin1(QByteArray("http://virtport").append(target)));
        const QUrlQuery query(url);
        const QString path = url.path();
        const QString cmd = query.queryItemValue(QStringLiteral("cmd")).toUpper();
        const QString device_id = query.queryItemValue(QStringLiteral("deviceId"));
        bool valid_slot = false;
        const int slot = query.queryItemValue(QStringLiteral("slot")).toInt(&valid_slot);
        valid_slot = valid_slot && slot >= 0 && slot < kSlotCount;
        ExpireClaim();

        if (method == "OPTIONS") {
            socket->write(HttpResponse(""));
        } else if (path == QLatin1String("/ping")) {
            socket->write(HttpResponse("PONG"));
        } else if (path == QLatin1String("/info")) {
            socket->write(HttpResponse(
                "{\"emulator\":\"Azahar\",\"portal\":\"skylanders-3ds\",\"slotCount\":1}",
                "application/json"));
        } else if (path == QLatin1String("/heartbeat")) {
            if (!device_id.isEmpty())
                heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
            socket->write(HttpResponse("OK"));
        } else if (path == QLatin1String("/slots")) {
            socket->write(HttpResponse("{\"slots\":[{\"slot\":0,\"owner\":\"" + owner.toUtf8() +
                                           "\"}]}",
                                       "application/json"));
        } else if (path == QLatin1String("/claim") && method == "GET") {
            if (!valid_slot || device_id.isEmpty())
                socket->write(HttpResponse("Invalid parameters", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(device_id))
                socket->write(
                    HttpResponse("Slot occupied by another device", "text/plain", "409 Conflict"));
            else {
                Claim(device_id);
                socket->write(HttpResponse("CLAIMED"));
            }
        } else if (path == QLatin1String("/download")) {
            if (!valid_slot) {
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            } else if (OurFigureIsOn()) {
                // Azahar keeps what the game writes in memory, so that is the up-to-date figure.
                const auto data = Figure().Data();
                socket->write(HttpResponse(
                    QByteArray(reinterpret_cast<const char*>(data.data()), kFigureSize),
                    "application/octet-stream"));
            } else {
                QFile file(DumpPath());
                if (file.open(QIODevice::ReadOnly))
                    socket->write(HttpResponse(file.readAll(), "application/octet-stream"));
                else
                    socket->write(HttpResponse("File not found", "text/plain", "404 Not Found"));
            }
        } else if (path == QLatin1String("/upload") && method == "POST") {
            const qsizetype header_pos = request.indexOf("\r\n\r\n");
            const QByteArray body = request.mid(header_pos + 4);
            if (!valid_slot || header_pos < 0)
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(device_id))
                socket->write(
                    HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
            else if (body.size() != kFigureSize)
                socket->write(
                    HttpResponse("Invalid Skylander file", "text/plain", "400 Bad Request"));
            else {
                QFile file(DumpPath());
                if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                    file.write(body) == kFigureSize) {
                    file.close();
                    Claim(device_id);
                    socket->write(HttpResponse("OK"));
                } else {
                    socket->write(HttpResponse("Failed to write file", "text/plain",
                                               "500 Internal Server Error"));
                }
            }
        } else if (path == QLatin1String("/") && cmd == QLatin1String("SUMMON")) {
            if (!valid_slot)
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(device_id))
                socket->write(
                    HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
            else if (!Figure().Place(DumpPath().toStdString()))
                socket->write(HttpResponse("File not found", "text/plain", "404 Not Found"));
            else {
                Claim(device_id);
                socket->write(HttpResponse("SUMMON OK"));
            }
        } else if (path == QLatin1String("/") && cmd == QLatin1String("CLEAR")) {
            if (!valid_slot)
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(device_id))
                socket->write(
                    HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
            else {
                if (OurFigureIsOn())
                    Figure().Remove();
                owner.clear();
                socket->write(HttpResponse("CLEAR OK"));
            }
        } else {
            socket->write(
                HttpResponse("Method Not Allowed", "text/plain", "405 Method Not Allowed"));
        }

        socket->disconnectFromHost();
    }

    QString owner;
    QHash<QString, qint64> heartbeats;
};

VirtPortServer::VirtPortServer(QObject* parent) : QObject(parent) {}

VirtPortServer::~VirtPortServer() {
    Stop();
}

void VirtPortServer::Start() {
    if (server)
        return;
    server = new VirtPortTcpServer();
    if (!server->listen(QHostAddress::Any, kVirtPortPort)) {
        qWarning() << "VirtPort server could not listen on port" << kVirtPortPort
                   << server->errorString();
        delete server;
        server = nullptr;
    }
}

void VirtPortServer::Stop() {
    if (!server)
        return;
    server->close();
    delete server;
    server = nullptr;
}
