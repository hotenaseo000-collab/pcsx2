// SPDX-FileCopyrightText: 2026
// SPDX-License-Identifier: GPL-3.0+

// TEMPORARY — Phase 0 measurement spike for the TAStudio port.
// Not part of any design and not for upstream. Answers one question: what does
// SaveState_DownloadState() actually cost on the target machine, and how much
// of that is the GS-thread portion (MTGS::Freeze())?
//
// Enable with environment variable PCSX2_TIMING_PROBE (any value), e.g.:
//   PCSX2_TIMING_PROBE=1 ./pcsx2-qt
// Disabled: one cached boolean branch per call site, no output.
//
// Isolation / revert: this single file plus two tiny call sites marked
// "// [TimingProbe]" in SaveState.cpp and MTGS.cpp. To revert, delete those
// three hunks. No other code is touched, no behaviour changes either way.
//
// Output per capture (all captures are logged, median/worst are computed over
// every capture since process start):
//   [TimingProbe] capture #N total=...ms (median=... worst=...) | GS-thread Freeze=...ms (median=... worst=...)

#pragma once

#include "common/Console.h"
#include "common/Timer.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace SaveStateTimingProbe
{
inline bool IsEnabled()
{
	static const bool enabled = std::getenv("PCSX2_TIMING_PROBE") != nullptr;
	return enabled;
}

struct Stats
{
	std::vector<double> samples_ms;

	void Add(double ms, double* median_out, double* worst_out)
	{
		samples_ms.push_back(ms);
		std::vector<double> sorted(samples_ms.begin(), samples_ms.end());
		std::sort(sorted.begin(), sorted.end());
		*median_out = sorted[sorted.size() / 2];
		*worst_out = sorted.back();
	}
};

inline Stats& TotalStats()
{
	static Stats s;
	return s;
}
inline Stats& GSStats()
{
	static Stats s;
	return s;
}

// Set while inside SaveState_DownloadState() so a nested MTGS::Freeze() can
// attribute its elapsed time to the enclosing capture instead of logging a
// standalone line.
inline bool& InDownloadState()
{
	static bool v = false;
	return v;
}
inline double& GSAccumMs()
{
	static double v = 0.0;
	return v;
}

// RAII scope for SaveState_DownloadState(). Runs on every exit path (success,
// FreezeBios/FreezeInternals failure, entry FreezeOut failure).
struct DownloadStateScope
{
	Common::Timer timer;
	bool active;

	DownloadStateScope()
		: timer(Common::Timer(Common::Timer::GetCurrentValue())), active(IsEnabled())
	{
		if (active)
		{
			InDownloadState() = true;
			GSAccumMs() = 0.0;
		}
	}

	~DownloadStateScope()
	{
		if (!active)
			return;

		const double total_ms = Common::Timer::ConvertValueToMilliseconds(Common::Timer::GetCurrentValue() - timer.GetStartValue());
		InDownloadState() = false;

		double total_median, total_worst, gs_median, gs_worst;
		TotalStats().Add(total_ms, &total_median, &total_worst);
		GSStats().Add(GSAccumMs(), &gs_median, &gs_worst);

		Console.WriteLnFmt(Color_StrongCyan,
			"[TimingProbe] capture #{} total={:.2f}ms (median={:.2f} worst={:.2f} ms over {} captures) | GS-thread Freeze={:.2f}ms (median={:.2f} worst={:.2f})",
			TotalStats().samples_ms.size(), total_ms, total_median, total_worst, TotalStats().samples_ms.size(),
			GSAccumMs(), gs_median, gs_worst);
	}
};

// RAII scope for MTGS::Freeze(). When nested inside a DownloadState capture,
// accumulates into GSAccumMs(); otherwise logs a standalone line.
struct FreezeScope
{
	Common::Timer timer;
	bool active;

	FreezeScope()
		: timer(Common::Timer(Common::Timer::GetCurrentValue())), active(IsEnabled())
	{
	}

	~FreezeScope()
	{
		if (!active)
			return;

		const double ms = Common::Timer::ConvertValueToMilliseconds(Common::Timer::GetCurrentValue() - timer.GetStartValue());
		if (InDownloadState())
		{
			GSAccumMs() += ms;
		}
		else
		{
			Console.WriteLnFmt(Color_StrongCyan, "[TimingProbe] MTGS::Freeze() outside DownloadState: {:.2f} ms", ms);
		}
	}
};

} // namespace SaveStateTimingProbe
