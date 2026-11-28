#include "Client.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iostream>

#include "Core/Log.h"

// How long to wait for the server to accept the connection, before giving up.
#define CONNECT_TIMEOUT_MS 10000

// How often a connected client tells the server that it is still alive, must be well below the server's client timeout.
#define HEARTBEAT_INTERVAL_MS 1000

// How often the connection request is repeated while waiting for the server (the datagram might get lost).
#define CONNECT_RESEND_INTERVAL_MS 500

// How long to wait for the server to confirm that the connection was closed, before giving up.
#define DISCONNECT_TIMEOUT_MS 2000

// Size of the kernel socket buffers. Large enough to hold a burst of datagrams for several frames.
#define SOCKET_BUFFER_SIZE (4 * 1024 * 1024)

Client::Client(const ClientConfig &config)
	: m_Config(config), m_Screen(config.Screen), m_Camera(config.Camera)
{
	std::string cwd = "";
	Core::FileSystem::Get()->GetCurrentWorkingDirectory(&cwd);
	// The protocol version is independent of the version of this software (CAM_VERSION), which changes with every update.
	m_Version = CAM_PROTOCOL_VERSION;
	uint32 software_version = Core::utils::GetLocalVersion("../../..");

	CAM_LOG_INFO("===================== CONFIG ===================================");
	CAM_LOG_INFO("IP                    : {}", config.ServerIP);
	CAM_LOG_INFO("Port                  : {}", config.Port);
	CAM_LOG_INFO("Name                  : {}", config.Name);
	CAM_LOG_INFO("FPS                   : {}", config.FPS);
	CAM_LOG_INFO("JPEG quality          : {}", config.JpegQuality);
	CAM_LOG_INFO("Send width            : {}", config.SendWidth == 0 ? "camera size" : std::to_string(config.SendWidth));
	CAM_LOG_INFO("Max FPS               : {}", config.MaxFPS == 0 ? "unlimited" : std::to_string(config.MaxFPS));
	CAM_LOG_INFO("Camera index          : {}", config.Camera.Index);
	CAM_LOG_INFO("Camera size           : {0}x{1}", config.Camera.Width, config.Camera.Height);
	CAM_LOG_INFO("Screen                : {}", config.Screen.Auto ? "auto (on when the server sees movement)" : "not controlled");
	CAM_LOG_INFO("Current Client version: {0} (protocol {1})", software_version, m_Version);
	CAM_LOG_INFO("Current CWD           : {}", cwd);
	CAM_LOG_INFO("================================================================");

	m_Socket = Core::Socket::Create();
	if (!m_Config.Key.empty())
	{
		Byte key[Core::crypto::KEY_BYTES];
		if (Core::HexToBytes(m_Config.Key, key, Core::crypto::KEY_BYTES))
		{
			// Everything goes through the secure socket from now on: the server is only talked to with the key, and all messages are encrypted.
			m_Socket = Core::SecureSocket::CreateClient(m_Socket, key);
			m_Secure = true;
			CAM_LOG_INFO("Device key            : set (id {}), the connection is encrypted", Core::KeyIdToString(Core::DeviceKeyId(key)));
		}
		else
		{
			CAM_LOG_ERROR("The setting 'key' is not a valid key (it must have 64 hex characters, as CamServer --add_device prints it). Starting without a key.");
		}
	}
	else
	{
		CAM_LOG_WARN("No device key (setting 'key'): the connection is not encrypted, and the server must run with auth = false.");
	}

	if (!m_Socket->Open(true, m_Config.ServerIP, m_Config.Port))
	{
		CAM_LOG_ERROR("Socket could not be opened!");
	}
	if (!m_Socket->SetNonBlocking(true))
	{
		CAM_LOG_ERROR("Socket could not be set to non-blocking!");
	}
	if (!m_Socket->SetBufferSizes(SOCKET_BUFFER_SIZE, SOCKET_BUFFER_SIZE))
	{
		CAM_LOG_ERROR("Socket buffer sizes could not be set!");
	}

	m_Host = m_Socket->Lookup(m_Config.ServerIP, m_Config.Port);

#if FRAME_ANALYSIS // FRAME ANALYSIS (movement and face detection in the camera client): switch all blocks with this tag to "#if 1" to enable it
	InitAnalysis();
#endif // FRAME_ANALYSIS
}

Client::~Client()
{
	Release();
}

