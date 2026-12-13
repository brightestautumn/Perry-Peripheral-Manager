#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace perry::sdk {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error,
};

std::string_view to_string(LogLevel level);

struct LogEntry {
    std::uint64_t seq = 0;
    std::string timestamp;
    LogLevel level = LogLevel::Info;
    std::string source;
    std::string message;
};

/// Thread-safe startup-to-present runtime log ring buffer.
class LogStore {
public:
    static LogStore& instance();

    explicit LogStore(std::size_t max_entries = 4000);

    std::uint64_t append(LogLevel level, const std::string& source, const std::string& message);

    std::vector<LogEntry> entries(std::optional<LogLevel> min_level = std::nullopt,
                                  const std::string& filter = "") const;

    std::string format_all(std::optional<LogLevel> min_level = std::nullopt,
                           const std::string& filter = "") const;

    void clear();

    int subscribe(std::function<void(const LogEntry&)> cb);
    void unsubscribe(int subscription_id);

private:
    mutable std::mutex mutex_;
    std::size_t max_entries_;
    std::uint64_t next_seq_ = 1;
    std::vector<LogEntry> entries_;
    int next_sub_id_ = 1;
    std::vector<std::pair<int, std::function<void(const LogEntry&)>>> subscribers_;
};

inline void log_info(const std::string& source, const std::string& msg) {
    LogStore::instance().append(LogLevel::Info, source, msg);
}
inline void log_warn(const std::string& source, const std::string& msg) {
    LogStore::instance().append(LogLevel::Warning, source, msg);
}
inline void log_error(const std::string& source, const std::string& msg) {
    LogStore::instance().append(LogLevel::Error, source, msg);
}
inline void log_debug(const std::string& source, const std::string& msg) {
    LogStore::instance().append(LogLevel::Debug, source, msg);
}

}  // namespace perry::sdk
