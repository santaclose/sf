#pragma once

#include <cstdint>
#include <string>

namespace sf::Network
{
	bool Initialize();
	void Terminate();

	struct Address
	{
		uint32_t ip = 0; // host byte order
		uint16_t port = 0;

		/* Accepts dotted IPv4 or a host name, e.g. "127.0.0.1" or "localhost" */
		static bool Resolve(const char* host, uint16_t port, Address& out);
		/* 255.255.255.255, reaches every machine on the local network, needs EnableBroadcast on the sending socket */
		static Address Broadcast(uint16_t port) { return { 0xffffffffu, port }; }
		std::string ToString() const;

		bool operator==(const Address& other) const { return ip == other.ip && port == other.port; }
		bool operator!=(const Address& other) const { return !(*this == other); }
	};

	/* Non blocking IPv4 UDP socket */
	class UdpSocket
	{
	public:
		UdpSocket() = default;
		~UdpSocket();
		UdpSocket(const UdpSocket&) = delete;
		UdpSocket& operator=(const UdpSocket&) = delete;

		/* Port 0 lets the OS pick one, which is what a client usually wants.
		With reuseAddress several sockets, even from different processes, can bind the same port and all of them receive broadcasts */
		bool Open(uint16_t port = 0, bool reuseAddress = false);
		bool EnableBroadcast();
		void Close();
		bool IsOpen() const;
		uint16_t GetPort() const;

		bool Send(const Address& to, const void* data, uint32_t size);
		/* Returns the number of bytes received, or -1 when there is nothing to read. Call in a loop until it returns -1 */
		int Receive(Address& from, void* buffer, uint32_t bufferSize);

	private:
		uint64_t m_Handle = ~0ull;
		uint16_t m_Port = 0;
	};
}
