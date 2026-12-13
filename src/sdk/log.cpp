#include "perry_sdk/log.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace perry::sdk {

namespace {

std::string current_timestamp_str() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&tt, &tm);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%H:%M:%S") << '.' << std::setw(3) << std::setfill('0')
        << ms.count();
    return oss.str();
}

std::string to_lower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

}  // namespace

std::string_view to_string(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warning: return "WARN";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

LogStore& LogStore::instance() {
    static LogStore store;
    return store;
}

LogStore::LogStore(std::size_t max_entries) : max_entries_(max_entries) {}

std::uint64_t LogStore::append(LogLevel level,
                               const std::string& source,
                               const std::string& message) {
    LogEntry entry;
    std::vector<std::function<void(const LogEntry&)>> cbs;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        entry.seq = next_seq_++;
        entry.timestamp = current_timestamp_str();
        entry.level = level;
        entry.source = source;
        entry.message = message;
        if (entries_.size() >= max_entries_ && max_entries_ > 0) {
            entries_.erase(entries_.begin());
        }
        entries_.push_back(entry);
        for (const auto& [id, cb] : subscribers_) {
            (void)id;
            cbs.push_back(cb);
        }
    }
    for (const auto& cb : cbs) {
        if (cb) cb(entry);
    }
    return entry.seq;
}

std::vector<LogEntry> LogStore::entries(std::optional<LogLevel> min_level,
                                        const std::string& filter) const {
    const std::string needle = to_lower(filter);
    std::lock_guard<std::mutex> lk(mutex_);
    std::vector<LogEntry> out;
    for (const auto& e : entries_) {
        if (min_level && static_cast<int>(e.level) < static_cast<int>(*min_level)) {
            continue;
        }
        if (!needle.empty()) {
            std::string hay = to_lower(e.source) + " " + to_lower(e.message);
            if (hay.find(needle) == std::string::npos) continue;
        }
        out.push_back(e);
    }
    return out;
}

std::string LogStore::format_all(std::optional<LogLevel> min_level,
                                 const std::string& filter) const {
    auto list = entries(min_level, filter);
    std::ostringstream oss;
    for (const auto& e : list) {
        oss << '[' << e.timestamp << "] [" << to_string(e.level) << "] [" << e.source << "] "
            << e.message << '\n';
    }
    return oss.str();
}

void LogStore::clear() {
    std::lock_guard<std::mutex> lk(mutex_);
    entries_.clear();
}

int LogStore::subscribe(std::function<void(const LogEntry&)> cb) {
    std::lock_guard<std::mutex> lk(mutex_);
    int id = next_sub_id_++;
    subscribers_.emplace_back(id, std::move(cb));
    return id;
}

void LogStore::unsubscribe(int subscription_id) {
    std::lock_guard<std::mutex> lk(mutex_);
    subscribers_.erase(
        std::remove_if(subscribers_.begin(), subscribers_.end(),
                       [subscription_id](const auto& p) { return p.first == subscription_id; }),
        subscribers_.end());
}

}  // namespace perry::sdk
