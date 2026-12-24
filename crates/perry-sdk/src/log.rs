use chrono::Local;
use std::collections::VecDeque;
use std::sync::{Mutex, OnceLock};

const MAX_LOG_ENTRIES: usize = 2000;

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub enum LogLevel {
    Debug = 0,
    Info = 1,
    Warning = 2,
    Error = 3,
}

impl LogLevel {
    pub fn tag(self) -> &'static str {
        match self {
            Self::Debug => "DEBUG",
            Self::Info => "INFO",
            Self::Warning => "WARN",
            Self::Error => "ERROR",
        }
    }
}

#[derive(Debug, Clone)]
pub struct LogEntry {
    pub timestamp: String,
    pub level: LogLevel,
    pub scope: String,
    pub message: String,
}

struct Inner {
    entries: VecDeque<LogEntry>,
    revision: u64,
}

pub struct LogStore {
    inner: Mutex<Inner>,
}

impl LogStore {
    pub fn global() -> &'static LogStore {
        static STORE: OnceLock<LogStore> = OnceLock::new();
        STORE.get_or_init(|| LogStore {
            inner: Mutex::new(Inner {
                entries: VecDeque::new(),
                revision: 0,
            }),
        })
    }

    pub fn append(&self, level: LogLevel, scope: impl Into<String>, message: impl Into<String>) {
        let entry = LogEntry {
            timestamp: Local::now().format("%H:%M:%S%.3f").to_string(),
            level,
            scope: scope.into(),
            message: message.into(),
        };
        let mut inner = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if inner.entries.len() >= MAX_LOG_ENTRIES {
            inner.entries.pop_front();
        }
        inner.entries.push_back(entry);
        inner.revision = inner.revision.wrapping_add(1);
    }

    pub fn revision(&self) -> u64 {
        self.inner.lock().unwrap_or_else(|e| e.into_inner()).revision
    }

    pub fn clear(&self) {
        let mut inner = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        inner.entries.clear();
        inner.revision = inner.revision.wrapping_add(1);
    }

    pub fn entries(&self) -> Vec<LogEntry> {
        self.inner
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .entries
            .iter()
            .cloned()
            .collect()
    }

    pub fn format_filtered(&self, min_level: Option<LogLevel>, query: &str) -> String {
        let q = query.trim().to_ascii_lowercase();
        let inner = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        let mut out = String::new();
        for e in &inner.entries {
            if let Some(min) = min_level {
                if e.level < min {
                    continue;
                }
            }
            if !q.is_empty()
                && !e.scope.to_ascii_lowercase().contains(&q)
                && !e.message.to_ascii_lowercase().contains(&q)
            {
                continue;
            }
            out.push_str(&format!(
                "[{}] [{}] [{}] {}\n",
                e.timestamp,
                e.level.tag(),
                e.scope,
                e.message
            ));
        }
        out
    }
}

pub fn log_debug(scope: &str, msg: &str) {
    LogStore::global().append(LogLevel::Debug, scope, msg);
}
pub fn log_info(scope: &str, msg: &str) {
    LogStore::global().append(LogLevel::Info, scope, msg);
}
pub fn log_warn(scope: &str, msg: &str) {
    LogStore::global().append(LogLevel::Warning, scope, msg);
}
pub fn log_error(scope: &str, msg: &str) {
    LogStore::global().append(LogLevel::Error, scope, msg);
}
