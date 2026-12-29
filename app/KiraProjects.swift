// KIRA PROJECTS: a small Mac app around builder/make_rom.py. You choose your installed copy of the PC game, it makes the DS file. macOS 12 or newer, Intel
// (Apple chips through Rosetta). GPL-3.0-or-later. The app holds no pictures, sounds or texts of the game: even the icon on the cartridge is made from your copy.
import SwiftUI
import AppKit

@main struct KiraApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) var delegate
    var body: some Scene {
        WindowGroup { ContentView().environmentObject(Maker.shared).frame(width: 440, height: 640) }
            .commands { CommandGroup(replacing: .newItem) {}; CommandGroup(replacing: .help) { Button("KIRA PROJECTS on GitHub") { NSWorkspace.shared.open(Maker.page) } } }
    }
}
final class Delegate: NSObject, NSApplicationDelegate {
    func applicationDidFinishLaunching(_ n: Notification) { NSApp.windows.first?.styleMask.remove(.resizable); NSApp.windows.first?.title = "KIRA PROJECTS"; Maker.shared.auto() }
    func applicationShouldTerminateAfterLastWindowClosed(_ s: NSApplication) -> Bool { true }
    func applicationShouldTerminate(_ s: NSApplication) -> NSApplication.TerminateReply {
        guard Maker.shared.state == .working else { return .terminateNow }
        let a = NSAlert(); a.messageText = "Stop the conversion?"; a.informativeText = "What is finished is kept. Next time it goes on from there."; a.addButton(withTitle: "Keep going"); a.addButton(withTitle: "Stop and quit")
        if a.runModal() == .alertFirstButtonReturn { return .terminateCancel }
        Maker.shared.stop(); DispatchQueue.main.asyncAfter(deadline: .now() + 2) { NSApp.reply(toApplicationShouldTerminate: true) }; return .terminateLater
    }
}

final class Maker: ObservableObject {
    static let shared = Maker(), page = URL(string: "https://github.com/hikari1965/KIRA-PROJECTS")!
    enum State { case empty, checking, ready, working, done, failed }
    @Published var state = State.empty
    @Published var text = "Choose the folder of your installed PC game."
    @Published var part = 0.0
    @Published var icon: NSImage?
    @Published var game: URL?
    @Published var left = ""
    private(set) var result: URL?; private var task: Process?, awake: NSObjectProtocol?, t0 = Date(), p0 = -1.0, problem = "", buffer = Data()
    let res = Bundle.main.resourceURL!
    var home: URL { FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("KIRA PROJECTS") }

