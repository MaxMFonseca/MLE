<#
Builds MLE on Windows. Needs Visual Studio (Desktop development with C++), Clang, CMake, Ninja, Git and the Vulkan SDK.

  .\scripts\windows.ps1 -Action Test
  .\scripts\windows.ps1 -Action Run -Target Unit -Preset release
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet("Setup", "Configure", "Build", "Test", "Run")]
    [string]$Action = "Build",

    [ValidateSet("debug", "dev", "release")]
    [string]$Preset = "debug",

    [string]$Target = $env:MLE_TARGET,

    [Parameter(ValueFromRemainingArguments)]
    [string[]]$ProgramArguments = @()
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$BuildRoot = Join-Path $RepoRoot "build\$Preset"

function Invoke-Native {
    param(
        [Parameter(Mandatory)] [string]$FilePath,
        [Parameter()] [string[]]$ArgumentList = @()
    )

    & $FilePath @ArgumentList
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code $LASTEXITCODE`: $FilePath $($ArgumentList -join ' ')"
    }
}

function Invoke-Setup {
    Invoke-Native "git" @("-C", $RepoRoot, "submodule", "update", "--init", "--recursive")
}

function Invoke-Configure {
    Invoke-Setup
    Push-Location $RepoRoot
    try {
        # --fresh, because an old build folder may belong to another generator or toolchain.
        Invoke-Native "cmake" @("--fresh", "--preset", $Preset)
    }
    finally {
        Pop-Location
    }
}

function Invoke-Build {
    if (Test-Path -LiteralPath (Join-Path $BuildRoot "build.ninja")) {
        Invoke-Setup
    }
    else {
        Invoke-Configure
    }
    Invoke-Native "cmake" @("--build", $BuildRoot)
}

switch ($Action) {
    "Setup" { Invoke-Setup }
    "Configure" { Invoke-Configure }
    "Build" { Invoke-Build }
    "Test" {
        Invoke-Build
        Invoke-Native "ctest" @("--test-dir", $BuildRoot, "--output-on-failure", "--no-tests=error")
    }
    "Run" {
        if (-not $Target) {
            throw "Which program? Say it with -Target, or set MLE_TARGET."
        }
        Invoke-Build
        $program = Get-ChildItem $BuildRoot -Recurse -File -Filter "$Target.exe" | Select-Object -First 1
        if (-not $program) {
            throw "No executable '$Target' in $BuildRoot."
        }
        # Settings, saves and logs go to the build folder, not to your own one.
        if (-not $env:MLE_USER_DIR) {
            $env:MLE_USER_DIR = Join-Path $BuildRoot "user"
        }
        Invoke-Native $program.FullName $ProgramArguments
    }
}