void Client::Release()
{
	CAM_LOG_INFO("Releasing all resources.");

	if (m_CameraThread.joinable())
		m_CameraThread.join();

	if (m_NetworkThread.joinable())
		m_NetworkThread.join();

	m_Camera.Release();

	if (m_Socket)
	{
		CAM_LOG_INFO("Releasing socket");
		delete m_Socket;
		m_Socket = nullptr;
	}
}

void Client::Run(bool shouldShowFrames)
{
	m_NetworkThread = std::thread(&Client::NetworkLoop, std::ref(*this));
	m_CameraThread = std::thread(&Client::CameraLoop, std::ref(*this));

	if (shouldShowFrames)
	{
		// The screen is only controlled, if there is something to see on it.
		m_Screen.Start();
		Show();
		m_Screen.Stop();
	}
	else
	{
		Stream();
	}

	// wait until the network thread is finished
	while (!m_NetworkThreadFinished)
	{
		Core::SleepMS(1);
	}
}

void Client::Stop()
{
	m_Running = false;
}

void Client::NetworkLoop()
{
	using Clock = std::chrono::steady_clock;
	auto since_ms = [](Clock::time_point t) { return (int64)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count(); };

	ClientConnectionStartMessage msg = {};
	msg.Header.Type = CLIENT_CONNECTION_START;
	msg.Header.Version = m_Version;
	memcpy(msg.FrameName, m_Config.Name.c_str(), std::min<size_t>(m_Config.Name.size(), MAX_FRAME_NAME_LENGTH - 1));
	// Announce the frame rate, which is actually sent.
	msg.FPS = m_Config.MaxFPS == 0 ? m_Config.FPS : std::min(m_Config.FPS, m_Config.MaxFPS);

	Clock::time_point connect_start = Clock::now();
	Clock::time_point last_connect_request = Clock::now() - std::chrono::milliseconds(CONNECT_RESEND_INTERVAL_MS);
	Clock::time_point close_start;
	Clock::time_point last_heartbeat = Clock::now();
	bool was_connected = false;

	static Byte BUF[65536];
	while (true)
	{
		m_Screen.Update();

		if (m_ConnectedToServer)
		{
			was_connected = true;

			// Lets the server tell an idle client from a dead one.
			if (m_Running && since_ms(last_heartbeat) >= HEARTBEAT_INTERVAL_MS)
			{
				ClientHeartbeatMessage heartbeat = {};
				heartbeat.Header.Type = CLIENT_HEARTBEAT;
				heartbeat.Header.Version = m_Version;
				m_Socket->Send(&heartbeat, sizeof(heartbeat), m_Host);
				last_heartbeat = Clock::now();
			}
		}
		else if (m_Running)
		{
			if (was_connected)
			{
				// The server forgot about us (timeout or restart), connect again from scratch.
				CAM_LOG_INFO("The server does not know this client anymore, reconnecting...");
				was_connected = false;
				connect_start = Clock::now();
				last_connect_request = Clock::now() - std::chrono::milliseconds(CONNECT_RESEND_INTERVAL_MS);
			}

			if (since_ms(connect_start) >= CONNECT_TIMEOUT_MS)
			{
				CAM_LOG_ERROR("Fatal error: Could not connect to server!");
				CAM_LOG_ERROR(m_Secure ? "The key may not be the key of a camera of this server (see 'CamServer --list_devices'), or the server is not reachable." : "If the server requires device keys (the default), add the key of this camera to client.cfg: 'CamServer --add_device=camera --name=...' prints it.");
				m_Running = false;
				m_NetworkThreadFinished = true;
				return;
			}

			// The request (or the response) might get lost, so repeat it until the server answers.
			if (since_ms(last_connect_request) >= CONNECT_RESEND_INTERVAL_MS)
			{
				CAM_LOG_DEBUG("Sending connection start request to server...");
				m_Socket->Send(&msg, sizeof(msg), m_Host);
				last_connect_request = Clock::now();
			}
		}

		if (!m_Running && !m_SentConnectionCloseRequest)
		{
			// send request to server, that we want to close the connection
			CAM_LOG_DEBUG("Sending connection close request to server...");
			ClientConnectionCloseMessage close_msg = {};
			close_msg.Header.Type = CLIENT_CONNECTION_CLOSE;
			close_msg.Header.Version = m_Version;
			m_Socket->Send(&close_msg, sizeof(close_msg), m_Host);
			m_SentConnectionCloseRequest = true;
			close_start = Clock::now();
		}

		if (m_SentConnectionCloseRequest && since_ms(close_start) >= DISCONNECT_TIMEOUT_MS)
		{
			CAM_LOG_ERROR("Server did not confirm the connection close request.");
			m_NetworkThreadFinished = true;
			return;
		}

		Core::addr_t addr = {};
		int32 len = m_Socket->Recv(BUF, sizeof(BUF), &addr);
		if (len < 0)
		{
			CAM_LOG_ERROR("Failed to receive data from network layer!");
			Core::SleepMS(10);
			continue;
		}

		if (len == 0)
		{
			// Nothing received yet.
			Core::SleepMS(1);
			continue;
		}

		// ignore all messages from unknown senders
		if (addr.Value != m_Host.Value)
		{
			CAM_LOG_ERROR("Unknown sender!");
			continue;
		}

		if (len < sizeof(header_t))
		{
			CAM_LOG_ERROR("Unexpected header size!");
			continue;
		}

		header_t *header = (header_t *)BUF;

		if (header->Version != m_Version)
		{
			CAM_LOG_ERROR("Unexpected version encountered.");
			continue;

		}

		bool message_success = false;
		switch (header->Type)
		{
			case SERVER_HEARTBEAT_ACK:
			{
				message_success = len == sizeof(ServerHeartbeatAckMessage);
				break;
			}

			case SERVER_CONNECTION_START:
				message_success = OnConnectionAccepted(BUF, len);
				break;

			case SERVER_CONNECTION_CLOSE:
				message_success = OnConnectionClosed(BUF, len);
				break;

			case SERVER_WAKEUP:
				// The server sees movement in a camera: the screen is switched on (in auto mode) by the loop above.
				if (len == sizeof(ServerWakeupMessage))
				{
					m_Screen.Wake();
				}
				message_success = true;
				break;

			case SERVER_CLIENT_UNKNOWN:
				// Not an error, the loop above reconnects as soon as it sees that we are not connected anymore.
				if (m_Running)
				{
					m_ConnectedToServer = false;
				}
				message_success = true;
				break;

		}

		if (!message_success)
		{
			CAM_LOG_ERROR("Specific message handler failed. Aborting.");
			break;
		}

		// If we handled the server connecection close request successfully, quit from the network thread.
		if (header->Type == SERVER_CONNECTION_CLOSE && message_success)
		{
			m_NetworkThreadFinished = true;
			CAM_LOG_INFO("We got the connection close response from the server and it was successful. Closing Connection.");
			break;
		}
	}
}

