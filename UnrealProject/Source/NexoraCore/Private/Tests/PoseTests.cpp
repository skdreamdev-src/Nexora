// Copyright Nexora project. Tests for the pose stream, the live arms and the graphics levels.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/NexoraPlayerArms.h"
#include "Settings/NexoraGraphicsSubsystem.h"
#include "Tracking/PlayerPose.h"

namespace NexoraPoseTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	TArray<uint8> Bytes(const FString& Text)
	{
		const FTCHARToUTF8 C(*Text);
		return TArray<uint8>(reinterpret_cast<const uint8*>(C.Get()), C.Length());
	}

	FString Message(const FString& Extra, const TCHAR* State = TEXT("ok"))
	{
		return FString::Printf(TEXT("{\"v\":1,\"k\":\"pose\",\"sid\":\"session01\",\"seq\":7,\"t\":1234,\"lat\":40,\"st\":\"%s\",\"hint\":\"\",\"cam\":0,\"fps\":29.5,\"hd\":[0.5,0.1,-0.2]%s}"), State, *Extra);
	}

	FNexoraArmPose Arm(const FVector& Upper, const FVector& Fore)
	{
		FNexoraArmPose A;
		A.bValid = true;
		A.Upper = Upper.GetSafeNormal();
		A.Fore = Fore.GetSafeNormal();
		A.Confidence = 1.f;
		return A;
	}
}

using namespace NexoraPoseTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraPoseParseTest, "Nexora.Pose.Parse", NexoraPoseTest::Flags)
bool FNexoraPoseParseTest::RunTest(const FString& Parameters)
{
	FNexoraPlayerPose P;
	FString Error;
	// The player's right arm straight out to the right, forearm pointing at the camera.
	TestTrue(TEXT("valid message"), NexoraPose::Parse(Bytes(Message(TEXT(",\"ar\":[1,0,0,0,0,1,0.9],\"fig\":[0.5,0.2,1,0.4,0.4,1,0.6,0.4,1,0.3,0.6,1,0.7,0.6,1,0.2,0.8,1,0.8,0.8,1,0.45,0.9,0.2,0.55,0.9,0.2]"))), P, Error));
	TestTrue(TEXT("state"), P.State == ENexoraPoseState::Ok);
	TestTrue(TEXT("right arm only"), P.Arms[1].bValid && !P.Arms[0].bValid);
	TestTrue(TEXT("right is +Y"), P.Arms[1].Upper.Equals(FVector(0, 1, 0), 1e-6));
	TestTrue(TEXT("towards the camera is ahead (+X)"), P.Arms[1].Fore.Equals(FVector(1, 0, 0), 1e-6));
	TestTrue(TEXT("head: right, up, away"), P.Head.Equals(FVector(-0.2, 0.5, 0.1), 1e-6));
	TestEqual(TEXT("figure"), P.Figure.Num(), NexoraPose::FigurePoints);
	TestEqual(TEXT("sequence"), P.Seq, static_cast<int64>(7));

	const FString Bad[] = {
		TEXT(""), TEXT("{}"), TEXT("[1]"), TEXT("not json"),
		Message(TEXT(",\"al\":[1,0,0,0,0,1]")),              // six numbers
		Message(TEXT(",\"al\":[2,0,0,0,0,1,1]")),            // not a unit vector
		Message(TEXT(",\"al\":[0.1,0,0,0,0,1,1]")),
		Message(TEXT(",\"al\":\"left\"")),
		Message(TEXT(",\"fig\":[1,2,3]")),
		Message(TEXT(""), TEXT("flying")),
		Message(TEXT("")).Replace(TEXT("\"v\":1"), TEXT("\"v\":2")),
		Message(TEXT("")).Replace(TEXT("pose"), TEXT("event")),
		Message(TEXT("")).Replace(TEXT("session01"), TEXT("x")),
		Message(TEXT("")).Replace(TEXT("\"seq\":7"), TEXT("\"seq\":-1")),
		Message(TEXT("")).Replace(TEXT("[0.5,0.1,-0.2]"), TEXT("[0.5,1e99,-0.2]")),
		Message(FString::Printf(TEXT(",\"pad\":\"%s\""), *FString::ChrN(1100, TEXT('x')))), // too big
	};
	for (const FString& B : Bad)
	{
		TestFalse(FString::Printf(TEXT("rejected: %s"), *B.Left(60)), NexoraPose::Parse(Bytes(B), P, Error));
	}
	TestTrue(TEXT("status without a person"), NexoraPose::Parse(Bytes(Message(TEXT(""), TEXT("no_camera"))), P, Error) && !P.HasPerson());
	TestFalse(TEXT("a missing camera is explained"), NexoraPose::HintText(P).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraPoseSwapTest, "Nexora.Pose.SwapSides", NexoraPoseTest::Flags)
bool FNexoraPoseSwapTest::RunTest(const FString& Parameters)
{
	FNexoraPlayerPose P;
	P.Arms[0] = Arm(FVector(0, -1, 0), FVector(1, 0, 0));
	P.Head = FVector(0, 0.4, 0);
	for (int32 I = 0; I < NexoraPose::FigurePoints; ++I) P.Figure.Add(FVector(0.1 * I, 0.5, 1));
	P.SwapSides();
	TestTrue(TEXT("the left arm becomes the right one, mirrored"), P.Arms[1].bValid && !P.Arms[0].bValid && P.Arms[1].Upper.Equals(FVector(0, 1, 0)));
	TestTrue(TEXT("forward stays forward"), P.Arms[1].Fore.Equals(FVector(1, 0, 0)));
	TestEqual(TEXT("leaning is mirrored"), P.Head.Y, -0.4);
	TestEqual(TEXT("figure: the nose stays, mirrored"), P.Figure[0].X, 1.0);
	TestEqual(TEXT("figure: shoulders swapped"), P.Figure[1].X, 0.8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraArmMapTest, "Nexora.Pose.ArmsFollow", NexoraPoseTest::Flags)
bool FNexoraArmMapTest::RunTest(const FString& Parameters)
{
	FVector Elbow;
	for (int32 Hand = 0; Hand < 2; ++Hand)
	{
		const double Side = Hand == 0 ? -1.0 : 1.0;
		const FVector Down = FNexoraPlayerArms::MapArm(Arm(FVector(0, 0, -1), FVector(0.2, 0, -1)), Hand, Elbow);
		const FVector Up = FNexoraPlayerArms::MapArm(Arm(FVector(0.3, 0, 1), FVector(0.2, 0, 1)), Hand, Elbow);
		const FVector Out = FNexoraPlayerArms::MapArm(Arm(FVector(0.2, Side, 0), FVector(0.2, Side, 0)), Hand, Elbow);
		const FVector Ahead = FNexoraPlayerArms::MapArm(Arm(FVector(1, 0, 0.1), FVector(1, 0, 0.1)), Hand, Elbow);
		const FVector Guard = FNexoraPlayerArms::MapArm(Arm(FVector(0.6, -0.1 * Side, -0.7), FVector(0.1, -0.3 * Side, 1)), Hand, Elbow);
		TestTrue(TEXT("raised above lowered"), Up.Z > Down.Z + 20.0);
		TestTrue(TEXT("out to its own side"), Out.Y * Side > Ahead.Y * Side + 15.0);
		TestTrue(TEXT("each glove on its own side"), Ahead.Y * Side > 0.0 && Guard.Y * Side > 0.0);
		TestTrue(TEXT("a punch reaches well past a guard"), Ahead.X > Guard.X + 20.0);
		for (const FVector& G : { Down, Up, Out, Ahead, Guard })
		{
			TestTrue(TEXT("stays in view"), FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(G.Y, G.X))) < 43.0
				&& FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(G.Z, G.Size2D()))) < 27.0 && G.X > 25.0);
		}
	}
	// Small movements of the hand are small movements of the glove (no jumps anywhere).
	FVector Last = FVector::ZeroVector;
	for (int32 I = 0; I <= 180; ++I)
	{
		const float A = FMath::DegreesToRadians(static_cast<float>(I));
		const FVector D(0.3 + 0.6 * FMath::Sin(A), 0.4 * FMath::Cos(A * 2.f), -FMath::Cos(A));
		const FVector G = FNexoraPlayerArms::MapArm(Arm(D, D), 1, Elbow);
		TestTrue(TEXT("continuous"), I == 0 || FVector::Dist(G, Last) < 4.5);
		Last = G;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraGraphicsTest, "Nexora.Graphics.Levels", NexoraPoseTest::Flags)
