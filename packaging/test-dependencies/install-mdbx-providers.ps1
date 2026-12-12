$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$mdbxSource = Join-Path $repo 'external/libmdbx'
if (-not (Test-Path (Join-Path $mdbxSource 'CMakeLists.txt'))) {
    throw "libmdbx submodule is not initialized: $mdbxSource"
}
$providerBuild = Join-Path $repo '.build/mdbx-provider'
$providerPrefix = Join-Path $repo '.build/mdbx-provider-prefix'
cmake -S (Join-Path $PSScriptRoot 'mdbx-provider') -B $providerBuild -G Ninja `
    -DCMAKE_BUILD_TYPE=Release "-DMDBX_SOURCE_DIR=$mdbxSource"
cmake --build $providerBuild --target mdbx-static --parallel
cmake --install $providerBuild --prefix $providerPrefix

$containersBuild = Join-Path $repo '.build/mdbx-containers'
$containersPrefix = Join-Path $repo '.build/mdbx-containers-prefix'
cmake -S (Join-Path $repo 'external/mdbx-containers') -B $containersBuild -G Ninja `
    -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=$containersPrefix" `
    "-DCMAKE_PREFIX_PATH=$providerPrefix" -DMDBXC_DEPS_MODE=SYSTEM `
    -DMDBXC_BUILD_EXAMPLES=OFF -DMDBXC_BUILD_TESTS=OFF -DMDBXC_BUILD_BENCHMARKS=OFF -DMDBXC_USE_ASAN=OFF
cmake --build $containersBuild --parallel
cmake --install $containersBuild
