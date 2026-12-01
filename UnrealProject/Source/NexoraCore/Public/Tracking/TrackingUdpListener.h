// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "HAL/Runnable.h"
#include <atomic>

class FSocket;
class FRunnableThread;

/**
 * Loopback-only UDP socket with its own receive thread. Datagrams are stamped
 * with their arrival time (FPlatformTime::Seconds) on the receive thread and
 * queued for the game thread, which validates them (FTrackingReceiver).
 *
 * Binding to anything but a loopback address is refused: the protocol requires
 * authentication before the receiver may be exposed beyond localhost.
 * The socket is not reusable (no SO_REUSEADDR), so a second game instance
 * cannot silently share the port.
 */
class NEXORACORE_API FTrackingUdpListener : public FRunnable
{
public:
	struct FDatagram
	{
		/** At most MaxDatagramBytes + 1 bytes are kept: enough to reject oversize datagrams. */
		TArray<uint8> Bytes;
		int32 OriginalSize = 0;
		double ArrivalSeconds = 0.0;
	};

	/** Datagrams waiting for the game thread beyond this are dropped and counted. */
	static constexpr int32 MaxPending = 4096;

	FTrackingUdpListener() = default;
	virtual ~FTrackingUdpListener() override;

	/**
	 * Binds Host:Port and starts the receive thread. Host must be a loopback address or
	 * "localhost". Port 0 binds any free port (see GetBoundPort).
	 */
	bool Start(const FString& Host, int32 Port, FString& OutError);

	/** Stops the thread and closes the socket. Safe to call more than once. */
	void Shutdown();

	bool IsListening() const { return Socket != nullptr; }
	int32 GetBoundPort() const { return BoundPort; }

	/** Game thread: appends every queued datagram to Out, oldest first. */
	void Drain(TArray<FDatagram>& Out);

	int32 GetDroppedNonLoopback() const { return DroppedNonLoopback.load(); }
	int32 GetDroppedQueueFull() const { return DroppedQueueFull.load(); }

	/** Parses "127.0.0.1" / "localhost" style hosts; fails for non-loopback addresses. */
	static bool ResolveLoopbackHost(const FString& Host, uint32& OutHostOrderIp, FString& OutError);

	// FRunnable
	virtual uint32 Run() override;
	virtual void Stop() override;

private:
	FSocket* Socket = nullptr;
	FRunnableThread* Thread = nullptr;
	int32 BoundPort = 0;
	std::atomic<bool> bStopping { false };
	std::atomic<int32> PendingCount { 0 };
	std::atomic<int32> DroppedNonLoopback { 0 };
	std::atomic<int32> DroppedQueueFull { 0 };
	TQueue<FDatagram, EQueueMode::Spsc> Queue;
};
