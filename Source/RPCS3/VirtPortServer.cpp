#include "stdafx.h"

// before anything that pulls in <windows.h> (libusb via Skylander.h), or WinSock 1 clashes
#ifdef _WIN32
#include <WinSock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "VirtPortServer.h"
#include "Emu/Io/Skylander.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_map>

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

static bool receive_http_request(int socket, std::string& http)
{
  constexpr std::size_t max_header_size = 16384;
  constexpr std::size_t max_body_size = 0x400;
  char buffer[4096];

  while (http.find("\r\n\r\n") == std::string::npos)
  {
#ifdef _WIN32
    const int count = recv(socket, buffer, sizeof(buffer), 0);
#else
    const int count = ::recv(socket, buffer, sizeof(buffer), 0);
#endif
    if (count <= 0)
      return false;
    http.append(buffer, count);
    if (http.size() > max_header_size)
      return false;
  }

  const std::size_t header_end = http.find("\r\n\r\n");
  std::size_t content_length = 0;
  const std::string headers = http.substr(0, header_end);
  std::string lowercase_headers = headers;
  std::transform(lowercase_headers.begin(), lowercase_headers.end(), lowercase_headers.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  const std::size_t length_pos = lowercase_headers.find("\r\ncontent-length:");
  if (length_pos != std::string::npos)
  {
    std::size_t value_start = length_pos + std::strlen("\r\ncontent-length:");
    while (value_start < lowercase_headers.size() &&
           std::isspace(static_cast<unsigned char>(lowercase_headers[value_start])))
      ++value_start;
    const std::size_t value_end = lowercase_headers.find("\r\n", value_start);
    try
    {
      content_length = std::stoul(lowercase_headers.substr(value_start, value_end - value_start));
    }
    catch (...)
    {
      return false;
    }
  }
  if (content_length > max_body_size)
    return false;

  const std::size_t body_start = header_end + 4;
  const std::size_t received_body_size = http.size() - body_start;
  if (received_body_size < content_length)
  {
    std::string remaining(content_length - received_body_size, '\0');
    if (recv_exact(socket, remaining.data(), static_cast<int>(remaining.size())) !=
        static_cast<int>(remaining.size()))
      return false;
    http += remaining;
  }
  return true;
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

  std::array<std::string, 8> slot_owners{};
  std::unordered_map<std::string, std::chrono::steady_clock::time_point> device_heartbeats;

  while (thread_ctrl::state() != thread_state::aborting)
  {
    const auto now = std::chrono::steady_clock::now();
    for (auto heartbeat = device_heartbeats.begin(); heartbeat != device_heartbeats.end();)
    {
      if (now - heartbeat->second <= std::chrono::seconds(10))
      {
        ++heartbeat;
        continue;
      }

      for (int slot = 0; slot < static_cast<int>(slot_owners.size()); ++slot)
      {
        if (slot_owners[slot] == heartbeat->first)
        {
          g_skyportal.remove_skylander(static_cast<u8>(slot));
          slot_owners[slot].clear();
        }
      }
      heartbeat = device_heartbeats.erase(heartbeat);
    }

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

    std::string http;
    if (!receive_http_request(client_socket, http))
    {
      close_socket(client_socket);
      continue;
    }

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

    const std::string device_id = param("deviceId");
    const auto touch_device = [&device_heartbeats](const std::string& id) {
      if (!id.empty())
        device_heartbeats[id] = std::chrono::steady_clock::now();
    };
    const auto can_use_slot = [&slot_owners, &device_id](int slot) {
      return slot_owners[slot].empty() || slot_owners[slot] == device_id || device_id.empty();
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
    {
      touch_device(device_id);
      output = response("OK");
    }
    else if (path == "/slots")
    {
      std::string json = "{\"slots\":[";
      for (int slot = 0; slot < static_cast<int>(slot_owners.size()); ++slot)
      {
        if (slot != 0)
          json += ",";
        json += "{\"slot\":" + std::to_string(slot) + ",\"owner\":\"" + slot_owners[slot] + "\"}";
      }
      json += "]}";
      output = response(json, "200 OK", "application/json");
    }
    else if (path == "/claim" && method == "GET")
    {
      int slot = -1;
      try { slot = std::stoi(param("slot")); } catch (...) {}
      if (slot < 0 || slot >= static_cast<int>(slot_owners.size()) || device_id.empty())
        output = response("Invalid parameters", "400 Bad Request");
      else if (!can_use_slot(slot))
        output = response("Slot occupied by another device", "409 Conflict");
      else
      {
        slot_owners[slot] = device_id;
        touch_device(device_id);
        output = response("CLAIMED");
      }
    }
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
      else if (!can_use_slot(slot))
        output = response("Slot owned by another device", "409 Conflict");
      else
      {
        const auto header_end = http.find("\r\n\r\n");
        if (header_end == std::string::npos)
          output = response("Invalid request", "400 Bad Request");
        else
        {
          std::string body = http.substr(header_end + 4);
          if (body.size() != 0x400)
            output = response("Invalid Skylander file", "400 Bad Request");
          else
          {
            std::ofstream file(slot_path(slot), std::ios::binary | std::ios::trunc);
            if (file)
            {
              file.write(body.data(), body.size());
              file.close();
              if (file)
              {
                if (!device_id.empty())
                {
                  slot_owners[slot] = device_id;
                  touch_device(device_id);
                }
                output = response("OK");
              }
              else
                output = response("Failed to write file", "500 Internal Server Error");
            }
            else
              output = response("Failed to write file", "500 Internal Server Error");
          }
        }
      }
    }
    else if (path == "/" && param("cmd") == "SUMMON")
    {
      int slot = -1;
      try { slot = std::stoi(param("slot")); } catch (...) {}
      if (slot < 0 || slot >= 8)
        output = response("Invalid slot", "400 Bad Request");
      else if (!can_use_slot(slot))
        output = response("Slot owned by another device", "409 Conflict");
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
            if (loaded != 0xFF && !device_id.empty())
            {
              slot_owners[slot] = device_id;
              touch_device(device_id);
            }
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
      else if (!can_use_slot(slot))
        output = response("Slot owned by another device", "409 Conflict");
      else
      {
        g_skyportal.remove_skylander(static_cast<u8>(slot));
        slot_owners[slot].clear();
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
