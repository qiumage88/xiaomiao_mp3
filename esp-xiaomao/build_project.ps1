$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

. "$PSScriptRoot\setup_idf_env.ps1"

$Port = if ($args.Count -gt 0) { $args[0] } else { "COM10" }

Write-Host "Building project..."
idf.py build 2>&1 | Tee-Object -FilePath build_output.txt
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Flashing to $Port..."
idf.py -p $Port flash 2>&1 | Tee-Object -FilePath flash_output.txt -Append
exit $LASTEXITCODE
