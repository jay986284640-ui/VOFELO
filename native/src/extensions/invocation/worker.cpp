#include <vofelo/extensions/catalog.hpp>
#include <thread>
#include <algorithm>
namespace vofelo::extensions
{
using namespace winrt::Windows::Data::Json;
namespace
{
struct Handle
{
    HANDLE value = nullptr;
    ~Handle()
    {
        Close();
    }
    void Close()
    {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
        value = nullptr;
    }
};
void Require(bool ok)
{
    if (!ok)
        throw std::runtime_error("worker_failed");
}
class Worker
{
    Handle job_, input_, output_, process_;
    std::stop_token stop_;
    ULONGLONG deadline_ = 0;
    std::string buffer_;

  public:
    Worker(const Plugin& p, std::stop_token stop) : stop_(stop)
    {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        Handle read, write, errors, thread;
        Require(CreatePipe(&read.value, &input_.value, &sa, 0) &&
                CreatePipe(&output_.value, &write.value, &sa, 0));
        Require(SetHandleInformation(input_.value, HANDLE_FLAG_INHERIT, 0) &&
                SetHandleInformation(output_.value, HANDLE_FLAG_INHERIT, 0));
        errors.value = CreateFile(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, &sa,
                                  OPEN_EXISTING, 0, nullptr);
        job_.value = CreateJobObject(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        Require(SetInformationJobObject(job_.value, JobObjectExtendedLimitInformation, &limits,
                                        sizeof(limits)) != FALSE);
        STARTUPINFOEX startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = read.value;
        startup.StartupInfo.hStdOutput = write.value;
        startup.StartupInfo.hStdError = errors.value;
        SIZE_T length = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &length);
        std::vector<BYTE> data(length);
        startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(data.data());
        Require(InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &length) != FALSE);
        std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)> cleanup(
            startup.lpAttributeList, DeleteProcThreadAttributeList);
        HANDLE handles[] = {read.value, write.value, errors.value};
        Require(UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          handles, sizeof(handles), nullptr, nullptr) != FALSE);
        fs::path exe = p.entry;
        if (p.runtime == L"js")
        {
            wchar_t app[32768]{};
            auto n = GetModuleFileName(nullptr, app, 32768);
            Require(n && n < 32768);
            exe = fs::path(app).parent_path() / L"vofelo-js.exe";
        }
        auto command = L"\"" + exe.wstring() + L"\"";
        if (p.runtime == L"js")
            command += L" \"" + p.entry.wstring() + L"\"";
        PROCESS_INFORMATION info{};
        Require(CreateProcess(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                              CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                              exe.parent_path().c_str(), &startup.StartupInfo, &info) != FALSE);
        process_.value = info.hProcess;
        thread.value = info.hThread;
        if (!AssignProcessToJobObject(job_.value, process_.value))
        {
            TerminateProcess(process_.value, 1);
            throw std::runtime_error("job");
        }
        Require(ResumeThread(thread.value) != DWORD(-1));
    }
    JsonObject Share(const Picture& picture)
    {
        HANDLE copy = nullptr;
        Require(DuplicateHandle(GetCurrentProcess(), picture.mapping, process_.value, &copy, FILE_MAP_READ,
                                FALSE, 0) != FALSE);
        JsonObject image;
        image.SetNamedValue(L"handle",
                            JsonValue::CreateStringValue(std::to_wstring(reinterpret_cast<UINT_PTR>(copy))));
        image.SetNamedValue(L"width", JsonValue::CreateNumberValue(picture.width));
        image.SetNamedValue(L"height", JsonValue::CreateNumberValue(picture.height));
        image.SetNamedValue(L"stride", JsonValue::CreateNumberValue(picture.width * 4));
        image.SetNamedValue(L"format", JsonValue::CreateStringValue(L"BGRA8"));
        return image;
    }
    void Timeout(int ms)
    {
        deadline_ = GetTickCount64() + ms;
    }
    void Check()
    {
        Require(!stop_.stop_requested() && GetTickCount64() < deadline_);
    }
    void Write(const JsonObject& message)
    {
        Check();
        auto bytes = winrt::to_string(message.Stringify()) + "\n";
        Require(bytes.size() <= 1048576);
        // A stalled reader must not prevent cancellation or an eventual job teardown.
        std::atomic<bool> finished = false;
        DWORD written = 0;
        std::jthread sender([&] {
            WriteFile(input_.value, bytes.data(), DWORD(bytes.size()), &written, nullptr);
            finished = true;
        });
        while (!finished)
        {
            if (stop_.stop_requested() || GetTickCount64() >= deadline_)
            {
                TerminateJobObject(job_.value, 1);
                break;
            }
            Sleep(2);
        }
        sender.join();
        Require(written == bytes.size());
    }
    JsonObject ReadMessage()
    {
        for (;;)
        {
            Check();
            auto end = buffer_.find('\n');
            if (end != buffer_.npos)
            {
                Require(end <= 1048576);
                auto result = Parse(buffer_.substr(0, end));
                buffer_.erase(0, end + 1);
                return result;
            }
            Require(buffer_.size() <= 1048576);
            DWORD available = 0;
            Require(PeekNamedPipe(output_.value, nullptr, 0, nullptr, &available, nullptr) != FALSE);
            if (!available)
            {
                Sleep(5);
                continue;
            }
            char bytes[4096];
            DWORD count = 0;
            Require(
                ReadFile(output_.value, bytes, std::min<DWORD>(available, sizeof(bytes)), &count, nullptr) &&
                count);
            buffer_.append(bytes, count);
        }
    }
};
} // namespace
JsonObject RunWorker(const Instance& instance, const JsonObject& input, const Send& send,
                     std::stop_token stop, const Picture* picture, bool probe)
{
    const auto& plugin = instance.plugin;
    Require(instance.enabled && (plugin.runtime == L"native" || plugin.runtime == L"js"));
    JsonObject config, secrets;
    auto settings = JsonObject::Parse(instance.config);
    for (auto& field : plugin.fields)
    {
        if (!settings.HasKey(field.key))
        {
            Require(!field.required);
            continue;
        }
        if (probe)
            continue;
        (field.type == L"secret" ? secrets : config)
            .SetNamedValue(field.key, settings.GetNamedValue(field.key));
    }
    Worker process(plugin, stop);
    if (plugin.runtime == L"native")
    {
        auto rpc = [&](int id, const std::wstring& method, const JsonObject& params) {
            JsonObject request;
            request.SetNamedValue(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
            request.SetNamedValue(L"id", JsonValue::CreateNumberValue(id));
            request.SetNamedValue(L"method", JsonValue::CreateStringValue(method));
            request.SetNamedValue(L"params", params);
            process.Write(request);
            auto response = process.ReadMessage();
            Require(response.GetNamedString(L"jsonrpc") == L"2.0" && response.GetNamedNumber(L"id") == id &&
                    !response.HasKey(L"error"));
            return response.GetNamedObject(L"result");
        };
        process.Timeout(5000);
        JsonObject init;
        init.SetNamedValue(L"apiVersion", JsonValue::CreateNumberValue(1));
        init.SetNamedValue(L"id", JsonValue::CreateStringValue(plugin.id));
        init.SetNamedValue(L"arch", JsonValue::CreateStringValue(L"win-x64"));
        if (!plugin.shared.empty())
        {
            JsonObject shared;
            for (auto& runtime : plugin.shared)
            {
                JsonObject info;
                info.SetNamedValue(L"version", JsonValue::CreateStringValue(runtime.version));
                info.SetNamedValue(L"path",
                                   JsonValue::CreateStringValue(fs::absolute(runtime.root).wstring()));
                shared.SetNamedValue(runtime.id, info);
            }
            init.SetNamedValue(L"shared", shared);
        }
        auto hello = rpc(1, L"initialize", init);
        Require(hello.GetNamedNumber(L"apiVersion") == 1 &&
                hello.GetNamedString(L"id") == winrt::hstring(plugin.id) &&
                hello.GetNamedString(L"arch") == L"win-x64");
        bool found = false;
        for (auto kind : hello.GetNamedArray(L"capabilities"))
            found |= kind.GetString() == winrt::hstring(plugin.kind);
        Require(found);
        if (probe)
            return hello;
        process.Timeout(30000);
        auto params = JsonObject::Parse(input.Stringify());
        params.SetNamedValue(L"config", config);
        if (picture)
            params.SetNamedValue(L"image", process.Share(*picture));
        return rpc(2, plugin.kind, params);
    }
    process.Timeout(probe ? 5000 : 30000);
    JsonObject request;
    if (probe)
        request.SetNamedValue(L"probe", JsonValue::CreateBooleanValue(true));
    request.SetNamedValue(L"method", JsonValue::CreateStringValue(plugin.kind));
    request.SetNamedValue(L"input", input);
    request.SetNamedValue(L"config", config);
    process.Write(request);
    for (int n = 0; n <= 16; n++)
    {
        auto message = process.ReadMessage();
        if (message.HasKey(L"result"))
            return message.GetNamedObject(L"result");
        Require(!probe && n < 16);
        auto http = message.GetNamedObject(L"http");
        auto method = http.GetNamedString(L"method");
        Require(method == L"POST" || (method == L"GET" && !http.HasKey(L"json")));
        auto headers = http.GetNamedObject(L"headers", JsonObject{});
        if (!headers.HasKey(L"Content-Type"))
            headers.SetNamedValue(L"Content-Type", JsonValue::CreateStringValue(L"application/json"));
        if (http.HasKey(L"secretHeader"))
        {
            auto header = http.GetNamedObject(L"secretHeader");
            auto value = Protect(std::wstring(secrets.GetNamedString(header.GetNamedString(L"key"))), false);
            Require(!value.empty());
            headers.SetNamedValue(
                header.GetNamedString(L"name"),
                JsonValue::CreateStringValue(std::wstring(header.GetNamedString(L"prefix", L"")) + value));
        }
        http.SetNamedValue(L"headers", headers);
        process.Write(send(http));
    }
    throw std::runtime_error("request limit");
}
} // namespace vofelo::extensions
