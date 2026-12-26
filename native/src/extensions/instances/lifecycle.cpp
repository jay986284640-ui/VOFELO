#include <vofelo/extensions/catalog.hpp>
#include "../install/validation.hpp"
#include "../runtimes/runtime.hpp"
#include <algorithm>
#include <mutex>

namespace vofelo::extensions
{
namespace
{
std::mutex mutex;
std::map<fs::path, std::weak_ptr<const int>> users;
struct References
{
    std::vector<std::shared_ptr<const int>> held;
    void Add(const fs::path& path)
    {
        auto& weak = users[path];
        auto usage = weak.lock();
        if (!usage)
        {
            usage = std::make_shared<const int>(0);
            weak = usage;
        }
        held.push_back(std::move(usage));
    }
};
} // namespace
std::shared_ptr<const void> Hold(const Plugin& plugin)
{
    auto token = std::make_shared<References>();
    std::lock_guard lock(mutex);
    std::erase_if(users, [](const auto& pair) { return pair.second.expired(); });
    token->Add(plugin.root);
    for (auto& dep : plugin.shared)
        token->Add(dep.root);
    return token;
}
bool InUse(const fs::path& root)
{
    std::lock_guard lock(mutex);
    auto found = users.find(root);
    return found != users.end() && !found->second.expired();
}
namespace
{
bool LastLocal(const std::vector<Instance>& list, size_t index)
{
    const auto& item = list.at(index);
    return !item.bundled && !item.retained && !item.plugin.root.empty() &&
           std::ranges::none_of(list, [&](const auto& other) {
               return &other != &item && other.plugin.root == item.plugin.root;
           });
}
} // namespace
bool CanRetain(const std::vector<Instance>& list, size_t index)
{
    const auto& plugin = list.at(index).plugin;
    return LastLocal(list, index) && plugin.archiveDigest.size() == 64 && !plugin.entry.empty();
}
size_t Publish(const fs::path& base, std::vector<Instance>& list, const Plugin& plugin, std::wstring newKey)
{
    auto next = list;
    auto match = std::ranges::find_if(next, [&](const Instance& item) {
        return item.retained && plugin.archiveDigest.size() == 64 &&
               item.plugin.archiveDigest == plugin.archiveDigest && item.plugin.id == plugin.id &&
               item.plugin.version == plugin.version && item.plugin.manifestDigest == plugin.manifestDigest;
    });
    const auto index = size_t(match - next.begin());
    if (match == next.end())
        next.push_back({plugin, std::move(newKey), plugin.name});
    else
    {
        match->plugin = plugin;
        match->retained = false;
        match->enabled = false;
    }
    Save(base, next);
    list.swap(next);
    return index;
}
bool Remove(const fs::path& base, std::vector<Instance>& list, size_t index, bool retain)
{
    const auto& plugin = list.at(index).plugin;
    const bool last = LastLocal(list, index);
    validation::Require(!retain || CanRetain(list, index));
    auto next = list;
    if (retain)
    {
        auto& saved = next[index];
        saved.enabled = false;
        saved.retained = true;
        saved.plugin = {};
        saved.plugin.id = plugin.id;
        saved.plugin.version = plugin.version;
        saved.plugin.archiveDigest = plugin.archiveDigest;
        saved.plugin.manifestDigest = plugin.manifestDigest;
    }
    else
        next.erase(next.begin() + index);
    if (last)
    {
        validation::Require(validation::Identifier(plugin.id) && validation::Version(plugin.version) &&
                            plugin.root == base / L"plugins" / plugin.id / plugin.version);
        validation::CheckPackagePath(plugin.root);
        if (InUse(plugin.root))
            return false;
    }
    Save(base, next);
    if (last)
    {
        std::error_code ignored;
        fs::remove_all(plugin.root, ignored);
    }
    list.swap(next);
    return true;
}
void SwitchVersion(const fs::path& base, std::vector<Instance>& list, size_t from, size_t to)
{
    auto next = list;
    auto& active = next.at(from);
    auto& selected = next.at(to);
    const auto& plugin = selected.plugin;
    validation::Require(active.enabled && !selected.enabled && active.plugin.id == plugin.id &&
                        active.plugin.kind == plugin.kind && active.plugin.version != plugin.version &&
                        !plugin.entry.empty());
    validation::CheckPackagePath(plugin.root);
    validation::Require(plugin.manifestDigest.empty() ||
                        validation::Digest(plugin.root / L"plugin.json") == plugin.manifestDigest);
    auto actual = Inspect(plugin.root);
    validation::Require(actual.id == plugin.id && actual.version == plugin.version &&
                        actual.kind == plugin.kind && actual.runtime == plugin.runtime &&
                        actual.origins == plugin.origins && actual.shared.size() == plugin.shared.size());
    for (auto& dep : actual.shared)
        validation::Require(std::ranges::any_of(plugin.shared, [&](const auto& match) {
            return dep.id == match.id && dep.range == match.range;
        }));
    CheckRuntimes(plugin);
    auto config = JsonObject::Parse(selected.config);
    for (auto& field : actual.fields)
        validation::Require(!field.required || config.HasKey(field.key));
    selected.enabled = true;
    if (plugin.runtime != L"http")
        RunWorker(selected, JsonObject{}, {}, {}, nullptr, true);
    active.enabled = false;
    std::swap(active, selected);
    Save(base, next);
    list.swap(next);
}
} // namespace vofelo::extensions
