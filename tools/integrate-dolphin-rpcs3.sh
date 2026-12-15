#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DOLPHIN_DIR="${1:-$ROOT/.emulator-sources/dolphin}"
RPCS3_DIR="${2:-$ROOT/.emulator-sources/rpcs3}"

if [[ ! -d "$DOLPHIN_DIR/.git" ]]; then
  git clone --depth 1 https://github.com/dolphin-emu/dolphin.git "$DOLPHIN_DIR"
fi

if [[ ! -d "$RPCS3_DIR/.git" ]]; then
  git clone --depth 1 https://github.com/RPCS3/rpcs3.git "$RPCS3_DIR"
fi

mkdir -p "$DOLPHIN_DIR/Source/Core/DolphinQt/SkylanderPortal"
cp "$ROOT/Source/Dolphin/VirtPortServer.h" \
   "$ROOT/Source/Dolphin/VirtPortServer.cpp" \
   "$DOLPHIN_DIR/Source/Core/DolphinQt/SkylanderPortal/"

mkdir -p "$RPCS3_DIR/rpcs3/Emu/Io"
cp "$ROOT/Source/RPCS3/VirtPortServer.h" \
   "$ROOT/Source/RPCS3/VirtPortServer.cpp" \
   "$RPCS3_DIR/rpcs3/Emu/Io/"

grep -q 'VirtPortServer.cpp' "$DOLPHIN_DIR/Source/Core/DolphinQt/CMakeLists.txt" ||
  sed -i '/SkylanderPortal\/SkylanderPortalWindow.cpp/a\  SkylanderPortal/VirtPortServer.cpp\
  SkylanderPortal/VirtPortServer.h' "$DOLPHIN_DIR/Source/Core/DolphinQt/CMakeLists.txt"

grep -q 'VirtPortServer.cpp' "$RPCS3_DIR/rpcs3/Emu/CMakeLists.txt" ||
  sed -i '/Io\/SkylanderPortalIPC.cpp/a\      Io/VirtPortServer.cpp\
      Io/VirtPortServer.h' "$RPCS3_DIR/rpcs3/Emu/CMakeLists.txt"

python3 - <<PY
from pathlib import Path

dolphin = Path("$DOLPHIN_DIR/Source/Core/DolphinQt/SkylanderPortal/SkylanderPortalWindow.cpp")
text = dolphin.read_text()
if '#include "DolphinQt/SkylanderPortal/VirtPortServer.h"' not in text:
    text = text.replace('#include "DolphinQt/SkylanderPortal/SkylanderPortalWindow.h"',
                        '#include "DolphinQt/SkylanderPortal/SkylanderPortalWindow.h"\n'
                        '#include "DolphinQt/SkylanderPortal/VirtPortServer.h"',
                        1)
marker = 'SkylanderPortalWindow::SkylanderPortalWindow(QWidget* parent) : QWidget(parent)\n{\n'
if 'static VirtPortServer virtport_server;' not in text:
    text = text.replace(marker,
                        marker + '  static VirtPortServer virtport_server;\n'
                        '  virtport_server.Start();\n',
                        1)
dolphin.write_text(text)

rpcs3 = Path("$RPCS3_DIR/rpcs3/Emu/Io/SkylanderPortalIPC.cpp")
text = rpcs3.read_text()
if '#include "VirtPortServer.h"' not in text:
    text = text.replace('#include "SkylanderPortalIPC.h"',
                        '#include "SkylanderPortalIPC.h"\n#include "VirtPortServer.h"', 1)
text = text.replace('SkylanderPortalIPCServerManager::SkylanderPortalIPCServerManager(bool enabled)\n'
                    '{\n',
                    'SkylanderPortalIPCServerManager::SkylanderPortalIPCServerManager(bool enabled)\n'
                    '{\n'
                    '\tstatic named_thread<SkylanderVirtPortServer> virtport_thread;\n'
                    '\t(void)virtport_thread;\n',
                    1)
rpcs3.write_text(text)
PY

echo "VirtPort emulator integration applied."
