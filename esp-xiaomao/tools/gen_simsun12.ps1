# Generate lv_font_simsun_12_cjk.c — GB2312 full (~6763 hanzi) from SimSun
$ErrorActionPreference = 'Stop'
$node = "H:\mage_software\cursor\resources\app\resources\helpers\node.exe"
$py = "D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts\python.exe"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$conv = Join-Path $root "tools\lv_font_conv\lv_font_conv_pkg\lv_font_conv.js"
$symbolsFile = Join-Path $root "tools\gb2312_symbols.txt"
$out = Join-Path $root "components\lvgl\src\font\lv_font_simsun_12_cjk.c"
$font = "C:\Windows\Fonts\simsun.ttc"

& $py (Join-Path $root "tools\gen_gb2312_symbols.py") $symbolsFile
$symbols = Get-Content $symbolsFile -Raw -Encoding UTF8

Push-Location (Split-Path $conv)
# bpp 1 keeps ~6763 glyphs under 2MB app partition; use 2 for sharper edges if flash allows
& $node $conv --no-compress --no-prefilter --no-kerning --bpp 1 --size 12 `
    --font $font -r 0x20-0x7f --symbols $symbols `
    --format lvgl -o $out --force-fast-kern-format
Pop-Location

$c = Get-Content $out -Raw -Encoding UTF8
$c = $c -replace '#include "lvgl/lvgl.h"', '#include "../../lvgl.h"'
Set-Content $out $c -Encoding UTF8 -NoNewline
Write-Host "Generated $out ($((Get-Item $out).Length) bytes)"