#pragma once

#include "Utilities/Thread.h"

struct SkylanderVirtPortServer
{
  static constexpr auto thread_name = "VirtPort Skylanders HTTP"sv;
  void operator()();
  SkylanderVirtPortServer& operator=(thread_state);
};
