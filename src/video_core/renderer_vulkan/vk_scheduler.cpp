// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <utility>
#include <string_view>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/microprofile.h"
#include "common/thread.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#ifdef HAVE_LIBRETRO
#include "citra_libretro/libretro_vk.h"
#endif

MICROPROFILE_DEFINE(Vulkan_WaitForWorker, "Vulkan", "Wait for worker", MP_RGB(255, 192, 192));
MICROPROFILE_DEFINE(Vulkan_Submit, "Vulkan", "Submit Exectution", MP_RGB(255, 192, 255));

namespace Vulkan {

namespace {

u64 MonotonicNs() {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

std::unique_ptr<MasterSemaphore> MakeMasterSemaphore(const Instance& instance) {
#ifdef HAVE_LIBRETRO
    return CreateLibRetroMasterSemaphore(instance);
#else
    if (instance.IsTimelineSemaphoreSupported()) {
        return std::make_unique<MasterSemaphoreTimeline>(instance);
    } else {
        return std::make_unique<MasterSemaphoreFence>(instance);
    }
#endif
}

} // Anonymous namespace

void Scheduler::CommandChunk::ExecuteAll(vk::CommandBuffer cmdbuf, Scheduler* scheduler,
                                         s32 frame, u64 tick) {
    auto command = first;
    u64 ordinal = 0;
    while (command != nullptr) {
        auto next = command->GetNext();
        const u64 start = scheduler->qa_profile_enabled ? MonotonicNs() : 0;
        command->Execute(cmdbuf);
        if (scheduler->qa_profile_enabled) {
            const u64 end = MonotonicNs();
            if (end - start >= 100'000) {
                scheduler->RecordQaProfile(frame, tick, "worker_recorded_command_cpu", start,
                                           end, ordinal, command->DebugName());
            }
        }
        command->~Command();
        command = next;
        ordinal++;
    }
    submit = false;
    command_offset = 0;
    first = nullptr;
    last = nullptr;
}

Scheduler::Scheduler(const Instance& instance)
    : master_semaphore{MakeMasterSemaphore(instance)},
      command_pool{instance, master_semaphore.get()}, use_worker_thread{true} {
    const char* profile_opt_in = std::getenv("AZAHAR_YW_QA_FRAME_PROFILE");
    qa_profile_enabled = profile_opt_in && std::string_view{profile_opt_in} == "1";
    AllocateWorkerCommandBuffers();
    if (use_worker_thread) {
        AcquireNewChunk();
        worker_thread = std::jthread([this](std::stop_token token) { WorkerThread(token); });
    }
}

Scheduler::~Scheduler() = default;

void Scheduler::Flush(vk::Semaphore signal, vk::Semaphore wait) {
    // When flushing, we only send data to the worker thread; no waiting is necessary.
    SubmitExecution(signal, wait);
}

void Scheduler::Finish(vk::Semaphore signal, vk::Semaphore wait) {
    // When finishing, we need to wait for the submission to have executed on the device.
    const u64 presubmit_tick = CurrentTick();
    const s32 profile_frame = qa_profile_frame;
    const u64 submit_start = qa_profile_enabled ? MonotonicNs() : 0;
    SubmitExecution(signal, wait);
    if (qa_profile_enabled) {
        RecordQaProfile(profile_frame, presubmit_tick, "finish_submit_cpu", submit_start,
                        MonotonicNs());
    }
    const u64 wait_start = qa_profile_enabled ? MonotonicNs() : 0;
    Wait(presubmit_tick);
    if (qa_profile_enabled) {
        RecordQaProfile(profile_frame, presubmit_tick, "semaphore_fence_wait_cpu", wait_start,
                        MonotonicNs());
    }
}

void Scheduler::RecordQaProfile(s32 frame, u64 tick, std::string_view stage, u64 start_ns,
                                u64 end_ns, u64 detail, std::string_view description) {
    if (!qa_profile_enabled) {
        return;
    }
    std::scoped_lock lock{qa_profile_mutex};
    qa_profile_samples.push_back(
        {frame, tick, detail, start_ns, end_ns - start_ns, stage, description});
}

void Scheduler::WriteQaProfile() const {
    if (!qa_profile_enabled) {
        return;
    }

    std::vector<QaProfileSample> samples;
    {
        std::scoped_lock lock{qa_profile_mutex};
        samples = qa_profile_samples;
    }
    if (samples.empty()) {
        return;
    }
    std::stable_sort(samples.begin(), samples.end(), [](const auto& left, const auto& right) {
        return left.monotonic_ns < right.monotonic_ns;
    });

    std::ostringstream stream;
    stream << "renderer_frame,tick,detail,monotonic_ns,stage,duration_ns,description\n";
    for (const auto& sample : samples) {
        stream << sample.frame << ',' << sample.tick << ',' << sample.detail << ','
               << sample.monotonic_ns << ',' << sample.stage << ',' << sample.duration_ns << ",\"";
        for (const char character : sample.description) {
            if (character == '"') {
                stream << "\"\"";
            } else {
                stream << character;
            }
        }
        stream << "\"\n";
    }
    FileUtil::IOFile file(FileUtil::GetUserPath(FileUtil::UserPath::LogDir) +
                              "/qa-vulkan-scheduler-profile.csv",
                          "w");
    if (!file.WriteString(stream.str())) {
        LOG_WARNING(Render_Vulkan, "Could not write opt-in QA Vulkan scheduler profile");
    }
}

void Scheduler::WaitWorker() {
    if (!use_worker_thread) {
        return;
    }

    MICROPROFILE_SCOPE(Vulkan_WaitForWorker);
    DispatchWork();

    // Ensure the queue is drained.
    {
        std::unique_lock ql{queue_mutex};
        event_cv.wait(ql, [this] { return work_queue.empty(); });
    }

    // Now wait for execution to finish.
    // This needs to be done in the same order as WorkerThread.
    std::scoped_lock el{execution_mutex};
}

void Scheduler::Wait(u64 tick) {
    if (tick >= master_semaphore->CurrentTick()) {
        // Make sure we are not waiting for the current tick without signalling
        Flush();
    }
    master_semaphore->Wait(tick);
}

void Scheduler::DispatchWork() {
    if (!use_worker_thread || chunk->Empty()) {
        return;
    }

    const u64 dispatch_start = qa_profile_enabled ? MonotonicNs() : 0;
    const s32 profile_frame = qa_profile_frame;
    const u64 profile_tick = CurrentTick();

    on_dispatch();

    if (qa_profile_enabled) {
        chunk->qa_profile_frame = profile_frame;
        chunk->qa_dispatch_time_ns = MonotonicNs();
    }
    {
        std::scoped_lock ql{queue_mutex};
        work_queue.push(std::move(chunk));
    }

    event_cv.notify_all();
    AcquireNewChunk();
    if (qa_profile_enabled) {
        RecordQaProfile(profile_frame, profile_tick, "dispatch_enqueue_cpu", dispatch_start,
                        MonotonicNs());
    }
}

void Scheduler::WorkerThread(std::stop_token stop_token) {
    Common::SetCurrentThreadName("VulkanWorker");

    const auto TryPopQueue{[this](auto& work) -> bool {
        if (work_queue.empty()) {
            return false;
        }

        work = std::move(work_queue.front());
        work_queue.pop();
        event_cv.notify_all();
        return true;
    }};

    while (!stop_token.stop_requested()) {
        std::unique_ptr<CommandChunk> work;

        {
            std::unique_lock lk{queue_mutex};

            // Wait for work.
            Common::CondvarWait(event_cv, lk, stop_token, [&] { return TryPopQueue(work); });

            // If we've been asked to stop, we're done.
            if (stop_token.stop_requested()) {
                return;
            }

            // Exchange lock ownership so that we take the execution lock before
            // the queue lock goes out of scope. This allows us to force execution
            // to complete in the next step.
            std::exchange(lk, std::unique_lock{execution_mutex});

            // Perform the work, tracking whether the chunk was a submission
            // before executing.
            const bool has_submit = work->HasSubmit();
            const s32 profile_frame = work->qa_profile_frame;
            const u64 profile_tick = master_semaphore->CurrentTick();
            if (qa_profile_enabled) {
                const u64 dequeue_time = MonotonicNs();
                RecordQaProfile(profile_frame, profile_tick, "worker_queue_wait_cpu",
                                work->qa_dispatch_time_ns, dequeue_time);
            }
            const u64 execute_start = qa_profile_enabled ? MonotonicNs() : 0;
            work->ExecuteAll(current_cmdbuf, this, profile_frame, profile_tick);
            if (qa_profile_enabled) {
                RecordQaProfile(profile_frame, profile_tick, "worker_command_buffer_cpu",
                                execute_start, MonotonicNs());
            }

            // If the chunk was a submission, reallocate the command buffer.
            if (has_submit) {
                const u64 allocate_start = qa_profile_enabled ? MonotonicNs() : 0;
                AllocateWorkerCommandBuffers();
                if (qa_profile_enabled) {
                    RecordQaProfile(profile_frame, profile_tick, "worker_buffer_allocate_cpu",
                                    allocate_start, MonotonicNs());
                }
            }
        }

        {
            std::scoped_lock rl{reserve_mutex};

            // Recycle the chunk back to the reserve.
            chunk_reserve.emplace_back(std::move(work));
        }
    }
}

void Scheduler::AllocateWorkerCommandBuffers() {
    const vk::CommandBufferBeginInfo begin_info = {
        .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit,
    };

    current_cmdbuf = command_pool.Commit();
    current_cmdbuf.begin(begin_info);
}

void Scheduler::SubmitExecution(vk::Semaphore signal_semaphore, vk::Semaphore wait_semaphore) {
    state = StateFlags::AllDirty;
    const u64 signal_value = master_semaphore->NextTick();
    const s32 profile_frame = qa_profile_frame;

    on_submit();

    Record([signal_semaphore, wait_semaphore, signal_value, profile_frame,
            this](vk::CommandBuffer cmdbuf) {
        MICROPROFILE_SCOPE(Vulkan_Submit);
        std::scoped_lock lock{submit_mutex};
        const u64 submit_start = qa_profile_enabled ? MonotonicNs() : 0;
        master_semaphore->SubmitWork(cmdbuf, wait_semaphore, signal_semaphore, signal_value);
        if (qa_profile_enabled) {
            RecordQaProfile(profile_frame, signal_value, "gpu_queue_submit_cpu", submit_start,
                            MonotonicNs());
        }
    });

    master_semaphore->Refresh();

    if (!use_worker_thread) {
        AllocateWorkerCommandBuffers();
    } else {
        chunk->MarkSubmit();
        DispatchWork();
    }
}

void Scheduler::AcquireNewChunk() {
    std::scoped_lock lock{reserve_mutex};
    if (chunk_reserve.empty()) {
        chunk = std::make_unique<CommandChunk>();
        return;
    }

    chunk = std::move(chunk_reserve.back());
    chunk_reserve.pop_back();
}

} // namespace Vulkan
