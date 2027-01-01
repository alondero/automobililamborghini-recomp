#include "lambo_records.h"

#include <algorithm>
#include <fstream>

#include "json/json.hpp"
#include "lambo_file.h"

namespace lambo::records {
namespace {
constexpr int kVersion = 1, kLongest = 24 * 60 * 60 * 60; // a day
constexpr std::size_t kLetters = 40;

nlohmann::json list(const std::map<std::string, std::vector<Entry>>& table) {
    auto out = nlohmann::json::object();
    for (const auto& [key, entries] : table)
        for (const Entry& entry : entries) out[key].push_back({{"ticks", entry.ticks}, {"driver", entry.driver}, {"car", entry.car}});
    return out;
}
} // namespace

int Book::add(std::vector<Entry>& table, const Entry& entry) {
    if (entry.ticks <= 0 || entry.ticks > kLongest) return -1;
    const auto at = std::ranges::upper_bound(table, entry.ticks, {}, &Entry::ticks);
    const int place = int(at - table.begin());
    if (place >= kPlaces) return -1;
    table.insert(at, entry);
    if (table.size() > kPlaces) table.resize(kPlaces);
    return place;
}

std::vector<Entry> Book::find(const Table& table, const std::string& key) {
    const auto found = table.find(key);
    return found == table.end() ? std::vector<Entry>{} : found->second;
}

std::string Book::write() const {
    return nlohmann::json{{"version", kVersion}, {"laps", list(laps_)}, {"races", list(races_)}}
        .dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

bool Book::read(const std::string& text) {
    laps_.clear();
    races_.clear();
    const auto document = nlohmann::json::parse(text, nullptr, false);
    if (!document.is_object() || document.value("version", nlohmann::json()) != kVersion) return false;
    const auto fill = [&](const char* name, Table& table) {
        const auto found = document.find(name);
        if (found == document.end() || !found->is_object()) return;
        for (const auto& [key, entries] : found->items()) {
            if (!entries.is_array()) continue;
            for (const auto& item : entries) {
                if (!item.is_object() || !item.contains("ticks") || !item["ticks"].is_number_integer()) continue;
                const auto word = [&](const char* field) {
                    const auto value = item.find(field);
                    return value != item.end() && value->is_string() ? value->get<std::string>().substr(0, kLetters) : std::string();
                };
                const auto ticks = item["ticks"].get<std::int64_t>();
                if (ticks > 0 && ticks <= kLongest) add(table[key], {int(ticks), word("driver"), word("car")});
            }
        }
    };
    fill("laps", laps_);
    fill("races", races_);
    return true;
}

std::string save_text(const std::filesystem::path& path, const std::string& text) {
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file << text;
        file.close();
        if (!file) return "could not write '" + temporary.string() + "'";
    }
    std::string problem;
    lambo::file::atomic_replace(temporary, path, problem);
    return problem;
}

} // namespace lambo::records
