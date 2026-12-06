// Settings.swift - where the games' files live, the settings files, the saved
// games, and the model the window is built from.
//
// The engine (src/core/config.c, src/core/platform.c) is the authority on
// paths and on "key=value" lines. The launcher keeps the same contract:
//
//   <app folder>/settings.ini          settings every game shares
//   <game folder>/madeline.ini         the game's disc and its own options
//
// European Adventures keeps its old folder, so a v01 player's saves, disc and
// engine stay exactly where they were. A game with no old folder lives in
// <app folder>/games/<id>. MADELINE_SAVE_DIR moves all of it for tests:
// settings.ini at its root and each game at games/<id>, which is what the
// launcher passes to the engine it starts.

import Foundation
import AppKit

enum Paths {
    static let platform = "macos"
    static let home = FileManager.default.homeDirectoryForCurrentUser

    /// Set by a test: nothing outside this folder is read or written.
    static let saveOverride: URL? = {
        guard let over = ProcessInfo.processInfo.environment["MADELINE_SAVE_DIR"], !over.isEmpty else { return nil }
        return URL(fileURLWithPath: over)
    }()

    /// ~/Library/Application Support/TheLittleGirlInTheYellowHat: settings.ini,
    /// and games/<id> for a game that has no folder of its own.
    static let globalDir: URL = {
        if let over = saveOverride { return over }
        return home.appendingPathComponent("Library/Application Support/TheLittleGirlInTheYellowHat")
    }()
    static let globalIni = globalDir.appendingPathComponent("settings.ini")

    static func gameDir(_ game: Game) -> URL {
        if let over = saveOverride {
            return over.appendingPathComponent("games").appendingPathComponent(game.id)
        }
        if let legacy = game.legacyDataDir?[platform], !legacy.isEmpty {
            return home.appendingPathComponent("Library/Application Support").appendingPathComponent(legacy)
        }
        return globalDir.appendingPathComponent("games").appendingPathComponent(game.id)
    }
    static func gameIni(_ game: Game) -> URL {
        gameDir(game).appendingPathComponent("madeline.ini")
    }
    /// A game's old folder's madeline.ini, for the first look at shared settings.
    static func legacyIni(_ game: Game) -> URL? {
        guard let legacy = game.legacyDataDir?[platform], !legacy.isEmpty else { return nil }
        return home.appendingPathComponent("Library/Application Support")
            .appendingPathComponent(legacy).appendingPathComponent("madeline.ini")
    }

    /// The checkout this app was built from (written into the app by `make app`).
    static var sourceRoot: URL? {
        guard let file = Bundle.main.resourceURL?.appendingPathComponent("source-root"),
              let text = try? String(contentsOf: file, encoding: .utf8) else { return nil }
        let root = URL(fileURLWithPath: text.trimmingCharacters(in: .whitespacesAndNewlines))
        return FileManager.default.fileExists(atPath: root.appendingPathComponent("Makefile").path) ? root : nil
    }

    /// A release's kit: what the app carries instead of the engine.
    static let kit: URL? = {
        var candidates: [URL] = []
        if let over = ProcessInfo.processInfo.environment["MADELINE_KIT"], !over.isEmpty {
            candidates.append(URL(fileURLWithPath: over))
        }
        if let resources = Bundle.main.resourceURL { candidates.append(resources.appendingPathComponent("kit")) }
        return candidates.first { FileManager.default.fileExists(atPath: $0.appendingPathComponent("kit.json").path) }
    }()

    /// A game's engine: a release's in the game's folder; else beside the
    /// launcher inside the app, else a development build.
    static func engine(_ game: Game) -> URL? {
        var candidates: [URL] = []
        if let over = ProcessInfo.processInfo.environment["MADELINE_ENGINE"], !over.isEmpty {
            candidates.append(URL(fileURLWithPath: over))
        }
        if kit != nil { candidates.append(gameDir(game).appendingPathComponent("engine").appendingPathComponent(game.engineFileName)) }
        if let exe = Bundle.main.executableURL {
            candidates.append(exe.deletingLastPathComponent().appendingPathComponent(game.engineFileName))
        }
        let cwd = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
        if let root = sourceRoot { candidates.append(root.appendingPathComponent("build").appendingPathComponent(game.id == "puppet-show" ? "mate/madeline-mate" : "madeline")) }
        candidates.append(cwd.appendingPathComponent("build").appendingPathComponent(game.id == "puppet-show" ? "mate/madeline-mate" : "madeline"))
        return candidates.first { FileManager.default.isExecutableFile(atPath: $0.path) }
    }

