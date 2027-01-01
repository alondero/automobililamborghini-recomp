#pragma once
// Best laps and races of every course, direction and physics rate. The game's save has
// room for its six circuits only; this is a file of the port. docs/race-modes.md
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "lambo_course.h"

namespace lambo::records {

struct Entry {
    int ticks = 0;              // 60ths of a second
    std::string driver, car;
    bool operator==(const Entry&) const = default;
};

class Book {
public:
    static constexpr int kPlaces = 5;
    // The place from 0, or -1 when the time is not among the best. An equal time goes
    // behind the one that was there first.
    int add_lap(const course::Key& key, const Entry& entry) { return add(laps_[course::text(key)], entry); }
    int add_race(const course::Key& key, int laps, const Entry& entry) { return add(races_[race_key(key, laps)], entry); }
    std::vector<Entry> laps(const course::Key& key) const { return find(laps_, course::text(key)); }
    std::vector<Entry> races(const course::Key& key, int laps) const { return find(races_, race_key(key, laps)); }

    std::string write() const;
    // False for a text that is not a book of records; the book is then empty. An entry
    // that makes no sense is left out.
    bool read(const std::string& text);
private:
    using Table = std::map<std::string, std::vector<Entry>>;
    static int add(std::vector<Entry>& table, const Entry& entry);
    static std::vector<Entry> find(const Table& table, const std::string& key);
    static std::string race_key(const course::Key& key, int laps) { return course::text(key) + "/" + std::to_string(laps) + "laps"; }
    Table laps_, races_;
};

// Writes a file of the player's so that a crash leaves the old one or the new one. The
// cause of a failure, or nothing.
std::string save_text(const std::filesystem::path& path, const std::string& text);

// The book of this player. Any thread.
Book book();
// Laps and races count again from nothing. For the tests.
void forget();
} // namespace lambo::records
