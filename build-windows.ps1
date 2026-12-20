param([ValidateSet("demo","setup")][string]$Target="demo", [int]$ReleaseSequence=0)
$ErrorActionPreference="Stop"
$env:Path="C:\Program Files\Git\cmd;"+$env:Path
$project="C:\esp\sm43g1$Target"
if ($Target -eq "setup") {
    & 'C:\Espressif\tools\python\v5.5.3\venv\Scripts\python.exe' -c 'import sys; from pathlib import Path; sys.path.insert(0, sys.argv[1]); from gen1_compat import apply_panel_ethernet, apply_panel_network_start; project=Path(sys.argv[2]); apply_panel_ethernet(project); apply_panel_network_start(project)' $PSScriptRoot $project
    if ($LASTEXITCODE) { throw "CH390 compatibility patch failed" }
}
$rules="$project/windows-archive.cmake"
Copy-Item "$PSScriptRoot/windows-archive.cmake" $rules
$rules=$rules.Replace('\','/')
Push-Location $project
try {
    . C:\Espressif\tools\Microsoft.v5.5.3.PowerShell_profile.ps1
    $idfConfig = @("-D", "CMAKE_PROJECT_INCLUDE=$rules")
    if ($ReleaseSequence -gt 0) {
        $idfConfig += @("-D", "PROJECT_VER=smartway-$ReleaseSequence")
    }
    idf.py @idfConfig reconfigure
    if ($LASTEXITCODE) { throw "Configuration failed" }
    idf.py build
    if ($LASTEXITCODE) { throw "Build failed" }
    & "$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe" "$PSScriptRoot\verify_build.py" build
    if ($LASTEXITCODE) { throw "Build output checks failed" }
} finally {
    Pop-Location
}
