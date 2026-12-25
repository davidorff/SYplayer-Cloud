param(
    [ValidateSet('Install', 'Remove', 'Menu')]
    [string]$Action = 'Install'
)

$ErrorActionPreference = 'Stop'

# This file is deliberately version-independent. Keep it beside SYplayer.exe.
# Registry verb names remain stable across application updates.
$ExePath = Join-Path $PSScriptRoot 'SYplayer.exe'
$Extensions = @(
    '.3g2', '.3gp', '.aac', '.aiff', '.alac', '.ape', '.avi', '.flac',
    '.flv', '.m2ts', '.m4a', '.m4v', '.mkv', '.mov', '.mp3', '.mp4',
    '.mpeg', '.mpg', '.mts', '.mxf', '.ogg', '.ogm', '.ogv', '.opus',
    '.ts', '.vob', '.wav', '.webm', '.wma', '.wmv'
)
$LegacySettingsKey = 'HKCU:\Software\Classes\SYplayer.ContextMenu'
$ShellRoot = 'HKCU:\Software\Classes\SystemFileAssociations'

# Construct Korean labels from Unicode code points. This script stays ASCII-only.
$PlayLabel = 'SYplayer' + [char]0xC5D0 + [char]0xC11C + ' ' +
    [char]0xC7AC + [char]0xC0DD + [char]0xD558 + [char]0xAE30
$AddLabel = 'SYplayer' + [char]0xC758 + ' ' +
    [char]0xC7AC + [char]0xC0DD + [char]0xBAA9 + [char]0xB85D +
    [char]0xC5D0 + ' ' + [char]0xCD94 + [char]0xAC00 +
    [char]0xD558 + [char]0xAE30

function Remove-SYplayerMenu {
    foreach ($Ext in $Extensions) {
        $Base = Join-Path (Join-Path $ShellRoot $Ext) 'shell'
        Remove-Item -LiteralPath (Join-Path $Base 'SYplayer.Play') -Recurse -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath (Join-Path $Base 'SYplayer.AddToPlaylist') -Recurse -Force -ErrorAction SilentlyContinue
    }
    Remove-Item -LiteralPath $LegacySettingsKey -Recurse -Force -ErrorAction SilentlyContinue
}

function Set-SYplayerVerb {
    param(
        [Parameter(Mandatory = $true)][string]$Extension,
        [Parameter(Mandatory = $true)][string]$VerbName,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$CommandLine,
        [Parameter(Mandatory = $true)][string]$IconPath
    )

    $Base = Join-Path (Join-Path (Join-Path $ShellRoot $Extension) 'shell') $VerbName
    $CommandKey = Join-Path $Base 'command'
    New-Item -Path $Base -Force | Out-Null
    Set-Item -Path $Base -Value $Label
    New-ItemProperty -Path $Base -Name 'Icon' -PropertyType String -Value ('"' + $IconPath + '",0') -Force | Out-Null
    New-ItemProperty -Path $Base -Name 'MultiSelectModel' -PropertyType String -Value 'Player' -Force | Out-Null
    New-Item -Path $CommandKey -Force | Out-Null
    Set-Item -Path $CommandKey -Value $CommandLine
}

function Refresh-ExplorerAssociations {
    if (-not ('SYplayerShellNotify' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class SYplayerShellNotify {
    [DllImport("shell32.dll")]
    public static extern void SHChangeNotify(uint wEventId, uint uFlags, IntPtr dwItem1, IntPtr dwItem2);
}
'@
    }
    [SYplayerShellNotify]::SHChangeNotify(0x08000000, 0x0000, [IntPtr]::Zero, [IntPtr]::Zero)
}

if ($Action -eq 'Menu') {
    $MenuTitle = 'SYplayer ' + [char]0xC6B0 + [char]0xD074 + [char]0xB9AD + ' ' +
        [char]0xBA54 + [char]0xB274 + ' ' + [char]0xC124 + [char]0xC815
    $InstallText = '1. ' + [char]0xB9C8 + [char]0xC6B0 + [char]0xC2A4 + ' ' +
        [char]0xC6B0 + [char]0xD074 + [char]0xB9AD + [char]0xC5D0 + ' ' +
        [char]0xB4F1 + [char]0xB85D
    $RemoveText = '2. ' + [char]0xB9C8 + [char]0xC6B0 + [char]0xC2A4 + ' ' +
        [char]0xC6B0 + [char]0xD074 + [char]0xB9AD + [char]0xC5D0 + [char]0xC11C + ' ' +
        [char]0xC0AD + [char]0xC81C
    $ExitText = '0. ' + [char]0xC885 + [char]0xB8CC
    $PromptText = [char]0xC791 + [char]0xC5C5 + [char]0xC744 + ' ' +
        [char]0xC120 + [char]0xD0DD + [char]0xD558 + [char]0xC138 + [char]0xC694
    $InvalidText = [char]0xC798 + [char]0xBABB + [char]0xB41C + ' ' +
        [char]0xC120 + [char]0xD0DD + [char]0xC785 + [char]0xB2C8 + [char]0xB2E4 + '.'

    while ($true) {
        Write-Host ''
        Write-Host '=========================================='
        Write-Host $MenuTitle
        Write-Host '=========================================='
        Write-Host ''
        Write-Host ('  ' + $InstallText)
        Write-Host ('  ' + $RemoveText)
        Write-Host ('  ' + $ExitText)
        Write-Host ''
        $Choice = Read-Host $PromptText
        if ($Choice -eq '1') {
            $Action = 'Install'
            break
        }
        if ($Choice -eq '2') {
            $Action = 'Remove'
            break
        }
        if ($Choice -eq '0') {
            exit 0
        }
        Write-Host $InvalidText -ForegroundColor Yellow
    }
}

if ($Action -eq 'Remove') {
    Remove-SYplayerMenu
    Refresh-ExplorerAssociations
    Write-Host 'SYplayer context menus removed for the current Windows user.'
    exit 0
}

if (-not (Test-Path -LiteralPath $ExePath -PathType Leaf)) {
    throw "SYplayer.exe must be in the same folder as this script: $ExePath"
}

$PlayCommand = '"' + $ExePath + '" --explorer-play "%1"'
# The Shell substitutes %1 with one selected file per legacy verb activation.
# Explorer playback activations are coalesced by the dedicated IPC broker.
# Keep the legacy LSR IPC mode; the existing single-file request is forwarded to the running player.
$AddCommand = '"' + $ExePath + '" --lsr-add "%1"'

foreach ($Ext in $Extensions) {
    Set-SYplayerVerb -Extension $Ext -VerbName 'SYplayer.Play' -Label $PlayLabel -CommandLine $PlayCommand -IconPath $ExePath
    Set-SYplayerVerb -Extension $Ext -VerbName 'SYplayer.AddToPlaylist' -Label $AddLabel -CommandLine $AddCommand -IconPath $ExePath
}

Remove-Item -LiteralPath $LegacySettingsKey -Recurse -Force -ErrorAction SilentlyContinue
Refresh-ExplorerAssociations
Write-Host 'SYplayer context menus registered for the current Windows user.'
Write-Host ('Executable: ' + $ExePath)
Write-Host 'Menu keys are stable across player version updates.'
