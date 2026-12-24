use mlua::chunk::ChunkMode;
use mlua::{
    Error as LuaError, Function, Lua, LuaSerdeExt, MultiValue, Result as LuaResult, Table,
    Value as LuaValue, VmState,
};
use perry_sdk::input_codes::resolve_input_code;
use serde_json::{Value as JsonValue, json};
use std::cell::RefCell;
use std::io::{self, Write};
use std::path::Path;
use std::rc::Rc;
use std::sync::Arc;
use std::sync::atomic::{AtomicI64, AtomicU32, Ordering};
use std::thread;
use std::time::Duration;

const MAX_MEMORY_BYTES: usize = 16 * 1024 * 1024; // 16 MiB cap per Luau VM
const MAX_SCRIPT_BYTES: usize = 512 * 1024; // 512 KiB max module.luau size
const INTERRUPT_BUDGET: i64 = 2_000_000; // watchdog ops per RPC call
const MAX_SLEEP_MS_PER_CALL: u32 = 5000;
const MAX_JSON_DEPTH: usize = 32;

struct Budget {
    ops_remaining: AtomicI64,
    sleep_ms_used: AtomicU32,
}

impl Budget {
    fn new() -> Self {
        Self {
            ops_remaining: AtomicI64::new(INTERRUPT_BUDGET),
            sleep_ms_used: AtomicU32::new(0),
        }
    }

    fn reset(&self) {
        self.ops_remaining.store(INTERRUPT_BUDGET, Ordering::Relaxed);
        self.sleep_ms_used.store(0, Ordering::Relaxed);
    }
}

fn close_inherited_fds() {
    if let Ok(rd) = std::fs::read_dir("/proc/self/fd") {
        let mut to_close = Vec::new();
        for ent in rd.flatten() {
            if let Some(name) = ent.file_name().to_str() {
                if let Ok(fd) = name.parse::<i32>() {
                    if fd >= 3 {
                        to_close.push(fd);
                    }
                }
            }
        }
        for fd in to_close {
            // SAFETY: Called once at process startup before spawning any threads or holding
            // extra open std handles on fd >= 3 (`rd` is already dropped).
            unsafe {
                libc::close(fd);
            }
        }
    }
}

fn apply_linux_sandbox() {
    // SAFETY: Standard Linux process-hardening prctl/setrlimit syscalls taking valid
    // integer arguments and initialized stack `libc::rlimit` structs.
    unsafe {
        if libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGTERM, 0, 0, 0) != 0 {
            eprintln!("perry-module-host: warning: PR_SET_PDEATHSIG failed");
        }
        if libc::prctl(libc::PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 {
            eprintln!("perry-module-host: warning: PR_SET_NO_NEW_PRIVS failed");
        }
        let _ = libc::prctl(libc::PR_SET_DUMPABLE, 0, 0, 0, 0);

        let zero = libc::rlimit {
            rlim_cur: 0,
            rlim_max: 0,
        };
        let _ = libc::setrlimit(libc::RLIMIT_FSIZE, &zero);
        let _ = libc::setrlimit(libc::RLIMIT_CORE, &zero);

        let nof = libc::rlimit {
            rlim_cur: 32,
            rlim_max: 32,
        };
        let _ = libc::setrlimit(libc::RLIMIT_NOFILE, &nof);
    }
}

fn write_ipc_line(v: &JsonValue) {
    let Ok(mut s) = serde_json::to_string(v) else {
        return;
    };
    s.push('\n');
    let mut out = io::stdout().lock();
    let _ = out.write_all(s.as_bytes());
    let _ = out.flush();
}

fn broker_rpc_call(check_mode: bool, req: &JsonValue) -> Result<JsonValue, String> {
    if check_mode {
        return Err("HID/hardware I/O is disabled during static --check validation".into());
    }
    write_ipc_line(req);
    let mut line = String::new();
    let n = io::stdin()
        .read_line(&mut line)
        .map_err(|e| format!("Lost IPC connection to Perry hardware broker: {e}"))?;
    if n == 0 {
        return Err("Lost IPC connection to Perry hardware broker (EOF)".into());
    }
    let resp: JsonValue =
        serde_json::from_str(line.trim()).map_err(|e| format!("Invalid broker response: {e}"))?;
    if !resp.get("ok").and_then(JsonValue::as_bool).unwrap_or(false) {
        return Err(resp
            .get("error")
            .and_then(JsonValue::as_str)
            .unwrap_or("Broker rejected HID request")
            .to_string());
    }
    Ok(resp)
}

