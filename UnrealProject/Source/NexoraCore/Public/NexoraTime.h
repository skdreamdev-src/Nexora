// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace NexoraTime
{
	/**
	 * The engine's frame clock, for anything the player watches (subtitles, barks, flashes).
	 * In normal play it is wall-clock time sampled once per frame. With -UseFixedTimeStep -FPS=N
	 * (frame-by-frame video capture with -dumpmovie) it advances one fixed step per frame, so
	 * on-screen durations stay right however slowly the frames render.
	 * Network timestamps (tracker datagrams, voice link) stay on FPlatformTime::Seconds: they
	 * are stamped on other threads and compared with each other.
	 */
	inline double Now()
	{
		return FApp::GetCurrentTime();
	}

	/**
	 * -NexoraCueLog: log every sound the game starts with its engine frame number, so the
	 * soundtrack of a frame-by-frame capture can be rebuilt in sync (Documentation/Video).
	 */
	inline bool CueLogEnabled()
	{
		static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("NexoraCueLog"));
		return bEnabled;
	}
}
