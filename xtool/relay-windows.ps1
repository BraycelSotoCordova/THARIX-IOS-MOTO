# Abre el servicio de dispositivos de Apple de Windows hacia WSL (puerto 27015).
# Hace falta una sola vez (o tras reiniciar WSL si cambia su IP). Ejecutar como ADMINISTRADOR:
#   powershell -ExecutionPolicy Bypass -File xtool\relay-windows.ps1
# Requisito: app "Apple Devices" (Microsoft Store) instalada y abierta al menos una vez.
$wsl = (Get-NetIPAddress -InterfaceAlias 'vEthernet (WSL*' -AddressFamily IPv4 | Select-Object -First 1).IPAddress
if (-not $wsl) { throw "No se encontró la interfaz de WSL. Abre una terminal de WSL e inténtalo de nuevo." }

netsh interface portproxy delete v4tov4 listenaddress=$wsl listenport=27015 2>&1 | Out-Null
netsh interface portproxy add v4tov4 listenaddress=$wsl listenport=27015 connectaddress=127.0.0.1 connectport=27015

Remove-NetFirewallRule -DisplayName 'Tharix usbmuxd relay' -ErrorAction SilentlyContinue
New-NetFirewallRule -DisplayName 'Tharix usbmuxd relay' -Direction Inbound -Protocol TCP -LocalPort 27015 `
    -InterfaceAlias 'vEthernet (WSL*' -Action Allow | Out-Null

Write-Host "Listo. En WSL usa:  export USBMUXD_SOCKET_ADDRESS=${wsl}:27015"
