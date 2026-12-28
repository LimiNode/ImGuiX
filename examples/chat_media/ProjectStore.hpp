#pragma once
#ifndef IMGUIX_EXAMPLE_PROJECT_STORE_HPP
#define IMGUIX_EXAMPLE_PROJECT_STORE_HPP

#include <imguix/core/media/attachment_access.hpp>
#include <imguix/widgets/chat/chat_state.hpp>
#include <sha256.hpp>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <random>
#include <sstream>

namespace ImGuiX::Example {

    /// \brief An application-specific resource key. Physical object names never enter a card or a link.
    struct AssetId {
        std::string token;
        unsigned version;
    };

    /// \brief Single-process example. A private directory belongs to exactly one project and writer.
    class ProjectStore {
    public:
        using Ref = Media::AttachmentRef<AssetId>;
        using Bytes = Media::AttachmentBytes;
        using Purpose = Media::AttachmentPurpose;
        using Error = Media::AttachmentError;

        /// \brief Restore published bindings. Construct before entering the frame loop.
        /// \param root Dedicated, trusted project directory, separate from the temporary cache.
        explicit ProjectStore(std::filesystem::path root)
            : m_root(std::move(root)), m_table(std::make_shared<Table>()) {
            namespace fs = std::filesystem;
            fs::create_directories(m_root / "objects");
            const auto index = m_root / "index";
            if (!fs::exists(index)) {
                m_scope = token();
                publish(std::make_shared<Table>());
                return;
            }
            if (fs::file_size(index) > k_index_limit) throw Error::Limit;
            std::ifstream input(index, std::ios::binary);
            if (!(input >> m_scope) || !hex(m_scope, 32)) throw Error::Invalid;
            auto entries = std::make_shared<Table>();
            std::string key;
            while (input >> key) {
                Binding entry;
                auto& info = entry.info;
                if (!(input >> entry.digest >> info.size >> info.generation >> entry.revoked >>
                        std::quoted(info.name)) || !hex(key, 32) || !hex(entry.digest, 64) ||
                        !info.size || info.size > k_size_limit || !info.generation) throw Error::Invalid;
                info.version = "1";
                info.persistent = true;
                info.media_type = type(info.name);
                if (!entries->emplace(key, std::move(entry)).second) throw Error::Invalid;
            }
            if (!input.eof()) throw Error::Invalid;
            m_table = std::move(entries);
        }

        /// \brief Create a temporary binding to immutable memory. Versions are never edited in place.
        /// \param name Validated display basename.
        /// \param bytes Original owned bytes, optionally aliasing a live MediaCache file.
        /// \return Fresh logical ID. Equal data can have independent permissions.
        AssetId add(std::string name, Bytes bytes) {
            if (!bytes || bytes->empty() || bytes->size() > k_size_limit) throw Error::Limit;
            const auto mime = type(name);
            std::lock_guard<std::mutex> lock(m_writer);
            auto next = std::make_shared<Table>(*snapshot());
            AssetId id{token(), 1};
            Media::AttachmentInfo info{std::move(name), mime, bytes->size(), "1", 1, false};
            if (!next->emplace(id.token, Binding{std::move(info), std::move(bytes), {}, false}).second)
                throw Error::Unavailable;
            replace(std::move(next));
            return id;
        }

        /// \brief Enumerate saved and temporary resources visible to the project owner.
        /// \return Stable metadata snapshots.
        std::vector<Ref> list() const {
            std::vector<Ref> result;
            const auto table = snapshot();
            for (const auto& pair : *table) {
                if (!pair.second.revoked) result.push_back({{pair.first, 1}, pair.second.info});
            }
            return result;
        }

        /// \brief Promote a temporary resource on a worker. Publish only verified immutable data.
        /// \param expected Previously authorized binding and generation.
        void save(const Ref& expected) {
            // Only writers serialize. Render-thread validation reads a published immutable snapshot.
            std::lock_guard<std::mutex> lock(m_writer);
            const auto current = snapshot();
            const auto& original = get(*current, expected.id);
            verify(original, expected);
            if (original.info.persistent) return;

            auto next = std::make_shared<Table>(*current);
            auto& target = next->at(expected.id.token);
            target.digest = digest(*original.memory);
            const auto path = m_root / "objects" / target.digest;
            if (!std::filesystem::exists(path))
                write(path, reinterpret_cast<const char*>(original.memory->data()), original.memory->size());
            if (*load(target) != *original.memory) throw Error::Invalid;
            target.info.persistent = true;
            ++target.info.generation;
            target.memory.reset();
            publish(std::move(next));
        }

