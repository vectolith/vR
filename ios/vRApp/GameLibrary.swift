import Foundation
import Combine

struct LibraryGame: Codable, Identifiable {
    let id: UUID
    let name: String
    let platform: String
    let bookmark: Data

    init(url: URL, bookmark: Data) {
        id = UUID()
        name = url.lastPathComponent
        self.bookmark = bookmark
        switch url.pathExtension.lowercased() {
        case "iso", "cso", "pbp", "elf":
            platform = "PSP candidate · format only"
        default:
            platform = "Unknown · not validated"
        }
    }
}

@MainActor
final class GameLibrary: ObservableObject {
    @Published private(set) var games: [LibraryGame] = []
    @Published private(set) var loadError: String?

    private let storageURL: URL

    init() {
        let supportDirectory = FileManager.default.urls(
            for: .applicationSupportDirectory,
            in: .userDomainMask
        )[0]
        storageURL = supportDirectory.appendingPathComponent("library.json")

        do {
            try FileManager.default.createDirectory(
                at: supportDirectory,
                withIntermediateDirectories: true
            )
            if FileManager.default.fileExists(atPath: storageURL.path) {
                let data = try Data(contentsOf: storageURL)
                games = try JSONDecoder().decode([LibraryGame].self, from: data)
            }
        } catch {
            loadError = "Could not load the saved library: \(error.localizedDescription)"
        }
    }

    func add(urls: [URL]) throws {
        guard loadError == nil else {
            throw GameLibraryError.libraryUnavailable
        }

        var updatedGames = games
        for url in urls {
            guard url.startAccessingSecurityScopedResource() else {
                throw GameLibraryError.accessDenied(url.lastPathComponent)
            }
            defer { url.stopAccessingSecurityScopedResource() }

            let bookmark = try url.bookmarkData()
            guard !updatedGames.contains(where: { $0.bookmark == bookmark }) else {
                continue
            }
            updatedGames.append(LibraryGame(url: url, bookmark: bookmark))
        }

        let data = try JSONEncoder().encode(updatedGames)
        try data.write(to: storageURL, options: .atomic)
        games = updatedGames
    }
}

private enum GameLibraryError: LocalizedError {
    case accessDenied(String)
    case libraryUnavailable

    var errorDescription: String? {
        switch self {
        case .accessDenied(let name):
            return "Could not access \(name). Select the file again and retry."
        case .libraryUnavailable:
            return "The saved library could not be loaded, so it was left unchanged."
        }
    }
}
