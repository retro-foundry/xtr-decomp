#include "manifest.hpp"

#include "toml_lite.hpp"

#include <algorithm>
#include <charconv>

namespace arecomp {

namespace {

bool parse_input_mode(const std::string& text, InputMode& out, std::string& error) {
    if (text == "flat" || text.empty()) { out = InputMode::Flat; return true; }
    if (text == "snapshot") { out = InputMode::Snapshot; return true; }
    if (text == "hunk") { out = InputMode::Hunk; return true; }
    if (text == "adf") { out = InputMode::Adf; return true; }
    error = "unknown input type: " + text;
    return false;
}

bool is_absolute(const std::string& path) {
    if (path.empty()) return false;
    if (path[0] == '/' || path[0] == '\\') return true;
    return path.size() > 2 && path[1] == ':';
}

bool valid_address(const toml::Value* value) {
    return value && value->type == toml::Value::Type::Integer &&
           value->integer >= 0 && value->integer < 0x1000000;
}

} // namespace

std::string Manifest::directory() const {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

std::string Manifest::resolve(const std::string& relative) const {
    if (relative.empty() || is_absolute(relative)) return relative;
    return directory() + "/" + relative;
}

bool Manifest::in_code_range(u32 address) const {
    if (code_ranges.empty()) return true;   // unconstrained
    for (const CodeRangeSpec& range : code_ranges) {
        if (address >= range.start && address < range.end) return true;
    }
    return false;
}

const CodeCopySpec* Manifest::code_copy_at(u32 address) const {
    for (const auto& copy : code_copies)
        if (address >= copy.destination && address - copy.destination < copy.length)
            return &copy;
    return nullptr;
}

bool Manifest::load(const std::string& path, Manifest& output, std::string& error) {
    error.clear();
    toml::Document doc;
    if (!doc.parse_file(path, error)) return false;

    Manifest out;
    out.path = path;

    const toml::Table& game = doc.table("game");
    out.name = game.string("name", "unnamed");
    out.id = game.string("id", "port");
    out.machine = game.string("machine", "a500-pal");
    out.sha256 = game.string("sha256");

    const toml::Table& input = doc.table("input");
    if (!parse_input_mode(input.string("type", "flat"), out.input_mode, error))
        return false;
    // The spec's snapshot example names the key "memory"; a plain image uses
    // "path". Accept either rather than being pointlessly strict.
    out.input_path = input.string("path", input.string("memory"));
    for (const toml::Table& t : doc.array("snapshot.bank")) {
        SnapshotBank bank;
        const auto* bank_path = t.find("path");
        const auto* address = t.find("address");
        const auto* size = t.find("size");
        const auto* executable = t.find("executable");
        if (!bank_path || bank_path->type != toml::Value::Type::String || bank_path->string.empty() ||
            !address || address->type != toml::Value::Type::Integer || address->integer < 0 || address->integer > 0xffffff ||
            !size || size->type != toml::Value::Type::Integer || size->integer <= 0 || size->integer > 0x1000000 ||
            (executable && executable->type != toml::Value::Type::Boolean)) {
            error = "[[snapshot.bank]] needs path, 24-bit address, positive size and optional boolean executable";
            return false;
        }
        bank.path = bank_path->string;
        bank.address = static_cast<u32>(address->integer);
        bank.size = static_cast<u32>(size->integer);
        bank.executable = executable && executable->boolean;
        out.snapshot_banks.push_back(std::move(bank));
    }
    if (!out.snapshot_banks.empty()) {
        if (out.input_mode != InputMode::Snapshot || input.has("path") || input.has("memory") || input.has("load_address")) {
            error = "[[snapshot.bank]] requires snapshot input without path/memory/load_address";
            return false;
        }
        if (!validate_snapshot_banks(out.snapshot_banks, 0x1000000ull, error)) return false;
    } else if (out.input_path.empty()) {
        error = "[input] needs a path (or memory) key";
        return false;
    }
    out.load_address = input.integer("load_address", 0);
    out.disk_path = input.string("disk");
    out.chipset_state_path = input.string("chipset_state");
    if (out.disk_path.empty() && out.input_mode == InputMode::Adf)
        out.disk_path = out.input_path;

    out.video_standard = doc.table("video").string("standard", "pal");

    const toml::Table& cpu = doc.table("cpu");
    out.cpu.entry = cpu.integer("entry", cpu.integer("pc", 0));
    out.cpu.initial_sr = static_cast<u16>(cpu.integer("sr", cpu.integer("initial_sr", 0x2700)));
    out.cpu.initial_cycles = 0;
    if (const toml::Value* value = cpu.find("cycles")) {
        if (value->type != toml::Value::Type::Integer || value->integer < 0) {
            error = "[cpu] cycles must be a nonnegative 64-bit integer";
            return false;
        }
        out.cpu.initial_cycles = static_cast<u64>(value->integer);
    }
    const std::vector<u32> d = cpu.integers("d");
    const std::vector<u32> a = cpu.integers("a");
    if (!d.empty() || !a.empty()) {
        out.cpu.has_registers = true;
        for (std::size_t i = 0; i < d.size() && i < 8; ++i) out.cpu.d[i] = d[i];
        for (std::size_t i = 0; i < a.size() && i < 8; ++i) out.cpu.a[i] = a[i];
    }
    out.cpu.has_stack_pointers = false;
    if (cpu.has("usp") || cpu.has("ssp")) {
        if (!cpu.has("usp") || !cpu.has("ssp") || a.size() != 8) {
            error = "[cpu] usp/ssp require both pointers and eight address registers";
            return false;
        }
        for (const char* key : {"usp", "ssp"}) {
            const toml::Value* value = cpu.find(key);
            if (value->type != toml::Value::Type::Integer ||
                value->integer < 0 || value->integer > 0xffffffffll) {
                error = "[cpu] usp/ssp must be unsigned 32-bit integers";
                return false;
            }
        }
        out.cpu.usp = cpu.integer("usp");
        out.cpu.ssp = cpu.integer("ssp");
        out.cpu.has_stack_pointers = true;
        const u32 active = (out.cpu.initial_sr & 0x2000) ? out.cpu.ssp : out.cpu.usp;
        if (out.cpu.a[7] != active) {
            error = "[cpu] a[7] disagrees with the active usp/ssp selected by sr";
            return false;
        }
    }
    if (out.cpu.entry == 0 && out.input_mode != InputMode::Hunk) {
        error = "[cpu] entry is required (there is nowhere to start translating)";
        return false;
    }

    const toml::Table& opts = doc.table("recompiler");
    out.options.strict_address_errors = opts.boolean("strict_address_errors", true);
    out.options.development_interpreter_fallback =
        opts.boolean("development_interpreter_fallback", true);
    out.options.emit_instruction_comments = opts.boolean("emit_instruction_comments", true);
    out.options.emit_cycle_accounting = opts.boolean("emit_cycle_accounting", true);
    out.options.blocks_per_file = opts.integer("blocks_per_file", 256);
    if (out.options.blocks_per_file == 0) out.options.blocks_per_file = 256;

    for (const toml::Table& t : doc.array("memory.region")) {
        if (!out.snapshot_banks.empty()) {
            const auto* start = t.find("start");
            const auto* size = t.find("size");
            const auto* kind = t.find("kind");
            const auto* permissions = t.find("permissions");
            if (!start || start->type != toml::Value::Type::Integer || start->integer < 0 || start->integer > 0xffffff ||
                !size || size->type != toml::Value::Type::Integer || size->integer <= 0 || size->integer > 0x1000000 ||
                (kind && kind->type != toml::Value::Type::String) ||
                (permissions && permissions->type != toml::Value::Type::String)) {
                error = "banked snapshot memory regions need integer start/size and string kind/permissions";
                return false;
            }
        }
        MemoryRegionSpec region;
        region.start = t.integer("start", 0);
        region.size = t.integer("size", 0);
        region.kind = t.string("kind", "chip");
        region.permissions = t.string("permissions", "rwx");
        if (region.size == 0) {
            error = "[[memory.region]] with a zero size";
            return false;
        }
        out.regions.push_back(region);
    }

    for (const toml::Table& t : doc.array("adf.load")) {
        AdfLoadSpec load;
        load.offset = t.integer("offset", 0);
        load.length = t.integer("length", 0);
        load.address = t.integer("address", 0);
        load.executable = t.boolean("executable", true);
        if (load.length == 0) {
            error = "[[adf.load]] with a zero length";
            return false;
        }
        out.adf_loads.push_back(load);
    }

    for (const toml::Table& t : doc.array("code.range")) {
        CodeRangeSpec range;
        range.start = t.integer("start", 0);
        range.end = t.integer("end", 0);
        if (range.end <= range.start) {
            error = "[[code.range]] end must be greater than start";
            return false;
        }
        out.code_ranges.push_back(range);
    }

    for (const auto& t : doc.array("code.copy")) {
        const auto* source = t.find("source");
        const auto* destination = t.find("destination");
        const auto* length = t.find("length");
        if (!valid_address(source) || !valid_address(destination) ||
            !length || length->type != toml::Value::Type::Integer || length->integer <= 0 ||
            length->integer > 0x1000000 - source->integer ||
            length->integer > 0x1000000 - destination->integer ||
            (destination->integer & 1) || (length->integer & 1)) {
            error = "[[code.copy]] needs 24-bit source and destination ranges, an even destination and a positive even length";
            return false;
        }
        out.code_copies.push_back({static_cast<u32>(source->integer),
                                   static_cast<u32>(destination->integer),
                                   static_cast<u32>(length->integer)});
    }

    for (const auto& t : doc.array("code.witness")) {
        const auto* address = t.find("address");
        const auto hex = t.string("bytes");
        // A 68000 instruction is 2 to 10 bytes, in words.
        if (!valid_address(address) || (address->integer & 1) || hex.size() < 4 ||
            hex.size() > 20 || (hex.size() % 4) ||
            hex.size() / 2 > static_cast<u32>(0x1000000 - address->integer)) {
            error = "[[code.witness]] needs an even 24-bit address and 2 to 10 bytes of whole words in hex";
            return false;
        }
        std::string bytes;
        for (std::size_t i = 0; i < hex.size(); i += 2) {
            unsigned byte = 0;
            const char* end = hex.data() + i + 2;
            if (std::from_chars(end - 2, end, byte, 16).ptr != end) {
                error = "[[code.witness]] bytes must be hexadecimal without spaces or prefixes";
                return false;
            }
            bytes.push_back(static_cast<char>(byte));
        }
        auto& variants = out.code_witnesses[static_cast<u32>(address->integer)];
        if (std::find(variants.begin(), variants.end(), bytes) == variants.end())
            variants.push_back(std::move(bytes));
    }

    for (const toml::Table& t : doc.array("indirect_target")) {
        IndirectTargetSpec spec;
        spec.site = t.integer("site", 0);
        spec.targets = t.integers("targets");
        out.indirect_targets.push_back(std::move(spec));
    }

    for (const toml::Table& t : doc.array("patch.instruction")) {
        PatchSpec patch;
        patch.address = t.integer("address", 0);
        patch.replacement = t.string("replacement", "nop");
        if (patch.replacement != "nop") {
            error = "unsupported instruction patch replacement: " + patch.replacement;
            return false;
        }
        if (out.code_copy_at(patch.address) || out.code_witnesses.contains(patch.address)) {
            error = "[[patch.instruction]] cannot replace a guarded instruction";
            return false;
        }
        out.patches.push_back(std::move(patch));
    }

    for (const toml::Table& t : doc.array("hook")) {
        HookSpec hook;
        hook.address = t.integer("address", 0);
        hook.name = t.string("name");
        hook.mode = t.string("mode", "before");
        if (hook.name.empty()) {
            error = "[[hook]] needs a name";
            return false;
        }
        if (hook.mode != "before" && hook.mode != "after" && hook.mode != "replace") {
            error = "unknown hook mode: " + hook.mode;
            return false;
        }
        out.hooks.push_back(std::move(hook));
    }

    out.extra_entry_points = doc.table("code").integers("entry_points");
    out.harness_halt_address = doc.table("harness").integer("halt_address", 0);
    out.enable_chipset = doc.table("machine").boolean("chipset", true);

    const toml::Table& cap = doc.table("capture");
    if (doc.has_table("capture")) {
        out.capture.enabled = cap.boolean("enabled", true);
        out.capture.trigger = cap.integer("trigger", 0);
        out.capture.start = cap.integer("start", 0);
        out.capture.size = cap.integer("size", 0x80000);
        out.capture.halt = cap.boolean("halt", true);
        out.capture.path = cap.string("path", "capture.bin");
        if (out.capture.enabled && out.capture.trigger == 0) {
            error = "[capture] needs a trigger address";
            return false;
        }
    }

    const toml::Table& ws = doc.table("widescreen");
    out.widescreen.enabled = ws.boolean("enabled", false);
    out.widescreen.extra_left = ws.integer("extra_left", 0);
    out.widescreen.extra_right = ws.integer("extra_right", 0);
    out.widescreen.compensate_modulo = ws.boolean("compensate_modulo", true);

    if (!out.snapshot_banks.empty()) {
        if (out.regions.empty()) {
            error = "banked snapshots require explicit [[memory.region]] mappings";
            return false;
        }
        for (std::size_t i = 0; i < out.regions.size(); ++i) {
            const auto& region = out.regions[i];
            const u64 end = static_cast<u64>(region.start) + region.size;
            if (end > 0x1000000ull || (region.start & 0xfff) || (region.size & 0xfff) ||
                (region.kind != "chip" && region.kind != "slow" && region.kind != "fast" &&
                 region.kind != "rom" && region.kind != "expansion") ||
                region.permissions.empty() || region.permissions.find_first_not_of("rwx") != std::string::npos ||
                (region.kind == "rom" && region.permissions.find('w') != std::string::npos)) {
                error = "banked snapshot memory regions need valid page-aligned mappings/permissions (ROM is read-only)";
                return false;
            }
            for (std::size_t j = 0; j < i; ++j) {
                const auto& other = out.regions[j];
                if (region.start < static_cast<u64>(other.start) + other.size && other.start < end) {
                    error = "overlapping banked snapshot memory regions";
                    return false;
                }
            }
        }
        for (const auto& bank : out.snapshot_banks) {
            bool mapped = false;
            for (const auto& region : out.regions) {
                if (bank.address >= region.start && static_cast<u64>(bank.address) + bank.size <=
                    static_cast<u64>(region.start) + region.size &&
                    (!bank.executable || region.permissions.find('x') != std::string::npos)) mapped = true;
            }
            if (!mapped) { error = "snapshot bank lacks a containing memory region/execute permission: " + bank.path; return false; }
        }
    }
    if (out.regions.empty()) {
        // A sensible A500 default so simple manifests stay short.
        out.regions.push_back({0x000000, 0x080000, "chip", "rwx"});
    }
    output = std::move(out);
    return true;
}

} // namespace arecomp
