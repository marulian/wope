<#
.SYNOPSIS
    Installs WOPE's Git pre-commit hook shim into the repository's common .git/hooks directory.
.DESCRIPTION
    Delegates to the tracked scripts/git-hooks/pre-commit hook when present on the checked-out
    branch, and enforces protected-branch rules (master, dev) even on older branches where
    scripts/git-hooks/ is not yet checked out. Works across main and linked worktrees.
#>

$ErrorActionPreference = 'Stop'

$gitCommonDir = (git rev-parse --git-common-dir 2>$null | Select-Object -First 1)
if (-not $gitCommonDir) {
    Write-Error 'Not inside a Git repository.'
    exit 1
}

# Unset local core.hooksPath if previously set so Git uses <git-common-dir>/hooks.
$existingHooksPath = git config --local --get core.hooksPath 2>$null
if ($LASTEXITCODE -eq 0 -and $existingHooksPath) {
    git config --local --unset core.hooksPath
}
$global:LASTEXITCODE = 0

$hooksDir = Join-Path $gitCommonDir 'hooks'
if (-not (Test-Path $hooksDir)) {
    New-Item -ItemType Directory -Path $hooksDir -Force | Out-Null
}

$shimPath = Join-Path $hooksDir 'pre-commit'
$shimContent = @'
#!/bin/sh
set -eu
repo_root="$(git rev-parse --show-toplevel 2>/dev/null || true)"
if [ -n "$repo_root" ] && [ -f "$repo_root/scripts/git-hooks/pre-commit" ]; then
    exec sh "$repo_root/scripts/git-hooks/pre-commit" "$@"
fi
branch="$(git symbolic-ref --short HEAD 2>/dev/null || true)"
merge_head="$(git rev-parse --git-path MERGE_HEAD 2>/dev/null || true)"
if [ "$branch" = "master" ] || [ "$branch" = "dev" ]; then
    if [ -n "$merge_head" ] && [ -f "$merge_head" ]; then
        exit 0
    fi
    if [ "${WOPE_ALLOW_PROTECTED_COMMIT:-0}" != "1" ]; then
        echo "ERROR: Direct commits to '$branch' are blocked by WOPE pre-commit policy." >&2
        echo "Create a task branch from dev instead: git switch -c feat/<name> dev" >&2
        exit 1
    fi
fi
exit 0
'@

$shimContent = $shimContent.Replace("`r`n", "`n") + "`n"
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
[System.IO.File]::WriteAllText($shimPath, $shimContent, $utf8NoBom)

Write-Host "Installed WOPE pre-commit hook shim at: $shimPath" -ForegroundColor Green