fn extract_byte_array(tbl: &Table) -> LuaResult<Vec<u8>> {
    let len = tbl.raw_len();
    if len == 0 || len > 1024 {
        return Err(LuaError::runtime("HID packet length must be 1..1024 bytes"));
    }
    let mut out = Vec::with_capacity(len);
    for i in 1..=len {
        let b: i64 = tbl.raw_get(i)?;
        if !(0..=255).contains(&b) {
            return Err(LuaError::runtime("HID byte out of range (0..255)"));
        }
        out.push(b as u8);
    }
    Ok(out)
}

fn push_byte_array(lua: &Lua, arr: Option<&JsonValue>) -> LuaResult<Table> {
    let tbl = lua.create_table()?;
    let _ = tbl.set_metatable(Some(lua.array_metatable()));
    if let Some(JsonValue::Array(items)) = arr {
        for (idx, v) in items.iter().enumerate() {
            let b = v.as_i64().unwrap_or(0) & 0xFF;
            tbl.raw_set(idx + 1, b)?;
        }
    }
    Ok(tbl)
}

fn sanitize_json_depth(v: &JsonValue, depth: usize) -> Result<(), String> {
    if depth > MAX_JSON_DEPTH {
        return Err("Cyclic or overly deep Luau table in module response".into());
    }
    match v {
        JsonValue::Array(a) => {
            if a.len() > 4096 {
                return Err("Luau array length exceeds maximum (4096)".into());
            }
            for item in a {
                sanitize_json_depth(item, depth + 1)?;
            }
        }
        JsonValue::Object(o) => {
            if o.len() > 4096 {
                return Err("Luau table exceeds maximum key count (4096)".into());
            }
            for item in o.values() {
                sanitize_json_depth(item, depth + 1)?;
            }
        }
        _ => {}
    }
    Ok(())
}

fn json_to_lua_value(lua: &Lua, v: &JsonValue, depth: usize) -> LuaResult<LuaValue> {
    if depth > MAX_JSON_DEPTH {
        return Ok(LuaValue::Nil);
    }
    match v {
        JsonValue::Null => Ok(LuaValue::Nil),
        JsonValue::Bool(b) => Ok(LuaValue::Boolean(*b)),
        JsonValue::Number(n) => {
            if let Some(i) = n.as_i64() {
                if let Ok(i32v) = i32::try_from(i) {
                    return Ok(LuaValue::Integer(i32v.into()));
                }
                Ok(LuaValue::Number(i as f64))
            } else {
                Ok(LuaValue::Number(n.as_f64().unwrap_or(0.0)))
            }
        }
        JsonValue::String(s) => Ok(LuaValue::String(lua.create_string(s)?)),
        JsonValue::Array(arr) => {
            let t = lua.create_table()?;
            let _ = t.set_metatable(Some(lua.array_metatable()));
            for (i, item) in arr.iter().enumerate() {
                t.raw_set(i + 1, json_to_lua_value(lua, item, depth + 1)?)?;
            }
            Ok(LuaValue::Table(t))
        }
        JsonValue::Object(map) => {
            let t = lua.create_table()?;
            for (k, val) in map {
                t.raw_set(k.as_str(), json_to_lua_value(lua, val, depth + 1)?)?;
            }
            Ok(LuaValue::Table(t))
        }
    }
}

