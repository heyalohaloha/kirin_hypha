#include "../../src/HyphaMeasureWindowsPath.h"
#include <cassert>
#include <string>
#include <iostream>

int main()
{
    using hypha::measure_file::ordinaryLocalInstallPath;
    std::wstring path = L"C:\\Users\\" L"\u65e5\u672c \u4f8b\\OneDrive\\\u4f5c\u54c1 \u539f\u672c\\";
    for (int i = 0; i < 9; ++i) path += LR"(Folder 123456789012345678901234567890\)";
    const std::wstring prefix = LR"(\\?\)";
    for (const auto* leaf : {L"\u7d50\u679c.hyphameasure", L"\u7d50\u679c.csv", L".h55ab"})
    {
        const auto absolute = path + leaf;
        assert (absolute.size() >= 260);
        assert (ordinaryLocalInstallPath (absolute) == prefix + absolute);
        assert (ordinaryLocalInstallPath (prefix + absolute) == prefix + absolute);
    }
    const auto shortPath = std::wstring (L"C:\\Users\\" L"\u8a66\u9a13 \u4f8b\\\u7d50\u679c.hyphameasure");
    assert (ordinaryLocalInstallPath (shortPath) == shortPath);
    for (const auto* odd : {LR"(..\take.csv)", LR"(NUL\take.csv)", L"Com\u00b3\\take.csv",
                            LR"(folder.\take.csv)", LR"(folder \take.csv)", LR"(\take.csv)",
                            LR"(folder/take.csv)", L"stream:other"})
    {
        assert (ordinaryLocalInstallPath (path + odd) == path + odd);
    }
    for (const auto ch : {wchar_t(1), wchar_t(9), wchar_t(10), wchar_t(31)})
    {
        const auto invalid = path + L"label" + ch + L".csv";
        assert (ordinaryLocalInstallPath (invalid) == invalid);
    }
    const auto unc = LR"(\\nas\share\)" + path.substr(3) + L"out.csv";
    assert (ordinaryLocalInstallPath (unc) == unc);
    const auto relative = path.substr (3) + L"\u7d50\u679c.csv";
    assert (ordinaryLocalInstallPath (relative) == relative);
    std::cout << "21 local path boundary checks, no Windows filesystem/OneDrive operation\n";
}
