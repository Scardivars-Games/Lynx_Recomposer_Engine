// Job system for Ilusion's Engine
#pragma once
#include <atomic>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <queue>
#include <utility>
#include <future>
#include <vector>
#include <stdexcept>
#include <type_traits>
#include <lynx/headers/lynx_logs.h>
#include <lynx/core/thread_context.h>

namespace lynx::job_system {

using Job = std::function<void()>;

// Grupo de sincronización liviano para sistemas ECS.
// Reemplaza std::future cuando solo necesitas saber que un batch terminó,
// sin necesitar el valor de retorno de cada job.
struct JobGroup {
    std::atomic<int> pendingJobs{0};

    // Spin-wait: eficiente cuando los jobs son cortos (sistemas ECS por frame).
    // No hace syscall al kernel, a diferencia de future::get().
    void Wait() {
        while (pendingJobs.load(std::memory_order_acquire) > 0)
            std::this_thread::yield();
    }
};

class JobSystem final {
    public:
        void Initializate(bool enableStreaming = false) {
            using namespace lynx::core::threading;

            g_MainThreadId = std::this_thread::get_id();
            t_IsMainThread = true;
            t_ThreadIndex = 0;

#if LYNX_SINGLECORE_TEST
            const unsigned normalCount = 1;
#else
            const unsigned hardwareCount = std::thread::hardware_concurrency();
            const unsigned normalCount = hardwareCount > 1 ? hardwareCount - 1 : 1;
#endif

            hasStreamingWorker = enableStreaming;
            workThreads.reserve(normalCount);

            for(unsigned i = 0; i < normalCount; i++) {
                workThreads.emplace_back([this, i] {
                    SetWorkerIndex(i + 1);
                    WorkLoop(false);
                });
            }

            if(hasStreamingWorker) {
                streamingThread = std::thread([this, normalCount] {
                    SetWorkerIndex(normalCount + 1);
                    WorkLoop(true);
                });
            }
        }

        void StopJobSystem() {
            {
                std::lock_guard lock(queueMutex);
                shouldStop = true;
            }

            normalCondition.notify_all();
            streamingCondition.notify_all();

            for(auto& thread: workThreads) {
                if(thread.joinable()) thread.join();
            }
            if(streamingThread.joinable()) streamingThread.join();
        }

        void SubmitJob(Job job, JobGroup* group = nullptr) {
            if(!job) return;

            if(group) {
                job = [work = std::move(job), group] {
                    struct Completion {
                        JobGroup* group;
                        
                        ~Completion() {
                            group->pendingJobs.fetch_sub(1, std::memory_order_release);
                        }
                    }
                    completion{group};
                    work();
                };
            }

            {
                std::lock_guard lock(queueMutex);
                if(shouldStop) {
                    throw std::runtime_error("Jobsystem detenido");
                }

                jobQueue.push(std::move(job));
                if(group) {
                    group->pendingJobs.fetch_add(1, std::memory_order_relaxed);
                }
            }

            normalCondition.notify_one();
        }

        template<class F, class... Args>
        auto SubmitJobWithResult(F&& f, Args&&... args) {
            using Result = std::invoke_result_t<F, Args...>;

            auto task = std::make_shared<std::packaged_task<Result()>>([fn = std::forward<F>(f),
            ...values = std::forward<Args>(args)]() mutable -> Result {
                return std::invoke(std::forward<F>(fn), std::forward<Args>(values)...);
            });
            auto result = task->get_future();
            SubmitJob([task] { (*task)(); });
            return result;
        }

        template<class F>
        auto SubmitStreamingJob(F&& function) {
            using Result = std::invoke_result_t<F>;
            auto task = std::make_shared<std::packaged_task<Result()>>(std::forward<F>(function));
            auto result = task->get_future();

            SubmitToStreamingWorker([task]{ (*task)(); }, true);
            return result;
        }

        void SubmitShortJob(Job job) {
            SubmitToStreamingWorker(std::move(job), false);
        }

        std::size_t AvailableThreads() const {
            return workThreads.size();
        }

        std::size_t ThreadBufferCount() const {
            return 1 + workThreads.size() + (hasStreamingWorker ? 1 : 0);
        }
        
    private:
        static void SetWorkerIndex(std::size_t index) {
            using namespace lynx::core::threading;
            t_ThreadIndex = index;
            t_IsMainThread = false;
        }

        void SubmitToStreamingWorker(Job job, bool streaming) {
            if(!job) return;

            if(!hasStreamingWorker) {
                SubmitJob(std::move(job));
                return;
            }

            {
                std::lock_guard lock(queueMutex);
                if(shouldStop) {
                    throw std::runtime_error("JobSystem detenido");
                }

                auto& queue = streaming ? streamingQueue : shortQueue;
                queue.push(std::move(job));
            }
            streamingCondition.notify_one();
        }

        void WorkLoop(bool streamingWorker) {
            auto& condition = streamingWorker ? streamingCondition : normalCondition;
            auto& primary = streamingWorker ? streamingQueue : jobQueue;

            for(;;) {
                Job job;
                {
                    std::unique_lock lock(queueMutex);
                    condition.wait(lock, [&] {
                        return shouldStop || !primary.empty() || (streamingWorker && !shortQueue.empty());
                    });

                    if(primary.empty() && (!streamingWorker || shortQueue.empty())) {
                        return;
                    }

                    auto& queue = primary.empty() ? shortQueue : primary;
                    job = std::move(queue.front());
                    queue.pop();
                }

                try {
                    job();
                } catch(const std::exception& error) {
                    LYNX_ERROR_P("JOB_SYSTEM", "%s", error.what());
                }catch(...) {
                    LYNX_ERROR_P("JOB_SYSTEM", "Excepcion desconocida en un trabajo");
                }
            }
        }

        std::vector<std::thread> workThreads;
        std::thread streamingThread;
        std::queue<Job> jobQueue;
        std::queue<Job> streamingQueue;
        std::queue<Job> shortQueue;
        std::mutex queueMutex;
        std::condition_variable normalCondition;
        std::condition_variable streamingCondition;
        bool hasStreamingWorker = false;
        bool shouldStop = false;
};

} // namespace lynx::job_system