#include "validation.hpp"
#include <bcrypt.h>
#include <array>
#include <fstream>
namespace vofelo::extensions::validation
{
void NoLinks(const fs::path& path)
{
    auto flags = GetFileAttributes(path.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES)
    {
        auto code = GetLastError();
        Require(code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND);
    }
    else
        Require(!(flags & FILE_ATTRIBUTE_REPARSE_POINT));
}
namespace
{
std::wstring Hex(const BYTE (&bytes)[32])
{
    constexpr auto hex = L"0123456789abcdef";
    std::wstring result;
    for (auto byte : bytes)
    {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}
} // namespace
std::wstring ArchiveDigest(std::string_view data)
{
    BYTE bytes[32]{};
    Require(data.size() <= ULONG_MAX && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                                                   reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                                                   ULONG(data.size()), bytes, sizeof(bytes)) >= 0);
    return Hex(bytes);
}
std::wstring Digest(const fs::path& file)
{
    BCRYPT_HASH_HANDLE hash = nullptr;
    Require(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) >= 0);
    std::unique_ptr<void, decltype(&BCryptDestroyHash)> release(hash, BCryptDestroyHash);
    std::ifstream input(file, std::ios::binary);
    std::array<BYTE, 65536> buffer{};
    while (input)
    {
        input.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
        Require(BCryptHashData(hash, buffer.data(), ULONG(input.gcount()), 0) >= 0);
    }
    Require(input.eof() && !input.bad());
    BYTE bytes[32]{};
    Require(BCryptFinishHash(hash, bytes, sizeof(bytes), 0) >= 0);
    return Hex(bytes);
}

void CheckPackagePath(const fs::path& root)
{
    NoLinks(root.parent_path().parent_path());
    NoLinks(root.parent_path());
    NoLinks(root);
    NoLinks(root / L"plugin.json");
}
} // namespace vofelo::extensions::validation
