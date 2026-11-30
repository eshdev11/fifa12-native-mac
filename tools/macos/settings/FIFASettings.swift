import AppKit

struct Graphics: Equatable {
    var width = 1920
    var height = 1080
    var quality = 3
    var msaa = 0
    var vsync = true

    init() {}
    init(_ ini: GraphicsINI) {
        width = ini.integer("RESOLUTIONWIDTH", fallback: width)
        height = ini.integer("RESOLUTIONHEIGHT", fallback: height)
        quality = ini.integer("RENDERINGQUALITY", fallback: quality)
        msaa = ini.integer("MSAA_LEVEL", fallback: msaa)
        vsync = ini.integer("WAITFORVSYNC", fallback: 1) != 0
    }

    func save(changesFrom original: Graphics, to url: URL) throws {
        var ini = try GraphicsINI(url)
        if ini.missing || width != original.width || height != original.height {
            ini.set("RESOLUTIONWIDTH", String(width))
            ini.set("RESOLUTIONHEIGHT", String(height))
            ini.set("ASPECTRATIO", String(format: "%.5f", locale: Locale(identifier: "en_US_POSIX"), Double(width) / Double(height)))
        }
        if ini.missing || quality != original.quality { ini.set("RENDERINGQUALITY", String(quality)) }
        if ini.missing || msaa != original.msaa { ini.set("MSAA_LEVEL", String(msaa)) }
        if ini.missing || vsync != original.vsync { ini.set("WAITFORVSYNC", vsync ? "1" : "0") }
        try ini.write(to: url)
    }
}

@main
@MainActor
final class FIFASettingsApp: NSObject, NSApplicationDelegate {
    let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 410, height: 236),
                          styleMask: [.titled, .closable, .miniaturizable], backing: .buffered, defer: false)
    let resolution = NSPopUpButton()
    let quality = NSPopUpButton()
    let msaa = NSPopUpButton()
    let vsync = NSButton(checkboxWithTitle: "Wait for VSync", target: nil, action: nil)
    let status = NSTextField(wrappingLabelWithString: "")
    var original = Graphics()

    static func main() {
        let app = NSApplication.shared
        let delegate = FIFASettingsApp()
        app.setActivationPolicy(.regular)
        app.delegate = delegate
        withExtendedLifetime(delegate) { app.run() }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        window.title = "FIFA 12 Settings"
        window.isReleasedWhenClosed = false
        let root = window.contentView!
        func place(_ view: NSView, _ x: Int, _ y: Int, _ w: Int, _ h: Int) {
            view.frame = NSRect(x: x, y: y, width: w, height: h)
            root.addSubview(view)
        }
        func label(_ title: String, _ y: Int) {
            place(NSTextField(labelWithString: title), 22, y, 126, 20)
        }
        label("Resolution", 188)
        resolution.setAccessibilityLabel("Resolution")
        place(resolution, 153, 186, 220, 27)
        label("Rendering quality", 150)
        label("Anti-aliasing", 116)
        place(quality, 153, 148, 220, 27)
        place(msaa, 153, 114, 220, 27)
        place(vsync, 153, 82, 220, 25)
        let save = NSButton(title: "Save", target: self, action: #selector(saveSettings))
        save.keyEquivalent = "\r"
        place(save, 301, 20, 80, 30)
        status.font = .systemFont(ofSize: 12)
        status.textColor = .secondaryLabelColor
        place(status, 22, 12, 265, 46)
        do { original = try Graphics(GraphicsINI(GraphicsINI.location)) }
        catch { status.stringValue = error.localizedDescription; save.isEnabled = false }
        // Match the standard sizes exposed by the port's DisplayModeSizes().
        let desktop = CGDisplayCopyDisplayMode(CGMainDisplayID())
        let dw = desktop?.pixelWidth ?? original.width
        let dh = desktop?.pixelHeight ?? original.height
        let presets = [(640,480), (800,600), (1024,768), (1152,864), (1280,960),
                       (1280,1024), (1600,1200), (1280,720), (1366,768), (1600,900),
                       (1920,1080), (1920,1200), (2560,1080), (2560,1440), (3440,1440), (3840,2160)]
        var sizes = presets.filter { $0.0 <= max(dw, 1024) && $0.1 <= max(dh, 768) }
        if !sizes.contains(where: { $0 == (dw, dh) }) { sizes.append((dw, dh)) }
        let currentSize = (original.width, original.height)
        let custom = !sizes.contains(where: { $0 == currentSize })
        if custom { sizes.append(currentSize) }
        for (w, h) in sizes.sorted(by: { $0 < $1 }) {
            let selected = (w, h) == currentSize
            let suffix = selected && custom ? " (saved)" : ""
            resolution.addItem(withTitle: "\(w) × \(h)\(suffix)")
            resolution.lastItem?.representedObject = NSValue(size: NSSize(width: w, height: h))
            if selected { resolution.select(resolution.lastItem) }
        }
        func choices(_ menu: NSPopUpButton, _ items: [(Int, String)], _ current: Int) {
            for (tag, title) in items {
                menu.addItem(withTitle: title)
                menu.lastItem?.tag = tag
            }
            if !menu.selectItem(withTag: current) {
                menu.addItem(withTitle: "Current (\(current))")
                menu.lastItem?.tag = current
                menu.selectItem(withTag: current)
            }
        }
        choices(quality, [(1,"Low"), (2,"Medium"), (3,"High")], original.quality)
        choices(msaa, [(0,"Off"), (2,"2× MSAA"), (4,"4× MSAA")], original.msaa)
        vsync.state = original.vsync ? .on : .off
        let bar = NSMenu()
        let appMenu = NSMenu()
        appMenu.addItem(withTitle: "Quit FIFA 12 Settings", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        let item = NSMenuItem()
        bar.addItem(item)
        item.submenu = appMenu
        NSApp.mainMenu = bar
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate()
    }

    @objc func saveSettings() {
        guard let size = (resolution.selectedItem?.representedObject as? NSValue)?.sizeValue else { return }
        var current = original
        current.width = Int(size.width)
        current.height = Int(size.height)
        current.quality = quality.selectedTag()
        current.msaa = msaa.selectedTag()
        current.vsync = vsync.state == .on
        do {
            try current.save(changesFrom: original, to: GraphicsINI.location)
            original = current
            status.stringValue = "Saved. Applies next time FIFA opens."
        } catch { status.stringValue = error.localizedDescription }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}
