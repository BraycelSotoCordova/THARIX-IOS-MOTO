## Qué cambia y por qué

<!-- Resumen corto. Enlaza el issue si existe: Closes #N -->

## Cómo se probó

<!-- Pasos y resultado: dispositivo usado (Android / iPhone / ESP32), log serie, capturas. -->

## Definición de Hecho (DoD)

Marca todas las casillas antes de pedir revisión. El CI rechaza el PR si queda alguna sin marcar; si una no aplica, márcala y escribe «N/A» al lado.

- [ ] El PR apunta a `develop` (solo `develop` y `hotfix/*` pueden apuntar a `main`)
- [ ] La rama sale de `develop` y se llama `feature/…`, `fix/…` o `chore/…`
- [ ] El código compila y el CI está en verde (Swift/iOS y firmware ESP32)
- [ ] Probado en el dispositivo real, o explicado arriba por qué no aplica
- [ ] Sin cambios fuera del alcance del PR ni código muerto o comentado
- [ ] Sin secretos: PIN reales, MAC, certificados, `.p12` ni perfiles de aprovisionamiento
- [ ] Si toca el protocolo BLE/SPP (comandos, UUID, JSON), Android, iOS y firmware quedan compatibles
- [ ] Si toca relés o seguridad (PIN, bloqueo, watchdog), se describe qué pasa ante fallos y corte de señal
- [ ] Documentación actualizada (README, comentarios) cuando cambia el comportamiento

La aprobación de la otra persona del equipo (mínimo 1) y los comentarios resueltos los exige la protección de rama; no van en esta lista.
