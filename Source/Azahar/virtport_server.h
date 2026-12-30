// Licensed under GPLv2 or any later version (part of Azahar)
// Refer to the license.txt file included.

#pragma once

#include <QObject>

class VirtPortTcpServer;

/// Lets the VirtPort phone app put figures on the Skylanders 3DS portal over Wi-Fi (port 5678),
/// with the same HTTP protocol as the Cemu, Dolphin and RPCS3 bridges.
/// The two slots hold a Swap Force figure, or one or two others.
class VirtPortServer final : public QObject {
    Q_OBJECT

public:
    explicit VirtPortServer(QObject* parent = nullptr);
    ~VirtPortServer() override;

    void Start();
    void Stop();

private:
    VirtPortTcpServer* server = nullptr;
};
