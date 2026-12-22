#include "Resource/PackFileWriter.h"
#include "Resource/PackFileFormat.h"

#include <algorithm>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace Himii
{
    namespace
    {
        struct PreparedEntry
        {
            std::string Path;
            const std::filesystem::path* Source;
            PackFileFormat::Entry Metadata;
        };

        void WriteContents(const std::filesystem::path& destination, const PackFileFormat::Header& header,
                           const std::vector<PreparedEntry>& entries, uint64_t total,
                           const PackFileWriter::ProgressCallback& progress)
        {
            std::ofstream output(destination, std::ios::binary | std::ios::trunc);
            output.exceptions(std::ios::badbit | std::ios::failbit);
            if (!PackFileFormat::WriteHeader(output, header))
                throw std::runtime_error("Cannot write package header.");
            for (const auto& entry : entries)
                if (!PackFileFormat::WriteEntry(output, entry.Path, entry.Metadata))
                    throw std::runtime_error("Cannot write index entry: " + entry.Path);

            uint64_t written = 0;
            std::vector<char> buffer(1024 * 1024);
            for (const auto& entry : entries)
            {
                std::ifstream input(*entry.Source, std::ios::binary);
                if (!input)
                    throw std::runtime_error("Cannot open source: " + entry.Source->u8string());
                uint64_t remaining = entry.Metadata.StoredSize;
                while (remaining > 0)
                {
                    const auto count = static_cast<std::streamsize>(std::min<uint64_t>(remaining, buffer.size()));
                    if (!input.read(buffer.data(), count))
                        throw std::runtime_error("Incomplete source: " + entry.Source->u8string());
                    output.write(buffer.data(), count);
                    remaining -= static_cast<uint64_t>(count);
                    written += static_cast<uint64_t>(count);
                    if (progress)
                        progress(written, total);
                }
                if (input.peek() != std::char_traits<char>::eof() || input.bad())
                    throw std::runtime_error("Source changed or could not be read: " + entry.Source->u8string());
            }
            output.close();
        }
    }

    bool PackFileWriter::Write(const std::filesystem::path& outputPath,
                               const std::vector<PackInputEntry>& entries, std::string& errorMessage,
                               const ProgressCallback& progress)
    {
        errorMessage.clear();
        try
        {
            if (outputPath.empty() || entries.empty() || entries.size() > std::numeric_limits<uint32_t>::max())
                throw std::runtime_error("Invalid output path or entry count.");
            PackFileFormat::Header header;
            header.EntryCount = static_cast<uint32_t>(entries.size());
            std::vector<PreparedEntry> sorted;
            sorted.reserve(entries.size());
            for (const auto& entry : entries)
            {
                auto path = entry.RelativePath;
                std::replace(path.begin(), path.end(), '\\', '/');
                if (!PackFileFormat::IsValidPath(path))
                    throw std::runtime_error("Invalid package path: " + path);
                header.DataOffset += PackFileFormat::FixedEntrySize + path.size();
                sorted.push_back({std::move(path), &entry.SourcePath, {}});
            }
            std::sort(sorted.begin(), sorted.end(), [](const auto& left, const auto& right)
            {
                return left.Path < right.Path;
            });

            uint64_t offset = 0;
            const auto maximum = static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max());
            const bool replacing = std::filesystem::exists(outputPath);
            for (size_t index = 0; index < sorted.size(); ++index)
            {
                auto& entry = sorted[index];
                if (index && sorted[index - 1].Path == entry.Path)
                    throw std::runtime_error("Duplicate package path: " + entry.Path);
                if (!std::filesystem::is_regular_file(*entry.Source)
                    || (replacing && std::filesystem::equivalent(outputPath, *entry.Source)))
                    throw std::runtime_error("Invalid source file: " + entry.Source->u8string());
                const auto size = std::filesystem::file_size(*entry.Source);
                if (size > maximum - header.DataOffset - offset)
                    throw std::runtime_error("Package exceeds the supported file size.");
                entry.Metadata.DataOffset = offset;
                entry.Metadata.StoredSize = entry.Metadata.OriginalSize = size;
                offset += size;
            }

            if (!outputPath.parent_path().empty())
                std::filesystem::create_directories(outputPath.parent_path());
            auto temporary = outputPath;
            temporary += ".tmp";
            if (std::filesystem::exists(std::filesystem::symlink_status(temporary)))
                throw std::runtime_error("Temporary file already exists: " + temporary.u8string());
            try
            {
                WriteContents(temporary, header, sorted, offset, progress);
                std::filesystem::rename(temporary, outputPath);
            }
            catch (...)
            {
                std::error_code cleanupError;
                std::filesystem::remove(temporary, cleanupError);
                throw;
            }
            return true;
        }
        catch (const std::exception& exception)
        {
            errorMessage = outputPath.u8string() + ": " + exception.what();
            return false;
        }
    }
}
