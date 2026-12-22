// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// The SFTP worker end to end, without ssh and without a network: the test starts itself as a
// small in-memory SFTP v3 server on the same three pipes ssh would use, then lists, downloads
// and uploads through the real connection and worker code. The server offers hostile names,
// slow folders and files (to cancel in the middle), a folder that takes no new file, and can drop
// the link in the middle of an upload; a second run offers no posix-rename extension.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "TermSftpWorker.h"

namespace {

int g_failures = 0;
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++; \
        } \
    } while (0)

unsigned char Pattern(size_t i, unsigned seed)
{
    return static_cast<unsigned char>((i * 31u + seed) & 0xFFu);
}

std::string Blob(size_t n, unsigned seed)
{
    std::string s(n, '\0');
    for (size_t i = 0; i < n; i++)
        s[i] = static_cast<char>(Pattern(i, seed));
    return s;
}

// ---------------------------------------------------------------- the fake server (child mode)

struct Node {
    int kind = 0;   // 0 file, 1 folder, 2 link
    std::string data;
};

struct Server {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    std::map<std::string, Node> fs;
    std::map<std::string, std::pair<std::string, bool>> handles;   // handle -> (path, listed)
    int next_handle = 0;
    bool posix_rename = true;
    std::string reply;

    bool ReadAll(void *p, size_t n)
    {
        char *c = static_cast<char *>(p);
        while (n > 0) {
            DWORD got = 0;
            if (!ReadFile(in, c, static_cast<DWORD>(n), &got, nullptr) || got == 0)
                return false;
            c += got;
            n -= got;
        }
        return true;
    }
    void U32(uint32_t v)
    {
        char b[4] = {static_cast<char>(v >> 24), static_cast<char>(v >> 16), static_cast<char>(v >> 8),
                     static_cast<char>(v)};
        reply.append(b, 4);
    }
    void U64(uint64_t v)
    {
        U32(static_cast<uint32_t>(v >> 32));
        U32(static_cast<uint32_t>(v));
    }
    void Str(const std::string &s)
    {
        U32(static_cast<uint32_t>(s.size()));
        reply += s;
    }
    void Begin(int type, uint32_t id)
    {
        reply.assign(4, '\0');
        reply.push_back(static_cast<char>(type));
        U32(id);
    }
    bool Send()
    {
        uint32_t n = static_cast<uint32_t>(reply.size() - 4);
        reply[0] = static_cast<char>(n >> 24);
        reply[1] = static_cast<char>(n >> 16);
        reply[2] = static_cast<char>(n >> 8);
        reply[3] = static_cast<char>(n);
        DWORD put = 0;
        return WriteFile(out, reply.data(), static_cast<DWORD>(reply.size()), &put, nullptr) && put == reply.size();
    }
    bool Status(uint32_t id, uint32_t code)
    {
        Begin(SFTP_FXP_STATUS, id);
        U32(code);
        Str("");
        Str("");
        return Send();
    }
    void Attrs(const Node &n)
    {
        U32(SFTP_ATTR_SIZE | SFTP_ATTR_PERMISSIONS | SFTP_ATTR_ACMODTIME);
        U64(n.data.size());
        U32(n.kind == 1 ? 040755u : n.kind == 2 ? 0120777u : 0100644u);
        U32(1700000000u);
        U32(1700000000u);
    }
    void Fill()
    {
        fs["/"].kind = 1;
        fs["/slow"].kind = 1;   // every OPENDIR under it takes a while
        for (const char *d : {"/slow/d1", "/slow/d2", "/slow/d3", "/slow/d4", "/slow/d5"}) {
            fs[d].kind = 1;
            fs[std::string(d) + "/f.txt"].data = "slow";
        }
        fs["/alias"].kind = 1;
        fs["/alias/PASSWO~1.KDB"].data = "from the server";
        fs["/alias/ok.txt"].data = "fine";
        fs["/x"].kind = 1;
        fs["/x/slowup"].kind = 1;     // slow WRITEs
        fs["/x/inplace"].kind = 1;    // no new file can be created here
        fs["/x/inplace/keep.txt"].data = "old";
        fs["/x/dropzone"].kind = 1;   // the link dies at the first WRITE
        fs["/home"].kind = 1;
        fs["/home/big.bin"].data = Blob(300000, 7);
        fs["/home/slow.bin"].data = Blob(4000000, 9);
        fs["/home/tree"].kind = 1;
        fs["/home/tree/a.txt"].data = "alpha";
        fs["/home/tree/File.txt"].data = "upper";
        fs["/home/tree/file.txt"].data = "lower";
        fs["/home/tree/CON"].data = "device";
        fs["/home/tree/trail."].data = "dot";
        fs["/home/tree/link"].kind = 2;
        fs["/home/tree/sub"].kind = 1;
        fs["/home/tree/sub/b.txt"].data = Blob(70000, 3);
        fs["/home/tree/evil"].kind = 1;
        fs["/home/tree/evil/ok.txt"].data = "escape";
    }
    // Direct children of dir; "/home/tree/evil" also lists names no client may use.
    std::vector<std::pair<std::string, Node>> Children(const std::string &dir)
    {
        std::vector<std::pair<std::string, Node>> list;
        std::string prefix = dir == "/" ? dir : dir + "/";
        for (const auto &it : fs)
            if (it.first.size() > prefix.size() && it.first.compare(0, prefix.size(), prefix) == 0 &&
                it.first.find('/', prefix.size()) == std::string::npos)
                list.push_back({it.first.substr(prefix.size()), it.second});
        if (dir == "/home/tree/evil") {
            Node f;
            f.data = "escape";
            for (const char *name : {".", "..", "../../escaped.txt", "x/y.txt", "..\\escaped.txt", "c:evil.txt",
                                     "bad\xFFname"})
                list.push_back({name, f});
            list.push_back({std::string("nul\0byte", 8), f});
        }
        return list;
    }
    int Run()
    {
        Fill();
        std::vector<unsigned char> pkt;
        for (;;) {
            unsigned char head[4];
            if (!ReadAll(head, 4))
                return 0;
            uint32_t len = (uint32_t(head[0]) << 24) | (uint32_t(head[1]) << 16) | (uint32_t(head[2]) << 8) | head[3];
            if (len < 1 || len > 300000)
                return 2;
            pkt.resize(len);
            if (!ReadAll(pkt.data(), len))
                return 0;
            size_t pos = 1;
            auto u32 = [&]() {
                uint32_t v = 0;
                for (int i = 0; i < 4 && pos < pkt.size(); i++)
                    v = (v << 8) | pkt[pos++];
                return v;
            };
            auto u64 = [&]() {
                uint64_t hi = u32();
                return (hi << 32) | u32();
            };
            auto str = [&]() {
                uint32_t n = u32();
                std::string s;
                if (pos + n <= pkt.size())
                    s.assign(reinterpret_cast<char *>(pkt.data()) + pos, n);
                pos += n;
                return s;
            };
            int type = pkt[0];
            if (type == SFTP_FXP_INIT) {
                reply.assign(4, '\0');
                reply.push_back(static_cast<char>(SFTP_FXP_VERSION));
                U32(3);
                if (posix_rename) {
                    Str("fsync@openssh.com");
                    Str("1");
                    Str(SFTP_EXT_POSIX_RENAME);
                    Str("1");
                }
                if (!Send())
                    return 0;
                continue;
            }
            uint32_t id = u32();
            bool ok = true;
            switch (type) {
            case SFTP_FXP_REALPATH: {
                std::string path = str();
                Begin(SFTP_FXP_NAME, id);
                U32(1);
                Str(path == "." ? "/home" : path);
                Str("");
                U32(0);
                ok = Send();
                break;
            }
            case SFTP_FXP_LSTAT:
            case SFTP_FXP_STAT: {
                auto it = fs.find(str());
                if (it == fs.end()) {
                    ok = Status(id, SFTP_FX_NO_SUCH_FILE);
                } else {
                    Begin(SFTP_FXP_ATTRS, id);
                    Attrs(it->second);
                    ok = Send();
                }
                break;
            }
            case SFTP_FXP_OPENDIR: {
                std::string path = str();
                auto it = fs.find(path);
                if (path.compare(0, 5, "/slow") == 0)
                    Sleep(120);   // gives the cancel test time to cancel during the scan
                if (it == fs.end() || it->second.kind != 1) {
                    ok = Status(id, SFTP_FX_NO_SUCH_FILE);
                } else {
                    std::string h = "h" + std::to_string(next_handle++);
                    handles[h] = {path, false};
                    Begin(SFTP_FXP_HANDLE, id);
                    Str(h);
                    ok = Send();
                }
                break;
            }
            case SFTP_FXP_READDIR: {
                auto it = handles.find(str());
                if (it == handles.end() || it->second.second) {
                    ok = Status(id, it == handles.end() ? SFTP_FX_FAILURE : SFTP_FX_EOF);
                } else {
                    it->second.second = true;
                    auto children = Children(it->second.first);
                    Begin(SFTP_FXP_NAME, id);
                    U32(static_cast<uint32_t>(children.size()));
                    for (const auto &c : children) {
                        Str(c.first);
                        Str("longname is never read");
                        Attrs(c.second);
                    }
                    ok = Send();
                }
                break;
            }
            case SFTP_FXP_OPEN: {
                std::string path = str();
                uint32_t flags = u32();
                auto it = fs.find(path);
                if (flags & SFTP_FXF_WRITE) {
                    if (it != fs.end() && it->second.kind != 0) {
                        ok = Status(id, SFTP_FX_FAILURE);
                        break;
                    }
                    if ((flags & SFTP_FXF_EXCL) && path.find("/inplace/") != std::string::npos) {
                        ok = Status(id, SFTP_FX_PERMISSION_DENIED);
                        break;
                    }
                    if ((flags & SFTP_FXF_EXCL) && it != fs.end()) {
                        ok = Status(id, SFTP_FX_FAILURE);
                        break;
                    }
                    fs[path].data.clear();
                } else if (it == fs.end() || it->second.kind != 0) {
                    ok = Status(id, SFTP_FX_NO_SUCH_FILE);
                    break;
                }
                std::string h = "h" + std::to_string(next_handle++);
                handles[h] = {path, false};
                Begin(SFTP_FXP_HANDLE, id);
                Str(h);
                ok = Send();
                break;
            }
            case SFTP_FXP_FSTAT: {
                auto it = handles.find(str());
                if (it == handles.end()) {
                    ok = Status(id, SFTP_FX_FAILURE);
                } else {
                    Begin(SFTP_FXP_ATTRS, id);
                    Attrs(fs[it->second.first]);
                    ok = Send();
                }
                break;
            }
            case SFTP_FXP_READ: {
                auto it = handles.find(str());
                uint64_t offset = u64();
                uint32_t want = u32();
                if (it == handles.end()) {
                    ok = Status(id, SFTP_FX_FAILURE);
                    break;
                }
                if (it->second.first == "/home/slow.bin")
                    Sleep(15);   // gives the cancel test time to cancel
                const std::string &data = fs[it->second.first].data;
                if (offset >= data.size()) {
                    ok = Status(id, SFTP_FX_EOF);
                } else {
                    // Short reads on purpose: the client must ask for the rest.
                    size_t n = std::min<size_t>({want, data.size() - static_cast<size_t>(offset), 20000});
                    Begin(SFTP_FXP_DATA, id);
                    Str(data.substr(static_cast<size_t>(offset), n));
                    ok = Send();
                }
                break;
            }
            case SFTP_FXP_WRITE: {
                auto it = handles.find(str());
                uint64_t offset = u64();
                std::string data = str();
                if (it == handles.end()) {
                    ok = Status(id, SFTP_FX_FAILURE);
                    break;
                }
                if (it->second.first.find("/dropzone/") != std::string::npos)
                    return 0;    // the link drops in the middle of an upload
                if (it->second.first.find("/slowup/") != std::string::npos)
                    Sleep(5);    // gives the cancel test time to cancel
                std::string &file = fs[it->second.first].data;
                if (file.size() < offset + data.size())
                    file.resize(static_cast<size_t>(offset) + data.size());
                std::memcpy(&file[static_cast<size_t>(offset)], data.data(), data.size());
                ok = Status(id, SFTP_FX_OK);
                break;
            }
            case SFTP_FXP_MKDIR: {
                std::string path = str();
                if (fs.count(path)) {
                    ok = Status(id, SFTP_FX_FAILURE);
                } else {
                    fs[path].kind = 1;
                    ok = Status(id, SFTP_FX_OK);
                }
                break;
            }
            case SFTP_FXP_CLOSE:
                ok = Status(id, handles.erase(str()) ? SFTP_FX_OK : SFTP_FX_FAILURE);
                break;
            case SFTP_FXP_REMOVE: {
                auto it = fs.find(str());
                if (it == fs.end() || it->second.kind == 1) {
                    ok = Status(id, SFTP_FX_NO_SUCH_FILE);
                } else {
                    fs.erase(it);
                    ok = Status(id, SFTP_FX_OK);
                }
                break;
            }
            case SFTP_FXP_RENAME:
            case SFTP_FXP_EXTENDED: {
                // v3 RENAME never replaces; posix-rename does, when this server offers it.
                bool posix = type == SFTP_FXP_EXTENDED;
                if (posix && (!posix_rename || str() != SFTP_EXT_POSIX_RENAME)) {
                    ok = Status(id, SFTP_FX_OP_UNSUPPORTED);
                    break;
                }
                std::string from = str(), to = str();
                auto it = fs.find(from);
                if (it == fs.end() || (!posix && fs.count(to))) {
                    ok = Status(id, SFTP_FX_FAILURE);
                } else {
                    Node moved = it->second;
                    fs.erase(it);
                    fs[to] = moved;
                    ok = Status(id, SFTP_FX_OK);
                }
                break;
            }
            default:
                ok = Status(id, SFTP_FX_OP_UNSUPPORTED);
            }
            if (!ok)
                return 0;
        }
    }
};