void Client::CameraLoop()
{
	while (m_Running)
	{
		if (!m_Camera.IsRunning())
		{
			m_Running = false;
			break;
		}

		m_Camera.GenerateFrames();
	}
}

void Client::Show()
{
	while (m_Running)
	{
		if (!m_Camera.IsRunning())
		{
			m_Running = false;
			break;
		}

		uint32 frame_size = 0;
		uint32 frame_width = 0;
		uint32 frame_height = 0;
		Byte *frame = m_Camera.ShowLive(&frame_size, &frame_width, &frame_height);

		if (!frame)
		{
			// No new frame within the timeout, just check again if we should still be running.
			continue;
		}

		ProcessFrame(frame, frame_size, frame_width, frame_height);
		SendFrameToServer(frame, frame_size, frame_width, frame_height);

		delete[] frame;
	}
}

void Client::Stream()
{
	while (m_Running)
	{
		if (!m_Camera.IsRunning())
		{
			m_Running = false;
			break;
		}

		uint32 frame_size = 0;
		uint32 frame_width = 0;
		uint32 frame_height = 0;
		Byte *frame = m_Camera.GetCurrentFrame(&frame_size, &frame_width, &frame_height);
		if (!frame)
		{
			// No new frame within the timeout, just check again if we should still be running.
			continue;
		}

	//	ProcessFrame(frame, frame_size, frame_width, frame_height);
	//	SendFrameToServer(frame, frame_size, frame_width, frame_height);

		m_Camera.AcquireNextImage();

	//	delete[] frame;
	}
}

bool Client::OnConnectionAccepted(Byte *message, uint32 length)
{
	if (length != sizeof(ServerConnectionStartResponse))
	{
		CAM_LOG_ERROR("Unexpected message size encountered.");
		return false;
	}

	CAM_LOG_DEBUG("Trying to connect to server...");
	ServerConnectionStartResponse *msg = (ServerConnectionStartResponse *)message;

	if (!msg->ConnectionAccepted)
	{
		CAM_LOG_ERROR("Server responded unsuccessful to connection start request!");
		return false;
	}

	m_ConnectedToServer = true;
	CAM_LOG_INFO("Connected to server successfully!");
	return true;
}

