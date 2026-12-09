param([int]$Jobs = 2)
$ErrorActionPreference = 'Stop'
$texRunner = [IO.Path]::GetFullPath($PSScriptRoot)
$texWorktree = [IO.Path]::GetFullPath((Join-Path $texRunner '../..'))
$texProject = [IO.Path]::GetFullPath((Join-Path $texWorktree '../..'))
$texTree = Join-Path $texRunner 'tree'
$texBuild = Join-Path $texRunner 'build'
if ((Split-Path $texWorktree -Leaf) -ne 'sol-texstore') { throw 'Use the isolated sol-texstore worktree' }
if (-not $texTree.StartsWith($texWorktree + [IO.Path]::DirectorySeparatorChar)) { throw 'Unsafe assembly path' }
$texBase = Join-Path $texProject 'releases/v0.4.24/runner-source/LegoBattles-PC-0.4.24-runner-source'
$texPython = Join-Path $texProject '.venv/Scripts/python.exe'
$texGenerated = Join-Path $texProject 'wt/claude-build/port/generated' # shared ROM-derived input, read only
$env:PATH = 'C:\msys64\ucrt64\bin;C:\msys64\usr\bin;' + $env:PATH
if (-not (Test-Path -LiteralPath (Join-Path $texTree 'runner/CMakeLists.txt'))) {
    New-Item -ItemType Directory -Path $texTree -Force | Out-Null
    foreach ($part in @('cmake','recompiler','runner','vendor')) {
        Copy-Item -LiteralPath (Join-Path $texBase $part) -Destination $texTree -Recurse
    }
}
foreach ($source in Get-ChildItem -LiteralPath (Join-Path $texRunner 'src') -Filter 'lb_*' -File) {
    $dest = Join-Path $texTree ('runner/src/' + $source.Name)
    if ($source.Name -in @('lb_hires_soft.inc','lb_band_soft.inc')) { $dest = Join-Path $texTree ('runner/vendor/melonds/' + $source.Name) }
    if ((Test-Path -LiteralPath $dest) -or $source.Name -like 'lb_coop_*' -or $source.Name -like 'lb_texture_store.*') {
        Copy-Item -LiteralPath $source.FullName -Destination $dest -Force
    }
}
New-Item -ItemType Directory -Path (Join-Path $texTree 'runner/src/battles') -Force | Out-Null
foreach ($name in @('types.h','mem.h','registry.c','divmod.c','leaf.c','softfloat.c')) {
    Copy-Item -LiteralPath (Join-Path $texWorktree ('src/battles/' + $name)) -Destination (Join-Path $texTree ('runner/src/battles/' + $name)) -Force
}
function Short-Path([string]$Value) { (& 'C:\msys64\usr\bin\cygpath.exe' -m -s $Value).Trim() }
$texCmake = Join-Path $texTree 'runner/CMakeLists.txt'
$texText = [IO.File]::ReadAllText($texCmake).Replace('D:/Claude_RTSGames/tools/imgui', (Short-Path (Join-Path $texProject 'tools/imgui')))
[IO.File]::WriteAllText($texCmake, $texText)
& $texPython -B (Join-Path $texRunner 'apply_hooks.py') --texture-store (Join-Path $texTree 'runner')
if ($LASTEXITCODE) { throw 'Texture-store hooks failed' }
New-Item -ItemType Directory -Path $texBuild -Force | Out-Null
$texArgs = @('-G','Unix Makefiles','-DCMAKE_BUILD_TYPE=Release',
    '-DCMAKE_EXE_LINKER_FLAGS=-static-libgcc -static-libstdc++ -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic',
    '-DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe','-DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe',
    '-DNDS_BOOTSTRAP_FIRMWARE=ON', ('-DNDS_GENERATED_DIR=' + (Short-Path (Join-Path $texProject 'tools/bios-generated'))),
    ('-DNDS_TITLE_BANK_DIR=' + (Short-Path $texGenerated)), '-DNDS_TITLE_ROM_SHA1=da60469bd143eb8f47ecf0d7951181b4783c91b4',
    '-S',(Short-Path (Join-Path $texTree 'runner')), '-B',(Short-Path $texBuild))
& 'C:\msys64\ucrt64\bin\cmake.exe' @texArgs *> (Join-Path $texBuild 'texstore-configure.log')
if ($LASTEXITCODE) { throw 'Configure failed; see texstore-configure.log' }
& 'C:\msys64\ucrt64\bin\cmake.exe' --build $texBuild --target nds_runner -j $Jobs *> (Join-Path $texBuild 'texstore-build.log')
if ($LASTEXITCODE) { throw 'Build failed; see texstore-build.log' }
Write-Output (Join-Path $texBuild 'nds_runner.exe')
