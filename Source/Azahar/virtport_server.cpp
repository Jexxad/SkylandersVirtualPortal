// Licensed under GPLv2 or any later version (part of Azahar)
// Refer to the license.txt file included.

#include <array>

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
// Two, so a Swap Force figure fits: its top and its bottom each take a slot
constexpr int kSlotCount = static_cast<int>(Service::IR::SkylandersPortalFigure::kSlots);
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

Service::IR::SkylandersPortalFigure& Figure(int slot) {
    return Service::IR::SkylandersPortalFigure::Instance(static_cast<std::size_t>(slot));
}
} // namespace

class VirtPortTcpServer final : public QTcpServer {
public:
    VirtPortTcpServer() {
        connect(this, &QTcpServer::newConnection, this, &VirtPortTcpServer::Accept);
    }

private:
    // A phone that stops sending heartbeats for 10 seconds loses its figures, like the Cemu bridge.
    void ExpireClaims() {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (int slot = 0; slot < kSlotCount; ++slot) {
            if (owners[slot].isEmpty() || now - heartbeats.value(owners[slot]) <= 10)
                continue;
            if (OurFigureIsOn(slot))
                Figure(slot).Remove();
            owners[slot].clear();
        }
    }

    bool CanUseSlot(int slot, const QString& device_id) const {
        return owners[slot].isEmpty() || owners[slot] == device_id || device_id.isEmpty();
    }

    void Claim(int slot, const QString& device_id) {
        if (device_id.isEmpty())
            return;
        owners[slot] = device_id;
        heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
    }

    static QString DumpPath(int slot) {
        const QString dir =
            QDir(QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::UserDir)))
                .filePath(QStringLiteral("Skylanders/VirtPort"));
        QDir().mkpath(dir);
        return QDir(dir).filePath(QStringLiteral("Slot%1.dump").arg(slot));
    }

    static bool OurFigureIsOn(int slot) {
        return Figure(slot).Present() && Figure(slot).Path() == DumpPath(slot).toStdString();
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
        ExpireClaims();

        if (method == "OPTIONS") {
            socket->write(HttpResponse(""));
        } else if (path == QLatin1String("/ping")) {
            socket->write(HttpResponse("PONG"));
        } else if (path == QLatin1String("/info")) {
            socket->write(HttpResponse(
                "{\"emulator\":\"Azahar\",\"portal\":\"skylanders-3ds\",\"slotCount\":" +
                    QByteArray::number(kSlotCount) + "}",
                "application/json"));
        } else if (path == QLatin1String("/heartbeat")) {
            if (!device_id.isEmpty())
                heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
            socket->write(HttpResponse("OK"));
        } else if (path == QLatin1String("/slots")) {
            QByteArray body = "{\"slots\":[";
            for (int i = 0; i < kSlotCount; ++i) {
                if (i > 0)
                    body += ",";
                body += "{\"slot\":" + QByteArray::number(i) + ",\"owner\":\"" + owners[i].toUtf8() +
                        "\"}";
            }
            body += "]}";
            socket->write(HttpResponse(body, "application/json"));
        } else if (path == QLatin1String("/claim") && method == "GET") {
            if (!valid_slot || device_id.isEmpty())
                socket->write(HttpResponse("Invalid parameters", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(slot, device_id))
                socket->write(
                    HttpResponse("Slot occupied by another device", "text/plain", "409 Conflict"));
            else {
                Claim(slot, device_id);
                socket->write(HttpResponse("CLAIMED"));
            }
        } else if (path == QLatin1String("/download")) {
            if (!valid_slot) {
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            } else if (OurFigureIsOn(slot)) {
                // Azahar keeps what the game writes in memory, so that is the up-to-date figure.
                const auto data = Figure(slot).Data();
                socket->write(HttpResponse(
                    QByteArray(reinterpret_cast<const char*>(data.data()), kFigureSize),
                    "application/octet-stream"));
            } else {
                QFile file(DumpPath(slot));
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
            else if (!CanUseSlot(slot, device_id))
                socket->write(
                    HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
            else if (body.size() != kFigureSize)
                socket->write(
                    HttpResponse("Invalid Skylander file", "text/plain", "400 Bad Request"));
            else {
                QFile file(DumpPath(slot));
                if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                    file.write(body) == kFigureSize) {
                    file.close();
                    Claim(slot, device_id);
                    socket->write(HttpResponse("OK"));
                } else {
                    socket->write(HttpResponse("Failed to write file", "text/plain",
                                               "500 Internal Server Error"));
                }
            }
        } else if (path == QLatin1String("/") && cmd == QLatin1String("SUMMON")) {
            if (!valid_slot)
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(slot, device_id))
                socket->write(
                    HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
            else if (!Figure(slot).Place(DumpPath(slot).toStdString()))
                socket->write(HttpResponse("File not found", "text/plain", "404 Not Found"));
            else {
                Claim(slot, device_id);
                socket->write(HttpResponse("SUMMON OK"));
            }
        } else if (path == QLatin1String("/") && cmd == QLatin1String("CLEAR")) {
            if (!valid_slot)
                socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
            else if (!CanUseSlot(slot, device_id))
                socket->write(
                    HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
            else {
                if (OurFigureIsOn(slot))
                    Figure(slot).Remove();
                owners[slot].clear();
                socket->write(HttpResponse("CLEAR OK"));
            }
        } else {
            socket->write(
                HttpResponse("Method Not Allowed", "text/plain", "405 Method Not Allowed"));
        }

        socket->disconnectFromHost();
    }

    std::array<QString, kSlotCount> owners;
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
