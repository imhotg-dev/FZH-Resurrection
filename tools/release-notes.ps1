# Release notes and latest.json for tools\release.ps1, apart so that they can be tried without a
# build: . tools\release-notes.ps1; Get-ReleaseNotes -NotesFile notes.txt

function Get-ReleaseNotes([string]$Notes, [string]$NotesFile) {
    if ([bool]$Notes -eq [bool]$NotesFile) { throw 'Give the release notes with either -Notes or -NotesFile' }
    if ($NotesFile) { $Notes = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $NotesFile).ProviderPath) }
    $Notes = ($Notes -replace "`r`n?", "`n").Trim()
    if (-not $Notes) { throw 'The release notes are empty' }
    $Notes
}

function New-LatestJson([string]$Version, [string]$Notes, [string]$Signature, [string]$Url) {
    [ordered]@{
        version   = $Version
        notes     = $Notes
        pub_date  = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        platforms = [ordered]@{ 'windows-x86_64' = [ordered]@{ signature = $Signature; url = $Url } }
    } | ConvertTo-Json -Depth 5
}