bool Client::OnConnectionClosed(Byte *message, uint32 length)
{
	if (length != sizeof(ServerConnectionCloseResponse))
	{
		CAM_LOG_ERROR("Unexpected message size encountered.");
		return false;
	}

	CAM_LOG_DEBUG("Trying to disconnect from server...");
	ServerConnectionCloseResponse *msg = (ServerConnectionCloseResponse *)message;

	if (!msg->ConnectionClosed)
	{
		CAM_LOG_ERROR("Server responded unsuccessful to connection close request!");
		return false;
	}

	CAM_LOG_INFO("Disconnected from server successfully!");
	return true;
}

#if FRAME_ANALYSIS // FRAME ANALYSIS (movement and face detection in the camera client): switch all blocks with this tag to "#if 1" to enable it
void Client::InitAnalysis()
{
	const FrameAnalysisConfig &analysis = m_Config.Analysis;
	if (!analysis.Enabled)
	{
		return;
	}

	if (analysis.DetectMotion)
	{
		m_MotionDetector = std::make_unique<MotionDetector>(analysis.MotionMinArea, analysis.MotionPixelThreshold);
	}

	if (analysis.DetectFaces)
	{
		if (!std::filesystem::exists(analysis.FaceModel))
		{
			CAM_LOG_ERROR("The face detector model {} does not exist, faces are not detected. It is the file of the server, see CamServer/models/README.md.", analysis.FaceModel);
		}
		else
		{
			try
			{
				m_FaceDetector = cv::FaceDetectorYN::create(analysis.FaceModel, "", cv::Size(320, 320), 0.8f, 0.3f, 200);
			}
			catch (const cv::Exception &e)
			{
				CAM_LOG_ERROR("Could not load the face detector model {0}: {1}", analysis.FaceModel, e.what());
			}
		}
	}

	CAM_LOG_INFO("Frame analysis is on: movement {0}, faces {1}. Frames are sent for {2} seconds after something happened, otherwise {3} per second.",
		m_MotionDetector ? "yes" : "no", m_FaceDetector ? "yes" : "no", analysis.HoldSeconds, analysis.IdleFPS);
}
#endif // FRAME_ANALYSIS

void Client::ProcessFrame(Byte *frame, uint32 frame_size, uint32 frame_width, uint32 frame_height)
{
#if FRAME_ANALYSIS // FRAME ANALYSIS (movement and face detection in the camera client): switch all blocks with this tag to "#if 1" to enable it
	// Without analysis every frame is sent.
	m_SendThisFrame = true;

	const FrameAnalysisConfig &analysis = m_Config.Analysis;
	if (!analysis.Enabled || (!m_MotionDetector && !m_FaceDetector))
	{
		return;
	}

	// The frame is not copied, the picture uses the memory of the frame.
	cv::Mat image((int32)frame_height, (int32)frame_width, m_Camera.GetFormat(), frame);
	if (image.total() * image.elemSize() != frame_size)
	{
		return;
	}

	bool activity = false;

	if (m_MotionDetector && m_MotionDetector->Update(image))
	{
		activity = true;
	}

	// Looking for faces is expensive, so it is done in some frames only. The detection runs on a small picture.
	if (m_FaceDetector && ++m_AnalyzedFrames % std::max<uint32>(analysis.FaceEveryNFrames, 1) == 0)
	{
		try
		{
			cv::Mat small = image;
			if (image.cols > 320)
			{
				cv::resize(image, small, cv::Size(320, std::max(1, (int)(image.rows * 320 / image.cols))), 0, 0, cv::INTER_AREA);
			}

			cv::Mat faces;
			m_FaceDetector->setInputSize(small.size());
			m_FaceDetector->detect(small, faces);
			if (!faces.empty() && faces.rows > 0)
			{
				activity = true;
			}
		}
		catch (const cv::Exception &e)
		{
			CAM_LOG_ERROR("Face detection failed: {}", e.what());
		}
	}

	int64 now = Core::QueryMS();
	if (activity)
	{
		m_LastActivityMS = now;
	}

	bool active = m_LastActivityMS != 0 && now - m_LastActivityMS < (int64)analysis.HoldSeconds * 1000;
	if (active != m_WasActive)
	{
		m_WasActive = active;
		if (active)
		{
			CAM_LOG_INFO("Something happens in front of the camera, sending all frames.");
		}
		else
		{
			CAM_LOG_INFO("Nothing happens anymore, sending {} frame(s) per second.", analysis.IdleFPS);
		}
	}

	if (!active)
	{
		// Quiet: only a few frames per second, so the displays show a (slow) live picture.
		if (now - m_LastIdleSendMS < 1000 / std::max<uint32>(analysis.IdleFPS, 1))
		{
			m_SendThisFrame = false;
		}
		else
		{
			m_LastIdleSendMS = now;
		}
	}
#endif // FRAME_ANALYSIS
}

