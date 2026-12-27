#pragma once
#include <filesystem>
namespace hypha::tests
{
inline std::filesystem::path auditEntryWithPhysicalParent (const std::filesystem::path& entry)
{
    // The caller passes an existing test scratch parent. Fail on a missing
    // parent; never turn a guess at a path into a permitted cleanup target.
    return std::filesystem::canonical (entry.parent_path()) / entry.filename();
}
}
