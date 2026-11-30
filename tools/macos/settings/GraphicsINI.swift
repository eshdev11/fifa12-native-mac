import Foundation

struct GraphicsINI {
    static var location: URL {
        let env = ProcessInfo.processInfo.environment
        let base = env["XDG_DATA_HOME"].flatMap { $0.isEmpty ? nil : URL(fileURLWithPath: $0) }
            ?? FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support")
        return base.appendingPathComponent("fifa12/drive_c/Documents and Settings/Player/My Documents/FIFA 12/fifasetup.ini")
    }

    static let defaults = "RESOLUTIONWIDTH = 1920\r\nRESOLUTIONHEIGHT = 1080\r\nASPECTRATIO = 1.77777\r\nRENDERINGQUALITY = 3\r\nMSAA_LEVEL = 0\r\nWAITFORVSYNC = 1\r\nVOICECHAT = 0\r\n"
    var lines: [String]
    let separator: String
    let missing: Bool

    init(_ url: URL) throws {
        let source: String
        do {
            source = try String(contentsOf: url, encoding: .utf8)
            missing = false
        } catch let error as NSError where error.domain == NSCocoaErrorDomain && error.code == NSFileReadNoSuchFileError {
            source = Self.defaults
            missing = true
        }
        separator = source.contains("\r\n") ? "\r\n" : "\n"
        lines = source.replacingOccurrences(of: "\r\n", with: "\n").components(separatedBy: "\n")
    }

    private func parts(_ line: String) -> (String, Range<String.Index>)? {
        guard let equals = line.firstIndex(of: "=") else { return nil }
        let key = line[..<equals].trimmingCharacters(in: .whitespaces).uppercased()
        let rest = line[line.index(after: equals)...]
        let value = rest.prefix { $0 != ";" && $0 != "#" }
        let start = value.drop(while: { $0.isWhitespace }).startIndex
        let end = value.lastIndex(where: { !$0.isWhitespace }).map { line.index(after: $0) } ?? start
        return (key, start..<end)
    }

    func integer(_ key: String, fallback: Int) -> Int {
        for line in lines.reversed() {
            if let (name, range) = parts(line), name == key {
                return Int(line[range]) ?? fallback
            }
        }
        return fallback
    }

    mutating func set(_ key: String, _ value: String) {
        var found = false
        for i in lines.indices {
            if let (name, range) = parts(lines[i]), name == key {
                lines[i].replaceSubrange(range, with: value)
                found = true
            }
        }
        if !found {
            let index = lines.last == "" ? lines.count - 1 : lines.count
            lines.insert("\(key) = \(value)", at: index)
        }
    }

    func write(to url: URL) throws {
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try lines.joined(separator: separator).write(to: url, atomically: true, encoding: .utf8)
    }
}
