import SwiftUI
import UniformTypeIdentifiers
import UIKit
import QuartzCore

struct ContentView: View {
    @StateObject private var library = GameLibrary()
    @AppStorage("preferredRefreshRate") private var preferredRefreshRate = 120
    @State private var showingImporter = false
    @State private var errorMessage: String?

    private let background = Color(red: 0.035, green: 0.04, blue: 0.063)
    private let card = Color(red: 0.09, green: 0.085, blue: 0.13)
    private let accent = Color(red: 0.71, green: 0.61, blue: 1.0)

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    header
                    libraryCard
                    platformSection
                    refreshRateSection
                    importedGames
                }
                .padding(20)
            }
            .background(background.ignoresSafeArea())
            .toolbar(.hidden, for: .navigationBar)
        }
        .background(
            FrameRateRequestView(framesPerSecond: preferredRefreshRate)
                .frame(width: 0, height: 0)
        )
        .fileImporter(
            isPresented: $showingImporter,
            allowedContentTypes: [.item],
            allowsMultipleSelection: true,
            onCompletion: handleImport
        )
        .alert(
            "Library Error",
            isPresented: Binding(
                get: { errorMessage != nil },
                set: { if !$0 { errorMessage = nil } }
            )
        ) {
            Button("OK", role: .cancel) { errorMessage = nil }
        } message: {
            Text(errorMessage ?? "An unknown error occurred.")
        }
        .onAppear {
            if let loadError = library.loadError {
                errorMessage = loadError
            }
        }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text("vR")
                .font(.system(size: 36, weight: .bold, design: .rounded))
                .foregroundStyle(.white)
            Text("YOUR EMULATION CONSOLE")
                .font(.caption2.weight(.semibold))
                .tracking(2)
                .foregroundStyle(accent)
        }
    }

    private var libraryCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(library.games.isEmpty
                 ? "Your library is empty"
                 : "\(library.games.count) games in your library")
                .font(.title3.weight(.semibold))
                .foregroundStyle(.white)
            Text("Import your own game files. vR stores document references and never copies or modifies source files.")
                .font(.subheadline)
                .foregroundStyle(.secondary)
            Button {
                showingImporter = true
            } label: {
                Label("Import game files", systemImage: "plus")
                    .frame(maxWidth: .infinity)
            }
            .buttonStyle(.borderedProminent)
            .tint(accent)
        }
        .padding(18)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(card, in: RoundedRectangle(cornerRadius: 18))
    }

    private var platformSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            sectionTitle("PLATFORMS")
            HStack(spacing: 8) {
                platformBadge("PSP · BUILDING")
                platformBadge("PS3 · RESEARCH")
            }
            HStack(spacing: 8) {
                platformBadge("PS4 · RESEARCH")
                platformBadge("PS5 · RESEARCH")
            }
        }
    }

    private var refreshRateSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            sectionTitle("DISPLAY REFRESH RATE")
            Picker("Display refresh rate", selection: $preferredRefreshRate) {
                Text("60 Hz").tag(60)
                Text("120 Hz").tag(120)
            }
            .pickerStyle(.segmented)
            .tint(accent)
            Text("The device may use a different supported rate; this does not guarantee game FPS.")
                .font(.caption)
                .foregroundStyle(.secondary)
        }
    }

    private var importedGames: some View {
        VStack(alignment: .leading, spacing: 10) {
            sectionTitle("IMPORTED CONTENT · NOT YET LAUNCHABLE")
            if library.games.isEmpty {
                Text("Imported titles will appear here.")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            } else {
                ForEach(library.games) { game in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(game.name)
                            .font(.subheadline.weight(.medium))
                            .foregroundStyle(.white)
                        Text(game.platform)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(14)
                    .background(card, in: RoundedRectangle(cornerRadius: 12))
                }
            }
        }
    }

    private func sectionTitle(_ title: String) -> some View {
        Text(title)
            .font(.caption.weight(.semibold))
            .tracking(1.5)
            .foregroundStyle(accent)
    }

    private func platformBadge(_ title: String) -> some View {
        Text(title)
            .font(.caption2.weight(.medium))
            .foregroundStyle(Color(red: 0.85, green: 0.82, blue: 1.0))
            .padding(.horizontal, 12)
            .padding(.vertical, 10)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(card, in: RoundedRectangle(cornerRadius: 10))
    }

    private func handleImport(_ result: Result<[URL], Error>) {
        switch result {
        case .success(let urls):
            do {
                try library.add(urls: urls)
            } catch {
                errorMessage = error.localizedDescription
            }
        case .failure(let error):
            if (error as? CocoaError)?.code != .userCancelled {
                errorMessage = error.localizedDescription
            }
        }
    }
}

private struct FrameRateRequestView: UIViewRepresentable {
    let framesPerSecond: Int

    func makeUIView(context: Context) -> FrameRateHintView {
        let view = FrameRateHintView()
        view.isHidden = true
        view.framesPerSecond = framesPerSecond
        return view
    }

    func updateUIView(_ view: FrameRateHintView, context: Context) {
        view.framesPerSecond = framesPerSecond
    }
}

private final class FrameRateHintView: UIView {
    var framesPerSecond = 120 {
        didSet { applyFrameRateRequest() }
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        applyFrameRateRequest()
    }

    private func applyFrameRateRequest() {
        guard #available(iOS 15.0, *),
              let windowScene = window?.windowScene else {
            return
        }
        let rate = Float(framesPerSecond)
        windowScene.preferredFrameRateRange = CAFrameRateRange(
            minimum: rate,
            maximum: rate,
            preferred: rate
        )
    }
}