// ---------------------------------------------------------------- the client side (the test)

constexpr UINT kEvent = WM_APP + 1, kAsk = WM_APP + 2;

struct Client {
    HWND window = nullptr;
    tmt::TermSftpWorker worker;
    std::deque<std::unique_ptr<tmt::TermSftpEvent>> events;
    tmt::TermSftpAnswer answer = tmt::TermSftpAnswer::Cancel;
    int asked = 0;
    bool cancel_on_progress = false;
    DWORD cancel_at = 0;   // tick at which to cancel; 0 = never

    std::unique_ptr<tmt::TermSftpEvent> Wait(tmt::TermSftpEvent::Type type)
    {
        DWORD deadline = GetTickCount() + 30000;
        for (;;) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.hwnd == window && msg.message == kEvent) {
                    events.emplace_back(reinterpret_cast<tmt::TermSftpEvent *>(msg.lParam));
                } else if (msg.hwnd == window && msg.message == kAsk) {
                    asked++;
                    CHECK(!worker.Question().empty());
                    worker.Answer(answer);
                } else {
                    DispatchMessageW(&msg);
                }
            }
            while (!events.empty()) {
                std::unique_ptr<tmt::TermSftpEvent> e = std::move(events.front());
                events.pop_front();
                if (e->type == type || e->type == tmt::TermSftpEvent::Closed)
                    return e;
            }
            if (cancel_on_progress && worker.Progress().bytes_done > 0) {
                cancel_on_progress = false;
                worker.CancelTransfer();
            }
            if (cancel_at && static_cast<LONG>(GetTickCount() - cancel_at) >= 0) {
                cancel_at = 0;
                worker.CancelTransfer();
            }
            if (static_cast<LONG>(GetTickCount() - deadline) > 0) {
                CHECK(!"timed out waiting for the worker");
                auto e = std::make_unique<tmt::TermSftpEvent>();
                e->type = tmt::TermSftpEvent::Closed;
                return e;
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
    }
    std::vector<tmt::TermSftpEntry> List(const std::string &dir)
    {
        worker.List(dir);
        auto e = Wait(tmt::TermSftpEvent::Listed);
        CHECK(e->type == tmt::TermSftpEvent::Listed && e->remote_dir == dir);
        return e->entries;
    }
};

