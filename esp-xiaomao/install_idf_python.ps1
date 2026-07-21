$ErrorActionPreference = "Continue"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$wheelDir = "D:\Users\Administrator\.espressif\wheel_cache"
New-Item -ItemType Directory -Force -Path $wheelDir | Out-Null
$pip = "D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts\pip.exe"
$env:PIP_CONFIG_FILE = "nul"

$pkgs = @(
    "packaging", "pyserial", "cryptography", "pyparsing", "pyelftools", "pyyaml", "esptool",
    "esp-idf-kconfig", "esp-idf-monitor", "esp-idf-size", "esp-idf-panic-decoder", "pyclang", "construct",
    "freertos_gdb", "idf-component-manager", "esp-coredump", "certifi", "charset-normalizer",
    "requests", "urllib3", "idna", "cffi", "pycparser", "tree-sitter", "tree-sitter-c",
    "ruamel.yaml", "ruamel.yaml.clib", "jsonschema", "jsonschema-specifications", "referencing",
    "attrs", "rpds-py", "typing-extensions", "six", "future", "bitstring", "bitarray",
    "reedsolo", "ecdsa", "intelhex", "kconfiglib", "pygdbmi", "windows-curses", "colorama", "click", "setuptools"
)

$downloaded = @()
foreach ($pkg in ($pkgs | Select-Object -Unique)) {
    try {
        $html = (Invoke-WebRequest -Uri "https://dl.espressif.com/pypi/$pkg/" -UseBasicParsing -TimeoutSec 20).Content
        $pattern = 'href="/pypi/' + [regex]::Escape($pkg) + '/([^"]+\.whl)"'
        $wheelMatches = [regex]::Matches($html, $pattern)
        $candidates = @()
        foreach ($m in $wheelMatches) {
            $candidates += $m.Groups[1].Value
        }
        $pick = ($candidates | Where-Object { $_ -match 'cp38.*win' } | Select-Object -Last 1)
        if (-not $pick) {
            $pick = ($candidates | Where-Object { $_ -match 'py3-none-any|py2.py3-none-any' } | Select-Object -Last 1)
        }
        if (-not $pick) {
            $pick = ($candidates | Select-Object -Last 1)
        }
        if ($pick) {
            $url = "https://dl.espressif.com/pypi/$pkg/$pick"
            $out = Join-Path $wheelDir $pick
            if (-not (Test-Path $out)) {
                Invoke-WebRequest -Uri $url -OutFile $out -UseBasicParsing -TimeoutSec 120
            }
            $downloaded += $out
            Write-Host "OK $pkg -> $pick"
        } else {
            Write-Host "SKIP $pkg"
        }
    } catch {
        Write-Host "FAIL $pkg : $($_.Exception.Message)"
    }
}

Write-Host "Installing $($downloaded.Count) wheels..."
& $pip install --no-deps @downloaded

$py = "D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts\python.exe"
& $py "G:\ESP\esp-idf\tools\idf.py" --version