    /// A file below `base`, matching each part of `relative` without case
    /// (`MATE/MATE.EXE` is `Mate/mate.exe` on a Linux disc image).
    static func find(_ base: URL, _ relative: String) -> URL? {
        var here = base
        for part in relative.split(separator: "/") {
            let want = String(part)
            let names = (try? FileManager.default.contentsOfDirectory(atPath: here.path)) ?? []
            guard let name = names.first(where: { $0.caseInsensitiveCompare(want) == .orderedSame }) else { return nil }
            here.appendPathComponent(name)
        }
        return FileManager.default.fileExists(atPath: here.path) ? here : nil
    }
}

/// A "key=value" file that keeps its unknown lines and comments.
struct IniFile {
    private(set) var lines: [String] = []

    init() {}
    init(url: URL) {
        if let text = try? String(contentsOf: url, encoding: .utf8) {
            lines = text.split(separator: "\n", omittingEmptySubsequences: false).map(String.init)
            if lines.last == "" { lines.removeLast() }
        }
    }

    private static func parse(_ line: String) -> (key: String, value: String)? {
        let body = line.split(separator: "#", maxSplits: 1, omittingEmptySubsequences: false).first.map(String.init) ?? ""
        guard let eq = body.firstIndex(of: "=") else { return nil }
        let key = body[..<eq].trimmingCharacters(in: .whitespaces)
        let value = body[body.index(after: eq)...].trimmingCharacters(in: .whitespaces)
        return key.isEmpty ? nil : (key, value)
    }

    func string(_ key: String) -> String? {
        lines.reversed().lazy.compactMap(IniFile.parse).first { $0.key == key }?.value
    }
    func has(_ key: String) -> Bool { string(key) != nil }
    func flag(_ key: String, default fallback: Bool) -> Bool {
        guard let v = string(key)?.lowercased() else { return fallback }
        return (Int(v) ?? 0) != 0 || v == "yes" || v == "true" || v == "on"
    }

    mutating func set(_ key: String, _ value: String) {
        let entry = "\(key)=\(value)"
        if let i = lines.firstIndex(where: { IniFile.parse($0)?.key == key }) {
            lines[i] = entry
            lines = lines.enumerated().filter { $0.offset == i || IniFile.parse($0.element)?.key != key }.map(\.element)
        } else {
            lines.append(entry)
        }
    }

    func write(to url: URL) throws {
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try (lines.joined(separator: "\n") + "\n").write(to: url, atomically: true, encoding: .utf8)
    }
}

/// One saved game.
struct SaveSlot: Identifiable {
    let slot: Int
    let name: String
    let saved: Date
    var id: String { "\(slot)-\(name)" }

