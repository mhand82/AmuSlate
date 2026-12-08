param(
    [string]$Compiler = 'g++',
    [string]$OutputDirectory = (Join-Path ([IO.Path]::GetTempPath()) 'amuslate-handoff2-tests')
)

$ErrorActionPreference = 'Stop'
$compilerPath = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$outputPath = (Resolve-Path -LiteralPath $OutputDirectory).Path

Push-Location (Join-Path $PSScriptRoot '..')
try {
    $recordSources = @('src/core/h2_record.cpp', 'src/core/checkpoint_serialization.cpp')
    $diagnosticSources = @('src/core/checkpoint_serialization.cpp', 'src/core/h2_sign_in_keypad.cpp', 'src/core/resource_coordinator.cpp', 'src/hal/amuslate_hal.cpp', 'src/hal/uc8179_grayscale_transport.cpp')
    $suites = [ordered]@{
        test_rev3_diagnostics_and_contracts = $diagnosticSources
        test_amc2 = $recordSources
        test_storage_regression = $recordSources
        test_durable_files = @()
        test_checkpoint_files = $recordSources
        test_transaction_files = $recordSources
        test_esp32_sd_mount = @('-DARDUINO_ARCH_ESP32=1', '-Itest/esp32_sd_stubs', 'src/core/h2_esp32_sd.cpp')
        test_persistent_storage = $recordSources + @('src/core/h2_auth_kernel.cpp', 'src/core/h2_console_startup.cpp', 'src/core/h2_player_session.cpp', 'src/core/h2_pin_retry.cpp', 'src/core/h2_protected_pin.cpp', 'src/core/h2_sd_files.cpp', 'src/core/h2_sign_in_keypad.cpp', 'src/core/h2_sign_in_screen.cpp', 'src/core/resource_coordinator.cpp', 'src/hal/amuslate_hal.cpp')
    }

    foreach ($suite in $suites.GetEnumerator()) {
        $executable = Join-Path $outputPath "$($suite.Key).exe"
        $sources = @("test/$($suite.Key).cpp") + $suite.Value
        Write-Output "$compilerPath -std=c++17 -Wall -Wextra -Werror -DAMUSLATE_NATIVE_TEST=1 -DAMUSLATE_HAS_PSRAM=0 -Iinclude $sources -o $executable"
        & $compilerPath -std=c++17 -Wall -Wextra -Werror -DAMUSLATE_NATIVE_TEST=1 -DAMUSLATE_HAS_PSRAM=0 -Iinclude @sources -o $executable
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $($suite.Key) with exit code $LASTEXITCODE." }
        Write-Output $executable
        & $executable
        if ($LASTEXITCODE -ne 0) { throw "$($suite.Key) failed with exit code $LASTEXITCODE." }
    }
}
finally {
    Pop-Location
}
