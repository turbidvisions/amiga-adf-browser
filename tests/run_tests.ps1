# Builds everything in WSL, then runs the tests on Windows (about one minute).
# Uses only files inside this folder. Run:  powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
$root = Split-Path $PSScriptRoot -Parent
$w = (wsl.exe -- wslpath -a ($root -replace '\\', '/')).Trim()
wsl.exe -- bash "$w/tests/prepare.sh"
if ($LASTEXITCODE) { exit 1 }
$exe = "$root\build\tests.exe"
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /optimize+ "/out:$exe" "$PSScriptRoot\Cpu68000.cs" "$PSScriptRoot\Gotek.cs" "$PSScriptRoot\Amiga.cs" "$PSScriptRoot\Tests.cs"
if ($LASTEXITCODE) { exit 1 }
& $exe $root
$bad = $LASTEXITCODE
wsl.exe -- python3 "$w/tests/coverage.py"
exit $bad
