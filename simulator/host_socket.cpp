#define _WIN32_WINNT 0x0600
#include <winsock2.h>
#include <ws2tcpip.h>
#include "host_socket.h"
#include "WiFi.h"
#include "WiFiClient.h"
#include <map>
#include <stdexcept>

bool hostNetworkEnabled = true;
HostWiFi WiFi;

namespace
{
struct Winsock
{
  Winsock()
  {
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
    {
      throw std::runtime_error("Winsock initialization failed");
    }
  }
  ~Winsock() { WSACleanup(); }
};

std::map<int, SOCKET>& sockets()
{
  static Winsock winsock;
  static std::map<int, SOCKET> values;
  return values;
}

SOCKET getSocket(int handle)
{
  const auto found = sockets().find(handle);
  return found == sockets().end() ? INVALID_SOCKET : found->second;
}

bool wouldBlock()
{
  return WSAGetLastError() == WSAEWOULDBLOCK;
}
}

bool IPAddress::fromString(const String& value)
{
  sockets();
  return inet_pton(AF_INET, value.c_str(), &address_) == 1;
}

int ConnectSocket::open(uint32_t address, uint16_t port)
{
  sockets();
  SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (socket == INVALID_SOCKET) { return -1; }
  u_long nonBlocking = 1;
  if (ioctlsocket(socket, FIONBIO, &nonBlocking) != 0)
  {
    closesocket(socket);
    return -1;
  }
  sockaddr_in peer = {};
  peer.sin_family = AF_INET;
  peer.sin_addr.s_addr = address;
  peer.sin_port = htons(port);
  if (connect(socket, reinterpret_cast<sockaddr*>(&peer), sizeof(peer)) != 0 && !wouldBlock())
  {
    closesocket(socket);
    return -1;
  }
  // Only one connection attempt/client exists at a time; reuse a bounded handle.
  for (int handle = 0; handle < 4; ++handle)
  {
    if (sockets().count(handle) == 0)
    {
      sockets()[handle] = socket;
      return handle;
    }
  }
  closesocket(socket);
  return -1;
}

int ConnectSocket::poll(int handle)
{
  SOCKET socket = getSocket(handle);
  if (socket == INVALID_SOCKET) { return -1; }
  fd_set writable, failed;
  FD_ZERO(&writable);
  FD_ZERO(&failed);
  FD_SET(socket, &writable);
  FD_SET(socket, &failed);
  timeval timeout = {};
  const int ready = select(0, nullptr, &writable, &failed, &timeout);
  if (ready <= 0) { return ready; }
  int error = 0;
  int length = sizeof(error);
  return !FD_ISSET(socket, &failed) &&
    getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == 0 && error == 0 ? 1 : -1;
}

void ConnectSocket::close(int handle)
{
  SOCKET socket = getSocket(handle);
  if (socket != INVALID_SOCKET)
  {
    closesocket(socket);
    sockets().erase(handle);
  }
}

int lwip_send(int handle, const void* data, size_t length, int)
{
  const int sent = send(getSocket(handle), static_cast<const char*>(data), static_cast<int>(length), 0);
  if (sent == SOCKET_ERROR)
  {
    errno = wouldBlock() ? EWOULDBLOCK : ECONNRESET;
  }
  return sent;
}

bool WiFiClient::connected()
{
  if (socket_ < 0) { return false; }
  char byte;
  const int count = recv(getSocket(socket_), &byte, 1, MSG_PEEK);
  return count > 0 || (count == SOCKET_ERROR && wouldBlock());
}

void WiFiClient::stop()
{
  if (socket_ >= 0)
  {
    ConnectSocket::close(socket_);
    socket_ = -1;
  }
}

int WiFiClient::available()
{
  if (socket_ < 0) { return 0; }
  u_long count = 0;
  return ioctlsocket(getSocket(socket_), FIONREAD, &count) == 0 ? static_cast<int>(count) : 0;
}

int WiFiClient::read()
{
  unsigned char byte;
  return recv(getSocket(socket_), reinterpret_cast<char*>(&byte), 1, 0) == 1 ? byte : -1;
}

size_t WiFiClient::write(const uint8_t* buffer, size_t length)
{
  const int sent = lwip_send(socket_, buffer, length, 0);
  return sent > 0 ? static_cast<size_t>(sent) : 0;
}
