// LauncherApp.swift - the Master Launcher: a library of the games this app
// knows, and, for the one chosen, its disc, saved games and settings.
//
// All drawing here is the launcher's own (a yellow hat made of a few shapes);
// nothing is taken from any game.

import SwiftUI
import AppKit
import UniformTypeIdentifiers

@main
struct LauncherApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) var delegate
    @StateObject private var model = LauncherModel()

    var body: some Scene {
        WindowGroup("The Little Girl in the Yellow Hat") {
            LauncherView()
                .environmentObject(model)
                .frame(width: 1040, height: 720)
                .fixedSize()
        }
        .windowResizability(.contentSize)
        .commands { CommandGroup(replacing: .newItem) {} }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.setActivationPolicy(.regular)
        NSApp.activate(ignoringOtherApps: true)
        // --snapshot FILE: write a picture of the window and quit (for checking the layout).
        let args = CommandLine.arguments
        if let i = args.firstIndex(of: "--snapshot"), i + 1 < args.count {
            let file = args[i + 1]
            // Long enough for the engine check (a short child process) to finish.
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) {
                NSApp.windows.first?.makeKeyAndOrderFront(nil)
                NSApp.activate(ignoringOtherApps: true)
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) {
                    if let view = NSApp.windows.first?.contentView,
                       let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
                        view.cacheDisplay(in: view.bounds, to: rep)
                        try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: file))
                    }
                    NSApp.terminate(nil)
                }
            }
        }
    }
}

// MARK: colours

extension Color {
    static let hatYellow = Color(red: 0.98, green: 0.80, blue: 0.16)
    static let ink = Color(red: 0.10, green: 0.12, blue: 0.22)
    static let coatBlue = Color(red: 0.16, green: 0.30, blue: 0.62)
}

// MARK: the hat

/// A straw boater seen from the side: brim, crown, and a dark ribbon with two tails.
struct HatMark: View {
    var body: some View {
        Canvas { ctx, size in
            let w = size.width, h = size.height
            var tails = Path()
            tails.move(to: CGPoint(x: w * 0.70, y: h * 0.50))
            tails.addLine(to: CGPoint(x: w * 0.93, y: h * 0.80))
            tails.move(to: CGPoint(x: w * 0.66, y: h * 0.52))
            tails.addLine(to: CGPoint(x: w * 0.80, y: h * 0.90))
            ctx.stroke(tails, with: .color(.ink), style: StrokeStyle(lineWidth: w * 0.055, lineCap: .round))

            let brim = Path(ellipseIn: CGRect(x: w * 0.04, y: h * 0.46, width: w * 0.92, height: h * 0.24))
            ctx.fill(brim, with: .color(.hatYellow))
            ctx.stroke(brim, with: .color(.ink), lineWidth: w * 0.03)

            let crown = Path(roundedRect: CGRect(x: w * 0.27, y: h * 0.20, width: w * 0.46, height: h * 0.38),
                             cornerRadius: w * 0.10)
            ctx.fill(crown, with: .color(.hatYellow))
            ctx.stroke(crown, with: .color(.ink), lineWidth: w * 0.03)

            let band = Path(CGRect(x: w * 0.27, y: h * 0.44, width: w * 0.46, height: h * 0.09))
            ctx.fill(band, with: .color(.ink))
        }
        .accessibilityHidden(true)
    }
}

// MARK: the window

struct LauncherView: View {
    @EnvironmentObject var model: LauncherModel

    var body: some View {
        HStack(spacing: 0) {
            sidebar
            Divider()
            VStack(spacing: 0) {
                header
                HStack(alignment: .top, spacing: 0) {
                    Form {
                        discSection
                        savesSection
                    }
                    .formStyle(.grouped)
                    .scrollDisabled(true)
                    .frame(width: 408)
                    Form {
                        startupSection
                        pictureSection
                    }
                    .formStyle(.grouped)
                    .scrollDisabled(true)
                    .frame(maxWidth: .infinity)
                }
                footer
            }
        }
        .background(Color(nsColor: .windowBackgroundColor))
    }

    // MARK: library

    private var sidebar: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("Library")
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(.secondary)
                .padding(.horizontal, 16)
                .padding(.top, 16)
                .padding(.bottom, 8)
            ScrollView {
                VStack(alignment: .leading, spacing: 4) {
                    ForEach(model.groups, id: \.self) { group in
                        Text(group.uppercased())
                            .font(.system(size: 10, weight: .semibold))
                            .foregroundStyle(.secondary)
                            .padding(.horizontal, 16)
                            .padding(.top, 6)
                        ForEach(model.games(in: group)) { game in
                            gameRow(game)
                                .padding(.horizontal, 8)
                        }
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            Divider()
            Button {
                addDisc()
            } label: {
                Label("Add Disc…", systemImage: "plus.circle.fill")
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.horizontal, 12)
                    .padding(.vertical, 9)
            }
            .buttonStyle(.plain)
            .font(.system(size: 13, weight: .semibold))
            .foregroundStyle(Color.accentColor)
            .disabled(model.busy || model.building || model.playing)
            .padding(8)
        }
        .frame(width: 230)
        .background(Color(nsColor: .controlBackgroundColor))
    }

