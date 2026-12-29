// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE file included.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iterator>
#include <mutex>
#include <numeric>
#include <sstream>
#include <string_view>
#include <thread>
#include <fmt/chrono.h>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core_timing.h"
#include "core/perf_stats.h"
#include "video_core/gpu.h"

using namespace std::chrono_literals;
using DoubleSecs = std::chrono::duration<double, std::chrono::seconds::period>;
using std::chrono::duration_cast;
using std::chrono::microseconds;

constexpr double FRAME_LENGTH = 1.0 / SCREEN_REFRESH_RATE;
// Purposefully ignore the first five frames, as there's a significant amount of overhead in
// booting that we shouldn't account for
constexpr std::size_t IgnoreFrames = 5;

namespace Core {

bool PerfStats::game_frames_updated = true;

PerfStats::PerfStats(u64 title_id) : title_id(title_id) {
    const char* opt_in = std::getenv("AZAHAR_YW_QA_FRAME_PROFILE");
    qa_frame_profile_enabled = opt_in && std::string_view{opt_in} == "1";
}

PerfStats::~PerfStats() {
    if (title_id == 0) {
        return;
    }

    const std::string& path = FileUtil::GetUserPath(FileUtil::UserPath::LogDir);
    if (Settings::values.record_frame_times && current_index > IgnoreFrames) {
        const std::time_t t = std::time(nullptr);
        std::ostringstream stream;
        std::copy(perf_history.begin() + IgnoreFrames, perf_history.begin() + current_index,
                  std::ostream_iterator<double>(stream, "\n"));
        // %F Date format expanded is "%Y-%m-%d"
        const std::string filename =
            fmt::format("{}/{:%F-%H-%M}_{:016X}.csv", path, *std::localtime(&t), title_id);
        FileUtil::IOFile file(filename, "w");
        file.WriteString(stream.str());
    }

    if (qa_frame_profile_enabled && !qa_frame_samples.empty()) {
        std::ostringstream stream;
        stream << "system_frame,monotonic_ns,processing_ms,svc_ms,ipc_ms,gsp_cpu_ms,swap_wall_ms,"
                  "remaining_ms\n"
               << std::setprecision(12);
        for (const auto& sample : qa_frame_samples) {
            stream << sample.frame << ',' << sample.monotonic_ns << ',' << sample.processing_ms
                   << ',' << sample.svc_ms << ',' << sample.ipc_ms << ',' << sample.gsp_cpu_ms
                   << ',' << sample.swap_wall_ms << ',' << sample.remaining_ms << '\n';
        }
        FileUtil::IOFile file(fmt::format("{}/qa-frame-profile.csv", path), "w");
        if (!file.WriteString(stream.str())) {
            LOG_WARNING(Core, "Could not write opt-in QA frame profile");
        }
    }
}

void PerfStats::BeginSVCProcessing() {
    start_svc_time = Clock::now();
}

void PerfStats::EndSVCProcessing() {
    accumulated_svc_time += (Clock::now() - start_svc_time);
}

void PerfStats::BeginIPCProcessing() {
    start_ipc_time = Clock::now();
}

void PerfStats::EndIPCProcessing() {
    accumulated_ipc_time += (Clock::now() - start_ipc_time);
}

void PerfStats::BeginGPUProcessing() {
    start_gpu_time = Clock::now();
}

void PerfStats::EndGPUProcessing() {
    accumulated_gpu_time += (Clock::now() - start_gpu_time);
}

void PerfStats::StartSwap() {
    start_swap_time = Clock::now();
}

void PerfStats::EndSwap() {
    accumulated_swap_time += (Clock::now() - start_swap_time);
}

void PerfStats::BeginSystemFrame() {
    std::scoped_lock lock{object_mutex};

    frame_begin = Clock::now();
}

void PerfStats::EndSystemFrame() {
    std::scoped_lock lock{object_mutex};

    auto frame_end = Clock::now();
    const auto frame_time = frame_end - frame_begin;
    if (current_index < perf_history.size()) {
        perf_history[current_index++] =
            std::chrono::duration<double, std::milli>(frame_time).count();
    }
    accumulated_frametime += frame_time;
    last_system_frame_time = frame_time;
    system_frames += 1;

    if (qa_frame_profile_enabled) {
        const auto interval_delta = [](Clock::duration current, Clock::duration previous) {
            // GetAndResetStats resets the cumulative telemetry counters about once per second.
            return current >= previous ? current - previous : current;
        };
        const auto svc_time = interval_delta(accumulated_svc_time, qa_profile_prev_svc_time);
        const auto ipc_time = interval_delta(accumulated_ipc_time, qa_profile_prev_ipc_time);
        const auto gpu_time = interval_delta(accumulated_gpu_time, qa_profile_prev_gpu_time);
        const auto swap_time = interval_delta(accumulated_swap_time, qa_profile_prev_swap_time);
        qa_frame_samples.push_back({
            .frame = qa_frame_index++,
            .monotonic_ns = duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count(),
            .processing_ms = duration_cast<DoubleSecs>(frame_time).count() * 1000.0,
            .svc_ms = duration_cast<DoubleSecs>(svc_time).count() * 1000.0,
            .ipc_ms = duration_cast<DoubleSecs>(ipc_time).count() * 1000.0,
            .gsp_cpu_ms = duration_cast<DoubleSecs>(gpu_time).count() * 1000.0,
            .swap_wall_ms = duration_cast<DoubleSecs>(swap_time).count() * 1000.0,
            .remaining_ms =
                duration_cast<DoubleSecs>(frame_time - svc_time - ipc_time - gpu_time - swap_time)
                    .count() *
                1000.0,
        });
        qa_profile_prev_svc_time = accumulated_svc_time;
        qa_profile_prev_ipc_time = accumulated_ipc_time;
        qa_profile_prev_gpu_time = accumulated_gpu_time;
        qa_profile_prev_swap_time = accumulated_swap_time;
    }

    // TODO: Track previous frame times in a less stupid way. -OS
    previous_previous_frame_length = previous_frame_length;

    previous_frame_length = frame_end - previous_frame_end;
    previous_frame_end = frame_end;
}

void PerfStats::EndGameFrame() {
    std::scoped_lock lock{object_mutex};

    game_frames += 1;
    PerfStats::game_frames_updated = true;
}

double PerfStats::GetMeanFrametime() const {
    std::scoped_lock lock{object_mutex};

    if (current_index <= IgnoreFrames) {
        return 0;
    }

    const double sum = std::accumulate(perf_history.begin() + IgnoreFrames,
                                       perf_history.begin() + current_index, 0.0);
    return sum / static_cast<double>(current_index - IgnoreFrames);
}

PerfStats::Clock::duration PerfStats::GetLastSystemFrameTime() const {
    std::scoped_lock lock{object_mutex};
    return last_system_frame_time;
}

PerfStats::Results PerfStats::GetAndResetStats(microseconds current_system_time_us) {
    std::scoped_lock lock{object_mutex};

    const auto now = Clock::now();
    // Walltime elapsed since stats were reset
    const auto interval = duration_cast<DoubleSecs>(now - reset_point).count();

    const auto system_us_per_second = (current_system_time_us - reset_point_system_us) / interval;

    last_stats.system_fps = static_cast<double>(system_frames) / interval;
    last_stats.game_fps = static_cast<double>(game_frames) / interval;
    last_stats.time_vblank_interval =
        system_frames ? (duration_cast<DoubleSecs>(accumulated_frametime).count() /
                         static_cast<double>(system_frames))
                      : 0;
    last_stats.time_hle_svc =
        system_frames
            ? (duration_cast<DoubleSecs>(accumulated_svc_time - accumulated_ipc_time).count() /
               static_cast<double>(system_frames))
            : 0;
    last_stats.time_hle_ipc =
        system_frames
            ? (duration_cast<DoubleSecs>(accumulated_ipc_time - accumulated_gpu_time).count() /
               static_cast<double>(system_frames))
            : 0;
    last_stats.time_gpu = system_frames ? (duration_cast<DoubleSecs>(accumulated_gpu_time).count() /
                                           static_cast<double>(system_frames))
                                        : 0;
    last_stats.time_swap = system_frames
                               ? (duration_cast<DoubleSecs>(accumulated_swap_time).count() /
                                  static_cast<double>(system_frames))
                               : 0;

    last_stats.time_remaining =
        system_frames ? (duration_cast<DoubleSecs>((accumulated_frametime - accumulated_svc_time) -
                                                   accumulated_swap_time)
                             .count() /
                         static_cast<double>(system_frames))
                      : 0;
    last_stats.emulation_speed = system_us_per_second.count() / 1'000'000.0;
    last_stats.artic_transmitted = static_cast<double>(artic_transmitted) / interval;
    last_stats.artic_events.raw = artic_events.raw | prev_artic_event.raw;

    // Reset counters
    reset_point = now;
    reset_point_system_us = current_system_time_us;
    accumulated_frametime = Clock::duration::zero();
    system_frames = 0;
    accumulated_svc_time = Clock::duration::zero();
    accumulated_ipc_time = Clock::duration::zero();
    accumulated_gpu_time = Clock::duration::zero();
    accumulated_swap_time = Clock::duration::zero();
    game_frames = 0;
    artic_transmitted = 0;
    prev_artic_event.raw &= artic_events.raw;

    return last_stats;
}

PerfStats::Results PerfStats::GetLastStats() {
    std::scoped_lock lock{object_mutex};

    return last_stats;
}

double PerfStats::GetLastFrameTimeScale() const {
    std::scoped_lock lock{object_mutex};

    return duration_cast<DoubleSecs>(previous_frame_length).count() / FRAME_LENGTH;
}

double PerfStats::GetStableFrameTimeScale() const {
    std::scoped_lock lock{object_mutex};

    const double stable_previous_frame_length =
        (duration_cast<DoubleSecs>(previous_frame_length).count() +
         duration_cast<DoubleSecs>(previous_previous_frame_length).count()) /
        2;
    return stable_previous_frame_length / FRAME_LENGTH;
}

void FrameLimiter::WaitOnce() {
    frame_control.Wait(false);
}

void FrameLimiter::DoFrameLimiting(microseconds current_system_time_us) {
    if (frame_control.Wait(true)) {
        return;
    }

    auto now = Clock::now();
    double sleep_scale = Settings::GetFrameLimit() / 100.0;

    if (Settings::GetFrameLimit() == 0) {
        return;
    }

    // Max lag caused by slow frames. Shouldn't be more than the length of a frame at the current
    // speed percent or it will clamp too much and prevent this from properly limiting to that
    // percent. High values means it'll take longer after a slow frame to recover and start limiting
    const microseconds max_lag_time_us = duration_cast<microseconds>(
        std::chrono::duration<double, std::chrono::microseconds::period>(25ms / sleep_scale));
    frame_limiting_delta_err += duration_cast<microseconds>(
        std::chrono::duration<double, std::chrono::microseconds::period>(
            (current_system_time_us - previous_system_time_us) / sleep_scale));
    frame_limiting_delta_err -= duration_cast<microseconds>(now - previous_walltime);
    frame_limiting_delta_err =
        std::clamp(frame_limiting_delta_err, -max_lag_time_us, max_lag_time_us);

    if (frame_limiting_delta_err > microseconds::zero()) {
        std::this_thread::sleep_for(frame_limiting_delta_err);
        auto now_after_sleep = Clock::now();
        frame_limiting_delta_err -= duration_cast<microseconds>(now_after_sleep - now);
        now = now_after_sleep;
    }

    previous_system_time_us = current_system_time_us;
    previous_walltime = now;
}

bool FrameLimiter::IsFrameAdvancing() const {
    return frame_control.Enabled();
}

void FrameLimiter::SetFrameAdvancing(bool value) {
    frame_control.SetEnabled(value);
}

void FrameLimiter::AdvanceFrame() {
    frame_control.Advance();
}

} // namespace Core