bool FNexoraGraphicsTest::RunTest(const FString& Parameters)
{
	using G = UNexoraGraphicsSubsystem;
	TestEqual(TEXT("integrated Intel"), G::GuessLevel(TEXT("Intel(R) UHD Graphics 630"), false, 128), 0);
	TestEqual(TEXT("integrated by flag"), G::GuessLevel(TEXT("AMD Radeon(TM) Graphics"), true, 2048), 0);
	TestEqual(TEXT("remote desktop"), G::GuessLevel(TEXT("Microsoft Remote Display Adapter"), false, 8192), 0);
	TestEqual(TEXT("small card"), G::GuessLevel(TEXT("NVIDIA GeForce GTX 1050"), false, 2048), 1);
	TestEqual(TEXT("middle card"), G::GuessLevel(TEXT("NVIDIA GeForce RTX 2060"), false, 6144), 2);
	TestEqual(TEXT("big card"), G::GuessLevel(TEXT("NVIDIA GeForce RTX 4070"), false, 12288), 3);
	TestEqual(TEXT("slow: down"), G::Judge(40.f, 38.f, 2, 3), -1);
	TestEqual(TEXT("slow at the bottom is still reported"), G::Judge(40.f, 38.f, 0, 3), -1);
	TestEqual(TEXT("smooth: stay"), G::Judge(16.7f, 12.f, 1, 3), 0);
	TestEqual(TEXT("plenty of headroom: up"), G::Judge(16.7f, 5.f, 1, 3), 1);
	TestEqual(TEXT("never above what was too slow before"), G::Judge(16.7f, 5.f, 1, 1), 0);
	return true;
}

#endif