    private func gameRow(_ game: Game) -> some View {
        let selected = game.id == model.selectedID
        return HStack(alignment: .top, spacing: 8) {
            VStack(alignment: .leading, spacing: 3) {
                Text(game.shortName)
                    .font(.system(size: 12, weight: selected ? .semibold : .regular))
                    .foregroundStyle(Color.primary)
                    .lineLimit(2)
                    .multilineTextAlignment(.leading)
                Text(String(game.year))
                    .font(.system(size: 10))
                    .foregroundStyle(.secondary)
            }
            Spacer(minLength: 2)
            badge(model.badge(for: game))
        }
        .padding(.horizontal, 9)
        .padding(.vertical, 8)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(selected ? Color.accentColor.opacity(0.18) : Color.clear)
        .clipShape(RoundedRectangle(cornerRadius: 8))
        .contentShape(Rectangle())
        .onTapGesture { model.select(game.id) }
    }

    private func badge(_ badge: GameBadge) -> some View {
        let (text, colour): (String, Color) = {
            switch badge {
            case .ready: return ("Ready", .green)
            case .build: return ("Build", .orange)
            case .addDisc: return ("Add disc", .secondary)
            case .checking: return ("Checking", .secondary)
            }
        }()
        return Text(text)
            .font(.system(size: 9, weight: .semibold))
            .padding(.horizontal, 6)
            .padding(.vertical, 2)
            .foregroundStyle(colour)
            .background(colour.opacity(0.14))
            .clipShape(Capsule())
    }

    // MARK: header

    private var header: some View {
        HStack(alignment: .center, spacing: 16) {
            HatMark()
                .frame(width: 72, height: 60)
            VStack(alignment: .leading, spacing: 3) {
                Text("The Little Girl in the Yellow Hat")
                    .font(.system(size: 23, weight: .bold, design: .serif))
                    .foregroundStyle(Color.ink)
                Text(model.game.title)
                    .font(.system(size: 15, weight: .semibold, design: .serif))
                    .foregroundStyle(Color.coatBlue)
                Text("\(String(model.game.year)) · running natively, from your own disc")
                    .font(.caption)
                    .foregroundStyle(Color.ink.opacity(0.7))
            }
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 24)
        .padding(.vertical, 14)
        .frame(maxWidth: .infinity)
        // The same sunny paper in light and dark mode, so the ink on it always reads.
        .background(
            LinearGradient(colors: [Color(red: 1.0, green: 0.90, blue: 0.52), Color(red: 1.0, green: 0.96, blue: 0.80)],
                           startPoint: .top, endPoint: .bottom)
        )
        .overlay(alignment: .bottom) { Divider() }
    }

    // MARK: the chosen game

    private var discSection: some View {
        Section("Game disc") {
            HStack(alignment: .firstTextBaseline, spacing: 10) {
                Image(systemName: model.discIsValid ? "checkmark.circle.fill" : "opticaldisc")
                    .foregroundStyle(model.discIsValid ? Color.green : Color.secondary)
                VStack(alignment: .leading, spacing: 2) {
                    Text(model.discIsValid ? "Disc found" : "No disc chosen yet")
                    Text(model.discPath.isEmpty
                         ? (Paths.kit != nil ? "Choose your own disc image (.iso, or the .zip it came in) or a folder with the disc's files."
                                             : "Choose your own disc image (.iso) or a folder with the disc's files.")
                         : (model.discPath as NSString).abbreviatingWithTildeInPath)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(2)
                        .truncationMode(.middle)
                }
                Spacer()
                if model.busy { ProgressView().controlSize(.small) }
                Menu("Choose…") {
                    Button(Paths.kit != nil ? "Disc image (.iso or .zip)…" : "Disc image (.iso)…") { chooseImage() }
                    Button("Folder with the disc's files…") { chooseFolder() }
                }
                .fixedSize()
                .disabled(model.busy || model.building || model.playing)
            }
            if model.discIsValid { engineRow }
        }
    }

