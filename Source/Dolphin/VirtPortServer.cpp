#include "VirtPortServer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

#include "Core/IOS/USB/Emulated/Skylanders/Skylander.h"
#include "Core/IOS/USB/Emulated/Skylanders/SkylanderFigure.h"
#include "Core/System.h"
#include "Common/FileUtil.h"

namespace
{
constexpr quint16 kVirtPortPort = 5678;

QByteArray HttpResponse(const QByteArray& body, const QByteArray& content_type = "text/plain",
                        const QByteArray& status = "200 OK")
{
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

bool ReadRequest(QTcpSocket* socket, QByteArray& request)
{
  if (!socket->waitForReadyRead(1500))
    return false;

  request = socket->readAll();
  while (!request.contains("\r\n\r\n"))
  {
    if (!socket->waitForReadyRead(1500))
      return false;
    request += socket->readAll();
  }
  return true;
}
}  // namespace

class VirtPortTcpServer final : public QTcpServer
{
public:
  VirtPortTcpServer()
  {
    connect(this, &QTcpServer::newConnection, this, &VirtPortTcpServer::Accept);
  }

private:
  QString DumpPath(int slot) const
  {
    const QString dir =
        QString::fromStdString(File::GetUserPath(D_USER_IDX)) + QStringLiteral("/Skylanders/VirtPort");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/Slot%1.dump").arg(slot);
  }

  void Accept()
  {
    while (QTcpSocket* socket = nextPendingConnection())
    {
      connect(socket, &QTcpSocket::readyRead, this, [this, socket] { Handle(socket); });
      connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
    }
  }

  void Handle(QTcpSocket* socket)
  {
    QByteArray request;
    if (!ReadRequest(socket, request))
    {
      socket->disconnectFromHost();
      return;
    }

    const QList<QByteArray> lines = request.split('\n');
    const QByteArray first = lines.isEmpty() ? QByteArray() : lines.first().trimmed();
    const QList<QByteArray> parts = first.split(' ');
    const QByteArray method = parts.value(0);
    const QByteArray target = parts.value(1);
    const QUrl url(QString::fromLatin1("http://virtport" + target));
    const QUrlQuery query(url);

    if (method == "OPTIONS")
    {
      socket->write(HttpResponse(""));
    }
    else if (url.path() == "/ping")
    {
      socket->write(HttpResponse("PONG"));
    }
    else if (url.path() == "/info")
    {
      socket->write(HttpResponse("{\"emulator\":\"Dolphin\",\"portal\":\"skylanders-wii\",\"slotCount\":8}",
                                 "application/json"));
    }
    else if (url.path() == "/heartbeat")
    {
      socket->write(HttpResponse("OK"));
    }
    else if (url.path() == "/slots")
    {
      QByteArray json("{\"slots\":[");
      for (int i = 0; i < 8; ++i)
      {
        if (i)
          json += ",";
        json += "{\"slot\":" + QByteArray::number(i) + ",\"owner\":\"\"}";
      }
      json += "]}";
      socket->write(HttpResponse(json, "application/json"));
    }
    else if (url.path() == "/download")
    {
      const int slot = query.queryItemValue("slot").toInt();
      if (slot < 0 || slot >= 8)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else
      {
        QFile file(DumpPath(slot));
        if (file.open(QIODevice::ReadOnly))
          socket->write(HttpResponse(file.readAll(), "application/octet-stream"));
        else
          socket->write(HttpResponse("File not found", "text/plain", "404 Not Found"));
      }
    }
    else if (url.path() == "/upload" && method == "POST")
    {
      const int slot = query.queryItemValue("slot").toInt();
      const int header_pos = request.indexOf("\r\n\r\n");
      if (slot < 0 || slot >= 8 || header_pos < 0)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else
      {
        const QByteArray body = request.mid(header_pos + 4);
        QFile file(DumpPath(slot));
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
          file.write(body);
          file.close();
          socket->write(HttpResponse("OK"));
        }
        else
          socket->write(HttpResponse("Failed to write file", "text/plain", "500 Internal Server Error"));
      }
    }
    else if (url.path() == "/" && query.queryItemValue("cmd").toUpper() == "SUMMON")
    {
      const int slot = query.queryItemValue("slot").toInt();
      if (slot < 0 || slot >= 8)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else
      {
        const QString path = DumpPath(slot);
        File::IOFile sky_file(path.toStdString(), "r+b");
        if (!sky_file.IsOpen())
          socket->write(HttpResponse("File not found", "text/plain", "404 Not Found"));
        else
        {
          auto& portal = Core::System::GetInstance().GetSkylanderPortal();
          const u8 loaded = portal.LoadSkylander(
              std::make_unique<IOS::HLE::USB::SkylanderFigure>(std::move(sky_file)));
          socket->write(loaded == 0xFF
                            ? HttpResponse("No free slot", "text/plain", "409 Conflict")
                            : HttpResponse("SUMMON OK"));
        }
      }
    }
    else if (url.path() == "/" && query.queryItemValue("cmd").toUpper() == "CLEAR")
    {
      const int slot = query.queryItemValue("slot").toInt();
      if (slot < 0 || slot >= 8)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else
      {
        Core::System::GetInstance().GetSkylanderPortal().RemoveSkylander(static_cast<u8>(slot));
        socket->write(HttpResponse("CLEAR OK"));
      }
    }
    else
    {
      socket->write(HttpResponse("Method Not Allowed", "text/plain", "405 Method Not Allowed"));
    }

    socket->disconnectFromHost();
  }
};

VirtPortServer::VirtPortServer(QObject* parent) : QObject(parent) {}
VirtPortServer::~VirtPortServer() = default;

void VirtPortServer::Start()
{
  if (m_server)
    return;
  m_server = new VirtPortTcpServer();
  if (!m_server->listen(QHostAddress::Any, kVirtPortPort))
  {
    delete m_server;
    m_server = nullptr;
  }
}

void VirtPortServer::Stop()
{
  if (!m_server)
    return;
  m_server->close();
  m_server->deleteLater();
  m_server = nullptr;
}