    private func python(_ a: [String], line: @escaping (String) -> Void, end: @escaping (Int32) -> Void) -> Process? {
        let p = Process(), o = Pipe(); p.executableURL = res.appendingPathComponent("python/bin/python3.12"); p.arguments = ["-I", "-B", res.appendingPathComponent("builder/make_rom.py").path] + a
        p.environment = ["PATH": "/usr/bin:/bin", "HOME": NSHomeDirectory(), "TMPDIR": NSTemporaryDirectory(), "FFMPEG": res.appendingPathComponent("bin/ffmpeg").path, "LANG": "en_US.UTF-8"]
        p.standardOutput = o; p.standardError = o; p.qualityOfService = .utility; buffer = Data()
        o.fileHandleForReading.readabilityHandler = { h in let d = h.availableData; if d.isEmpty { h.readabilityHandler = nil; return }
            DispatchQueue.main.async { self.buffer.append(d); while let i = self.buffer.firstIndex(of: 10) { line(String(decoding: self.buffer[self.buffer.startIndex..<i], as: UTF8.self)); self.buffer.removeSubrange(self.buffer.startIndex...i) } } }
        p.terminationHandler = { q in DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { end(q.terminationStatus) } }
        do { try p.run(); return p } catch { problem = error.localizedDescription; end(99); return nil }
    }
    func choose() {
        let o = NSOpenPanel(); o.canChooseDirectories = true; o.canChooseFiles = false; o.prompt = "Choose"; o.message = "Choose the installed game folder. It holds sh2pc.exe and a folder named data."
        if o.runModal() == .OK, let u = o.url { check(u) }
    }
    func check(_ u: URL) {
        state = .checking; text = "Checking your copy…"; icon = nil; game = u; problem = ""; left = ""; part = 0
        try? FileManager.default.createDirectory(at: home, withIntermediateDirectories: true); let png = home.appendingPathComponent("icon.png"); try? FileManager.default.removeItem(at: png); var good = ""
        _ = python(["--game", u.path, "--icon", png.path], line: { l in if l.hasPrefix("@E ") { self.problem = String(l.dropFirst(3)) } else if l.hasPrefix("Your copy") { good = l } }, end: { c in
            if c == 0, let i = NSImage(contentsOf: png) { self.icon = i; self.state = .ready; self.text = good } else { self.state = .failed; self.text = self.problem.isEmpty ? "This folder could not be read." : self.problem } })
    }
    func make() {
        let s = NSSavePanel(); s.nameFieldStringValue = "Silent Hill 2.nds"; s.directoryURL = FileManager.default.urls(for: .desktopDirectory, in: .userDomainMask).first; s.message = "Where should the DS file go? It is about 450 MB."
        if s.runModal() == .OK, let u = s.url { make(to: u) }
    }
    func make(to u: URL) {
        guard let g = game else { return }
        // as many tasks at once as processors, but at least 1.5 GB of memory for each
        let info = ProcessInfo.processInfo, jobs = max(1, min(info.activeProcessorCount, Int(info.physicalMemory / 1_600_000_000)))
        state = .working; text = "Starting…"; part = 0; problem = ""; left = ""; p0 = -1; result = nil; awake = info.beginActivity(options: [.userInitiated, .idleSystemSleepDisabled], reason: "Making the DS file")
        task = python(["--game", g.path, "--work", home.appendingPathComponent("work").path, "--out", u.path, "--jobs", "\(jobs)"], line: { l in
            if l.hasPrefix("@P ") { let w = l.dropFirst(3).split(separator: " ", maxSplits: 1); self.progress(Double(w[0]) ?? 0, w.count > 1 ? String(w[1]) : "") }
            else if l.hasPrefix("@E ") { self.problem = String(l.dropFirst(3)) } else if l.hasPrefix("@D ") { self.result = URL(fileURLWithPath: String(l.dropFirst(3))) }
        }, end: { c in
            if let a = self.awake { info.endActivity(a); self.awake = nil }; self.task = nil; self.left = ""
            if c == 0, self.result != nil { self.state = .done; self.part = 1; self.text = "Your DS file is ready." }
            else if self.problem.hasPrefix("Stopped") { self.state = .ready; self.text = self.problem }
            else { self.state = .failed; self.text = self.problem.isEmpty ? "It stopped (code \(c)). Press the button to go on from here." : self.problem } })
    }
    private func progress(_ p: Double, _ t: String) {
        part = p; text = t; if p0 < 0 { p0 = p; t0 = Date() }
        let d = Date().timeIntervalSince(t0); if p - p0 > 0.03, d > 120 { let r = d / (p - p0) * (1 - p) / 60; left = r > 90 ? String(format: "about %.0f hours left", (r / 60).rounded(.up)) : String(format: "about %.0f minutes left", max(1, r)) }
    }
    func stop() { FileManager.default.createFile(atPath: home.appendingPathComponent("work/STOP").path, contents: nil); text = "Stopping…" }
    func show() { if let r = result { NSWorkspace.shared.activateFileViewerSelecting([r]) } }
    // for tests:  KIRA_AUTO="<game folder>|<out file>"   KIRA_SHOT="<picture.png>" : a picture of the window every five seconds
    func shot(_ f: String) {
        if let v = NSApp.windows.first(where: { $0.title == "KIRA PROJECTS" })?.contentView?.superview, let b = v.bitmapImageRepForCachingDisplay(in: v.bounds) { v.cacheDisplay(in: v.bounds, to: b); try? b.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: f)) }
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { self.shot(f) }
    }
    func auto() { if let f = ProcessInfo.processInfo.environment["KIRA_SHOT"] { shot(f) }; if let e = ProcessInfo.processInfo.environment["KIRA_AUTO"] { let w = e.components(separatedBy: "|"); check(URL(fileURLWithPath: w[0])); if w.count > 1, !w[1].isEmpty { wait(URL(fileURLWithPath: w[1])) } } }
    private func wait(_ u: URL) { DispatchQueue.main.asyncAfter(deadline: .now() + 1) { if self.state == .ready { self.make(to: u) } else if self.state == .checking { self.wait(u) } } }
}

