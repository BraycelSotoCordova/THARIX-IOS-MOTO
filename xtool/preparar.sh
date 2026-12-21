#!/usr/bin/env bash
# Copia las fuentes e imágenes de la app al paquete de xtool.
# Ejecutar desde cualquier carpeta (en WSL/Linux):  bash xtool/preparar.sh
set -euo pipefail

raiz="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
dest="$raiz/xtool"
assets="$raiz/frontend/Tharix/Resources/Assets.xcassets"

rm -rf "$dest/Sources" "$dest/Resources"
mkdir -p "$dest/Sources/Tharix" "$dest/Resources"

# Fuentes: la app completa (sin tests ni widget). Los nombres de archivo son únicos.
cp "$raiz"/backend/*.swift                       "$dest/Sources/Tharix/"
cp "$raiz"/frontend/Tharix/App/*.swift           "$dest/Sources/Tharix/"
cp "$raiz"/frontend/Tharix/Theme/*.swift         "$dest/Sources/Tharix/"
cp "$raiz"/frontend/Tharix/Views/*.swift         "$dest/Sources/Tharix/"
cp "$raiz"/frontend/Shared/TharixActivity.swift  "$dest/Sources/Tharix/"
cp "$raiz"/frontend/Shared/TharixIntents.swift   "$dest/Sources/Tharix/"

# Imágenes: xtool no compila catálogos .xcassets, se copian como archivos sueltos.
cp "$assets/AppIcon.appiconset/Icon.png"                         "$dest/Resources/AppIcon.png"
cp "$assets/tharix_logo.imageset/tharix_logo.png"                "$dest/Resources/"
cp "$assets/moto_login.imageset/moto_login.jpg"                  "$dest/Resources/"
cp "$assets/moto_menu.imageset/moto_menu.jpg"                    "$dest/Resources/"
cp "$assets/moto_configuraciones.imageset/moto_configuraciones.jpg" "$dest/Resources/"

echo "Listo: $(ls "$dest/Sources/Tharix" | wc -l) archivos Swift y $(ls "$dest/Resources" | wc -l) recursos en $dest"
