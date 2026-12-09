#!/usr/bin/env bash
# Aplica la protección de ramas de main y develop.
# Requiere ser ADMINISTRADOR del repositorio y tener `gh` autenticado:  gh auth login
# Uso:  bash .github/proteger-ramas.sh [owner/repo]
set -euo pipefail

REPO="${1:-BraycelSotoCordova/THARIX-IOS-MOTO}"

read -r -d '' REGLAS <<'JSON' || true
{
  "required_status_checks": {
    "strict": true,
    "contexts": [
      "Pruebas Swift y archivo iOS sin firma",
      "Compilar firmware ESP32",
      "Definición de Hecho (DoD)"
    ]
  },
  "enforce_admins": true,
  "required_pull_request_reviews": {
    "required_approving_review_count": 1,
    "dismiss_stale_reviews": true,
    "require_code_owner_reviews": true,
    "require_last_push_approval": true
  },
  "restrictions": null,
  "required_linear_history": false,
  "allow_force_pushes": false,
  "allow_deletions": false,
  "required_conversation_resolution": true
}
JSON

for rama in main develop; do
  echo "Protegiendo $rama en $REPO ..."
  printf '%s' "$REGLAS" | gh api -X PUT "repos/$REPO/branches/$rama/protection" --input - --silent
done

# Borrar la rama de función automáticamente al fusionar el PR
gh api -X PATCH "repos/$REPO" -F delete_branch_on_merge=true --silent
echo "Listo."
