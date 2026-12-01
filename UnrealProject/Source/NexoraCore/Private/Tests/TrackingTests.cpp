// Copyright Nexora project. Tests for the webcam tracking receiver (Tracking Event Protocol v1).
// Run: Scripts\run_tests.ps1, or in the editor Session Frontend > Automation, filter "Nexora".
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Common/UdpSocketBuilder.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IPAddress.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Tracking/TrackingProtocol.h"
#include "Tracking/TrackingReceiver.h"
#include "Tracking/TrackingUdpListener.h"

namespace NexoraTrackingTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	TArray<uint8> Utf8(const FString& Text)
	{
		const FTCHARToUTF8 Converted(*Text);
		return TArray<uint8>(reinterpret_cast<const uint8*>(Converted.Get()), Converted.Length());
	}

	/** A valid message; Extra is appended inside the object (start it with a comma). */
	TArray<uint8> Message(const TCHAR* Event, int64 Seq, const TCHAR* Session = TEXT("sessionAA"), const FString& Extra = FString())
	{
		return Utf8(FString::Printf(
			TEXT("{\"schema_version\":1,\"event\":\"%s\",\"confidence\":%s,\"timestamp_ms\":%lld,\"seq\":%lld,\"session_id\":\"%s\",\"source\":\"synthetic\"%s}"),
			Event, FCString::Strcmp(Event, TEXT("LEFT_PUNCH")) == 0 || FCString::Strcmp(Event, TEXT("RIGHT_PUNCH")) == 0 ? TEXT("0.9") : TEXT("1.0"),
			Seq * 10, Seq, Session, *Extra));
	}

	TArray<uint8> Heartbeat(int64 Seq, bool bGuard, bool bTracking, bool bCalibrated, const TCHAR* Session = TEXT("sessionAA"))
	{
		return Message(TEXT("HEARTBEAT"), Seq, Session, FString::Printf(TEXT(",\"guard_active\":%s,\"tracking_ok\":%s,\"calibrated\":%s"),
			bGuard ? TEXT("true") : TEXT("false"), bTracking ? TEXT("true") : TEXT("false"), bCalibrated ? TEXT("true") : TEXT("false")));
	}

	bool HexToBytes(const FString& Hex, TArray<uint8>& Out)
	{
		if (Hex.Len() % 2 != 0)
		{
			return false;
		}
		Out.Reset(Hex.Len() / 2);
		for (int32 I = 0; I < Hex.Len(); I += 2)
		{
			const int32 Hi = FChar::IsHexDigit(Hex[I]) ? FParse::HexDigit(Hex[I]) : -1;
			const int32 Lo = FChar::IsHexDigit(Hex[I + 1]) ? FParse::HexDigit(Hex[I + 1]) : -1;
			if (Hi < 0 || Lo < 0)
			{
				return false;
			}
			Out.Add(static_cast<uint8>(Hi * 16 + Lo));
		}
		return true;
	}

	FString VectorsPath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../Documentation/Technical/Tracking_Protocol_v1_Vectors.json"));
	}
}

using namespace NexoraTrackingTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingVectorsTest, "Nexora.Tracking.Protocol.ConformanceVectors", NexoraTrackingTest::Flags)
bool FNexoraTrackingVectorsTest::RunTest(const FString& Parameters)
{
	// The same file is checked against the Python validator (MotionTracking/tests/test_protocol_vectors.py),
	// so the tracker and the game agree on every datagram in it.
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *VectorsPath()))
	{
		AddError(FString::Printf(TEXT("cannot read %s"), *VectorsPath()));
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		AddError(TEXT("vectors file is not valid JSON"));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Vectors = nullptr;
	if (!Root->TryGetArrayField(TEXT("vectors"), Vectors) || !Vectors)
	{
		AddError(TEXT("vectors file has no 'vectors' array"));
		return false;
	}
	int32 Valid = 0, Invalid = 0;
	for (const TSharedPtr<FJsonValue>& Entry : *Vectors)
	{
		const TSharedPtr<FJsonObject> V = Entry->AsObject();
		const FString Name = V->GetStringField(TEXT("name"));
		const bool bExpected = V->GetBoolField(TEXT("valid"));
		TArray<uint8> Payload;
		if (!HexToBytes(V->GetStringField(TEXT("payload_hex")), Payload))
		{
			AddError(FString::Printf(TEXT("%s: bad payload_hex"), *Name));
			continue;
		}
		FTrackingMessage Message;
		FString Error;
		const bool bActual = NexoraTracking::ParseDatagram(Payload, Message, Error);
		if (bActual != bExpected)
		{
			AddError(FString::Printf(TEXT("%s: expected %s, got %s (%s)"), *Name,
				bExpected ? TEXT("accept") : TEXT("reject"), bActual ? TEXT("accept") : TEXT("reject"), *Error));
		}
		if (!bActual && Error.IsEmpty())
		{
			AddError(FString::Printf(TEXT("%s: rejected without a reason"), *Name));
		}
		(bExpected ? Valid : Invalid) += 1;
	}
	TestTrue(TEXT("at least 100 vectors"), Vectors->Num() >= 100);
	TestTrue(TEXT("vectors cover accept and reject"), Valid >= 30 && Invalid >= 60);
	AddInfo(FString::Printf(TEXT("checked %d vectors (%d valid, %d invalid)"), Vectors->Num(), Valid, Invalid));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingDocExamplesTest, "Nexora.Tracking.Protocol.ParsesDocExamples", NexoraTrackingTest::Flags)