const tmt::TermSftpEntry *Find(const std::vector<tmt::TermSftpEntry> &list, const std::string &name)
{
    for (const tmt::TermSftpEntry &e : list)
        if (e.name == name)
            return &e;
    return nullptr;
}

bool ReadFileAll(const std::wstring &path, std::string *out)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    out->clear();
    char buf[65536];
    DWORD got = 0;
    while (ReadFile(f, buf, sizeof buf, &got, nullptr) && got > 0)
        out->append(buf, got);
    CloseHandle(f);
    return true;
}

bool WriteFileAll(const std::wstring &path, const std::string &data)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    DWORD put = 0;
    BOOL ok = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &put, nullptr);
    CloseHandle(f);
    return ok && put == data.size();
}

bool Exists(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Every file under dir, relative, upper-cased names kept as on disk.
void Walk(const std::wstring &dir, const std::wstring &rel, std::vector<std::wstring> *out)
{
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        std::wstring r = rel.empty() ? fd.cFileName : rel + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            Walk(dir + L"\\" + fd.cFileName, r, out);
        else
            out->push_back(r);
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}

void RemoveTree(const std::wstring &dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            std::wstring p = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(p);
            else
                DeleteFileW(p.c_str());
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    RemoveDirectoryW(dir.c_str());
}

bool Has(const std::vector<std::wstring> &files, const wchar_t *name)
{
    for (const std::wstring &f : files)
        if (f == name)
            return true;
    return false;
}

// Starts the worker against this exe as the fake server; false when it did not get ready.
bool StartSession(Client &c, bool posix_rename)
{
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    c.window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    std::string exe8;
    CHECK(tmt::TermSftpToUtf8(exe, &exe8));
    auto command = std::make_unique<TermWinSshArgv>();
    std::string arg0 = exe8, arg1 = "--fake-sftp-server", arg2 = "--no-posix-rename";
    command->argv[0] = arg0.data();
    command->argv[1] = arg1.data();
    command->argv[2] = posix_rename ? nullptr : arg2.data();
    command->argv[3] = nullptr;
    command->argc = posix_rename ? 2 : 3;
    std::vector<std::string> env = {"SystemRoot=C:\\Windows"};
    CHECK(c.worker.Start(*command, env, c.window, kEvent, kAsk) == 0);
    auto ready = c.Wait(tmt::TermSftpEvent::Ready);
    CHECK(ready->type == tmt::TermSftpEvent::Ready && ready->remote_dir == "/home");
    return ready->type == tmt::TermSftpEvent::Ready;
}

void EndSession(Client &c)
{
    c.worker.Stop();
    MSG msg;
    while (PeekMessageW(&msg, c.window, kEvent, kEvent, PM_REMOVE))
        delete reinterpret_cast<tmt::TermSftpEvent *>(msg.lParam);
    DestroyWindow(c.window);
}

tmt::TermLocalEntry LocalItem(const wchar_t *name, bool dir)
{
    tmt::TermLocalEntry e;
    e.name = name;
    e.dir = dir;
    return e;
}

// Downloads one server file into dir and returns its bytes ("<failed>" when it did not arrive).
std::string Fetch(Client &c, const std::string &remote_dir, const std::string &name, const std::wstring &dir)
{
    std::wstring wide;
    tmt::TermSftpToWide(name, &wide);
    DeleteFileW((dir + L"\\" + wide).c_str());
    const std::vector<tmt::TermSftpEntry> list = c.List(remote_dir);
    const tmt::TermSftpEntry *e = Find(list, name);
    std::string data = "<failed>";
    if (e) {
        c.worker.Download(remote_dir, {*e}, dir);
        auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
        if (done->type != tmt::TermSftpEvent::TransferDone || !done->ok || !ReadFileAll(dir + L"\\" + wide, &data))
            data = "<failed>";
    }
    return data;
}

bool HasPartFile(const std::vector<tmt::TermSftpEntry> &list)
{
    for (const tmt::TermSftpEntry &e : list)
        if (e.name.find(".part") != std::string::npos)
            return true;
    return false;
}

// A server without posix-rename: the finished upload takes its name with RENAME (after REMOVE of
// the old file), and a link that drops in the middle leaves a partial file the user is told about.
void RunWithoutPosixRename(const std::wstring &root)
{
    std::wstring up = root + L"\\up2", back = root + L"\\back2";
    CHECK(CreateDirectoryW(up.c_str(), nullptr) && CreateDirectoryW(back.c_str(), nullptr) &&
          CreateDirectoryW((up + L"\\dropzone").c_str(), nullptr));
    Client c;
    if (StartSession(c, false)) {
        CHECK(WriteFileAll(up + L"\\f.txt", "first"));
        c.worker.Upload(up, {LocalItem(L"f.txt", false)}, "/x");
        auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->ok && done->files == 1 && !done->partial);
        CHECK(Fetch(c, "/x", "f.txt", back) == "first");
        CHECK(WriteFileAll(up + L"\\f.txt", "second"));
        c.answer = tmt::TermSftpAnswer::Replace;
        c.worker.Upload(up, {LocalItem(L"f.txt", false)}, "/x");
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->ok && done->files == 1 && !done->partial && c.asked == 1);
        CHECK(Fetch(c, "/x", "f.txt", back) == "second");
        CHECK(!HasPartFile(c.List("/x")));

        CHECK(WriteFileAll(up + L"\\dropzone\\big.bin", Blob(200000, 11)));
        c.worker.Upload(up, {LocalItem(L"dropzone", true)}, "/x");
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->type == tmt::TermSftpEvent::TransferDone && !done->ok && !done->cancelled && done->partial);
        CHECK(c.Wait(tmt::TermSftpEvent::Closed)->type == tmt::TermSftpEvent::Closed);
    }
    EndSession(c);
}

