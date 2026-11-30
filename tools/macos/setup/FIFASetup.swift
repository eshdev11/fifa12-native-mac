import AppKit
import UniformTypeIdentifiers

final class DropView: NSView {
    var select: ((URL) -> Void)?
    var enabled = true

    private func archive(_ sender: NSDraggingInfo) -> URL? {
        let urls = sender.draggingPasteboard.readObjects(forClasses: [NSURL.self]) as? [URL]
        guard enabled, urls?.count == 1, let url = urls?.first,
              url.isFileURL, url.pathExtension.lowercased() == "7z" else { return nil }
        return url
    }

    override func draggingEntered(_ sender: NSDraggingInfo) -> NSDragOperation {
        archive(sender) == nil ? [] : .copy
    }

    override func performDragOperation(_ sender: NSDraggingInfo) -> Bool {
        guard let url = archive(sender) else { return false }
        select?(url)
        return true
    }
}

@main
@MainActor
final class Setup: NSObject, NSApplicationDelegate {
    let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 550, height: 330),
                          styleMask: [.titled, .closable, .miniaturizable], backing: .buffered, defer: false)
    let root = DropView()
    let source = NSTextField(labelWithString: "Drop FIFA 12.7z here or choose the archive.")
    let choose = NSButton(title: "Choose Archive…", target: nil, action: nil)
    let install = NSButton(title: "Install", target: nil, action: nil)
    let progress = NSProgressIndicator()
    let status = NSTextField(labelWithString: "")
    let details = NSTextView()
    var selection: URL?
    var activeProcess: Process?

    static func main() {
        let app = NSApplication.shared
        let delegate = Setup()
        app.setActivationPolicy(.regular)
        app.delegate = delegate
        withExtendedLifetime(delegate) { app.run() }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String
        window.title = version.map { "FIFA 12 Setup · Preview \($0)" } ?? "FIFA 12 Setup"
        window.isReleasedWhenClosed = false
        window.contentView = root
        root.registerForDraggedTypes([.fileURL])
        root.select = { [weak self] url in self?.select(url) }
        func place(_ view: NSView, _ x: Int, _ y: Int, _ w: Int, _ h: Int) {
            view.frame = NSRect(x: x, y: y, width: w, height: h)
            root.addSubview(view)
        }
        place(source, 20, 277, 352, 25)
        source.lineBreakMode = .byTruncatingMiddle
        place(choose, 379, 275, 151, 30)
        choose.target = self
        choose.action = #selector(pick)
        progress.isIndeterminate = true
        progress.isDisplayedWhenStopped = false
        place(progress, 20, 245, 510, 12)
        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.borderType = .bezelBorder
        place(scroll, 20, 66, 510, 165)
        details.isEditable = false
        details.isVerticallyResizable = true
        details.autoresizingMask = [.width]
        details.textContainer?.widthTracksTextView = true
        details.font = NSFont.monospacedSystemFont(ofSize: 11, weight: .regular)
        scroll.documentView = details
        place(status, 20, 23, 378, 22)
        place(install, 419, 17, 111, 32)
        install.target = self
        install.action = #selector(start)
        install.isEnabled = false
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func select(_ url: URL) {
        selection = url
        source.stringValue = url.lastPathComponent
        source.toolTip = url.path
        install.isEnabled = true
    }

    @objc func pick() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [UTType(filenameExtension: "7z") ?? .archive]
        if panel.runModal() == .OK, let url = panel.url { select(url) }
    }

    @objc func start() {
        if let process = activeProcess {
            if process.isRunning { process.interrupt() }
            install.isEnabled = false
            status.stringValue = "Cancelling…"
            return
        }
        guard let selection, let resources = Bundle.main.resourceURL else { return }
        let fm = FileManager.default
        let apps = fm.isWritableFile(atPath: "/Applications") ? URL(fileURLWithPath: "/Applications")
            : fm.homeDirectoryForCurrentUser.appendingPathComponent("Applications")
        let destination = apps.appendingPathComponent("FIFA 12.app")
        var arguments = [resources.appendingPathComponent("start.sh").path, selection.path, "--gui"]
        if fm.fileExists(atPath: destination.path) {
            let alert = NSAlert()
            alert.messageText = "Replace the installed FIFA 12 app?"
            alert.informativeText = destination.path
            alert.addButton(withTitle: "Cancel")
            alert.addButton(withTitle: "Replace")
            guard alert.runModal() == .alertSecondButtonReturn else { return }
            arguments.append("--replace")
        }
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/bash")
        process.arguments = arguments
        let replies = Pipe()
        process.standardInput = replies
        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe
        details.string = ""
        do { try process.run() } catch {
            status.stringValue = error.localizedDescription
            return
        }
        activeProcess = process
        root.enabled = false
        choose.isEnabled = false
        install.title = "Cancel"
        window.standardWindowButton(.closeButton)?.isEnabled = false
        progress.startAnimation(nil)
        status.stringValue = "Installing…"
        Task {
            do {
                for try await line in pipe.fileHandleForReading.bytes.lines {
                    if line == "FIFA12_SETUP_WAIT_FOR_QUIT" {
                        let alert = NSAlert()
                        alert.messageText = "FIFA 12 is open"
                        alert.informativeText = "Save your game and quit FIFA 12, then click Retry to continue."
                        alert.addButton(withTitle: "Retry")
                        alert.addButton(withTitle: "Cancel")
                        let reply = alert.runModal() == .alertFirstButtonReturn ? "retry" : "cancel"
                        try replies.fileHandleForWriting.write(contentsOf: Data((reply + "\n").utf8))
                        continue
                    }
                    details.textStorage?.append(NSAttributedString(string: line + "\n"))
                    details.scrollToEndOfDocument(nil)
                }
            } catch {
                details.textStorage?.append(NSAttributedString(string: error.localizedDescription))
            }
            process.waitUntilExit()
            finish(success: process.terminationStatus == 0, apps: apps)
        }
    }

    func finish(success: Bool, apps: URL) {
        activeProcess = nil
        window.standardWindowButton(.closeButton)?.isEnabled = true
        progress.stopAnimation(nil)
        root.enabled = !success
        choose.isEnabled = !success
        install.isEnabled = true
        if success {
            install.title = "Done"
            install.target = window
            install.action = #selector(NSWindow.performClose(_:))
            status.stringValue = "Installed in " + apps.path
        } else {
            install.title = "Install"
            status.stringValue = "Setup stopped. See details above."
        }
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        activeProcess == nil ? .terminateNow : .terminateCancel
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}