        /// \brief Forget a temporary resource after the host releases the last card.
        /// \param id Logical resource. Project-owned objects survive removal from the chat.
        void releaseTemporary(const AssetId& id) {
            std::lock_guard<std::mutex> lock(m_writer);
            const auto current = snapshot();
            const auto it = current->find(id.token);
            if (id.version != 1 || it == current->end() || it->second.info.persistent) return;
            auto next = std::make_shared<Table>(*current);
            next->erase(id.token);
            replace(std::move(next));
        }

        /// \brief Revoke one resource. Other resources sharing the object remain independent.
        /// \param id Exact version visible in this project.
        void revoke(const AssetId& id) {
            std::lock_guard<std::mutex> lock(m_writer);
            const auto current = snapshot();
            get(*current, id);
            auto next = std::make_shared<Table>(*current);
            auto& entry = next->at(id.token);
            entry.revoked = true;
            ++entry.info.generation;
            entry.memory.reset();
            if (entry.info.persistent) publish(std::move(next));
            else replace(std::move(next));
        }

        /// \brief Build an adapter restricted to this project. The store outlives requests.
        /// \param agent_selection An explicit allowlist selects an AgentInput-only context instead of the owner.
        /// \return Host callbacks. The demo denies all AgentInput by default.
        Media::AttachmentAccess<AssetId> access(std::function<bool(const AssetId&)> agent_selection = {}) const {
            Media::AttachmentAccess<AssetId> result;
            const auto allowed = [agent_selection](const AssetId& id, Purpose purpose) {
                if (agent_selection) return purpose == Purpose::AgentInput && agent_selection(id);
                return purpose != Purpose::AgentInput;
            };
            result.describe = [this, allowed](const AssetId& id, Purpose purpose, const auto&) {
                if (!allowed(id, purpose)) throw Error::Denied;
                return get(*snapshot(), id).info;
            };
            result.validate = [this, allowed](const Ref& ref, Purpose purpose) {
                if (!allowed(ref.id, purpose)) return Error::Denied;
                try {
                    verify(get(*snapshot(), ref.id), ref);
                    return Error::None;
                } catch (Error error) { return error; }
            };
            if (!agent_selection) {
                result.make_link = [this](const Ref& ref, const auto&) { return link(ref.id); };
                result.resolve_link = [this](const std::string& value, const auto&) {
                    const auto table = snapshot();
                    for (const auto& pair : *table) {
                        const AssetId id{pair.first, 1};
                        if (value == link(id)) {
                            get(*table, id);
                            return id;
                        }
                    }
                    throw Error::Missing;
                };
            }
            result.read = [this, allowed](const Ref& ref, Purpose purpose, Media::AttachmentRange range,
                                          const std::atomic_bool& stop) -> Bytes {
                if (!allowed(ref.id, purpose)) throw Error::Denied;
                const auto table = snapshot();
                const auto& item = get(*table, ref.id);
                verify(item, ref);
                if (stop) throw Error::Cancelled;
                const auto data = item.memory ? item.memory : load(item);
                if (range.offset > data->size() || range.length > data->size() - range.offset) throw Error::Invalid;
                if (!range.offset && range.length == data->size()) return data;
                const auto first = data->begin() + static_cast<std::ptrdiff_t>(range.offset);
                return std::make_shared<const Buffer>(first, first + range.length);
            };
            return result;
        }

    private:
        using Buffer = std::vector<std::uint8_t>;
        struct Binding {
            Media::AttachmentInfo info;
            Bytes memory;
            std::string digest;
            bool revoked = false;
        };
        using Table = std::map<std::string, Binding>;
        static constexpr std::size_t k_size_limit = 8 * 1024 * 1024;
        static constexpr std::size_t k_index_limit = 1024 * 1024;

        /// \brief Generate an opaque local identifier. It is never used for authorization.
        /// \return Random hexadecimal token.
        static std::string token() {
            std::random_device random;
            std::ostringstream out;
            for (int i = 0; i < 4; ++i) out << std::hex << std::setfill('0') << std::setw(8) << random();
            return out.str();
        }

        /// \brief Check a stored identifier before constructing a private object path.
        /// \param text Candidate key.
        /// \param length Expected number of hex digits.
        /// \return True for canonical lowercase hex.
        static bool hex(const std::string& text, std::size_t length) {
            return text.size() == length && text.find_first_not_of("0123456789abcdef") == std::string::npos;
        }