int RunClient()
{
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    std::wstring root = std::wstring(temp) + L"tmt-term-sftp-test-" + std::to_wstring(GetCurrentProcessId());
    RemoveTree(root);
    std::wstring down = root + L"\\down", up = root + L"\\up", back = root + L"\\back";
    CHECK(CreateDirectoryW(root.c_str(), nullptr) && CreateDirectoryW(down.c_str(), nullptr) &&
          CreateDirectoryW(up.c_str(), nullptr) && CreateDirectoryW(back.c_str(), nullptr));

    // The path rule: the file and the temporary name it is first written under must both fit.
    CHECK(tmt::TermSftpLocalPathFits(235, 5, false) && !tmt::TermSftpLocalPathFits(236, 5, false));
    CHECK(tmt::TermSftpLocalPathFits(10, 248, false) && !tmt::TermSftpLocalPathFits(10, 249, false));
    CHECK(tmt::TermSftpLocalPathFits(200, 46, true) && !tmt::TermSftpLocalPathFits(200, 47, true));
    CHECK(!tmt::TermSftpLocalPathFits(5, 0, false));

    Client c;
    if (!StartSession(c, true)) {
        EndSession(c);
        RemoveTree(root);
        return 1;
    }

    // Listing: names byte for byte, kinds from the attributes.
    std::vector<tmt::TermSftpEntry> home = c.List("/home");
    CHECK(home.size() == 3);
    const tmt::TermSftpEntry *big = Find(home, "big.bin"), *tree = Find(home, "tree"), *slow = Find(home, "slow.bin");
    CHECK(big && big->kind == SFTP_KIND_FILE && big->has_size && big->size == 300000);
    CHECK(tree && tree->kind == SFTP_KIND_DIR);
    std::vector<tmt::TermSftpEntry> evil = c.List("/home/tree/evil");
    CHECK(!Find(evil, ".") && !Find(evil, "..") && !Find(evil, "../../escaped.txt") && !Find(evil, "x/y.txt"));
    CHECK(!Find(evil, std::string("nul\0byte", 8)));
    CHECK(Find(evil, "ok.txt") && Find(evil, "bad\xFFname") && Find(evil, "..\\escaped.txt"));
    c.worker.List("/home/missing");
    CHECK(c.Wait(tmt::TermSftpEvent::ListFailed)->type == tmt::TermSftpEvent::ListFailed);

    // A file and a folder; the server reads short, so every chunk is asked for again.
    if (big && tree) {
        c.worker.Download("/home", {*big, *tree}, down);
        auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->ok && !done->cancelled);
        std::vector<std::wstring> files;
        Walk(down, L"", &files);
        std::string data;
        CHECK(ReadFileAll(down + L"\\big.bin", &data) && data == Blob(300000, 7));
        CHECK(ReadFileAll(down + L"\\tree\\a.txt", &data) && data == "alpha");
        CHECK(ReadFileAll(down + L"\\tree\\sub\\b.txt", &data) && data == Blob(70000, 3));
        CHECK(ReadFileAll(down + L"\\tree\\evil\\ok.txt", &data) && data == "escape");
        // Two names that differ only by case: the first one is kept, the second never replaces it.
        CHECK(Has(files, L"tree\\File.txt") != Has(files, L"tree\\file.txt"));
        CHECK(ReadFileAll(down + L"\\tree\\File.txt", &data) && data == "upper");
        // A link, a device name, a trailing dot, separators, a drive prefix, bad UTF-8: skipped.
        CHECK(files.size() == 5);
        CHECK(done->files == 5 && done->skipped == 7);
        CHECK(!Exists(down + L"\\tree\\link") && !Exists(down + L"\\tree\\evil\\evil.txt"));
        CHECK(!Exists(root + L"\\escaped.txt") && !Exists(down + L"\\escaped.txt") &&
              !Exists(down + L"\\tree\\escaped.txt"));
        for (const std::wstring &f : files)
            CHECK(f.find(L".part") == std::wstring::npos);

        // The same file again: asked once, "keep" leaves the local file alone.
        CHECK(WriteFileAll(down + L"\\big.bin", "mine"));
        c.answer = tmt::TermSftpAnswer::Skip;
        c.worker.Download("/home", {*big}, down);
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->ok && done->files == 0 && done->skipped == 1 && c.asked == 1);
        CHECK(ReadFileAll(down + L"\\big.bin", &data) && data == "mine");
        c.answer = tmt::TermSftpAnswer::Cancel;
        c.worker.Download("/home", {*big}, down);
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(!done->ok && done->cancelled && c.asked == 2);
        CHECK(ReadFileAll(down + L"\\big.bin", &data) && data == "mine");
        c.answer = tmt::TermSftpAnswer::Replace;
        c.worker.Download("/home", {*big}, down);
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->ok && done->files == 1 && c.asked == 3);
        CHECK(ReadFileAll(down + L"\\big.bin", &data) && data == Blob(300000, 7));
    }

    // Cancel in the middle: no part file stays and no final file appears.
    if (slow) {
        c.cancel_on_progress = true;
        c.worker.Download("/home", {*slow}, down);
        auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->cancelled && !done->ok);
        CHECK(!Exists(down + L"\\slow.bin"));
        std::vector<std::wstring> files;
        Walk(down, L"", &files);
        for (const std::wstring &f : files)
            CHECK(f.find(L".part") == std::wstring::npos);
        // The session is still usable after a cancel.
        CHECK(c.List("/home").size() == 3);
        // A Cancel that comes after its transfer ended cancels nothing: not the next listing (it
        // used to end the session), not the next transfer.
        c.worker.CancelTransfer();
        CHECK(c.List("/home").size() == 3);
        std::wstring late = root + L"\\late";
        CHECK(CreateDirectoryW(late.c_str(), nullptr));
        if (big) {
            c.worker.Download("/home", {*big}, late);
            done = c.Wait(tmt::TermSftpEvent::TransferDone);
            CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->ok && !done->cancelled && done->files == 1);
        }
    }

    // Cancel while a folder is still being scanned: "cancelled", not "connection lost", and the
    // session goes on.
    {
        std::vector<tmt::TermSftpEntry> top = c.List("/");
        const tmt::TermSftpEntry *slow_dir = Find(top, "slow");
        CHECK(slow_dir && slow_dir->kind == SFTP_KIND_DIR);
        if (slow_dir) {
            c.cancel_at = GetTickCount() + 250;
            c.worker.Download("/", {*slow_dir}, down);
            auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
            CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->cancelled && !done->ok && done->text.empty());
            CHECK(done->files == 0 && c.cancel_at == 0);
            CHECK(c.List("/home").size() == 3);
        }

        // A server name shaped like an 8.3 short name never opens the local file it could alias.
        const tmt::TermSftpEntry *alias_dir = Find(top, "alias");
        std::wstring alias = root + L"\\alias", secret = alias + L"\\passwords-2026.kdbx";
        CHECK(alias_dir && CreateDirectoryW(alias.c_str(), nullptr) && WriteFileAll(secret, "local secret"));
        if (alias_dir) {
            int before = c.asked;
            c.answer = tmt::TermSftpAnswer::Replace;
            c.worker.Download("/", {*alias_dir}, root);
            auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
            std::string data;
            std::vector<std::wstring> files;
            Walk(alias, L"", &files);
            CHECK(done->ok && done->files == 1 && done->skipped == 1 && c.asked == before);
            CHECK(ReadFileAll(secret, &data) && data == "local secret");
            CHECK(files.size() == 2 && Has(files, L"ok.txt") && Has(files, L"passwords-2026.kdbx"));
        }
        // The check behind it: an existing target must carry that very name.
        CHECK(tmt::TermSftpLocalNameIsExact(secret));
        CHECK(tmt::TermSftpLocalNameIsExact(alias + L"\\PASSWORDS-2026.KDBX"));
        CHECK(tmt::TermSftpLocalNameIsExact(alias) && !tmt::TermSftpLocalNameIsExact(alias + L"\\missing"));
        wchar_t short_path[MAX_PATH];
        DWORD n = GetShortPathNameW(secret.c_str(), short_path, MAX_PATH);
        if (n > 0 && n < MAX_PATH && _wcsicmp(short_path, secret.c_str()) != 0 && Exists(short_path))
            CHECK(!tmt::TermSftpLocalNameIsExact(short_path));   // only when the volume keeps 8.3 names
    }

    // One path too deep for Windows is that file skipped; the rest of the download goes on.
    {
        std::wstring deep = root;
        const size_t want = 227;   // deep\tree\a.txt fits with its temporary name, deep\tree\sub\b.txt does not
        bool made = deep.size() + 4 <= want;
        while (made && deep.size() < want) {
            size_t left = want - deep.size() - 1, seg = left > 100 ? 100 : left;
            if (left - seg == 1)
                seg--;
            deep += L"\\" + std::wstring(seg, L'd');
            made = CreateDirectoryW(deep.c_str(), nullptr) != FALSE;
        }
        CHECK(made && deep.size() == want);
        if (made && big && tree) {
            c.worker.Download("/home", {*tree, *big}, deep);
            auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
            std::string data;
            CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->ok && !done->cancelled);
            CHECK(done->files == 3 && done->skipped == 9);
            CHECK(ReadFileAll(deep + L"\\tree\\a.txt", &data) && data == "alpha");
            CHECK(ReadFileAll(deep + L"\\big.bin", &data) && data == Blob(300000, 7));
            CHECK(!Exists(deep + L"\\tree\\sub\\b.txt") && !Exists(deep + L"\\tree\\evil\\ok.txt"));
        }
    }

    // Upload a folder (with a non-ASCII name), then read it back and compare.
    std::wstring src = up + L"\\gửi";
    CHECK(CreateDirectoryW(src.c_str(), nullptr) && CreateDirectoryW((src + L"\\d").c_str(), nullptr));
    CHECK(WriteFileAll(src + L"\\one.txt", "one") && WriteFileAll(src + L"\\d\\two.bin", Blob(100000, 5)) &&
          WriteFileAll(src + L"\\empty", ""));
    tmt::TermLocalEntry folder;
    folder.name = L"gửi";
    folder.dir = true;
    c.worker.Upload(up, {folder}, "/home");
    auto sent = c.Wait(tmt::TermSftpEvent::TransferDone);
    CHECK(sent->type == tmt::TermSftpEvent::TransferDone && sent->ok && sent->files == 3 && sent->skipped == 0);
    std::vector<tmt::TermSftpEntry> home2 = c.List("/home");
    const tmt::TermSftpEntry *remote = Find(home2, "g\xE1\xBB\xADi");
    CHECK(remote && remote->kind == SFTP_KIND_DIR);
    if (remote) {
        c.worker.Download("/home", {*remote}, back);
        auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
        std::string data;
        CHECK(done->ok && done->files == 3);
        CHECK(ReadFileAll(back + L"\\gửi\\one.txt", &data) && data == "one");
        CHECK(ReadFileAll(back + L"\\gửi\\d\\two.bin", &data) && data == Blob(100000, 5));
        CHECK(ReadFileAll(back + L"\\gửi\\empty", &data) && data.empty());
        // Uploading again asks before a server file is replaced.
        int before = c.asked;
        c.answer = tmt::TermSftpAnswer::Skip;
        c.worker.Upload(up, {folder}, "/home");
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->ok && done->files == 0 && done->skipped == 3 && c.asked == before + 1);

        // "Replace": the new bytes arrive under a temporary name and take the place of the old
        // file in one step (this server's plain RENAME never replaces: it was posix-rename).
        CHECK(WriteFileAll(src + L"\\one.txt", "uno!"));
        c.answer = tmt::TermSftpAnswer::Replace;
        c.worker.Upload(up, {folder}, "/home");
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->ok && done->files == 3 && done->skipped == 0 && !done->partial);
        CHECK(Fetch(c, "/home/g\xE1\xBB\xADi", "one.txt", back) == "uno!");
        std::vector<tmt::TermSftpEntry> sent_dir = c.List("/home/g\xE1\xBB\xADi");
        CHECK(sent_dir.size() == 3 && !HasPartFile(sent_dir));
    }

    // A "Replace" upload cancelled in the middle: the server file is the old one, whole, and no
    // temporary file stays.
    {
        std::wstring slowup = up + L"\\slowup";
        CHECK(CreateDirectoryW(slowup.c_str(), nullptr) && WriteFileAll(slowup + L"\\data.bin", "version one"));
        c.worker.Upload(up, {LocalItem(L"slowup", true)}, "/x");
        auto done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->ok && done->files == 1);
        CHECK(WriteFileAll(slowup + L"\\data.bin", Blob(3000000, 13)));
        c.answer = tmt::TermSftpAnswer::Replace;
        c.cancel_on_progress = true;
        c.worker.Upload(up, {LocalItem(L"slowup", true)}, "/x");
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->type == tmt::TermSftpEvent::TransferDone && done->cancelled && !done->ok && !done->partial);
        CHECK(!c.cancel_on_progress);
        std::vector<tmt::TermSftpEntry> list = c.List("/x/slowup");
        const tmt::TermSftpEntry *kept = Find(list, "data.bin");
        CHECK(list.size() == 1 && kept && kept->size == 11);
        CHECK(Fetch(c, "/x/slowup", "data.bin", back) == "version one");

        // A folder that takes no new file: the upload falls back to writing the file itself.
        std::wstring inplace = up + L"\\inplace";
        CHECK(CreateDirectoryW(inplace.c_str(), nullptr) && WriteFileAll(inplace + L"\\keep.txt", "new bytes"));
        c.answer = tmt::TermSftpAnswer::Replace;
        c.worker.Upload(up, {LocalItem(L"inplace", true)}, "/x");
        done = c.Wait(tmt::TermSftpEvent::TransferDone);
        CHECK(done->ok && done->files == 1 && !done->partial);
        CHECK(Fetch(c, "/x/inplace", "keep.txt", back) == "new bytes");
    }

    EndSession(c);
    RunWithoutPosixRename(root);
    RemoveTree(root);
    CHECK(!Exists(root));
    return g_failures == 0 ? 0 : 1;
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (argc > 1 && !wcscmp(argv[1], L"--fake-sftp-server")) {
        Server server;
        server.posix_rename = !(argc > 2 && !wcscmp(argv[2], L"--no-posix-rename"));
        return server.Run();
    }
    return RunClient();
}
