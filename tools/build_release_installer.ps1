param(
    [string]$Version = "1.0.0",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $RootDir "build-win32"
$ReleaseBinDir = Join-Path $BuildDir "bin\SlayTheSpireCpp\Release"
$StageRoot = Join-Path $BuildDir "package_stage"
$StageAppDir = Join-Path $StageRoot "SlayTheSpireCpp"
$DistDir = Join-Path $RootDir "dist"
$CscExe = "C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe"
$IconPath = Join-Path $RootDir "proj.win32\res\game.ico"
$WizardSrc = Join-Path $RootDir "tools\installer\SetupWizard.cs"

if (-not (Test-Path $CscExe)) {
    throw "Required .NET Framework 4.x compiler not found: $CscExe"
}
if (-not (Test-Path $WizardSrc)) {
    throw "Installer source not found: $WizardSrc"
}

if (-not $SkipBuild) {
    Write-Host "[1/6] Building Win32 Release targets SlayTheSpireCpp and spire_cli..."
    $cmakeExe = "F:\VSRoot\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    & $cmakeExe --build $BuildDir --config Release --target SlayTheSpireCpp spire_cli -- /m
    if ($LASTEXITCODE -ne 0) {
        throw "CMake Release build failed with exit code $LASTEXITCODE"
    }
}

Write-Host "[2/6] Validating Resources configs and assets..."
python (Join-Path $RootDir "tools\dev_studio_web.py") --validate
if ($LASTEXITCODE -ne 0) {
    throw "Resource validation failed with exit code $LASTEXITCODE"
}

if (-not (Test-Path (Join-Path $ReleaseBinDir "SlayTheSpireCpp.exe"))) {
    throw "Missing Release binary: $ReleaseBinDir\SlayTheSpireCpp.exe"
}

Write-Host "[3/6] Staging Release files and VC++ runtime..."
if (Test-Path $StageRoot) {
    Remove-Item -Path $StageRoot -Recurse -Force
}
New-Item -ItemType Directory -Path $StageAppDir -Force | Out-Null
New-Item -ItemType Directory -Path $DistDir -Force | Out-Null

# Main executable, pure CLI frontend, and Cocos/third-party DLLs
Copy-Item -Path (Join-Path $ReleaseBinDir "SlayTheSpireCpp.exe") -Destination $StageAppDir -Force
$CliExePath = Join-Path $BuildDir "Release\spire_cli.exe"
if (-not (Test-Path $CliExePath)) {
    throw "Missing CLI Release binary: $CliExePath"
}
Copy-Item -Path $CliExePath -Destination $StageAppDir -Force
Get-ChildItem -Path $ReleaseBinDir -Filter "*.dll" | ForEach-Object {
    Copy-Item -Path $_.FullName -Destination $StageAppDir -Force
}

# App-local x86 VC143 CRT redistributable DLLs (so clean PCs run without VC Redist)
$crtRoots = Get-ChildItem -Path "F:\VSRoot\VC\Redist\MSVC" -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^\d+\.\d+\.\d+' } |
    Sort-Object Name -Descending
$crtDir = $null
foreach ($r in $crtRoots) {
    $candidate = Join-Path $r.FullName "x86\Microsoft.VC143.CRT"
    if (Test-Path $candidate) {
        $crtDir = $candidate
        break
    }
}
if ($crtDir) {
    Get-ChildItem -Path $crtDir -Filter "*.dll" | ForEach-Object {
        Copy-Item -Path $_.FullName -Destination $StageAppDir -Force
    }
}
foreach ($reqCrt in @("msvcp140.dll", "vcruntime140.dll")) {
    if (-not (Test-Path (Join-Path $StageAppDir $reqCrt))) {
        throw "Required CRT DLL missing in staging folder: $reqCrt"
    }
}

# Clean copy of Resources (excluding saves, user settings, temp files, sample-only caches)
$StageResDir = Join-Path $StageAppDir "Resources"
Copy-Item -Path (Join-Path $ReleaseBinDir "Resources") -Destination $StageResDir -Recurse -Force
Get-ChildItem -Path $StageAppDir -Recurse -File |
    Where-Object { $_.Name -match '^save_.*\.json$|^settings\.json$|^achievements_state\.json$|^images\.zip$|\.tmp$|\.pyc$' } |
    Remove-Item -Force
Get-ChildItem -Path $StageAppDir -Recurse -Directory -Filter "__pycache__" |
    Remove-Item -Recurse -Force

# Graphical Developer Studio & Docs
$StageToolsDir = Join-Path $StageAppDir "tools"
$StageUiDir = Join-Path $StageToolsDir "dev_studio_ui"
$StageDocsDir = Join-Path $StageAppDir "docs"
New-Item -ItemType Directory -Path $StageUiDir -Force | Out-Null
New-Item -ItemType Directory -Path $StageDocsDir -Force | Out-Null

Copy-Item -Path (Join-Path $RootDir "tools\dev_studio_web.py") -Destination $StageToolsDir -Force
Copy-Item -Path (Join-Path $RootDir "tools\launch_dev_studio.bat") -Destination $StageToolsDir -Force
Copy-Item -Path (Join-Path $RootDir "tools\dev_studio_ui\index.html") -Destination $StageUiDir -Force
Copy-Item -Path (Join-Path $RootDir "docs\DEVELOPER_GUIDE.md") -Destination $StageDocsDir -Force
Copy-Item -Path (Join-Path $RootDir "docs\TECHNICAL_DESIGN.md") -Destination $StageDocsDir -Force
Copy-Item -Path (Join-Path $RootDir "docs\CLI_IO_SPEC.md") -Destination $StageDocsDir -Force
Copy-Item -Path (Join-Path $RootDir "docs\MOBILE_BUILD.md") -Destination $StageDocsDir -Force

# Release README
$readmeText = @"
Slay the Spire C++ (杀戮尖塔 C++ 复刻版) - Release v$Version
================================================================

1. 启动游戏
   双击 SlayTheSpireCpp.exe 即可开始游戏（已随包附带所需运行库与全套资源）。
   - 支持单人模式与 2-4 人局域网 / IP 联机（支持 PC 与 Android 手机跨平台联机）。
   - 游戏内按 Esc 或点击右上角「暂停」可调整窗口/全屏、快速模式、暂离保存。
   - 按 F11 或 Alt+Enter 快速切换全屏。
   - 个人存档与设置保存在 %LOCALAPPDATA%\SlayTheSpireCpp\（卸载游戏不会删档）。

2. 启动图形化开发者工坊 (WebUI)
   - 双击 tools\launch_dev_studio.bat（需本机已安装 Python 3）。
   - 修改卡牌、怪物、遗物或导出 Mod 到 Resources\mods\ 后，回到游戏按 F5 热重载即可生效。
   - 详情请查阅 docs\DEVELOPER_GUIDE.md；移动端构建与跨平台联机说明见 docs\MOBILE_BUILD.md。

3. 纯命令行模式 (spire_cli.exe)
   - 与图形版共用同一套 C++17 核心逻辑与联机协议 v2，无界面依赖，支持本机多进程经云端中继跨端混排。
   - 运行 spire_cli.exe --help 查看参数；实时联机或管道驱动请添加 --auto-poll。
   - 完整输入输出规范请查阅 docs\CLI_IO_SPEC.md。
"@
[System.IO.File]::WriteAllText((Join-Path $StageAppDir "README_RELEASE.txt"), $readmeText, (New-Object System.Text.UTF8Encoding($false)))

Write-Host "[4/6] Compiling standalone Uninstall.exe..."
$UninstallExe = Join-Path $StageAppDir "Uninstall.exe"
$StageIconPath = Join-Path $StageRoot "installer.ico"
$iconArgs = @()
if (Test-Path $IconPath) {
    $icoPy = Join-Path $StageRoot "make_ico.py"
    [System.IO.File]::WriteAllText($icoPy, @'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGBA")
im.save(sys.argv[2], format="ICO", sizes=[(16, 16), (32, 32), (48, 48)], bitmap_format="bmp")
'@, (New-Object System.Text.UTF8Encoding($false)))
    python $icoPy $IconPath $StageIconPath
    if ($LASTEXITCODE -eq 0 -and (Test-Path $StageIconPath)) {
        $iconArgs += "/win32icon:$StageIconPath"
    } else {
        throw "Icon conversion failed for $IconPath"
    }
}
& $CscExe /nologo /target:winexe /platform:x86 /optimize+ /codepage:65001 /define:UNINSTALLER_ONLY @iconArgs `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll `
    /out:$UninstallExe $WizardSrc
if ($LASTEXITCODE -ne 0) {
    throw "csc.exe failed compiling Uninstall.exe"
}

Write-Host "[5/6] Compressing Portable ZIP and Installer Payload..."
$PayloadZip = Join-Path $StageRoot "payload.zip"
$PortableZip = Join-Path $DistDir "SlayTheSpireCpp-Portable-$Version-win32.zip"

$packPy = Join-Path $StageRoot "pack_zip.py"
[System.IO.File]::WriteAllText($packPy, @'
import sys, zipfile
from pathlib import Path

stage_app = Path(sys.argv[1])
payload_zip = Path(sys.argv[2])
portable_zip = Path(sys.argv[3])

files = sorted([p for p in stage_app.rglob("*") if p.is_file()])

with zipfile.ZipFile(payload_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
    for p in files:
        rel = p.relative_to(stage_app).as_posix()
        zf.write(p, rel)

with zipfile.ZipFile(portable_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
    for p in files:
        if p.name == "Uninstall.exe":
            continue
        rel = Path("SlayTheSpireCpp") / p.relative_to(stage_app)
        zf.write(p, rel.as_posix())

print(f"PACKED payload={payload_zip.stat().st_size} portable={portable_zip.stat().st_size} files={len(files)}")
'@, (New-Object System.Text.UTF8Encoding($false)))
python $packPy $StageAppDir $PayloadZip $PortableZip
if ($LASTEXITCODE -ne 0) {
    throw "Python zip compression failed"
}

Write-Host "[6/6] Compiling Single-File Setup Installer EXE..."
$SetupExe = Join-Path $DistDir "SlayTheSpireCpp-Setup-$Version-win32.exe"
& $CscExe /nologo /target:winexe /platform:x86 /optimize+ /codepage:65001 @iconArgs `
    /resource:"$PayloadZip,SpirePayload.zip" `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll `
    /out:$SetupExe $WizardSrc
if ($LASTEXITCODE -ne 0) {
    throw "csc.exe failed compiling Setup EXE"
}

# Generate SHA256SUMS.txt (preserving any non-win32 artifacts such as Android APK)
$setupHash = (Get-FileHash -Path $SetupExe -Algorithm SHA256).Hash
$portableHash = (Get-FileHash -Path $PortableZip -Algorithm SHA256).Hash
$setupSize = (Get-Item $SetupExe).Length
$portableSize = (Get-Item $PortableZip).Length

$sumsFile = Join-Path $DistDir "SHA256SUMS.txt"
$setupName = "SlayTheSpireCpp-Setup-$Version-win32.exe"
$portableName = "SlayTheSpireCpp-Portable-$Version-win32.zip"
$existingOther = @()
if (Test-Path $sumsFile) {
    $existingOther = Get-Content -Path $sumsFile | Where-Object {
        $_ -and ($_ -notmatch [regex]::Escape($setupName)) -and ($_ -notmatch [regex]::Escape($portableName))
    }
}
$allLines = @(
    "$setupHash  $setupName  ($setupSize bytes)",
    "$portableHash  $portableName  ($portableSize bytes)"
) + $existingOther
[System.IO.File]::WriteAllText($sumsFile, (($allLines -join "`r`n") + "`r`n"), (New-Object System.Text.UTF8Encoding($false)))

Write-Host ""
Write-Host "=== RELEASE PACKAGING COMPLETE ==="
Write-Host "Setup EXE   : $SetupExe ($setupSize bytes, SHA256=$setupHash)"
Write-Host "Portable ZIP: $PortableZip ($portableSize bytes, SHA256=$portableHash)"
Write-Host "Checksums   : $(Join-Path $DistDir 'SHA256SUMS.txt')"
