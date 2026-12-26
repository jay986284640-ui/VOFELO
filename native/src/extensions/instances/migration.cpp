#include <vofelo/extensions/migration.hpp>
#include "../install/validation.hpp"
#include <algorithm>

namespace vofelo::extensions
{
namespace
{
using namespace winrt::Windows::Data::Json;
using validation::Require;
// Old bundled directories are identifiers only. Never resolve a path supplied by the old catalog.
struct Mapping
{
    const wchar_t *directory, *kind, *key;
};
constexpr Mapping kMappings[] = {
    {L"bundled/plugin.pot-google-translate", L"translate", L"google"},
    {L"bundled/plugin.pot-deepseek-custom", L"translate", L"deepseek"},
    {L"bundled/plugin.pot-anki-google", L"collection", L"anki"},
    {L"bundled/plugin.com.TechDecryptor.volcengine_tts", L"tts", L"volcengine"},
    {L"bundled/plugin.com.pot-app.paddle", L"recognize", L"paddle"},
};
struct Row
{
    std::wstring name, directory, kind;
    bool enabled, local, protectedConfig;
};
std::wstring Label(std::wstring name)
{
    if (name.size() > 96)
        name.resize(96);
    for (auto& c : name)
        if (c < 32 || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069))
            c = L' ';
    return name;
}
bool Ready(const Instance& target)
{
    auto config = JsonObject::Parse(target.config);
    for (auto& field : target.plugin.fields)
        if (field.required && !config.HasKey(field.key))
            return false;
    return true;
}
} // namespace
LegacyPreview PreviewLegacy(const fs::path& base, const std::vector<Instance>& current, const Text& text,
                            fs::path bundle)
{
    LegacyPreview result{L"", current};
    auto legacy = base.parent_path() / L"plugin-services.json";
    if (!fs::exists(legacy))
        legacy = (bundle.empty() ? validation::Bundle() : bundle) / L"plugin-services.json";
    if (!fs::exists(legacy))
    {
        result.report = text(L"未找到旧版服务设置");
        return result;
    }
    validation::NoLinks(legacy);
    auto doc = Parse(Read(legacy));
    Require(!doc.HasKey(L"schemaVersion") && !doc.HasKey(L"SchemaVersion"));
    auto services = doc.GetNamedArray(L"Services");
    Require(services.Size() <= 256);
    std::vector<Row> rows;
    for (auto value : services)
    {
        auto service = value.GetObject();
        std::wstring directory(service.GetNamedString(L"Directory"));
        std::ranges::replace(directory, L'\\', L'/');
        rows.push_back({Label(std::wstring(service.GetNamedString(L"Name", L""))), std::move(directory),
                        std::wstring(service.GetNamedString(L"Kind")), service.GetNamedBoolean(L"Enabled"),
                        service.GetNamedBoolean(L"LocalOnly", false),
                        !service.GetNamedString(L"ProtectedConfig", L"").empty()});
    }
    auto& report = result.report;
    report = text(L"仅调整匹配服务的顺序和开关。旧凭据、插件配置和 OCR 模型不导入。") + L"\r\n";
    auto settings = base / L"settings.json";
    if (fs::exists(settings))
    {
        auto preferences = Parse(Read(settings));
        auto models = preferences.GetNamedObject(L"OcrModels", JsonObject{});
        report += L"OCR · " + text(L"跳过") + L" × " + std::to_wstring(models.Size()) + L"\r\n";
    }
    std::vector<size_t> slots;
    std::vector<Instance> matched;
    size_t number = 0;
    for (const auto& row : rows)
    {
        report += L"\r\n" + std::to_wstring(++number) + L". " + row.name;
        if (row.protectedConfig)
            report += L" · " + text(L"已跳过加密配置");
        const auto mapping = std::ranges::find(kMappings, row.directory, &Mapping::directory);
        if (mapping == std::end(kMappings) || row.kind != mapping->kind ||
            std::ranges::count(rows, row.directory, &Row::directory) != 1)
        {
            report += L" → " + text(L"跳过");
            continue;
        }
        auto id = std::wstring(L"org.vofelo.") + mapping->key;
        auto candidate = [&](const Instance& item) { return item.plugin.id == id; };
        auto found = std::ranges::find_if(current, candidate);
        if (found == current.end() || std::ranges::count_if(current, candidate) != 1 || !found->bundled ||
            found->key != mapping->key || found->plugin.kind != row.kind || found->plugin.entry.empty() ||
            (row.local && !found->plugin.origins.empty()))
        {
            report += L" → " + text(L"跳过");
            continue;
        }
        slots.push_back(size_t(found - current.begin()));
        auto& next = matched.emplace_back(*found);
        if (row.enabled && !next.enabled && !Ready(next))
            report += L" · " + text(L"服务配置无效");
        else
            next.enabled = row.enabled;
        report += L" → " + Label(next.name) + L" · " + text(next.enabled ? L"启用" : L"禁用");
    }
    std::ranges::sort(slots);
    if (!slots.empty())
        report += L"\r\n\r\n" + text(L"应用后的顺序");
    for (size_t i = 0; i < slots.size(); ++i)
    {
        auto slot = slots[i];
        auto& item = matched[i];
        result.changed |= item.key != current[slot].key || item.enabled != current[slot].enabled;
        report += L"\r\n" + std::to_wstring(slot + 1) + L". " + Label(item.name) + L" · " +
                  text(item.enabled ? L"启用" : L"禁用");
        result.proposed[slot] = std::move(item);
    }
    if (!result.changed)
        report += L"\r\n\r\n" + text(L"没有可应用的更改");
    return result;
}
} // namespace vofelo::extensions
