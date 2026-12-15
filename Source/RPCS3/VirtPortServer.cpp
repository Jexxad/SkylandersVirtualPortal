#include "stdafx.h"
#include "VirtPortServer.h"
#include "Emu/Io/Skylander.h"

#ifdef _WIN32
#include <WinSock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstring>
#include <fstream>
#include <sstream>

LOG_CHANNEL(skylander_virtport_log, "SkylanderVirtPort");

static constexpr u16 kVirtPortPort = 5678;

static std::string response(const std::string& body, const std::string& status = "200 OK",
                            const std::string& content_type = "text/plain")
{
  return "HTTP/1.1 " + status + "\r\n"
         "Content-Type: " + content_type + "\r\n"
         "Content-Length: " + std::to_string(body.size()) + "\r\n"
         "Connection: close\r\n"
         "Access-Control-Allow-Origin: *\r\n"
         "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
         "Access-Control-Allow-Headers: Content-Type, X-Device-Id\r\n\r\n" + body;
}

static void close_socket(int socket)
{
#ifdef _WIN32
  ::closesocket(socket);
#else
  ::close(socket);
#endif
}

static int recv_exact(int socket, char* buffer, int size)
{
  int received = 0;
  while (received < size)
  {
#ifdef _WIN32
    const int count = recv(socket, buffer + received, size - received, 0);
#else
    const int count = ::recv(socket, buffer + received, size - received, 0);
#endif
    if (count <= 0)
      break;
    received += count;
  }
  return received;
}

static std::string slot_path(int slot)
{
  return fs::get_config_dir() + "/SkylandersDumps/Slot" + std::to_string(slot) + ".dump";
}

