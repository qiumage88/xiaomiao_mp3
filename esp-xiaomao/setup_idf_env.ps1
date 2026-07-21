$ErrorActionPreference = "Stop"

$env:IDF_TOOLS_PATH = "D:\Users\Administrator\.espressif"
$env:IDF_PYTHON_ENV_PATH = "D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env"
$env:IDF_PATH = "G:\ESP\esp-idf"

$toolPaths = @(
    "D:\Users\Administrator\.espressif\tools\idf-git\2.30.1\cmd",
    "D:\Users\Administrator\.espressif\tools\idf-python\3.8.7",
    "D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts"
)
$env:PATH = ($toolPaths -join ";") + ";" + $env:PATH

. "G:\ESP\esp-idf\export.ps1"

function idf.py {
    & "$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe" "$env:IDF_PATH\tools\idf.py" @args
}