bool FNexoraTrackingDocExamplesTest::RunTest(const FString& Parameters)
{
	FTrackingMessage M;
	FString Error;
	TestTrue(TEXT("punch example accepted"), NexoraTracking::ParseDatagram(Utf8(TEXT(
		"{\"schema_version\":1,\"event\":\"LEFT_PUNCH\",\"confidence\":0.87,\"timestamp_ms\":123456,\"seq\":42,"
		"\"session_id\":\"k3J9xQ2b\",\"source\":\"webcam\",\"capture_latency_ms\":38}")), M, Error));
	TestEqual(TEXT("event"), M.Event, ETrackingEventType::LeftPunch);
	TestEqual(TEXT("confidence"), M.Confidence, 0.87f);
	TestEqual(TEXT("timestamp"), M.TimestampMs, static_cast<int64>(123456));
	TestEqual(TEXT("seq"), M.Seq, static_cast<int64>(42));
	TestEqual(TEXT("session"), M.SessionId, FString(TEXT("k3J9xQ2b")));
	TestEqual(TEXT("source"), M.Source, ETrackingSource::Webcam);
	TestEqual(TEXT("latency"), M.CaptureLatencyMs, 38);

	TestTrue(TEXT("heartbeat example accepted"), NexoraTracking::ParseDatagram(Utf8(TEXT(
		"{\"schema_version\":1,\"event\":\"HEARTBEAT\",\"confidence\":1.0,\"timestamp_ms\":123500,\"seq\":43,"
		"\"session_id\":\"k3J9xQ2b\",\"source\":\"webcam\",\"guard_active\":true,\"tracking_ok\":true,\"calibrated\":false}")), M, Error));
	TestEqual(TEXT("heartbeat event"), M.Event, ETrackingEventType::Heartbeat);
	TestTrue(TEXT("guard"), M.bGuardActive);
	TestTrue(TEXT("tracking"), M.bTrackingOk);
	TestFalse(TEXT("calibrated"), M.bCalibrated);
	TestEqual(TEXT("no latency field"), M.CaptureLatencyMs, -1);

	TestTrue(TEXT("action events"), NexoraTracking::IsActionEvent(ETrackingEventType::GuardOn) && !NexoraTracking::IsActionEvent(ETrackingEventType::GuardOff));
	TestEqual(TEXT("wire name"), FString(NexoraTracking::EventName(ETrackingEventType::TrackingRestored)), FString(TEXT("TRACKING_RESTORED")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingSessionsTest, "Nexora.Tracking.Receiver.SessionsAndSequence", NexoraTrackingTest::Flags)
bool FNexoraTrackingSessionsTest::RunTest(const FString& Parameters)
{
	FTrackingReceiver R;
	FTrackingReceiveOutcome O = R.Receive(Message(TEXT("LEFT_PUNCH"), 0, TEXT("sessionAA")), 0.0);
	TestTrue(TEXT("first message accepted"), O.IsAccepted());
	TestTrue(TEXT("first message starts a session"), O.bNewSession);
	TestTrue(TEXT("seq 1 accepted"), R.Receive(Message(TEXT("RIGHT_PUNCH"), 1, TEXT("sessionAA")), 0.1).IsAccepted());
	TestEqual(TEXT("duplicate seq dropped"), R.Receive(Message(TEXT("RIGHT_PUNCH"), 1, TEXT("sessionAA")), 0.2).Verdict, ETrackingVerdict::StaleSeq);
	TestEqual(TEXT("older seq dropped"), R.Receive(Message(TEXT("LEFT_PUNCH"), 0, TEXT("sessionAA")), 0.2).Verdict, ETrackingVerdict::StaleSeq);
	TestTrue(TEXT("gap in seq is fine"), R.Receive(Message(TEXT("LEFT_PUNCH"), 5, TEXT("sessionAA")), 0.3).IsAccepted());

	// Tracker restart: a new session id resets seq tracking and retires the old id.
	O = R.Receive(Message(TEXT("GUARD_ON"), 0, TEXT("sessionBB")), 1.0);
	TestTrue(TEXT("new session accepted at seq 0"), O.IsAccepted() && O.bNewSession);
	TestEqual(TEXT("late packet from the old process dropped"), R.Receive(Message(TEXT("LEFT_PUNCH"), 6, TEXT("sessionAA")), 1.1).Verdict, ETrackingVerdict::RetiredSession);
	TestEqual(TEXT("session"), R.GetState().SessionId, FString(TEXT("sessionBB")));

	// At least 4 retired ids are kept; the oldest falls out after that.
	const TCHAR* Later[] = { TEXT("sessionCC"), TEXT("sessionDD"), TEXT("sessionEE"), TEXT("sessionFF") };
	double T = 2.0;
	for (const TCHAR* Id : Later)
	{
		TestTrue(FString::Printf(TEXT("%s accepted"), Id), R.Receive(Message(TEXT("HEARTBEAT"), 0, Id, TEXT(",\"guard_active\":false,\"tracking_ok\":true,\"calibrated\":true")), T += 0.1).IsAccepted());
	}
	TestEqual(TEXT("four retired ids kept"), R.GetRetiredSessions().Num(), 4);
	TestEqual(TEXT("sessionBB still retired"), R.Receive(Message(TEXT("LEFT_PUNCH"), 9, TEXT("sessionBB")), T += 0.1).Verdict, ETrackingVerdict::RetiredSession);
	TestTrue(TEXT("sessionAA no longer retired"), R.Receive(Message(TEXT("LEFT_PUNCH"), 9, TEXT("sessionAA")), T += 0.1).IsAccepted());

	const FTrackingReceiverStats& S = R.GetStats();
	TestEqual(TEXT("stale count"), S.StaleSeq, 2);
	TestEqual(TEXT("retired count"), S.RetiredSession, 2);
	TestEqual(TEXT("sessions"), S.Sessions, 7);
	TestEqual(TEXT("received = sum of verdicts"), S.Received, S.Accepted + S.Rejected + S.RetiredSession + S.StaleSeq + S.RateLimited + S.Flooded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingRateLimitTest, "Nexora.Tracking.Receiver.RateLimits", NexoraTrackingTest::Flags)
bool FNexoraTrackingRateLimitTest::RunTest(const FString& Parameters)
{
	FTrackingReceiver R;
	int64 Seq = 0;
	for (int32 I = 0; I < 60; ++I)
	{
		TestTrue(TEXT("first 60 actions accepted"), R.Receive(Message(TEXT("LEFT_PUNCH"), Seq++), I * 0.01).IsAccepted());
	}
	TestEqual(TEXT("61st action in a second is limited"), R.Receive(Message(TEXT("RIGHT_PUNCH"), Seq++), 0.6).Verdict, ETrackingVerdict::RateLimited);
	TestTrue(TEXT("state events are never action-limited"), R.Receive(Message(TEXT("GUARD_OFF"), Seq++), 0.61).IsAccepted());
	TestTrue(TEXT("heartbeats are never action-limited"), R.Receive(Heartbeat(Seq++, false, true, true), 0.62).IsAccepted());
	TestTrue(TEXT("window rolls after one second"), R.Receive(Message(TEXT("LEFT_PUNCH"), Seq++), 1.0).IsAccepted());
	TestEqual(TEXT("rate limited count"), R.GetStats().RateLimited, 1);

	// Flood guard: 200 datagrams of any kind per rolling second.
	FTrackingReceiver F;
	Seq = 0;
	for (int32 I = 0; I < 200; ++I)
	{
		TestTrue(TEXT("first 200 datagrams accepted"), F.Receive(Heartbeat(Seq++, false, true, true), I * 0.001).IsAccepted());
	}
	TestEqual(TEXT("201st datagram flooded"), F.Receive(Heartbeat(Seq++, false, true, true), 0.5).Verdict, ETrackingVerdict::Flooded);
	TestTrue(TEXT("accepted again once the window rolls"), F.Receive(Heartbeat(Seq++, false, true, true), 1.0005).IsAccepted());
	TestEqual(TEXT("flooded count"), F.GetStats().Flooded, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingStateTest, "Nexora.Tracking.Receiver.HeartbeatReconcilesState", NexoraTrackingTest::Flags)
bool FNexoraTrackingStateTest::RunTest(const FString& Parameters)
{
	FTrackingReceiver R;
	TestEqual(TEXT("guard unknown at start"), R.GetState().Guard, ETrackingTriState::Unknown);
	FTrackingReceiveOutcome O = R.Receive(Heartbeat(0, false, true, false), 0.0);
	TestEqual(TEXT("first heartbeat corrects nothing"), static_cast<int32>(O.CorrectedMask), 0);
	TestEqual(TEXT("tracking from heartbeat"), R.GetState().TrackingOk, ETrackingTriState::Yes);

	R.Receive(Message(TEXT("CALIBRATED"), 1), 0.1);
	R.Receive(Message(TEXT("GUARD_ON"), 2), 0.2);
	TestEqual(TEXT("guard on"), R.GetState().Guard, ETrackingTriState::Yes);
	TestEqual(TEXT("calibrated"), R.GetState().Calibrated, ETrackingTriState::Yes);

	// GUARD_OFF (seq 3) was lost; the next heartbeat carries guard_active=false.
	O = R.Receive(Heartbeat(4, false, true, true), 0.5);
	TestEqual(TEXT("heartbeat corrected guard only"), static_cast<int32>(O.CorrectedMask), 1);
	TestEqual(TEXT("guard healed"), R.GetState().Guard, ETrackingTriState::No);
	TestEqual(TEXT("one correction counted"), R.GetStats().StateCorrections, 1);

	R.Receive(Message(TEXT("GUARD_ON"), 5), 0.6);
	R.Receive(Message(TEXT("TRACKING_LOST"), 6), 0.7);
	TestEqual(TEXT("tracking lost clears guard"), R.GetState().Guard, ETrackingTriState::No);
	TestEqual(TEXT("tracking lost"), R.GetState().TrackingOk, ETrackingTriState::No);
	R.Receive(Message(TEXT("TRACKING_RESTORED"), 7), 0.8);
	TestEqual(TEXT("tracking restored"), R.GetState().TrackingOk, ETrackingTriState::Yes);

	// A new session starts with unknown state.
	R.Receive(Message(TEXT("LEFT_PUNCH"), 0, TEXT("sessionZZ")), 1.0);
	TestEqual(TEXT("new session: calibration unknown"), R.GetState().Calibrated, ETrackingTriState::Unknown);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingConnectionTest, "Nexora.Tracking.Receiver.ConnectionTimeout", NexoraTrackingTest::Flags)
bool FNexoraTrackingConnectionTest::RunTest(const FString& Parameters)
{
	FTrackingReceiver R;
	TestFalse(TEXT("disconnected before any message"), R.UpdateConnection(0.0));
	TestEqual(TEXT("invalid datagram rejected"), R.Receive(Utf8(TEXT("{\"event\":\"LEFT_PUNCH\"}")), 0.0).Verdict, ETrackingVerdict::Rejected);
	TestFalse(TEXT("invalid datagrams do not connect"), R.UpdateConnection(0.0));

	R.Receive(Message(TEXT("GUARD_ON"), 0), 10.0);
	TestTrue(TEXT("connected after a valid message"), R.UpdateConnection(10.0));
	TestTrue(TEXT("still connected at exactly 2 s"), R.UpdateConnection(12.0));
	TestEqual(TEXT("guard still on while connected"), R.GetState().Guard, ETrackingTriState::Yes);
	TestFalse(TEXT("disconnected after 2 s of silence"), R.UpdateConnection(12.01));
	TestEqual(TEXT("disconnect clears guard"), R.GetState().Guard, ETrackingTriState::No);

	R.Receive(Heartbeat(1, false, true, true), 20.0);
	TestTrue(TEXT("reconnects on the next message"), R.UpdateConnection(20.0));
	TestEqual(TEXT("rejected count"), R.GetStats().Rejected, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTrackingSocketTest, "Nexora.Tracking.Socket.LoopbackDelivery", NexoraTrackingTest::Flags)
bool FNexoraTrackingSocketTest::RunTest(const FString& Parameters)
{
	FString Error;
	{
		FTrackingUdpListener Refused;
		TestFalse(TEXT("wildcard address refused"), Refused.Start(TEXT("0.0.0.0"), 0, Error));
		TestFalse(TEXT("LAN address refused"), Refused.Start(TEXT("192.168.1.10"), 0, Error));
		TestFalse(TEXT("garbage host refused"), Refused.Start(TEXT("not-an-ip"), 0, Error));
	}

	FTrackingUdpListener Listener;
	if (!Listener.Start(TEXT("localhost"), 0, Error))
	{
		AddError(FString::Printf(TEXT("could not listen on loopback: %s"), *Error));
		return false;
	}
	const int32 Port = Listener.GetBoundPort();
	TestTrue(TEXT("bound to a real port"), Port > 0);
	{
		FTrackingUdpListener Second;
		TestFalse(TEXT("port is not shared with a second receiver"), Second.Start(TEXT("127.0.0.1"), Port, Error));
	}

	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FSocket* Sender = FUdpSocketBuilder(TEXT("NexoraTrackingTestSender")).AsNonBlocking().Build();
	if (!Sender)
	{
		AddError(TEXT("could not create a sender socket"));
		return false;
	}
	TSharedRef<FInternetAddr> To = Sockets->CreateInternetAddr();
	To->SetIp(0x7F000001u);
	To->SetPort(Port);

	TArray<TArray<uint8>> Payloads;
	Payloads.Add(Message(TEXT("LEFT_PUNCH"), 0, TEXT("socketAAA")));
	Payloads.Add(Heartbeat(1, true, true, true, TEXT("socketAAA")));
	TArray<uint8> Oversize = Utf8(TEXT("{\"pad\":\"") + FString::ChrN(2000, 'x') + TEXT("\"}"));
	Payloads.Add(Oversize);
	for (const TArray<uint8>& P : Payloads)
	{
		int32 Sent = 0;
		TestTrue(TEXT("sent"), Sender->SendTo(P.GetData(), P.Num(), Sent, *To) && Sent == P.Num());
	}

	TArray<FTrackingUdpListener::FDatagram> Got;
	const double Deadline = FPlatformTime::Seconds() + 3.0;
	while (Got.Num() < Payloads.Num() && FPlatformTime::Seconds() < Deadline)
	{
		Listener.Drain(Got);
		FPlatformProcess::Sleep(0.005f);
	}
	Sender->Close();
	Sockets->DestroySocket(Sender);
	Listener.Shutdown();

	if (!TestEqual(TEXT("all datagrams delivered"), Got.Num(), Payloads.Num()))
	{
		return false;
	}
	TestEqual(TEXT("in order"), Got[0].Bytes, Payloads[0]);
	TestEqual(TEXT("oversize size recorded"), Got[2].OriginalSize, Oversize.Num());
	TestEqual(TEXT("oversize copy capped at 1025 bytes"), Got[2].Bytes.Num(), NexoraTracking::MaxDatagramBytes + 1);
	TestTrue(TEXT("arrival stamped"), Got[0].ArrivalSeconds > 0.0 && Got[2].ArrivalSeconds >= Got[0].ArrivalSeconds);

	FTrackingReceiver R;
	TestTrue(TEXT("punch accepted"), R.Receive(Got[0].Bytes, Got[0].ArrivalSeconds).IsAccepted());
	TestTrue(TEXT("heartbeat accepted"), R.Receive(Got[1].Bytes, Got[1].ArrivalSeconds).IsAccepted());
	TestEqual(TEXT("oversize rejected"), R.Receive(Got[2].Bytes, Got[2].ArrivalSeconds).Verdict, ETrackingVerdict::Rejected);
	TestEqual(TEXT("guard from the heartbeat"), R.GetState().Guard, ETrackingTriState::Yes);
	TestEqual(TEXT("nothing dropped by the listener"), Listener.GetDroppedNonLoopback() + Listener.GetDroppedQueueFull(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