fn init_sandbox(
    lua: &Lua,
    budget: &Arc<Budget>,
    check_mode: bool,
    script_src: &str,
    script_path: &str,
) -> LuaResult<Table> {
    let _ = lua.set_memory_limit(MAX_MEMORY_BYTES);

    let b_int = Arc::clone(budget);
    lua.set_interrupt(move |_lua| {
        let prev = b_int.ops_remaining.fetch_sub(1, Ordering::Relaxed);
        if prev <= 1 {
            return Err(LuaError::runtime(
                "Module instruction budget exceeded (infinite loop watchdog)",
            ));
        }
        Ok(VmState::Continue)
    });

    // Register `perry.*` brokered API BEFORE activating read-only Luau sandbox.
    let perry_tbl = lua.create_table()?;

    perry_tbl.set(
        "log",
        lua.create_function(move |_, (lvl, msg): (Option<String>, String)| {
            let level = lvl.unwrap_or_else(|| "info".into());
            if check_mode {
                eprintln!("[{level}] {msg}");
            } else {
                write_ipc_line(&json!({"log": {"level": level, "msg": msg}}));
            }
            Ok(())
        })?,
    )?;

    perry_tbl.set(
        "send_feature",
        lua.create_function(move |_, tbl: Table| {
            let bytes = extract_byte_array(&tbl)?;
            let req = json!({"rpc": "hid.send_feature", "bytes": bytes});
            broker_rpc_call(check_mode, &req).map_err(LuaError::runtime)?;
            Ok(true)
        })?,
    )?;

    perry_tbl.set(
        "get_feature",
        lua.create_function(move |lua, (report_id, length): (i64, i64)| {
            if !(0..=255).contains(&report_id) {
                return Err(LuaError::runtime("report_id out of 0..255"));
            }
            if !(1..=1024).contains(&length) {
                return Err(LuaError::runtime("length out of 1..1024"));
            }
            let req = json!({
                "rpc": "hid.get_feature",
                "report_id": report_id,
                "length": length
            });
            let resp = broker_rpc_call(check_mode, &req).map_err(LuaError::runtime)?;
            push_byte_array(lua, resp.get("bytes"))
        })?,
    )?;

    perry_tbl.set(
        "write_output",
        lua.create_function(move |_, tbl: Table| {
            let bytes = extract_byte_array(&tbl)?;
            let req = json!({"rpc": "hid.write_output", "bytes": bytes});
            broker_rpc_call(check_mode, &req).map_err(LuaError::runtime)?;
            Ok(true)
        })?,
    )?;

    perry_tbl.set(
        "read_input",
        lua.create_function(move |lua, timeout_ms: Option<i64>| {
            let t = timeout_ms.unwrap_or(20).clamp(0, 250);
            let req = json!({"rpc": "hid.read_input", "timeout_ms": t});
            let resp = broker_rpc_call(check_mode, &req).map_err(LuaError::runtime)?;
            push_byte_array(lua, resp.get("bytes"))
        })?,
    )?;

    perry_tbl.set(
        "poll_activity",
        lua.create_function(move |_, ()| {
            let req = json!({"rpc": "hid.poll_activity"});
            let resp = broker_rpc_call(check_mode, &req).map_err(LuaError::runtime)?;
            Ok(resp
                .get("active")
                .and_then(JsonValue::as_bool)
                .unwrap_or(false))
        })?,
    )?;

    let b_sleep = Arc::clone(budget);
    perry_tbl.set(
        "sleep_ms",
        lua.create_function(move |_, ms: i64| {
            let clamped = ms.clamp(0, 250) as u32;
            if check_mode {
                return Ok(());
            }
            let used = b_sleep.sleep_ms_used.fetch_add(clamped, Ordering::Relaxed) + clamped;
            if used > MAX_SLEEP_MS_PER_CALL {
                return Err(LuaError::runtime("Module sleep budget exceeded"));
            }
            if clamped > 0 {
                thread::sleep(Duration::from_millis(clamped as u64));
            }
            Ok(())
        })?,
    )?;

    perry_tbl.set(
        "parse_hex",
        lua.create_function(|lua, raw: String| {
            let s = raw.strip_prefix('#').unwrap_or(&raw);
            let (mut r, mut g, mut b) = (0u8, 0u8, 0u8);
            if s.len() == 6 {
                if let (Ok(rv), Ok(gv), Ok(bv)) = (
                    u8::from_str_radix(&s[0..2], 16),
                    u8::from_str_radix(&s[2..4], 16),
                    u8::from_str_radix(&s[4..6], 16),
                ) {
                    r = rv;
                    g = gv;
                    b = bv;
                }
            }
            let t = lua.create_table()?;
            t.set("r", r)?;
            t.set("g", g)?;
            t.set("b", b)?;
            Ok(t)
        })?,
    )?;

    perry_tbl.set(
        "to_hex",
        lua.create_function(|_, (r, g, b): (i64, i64, i64)| {
            Ok(format!(
                "#{:02x}{:02x}{:02x}",
                r.clamp(0, 255),
                g.clamp(0, 255),
                b.clamp(0, 255)
            ))
        })?,
    )?;

    perry_tbl.set(
        "hex_packet",
        lua.create_function(|_, tbl: Table| {
            let bytes = extract_byte_array(&tbl)?;
            Ok(perry_sdk::format_packet_hex(&bytes))
        })?,
    )?;

    perry_tbl.set(
        "evdev_code",
        lua.create_function(|_, name: String| Ok(resolve_input_code(&name)))?,
    )?;

    perry_tbl.set(
        "clamp",
        lua.create_function(|_, (v, lo, hi): (f64, f64, f64)| Ok(v.clamp(lo, hi)))?,
    )?;

    perry_tbl.set(
        "array",
        lua.create_function(|lua, tbl: Option<Table>| {
            let t = match tbl {
                Some(existing) => existing,
                None => lua.create_table()?,
            };
            let _ = t.set_metatable(Some(lua.array_metatable()));
            Ok(t)
        })?,
    )?;

    let globals = lua.globals();
    globals.set("perry", perry_tbl)?;

    // Redirect print() to structured log stream so stdout stays strictly JSON-RPC.
    globals.set(
        "print",
        lua.create_function(move |_, args: MultiValue| {
            let parts: Vec<String> = args
                .into_iter()
                .map(|v| match v {
                    LuaValue::String(s) => s.to_string_lossy(),
                    LuaValue::Boolean(b) => b.to_string(),
                    LuaValue::Integer(i) => i.to_string(),
                    LuaValue::Number(n) => n.to_string(),
                    LuaValue::Nil => "nil".into(),
                    other => format!("{other:?}"),
                })
                .collect();
            let line = parts.join("\t");
            if check_mode {
                eprintln!("[print] {line}");
            } else {
                write_ipc_line(&json!({"log": {"level": "info", "msg": line}}));
            }
            Ok(())
        })?,
    )?;

    // Strip any unsafe globals defensively before enabling Luau safeenv sandbox.
    for banned in [
        "io",
        "os",
        "package",
        "debug",
        "require",
        "dofile",
        "loadfile",
        "load",
        "loadstring",
        "arg",
    ] {
        let _ = globals.set(banned, LuaValue::Nil);
    }

    // Activate Luau built-in safeenv sandboxing (read-only globals/builtins).
    lua.sandbox(true)?;

    budget.reset();
    let module: LuaValue = lua
        .load(script_src)
        .set_name(format!("@{script_path}"))
        .set_mode(ChunkMode::Text)
        .eval()?;

    match module {
        LuaValue::Table(tbl) => Ok(tbl),
        _ => Err(LuaError::runtime("module.luau must return a module table")),
    }
}

