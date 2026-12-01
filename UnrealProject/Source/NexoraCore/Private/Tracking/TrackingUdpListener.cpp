// Copyright Nexora project.
#include "Tracking/TrackingUdpListener.h"

#include "Common/UdpSocketBuilder.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/RunnableThread.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "IPAddress.h"
#include "NexoraLog.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Tracking/TrackingProtocol.h"

FTrackingUdpListener::~FTrackingUdpListener()
{
	Shutdown();
}

bool FTrackingUdpListener::ResolveLoopbackHost(const FString& Host, uint32& OutHostOrderIp, FString& OutError)
{
	FIPv4Address Address;
	const FString Trimmed = Host.TrimStartAndEnd();
	if (Trimmed.Equals(TEXT("localhost"), ESearchCase::IgnoreCase))
	{
		Address = FIPv4Address(127, 0, 0, 1);
	}
	else if (!FIPv4Address::Parse(Trimmed, Address))
	{
		OutError = FString::Printf(TEXT("'%s' is not an IPv4 address"), *Trimmed);
		return false;
	}
	if (!Address.IsLoopbackAddress())
	{
		OutError = FString::Printf(TEXT("refusing to listen on %s: only loopback (127.x.x.x) is allowed until the protocol has authentication"), *Address.ToString());
		return false;
	}
	OutHostOrderIp = Address.Value;
	return true;
}

bool FTrackingUdpListener::Start(const FString& Host, int32 Port, FString& OutError)
{
	Shutdown();
	if (Port < 0 || Port > 65535)
	{
		OutError = FString::Printf(TEXT("port %d is out of range"), Port);
		return false;
	}
	uint32 Ip = 0;
	if (!ResolveLoopbackHost(Host, Ip, OutError))
	{
		return false;
	}
	const FIPv4Endpoint Endpoint(FIPv4Address(Ip), static_cast<uint16>(Port));
	Socket = FUdpSocketBuilder(TEXT("NexoraTrackingReceiver"))
		.AsNonBlocking()
		.BoundToEndpoint(Endpoint)
		.WithReceiveBufferSize(256 * 1024)
		.Build();
	if (!Socket)
	{
		OutError = FString::Printf(TEXT("cannot bind udp://%s (is another program or game instance using the port?)"), *Endpoint.ToString());
		return false;
	}
	BoundPort = Socket->GetPortNo();
	bStopping = false;
	Thread = FRunnableThread::Create(this, TEXT("NexoraTrackingReceiver"), 0, TPri_AboveNormal);
	if (!Thread)
	{
		OutError = TEXT("could not start the receive thread");
		Shutdown();
		return false;
	}
	return true;
}

void FTrackingUdpListener::Shutdown()
{
	bStopping = true;
	if (Thread)
	{
		Thread->WaitForCompletion();
		delete Thread;
		Thread = nullptr;
	}
	if (Socket)
	{
		Socket->Close();
		if (ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
		{
			Sockets->DestroySocket(Socket);
		}
		Socket = nullptr;
	}
	BoundPort = 0;
	FDatagram Discard;
	while (Queue.Dequeue(Discard)) {}
	PendingCount = 0;
}

void FTrackingUdpListener::Stop()
{
	bStopping = true;
}

uint32 FTrackingUdpListener::Run()
{
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets || !Socket)
	{
		return 1;
	}
	TSharedRef<FInternetAddr> From = Sockets->CreateInternetAddr();
	// Larger than any UDP payload, so a datagram is never truncated by the OS (on Windows a
	// short buffer fails with WSAEMSGSIZE); oversize datagrams are rejected by validation.
	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(65536);

	while (!bStopping)
	{
		const double WaitStart = FPlatformTime::Seconds();
		if (!Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(100)))
		{
			if (FPlatformTime::Seconds() - WaitStart < 0.01)
			{
				FPlatformProcess::SleepNoStats(0.05f); // socket error: do not spin
			}
			continue;
		}
		int32 BytesRead = 0;
		while (!bStopping && Socket->RecvFrom(Buffer.GetData(), Buffer.Num(), BytesRead, *From))
		{
			const double Arrival = FPlatformTime::Seconds();
			const TArray<uint8> RawIp = From->GetRawIp();
			if (RawIp.Num() != 4 || RawIp[0] != 127)
			{
				++DroppedNonLoopback;
				continue;
			}
			if (PendingCount.load() >= MaxPending)
			{
				++DroppedQueueFull;
				continue;
			}
			FDatagram Datagram;
			Datagram.OriginalSize = BytesRead;
			Datagram.ArrivalSeconds = Arrival;
			Datagram.Bytes.Append(Buffer.GetData(), FMath::Min(BytesRead, NexoraTracking::MaxDatagramBytes + 1));
			Queue.Enqueue(MoveTemp(Datagram));
			++PendingCount;
		}
	}
	return 0;
}

void FTrackingUdpListener::Drain(TArray<FDatagram>& Out)
{
	FDatagram Datagram;
	while (Queue.Dequeue(Datagram))
	{
		--PendingCount;
		Out.Add(MoveTemp(Datagram));
	}
}
