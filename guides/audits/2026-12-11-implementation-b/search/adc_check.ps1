param(
    [string]$Root = (Get-Location).Path
)
$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path -LiteralPath $Root).Path
$Source = Join-Path $Root 'src/agent_memory/index/Thq4IntervalAdcInternal.cpp'
$Sha = Join-Path $Root 'src/agent_memory/domain/Sha256.cpp'
$Test = Join-Path $Root 'tests/index/thq4_interval_adc_test.cpp'
$Mixed = Join-Path $Root 'guides/audits/2026-12-11-implementation-b/search/adc_mixed.cpp'
$CommonDir = & git -C $Root rev-parse --path-format=absolute --git-common-dir
if ($LASTEXITCODE -ne 0) { throw 'source root must be a Git worktree' }
$Scratch = Join-Path (Split-Path -Parent $CommonDir) '.tmp'
New-Item -ItemType Directory -Force -Path $Scratch | Out-Null
$Scratch = (Resolve-Path -LiteralPath $Scratch).Path
$Work = Join-Path $Scratch ('agent-memory-adc-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $Work | Out-Null
try {
    $Original = Join-Path $Work 'original.cpp'
    Copy-Item -LiteralPath $Source -Destination $Original
    $Text = Get-Content -Raw -LiteralPath $Original
    $Text.Replace('thq4_packed_level(code.data, i)', 'thq4_packed_level(code.data, 0)') |
        Set-Content -NoNewline -LiteralPath (Join-Path $Work 'fixed-coordinate.cpp')
    $Text.Replace('prepared[i][thq4_packed_level', 'prepared[0][thq4_packed_level') |
        Set-Content -NoNewline -LiteralPath (Join-Path $Work 'fixed-lut.cpp')
    $Variants = @('original', 'fixed-coordinate', 'fixed-lut')
    foreach ($Variant in $Variants) {
        $AdcObj = Join-Path $Work "$Variant-adc.obj"
        $ShaObj = Join-Path $Work "$Variant-sha.obj"
        $Base = Join-Path $Work "$Variant-base.exe"
        $MixedExe = Join-Path $Work "$Variant-mixed.exe"
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" /c (Join-Path $Work "$Variant.cpp") /Fo"$AdcObj"
        if ($LASTEXITCODE -ne 0) { throw "$Variant ADC compile failed" }
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" /c $Sha /Fo"$ShaObj"
        if ($LASTEXITCODE -ne 0) { throw 'SHA-256 compile failed' }
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" $AdcObj $ShaObj $Test /Fo"$(Join-Path $Work "$Variant-test.obj")" /Fe"$Base"
        if ($LASTEXITCODE -ne 0) { throw "$Variant regular control failed to build" }
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" $AdcObj $ShaObj $Mixed /Fo"$(Join-Path $Work "$Variant-mixed.obj")" /Fe"$MixedExe"
        if ($LASTEXITCODE -ne 0) { throw "$Variant mixed control failed to build" }
        & $Base; $BaseExit = $LASTEXITCODE
        & $MixedExe; $MixedExit = $LASTEXITCODE
        Write-Output "$Variant existing_exit=$BaseExit mixed_exit=$MixedExit"
        if ($Variant -eq 'original') {
            if ($BaseExit -ne 0) { throw 'original existing test failed' }
            if ($MixedExit -ne 0) { throw 'original mixed control failed' }
        } elseif ($BaseExit -ne 1 -or $MixedExit -ne 1) {
            throw "$Variant mutant did not produce both expected control refusals"
        }
    }
} finally {
    $Owned = (Resolve-Path -LiteralPath $Work).Path
    if ((Split-Path -Parent $Owned) -ne $Scratch -or $Owned -ne $Work) {
        throw 'refusing to clean an unexpected scratch path'
    }
    Remove-Item -LiteralPath $Owned -Recurse -Force
}
exit 0