struct ContentView: View {
    @EnvironmentObject var m: Maker
    var body: some View {
        VStack(spacing: 0) {
            Group {
            Text("KIRA PROJECTS").font(.system(size: 25, weight: .semibold)).tracking(5).padding(.top, 26)
            Text("Your own PC game, on a Nintendo DS").font(.system(size: 12)).foregroundColor(.secondary).padding(.top, 5)
            Button(action: m.choose) { Label(m.game == nil ? "Choose game folder…" : m.game!.lastPathComponent, systemImage: "folder").frame(width: 250) }.controlSize(.large).disabled(m.state == .working || m.state == .checking).padding(.top, 22)
            Cartridge(icon: m.icon).frame(width: 214, height: 226).padding(.top, 24)
            }
            Button(action: m.state == .working ? m.stop : m.make) { Text(m.state == .working ? "Stop" : "Make DS rom").font(.system(size: 15, weight: .medium)).frame(width: 190, height: 26) }
                .controlSize(.large).disabled(m.icon == nil || m.state == .checking).padding(.top, 24)
            ProgressView(value: m.part).frame(width: 330).opacity(m.state == .working ? 1 : 0).padding(.top, 14)
            Text(m.text).font(.system(size: 12)).multilineTextAlignment(.center).lineLimit(4).fixedSize(horizontal: false, vertical: true).foregroundColor(m.state == .failed ? .red : .primary).frame(width: 380).padding(.top, 6)
            if m.state == .working { Text(m.left.isEmpty ? "This takes hours. Your Mac stays awake; keep the lid open." : m.left).font(.system(size: 11)).foregroundColor(.secondary).padding(.top, 3) }
            if m.state == .done { Button("Show in Finder", action: m.show).padding(.top, 6) }
            Spacer(minLength: 0)
            Text("Unofficial fan project. Not connected with Konami or Nintendo.\nNothing of the game is inside this app. Do not share the DS file.").font(.system(size: 10)).multilineTextAlignment(.center).foregroundColor(.secondary).padding(.bottom, 14)
        }.frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}
/// a plain DS card, drawn here; the small picture on its label is the one the DS menu will show
struct Cartridge: View {
    let icon: NSImage?
    var body: some View {
        ZStack {
            CardShape().fill(LinearGradient(colors: [Color(white: 0.30), Color(white: 0.20)], startPoint: .top, endPoint: .bottom)); CardShape().stroke(Color(white: 0.45), lineWidth: 1)
            VStack(spacing: 0) {
                ZStack {
                    RoundedRectangle(cornerRadius: 7).fill(Color(white: 0.93)); RoundedRectangle(cornerRadius: 7).stroke(Color(white: 0.6), lineWidth: 1)
                    if let i = icon { Image(nsImage: i).interpolation(.none).resizable().frame(width: 128, height: 128).cornerRadius(3) }
                    else { RoundedRectangle(cornerRadius: 5).stroke(Color(white: 0.7), style: StrokeStyle(lineWidth: 1.5, dash: [6, 5])).frame(width: 128, height: 128) }
                }.frame(width: 172, height: 152).padding(.top, 24)
                HStack(spacing: 5) { ForEach(0..<9) { _ in RoundedRectangle(cornerRadius: 1).fill(Color(white: 0.13)).frame(width: 12, height: 20) } }.padding(.top, 18)
                Spacer(minLength: 0)
            }
        }
    }
}
struct CardShape: Shape {
    func path(in r: CGRect) -> Path {
        let c: CGFloat = 12, n: CGFloat = 20; var p = Path(); p.move(to: CGPoint(x: c, y: 0)); p.addLine(to: CGPoint(x: r.width - n, y: 0)); p.addLine(to: CGPoint(x: r.width, y: n))
        p.addLine(to: CGPoint(x: r.width, y: r.height - c)); p.addQuadCurve(to: CGPoint(x: r.width - c, y: r.height), control: CGPoint(x: r.width, y: r.height)); p.addLine(to: CGPoint(x: c, y: r.height)); p.addQuadCurve(to: CGPoint(x: 0, y: r.height - c), control: CGPoint(x: 0, y: r.height))
        p.addLine(to: CGPoint(x: 0, y: c)); p.addQuadCurve(to: CGPoint(x: c, y: 0), control: .zero); p.closeSubpath(); return p
    }
}
