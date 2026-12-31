// Bootstrap for the portable Windows build. No installer or persistent runtime cache.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <compressapi.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <array>
#include <stdexcept>

namespace fs = std::filesystem;

struct Entry
{
    int id;
    const wchar_t* path;
    size_t bytes;
    std::array<unsigned char, 32> digest;
};

constexpr Entry files[] = {
#include "payload.inc"
};

namespace
{
    void require(bool ok)
    {
        if (!ok)
            throw std::runtime_error("portable startup");
    }

    struct Session
    {
        fs::path root;
        DECOMPRESSOR_HANDLE codec = nullptr;

        ~Session()
        {
            if (codec)
                CloseDecompressor(codec);
            std::error_code ec;
            if (!root.empty())
                fs::remove_all(root, ec);
        }

        void extract()
        {
            wchar_t local[MAX_PATH];
            require(SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local)));
            GUID id;
            wchar_t guid[40];
            require(SUCCEEDED(CoCreateGuid(&id)) && StringFromGUID2(id, guid, 40) > 0);
            auto dir = fs::path(local) / (std::wstring(L"VectorRF-") + guid);
            require(fs::create_directory(dir));
            root = dir;
            require(CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &codec));
            std::vector<unsigned char> data;
            for (auto& f : files)
            {
                HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(f.id), RT_RCDATA);
                require(res != nullptr);
                auto* src = LockResource(LoadResource(nullptr, res));
                size_t actual = 0;
                data.resize(f.bytes);
                require(
                    src && Decompress(codec, src, SizeofResource(nullptr, res), data.data(), data.size(), &actual) && actual == f.bytes);
                std::array<unsigned char, 32> hash;
                require(
                    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, data.data(), ULONG(actual), hash.data(), ULONG(hash.size())) == 0 &&
                    hash == f.digest);
                const auto path = root / f.path;
                fs::create_directories(path.parent_path());
                std::ofstream out(path, std::ios::binary);
                out.write(reinterpret_cast<char*>(data.data()), actual);
                out.close();
                require(out.good());
            }
        }

        int run(const wchar_t* args)
        {
            const auto exe = root / L"bin/VectorRF.exe";
            require(SetEnvironmentVariableW(L"VECTORRF_PORTABLE", L"1"));
            require(SetEnvironmentVariableW(L"QT_PLUGIN_PATH", (root / L"bin/plugins").c_str()));
            SetEnvironmentVariableW(L"QT_QPA_PLATFORM_PLUGIN_PATH", nullptr);
            std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION proc{};
            require(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &proc));
            CloseHandle(proc.hThread);
            WaitForSingleObject(proc.hProcess, INFINITE);
            DWORD status = 1;
            GetExitCodeProcess(proc.hProcess, &status);
            CloseHandle(proc.hProcess);
            return int(status);
        }
    };
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int)
{
    try
    {
        SetDllDirectoryW(L"");
        Session session;
        session.extract();
        return session.run(args);
    }
    catch (...)
    {
        MessageBoxW(nullptr,
            L"VectorRF konnte nicht gestartet werden. Bitte Datei, Speicherplatz "
            L"und Schreibrechte im Benutzerprofil prüfen.",
            L"VectorRF", MB_OK | MB_ICONERROR);
        return 1;
    }
}
