#include <bkrnl/io/ProvidedFiles.hpp>

#include <algorithm>
#include <utility>

namespace bkrnl
{
    namespace
    {
        /// Separates a path's names with '\' alone.
        ///
        /// @param path The path as it was given.
        /// @return The path without separators at its ends.
        std::string Separate(std::string_view path)
        {
            const std::size_t first = path.find_first_not_of("\\/");
            if (first == std::string_view::npos)
            {
                return {};
            }
            std::string separated(path.substr(first, path.find_last_not_of("\\/") - first + 1));
            std::ranges::replace(separated, '/', '\\');
            return separated;
        }

        /// Gives the form paths are compared in.
        ///
        /// @param path The path as it was given.
        /// @return Separate's, its ASCII letters in lower case.
        std::string Fold(std::string_view path)
        {
            std::string folded = Separate(path);
            std::ranges::transform(folded, folded.begin(), [](char c)
            {
                return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
            });
            return folded;
        }

        /// Gives what the paths of a directory's files start with.
        ///
        /// @param path The directory's path.
        /// @return The start, empty for the root.
        std::string Inside(std::string_view path)
        {
            std::string start = Fold(path);
            if (!start.empty())
            {
                start += '\\';
            }
            return start;
        }
    }

    std::span<const std::byte> ProvidedFile::GetContents() const
    {
        std::scoped_lock lock(mutex);
        if (compose)
        {
            contents = compose();
            compose = nullptr;
        }
        return contents;
    }

    void ProvidedFile::Abandon() const
    {
        std::scoped_lock lock(mutex);
        compose = nullptr;
    }

    void ProvidedFiles::Add(std::string_view path, std::shared_ptr<const ProvidedFile> file)
    {
        std::unique_lock lock(mutex);
        files.insert_or_assign(Fold(path), Item{ Separate(path), std::move(file) });
    }

    std::shared_ptr<const ProvidedFile> ProvidedFiles::Remove(std::string_view path)
    {
        std::unique_lock lock(mutex);
        const auto found = files.find(Fold(path));
        if (found == files.end())
        {
            return nullptr;
        }
        std::shared_ptr<const ProvidedFile> file = std::move(found->second.File);
        files.erase(found);
        return file;
    }

    std::shared_ptr<const ProvidedFile> ProvidedFiles::Find(std::string_view path) const
    {
        std::shared_lock lock(mutex);
        const auto found = files.find(Fold(path));
        return found == files.end() ? nullptr : found->second.File;
    }

    bool ProvidedFiles::HasDirectory(std::string_view path) const
    {
        const std::string start = Inside(path);
        std::shared_lock lock(mutex);
        const auto first = files.lower_bound(start);
        return first != files.end() && first->first.starts_with(start);
    }

    std::vector<ProvidedFiles::Entry> ProvidedFiles::List(std::string_view path) const
    {
        const std::string start = Inside(path);
        std::vector<Entry> entries;
        std::shared_lock lock(mutex);
        for (auto item = files.lower_bound(start); item != files.end() && item->first.starts_with(start); ++item)
        {
            const std::size_t end = item->first.find('\\', start.size());
            if (end == std::string::npos)
            {
                entries.push_back({ item->second.Path.substr(start.size()), item->second.File });
                continue;
            }
            // The files under a directory may have others of this one sorted between them.
            const std::string directory = item->first.substr(start.size(), end - start.size());
            const bool listed = std::ranges::any_of(entries, [&directory](const Entry& entry)
            {
                return !entry.File && Fold(entry.Name) == directory;
            });
            if (!listed)
            {
                entries.push_back({ item->second.Path.substr(start.size(), end - start.size()), nullptr });
            }
        }
        return entries;
    }

    std::vector<std::string> ProvidedFiles::GetPaths() const
    {
        std::shared_lock lock(mutex);
        std::vector<std::string> paths;
        paths.reserve(files.size());
        for (const auto& [key, item] : files)
        {
            paths.push_back(item.Path);
        }
        return paths;
    }
}
