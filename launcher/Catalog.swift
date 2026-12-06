// Catalog.swift - the games the launcher knows, from games/catalog.json.
//
// The file is the one list (it also drives the Makefile); a launcher that
// cannot find it still works, from the built-in copy below. Nothing here is
// game art or game code: titles and file names only.

import Foundation

struct Game: Identifiable, Codable, Hashable {
    let id: String
    let title: String
    let subtitle: String?
    let year: Int
    let group: String
    let runtime: String
    let exe: String
    let engine: String
    let legacyEngine: String?
    let saveFormat: String
    let legacyDataDir: [String: String]?
    let features: [String]
    let status: String

    enum CodingKeys: String, CodingKey {
        case id, title, subtitle, year, group, runtime, exe, engine, features, status
        case legacyEngine = "legacy_engine"
        case saveFormat = "save_format"
        case legacyDataDir = "legacy_data_dir"
    }

    /// The engine's file name: `madeline` for European Adventures (the name its
    /// saves and old launchers already use), `madeline-mate` for the Puppet Show.
    var engineFileName: String { legacyEngine ?? engine }
    /// The make target's name (`GAME=euro`, `GAME=mate`).
    var makeGame: String { id == "puppet-show" ? "mate" : "euro" }
    func has(_ feature: String) -> Bool { features.contains(feature) }

    /// The title without its "Madeline" prefix, for the narrow sidebar.
    var shortName: String {
        for prefix in ["Madeline and the ", "Madeline: "] where title.hasPrefix(prefix) {
            return String(title.dropFirst(prefix.count))
        }
        return title
    }
}

struct Catalog: Codable {
    let appName: String
    let games: [Game]

    enum CodingKeys: String, CodingKey { case appName = "app_name", games }

    /// Used when no catalog.json is beside the launcher, in its kit, or in a
    /// source checkout: a standalone binary still lists both games.
    static let fallback = Catalog(appName: "The Little Girl in the Yellow Hat", games: [
        Game(id: "european-adventures",
             title: "Madeline: European Adventures",
             subtitle: "Across Europe", year: 1996, group: "Adventures",
             runtime: "win32-pe", exe: "MADEURO.EXE", engine: "madeline-euro",
             legacyEngine: "madeline", saveFormat: "euro_sav10",
             legacyDataDir: ["macos": "MadelineEuropeanAdventures",
                             "windows": "MadelineEuropeanAdventures",
                             "linux": "madeline-european-adventures"],
             features: ["skip_intro", "remember_name", "game_pointers", "printing", "osk"],
             status: "ready"),
        Game(id: "puppet-show",
             title: "Madeline and the Magnificent Puppet Show",
             subtitle: "The Magnificent Puppet Show", year: 1995, group: "Adventures",
             runtime: "win16-ne", exe: "MATE/MATE.EXE", engine: "madeline-mate",
             legacyEngine: nil, saveFormat: "mate_sav5", legacyDataDir: nil,
             features: ["game_pointers"], status: "ready"),
    ])

    static func load() -> Catalog {
        var candidates: [URL] = []
        if let resources = Bundle.main.resourceURL {
            candidates.append(resources.appendingPathComponent("catalog.json"))
        }
        if let exe = Bundle.main.executableURL {
            candidates.append(exe.deletingLastPathComponent().appendingPathComponent("catalog.json"))
        }
        let cwd = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
        candidates.append(cwd.appendingPathComponent("catalog.json"))
        candidates.append(cwd.appendingPathComponent("games/catalog.json"))
        if let root = Paths.sourceRoot { candidates.append(root.appendingPathComponent("games/catalog.json")) }
        for url in candidates {
            if let data = try? Data(contentsOf: url),
               let catalog = try? JSONDecoder().decode(Catalog.self, from: data),
               !catalog.games.isEmpty {
                return catalog
            }
        }
        return .fallback
    }
}
