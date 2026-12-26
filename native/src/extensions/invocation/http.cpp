#include <vofelo/extensions/catalog.hpp>
#include "../runtimes/runtime.hpp"
#include <winhttp.h>
#include <algorithm>
#include <charconv>
namespace vofelo::extensions
{
using namespace winrt::Windows::Data::Json;
namespace
{
void Require(bool condition)
{
    if (!condition)
        throw std::runtime_error("Invalid request");
}
void ValidateCollection(const JsonObject& result)
{
    // Only an explicit duplicate is conclusive when the service did not save a new entry.
    const bool saved = result.GetNamedBoolean(L"saved");
    const bool duplicate = result.HasKey(L"duplicate") && result.GetNamedBoolean(L"duplicate");
    Require(saved != duplicate);
}
struct Url
{
    std::wstring host, resource, origin;
    INTERNET_PORT port;
    bool secure;
    explicit Url(const std::wstring& value)
    {
        Require(value.size() < 8192 && value.find_first_of(L"@#\\ \t\r\n") == value.npos &&
                value.find(L'\0') == value.npos);
        URL_COMPONENTS c{sizeof(c)};
        c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = DWORD(-1);
        Require(WinHttpCrackUrl(value.c_str(), 0, 0, &c) != FALSE);
        host.assign(c.lpszHostName, c.dwHostNameLength);
        secure = c.nScheme == INTERNET_SCHEME_HTTPS;
        Require(!host.empty() && (secure || (c.nScheme == INTERNET_SCHEME_HTTP &&
                                             (host == L"127.0.0.1" || host == L"localhost"))));
        port = c.nPort;
        origin = (secure ? L"https://" : L"http://") + host;
        if (port != (secure ? 443 : 80))
            origin += L":" + std::to_wstring(port);
        resource = c.dwUrlPathLength ? std::wstring(c.lpszUrlPath, c.dwUrlPathLength) : L"/";
        if (c.dwExtraInfoLength)
            resource.append(c.lpszExtraInfo, c.dwExtraInfoLength);
    }
};
IJsonValue Select(IJsonValue value, std::wstring_view path)
{
    Require(path.starts_with(L"$"));
    path.remove_prefix(1);
    while (!path.empty())
    {
        if (path.front() == '.')
        {
            path.remove_prefix(1);
            auto n = std::min(path.size(), path.find_first_of(L".["));
            Require(n > 0);
            value = value.GetObject().GetNamedValue(winrt::hstring(path.substr(0, n)));
            path.remove_prefix(n);
        }
        else
        {
            Require(path.front() == '[');
            auto end = path.find(']');
            Require(end != path.npos && end > 1 && end <= 10);
            uint32_t index = 0;
            for (size_t i = 1; i < end; ++i)
            {
                Require(path[i] >= '0' && path[i] <= '9');
                index = index * 10 + (path[i] - '0');
            }
            value = value.GetArray().GetAt(index);
            path.remove_prefix(end + 1);
        }
    }
    return value;
}
IJsonValue Expand(const IJsonValue& value, const JsonObject& input, const JsonObject& config, int depth = 0)
{
    Require(depth < 32);
    switch (value.ValueType())
    {
    case JsonValueType::Object: {
        JsonObject out;
        for (auto pair : value.GetObject())
            out.SetNamedValue(pair.Key(), Expand(pair.Value(), input, config, depth + 1));
        return out;
    }
    case JsonValueType::Array: {
        JsonArray out;
        for (auto child : value.GetArray())
            out.Append(Expand(child, input, config, depth + 1));
        return out;
    }
    case JsonValueType::String: {
        std::wstring s(value.GetString());
        if (s.find(L"{{") == s.npos)
            return value;
        Require(s.ends_with(L"}}") && (s.starts_with(L"{{input.") || s.starts_with(L"{{config.")));
        bool field = s.starts_with(L"{{input.");
        auto prefix = field ? 8u : 9u;
        return (field ? input : config).GetNamedValue(s.substr(prefix, s.size() - prefix - 2));
    }
    default:
        return value;
    }
}
struct Internet
{
    HINTERNET h;
    explicit Internet(HINTERNET handle) : h(handle)
    {
        Require(h != nullptr);
    }
    ~Internet()
    {
        WinHttpCloseHandle(h);
    }
};
JsonObject Request(const JsonObject& request, std::stop_token stop, const Proxy& proxy)
{
    Url url(std::wstring(request.GetNamedString(L"url")));
    bool get = request.GetNamedString(L"method") == L"GET";
    auto body = get ? std::string{} : winrt::to_string(request.GetNamedObject(L"json").Stringify());
    std::wstring headers;
    for (auto pair : request.GetNamedObject(L"headers"))
    {
        std::wstring name(pair.Key()), value(pair.Value().GetString());
        Require(!name.empty() &&
                name.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") ==
                    name.npos);
        for (auto reserved :
             {L"Host", L"Content-Length", L"Transfer-Encoding", L"Proxy-Authorization", L"Connection"})
            Require(_wcsicmp(name.c_str(), reserved) != 0);
        Require(value.find_first_of(L"\r\n") == value.npos && value.find(L'\0') == value.npos);
        headers += name + L": " + value + L"\r\n";
    }
    Require(!stop.stop_requested() && body.size() < 1048576);
    bool local = url.host == L"127.0.0.1" || url.host == L"localhost";
    auto serverName = local ? std::wstring{} : proxy.Server();
    DWORD access = local || proxy.mode == L"Direct" ? WINHTTP_ACCESS_TYPE_NO_PROXY
                   : serverName.empty()             ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
                                                    : WINHTTP_ACCESS_TYPE_NAMED_PROXY;
    Internet session(
        WinHttpOpen(L"VOFELO/1", access, serverName.empty() ? nullptr : serverName.c_str(), nullptr, 0));
    Require(WinHttpSetTimeouts(session.h, 5000, 5000, 10000, 10000) != FALSE);
    Internet server(WinHttpConnect(session.h, url.host.c_str(), url.port, 0));
    Internet call(WinHttpOpenRequest(server.h, get ? L"GET" : L"POST", url.resource.c_str(), nullptr, nullptr,
                                     nullptr, url.secure ? WINHTTP_FLAG_SECURE : 0));
    if (!serverName.empty() && !proxy.user.empty())
    {
        auto password = Protect(proxy.password, false, true);
        Require(WinHttpSetCredentials(call.h, WINHTTP_AUTH_TARGET_PROXY, WINHTTP_AUTH_SCHEME_BASIC,
                                      proxy.user.c_str(), password.c_str(), nullptr) != FALSE);
    }
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    Require(WinHttpSetOption(call.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) != FALSE);
    Require(!stop.stop_requested() &&
            WinHttpSendRequest(call.h, headers.c_str(), DWORD(headers.size()),
                               body.empty() ? nullptr : body.data(), DWORD(body.size()), DWORD(body.size()),
                               0) &&
            WinHttpReceiveResponse(call.h, nullptr));
    DWORD status = 0, size = sizeof(status);
    Require(WinHttpQueryHeaders(call.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                                &status, &size, nullptr) &&
            status >= 200 && status < 300);
    std::string bytes;
    for (;;)
    {
        char buffer[8192];
        DWORD count = 0;
        Require(!stop.stop_requested() && WinHttpReadData(call.h, buffer, sizeof(buffer), &count));
        if (!count)
            break;
        Require(bytes.size() + count <= 1048576);
        bytes.append(buffer, count);
    }
    if (get)
    {
        auto value = JsonValue::Parse(winrt::to_hstring(bytes));
        if (value.ValueType() == JsonValueType::Array)
        {
            JsonObject wrapped;
            wrapped.SetNamedValue(L"data", value);
            return wrapped;
        }
        return value.GetObject();
    }
    return Parse(bytes);
}
} // namespace
std::wstring Origin(const std::wstring& value)
{
    return Url(value).origin;
}
JsonObject MapRequest(const Instance& instance, const JsonObject& input, const Send& send)
{
    Require(instance.enabled && instance.plugin.runtime == L"http");
    auto& plugin = instance.plugin;
    auto request = Parse(Read(plugin.entry));
    Require(request.GetNamedString(L"method") == L"POST");
    auto origin = Origin(std::wstring(request.GetNamedString(L"url")));
    Require(std::ranges::find(plugin.origins, origin) != plugin.origins.end());
    auto settings = JsonObject::Parse(instance.config);
    JsonObject config, secrets;
    for (auto& field : plugin.fields)
    {
        if (!settings.HasKey(field.key))
        {
            Require(!field.required);
            continue;
        }
        if (field.type == L"secret")
            secrets.SetNamedValue(field.key, settings.GetNamedValue(field.key));
        else
            config.SetNamedValue(field.key, settings.GetNamedValue(field.key));
    }
    JsonObject headers;
    headers.SetNamedValue(L"Content-Type", JsonValue::CreateStringValue(L"application/json"));
    for (auto pair : request.GetNamedObject(L"headers", JsonObject{}))
    {
        std::wstring value(pair.Value().GetString());
        auto pos = value.find(L"{{");
        if (pos != value.npos)
        {
            Require(value.substr(pos).starts_with(L"{{secret.") && value.ends_with(L"}}"));
            auto secret = Protect(
                std::wstring(secrets.GetNamedString(value.substr(pos + 9, value.size() - pos - 11))), false);
            Require(!secret.empty());
            value = value.substr(0, pos) + secret;
        }
        headers.SetNamedValue(pair.Key(), JsonValue::CreateStringValue(value));
    }
    request.SetNamedValue(L"headers", headers);
    request.SetNamedValue(L"json", Expand(request.GetNamedObject(L"json"), input, config));
    auto response = send(request);
    JsonObject result;
    for (auto pair : request.GetNamedObject(L"result"))
        result.SetNamedValue(pair.Key(), Select(response, pair.Value().GetString()));
    if (plugin.kind == L"collection")
        ValidateCollection(result);
    else
        Require(!result.GetNamedString(plugin.kind == L"tts" ? L"audio" : L"text").empty());
    return result;
}
JsonObject Invoke(const Instance& instance, const JsonObject& input, std::stop_token stop,
                  const Picture* picture, const Proxy& proxy)
{
    Require(!picture || (instance.plugin.kind == L"recognize" && instance.plugin.runtime == L"native"));
    Require(instance.enabled && !stop.stop_requested());
    auto use = Hold(instance.plugin);
    CheckRuntimes(instance.plugin);
    auto send = [&](const JsonObject& request) {
        auto origin = Origin(std::wstring(request.GetNamedString(L"url")));
        Require(std::ranges::find(instance.plugin.origins, origin) != instance.plugin.origins.end());
        return Request(request, stop, proxy);
    };
    if (instance.plugin.runtime == L"http")
        return MapRequest(instance, input, send);
    auto result = RunWorker(instance, input, send, stop, picture);
    if (instance.plugin.kind == L"collection")
        ValidateCollection(result);
    else if (instance.plugin.kind != L"tts")
        Require(!result.GetNamedString(L"text").empty());
    return result;
}
} // namespace vofelo::extensions
