#pragma once
#ifndef IMGUIX_EXAMPLE_ATTACHMENT_WORKER_HPP
#define IMGUIX_EXAMPLE_ATTACHMENT_WORKER_HPP

#include <imguix/core/media/attachment_access.hpp>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <type_traits>

namespace ImGuiX::Example {

    /// \brief Example bounded executor. Use an existing worker pool in a larger application.
    class AttachmentWorker {
    public:
        AttachmentWorker() : m_thread([this] { run(); }) {}
        AttachmentWorker(const AttachmentWorker&) = delete;
        AttachmentWorker& operator=(const AttachmentWorker&) = delete;

        ~AttachmentWorker() {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_stopping = true;
            }
            m_changed.notify_one();
            m_thread.join();
        }

        /// \brief Bind the nonblocking enqueue function to this worker.
        /// \return Dispatcher for AttachmentReader. The worker outlives the reader.
        Media::AttachmentDispatch dispatch() {
            return [this](std::function<void()> job) {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_stopping || m_jobs.size() >= 16) return false;
                m_jobs.push_back(std::move(job));
                m_changed.notify_one();
                return true;
            };
        }

        /// \brief Run an application operation on the same worker.
        /// \tparam Fn Nullary callable.
        /// \param fn Work that does not retain references to UI state.
        /// \return A future to poll, with an explicit Busy error if the queue was full.
        template<class Fn>
        auto submit(Fn fn) {
            using T = std::invoke_result_t<Fn>;
            auto work = std::make_shared<std::packaged_task<T()>>(std::move(fn));
            auto result = work->get_future();
            if (dispatch()([work] { (*work)(); })) return result;
            std::promise<T> busy;
            busy.set_exception(std::make_exception_ptr(Media::AttachmentError::Busy));
            return busy.get_future();
        }

    private:
        /// \brief Drain accepted packaged tasks before the store and cache are released.
        void run() {
            for (;;) {
                std::function<void()> job;
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_changed.wait(lock, [this] { return m_stopping || !m_jobs.empty(); });
                    if (m_jobs.empty()) return;
                    job = std::move(m_jobs.front());
                    m_jobs.pop_front();
                }
                job();
            }
        }

        std::mutex m_mutex;
        std::condition_variable m_changed;
        std::deque<std::function<void()>> m_jobs;
        bool m_stopping = false;
        std::thread m_thread;
    };

} // namespace ImGuiX::Example
#endif
