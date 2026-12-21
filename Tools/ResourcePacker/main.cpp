#include "Resource/PackFileWriter.h"

#include <iostream>
#include <stdexcept>

namespace
{
    using PackInputEntry = Himii::PackFileWriter::PackInputEntry;

    void CollectFiles(const std::filesystem::path& root, const std::string& prefix,
                      std::vector<PackInputEntry>& entries)
    {
        if (!std::filesystem::is_directory(root))
            throw std::runtime_error("Missing input directory: " + root.u8string());
        for (const auto& file : std::filesystem::recursive_directory_iterator(root))
        {
            if (!file.is_regular_file())
                continue;
            auto path = file.path().lexically_relative(root).generic_u8string();
            if (!prefix.empty())
                path = prefix + "/" + path;
            entries.push_back({std::move(path), file.path()});
        }
    }
}

int main(int argumentCount, char **arguments)
try
{
    std::filesystem::path outputPath;
    std::vector<PackInputEntry> entries;

    for (int argumentIndex = 1; argumentIndex < argumentCount; ++argumentIndex)
    {
        const std::string argument = arguments[argumentIndex];
        if (argument == "--output" && argumentIndex + 1 < argumentCount)
        {
            outputPath = arguments[++argumentIndex];
        }
        else if (argument == "--root" && argumentIndex + 2 < argumentCount)
        {
            const std::filesystem::path rootDirectory = arguments[++argumentIndex];
            const auto pathPrefix = std::filesystem::path(arguments[++argumentIndex]).generic_u8string();
            CollectFiles(rootDirectory, pathPrefix, entries);
        }
        else
        {
            std::cerr << "Usage: ResourcePacker --root <dir> <prefix> [--root <dir> <prefix> ...] --output <file.hpck>"
                      << std::endl;
            return 1;
        }
    }

    if (outputPath.empty() || entries.empty())
    {
        std::cerr << "ResourcePacker: missing --output or no input files." << std::endl;
        return 1;
    }

    std::string errorMessage;
    if (!Himii::PackFileWriter::Write(outputPath, entries, errorMessage))
    {
        std::cerr << "ResourcePacker: " << errorMessage << std::endl;
        return 1;
    }

    std::cout << "ResourcePacker: wrote " << entries.size() << " entries to " << outputPath << std::endl;
    return 0;
}
catch (const std::exception& exception)
{
    std::cerr << "ResourcePacker: " << exception.what() << std::endl;
    return 1;
}
