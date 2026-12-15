#pragma once

#include <QObject>

class VirtPortTcpServer;

class VirtPortServer final : public QObject
{
  Q_OBJECT

public:
  explicit VirtPortServer(QObject* parent = nullptr);
  ~VirtPortServer() override;

  void Start();
  void Stop();

private:
  VirtPortTcpServer* m_server = nullptr;
};
