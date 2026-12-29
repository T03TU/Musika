# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

param(
    [Parameter(Mandatory = $true)]
    [string]$Path,
    [switch]$RequireSignature,
    [string]$ExpectedSigner = 'SignPath Foundation'
)

if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
    Write-Error "Missing installer binary: $Path"
    exit 1
}

if ($RequireSignature) {
    $signature = Get-AuthenticodeSignature -LiteralPath $Path
    if ($signature.Status -ne 'Valid') {
        Write-Error "Invalid Authenticode signature on '$Path': $($signature.Status) ($($signature.StatusMessage))"
        exit 1
    }

    $subject = if ($signature.SignerCertificate) { $signature.SignerCertificate.Subject } else { '' }
    if ($ExpectedSigner -and ($subject -notlike "*$ExpectedSigner*")) {
        Write-Error "Unexpected Authenticode signer on '$Path': '$subject' (expected '*$ExpectedSigner*')"
        exit 1
    }

    Write-Host "Verified Authenticode signature on '$Path' ($subject)"
} else {
    Write-Host "Verified file exists: '$Path' (signature check skipped)"
}
