$ErrorActionPreference = 'Stop'

$projectRoot = Split-Path -Parent $PSScriptRoot
$libRoot = Join-Path $projectRoot 'lib'
$commonLibPath = Join-Path $libRoot 'commonlibsse-ng'
$commonLibUrl = 'https://github.com/alandtse/CommonLibSSE-NG.git'
$commonLibTag = 'v22.4.0'

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw 'Git was not found. Install Git for Windows and re-run this script.'
}

New-Item -ItemType Directory -Force -Path $libRoot | Out-Null

if (-not (Test-Path (Join-Path $commonLibPath 'xmake.lua'))) {
    if (Test-Path $commonLibPath) {
        throw "The folder '$commonLibPath' exists but does not contain CommonLibSSE-NG xmake.lua. Remove or rename it, then retry."
    }

    Write-Host "Fetching CommonLibSSE-NG $commonLibTag..."
    git clone --depth 1 --branch $commonLibTag $commonLibUrl $commonLibPath
    if ($LASTEXITCODE -ne 0) {
        throw 'Failed to clone CommonLibSSE-NG.'
    }
} else {
    Write-Host "CommonLibSSE-NG dependency already present: $commonLibPath"
}

# Install a pinned, static zlib package through xrepo. The plugin parser uses
# zlib to read compressed ESM/ESP/ESL records and to store the road database.
$xrepoCommand = Get-Command xrepo -ErrorAction SilentlyContinue
if (-not $xrepoCommand) {
    throw 'xrepo was not found. Reinstall/update xmake with its package manager (xrepo), then rerun this script.'
}

Write-Host 'Installing pinned zlib 1.3.1 package for Windows x64...'
& $xrepoCommand.Source install -p windows -a x64 -f 'shared=false' 'zlib 1.3.1'
if ($LASTEXITCODE -ne 0) {
    throw 'xrepo failed to install zlib 1.3.1. Check network access and the xmake/xrepo package repository.'
}

Write-Host ''
Write-Host 'Dependency setup completed (CommonLibSSE-NG + zlib 1.3.1). '
Write-Host 'Optional SKSE-MCP SDK is not downloaded automatically; see README.md.'
