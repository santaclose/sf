#include <imgui.h>
#include <cstring>
#include <cstdlib>

#include <Game.h>
#include <Input.h>
#include <Network.h>
#include <Defaults.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Mesh.h>
#include <Components/Transform.h>

#include "../Viewer.hpp"

#define DEFAULT_PORT 40000
#define SEND_RATE 20.0f
#define PEER_TIMEOUT 3.0f
#define REMOTE_SMOOTHING 15.0f
#define MOVE_SPEED 3.0f
#define TURN_SPEED 2.5f
#define PACKET_MAGIC 0x53464e54 // "SFNT"

/* Run two instances, one with --host [port] and the other with --connect <address> [port],
or use the Network menu. Each one moves its own monkey with the arrow keys and sends its transform
to the other one over UDP, the server learns the client's address from its first packet.
Packets carry a sequence number so late ones can be dropped, they are sent as raw memory
so both machines need the same endianness */

namespace sf
{
	namespace Game
	{
		enum class Role { None, Server, Client };

		struct StatePacket
		{
			uint32_t magic;
			uint32_t sequence;
			glm::vec3 position;
			glm::quat rotation;
		};

		Scene scene;
		ExampleViewer viewer;

		Material monkeyMaterial;
		Entity localMonkey, remoteMonkey;
		Transform remoteTarget;

		Network::UdpSocket socket;
		Role role = Role::None;
		Network::Address peer;
		bool hasPeer = false;

		char addressInput[64] = "127.0.0.1";
		int portInput = DEFAULT_PORT;

		float sendTimer = 0.0f;
		float timeSinceLastPacket = 0.0f;
		uint32_t nextSequence = 0;
		uint32_t lastReceivedSequence = 0;
		uint32_t packetsSent = 0, packetsReceived = 0, packetsDropped = 0;

		void ResetConnectionState()
		{
			hasPeer = false;
			sendTimer = 0.0f;
			timeSinceLastPacket = 0.0f;
			nextSequence = 0;
			lastReceivedSequence = 0;
			packetsSent = packetsReceived = packetsDropped = 0;
			remoteMonkey.SetEnabled(false);
		}

		void Stop()
		{
			socket.Close();
			role = Role::None;
			ResetConnectionState();
		}

		void StartServer(uint16_t port)
		{
			Stop();
			if (!socket.Open(port))
				return;
			role = Role::Server;
			printf("[network example] Hosting on port %u\n", socket.GetPort());
		}

		void StartClient(const char* address, uint16_t port)
		{
			Stop();
			if (!Network::Address::Resolve(address, port, peer) || !socket.Open())
				return;
			role = Role::Client;
			hasPeer = true;
			printf("[network example] Sending to %s from port %u\n", peer.ToString().c_str(), socket.GetPort());
		}

		void ReceivePackets()
		{
			uint8_t buffer[1500];
			Network::Address from;
			int size;
			while ((size = socket.Receive(from, buffer, sizeof(buffer))) >= 0)
			{
				StatePacket packet;
				if (size != sizeof(StatePacket))
					continue;
				memcpy(&packet, buffer, sizeof(StatePacket));
				if (packet.magic != PACKET_MAGIC)
					continue;

				if (role == Role::Server && !hasPeer)
				{
					peer = from;
					hasPeer = true;
					printf("[network example] Client connected from %s\n", peer.ToString().c_str());
				}
				if (!hasPeer || from != peer)
					continue;

				/* Sequence 0 means the other side restarted */
				bool first = packetsReceived == 0 || packet.sequence == 0;
				if (!first && packet.sequence <= lastReceivedSequence)
				{
					packetsDropped++;
					continue;
				}

				lastReceivedSequence = packet.sequence;
				packetsReceived++;
				timeSinceLastPacket = 0.0f;
				remoteTarget.position = packet.position;
				remoteTarget.rotation = packet.rotation;
				if (!remoteMonkey.IsEnabled())
				{
					remoteMonkey.SetEnabled(true);
					remoteMonkey.GetComponent<Transform>() = remoteTarget;
				}
			}
		}

		void SendState(float deltaTime)
		{
			if (!hasPeer)
				return;
			sendTimer += deltaTime;
			if (sendTimer < 1.0f / SEND_RATE)
				return;
			sendTimer = 0.0f;

			const Transform& transform = localMonkey.GetComponent<Transform>();
			StatePacket packet;
			packet.magic = PACKET_MAGIC;
			packet.sequence = nextSequence++;
			packet.position = transform.position;
			packet.rotation = transform.rotation;
			if (socket.Send(peer, &packet, sizeof(StatePacket)))
				packetsSent++;
		}

