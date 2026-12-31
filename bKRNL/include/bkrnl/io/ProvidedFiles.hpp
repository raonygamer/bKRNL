#pragma once

#include <bkrnl/Export.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bkrnl
{
    /// A file the host gives a volume beside those it holds, its bytes made on first use.
    ///
    /// @note Thread-safe.
    class BKRNL_API ProvidedFile
    {
    public:
        /// Makes the file's bytes, on the thread that first needs them.
        using Composer = std::function<std::vector<std::byte>()>;

        /// @param composer Called once at most, then destroyed.
        explicit ProvidedFile(Composer composer) noexcept :
            compose(std::move(composer))
        {
        }

        ProvidedFile(const ProvidedFile&) = delete;
        ProvidedFile& operator=(const ProvidedFile&) = delete;

        /// @return The file's bytes, made now where they were not yet. They stay as they are
        ///         for the file's lifetime.
        std::span<const std::byte> GetContents() const;

        /// Destroys the composer where it was not called yet, leaving the file empty, so that
        /// the code it is in may be unloaded.
        void Abandon() const;

    private:
        mutable std::mutex mutex;                ///< Guards what follows until it is composed.
        mutable Composer compose;                ///< Makes the bytes; empty once called or abandoned.
        mutable std::vector<std::byte> contents; ///< The bytes, unchanged once composed.
    };

    /// The files the host gives a read-only volume, by path.
    ///
    /// Paths are '\' or '/'-separated and matched without regard to case, as a Volume's are.
    ///
    /// @note Thread-safe; files may be added and removed while the title runs.
    class BKRNL_API ProvidedFiles
    {
    public:
        ProvidedFiles() = default;
        ProvidedFiles(const ProvidedFiles&) = delete;
        ProvidedFiles& operator=(const ProvidedFiles&) = delete;

        /// Adds a file, in place of one the volume holds or was given at the path.
        ///
        /// @param path Its path from the volume's root.
        /// @param file The file, which may stand at several paths.
        void Add(std::string_view path, std::shared_ptr<const ProvidedFile> file);

        /// Removes a file. Those already open keep its contents.
        ///
        /// @param path Its path.
        /// @return The file, or null where none was at the path.
        std::shared_ptr<const ProvidedFile> Remove(std::string_view path);

        /// @param path A path from the volume's root.
        /// @return The file there, or null.
        std::shared_ptr<const ProvidedFile> Find(std::string_view path) const;

        /// @param path A path from the volume's root, the root's being empty.
        /// @return Whether a file is in a directory of that path, at any depth.
        bool HasDirectory(std::string_view path) const;

        /// One entry of a directory.
        struct Entry
        {
            std::string Name;                         ///< Its name, as it was given.
            std::shared_ptr<const ProvidedFile> File; ///< The file, or null for a directory.
        };

        /// @param path A directory's path, the root's being empty.
        /// @return What the files make of it, each name once.
        std::vector<Entry> List(std::string_view path) const;

        /// @return Every file's path, '\'-separated, as it was given.
        std::vector<std::string> GetPaths() const;

    private:
        /// A file and its path as it was given.
        struct Item
        {
            std::string Path;                         ///< '\'-separated.
            std::shared_ptr<const ProvidedFile> File; ///< Never null.
        };

        mutable std::shared_mutex mutex;   ///< Guards files.
        std::map<std::string, Item> files; ///< By path in lower case, so that a directory's files are together.
    };
}
