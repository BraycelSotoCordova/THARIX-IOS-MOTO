// swift-tools-version: 6.0
import PackageDescription

// Paquete SOLO para compilar la app con xtool (Linux/WSL, sin Mac).
// Las fuentes se copian desde backend/ y frontend/ con `bash xtool/preparar.sh`;
// no se editan aquí. El proyecto de Xcode y el Package.swift de la raíz no cambian.
let package = Package(
    name: "Tharix",
    platforms: [.iOS(.v17)],
    products: [
        .library(name: "Tharix", targets: ["Tharix"])
    ],
    targets: [
        .target(
            name: "Tharix",
            swiftSettings: [
                .define("THARIX_APP"),
                .swiftLanguageMode(.v5)   // el código está escrito para Swift 5 (igual que SWIFT_VERSION = 5.0 en Xcode)
            ]
        )
    ]
)