		void MoveLocalMonkey(float deltaTime)
		{
			Transform& transform = localMonkey.GetComponent<Transform>();
			if (Input::Key(Input::KeyCode::Left))
				transform.rotation = glm::angleAxis(TURN_SPEED * deltaTime, glm::vec3(0.0f, 1.0f, 0.0f)) * transform.rotation;
			if (Input::Key(Input::KeyCode::Right))
				transform.rotation = glm::angleAxis(-TURN_SPEED * deltaTime, glm::vec3(0.0f, 1.0f, 0.0f)) * transform.rotation;
			/* The monkey mesh faces +Z */
			glm::vec3 front = transform.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
			if (Input::Key(Input::KeyCode::Up))
				transform.position += front * MOVE_SPEED * deltaTime;
			if (Input::Key(Input::KeyCode::Down))
				transform.position -= front * MOVE_SPEED * deltaTime;
		}
	}

	Game::InitData Game::GetInitData()
	{
		InitData id;
		id.windowTitle = "Network";
		id.clearColor = { 0.15f, 0.17f, 0.2f };
		return id;
	}

	void Game::Initialize(int argc, char** argv)
	{
		viewer.Initialize(scene);
		viewer.cameraDistance = 10.0f;

		monkeyMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		monkeyMaterial.fragShaderFilePath = "assets/shaders/default.frag";

		localMonkey = scene.CreateEntity();
		localMonkey.AddComponent<Transform>();
		localMonkey.AddComponent<Mesh>(&Defaults::MeshDataMonkey(), &monkeyMaterial);

		remoteMonkey = scene.CreateEntity();
		remoteMonkey.AddComponent<Transform>();
		remoteMonkey.AddComponent<Mesh>(&Defaults::MeshDataMonkey(), &monkeyMaterial);
		remoteMonkey.SetEnabled(false);

		for (int i = 1; i < argc; i++)
		{
			if (strcmp(argv[i], "--host") == 0)
			{
				uint16_t port = i + 1 < argc ? (uint16_t)atoi(argv[++i]) : DEFAULT_PORT;
				StartServer(port);
			}
			else if (strcmp(argv[i], "--connect") == 0 && i + 1 < argc)
			{
				const char* address = argv[++i];
				uint16_t port = i + 1 < argc ? (uint16_t)atoi(argv[++i]) : DEFAULT_PORT;
				StartClient(address, port);
				/* Start somewhere else so both monkeys are visible */
				localMonkey.GetComponent<Transform>().position = glm::vec3(2.0f, 0.0f, 0.0f);
			}
		}
	}

	void Game::Terminate()
	{
		Stop();
		scene.DestroyEntity(remoteMonkey);
		scene.DestroyEntity(localMonkey);
		viewer.Terminate(scene);
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
		viewer.UpdateCamera(deltaTime);
		MoveLocalMonkey(deltaTime);

		if (role == Role::None)
			return;

		ReceivePackets();
		SendState(deltaTime);

		if (remoteMonkey.IsEnabled())
		{
			timeSinceLastPacket += deltaTime;
			if (timeSinceLastPacket > PEER_TIMEOUT)
			{
				printf("[network example] No packets for %.0f seconds\n", PEER_TIMEOUT);
				/* A server forgets the client so another one can take its place, a client keeps sending */
				if (role == Role::Server)
					ResetConnectionState();
				else
					remoteMonkey.SetEnabled(false);
			}
			else
			{
				/* Packets arrive at SEND_RATE, smooth the steps between them */
				Transform& transform = remoteMonkey.GetComponent<Transform>();
				float t = glm::min(1.0f, deltaTime * REMOTE_SMOOTHING);
				transform.position = glm::mix(transform.position, remoteTarget.position, t);
				transform.rotation = glm::slerp(transform.rotation, remoteTarget.rotation, t);
			}
		}
	}

	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Network"))
			{
				ImGui::InputInt("Port", &portInput);
				portInput = glm::clamp(portInput, 0, 65535);
				if (ImGui::Button("Host"))
					StartServer((uint16_t)portInput);
				ImGui::Separator();
				ImGui::InputText("Address", addressInput, sizeof(addressInput));
				if (ImGui::Button("Connect"))
					StartClient(addressInput, (uint16_t)portInput);
				ImGui::Separator();
				if (role != Role::None && ImGui::Button("Stop"))
					Stop();
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}

		ImGui::Begin("Network status");
		ImGui::Text("Role: %s", role == Role::Server ? "server" : role == Role::Client ? "client" : "none");
		if (role != Role::None)
		{
			ImGui::Text("Local port: %u", socket.GetPort());
			ImGui::Text("Peer: %s", hasPeer ? peer.ToString().c_str() : "waiting for a client");
			ImGui::Text("Sent: %u  Received: %u  Dropped: %u", packetsSent, packetsReceived, packetsDropped);
			if (remoteMonkey.IsEnabled())
				ImGui::Text("Last packet: %.2fs ago", timeSinceLastPacket);
		}
		ImGui::TextUnformatted("Arrow keys move your monkey");
		ImGui::End();

		viewer.ImGuiCall();
	}
}
