// swift-tools-version: 5.10
import PackageDescription

// The Xcode project builds the complete app. This package runs the same portable XCTest cases.
let package = Package(
    name: "Tharix",
    platforms: [.macOS(.v13), .iOS(.v17)],
    targets: [
        .target(name: "Tharix", path: "backend", exclude: ["BLEMotoService.swift", "KeychainStore.swift"],
                sources: ["Protocol.swift", "SettingsStore.swift", "StarterControl.swift"]),
        .testTarget(name: "TharixTests", dependencies: ["Tharix"], path: "frontend/TharixTests")
    ]
)