    /// European Adventures: a name in the first 15 bytes, and a non-zero word
    /// at 0xF0 marks a file the game discards (docs/NOTES.md).
    private static func euro(_ dir: URL) -> [SaveSlot] {
        (0..<10).compactMap { slot -> SaveSlot? in
            let url = dir.appendingPathComponent("CWONDERS/MADEURO/\(slot).sav")
            guard let handle = try? FileHandle(forReadingFrom: url),
                  let head = try? handle.read(upToCount: 0xF2), head.count == 0xF2,
                  head[0xF0] == 0, head[0xF1] == 0, head[0] != 0 else { return nil }
            let bytes = head.prefix(15).prefix { $0 != 0 }
            let name = String(decoding: bytes, as: UTF8.self)
            let date = (try? url.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            return SaveSlot(slot: slot, name: name, saved: date)
        }
    }

    /// The Puppet Show: five 634,701-byte slots. The installer seeds blank
    /// ones from the disc; a slot the player saved has a different 1,467-byte
    /// state block (docs/NOTES-MATE.md). No name is in the format, so the slot
    /// number and the file's date identify it.
    private static func mate(_ dir: URL, disc: String) -> [SaveSlot] {
        var slots: [SaveSlot] = []
        for slot in 1...5 {
            let name = String(format: "MAD%02d.SAV", slot)
            guard let url = Paths.find(dir, "MATE/MAD320/\(name)"), let handle = try? FileHandle(forReadingFrom: url),
                  let state = try? handle.read(upToCount: 0x5BB), state.count == 0x5BB else { continue }
            let size = (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
            guard size == 634_701 else { continue }
            var blank = false
            if !disc.isEmpty,
               let seed = Paths.find(URL(fileURLWithPath: disc), "MATE/MAD320/\(name)"),
               let f = try? FileHandle(forReadingFrom: seed),
               let seedState = try? f.read(upToCount: 0x5BB), seedState.count == 0x5BB {
                blank = seedState == state
            } else {
                // Without the disc: a blank seed has about 30 non-zero bytes in
                // its state block; a played slot many more.
                blank = state.reduce(0) { $1 != 0 ? $0 + 1 : $0 } <= 64
            }
            if blank { continue }
            let date = (try? url.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            slots.append(SaveSlot(slot: slot, name: "Slot \(slot)", saved: date))
        }
        return slots
    }

    static func all(for game: Game, dir: URL, disc: String) -> [SaveSlot] {
        let saves: [SaveSlot]
        switch game.saveFormat {
        case "mate_sav5": saves = mate(dir, disc: disc)
        default: saves = euro(dir)
        }
        return saves.sorted { $0.saved > $1.saved }
    }

    /// The folder "Show in Finder" opens.
    static func folder(for game: Game, dir: URL) -> URL {
        game.saveFormat == "mate_sav5" ? dir.appendingPathComponent("MATE/MAD320") : dir.appendingPathComponent("CWONDERS/MADEURO")
    }
}

enum Scaling: String, CaseIterable, Identifiable {
    case smooth, sharp, crt, nearest, integer
    var id: String { rawValue }
    var label: String {
        switch self {
        case .smooth: return "Smooth"
        case .sharp: return "Sharp"
        case .crt: return "CRT monitor"
        case .nearest: return "Blocky pixels"
        case .integer: return "Whole multiples only"
        }
    }
}

/// What the library badge in the sidebar says.
enum GameBadge { case ready, build, addDisc, checking }

enum EngineState { case unknown, ready, needsBuild }

/// Everything the window shows, for every game in the catalog.
@MainActor
final class LauncherModel: ObservableObject {
    let catalog: Catalog
    @Published private(set) var selectedID: String
    @Published private(set) var discPaths: [String: String] = [:]
    @Published private(set) var engineStates: [String: EngineState] = [:]

    // The selected game's settings.
    @Published var discPath: String = "" { didSet { save() } }
    @Published var skipIntro: Bool = false { didSet { save() } }
    @Published var rememberName: Bool = true { didSet { save() } }
    @Published var fullscreen: Bool = false { didSet { save() } }
    @Published var smooth: Bool = true { didSet { save() } }
    @Published var xbr: Bool = false { didSet { save() } }
    @Published var gamepad: Bool = true { didSet { save() } }
    @Published var gamePointers: Bool = false { didSet { save() } }
    @Published var scaling: Scaling = .smooth { didSet { save() } }
    @Published var blurBars: Bool = true { didSet { save() } }

    @Published var saves: [SaveSlot] = []
    @Published var status = ""
    @Published var busy = false
    @Published var building = false
    @Published var playing = false
    /// Was the engine recompiled from this game's disc? nil: not checked yet.
    @Published var engineMatches: Bool?

    private var loading = true

    init() {
        let catalog = Catalog.load()
        self.catalog = catalog
        let asked = LauncherModel.argument("--game")
        self.selectedID = catalog.games.first { $0.id == asked }?.id ?? catalog.games.first?.id ?? "european-adventures"
        self.discPaths = LauncherModel.storedDiscs(catalog)
        loadGame()
        loading = false
        saves = SaveSlot.all(for: game, dir: Paths.gameDir(game), disc: discPath)
        checkEngines()
    }

    private nonisolated static func argument(_ name: String) -> String? {
        let args = CommandLine.arguments
        guard let i = args.firstIndex(of: name), i + 1 < args.count else { return nil }
        return args[i + 1]
    }
    private nonisolated static func storedDiscs(_ catalog: Catalog) -> [String: String] {
        var discs: [String: String] = [:]
        for game in catalog.games {
            discs[game.id] = IniFile(url: Paths.gameIni(game)).string("cd") ?? ""
        }
        return discs
    }

    var game: Game { catalog.games.first { $0.id == selectedID } ?? catalog.games[0] }
    func game(_ id: String) -> Game? { catalog.games.first { $0.id == id } }
    var groups: [String] { catalog.games.reduce(into: []) { if !$0.contains($1.group) { $0.append($1.group) } } }
    func games(in group: String) -> [Game] { catalog.games.filter { $0.group == group } }

    func discIsValid(_ game: Game) -> Bool {
        guard let path = discPaths[game.id], !path.isEmpty else { return false }
        return Paths.find(URL(fileURLWithPath: path), game.exe) != nil
    }
    var discIsValid: Bool { discIsValid(game) }

    func badge(for game: Game) -> GameBadge {
        guard discIsValid(game) else { return .addDisc }
        switch engineStates[game.id] ?? .unknown {
        case .ready: return .ready
        case .needsBuild: return .build
        case .unknown: return .checking
        }
    }

    func select(_ id: String) {
        guard id != selectedID, catalog.games.contains(where: { $0.id == id }) else { return }
        selectedID = id
        loadGame()
        if discIsValid(game), engineStates[id] == nil { checkEngine(game) }
        else { engineMatches = engineStates[id].map { $0 == .ready } }
    }

    // MARK: settings

    /// The first look at a shared setting: the game's own line wins, then the
    /// app's settings.ini, then (a v01 player, before settings.ini exists) the
    /// old madeline.ini. Reading it never writes anything.
    private func sharedString(_ key: String, gameIni: IniFile, seed: IniFile?) -> String? {
        if let v = gameIni.string(key) { return v }
        if let v = IniFile(url: Paths.globalIni).string(key) { return v }
        return seed?.string(key)
    }
    private func sharedFlag(_ key: String, gameIni: IniFile, seed: IniFile?, default fallback: Bool) -> Bool {
        guard let v = sharedString(key, gameIni: gameIni, seed: seed)?.lowercased() else { return fallback }
        return (Int(v) ?? 0) != 0 || v == "yes" || v == "true" || v == "on"
    }

    private func loadGame() {
        loading = true
        let game = self.game
        let ini = IniFile(url: Paths.gameIni(game))
        let seed: IniFile? = {
            guard Paths.saveOverride == nil, !FileManager.default.fileExists(atPath: Paths.globalIni.path),
                  let legacy = Paths.legacyIni(game) else { return nil }
            return IniFile(url: legacy)
        }()
        discPath = discPaths[game.id] ?? ""
        skipIntro = ini.flag("skip_intro", default: false)
        rememberName = ini.flag("remember_name", default: true)
        fullscreen = sharedFlag("fullscreen", gameIni: ini, seed: seed, default: false)
        smooth = sharedFlag("smooth", gameIni: ini, seed: seed, default: true)
        xbr = sharedString("upscale", gameIni: ini, seed: seed) == "xbr"
        gamepad = sharedFlag("gamepad", gameIni: ini, seed: seed, default: true)
        gamePointers = sharedString("pointer", gameIni: ini, seed: seed) == "game"
        scaling = Scaling(rawValue: sharedString("scale", gameIni: ini, seed: seed) ?? "") ?? .smooth
        blurBars = (sharedString("bars", gameIni: ini, seed: seed) ?? "blur") != "black"
        engineMatches = engineStates[game.id].map { $0 == .ready }
        loading = false
        saves = SaveSlot.all(for: game, dir: Paths.gameDir(game), disc: discPath)
    }

    private func save() {
        guard !loading else { return }
        let game = self.game
        var ini = IniFile(url: Paths.gameIni(game))
        // A shared key already in the game's file would beat settings.ini in
        // the engine, so it is moved with the new value too.
        let overrides = ["fullscreen", "smooth", "upscale", "scale", "bars", "gamepad", "pointer"]
            .filter { ini.has($0) }
        ini.set("cd", discPath)
        if game.has("skip_intro") { ini.set("skip_intro", skipIntro ? "1" : "0") }
        if game.has("remember_name") { ini.set("remember_name", rememberName ? "1" : "0") }
        var global = IniFile(url: Paths.globalIni)
        func both(_ key: String, _ value: String) {
            global.set(key, value)
            if overrides.contains(key) { ini.set(key, value) }
        }
        both("fullscreen", fullscreen ? "1" : "0")
        both("smooth", smooth ? "1" : "0")
        both("upscale", xbr ? "xbr" : "off")
        both("gamepad", gamepad ? "1" : "0")
        both("pointer", gamePointers ? "game" : "plain")
        both("scale", scaling.rawValue)
        both("bars", blurBars ? "blur" : "black")
        do {
            try ini.write(to: Paths.gameIni(game))
            try global.write(to: Paths.globalIni)
        } catch {
            status = "Could not save settings: \(error.localizedDescription)"
        }
        discPaths[game.id] = discPath
    }

    /// Re-read what the game may have changed while it ran (F8, F10, F11, F12)
    /// and the saves.
    func reload() {
        loadGame()
    }

    // MARK: the disc

    func showSaves() {
        let dir = SaveSlot.folder(for: game, dir: Paths.gameDir(game))
        let target = FileManager.default.fileExists(atPath: dir.path) ? dir : Paths.gameDir(game)
        NSWorkspace.shared.open(target)
    }

    /// Run the kit's tool with the kit's own Python (-B: nothing is written
    /// inside the app). The exit status; -1: it did not start.
    nonisolated static func runKit(_ kit: URL, _ args: [String], log: URL? = nil) -> Int32 {
        let tool = Process()
        tool.executableURL = kit.appendingPathComponent("python/bin/python3")
        tool.arguments = ["-I", "-B", kit.appendingPathComponent("madeline_kit.py").path] + args
        var out: FileHandle?
        if let log {
            try? FileManager.default.createDirectory(at: log.deletingLastPathComponent(), withIntermediateDirectories: true)
            FileManager.default.createFile(atPath: log.path, contents: nil)
            out = try? FileHandle(forWritingTo: log)
        }
        tool.standardOutput = out ?? FileHandle.nullDevice
        tool.standardError = out ?? FileHandle.nullDevice
        guard (try? tool.run()) != nil else { return -1 }
        tool.waitUntilExit()
        return tool.terminationStatus
    }

    /// The environment an engine must see in a test: its own folder and the
    /// shared settings.ini, exactly where the launcher is writing them.
    nonisolated static func engineEnvironment(_ game: Game) -> [String: String]? {
        guard Paths.saveOverride != nil else { return nil }
        var env = ProcessInfo.processInfo.environment
        env["MADELINE_SAVE_DIR"] = Paths.gameDir(game).path
        env["MADELINE_GLOBAL_INI"] = Paths.globalIni.path
        return env
    }

    /// Run a program and collect what it printed.
    nonisolated static func capture(_ executable: URL, _ args: [String], environment: [String: String]? = nil) -> (Int32, String) {
        let tool = Process()
        tool.executableURL = executable
        tool.arguments = args
        if let environment { tool.environment = environment }
        let pipe = Pipe()
        tool.standardOutput = pipe
        tool.standardError = FileHandle.nullDevice
        guard (try? tool.run()) != nil else { return (-1, "") }
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        tool.waitUntilExit()
        return (tool.terminationStatus, String(decoding: data, as: UTF8.self))
    }

    /// Which games are on this image or folder, by catalog: the kit knows how
    /// to read an ISO; a checkout asks bsdtar for the names in it.
    nonisolated static func identify(_ path: URL, catalog: Catalog) -> [String] {
        if let kit = Paths.kit {
            let (_, text) = capture(kit.appendingPathComponent("python/bin/python3"),
                                    ["-I", "-B", kit.appendingPathComponent("madeline_kit.py").path, "identify", "--json", path.path])
            if let data = text.data(using: .utf8),
               let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
               let ids = object["games"] as? [String] { return ids }
            return text.split(separator: "\n").map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
        }
        let names: [String]
        let attrs = try? FileManager.default.attributesOfItem(atPath: path.path)
        if (attrs?[.type] as? FileAttributeType) == .typeDirectory {
            names = (try? FileManager.default.subpathsOfDirectory(atPath: path.path)) ?? []
        } else {
            let (_, listing) = capture(URL(fileURLWithPath: "/usr/bin/bsdtar"), ["-tf", path.path])
            names = listing.split(separator: "\n").map(String.init)
        }
        return catalog.games.filter { game in
            names.contains { $0.lowercased().hasSuffix(game.exe.lowercased()) }
        }.map(\.id)
    }

    private func chooseTarget(_ ids: [String]) -> Game? {
        if ids.contains(selectedID), let current = game(selectedID) { return current }
        return ids.compactMap { game($0) }.first
    }

    private func setDisc(_ path: String, for game: Game, note: String) {
        if game.id != selectedID { select(game.id) }
        discPaths[game.id] = path
        discPath = path
        status = note
        save()
        checkEngine(game, thenBuild: true)
    }

    /// "Add Disc…" for a folder: whichever catalog game has its EXE there.
    func useFolder(_ url: URL) {
        let matches = catalog.games.filter { Paths.find(url, $0.exe) != nil }
        guard let target = chooseTarget(matches.map(\.id)) else {
            status = "That folder is not a disc this launcher knows."
            return
        }
        let extra = matches.count > 1 ? " (also on this disc: \(matches.filter { $0.id != target.id }.map(\.title).joined(separator: ", ")))" : ""
        setDisc(url.path, for: target, note: "Disc folder set.\(extra)")
    }

    /// "Add Disc…" for an .iso (or the .zip it came in): find the game(s),
    /// unpack it into that game's folder, then build its engine if needed.
    func useImage(_ url: URL) {
        busy = true
        status = "Looking at \(url.lastPathComponent)…"
        let catalog = self.catalog
        Task.detached {
            let ids = LauncherModel.identify(url, catalog: catalog)
            await MainActor.run {
                guard let target = self.chooseTarget(ids) else {
                    self.busy = false
                    self.status = "That image is not a disc this launcher knows."
                    return
                }
                let extra = ids.count > 1 ? " (also on this image: \(ids.filter { $0 != target.id }.compactMap { self.game($0)?.title }.joined(separator: ", ")))" : ""
                self.unpack(url, into: target, note: extra)
            }
        }
    }

    private func unpack(_ url: URL, into target: Game, note: String) {
        let dest = Paths.gameDir(target).appendingPathComponent("disc")
        status = "Unpacking \(url.lastPathComponent)…"
        let kit = Paths.kit
        Task.detached {
            let problem: String? = {
                if let kit {
                    let code = LauncherModel.runKit(kit, ["extract", "--game", target.id, "--replace", url.path, dest.path])
                    switch code {
                    case 0: return nil
                    case 65: return "That image does not hold \(target.title)."
                    case 66: return "The disc image could not be read."
                    default: return "Could not unpack that disc image. Is it a .iso, or a .zip with one inside?"
                    }
                }
                do {
                    try? FileManager.default.removeItem(at: dest)
                    try FileManager.default.createDirectory(at: dest, withIntermediateDirectories: true)
                    let (code, _) = LauncherModel.capture(URL(fileURLWithPath: "/usr/bin/bsdtar"), ["-xf", url.path, "-C", dest.path])
                    guard code == 0 else { return "Could not read that disc image." }
                    let chmod = Process()
                    chmod.executableURL = URL(fileURLWithPath: "/bin/chmod")
                    chmod.arguments = ["-R", "u+rwX", dest.path]
                    try chmod.run(); chmod.waitUntilExit()
                    return Paths.find(dest, target.exe) != nil ? nil : "That image does not hold \(target.title)."
                } catch {
                    return error.localizedDescription
                }
            }()
            await MainActor.run {
                self.busy = false
                if let problem {
                    self.status = problem
                } else {
                    self.setDisc(dest.path, for: target, note: "Disc unpacked.\(note)")
                }
            }
        }
    }

    // MARK: the engine

    private func setEngine(_ id: String, _ state: EngineState) {
        engineStates[id] = state
        if id == selectedID { engineMatches = state == .ready }
    }

    func checkEngines() {
        for game in catalog.games where discIsValid(game) { checkEngine(game) }
    }

    /// Ask the engine whether it was built for this disc (`madeline --check`:
    /// 0 yes, 3 no); in a release, the kit, which also knows whether this
    /// version of the app built it.
    func checkEngine(_ game: Game, thenBuild: Bool = false) {
        let id = game.id
        guard discIsValid(game) else { setEngine(id, .unknown); return }
        let disc = discPaths[id] ?? ""
        if let kit = Paths.kit {
            setEngine(id, .unknown)
            let engineDir = Paths.gameDir(game).appendingPathComponent("engine")
            Task.detached {
                let ok = LauncherModel.runKit(kit, ["check", "--game", id, disc, engineDir.path]) == 0
                await MainActor.run {
                    self.setEngine(id, ok ? .ready : .needsBuild)
                    if !ok && thenBuild && id == self.selectedID { self.buildEngine(game) }
                }
            }
            return
        }
        guard let engine = Paths.engine(game) else {
            setEngine(id, .needsBuild)
            if thenBuild && id == selectedID { buildEngine(game) }
            return
        }
        setEngine(id, .unknown)
        let env = LauncherModel.engineEnvironment(game)
        Task.detached {
            let (code, _) = LauncherModel.capture(engine, ["--check", disc], environment: env)
            await MainActor.run {
                self.setEngine(id, code == 0 ? .ready : .needsBuild)
                if code != 0 && thenBuild && id == self.selectedID { self.buildEngine(game) }
            }
        }
    }

    var canBuild: Bool { (Paths.sourceRoot != nil || Paths.kit != nil) && discIsValid && !busy && !building && !playing }
    var canPlay: Bool { discIsValid && engineMatches == true && !busy && !building && !playing && Paths.engine(game) != nil }

    /// Recompile the game from this disc. A release has the kit do it into the
    /// game's folder; a checkout's `make engine-into-app` puts the new engine in
    /// the app.
    func buildEngine(_ game: Game) {
        guard discIsValid(game) else { return }
        let id = game.id
        let disc = discPaths[id] ?? ""
        building = true
        if let kit = Paths.kit {
            status = "Recompiling \(game.shortName) from your disc… (one to three minutes the first time)"
            let log = Paths.gameDir(game).appendingPathComponent("engine-build.log")
            let engineDir = Paths.gameDir(game).appendingPathComponent("engine")
            Task.detached {
                let ok = LauncherModel.runKit(kit, ["build", "--game", id, disc, engineDir.path], log: log) == 0
                await MainActor.run { self.built(ok, id: id, log: log) }
            }
            return
        }
        guard let root = Paths.sourceRoot else {
            building = false
            status = "This disc needs its own engine, and this app does not know where its source is. Run: make app CD=<disc folder>"
            return
        }
        status = "Recompiling \(game.shortName) from your disc…"
        let log = root.appendingPathComponent("build/launcher-build.log")
        Task.detached {
            let make = Process()
            make.executableURL = URL(fileURLWithPath: "/usr/bin/make")
            make.arguments = ["-C", root.path, "engine-into-app", "GAME=\(game.makeGame)", "CD=\(disc)"]
            var env = ProcessInfo.processInfo.environment
            env["PATH"] = "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"   // an app is not given the shell's PATH
            make.environment = env
            try? FileManager.default.createDirectory(at: log.deletingLastPathComponent(), withIntermediateDirectories: true)
            FileManager.default.createFile(atPath: log.path, contents: nil)
            let out = try? FileHandle(forWritingTo: log)
            make.standardOutput = out ?? FileHandle.nullDevice
            make.standardError = out ?? FileHandle.nullDevice
            let ran = (try? make.run()) != nil
            if ran { make.waitUntilExit() }
            let ok = ran && make.terminationStatus == 0
            await MainActor.run { self.built(ok, id: id, log: log) }
        }
    }

    private func built(_ ok: Bool, id: String, log: URL) {
        building = false
        guard ok else {
            setEngine(id, .needsBuild)
            status = "The build failed. See \((log.path as NSString).abbreviatingWithTildeInPath)"
            return
        }
        status = "Engine built for this disc."
        if let game = game(id) { checkEngine(game) }
    }

    // MARK: playing

    func play() {
        // A snapshot run only draws the window: never start a game from it.
        guard !CommandLine.arguments.contains("--snapshot") else { return }
        let game = self.game
        guard let engine = Paths.engine(game) else { status = "The game engine is missing."; return }
        let gameProcess = Process()
        gameProcess.executableURL = engine
        gameProcess.arguments = [discPath]
        gameProcess.currentDirectoryURL = URL(fileURLWithPath: discPath)
        gameProcess.standardOutput = FileHandle.nullDevice
        gameProcess.standardError = FileHandle.nullDevice
        if let env = LauncherModel.engineEnvironment(game) {
            gameProcess.environment = env
        }
        gameProcess.terminationHandler = { finished in
            let code = finished.terminationStatus
            Task { @MainActor in
                self.playing = false
                self.reload()
                self.status = code == 0 ? "" : "The game stopped unexpectedly (code \(code))."
            }
        }
        do {
            try gameProcess.run()
            playing = true
            status = "Playing…"
        } catch {
            status = "Could not start the game: \(error.localizedDescription)"
        }
    }
}