fn call_module_hook(
    lua: &Lua,
    module: &Table,
    budget: &Budget,
    method: &str,
    dev_ctx: &JsonValue,
    extra_args: &[JsonValue],
) -> Result<(bool, JsonValue), String> {
    let val: LuaValue = module
        .get(method)
        .map_err(|e| format!("Failed reading module hook '{method}': {e}"))?;
    let func = match val {
        LuaValue::Nil => return Ok((false, JsonValue::Null)),
        LuaValue::Function(f) => f,
        _ => return Err(format!("Module field '{method}' is not callable")),
    };

    let mut args = MultiValue::new();
    args.push_back(
        json_to_lua_value(lua, dev_ctx, 0).map_err(|e| format!("Context encode error: {e}"))?,
    );
    for a in extra_args {
        args.push_back(
            json_to_lua_value(lua, a, 0).map_err(|e| format!("Argument encode error: {e}"))?,
        );
    }

    budget.reset();
    let res: LuaValue = Function::call(&func, args).map_err(|e| e.to_string())?;
    let json_val: JsonValue = lua
        .from_value(res)
        .map_err(|e| format!("Response serialize error: {e}"))?;
    sanitize_json_depth(&json_val, 0)?;
    Ok((true, json_val))
}

fn main() {
    let mut check_mode = false;
    let mut script_path: Option<String> = None;
    for arg in std::env::args().skip(1) {
        if arg == "--check" {
            check_mode = true;
        } else if script_path.is_none() {
            script_path = Some(arg);
        }
    }
    let Some(script_path) = script_path else {
        eprintln!("Usage: perry-module-host [--check] <module.luau>");
        std::process::exit(1);
    };

    let src = match std::fs::read_to_string(Path::new(&script_path)) {
        Ok(s) => s,
        Err(e) => {
            eprintln!("Unable to open module script '{script_path}': {e}");
            std::process::exit(1);
        }
    };
    if src.len() > MAX_SCRIPT_BYTES {
        eprintln!("Module script exceeds 512 KiB limit: {script_path}");
        std::process::exit(1);
    }

    close_inherited_fds();
    apply_linux_sandbox();

    let lua = Lua::new();
    let budget = Arc::new(Budget::new());
    let module = match init_sandbox(&lua, &budget, check_mode, &src, &script_path) {
        Ok(m) => m,
        Err(e) => {
            eprintln!("Module load failed: {e}");
            std::process::exit(1);
        }
    };

    if check_mode {
        let mock_ctx = json!({
            "device": {
                "vid": 0,
                "pid": 0,
                "product": "Static Check",
                "manufacturer": "",
                "serial": "",
                "simulated": true
            }
        });
        match call_module_hook(&lua, &module, &budget, "describe", &mock_ctx, &[]) {
            Ok((true, res)) if res.is_object() => {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&res).unwrap_or_else(|_| "{}".into())
                );
                return;
            }
            Ok((false, _)) => {
                eprintln!("Module describe() validation failed: missing M.describe(ctx)");
                std::process::exit(1);
            }
            Ok((true, _)) => {
                eprintln!("Module describe() validation failed: must return a table");
                std::process::exit(1);
            }
            Err(e) => {
                eprintln!("Module describe() validation failed: {e}");
                std::process::exit(1);
            }
        }
    }

    let dev_ctx = Rc::new(RefCell::new(json!({
        "device": {
            "vid": 0,
            "pid": 0,
            "product": "",
            "manufacturer": "",
            "serial": "",
            "simulated": true
        }
    })));

    loop {
        let mut line = String::new();
        let n = match io::stdin().read_line(&mut line) {
            Ok(n) => n,
            Err(_) => break,
        };
        if n == 0 {
            break;
        }
        if line.trim().is_empty() {
            continue;
        }
        let req: JsonValue = match serde_json::from_str::<JsonValue>(&line) {
            Ok(v) if v.is_object() => v,
            Ok(_) => {
                write_ipc_line(
                    &json!({"id": 0, "ok": false, "error": "IPC request must be a JSON object"}),
                );
                continue;
            }
            Err(e) => {
                write_ipc_line(&json!({"id": 0, "ok": false, "error": e.to_string()}));
                continue;
            }
        };
        let req_id = req.get("id").and_then(JsonValue::as_i64).unwrap_or(0);
        let method = req
            .get("method")
            .and_then(JsonValue::as_str)
            .unwrap_or("");
        let params = req
            .get("params")
            .filter(|v| v.is_object())
            .cloned()
            .unwrap_or_else(|| json!({}));

        if method == "shutdown" {
            write_ipc_line(&json!({"id": req_id, "ok": true, "result": null}));
            break;
        }
        if method == "init" {
            if let Some(dev) = params.get("device").filter(|v| v.is_object()) {
                dev_ctx.borrow_mut()["device"] = dev.clone();
            }
        }

        let mut args = Vec::new();
        match method {
            "validate_state"
            | "apply_live_lighting"
            | "read_bindings"
            | "build_host_rules"
            | "performance_sections"
            | "run_diagnostics"
            | "pull_from_device"
            | "dry_run_summary" => {
                args.push(params.get("state").cloned().unwrap_or_else(|| json!({})));
            }
            "apply_state" => {
                args.push(params.get("state").cloned().unwrap_or_else(|| json!({})));
                args.push(
                    params
                        .get("mode")
                        .cloned()
                        .unwrap_or_else(|| json!("commit")),
                );
            }
            "describe_live_color" => {
                args.push(params.get("state").cloned().unwrap_or_else(|| json!({})));
                args.push(
                    params
                        .get("hex")
                        .cloned()
                        .unwrap_or_else(|| json!("#0077FF")),
                );
                args.push(params.get("slot").cloned().unwrap_or_else(|| json!(0)));
            }
            "write_binding" => {
                args.push(params.get("state").cloned().unwrap_or_else(|| json!({})));
                args.push(
                    params
                        .get("control_id")
                        .cloned()
                        .unwrap_or_else(|| json!("")),
                );
                args.push(params.get("binding").cloned().unwrap_or_else(|| json!({})));
            }
            "run_maintenance_action" => {
                args.push(
                    params
                        .get("action_id")
                        .cloned()
                        .unwrap_or_else(|| json!("")),
                );
                args.push(params.get("state").cloned().unwrap_or_else(|| json!({})));
            }
            "upload_macros" => {
                args.push(params.get("macros").cloned().unwrap_or_else(|| json!([])));
            }
            _ => {}
        }

        let ctx_snap = dev_ctx.borrow().clone();
        match call_module_hook(&lua, &module, &budget, method, &ctx_snap, &args) {
            Ok((has_method, result)) => {
                write_ipc_line(&json!({
                    "id": req_id,
                    "ok": true,
                    "has_method": has_method,
                    "result": result,
                }));
            }
            Err(err) => {
                write_ipc_line(&json!({"id": req_id, "ok": false, "error": err}));
            }
        }
    }
}