    /// The engine is the game's own code, recompiled from the disc.
    private var engineRow: some View {
        HStack(alignment: .firstTextBaseline, spacing: 10) {
            if model.building {
                ProgressView().controlSize(.small)
            } else {
                Image(systemName: model.engineMatches == true ? "checkmark.circle.fill"
                                  : model.engineMatches == false ? "hammer.circle.fill" : "circle.dotted")
                    .foregroundStyle(model.engineMatches == true ? Color.green
                                     : model.engineMatches == false ? Color.orange : Color.secondary)
            }
            VStack(alignment: .leading, spacing: 2) {
                Text(model.building ? "Recompiling the game from your disc…"
                     : model.engineMatches == true ? "Engine built for this disc"
                     : model.engineMatches == false ? "This disc needs its engine built" : "Checking the engine…")
                Text(Paths.kit != nil ? "The game's program is translated to native code on this computer, once."
                                      : "The game's program is translated to native code from your disc, on this Mac. It takes about 15 seconds.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
            Spacer()
            if model.engineMatches == false && !model.building {
                Button("Build") { model.buildEngine(model.game) }
                    .disabled(!model.canBuild)
            }
        }
    }

    private var savesSection: some View {
        Section {
            if model.saves.isEmpty {
                Text(model.game.saveFormat == "mate_sav5"
                     ? "None yet. The Puppet Show saves a slot when you exit from the theatre."
                     : "None yet. In the game, MENU then QUIT saves.")
                    .foregroundStyle(.secondary)
            } else {
                ForEach(model.saves) { save in
                    HStack {
                        Image(systemName: "book.closed.fill").foregroundStyle(Color.coatBlue)
                        Text(save.name)
                        Spacer()
                        Text(save.saved, format: .dateTime.day().month().year().hour().minute())
                            .foregroundStyle(.secondary)
                    }
                }
            }
        } header: {
            HStack {
                Text("Saved games")
                Spacer()
                Button("Show in Finder") { model.showSaves() }
                    .buttonStyle(.link)
                    .font(.caption)
            }
        } footer: {
            Text(model.game.saveFormat == "mate_sav5"
                 ? "Five slots in MATE/MAD320. An untouched slot is still the blank one the installer copied from the disc, and is not listed here."
                 : "Each name signed into the book has its own game. Sign in with the same name and choose \u{201C}old game\u{201D} to carry on.")
                .multilineTextAlignment(.leading)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    private var startupSection: some View {
        Section("Starting up") {
            if model.game.has("skip_intro") {
                Toggle("Skip the opening movies", isOn: $model.skipIntro)
            }
            if model.game.has("remember_name") {
                Toggle("Fill in my name on the sign-in book", isOn: $model.rememberName)
            }
            Toggle("Start in full screen", isOn: $model.fullscreen)
            Toggle("Play with a game controller", isOn: $model.gamepad)
            Toggle("Use the game's own mouse pointers", isOn: $model.gamePointers)
        }
    }

    private var pictureSection: some View {
        Section {
            Toggle("Smooth the painting", isOn: $model.smooth)
            Toggle("Redraw edges at twice the size (xBR)", isOn: $model.xbr)
            Picker("Scaling", selection: $model.scaling) {
                ForEach(Scaling.allCases) { Text($0.label).tag($0) }
            }
            Picker("Beside the picture", selection: $model.blurBars) {
                Text("Soft blur").tag(true)
                Text("Black").tag(false)
            }
        } header: {
            Text("Picture")
        } footer: {
            Text("Smoothing melts the 256-colour speckle into washes of paint; xBR takes the stair-steps out of slanted lines. These settings are shared by every game.")
                .multilineTextAlignment(.leading)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    // MARK: footer and choosers

    private var footer: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 2) {
                Text(model.status.isEmpty ? "F8 xBR  ·  F9 screenshot  ·  F10 smoothing  ·  F11 full screen  ·  F12 scaling" : model.status)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(2)
            }
            Spacer()
            Button {
                model.play()
            } label: {
                Label(model.playing ? "Playing" : "Play", systemImage: "play.fill")
                    .font(.title3.weight(.semibold))
                    .padding(.horizontal, 18)
                    .padding(.vertical, 4)
                    .foregroundStyle(Color.ink)
            }
            .buttonStyle(.borderedProminent)
            .tint(.hatYellow)
            .controlSize(.large)
            .keyboardShortcut(.defaultAction)
            .disabled(!model.canPlay)
        }
        .padding(.horizontal, 24)
        .padding(.vertical, 12)
        .overlay(alignment: .top) { Divider() }
    }

    private func addDisc() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = true
        panel.allowsMultipleSelection = false
        panel.allowedContentTypes = [UTType(filenameExtension: "iso") ?? .data, .zip]
        panel.prompt = "Add"
        panel.message = "Choose a disc image (.iso or .zip) or a folder with a disc's files. The launcher works out which game it is."
        if panel.runModal() == .OK, let url = panel.url {
            var isDir: ObjCBool = false
            FileManager.default.fileExists(atPath: url.path, isDirectory: &isDir)
            if isDir.boolValue { model.useFolder(url) } else { model.useImage(url) }
        }
    }

    private func chooseFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.prompt = "Use This Folder"
        panel.message = "Choose the folder that holds the disc's files (it contains \(model.game.exe))."
        if panel.runModal() == .OK, let url = panel.url { model.useFolder(url) }
    }

    private func chooseImage() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = false
        panel.allowedContentTypes = [UTType(filenameExtension: "iso") ?? .data, .zip]
        panel.prompt = "Unpack"
        panel.message = "Choose your own disc image of \(model.game.title). It is unpacked into the app's folder; the image is not changed."
        if panel.runModal() == .OK, let url = panel.url { model.useImage(url) }
    }
}
