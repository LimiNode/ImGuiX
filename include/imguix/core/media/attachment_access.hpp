#pragma once
#ifndef IMGUIX_CORE_MEDIA_ATTACHMENT_ACCESS_HPP
#define IMGUIX_CORE_MEDIA_ATTACHMENT_ACCESS_HPP

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ImGuiX::Media {

/// \brief Immutable original bytes. An aliasing shared_ptr can pin an existing buffer.
using AttachmentBytes = std::shared_ptr<const std::vector<std::uint8_t>>;

/// \brief Enqueue on an application worker. Return false on overload. Never execute inline on the UI.
using AttachmentDispatch = std::function<bool(std::function<void()>)>;

/// \brief Operation requested in a trusted, host-bound context.
enum class AttachmentPurpose { Preview, Clipboard, AgentInput, SaveAs, SaveToProject, CopyLink, Reattach };

/// \brief Sources may throw a specific error. Other exceptions become Unavailable.
enum class AttachmentError {
    None, Pending, Cancelled, Missing, Expired, Denied, Limit, Busy, Unavailable, Invalid, Stale
};

/// \brief Request a byte range of the original. The default requests the entire object.
struct AttachmentRange {
    std::uint64_t offset = 0;
    std::size_t length = (std::numeric_limits<std::size_t>::max)();
};

/// \brief Snapshot of one authorized resource. A move changes generation, an edit changes version.
struct AttachmentInfo {
    std::string name;
    std::string media_type;
    std::uint64_t size = 0;
    std::string version;
    std::uint64_t generation = 0;
    bool persistent = false;
};

/// \brief Typed immutable identity and its current storage snapshot.
/// \tparam Id Host key identifying the exact resource and version, independent of placement.
template<class Id>
struct AttachmentRef {
    Id id;
    AttachmentInfo info;
};

/// \brief Callbacks bound to one principal and scope. No storage engine or link syntax is assumed.
/// \tparam Id Copyable application key. Equality, hashing and a default constructor are optional.
template<class Id>
struct AttachmentAccess {
    using Purpose = AttachmentPurpose;
    using Ref = AttachmentRef<Id>;
    using Stop = const std::atomic_bool&;

    /// Worker. Check authority before disclosing metadata, including on cache hits.
    std::function<AttachmentInfo(const Id&, Purpose, Stop)> describe;
    /// Worker and consumer. Fast in-memory check of current permission, version and generation.
    std::function<AttachmentError(const Ref&, Purpose)> validate;
    /// Worker. Read exactly the normalized range, checking authority at the source.
    std::function<AttachmentBytes(const Ref&, Purpose, AttachmentRange, Stop)> read;
    /// Worker. Serialize an internal pointer without a credential or physical address.
    std::function<std::string(const Ref&, Stop)> make_link;
    /// Worker. Resolve within the current scope. This operation grants no read permission.
    std::function<Id(const std::string&, Stop)> resolve_link;
};

/// \brief A successful operation returns metadata and, when requested, bytes or a link.
/// \tparam Id Host key.
template<class Id>
struct AttachmentResult {
    AttachmentError error = AttachmentError::Pending;
    std::optional<AttachmentRef<Id>> resource;
    AttachmentBytes bytes;
    std::string link;
};

template<class Id> class AttachmentReader;

/// \brief A copyable, nonblocking request. Cancellation applies to all copies.
/// \tparam Id Host key.
template<class Id>
class AttachmentRequest {
public:
    /// \brief Signal the worker and suppress late delivery, including an already completed result.
    void cancel() const { if (m_cancel) m_cancel->store(true); }

    /// \brief Poll and revalidate a completed result before each delivery.
    /// \return Pending while queued or reading. Errors never contain data or metadata.
    AttachmentResult<Id> poll() const {
        using Error = AttachmentError;
        if (!m_cancel || *m_cancel) return {Error::Cancelled, {}, {}, {}};
        if (!m_future.valid()) return {Error::Busy, {}, {}, {}};
        if (m_future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return {};
        try {
            const auto& result = m_future.get();
            if (result.error != Error::None) return result;
            const auto status = m_validate(*result.resource, m_purpose);
            if (*m_cancel) return {Error::Cancelled, {}, {}, {}};
            if (status == Error::Pending) return {Error::Unavailable, {}, {}, {}};
            if (status != Error::None) return {status, {}, {}, {}};
            return result;
        } catch (...) {
            return {Error::Unavailable, {}, {}, {}};
        }
    }

private:
    friend class AttachmentReader<Id>;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::shared_future<AttachmentResult<Id>> m_future;
    AttachmentPurpose m_purpose = AttachmentPurpose::Preview;
    std::function<AttachmentError(const AttachmentRef<Id>&, AttachmentPurpose)> m_validate;
};

/// \brief Schedule typed attachment operations on a host executor with bounded reads.
/// \tparam Id Host key. Card-to-key mapping belongs to the application.
template<class Id>
class AttachmentReader {
public:
    using Request = AttachmentRequest<Id>;
    using Purpose = AttachmentPurpose;

    /// \brief Bind storage and authorization callbacks to a worker queue.
    /// \param source Own or safely reference all callback state through the last request.
    /// \param dispatch Nonblocking enqueue. The host drains its workers before releasing dependencies.
    /// \param max_bytes Maximum bytes per read. Larger objects can be read in ranges.
    /// \param max_link_bytes Maximum serialized link length in either direction.
    AttachmentReader(AttachmentAccess<Id> source, AttachmentDispatch dispatch,
                     std::size_t max_bytes = 8 * 1024 * 1024, std::size_t max_link_bytes = 4096)
        : m_source(std::make_shared<const AttachmentAccess<Id>>(std::move(source))),
          m_dispatch(std::move(dispatch)), m_max_bytes(max_bytes), m_max_link_bytes(max_link_bytes) {
        if (!m_source->describe || !m_source->validate || !m_dispatch)
            throw std::invalid_argument("Attachment metadata, authorization and dispatch required");
    }

    /// \brief Query metadata without fetching the original.
    /// \param id Exact resource version.
    /// \param purpose Intended use.
    /// \return Cancellable metadata request.
    Request describe(Id id, Purpose purpose) const {
        return start(std::move(id), {}, purpose, Operation::Describe, {});
    }

    /// \brief Obtain original data for a separately authorized use.
    /// \param id Exact resource version.
    /// \param purpose Preview, Clipboard, AgentInput, SaveAs or SaveToProject.
    /// \param range Requested slice. A range extending past EOF is shortened to EOF.
    /// \return Cancellable read. CopyLink and Reattach can never request bytes.
    Request read(Id id, Purpose purpose, AttachmentRange range = {}) const {
        return start(std::move(id), {}, purpose, Operation::Read, range);
    }

    /// \brief Serialize a resource reference without fetching its bytes.
    /// \param id Exact resource version.
    /// \return Cancellable link request.
    Request makeLink(Id id) const {
        return start(std::move(id), {}, Purpose::CopyLink, Operation::MakeLink, {});
    }

    /// \brief Resolve a pasted pointer for a new card. No content is read or forwarded.
    /// \param link Host-defined serialized pointer.
    /// \return Cancellable reference request with current metadata.
    Request resolveLink(std::string link) const {
        return start({}, std::move(link), Purpose::Reattach, Operation::Resolve, {});
    }

private:
    enum class Operation { Describe, Read, MakeLink, Resolve };
    using Error = AttachmentError;
    using Result = AttachmentResult<Id>;
    using Task = std::packaged_task<Result()>;

    /// \brief Capture the source independently of the reader. Packaged tasks never join on the UI.
    /// \param id Known resource, empty for link resolution.
    /// \param link Input for resolution.
    /// \param purpose Authority to check.
    /// \param op Requested operation.
    /// \param range Requested slice.
    /// \return Pollable request, including immediate refusal by the executor.
    Request start(std::optional<Id> id, std::string link, Purpose purpose,
                  Operation op, AttachmentRange range) const {
        Request request;
        request.m_purpose = purpose;
        request.m_validate = m_source->validate;
        request.m_cancel = std::make_shared<std::atomic_bool>(false);
        auto task = std::make_shared<Task>([source = m_source, stop = request.m_cancel, purpose,
                op, id = std::move(id), link = std::move(link), range,
                max_bytes = m_max_bytes, max_link = m_max_link_bytes]() mutable -> Result {
            try {
                if (*stop) throw Error::Cancelled;
                if (op == Operation::Resolve) {
                    if (!source->resolve_link) throw Error::Denied;
                    if (link.empty()) throw Error::Invalid;
                    if (link.size() > max_link) throw Error::Limit;
                    id.emplace(source->resolve_link(link, *stop));
                }
                if (*stop) throw Error::Cancelled;
                auto info = source->describe(*id, purpose, *stop);
                AttachmentRef<Id> ref{*id, std::move(info)};
                const auto check = [&] {
                    if (*stop) throw Error::Cancelled;
                    const auto status = source->validate(ref, purpose);
                    if (status != Error::None) throw status;
                };
                check();
                AttachmentBytes bytes;
                if (op == Operation::Read) {
                    if (!source->read || purpose == Purpose::CopyLink || purpose == Purpose::Reattach)
                        throw Error::Denied;
                    if (range.offset > ref.info.size) throw Error::Invalid;
                    const auto remaining = ref.info.size - range.offset;
                    if (range.length == (std::numeric_limits<std::size_t>::max)() && remaining > range.length)
                        throw Error::Limit; // A whole-file request must not silently truncate on a 32-bit host.
                    if (remaining < range.length) range.length = static_cast<std::size_t>(remaining);
                    if (range.length > max_bytes) throw Error::Limit;
                    bytes = source->read(ref, purpose, range, *stop);
                    if (!bytes || bytes->size() != range.length) throw Error::Invalid;
                } else if (op == Operation::MakeLink) {
                    if (!source->make_link) throw Error::Denied;
                    link = source->make_link(ref, *stop);
                    if (link.empty()) throw Error::Invalid;
                    if (link.size() > max_link) throw Error::Limit;
                }
                check();
                return {Error::None, std::move(ref), std::move(bytes), std::move(link)};
            } catch (Error error) {
                if (error == Error::None || error == Error::Pending) error = Error::Invalid;
                return {error, {}, {}, {}};
            } catch (...) {
                return {Error::Unavailable, {}, {}, {}};
            }
        });
        auto future = task->get_future().share();
        try {
            if (m_dispatch([task] { (*task)(); })) request.m_future = std::move(future);
        } catch (...) {
            // A scheduler which rejects by throwing is also unavailable for admission.
        }
        return request;
    }

    std::shared_ptr<const AttachmentAccess<Id>> m_source;
    AttachmentDispatch m_dispatch;
    std::size_t m_max_bytes;
    std::size_t m_max_link_bytes;
};

} // namespace ImGuiX::Media
#endif
