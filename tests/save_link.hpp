#pragma once
#include <filesystem>
#include <stdexcept>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#include <winioctl.h>
#include <cstdio>
#include <cstring>

// An unprivileged Windows account may create directory junctions but
// lack SeCreateSymbolicLinkPrivilege. Exercise a real reparse point there.
static void makeLink(const std::filesystem::path& file,const std::filesystem::path& link) {
    namespace fs=std::filesystem;
    std::error_code ec;
    fs::create_symlink(file,link,ec);
    if(!ec) return;
    if(ec.value()!=ERROR_PRIVILEGE_NOT_HELD) throw std::system_error(ec);
    std::puts("No file symlink privilege. Testing NTFS directory junction rejection.");
    const auto target=link.parent_path()/"target";
    fs::create_directory(target);
    fs::create_directory(link);
    const auto name=L"\\??\\"+fs::absolute(target).native();
    struct MountPoint {
        DWORD tag;
        WORD size,reserved,substituteOffset,substituteLength,printOffset,printLength;
        wchar_t paths[2048];
    } data{};
    if(name.size()+2>std::size(data.paths)) throw std::length_error("junction target");
    data.tag=IO_REPARSE_TAG_MOUNT_POINT;
    data.substituteLength=WORD(name.size()*sizeof(wchar_t));
    data.printOffset=WORD(data.substituteLength+sizeof(wchar_t));
    data.size=WORD(8+data.printOffset+sizeof(wchar_t));
    std::memcpy(data.paths,name.data(),data.substituteLength);
    auto handle=CreateFileW(link.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(handle==INVALID_HANDLE_VALUE) throw std::system_error(GetLastError(),std::system_category());
    DWORD returned;
    const auto ok=DeviceIoControl(handle,FSCTL_SET_REPARSE_POINT,&data,8+data.size,
                                  nullptr,0,&returned,nullptr);
    const auto error=GetLastError();
    CloseHandle(handle);
    if(!ok) throw std::system_error(error,std::system_category());
}
#else
#include <unistd.h>
static void makeLink(const std::filesystem::path& file,const std::filesystem::path& link) {
    std::filesystem::create_symlink(file,link);
}
#endif