void Client::SendFrameToServer(Byte *frame, uint32 frame_size, uint32 frame_width, uint32 frame_height)
{
	if (!m_ConnectedToServer)
	{
		// The server does not know this client yet, it would just drop the frame.
		return;
	}

	// The frame analysis (if it is turned on) decided, that nothing is sent now.
	if (!m_SendThisFrame)
	{
		return;
	}

	if (m_Config.MaxFPS != 0)
	{
		// Skip the frame before any expensive work (scaling, encoding), if the next one is not due yet.
		auto now = std::chrono::steady_clock::now();
		if (now - m_LastFrameSent < std::chrono::microseconds(1000000 / m_Config.MaxFPS))
		{
			return;
		}

		m_LastFrameSent = now;
	}

	cv::Mat image((int32)frame_height, (int32)frame_width, m_Camera.GetFormat(), frame);
	if (image.total() * image.elemSize() != frame_size)
	{
		CAM_LOG_ERROR("Frame size does not match the camera format, dropping frame.");
		return;
	}

	if (m_Config.SendWidth != 0 && m_Config.SendWidth < frame_width)
	{
		int32 send_height = std::max<int32>((int32)((uint64)frame_height * m_Config.SendWidth / frame_width), 1);
		cv::resize(image, m_ScaledImage, cv::Size((int32)m_Config.SendWidth, send_height), 0, 0, cv::INTER_AREA);
		image = m_ScaledImage;
	}

	const std::vector<int32> params = { cv::IMWRITE_JPEG_QUALITY, std::clamp(m_Config.JpegQuality, 1, 100) };
	if (!cv::imencode(".jpg", image, m_EncodeBuffer, params))
	{
		CAM_LOG_ERROR("Could not JPEG encode frame, dropping frame.");
		return;
	}

	uint32 encoded_size = (uint32)m_EncodeBuffer.size();
	uint32 chunk_count = (encoded_size + FRAME_CHUNK_PAYLOAD_SIZE - 1) / FRAME_CHUNK_PAYLOAD_SIZE;
	if (encoded_size == 0 || encoded_size > MAX_ENCODED_FRAME_SIZE || chunk_count > 0xFFFF)
	{
		CAM_LOG_ERROR("Encoded frame has an invalid size of {} bytes, dropping frame.", encoded_size);
		return;
	}

	Byte packet[sizeof(ClientFrameChunkMessage) + FRAME_CHUNK_PAYLOAD_SIZE];
	ClientFrameChunkMessage *chunk = (ClientFrameChunkMessage *)packet;
	chunk->Header.Type = CLIENT_FRAME;
	chunk->Header.Version = m_Version;
	chunk->FrameId = m_NextFrameId++;
	chunk->FrameSize = encoded_size;
	chunk->ChunkCount = (uint16)chunk_count;

	for (uint32 i = 0; i < chunk_count; ++i)
	{
		uint32 offset = i * FRAME_CHUNK_PAYLOAD_SIZE;
		uint32 payload_size = std::min(FRAME_CHUNK_PAYLOAD_SIZE, encoded_size - offset);
		uint32 packet_size = sizeof(ClientFrameChunkMessage) + payload_size;

		chunk->ChunkIndex = (uint16)i;
		memcpy(packet + sizeof(ClientFrameChunkMessage), m_EncodeBuffer.data() + offset, payload_size);

		if (m_Socket->Send(packet, packet_size, m_Host) != (int32)packet_size)
		{
			// Frames are never retransmitted, the server drops the incomplete frame as soon as a newer one arrives.
			CAM_LOG_ERROR("Could not send chunk {0}/{1} of frame {2}, dropping rest of frame.", i + 1, chunk_count, chunk->FrameId);
			return;
		}
	}
}
