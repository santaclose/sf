#include "Network.h"

#include <cstdio>
#include <cstring>

#ifdef SF_PLATFORM_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET SocketHandle;
typedef int SockLen;
#define SF_INVALID_SOCKET INVALID_SOCKET
#define SF_CLOSE_SOCKET closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
typedef int SocketHandle;
typedef socklen_t SockLen;
#define SF_INVALID_SOCKET -1
#define SF_CLOSE_SOCKET close
#endif

namespace sf::Network
{
	namespace
	{
		bool initialized = false;

		bool WouldBlock()
		{
#ifdef SF_PLATFORM_WINDOWS
			return WSAGetLastError() == WSAEWOULDBLOCK;
#else
			return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
		}

		sockaddr_in ToSockAddr(const Address& address)
		{
			sockaddr_in out = {};
			out.sin_family = AF_INET;
			out.sin_addr.s_addr = htonl(address.ip);
			out.sin_port = htons(address.port);
			return out;
		}
	}

	bool Initialize()
	{
#ifdef SF_PLATFORM_WINDOWS
		WSADATA wsaData;
		if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
		{
			printf("[Network] WSAStartup failed\n");
			return false;
		}
#endif
		initialized = true;
		return true;
	}

	void Terminate()
	{
		if (!initialized)
			return;
#ifdef SF_PLATFORM_WINDOWS
		WSACleanup();
#endif
		initialized = false;
	}

	bool Address::Resolve(const char* host, uint16_t port, Address& out)
	{
		addrinfo hints = {};
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_DGRAM;
		addrinfo* result = nullptr;
		if (getaddrinfo(host, nullptr, &hints, &result) != 0 || result == nullptr)
		{
			printf("[Network] Could not resolve '%s'\n", host);
			return false;
		}
		out.ip = ntohl(((sockaddr_in*)result->ai_addr)->sin_addr.s_addr);
		out.port = port;
		freeaddrinfo(result);
		return true;
	}

	std::string Address::ToString() const
	{
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%u.%u.%u.%u:%u", (ip >> 24) & 0xff, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff, port);
		return buffer;
	}

	UdpSocket::~UdpSocket()
	{
		Close();
	}

	bool UdpSocket::Open(uint16_t port, bool reuseAddress)
	{
		Close();

		SocketHandle handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (handle == SF_INVALID_SOCKET)
		{
			printf("[Network] Failed to create socket\n");
			return false;
		}

		if (reuseAddress)
		{
			int enable = 1;
			if (setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, (const char*)&enable, sizeof(enable)) != 0)
			{
				printf("[Network] Failed to set SO_REUSEADDR\n");
				SF_CLOSE_SOCKET(handle);
				return false;
			}
		}

		sockaddr_in bindAddress = {};
		bindAddress.sin_family = AF_INET;
		bindAddress.sin_addr.s_addr = htonl(INADDR_ANY);
		bindAddress.sin_port = htons(port);
		if (bind(handle, (sockaddr*)&bindAddress, sizeof(bindAddress)) != 0)
		{
			printf("[Network] Failed to bind port %u\n", port);
			SF_CLOSE_SOCKET(handle);
			return false;
		}

#ifdef SF_PLATFORM_WINDOWS
		u_long nonBlocking = 1;
		bool nonBlockingSet = ioctlsocket(handle, FIONBIO, &nonBlocking) == 0;
#else
		bool nonBlockingSet = fcntl(handle, F_SETFL, fcntl(handle, F_GETFL, 0) | O_NONBLOCK) == 0;
#endif
		if (!nonBlockingSet)
		{
			printf("[Network] Failed to make socket non blocking\n");
			SF_CLOSE_SOCKET(handle);
			return false;
		}

		sockaddr_in boundAddress = {};
		SockLen boundAddressSize = sizeof(boundAddress);
		getsockname(handle, (sockaddr*)&boundAddress, &boundAddressSize);

		m_Handle = (uint64_t)handle;
		m_Port = ntohs(boundAddress.sin_port);
		return true;
	}

	void UdpSocket::Close()
	{
		if (!IsOpen())
			return;
		SF_CLOSE_SOCKET((SocketHandle)m_Handle);
		m_Handle = ~0ull;
		m_Port = 0;
	}

	bool UdpSocket::IsOpen() const
	{
		return m_Handle != ~0ull;
	}

	uint16_t UdpSocket::GetPort() const
	{
		return m_Port;
	}

	bool UdpSocket::EnableBroadcast()
	{
		if (!IsOpen())
			return false;
		int enable = 1;
		if (setsockopt((SocketHandle)m_Handle, SOL_SOCKET, SO_BROADCAST, (const char*)&enable, sizeof(enable)) != 0)
		{
			printf("[Network] Failed to enable broadcast\n");
			return false;
		}
		return true;
	}

	bool UdpSocket::Send(const Address& to, const void* data, uint32_t size)
	{
		if (!IsOpen())
			return false;
		sockaddr_in toAddress = ToSockAddr(to);
		int sent = sendto((SocketHandle)m_Handle, (const char*)data, (int)size, 0, (sockaddr*)&toAddress, sizeof(toAddress));
		return sent == (int)size;
	}

	int UdpSocket::Receive(Address& from, void* buffer, uint32_t bufferSize)
	{
		if (!IsOpen())
			return -1;
		while (true)
		{
			sockaddr_in fromAddress = {};
			SockLen fromAddressSize = sizeof(fromAddress);
			int received = recvfrom((SocketHandle)m_Handle, (char*)buffer, (int)bufferSize, 0, (sockaddr*)&fromAddress, &fromAddressSize);
			if (received < 0)
			{
				/* An ICMP port unreachable error isn't a packet, skip it and keep reading */
#ifdef SF_PLATFORM_WINDOWS
				if (WSAGetLastError() == WSAECONNRESET)
					continue;
#else
				if (errno == ECONNREFUSED)
					continue;
#endif
				if (!WouldBlock())
					printf("[Network] recvfrom failed\n");
				return -1;
			}
			from.ip = ntohl(fromAddress.sin_addr.s_addr);
			from.port = ntohs(fromAddress.sin_port);
			return received;
		}
	}
}