        /// \brief Derive the media type from the example's supported file names.
        /// \param name Display basename.
        /// \return MIME type.
        static std::string type(const std::string& name) {
            const auto ext = Widgets::chat_detail::extension(name);
            if (ext == ".png") return "image/png";
            if (ext == ".jpeg" || ext == ".jpg") return "image/jpeg";
            if (ext == ".txt" || ext == ".log") return "text/plain";
            throw Error::Invalid;
        }

        /// \brief Serialize only the scope and logical version, independently of storage.
        /// \param id Application resource.
        /// \return Internal paste token.
        std::string link(const AssetId& id) const {
            return "ix-project:" + m_scope + "/" + id.token + "@" + std::to_string(id.version);
        }

        /// \brief Check a key in a retained snapshot.
        /// \param table Live snapshot.
        /// \param id Versioned host ID.
        /// \return Non-revoked resource.
        static const Binding& get(const Table& table, const AssetId& id) {
            const auto it = table.find(id.token);
            if (it == table.end()) throw Error::Missing;
            if (it->second.revoked) throw Error::Denied;
            if (id.version != 1) throw Error::Stale;
            return it->second;
        }

        /// \brief Reject late results for an obsolete binding.
        /// \param binding Current state.
        /// \param ref Observed state.
        static void verify(const Binding& binding, const Ref& ref) {
            if (ref.info.generation != binding.info.generation || ref.info.version != binding.info.version)
                throw Error::Stale;
        }

        /// \brief Take a short-lived reference without waiting for disk I/O.
        /// \return Current published resource table.
        std::shared_ptr<const Table> snapshot() const { return std::atomic_load(&m_table); }

        /// \brief Make a complete table visible in one step.
        /// \param table New bindings.
        void replace(std::shared_ptr<const Table> table) { std::atomic_store(&m_table, std::move(table)); }

        /// \brief Identify an immutable object within this project.
        /// \param bytes Verified original.
        /// \return Private storage key.
        static std::string digest(const Buffer& bytes) {
            return hmac_hash::sha256(std::string(bytes.begin(), bytes.end()));
        }

        /// \brief Verify a bounded disk object before sharing it with a reader.
        /// \param binding Snapshot containing a private object key.
        /// \return Immutable bytes owned independently of the stream.
        Bytes load(const Binding& binding) const {
            std::ifstream input(m_root / "objects" / binding.digest, std::ios::binary);
            if (!input) throw Error::Missing;
            auto data = std::make_shared<Buffer>(static_cast<std::size_t>(binding.info.size));
            if (!input.read(reinterpret_cast<char*>(data->data()), std::streamsize(data->size())) ||
                    input.peek() != std::char_traits<char>::eof() || input.bad() ||
                    digest(*data) != binding.digest) throw Error::Invalid;
            return data;
        }

        /// \brief Install a complete file in the same private directory as its destination.
        /// \param path Managed object or manifest path.
        /// \param data Bytes to persist.
        /// \param size Byte count.
        static void write(const std::filesystem::path& path, const char* data, std::size_t size) {
            const auto part = path.parent_path() / (token() + ".part");
            try {
                std::ofstream output;
                output.exceptions(std::ios::failbit | std::ios::badbit);
                output.open(part, std::ios::binary);
                output.write(data, std::streamsize(size));
                output.close();
                std::filesystem::rename(part, path);
            } catch (...) {
                std::error_code ec;
                std::filesystem::remove(part, ec);
                throw;
            }
        }

        /// \brief Commit disk metadata before switching the in-memory binding.
        /// \param next Pending table. Temporary objects are deliberately excluded.
        void publish(std::shared_ptr<Table> next) {
            std::ostringstream out;
            out << m_scope << '\n';
            for (const auto& pair : *next) {
                const auto& row = pair.second;
                if (!row.info.persistent) continue;
                out << pair.first << ' ' << row.digest << ' ' << row.info.size << ' '
                    << row.info.generation << ' ' << row.revoked << ' ' << std::quoted(row.info.name) << '\n';
            }
            const auto text = out.str();
            if (text.size() > k_index_limit) throw Error::Limit;
            write(m_root / "index", text.data(), text.size());
            replace(std::move(next));
        }

        std::filesystem::path m_root;
        std::string m_scope;
        std::mutex m_writer;
        std::shared_ptr<const Table> m_table;
    };

} // namespace ImGuiX::Example
#endif