void SkylanderVirtPortServer::operator()()
{
#ifdef _WIN32
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    return;
#endif

  int listen_socket = socket(AF_INET, SOCK_STREAM, 0);
  if (listen_socket < 0)
  {
    skylander_virtport_log.error("Cannot create VirtPort socket");
    return;
  }

  int reuse = 1;
  setsockopt(listen_socket, SOL_SOCKET, SO_REUSEADDR,
             reinterpret_cast<const char*>(&reuse), sizeof(reuse));

  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  address.sin_port = htons(kVirtPortPort);
  if (bind(listen_socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0)
  {
    skylander_virtport_log.error("Cannot bind VirtPort socket on port %d", kVirtPortPort);
    close_socket(listen_socket);
    return;
  }
  if (listen(listen_socket, 16) < 0)
  {
    close_socket(listen_socket);
    return;
  }

  fs::create_dir(fs::get_config_dir() + "/SkylandersDumps");
  skylander_virtport_log.notice("VirtPort HTTP bridge started on port %d", kVirtPortPort);

  while (thread_ctrl::state() != thread_state::aborting)
  {
    timeval timeout{1, 0};
    fd_set read_set;
    FD_ZERO(&read_set);
    FD_SET(listen_socket, &read_set);
#ifdef _WIN32
    if (select(0, &read_set, nullptr, nullptr, &timeout) <= 0)
      continue;
#else
    if (select(listen_socket + 1, &read_set, nullptr, nullptr, &timeout) <= 0)
      continue;
#endif

    sockaddr_in client{};
#ifdef _WIN32
    int client_size = sizeof(client);
#else
    socklen_t client_size = sizeof(client);
#endif
    int client_socket = accept(listen_socket, reinterpret_cast<sockaddr*>(&client),
                               &client_size);
    if (client_socket < 0)
      continue;

    char request[16384]{};
#ifdef _WIN32
    int count = recv(client_socket, request, sizeof(request) - 1, 0);
#else
    int count = ::recv(client_socket, request, sizeof(request) - 1, 0);
#endif
    if (count <= 0)
    {
      close_socket(client_socket);
      continue;
    }

    std::string http(request, count);
    const auto line_end = http.find("\r\n");
    const std::string line = line_end == std::string::npos ? http : http.substr(0, line_end);
    std::istringstream line_stream(line);
    std::string method, target;
    line_stream >> method >> target;
    const auto query_pos = target.find('?');
    const std::string path = query_pos == std::string::npos ? target : target.substr(0, query_pos);
    const std::string query = query_pos == std::string::npos ? "" : target.substr(query_pos + 1);

    auto param = [&query](const std::string& key) {
      const std::string needle = key + "=";
      const auto pos = query.find(needle);
      if (pos == std::string::npos)
        return std::string();
      auto value = query.substr(pos + needle.size());
      const auto amp = value.find('&');
      if (amp != std::string::npos)
        value.erase(amp);
      return value;
    };

    std::string output;
    if (method == "OPTIONS")
      output = response("");
    else if (path == "/ping")
      output = response("PONG");
    else if (path == "/info")
      output = response("{\"emulator\":\"RPCS3\",\"portal\":\"skylanders-ps3\",\"slotCount\":8}",
                        "200 OK", "application/json");
    else if (path == "/heartbeat")
      output = response("OK");
    else if (path == "/slots")
      output = response("{\"slots\":["
                        "{\"slot\":0,\"owner\":\"\"},{\"slot\":1,\"owner\":\"\"},"
                        "{\"slot\":2,\"owner\":\"\"},{\"slot\":3,\"owner\":\"\"},"
                        "{\"slot\":4,\"owner\":\"\"},{\"slot\":5,\"owner\":\"\"},"
                        "{\"slot\":6,\"owner\":\"\"},{\"slot\":7,\"owner\":\"\"}]}",
                        "200 OK", "application/json");
    else if (path == "/download")
    {
      int slot = -1;
      try { slot = std::stoi(param("slot")); } catch (...) {}
      if (slot < 0 || slot >= 8)
        output = response("Invalid slot", "400 Bad Request");
      else
      {
        std::ifstream file(slot_path(slot), std::ios::binary);
        if (file)
        {
          std::string body((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
          output = response(body, "200 OK", "application/octet-stream");
        }
        else
          output = response("File not found", "404 Not Found");
      }
    }
    else if (path == "/upload" && method == "POST")
    {
      int slot = -1;
      try { slot = std::stoi(param("slot")); } catch (...) {}
      if (slot < 0 || slot >= 8)
        output = response("Invalid slot", "400 Bad Request");
      else
      {
        const auto header_end = http.find("\r\n\r\n");
        if (header_end == std::string::npos)
          output = response("Invalid request", "400 Bad Request");
        else
        {
          std::string body = http.substr(header_end + 4);
          std::ofstream file(slot_path(slot), std::ios::binary | std::ios::trunc);
          if (file)
          {
            file.write(body.data(), body.size());
            output = response("OK");
          }
          else
            output = response("Failed to write file", "500 Internal Server Error");
        }
      }
    }
    else if (path == "/" && param("cmd") == "SUMMON")
    {
      int slot = -1;
      try { slot = std::stoi(param("slot")); } catch (...) {}
      if (slot < 0 || slot >= 8)
        output = response("Invalid slot", "400 Bad Request");
      else
      {
        fs::file sky_file(slot_path(slot), fs::read + fs::write);
        if (!sky_file)
          output = response("File not found", "404 Not Found");
        else
        {
          std::array<u8, 0x40 * 0x10> data{};
          if (sky_file.read(data.data(), data.size()) != data.size())
            output = response("Invalid Skylander file", "400 Bad Request");
          else
          {
            const u8 loaded = g_skyportal.load_skylander(data, std::move(sky_file), slot);
            output = loaded == 0xFF
                         ? response("No free slot", "409 Conflict")
                         : response("SUMMON OK");
          }
        }
      }
    }
    else if (path == "/" && param("cmd") == "CLEAR")
    {
      int slot = -1;
      try { slot = std::stoi(param("slot")); } catch (...) {}
      if (slot < 0 || slot >= 8)
        output = response("Invalid slot", "400 Bad Request");
      else
      {
        g_skyportal.remove_skylander(static_cast<u8>(slot));
        output = response("CLEAR OK");
      }
    }
    else
      output = response("Method Not Allowed", "405 Method Not Allowed");

#ifdef _WIN32
    send(client_socket, output.data(), static_cast<int>(output.size()), 0);
#else
    ::send(client_socket, output.data(), output.size(), 0);
#endif
    close_socket(client_socket);
  }

  close_socket(listen_socket);
#ifdef _WIN32
  WSACleanup();
#endif
}

SkylanderVirtPortServer& SkylanderVirtPortServer::operator=(thread_state)
{
  return *this;
}
