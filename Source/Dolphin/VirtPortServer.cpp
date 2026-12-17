#include "VirtPortServer.h"

#include <QCoreApplication>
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
  request += socket->readAll(); // readyRead already fired: the start of the request is waiting
  while (!request.contains("\r\n\r\n"))
  {
    if (!socket->waitForReadyRead(1500))
      return false;
    request += socket->readAll();
  }

  const int header_end = request.indexOf("\r\n\r\n");
  int content_length = 0;
  for (const QByteArray& header : request.left(header_end).split('\n'))
  {
    const int separator = header.indexOf(':');
    if (separator < 0 ||
        header.left(separator).trimmed().compare("Content-Length", Qt::CaseInsensitive) != 0)
      continue;

    bool valid_length = false;
    content_length = header.mid(separator + 1).trimmed().toInt(&valid_length);
    if (!valid_length || content_length < 0 || content_length > 0x400)
      return false;
    break;
  }

  const int request_size = header_end + 4 + content_length;
  while (request.size() < request_size)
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
  void ExpireClaims()
  {
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    for (auto heartbeat = m_device_heartbeats.begin(); heartbeat != m_device_heartbeats.end();)
    {
      if (now - heartbeat.value() <= 10)
      {
        ++heartbeat;
        continue;
      }

      const QString device_id = heartbeat.key();
      for (auto owner = m_slot_owners.begin(); owner != m_slot_owners.end(); ++owner)
      {
        if (owner.value() == device_id)
        {
          Core::System::GetInstance().GetSkylanderPortal().RemoveSkylander(
              static_cast<u8>(owner.key()));
          owner.value().clear();
        }
      }
      heartbeat = m_device_heartbeats.erase(heartbeat);
    }
  }

  bool CanUseSlot(int slot, const QString& device_id) const
  {
    const QString owner = m_slot_owners.value(slot);
    return owner.isEmpty() || owner == device_id || device_id.isEmpty();
  }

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
      connect(socket, &QTcpSocket::readyRead, this, [this, socket] { Handle(socket); },
        Qt::SingleShotConnection);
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
    ExpireClaims();
    const QString device_id = query.queryItemValue(QStringLiteral("deviceId"));

    if (method == "OPTIONS")
    {
      socket->write(HttpResponse(""));
    }
    else if (url.path() == QLatin1String("/ping"))
    {
      socket->write(HttpResponse("PONG"));
    }
    else if (url.path() == QLatin1String("/info"))
    {
      socket->write(HttpResponse("{\"emulator\":\"Dolphin\",\"portal\":\"skylanders-wii\",\"slotCount\":8}",
                                 "application/json"));
    }
    else if (url.path() == QLatin1String("/heartbeat"))
    {
      if (!device_id.isEmpty())
        m_device_heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
      socket->write(HttpResponse("OK"));
    }
    else if (url.path() == QLatin1String("/slots"))
    {
      QByteArray json("{\"slots\":[");
      for (int i = 0; i < 8; ++i)
      {
        if (i)
          json += ",";
        json += "{\"slot\":" + QByteArray::number(i) + ",\"owner\":\"" +
                m_slot_owners.value(i).toUtf8() + "\"}";
      }
      json += "]}";
      socket->write(HttpResponse(json, "application/json"));
    }
    else if (url.path() == QLatin1String("/claim") && method == "GET")
    {
      bool valid_slot = false;
      const int slot = query.queryItemValue(QStringLiteral("slot")).toInt(&valid_slot);
      if (!valid_slot || slot < 0 || slot >= 8 || device_id.isEmpty())
        socket->write(HttpResponse("Invalid parameters", "text/plain", "400 Bad Request"));
      else if (!CanUseSlot(slot, device_id))
        socket->write(HttpResponse("Slot occupied by another device", "text/plain", "409 Conflict"));
      else
      {
        m_slot_owners[slot] = device_id;
        m_device_heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
        socket->write(HttpResponse("CLAIMED"));
      }
    }
    else if (url.path() == QLatin1String("/download"))
    {
      bool valid_slot = false;
      const int slot = query.queryItemValue(QStringLiteral("slot")).toInt(&valid_slot);
      if (!valid_slot || slot < 0 || slot >= 8)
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
    else if (url.path() == QLatin1String("/upload") && method == "POST")
    {
      bool valid_slot = false;
      const int slot = query.queryItemValue(QStringLiteral("slot")).toInt(&valid_slot);
      const int header_pos = request.indexOf("\r\n\r\n");
      if (!valid_slot || slot < 0 || slot >= 8 || header_pos < 0)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else if (!CanUseSlot(slot, device_id))
        socket->write(HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
      else
      {
        const QByteArray body = request.mid(header_pos + 4);
        if (body.size() != 0x400)
        {
          socket->write(HttpResponse("Invalid Skylander file", "text/plain", "400 Bad Request"));
          socket->disconnectFromHost();
          return;
        }
        QFile file(DumpPath(slot));
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
          file.write(body);
          file.close();
          if (!device_id.isEmpty())
          {
            m_slot_owners[slot] = device_id;
            m_device_heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
          }
          socket->write(HttpResponse("OK"));
        }
        else
          socket->write(HttpResponse("Failed to write file", "text/plain", "500 Internal Server Error"));
      }
    }
    else if (url.path() == QLatin1String("/") && query.queryItemValue(QStringLiteral("cmd")).toUpper() == QLatin1String("SUMMON"))
    {
      bool valid_slot = false;
      const int slot = query.queryItemValue(QStringLiteral("slot")).toInt(&valid_slot);
      if (!valid_slot || slot < 0 || slot >= 8)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else if (!CanUseSlot(slot, device_id))
        socket->write(HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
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
              std::make_unique<IOS::HLE::USB::SkylanderFigure>(std::move(sky_file)),
              static_cast<u8>(slot));
          if (loaded != 0xFF && !device_id.isEmpty())
          {
            m_slot_owners[slot] = device_id;
            m_device_heartbeats[device_id] = QDateTime::currentSecsSinceEpoch();
          }
          socket->write(loaded == 0xFF
                            ? HttpResponse("No free slot", "text/plain", "409 Conflict")
                            : HttpResponse("SUMMON OK"));
        }
      }
    }
    else if (url.path() == QLatin1String("/") && query.queryItemValue(QStringLiteral("cmd")).toUpper() == QLatin1String("CLEAR"))
    {
      bool valid_slot = false;
      const int slot = query.queryItemValue(QStringLiteral("slot")).toInt(&valid_slot);
      if (!valid_slot || slot < 0 || slot >= 8)
        socket->write(HttpResponse("Invalid slot", "text/plain", "400 Bad Request"));
      else if (!CanUseSlot(slot, device_id))
        socket->write(HttpResponse("Slot owned by another device", "text/plain", "409 Conflict"));
      else
      {
        Core::System::GetInstance().GetSkylanderPortal().RemoveSkylander(static_cast<u8>(slot));
        m_slot_owners[slot].clear();
        socket->write(HttpResponse("CLEAR OK"));
      }
    }
    else
    {
      socket->write(HttpResponse("Method Not Allowed", "text/plain", "405 Method Not Allowed"));
    }

    socket->disconnectFromHost();
  }

  QHash<int, QString> m_slot_owners;
  QHash<QString, qint64> m_device_heartbeats;
};

VirtPortServer::VirtPortServer(QObject* parent) : QObject(parent) {}
VirtPortServer::~VirtPortServer()
{
  Stop();
}

void VirtPortServer::Start()
{
  if (m_server)
    return;
  m_server = new VirtPortTcpServer();
  if (!m_server->listen(QHostAddress::Any, kVirtPortPort))
  {
    qWarning() << "VirtPort server could not listen on port" << kVirtPortPort << m_server->errorString();
    delete m_server;
    m_server = nullptr;
  }
}

void VirtPortServer::Stop()
{
  if (!m_server)
    return;
  m_server->close();
  delete m_server;
  m_server = nullptr;
}
