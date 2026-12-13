param(
    [string]$Root = (Get-Location).Path
)
$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path -LiteralPath $Root).Path
$Source = Join-Path $Root 'src/agent_memory/index/Thq4IntervalAdcInternal.cpp'
$Sha = Join-Path $Root 'src/agent_memory/domain/Sha256.cpp'
$Test = Join-Path $Root 'tests/index/thq4_interval_adc_test.cpp'
$Mixed = Join-Path $Root 'guides/audits/2026-12-11-implementation-b/search/adc_mixed.cpp'
$Work = Join-Path ([System.IO.Path]::GetTempPath()) ('agent-memory-adc-' + [guid]::NewGuid().ToString('N'))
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
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" /c $Sha /Fo"$ShaObj"
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" $AdcObj $ShaObj $Test /Fo"$(Join-Path $Work "$Variant-test.obj")" /Fe"$Base"
        & cl /nologo /std:c++17 /O2 /EHsc /W4 /I"$Root/src" /I"$Root/src/agent_memory/index" $AdcObj $ShaObj $Mixed /Fo"$(Join-Path $Work "$Variant-mixed.obj")" /Fe"$MixedExe"
        & $Base; $BaseExit = $LASTEXITCODE
        & $MixedExe; $MixedExit = $LASTEXITCODE
        Write-Output "$Variant existing_exit=$BaseExit mixed_exit=$MixedExit"
        if ($Variant -eq 'original') {
            if ($BaseExit -ne 0) { throw 'original existing test failed' }
            if ($MixedExit -ne 0) { throw 'original mixed control failed' }
        } elseif ($BaseExit -eq 0 -or $MixedExit -eq 0) {
            throw "$Variant mutant was accepted"
        }
    }
} finally {
    Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue
}
