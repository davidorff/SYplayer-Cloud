[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)][string]$SourceRoot,
  [Parameter(Mandatory=$true)][string]$SharedBuildRoot,
  [Parameter(Mandatory=$true)][string]$OutputRoot,
  [Parameter(Mandatory=$true)][string]$LogsRoot,
  [Parameter(Mandatory=$true)][string]$ToolsRoot,
  [string]$RunId='', [string]$CommitSha='', [string]$BranchName='',
  [string]$MpvArchivePath='', [string]$MpvArchiveSha256=''
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$SourceRoot=[IO.Path]::GetFullPath($SourceRoot)
$SharedBuildRoot=[IO.Path]::GetFullPath($SharedBuildRoot)
$OutputRoot=[IO.Path]::GetFullPath($OutputRoot)
$LogsRoot=[IO.Path]::GetFullPath($LogsRoot)
$ToolsRoot=[IO.Path]::GetFullPath($ToolsRoot)
$workDir=Join-Path $SharedBuildRoot 'work'
$buildDir=Join-Path $SharedBuildRoot 'cmake-build'
$appDir=Join-Path $SharedBuildRoot 'app\SYplayer'
$stageDir=Join-Path $SharedBuildRoot 'package-staging'
$mpvDir=Join-Path $ToolsRoot 'mpv-0.42.0'
$logPath=Join-Path $LogsRoot 'build-and-package.log'
$errorPath=Join-Path $LogsRoot 'BUILD-ERROR.txt'
$failedReportPath=Join-Path $LogsRoot 'BUILD-FAILED-REPORT.txt'
foreach($p in @($workDir,$buildDir,$appDir,$stageDir,$OutputRoot,$LogsRoot,$ToolsRoot)){
  New-Item -ItemType Directory -Path $p -Force|Out-Null
}
if(Test-Path -LiteralPath $stageDir){Remove-Item -LiteralPath $stageDir -Recurse -Force}
New-Item -ItemType Directory -Path $stageDir -Force|Out-Null
$transcriptStarted=$false
$stepName='initialization'
$buildStarted=Get-Date
$appVersion=''
$vulkanLoaderHash=''
$mpvArchiveHash=''
$mpvFfmpegDetails=''
$sourceZip=''
$portableZip=''
$reportStage=Join-Path $stageDir 'BUILD-REPORT.txt'
$hashStage=Join-Path $stageDir 'SHA256.txt'
function Stop-Build([string]$Message){throw [System.Exception]::new($Message)}
function Require-Path([string]$Path,[string]$Description){
  if(-not(Test-Path -LiteralPath $Path)){Stop-Build "$Description not found: $Path"}
}
function Get-Sha256([string]$Path){
  (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Get-VerifiedDownload([string]$Url,[string]$Path,[string]$ExpectedHash){
  if(Test-Path -LiteralPath $Path){
    $current=Get-Sha256 $Path
    if($current -eq $ExpectedHash){Write-Host "DOWNLOAD_CACHE=HIT $Path";return}
    Write-Host "DOWNLOAD_CACHE=INVALID $Path SHA256=$current"
    Remove-Item -LiteralPath $Path -Force
  }
  Invoke-WebRequest -Uri $Url -OutFile $Path
  $actual=Get-Sha256 $Path
  if($actual -ne $ExpectedHash){Stop-Build "SHA256 mismatch: $Path actual=$actual expected=$ExpectedHash"}
  Write-Host "DOWNLOAD_SHA256=PASS $Path $actual"
}
function Assert-ZipEntries([string]$ArchivePath,[string[]]$RequiredEntries){
  Require-Path $ArchivePath 'ZIP archive'
  if((Get-Item -LiteralPath $ArchivePath).Length -le 0){Stop-Build "ZIP archive is empty: $ArchivePath"}
  $archive=[System.IO.Compression.ZipFile]::OpenRead($ArchivePath)
  try{
    $entries=@($archive.Entries|ForEach-Object{$_.FullName.Replace('\','/')})
    foreach($required in $RequiredEntries){
      if($entries -notcontains $required){Stop-Build "Missing ZIP entry: $required in $ArchivePath"}
    }
    Write-Host "ZIP_ENTRIES_PASS=$ArchivePath COUNT=$($archive.Entries.Count)"
  }finally{$archive.Dispose()}
}
try{
  Start-Transcript -Path $logPath -Force|Out-Null
  $transcriptStarted=$true
  Write-Host '=== SYplayer shared workspace incremental build ==='
  Write-Host "RUN_ID=$RunId COMMIT=$CommitSha BRANCH=$BranchName"
  Write-Host "SOURCE_ROOT=$SourceRoot SHARED_BUILD_ROOT=$SharedBuildRoot"
  Write-Host "OUTPUT_ROOT=$OutputRoot LOGS_ROOT=$LogsRoot TOOLS_ROOT=$ToolsRoot"

  $stepName='source and version validation'
  Require-Path (Join-Path $SourceRoot 'CMakeLists.txt') 'CMakeLists.txt'
  $cmakeText=Get-Content (Join-Path $SourceRoot 'CMakeLists.txt') -Raw
  $vm=[regex]::Match($cmakeText,'project\(SYplayer\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)')
  if(-not $vm.Success){Stop-Build 'Unable to detect SYplayer version from CMakeLists.txt.'}
  $appVersion=$vm.Groups[1].Value
  $versionDigits=$appVersion -replace '\.',''
  $mainText=Get-Content (Join-Path $SourceRoot 'src\main.cpp') -Raw
  $expectedVersionLine='QCoreApplication::setApplicationVersion("' + $appVersion + '");'
  if($mainText -notmatch [regex]::Escape($expectedVersionLine)){
    Stop-Build "CMake version $appVersion differs from src\main.cpp."
  }
  $sourceZip=Join-Path $stageDir ('SYplayer_' + $appVersion + '_Qt_Source.zip')
  $portableZip=Join-Path $stageDir ('SYplayer_' + $appVersion + '_win-x64_Qt_portable.zip')
  Write-Host "APP_VERSION=$appVersion"
  foreach($relative in @(
    'src\main.cpp','src\mpvengine.cpp','src\mpvengine.h','src\webmdurationprobe.cpp','src\webmdurationprobe.h','src\mp4timelineprobe.cpp','src\mp4timelineprobe.h','src\playerwindow.cpp','src\playerwindow.h',
    'src\playlistwindow.cpp','src\playlistwindow.h','src\mp4playbacknormalizer.cpp','src\mp4playbacknormalizer.h',
    'tests\mp4_editlist_tkhd_rounding_test.cpp','SYplayer.rc','SYplayer_Launcher.cmd',
    'SYplayer_Remove_Memory_Diagnostics.cmd','SYplayer_ContextMenu.bat','SYplayer_ContextMenu.ps1',
    'third_party\mpv\include\mpv\client.h','third_party\mpv\include\mpv\render.h',
    'third_party\mpv\include\mpv\render_d3d11.h','third_party\mpv\include\mpv\render_gl.h',
    'third_party\mpv\include\mpv\stream_cb.h','third_party\mpv\LICENSE.LGPL','third_party\mpv\LICENSE.LGPLv3',
    'third_party\mpv\COPYRIGHT.mpv','third_party\mpv\MPV_VERSION.txt','third_party\mpv\README-LGPL.md',
    'third_party\mpv\tests\verify_libmpv_version.cpp'
  )){Require-Path (Join-Path $SourceRoot $relative) "Source file $relative"}

  $repoRoot=Split-Path -Parent (Split-Path -Parent $SourceRoot)
  $testsRoot=Join-Path $repoRoot 'tests'
  Require-Path $testsRoot 'tests directory'
  $testPattern='verify_v' + $versionDigits + '_*.py'
  $testFiles=@(Get-ChildItem -LiteralPath $testsRoot -Filter $testPattern -File)
  if($testFiles.Count -eq 0){Stop-Build "No source-contract tests found for this version: $testPattern"}

  $stepName='toolchain validation'
  $compiler=Get-Command cl.exe -ErrorAction SilentlyContinue
  $cmake=Get-Command cmake.exe -ErrorAction SilentlyContinue
  $python=Get-Command python.exe -ErrorAction SilentlyContinue
  if(-not $compiler){Stop-Build 'MSVC cl.exe not found; initialize Visual Studio 2022 x64.'}
  if(-not $cmake){Stop-Build 'CMake not found on PATH.'}
  if(-not $python){Stop-Build 'Python 3 not found on PATH.'}
  $qtRoot=$env:QT_ROOT_DIR
  if([string]::IsNullOrWhiteSpace($qtRoot)){
    $qmake=Get-Command qmake.exe -ErrorAction SilentlyContinue
    if($qmake){$qtRoot=Split-Path (Split-Path $qmake.Source -Parent) -Parent}
  }
  if([string]::IsNullOrWhiteSpace($qtRoot)){Stop-Build 'QT_ROOT_DIR not supplied and qmake.exe not found.'}
  $qtRoot=[IO.Path]::GetFullPath($qtRoot)
  Require-Path (Join-Path $qtRoot 'bin\qmake.exe') 'Qt qmake.exe'
  Require-Path (Join-Path $qtRoot 'bin\windeployqt.exe') 'Qt windeployqt.exe'
  Require-Path (Join-Path $qtRoot 'lib\cmake\Qt6\Qt6Config.cmake') 'Qt6 CMake package'
  Write-Host "MSVC=$($compiler.Source) CMAKE=$($cmake.Source) PYTHON=$($python.Source) QT=$qtRoot"
  & $cmake.Source --version
  if($LASTEXITCODE -ne 0){Stop-Build "CMake version check failed: $LASTEXITCODE"}
  & $python.Source --version
  if($LASTEXITCODE -ne 0){Stop-Build "Python version check failed: $LASTEXITCODE"}
  $stepName='source-contract tests'
  foreach($test in $testFiles){
    Write-Host "RUN_TEST=$($test.Name)"
    & $python.Source $test.FullName $SourceRoot
    if($LASTEXITCODE -ne 0){Stop-Build "Source-contract test failed: $($test.Name)"}
  }
  Write-Host "SYPLAYER_V$($versionDigits)_SOURCE_CONTRACTS=PASS"

  $stepName='persistent CMake configure and incremental build'
  $env:PATH=(Join-Path $qtRoot 'bin') + ';' + $env:PATH
  $cachePath=Join-Path $buildDir 'CMakeCache.txt'
  if(Test-Path -LiteralPath $cachePath){
    $cacheText=Get-Content $cachePath -Raw
    $normalizedSourceRoot=$SourceRoot.Replace('\','/')
    $cacheSourceLine='CMAKE_HOME_DIRECTORY:INTERNAL=' + $normalizedSourceRoot
    if($cacheText -notmatch [regex]::Escape($cacheSourceLine)){
      Write-Host 'CMAKE_CACHE_SOURCE_MISMATCH=RESET'
      Remove-Item -LiteralPath $buildDir -Recurse -Force
      New-Item -ItemType Directory -Path $buildDir -Force|Out-Null
    }
  }
  & $cmake.Source -S $SourceRoot -B $buildDir -A x64 "-DCMAKE_PREFIX_PATH=$qtRoot"
  if($LASTEXITCODE -ne 0){Stop-Build "CMake configure failed: $LASTEXITCODE"}
  & $cmake.Source --build $buildDir --config Release --parallel
  if($LASTEXITCODE -ne 0){Stop-Build "MSVC build failed: $LASTEXITCODE"}
  $exe=Join-Path $buildDir 'Release\SYplayer.exe'
  Require-Path $exe 'Compiled SYplayer.exe'
  $exeHash=Get-Sha256 $exe

  $stepName='MP4 edit-list/tkhd one-tick runtime regression'
  $ctest=Join-Path (Split-Path $cmake.Source -Parent) 'ctest.exe'
  Require-Path $ctest 'CTest executable'
  & $ctest --test-dir $buildDir -C Release --output-on-failure
  if($LASTEXITCODE -ne 0){Stop-Build "MP4 edit-list/tkhd runtime regression failed: $LASTEXITCODE"}
  Write-Host 'SYPLAYER_MP4_EDITLIST_TKHD_ONE_TICK_REGRESSION=PASS'

  $stepName='libmpv 0.42.0 archive validation and 7-Zip setup'
  if([string]::IsNullOrWhiteSpace($MpvArchivePath)){
    $mpvAsset='mpv-dev-lgpl-x86_64-20261210-git-afd386480c.7z'
    $mpvUrl='https://github.com/zhongfly/mpv-winbuild/releases/download/2026-12-10-afd386480c/' + $mpvAsset
    $mpvArchive=Join-Path $ToolsRoot $mpvAsset
    Get-VerifiedDownload $mpvUrl $mpvArchive 'cbc707c66e3d8f16abca355a2c36b4fcc8feb0f7a7fbe9c75e11419e5dfa9f75'
    $mpvArchiveHash=Get-Sha256 $mpvArchive
    $mpvFfmpegDetails='FFmpeg: original pinned upstream archive; no SYplayer MOV seek patch.'
  }else{
    Require-Path $MpvArchivePath 'Patched libmpv archive'
    if([string]::IsNullOrWhiteSpace($MpvArchiveSha256)){
      Stop-Build 'MpvArchiveSha256 is required when MpvArchivePath is supplied.'
    }
    $mpvAsset=Split-Path -Leaf $MpvArchivePath
    $mpvArchive=Join-Path $ToolsRoot $mpvAsset
    Copy-Item -LiteralPath $MpvArchivePath -Destination $mpvArchive -Force
    $mpvArchiveHash=Get-Sha256 $mpvArchive
    $expectedMpvArchiveHash=$MpvArchiveSha256.Trim().ToLowerInvariant()
    if($mpvArchiveHash -ne $expectedMpvArchiveHash){
      Stop-Build "Patched libmpv archive SHA-256 mismatch: actual=$mpvArchiveHash expected=$expectedMpvArchiveHash"
    }
    $mpvFfmpegDetails='FFmpeg source commit 3166f4523bb7c31e18fdcc498d41fc5c284a21ab; reset-aware segmented MOV sample-index lookup enabled only for non-monotonic indexes.'
    Write-Host "PATCHED_LIBMPV_ARCHIVE=$mpvAsset"
    Write-Host "PATCHED_LIBMPV_ARCHIVE_SHA256=$mpvArchiveHash"
  }

  # The standard windows-2022 runner image already includes 7-Zip 26.06.
  # Prefer PATH, then the documented Program Files installation location.
  $sevenZipCommand=Get-Command 7z.exe -ErrorAction SilentlyContinue
  $sevenZip=$null
  if($sevenZipCommand){$sevenZip=$sevenZipCommand.Source}
  if([string]::IsNullOrWhiteSpace($sevenZip)){
    $sevenZipCandidate=Join-Path $env:ProgramFiles '7-Zip\7z.exe'
    if(Test-Path -LiteralPath $sevenZipCandidate){$sevenZip=$sevenZipCandidate}
  }
  if([string]::IsNullOrWhiteSpace($sevenZip)){Stop-Build '7-Zip 26.06 was not found on the windows-2022 runner.'}
  Write-Host "SEVENZIP_EXECUTABLE=$sevenZip"
  $mpvDll=$null
  if(Test-Path -LiteralPath $mpvDir){
    $mpvDll=Get-ChildItem -LiteralPath $mpvDir -Filter 'libmpv-2.dll' -File -Recurse|Select-Object -First 1
  }
  if(-not $mpvDll){
    if(Test-Path -LiteralPath $mpvDir){Remove-Item -LiteralPath $mpvDir -Recurse -Force}
    New-Item -ItemType Directory -Path $mpvDir -Force|Out-Null
    & $sevenZip x $mpvArchive "-o$mpvDir" -y
    if($LASTEXITCODE -ne 0){Stop-Build "libmpv extraction failed: $LASTEXITCODE"}
    $mpvDll=Get-ChildItem -LiteralPath $mpvDir -Filter 'libmpv-2.dll' -File -Recurse|Select-Object -First 1
  }
  if(-not $mpvDll){Stop-Build 'Persistent libmpv-2.dll was not found.'}

  $stepName='Vulkan loader runtime dependency provisioning'
  # The pinned LGPL libmpv build imports vulkan-1.dll. The GitHub-hosted
  # Windows image does not guarantee an installed GPU-driver Vulkan loader,
  # so stage the official Khronos/LunarG runtime loader beside libmpv.
  $vulkanVersion='1.4.363.0'
  $vulkanAsset="VulkanRT-X64-$vulkanVersion-Components.zip"
  $vulkanUrl=("https://sdk.lunarg.com/sdk/download/{0}/windows/{1}?Human=true" -f $vulkanVersion,$vulkanAsset)
  $vulkanArchive=Join-Path $ToolsRoot $vulkanAsset
  Get-VerifiedDownload $vulkanUrl $vulkanArchive 'a25a927aa8b9f0371048f1861cf88ac3b9bc9b1fb332c42d897c8ab32695769a'
  $vulkanExtractRoot=Join-Path $ToolsRoot "vulkan-runtime-$vulkanVersion"
  $vulkanLoader=$null
  if(Test-Path -LiteralPath $vulkanExtractRoot){
    $vulkanLoader=Get-ChildItem -LiteralPath $vulkanExtractRoot -Filter 'vulkan-1.dll' -File -Recurse | Select-Object -First 1
  }
  if(-not $vulkanLoader){
    if(Test-Path -LiteralPath $vulkanExtractRoot){Remove-Item -LiteralPath $vulkanExtractRoot -Recurse -Force}
    New-Item -ItemType Directory -Path $vulkanExtractRoot -Force|Out-Null
    & $sevenZip x $vulkanArchive "-o$vulkanExtractRoot" -y
    if($LASTEXITCODE -ne 0){Stop-Build "Vulkan runtime extraction failed: $LASTEXITCODE"}
    $vulkanLoader=Get-ChildItem -LiteralPath $vulkanExtractRoot -Filter 'vulkan-1.dll' -File -Recurse | Select-Object -First 1
  }
  if(-not $vulkanLoader){
    $runtimeInventory=@(Get-ChildItem -LiteralPath $vulkanExtractRoot -File -Recurse | ForEach-Object{$_.FullName})
    Write-Host "VULKAN_RUNTIME_INVENTORY=$($runtimeInventory -join ';')"
    Stop-Build 'Official Vulkan runtime package did not contain vulkan-1.dll.'
  }
  $vulkanLoaderHash=Get-Sha256 $vulkanLoader.FullName
  $vulkanLoaderTarget=Join-Path $mpvDll.DirectoryName 'vulkan-1.dll'
  Copy-Item -LiteralPath $vulkanLoader.FullName -Destination $vulkanLoaderTarget -Force
  $vulkanLicensePath=Join-Path $mpvDir 'Vulkan-Loader-LICENSE.txt'
  $vulkanLicenseUrl='https://raw.githubusercontent.com/KhronosGroup/Vulkan-Loader/v1.4.363/LICENSE.txt'
  Invoke-WebRequest -Uri $vulkanLicenseUrl -OutFile $vulkanLicensePath
  Require-Path $vulkanLicensePath 'Khronos Vulkan Loader Apache license'
  Write-Host "VULKAN_LOADER_VERSION=$vulkanVersion"
  Write-Host "VULKAN_LOADER_SOURCE=$($vulkanLoader.FullName)"
  Write-Host "VULKAN_LOADER_TARGET=$vulkanLoaderTarget"
  Write-Host "VULKAN_LOADER_SHA256=$vulkanLoaderHash"

  # The upstream archive keeps runtime dependencies in multiple subdirectories.
  # LOAD_WITH_ALTERED_SEARCH_PATH finds libmpv beside its full path, while PATH
  # makes sibling dependency directories visible to the Windows loader.
  $mpvDllDirectories=@(Get-ChildItem -LiteralPath $mpvDir -Filter '*.dll' -File -Recurse | ForEach-Object { $_.DirectoryName } | Sort-Object -Unique)
  if($mpvDllDirectories.Count -eq 0){Stop-Build 'No runtime DLLs were found in the extracted libmpv package.'}
  $env:PATH=(@($mpvDll.DirectoryName) + $mpvDllDirectories + @($env:PATH) | Select-Object -Unique) -join ';'
  Write-Host "MPV_RUNTIME_DLL_DIRECTORIES=$($mpvDllDirectories -join ';')"
  Write-Host "MPV_RUNTIME_DLL_FILES=$((Get-ChildItem -LiteralPath $mpvDir -Filter '*.dll' -File -Recurse | ForEach-Object { $_.Name }) -join ';')"
  $dumpbin=Get-Command dumpbin.exe -ErrorAction SilentlyContinue
  if($dumpbin){
    Write-Host '=== LIBMPV STATIC DEPENDENCY TABLE ==='
    & $dumpbin.Source /nologo /dependents $mpvDll.FullName
    if($LASTEXITCODE -ne 0){Stop-Build "dumpbin dependency inspection failed: $LASTEXITCODE"}
  }else{Write-Host 'DUMPBIN_NOT_AVAILABLE=1'}

  $stepName='native libmpv runtime version probe'
  $probeSource=Join-Path $SourceRoot 'third_party\mpv\tests\verify_libmpv_version.cpp'
  $probeExe=Join-Path $workDir 'verify-libmpv-version.exe'
  $probeObj=Join-Path $workDir 'verify-libmpv-version.obj'
  Require-Path $probeSource 'libmpv version probe source'
  if(Test-Path -LiteralPath $probeObj){Remove-Item -LiteralPath $probeObj -Force}
  $includePath=Join-Path $SourceRoot 'third_party\mpv\include'
  & $compiler.Source /nologo /std:c++20 /EHsc /utf-8 "/I$includePath" "/Fo$probeObj" $probeSource "/Fe:$probeExe"
  if($LASTEXITCODE -ne 0){Stop-Build "libmpv version probe compile failed: $LASTEXITCODE"}
  $probeOutput=@(& $probeExe $mpvDll.FullName 2>&1)
  $probeExit=$LASTEXITCODE
  $probeOutput|ForEach-Object{Write-Host "$_"}
  if($probeExit -ne 0){Stop-Build "libmpv runtime probe failed: $probeExit"}
  $versionLine=$probeOutput|Where-Object{"$_" -like 'MPV_RUNTIME_VERSION=*'}|Select-Object -First 1
  if(-not $versionLine){Stop-Build 'libmpv probe did not report runtime version.'}
  $mpvRuntimeVersion="$versionLine".Substring('MPV_RUNTIME_VERSION='.Length)
  if($mpvRuntimeVersion -notmatch '^mpv v?0\.42\.0'){Stop-Build "Unexpected libmpv version: $mpvRuntimeVersion"}
  $mpvDllHash=Get-Sha256 $mpvDll.FullName

  $stepName='portable application assembly'
  if(Test-Path -LiteralPath $appDir){Remove-Item -LiteralPath $appDir -Recurse -Force}
  New-Item -ItemType Directory -Path $appDir -Force|Out-Null
  Copy-Item -LiteralPath $exe -Destination $appDir -Force
  $windeployqt=Join-Path $qtRoot 'bin\windeployqt.exe'
  & $windeployqt --release --compiler-runtime --no-translations --dir $appDir (Join-Path $appDir 'SYplayer.exe')
  if($LASTEXITCODE -ne 0){Stop-Build "windeployqt failed: $LASTEXITCODE"}
  foreach($file in @('SYplayer_Launcher.cmd','SYplayer_Remove_Memory_Diagnostics.cmd','SYplayer_ContextMenu.bat','SYplayer_ContextMenu.ps1')){
    Copy-Item -LiteralPath (Join-Path $SourceRoot $file) -Destination $appDir -Force
  }
  foreach($doc in @('README.md','README_KO.md','THIRD-PARTY-LICENSES.md','BUILD_STATUS.md')){
    $p=Join-Path $SourceRoot $doc
    if(Test-Path -LiteralPath $p){Copy-Item -LiteralPath $p -Destination $appDir -Force}
  }
  $mpvOut=Join-Path $appDir 'mpv'
  New-Item -ItemType Directory -Path $mpvOut -Force|Out-Null
  Get-ChildItem -LiteralPath $mpvDir -Filter '*.dll' -File -Recurse|ForEach-Object{
    $target=Join-Path $mpvOut $_.Name
    if(-not(Test-Path -LiteralPath $target)){
      Copy-Item -LiteralPath $_.FullName -Destination $target -Force
    }
  }
  foreach($dependency in @('SYplayer.exe','SYplayer_Launcher.cmd','Qt6Widgets.dll','qwindows.dll')){
    if(-not(Get-ChildItem -LiteralPath $appDir -Filter $dependency -File -Recurse|Select-Object -First 1)){
      Stop-Build "Portable dependency missing: $dependency"
    }
  }
  Require-Path (Join-Path $mpvOut 'libmpv-2.dll') 'Portable libmpv-2.dll'
  $licenseDir=Join-Path $mpvOut 'licenses'
  New-Item -ItemType Directory -Path $licenseDir -Force|Out-Null
  foreach($license in @('LICENSE.LGPL','LICENSE.LGPLv3','COPYRIGHT.mpv')){
    Copy-Item -LiteralPath (Join-Path $SourceRoot "third_party\mpv\$license") -Destination $licenseDir -Force
  }
  Copy-Item -LiteralPath $vulkanLicensePath -Destination (Join-Path $licenseDir 'Vulkan-Loader-LICENSE.txt') -Force
  Copy-Item -LiteralPath (Join-Path $SourceRoot 'third_party\mpv\README-LGPL.md') -Destination $mpvOut -Force
  $archiveLicenseFiles=Get-ChildItem -LiteralPath $mpvDir -File -Recurse|Where-Object{$_.Name -match '^(COPYING|LICENSE|COPYRIGHT|NOTICE)(\.|$)'}
  foreach($licenseFile in $archiveLicenseFiles){
    $licenseTarget=Join-Path $licenseDir $licenseFile.Name
    if(-not(Test-Path -LiteralPath $licenseTarget)){
      Copy-Item -LiteralPath $licenseFile.FullName -Destination $licenseTarget -Force
    }
  }
  @(
    'Upstream: mpv v0.42.0 (signed tag, commit b0841e8c4d156b8403dc1876c4cbd9011eb583f3)',
    'Windows x64 build: zhongfly/mpv-winbuild 2026-12-10-afd386480c',
    'mpv-winbuild release: 2026-12-10-afd386480c',
    'mpv source commit: afd386480c27e8556e9fdef503a9ca82ab754d4f',
    $mpvFfmpegDetails,
    "Runtime property: $mpvRuntimeVersion",
    "libmpv-2.dll SHA-256: $mpvDllHash",
    "Input archive SHA-256: $mpvArchiveHash",
    'License variant: mpv LGPLv2.1+ with statically linked FFmpeg LGPLv3 as documented by the upstream Windows build project.',
    'The upstream build maintainer cautions that LGPL-incompatible package exclusion is not a legal guarantee; see README-LGPL.md and upstream notices.'
  )|Set-Content -LiteralPath (Join-Path $mpvOut 'MPV_VERSION.txt') -Encoding utf8

  $stepName='source and portable ZIP generation'
  Add-Type -AssemblyName System.IO.Compression.FileSystem
  [System.IO.Compression.ZipFile]::CreateFromDirectory($SourceRoot,$sourceZip,[System.IO.Compression.CompressionLevel]::Optimal,$false)
  $sourceHash=Get-Sha256 $sourceZip
  @(
    "SYplayer $appVersion - Windows x64 Qt portable",
    'Compiler: MSVC 2022 x64',
    'Qt: 6.8.3 MSVC 2022 x64',
    "Media runtime: $mpvRuntimeVersion",
    "Run ID: $RunId",
    "Commit: $CommitSha",
    "Branch: $BranchName",
    "Executable SHA-256: $exeHash",
    'Version-matched source-contract tests: PASS',
    'MP4 edit-list/tkhd one-tick runtime regression: PASS',
    'Incremental CMake build: PASS',
    'Qt deployment: PASS',
    "libmpv DLL SHA-256: $mpvDllHash",
    "Vulkan loader: $vulkanVersion (SHA-256 $vulkanLoaderHash)",
    'Portable dependencies: PASS',
    'Interactive playback: pending desktop verification'
  )|Set-Content (Join-Path $appDir 'BUILD-INFO.txt') -Encoding utf8
  [System.IO.Compression.ZipFile]::CreateFromDirectory($appDir,$portableZip,[System.IO.Compression.CompressionLevel]::Optimal,$false)
  $portableHash=Get-Sha256 $portableZip

  $stepName='ZIP integrity validation'
  Assert-ZipEntries $sourceZip @(
    'CMakeLists.txt','src/mp4timelineprobe.cpp','src/mp4timelineprobe.h','SYplayer_Remove_Memory_Diagnostics.cmd',
    'third_party/mpv/include/mpv/client.h','third_party/mpv/include/mpv/render.h',
    'third_party/mpv/LICENSE.LGPL','third_party/mpv/LICENSE.LGPLv3',
    'third_party/mpv/MPV_VERSION.txt','third_party/mpv/tests/verify_libmpv_version.cpp'
  )
  Assert-ZipEntries $portableZip @(
    'SYplayer.exe','SYplayer_Launcher.cmd','SYplayer_Remove_Memory_Diagnostics.cmd',
    'SYplayer_ContextMenu.bat','SYplayer_ContextMenu.ps1',
    'Qt6Widgets.dll','platforms/qwindows.dll','mpv/libmpv-2.dll',
    'mpv/MPV_VERSION.txt','mpv/README-LGPL.md','mpv/licenses/LICENSE.LGPL','mpv/licenses/LICENSE.LGPLv3',
    'mpv/licenses/COPYRIGHT.mpv','mpv/vulkan-1.dll','mpv/licenses/Vulkan-Loader-LICENSE.txt','BUILD-INFO.txt'
  )

  $stepName='report, checksum, and latest-output promotion'
  $ended=Get-Date
  @(
    "SYplayer $appVersion SHARED WORKSPACE BUILD REPORT",
    'Result: SUCCESS',
    "Started: $($buildStarted.ToString('o'))",
    "Finished: $($ended.ToString('o'))",
    "Elapsed seconds: $([math]::Round(($ended-$buildStarted).TotalSeconds,1))",
    "Run ID: $RunId",
    "Commit: $CommitSha",
    "Branch: $BranchName",
    "Computer: $env:COMPUTERNAME",
    "Runner: $env:RUNNER_NAME",
    "Source root: $SourceRoot",
    "Shared build root: $SharedBuildRoot",
    "CMake directory: $buildDir",
    "Tools root: $ToolsRoot",
    "Qt root: $qtRoot",
    "Executable SHA-256: $exeHash",
    "Source ZIP SHA-256: $sourceHash",
    "Portable ZIP SHA-256: $portableHash",
    "libmpv runtime: $mpvRuntimeVersion",
    "libmpv archive SHA-256: $mpvArchiveHash",
    "libmpv DLL SHA-256: $mpvDllHash",
    "FFmpeg seek handling: $mpvFfmpegDetails",
    "Vulkan loader: $vulkanVersion (SHA-256 $vulkanLoaderHash)",
    'Source tests: PASS',
    'MP4 edit-list/tkhd one-tick runtime regression: PASS',
    'C++ compilation: PASS',
    'ZIP integrity: PASS',
    'Interactive desktop playback: NOT VERIFIED'
  )|Set-Content $reportStage -Encoding utf8
  @(
    "SYplayer.exe  $exeHash",
    "$(Split-Path -Leaf $sourceZip)  $sourceHash",
    "$(Split-Path -Leaf $portableZip)  $portableHash",
    "libmpv archive $(Split-Path -Leaf $mpvArchive)  $mpvArchiveHash",
    "libmpv-2.dll  $mpvDllHash",
    "vulkan-1.dll  $vulkanLoaderHash"
  )|Set-Content $hashStage -Encoding utf8

  # Promote only after all build and archive checks pass. Previous successful ZIPs survive failures.
  Get-ChildItem -LiteralPath $OutputRoot -File -ErrorAction SilentlyContinue|
    Where-Object{$_.Name -match '^SYplayer_.*_(Qt_Source|win-x64_Qt_portable)\.zip$'}|
    Remove-Item -Force
  Move-Item -LiteralPath $sourceZip -Destination $OutputRoot -Force
  Move-Item -LiteralPath $portableZip -Destination $OutputRoot -Force
  Move-Item -LiteralPath $reportStage -Destination (Join-Path $OutputRoot 'BUILD-REPORT.txt') -Force
  Move-Item -LiteralPath $hashStage -Destination (Join-Path $OutputRoot 'SHA256.txt') -Force
  if(Test-Path -LiteralPath (Join-Path $OutputRoot 'BUILD-ERROR.txt')){
    Remove-Item -LiteralPath (Join-Path $OutputRoot 'BUILD-ERROR.txt') -Force
  }
  if(Test-Path -LiteralPath $errorPath){Remove-Item -LiteralPath $errorPath -Force}
  if(Test-Path -LiteralPath $failedReportPath){Remove-Item -LiteralPath $failedReportPath -Force}
  Write-Host 'SYPLAYER_SHARED_BUILD=SUCCESS'
  Write-Host "LOCAL_PORTABLE_ZIP=$(Join-Path $OutputRoot (Split-Path -Leaf $portableZip))"
  Write-Host "LOCAL_SOURCE_ZIP=$(Join-Path $OutputRoot (Split-Path -Leaf $sourceZip))"
  Write-Host "LOCAL_BUILD_REPORT=$(Join-Path $OutputRoot 'BUILD-REPORT.txt')"
  Write-Host "LOCAL_CHECKSUM_FILE=$(Join-Path $OutputRoot 'SHA256.txt')"
  Write-Host "LOCAL_BUILD_LOG=$logPath"
}
catch{
  $failure=$_
  $failedAt=Get-Date
  try{
    @(
      "SYplayer $appVersion SHARED WORKSPACE BUILD FAILURE",
      "Failed step: $stepName",
      "Time: $($failedAt.ToString('o'))",
      "Run ID: $RunId",
      "Commit: $CommitSha",
      "Branch: $BranchName",
      "Shared build root: $SharedBuildRoot",
      "Previous successful output preserved: $OutputRoot",
      "Exception: $($failure.Exception.ToString())",
      "Script stack: $($failure.ScriptStackTrace)"
    )|Set-Content $errorPath -Encoding utf8
    @(
      'Result: FAILED',
      "Failed step: $stepName",
      "Time: $($failedAt.ToString('o'))",
      "Run ID: $RunId",
      "Commit: $CommitSha",
      "Exception: $($failure.Exception.Message)",
      "Full build log: $logPath"
    )|Set-Content $failedReportPath -Encoding utf8
  }catch{Write-Host "ERROR_REPORT_WRITE_FAILED=$($_.Exception.Message)" -ForegroundColor Red}
  Write-Host "SYPLAYER_SHARED_BUILD=FAILED STEP=$stepName" -ForegroundColor Red
  Write-Host $failure.Exception.ToString() -ForegroundColor Red
  throw
}
finally{if($transcriptStarted){Stop-Transcript|Out-Null}}
