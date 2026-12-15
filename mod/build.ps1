param([string]$WasmTools='wasm-tools', [switch]$Test)
$ErrorActionPreference = 'Stop'
$out = Join-Path (Split-Path $PSScriptRoot) 'CinnaClickHand.wasm'
$temp = Join-Path ([IO.Path]::GetTempPath()) ('cinnaclick-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($temp)
$core = Join-Path $temp 'core.wasm'
$component = Join-Path $temp 'hand.wasm'
try {
    & $WasmTools component embed "$PSScriptRoot/hand.wit" "$PSScriptRoot/hand.wat" -o $core
    if ($LASTEXITCODE) { throw 'component embed' }
    if ($Test) {
        & node "$PSScriptRoot/../tests/hand_tests.cjs" $core
        if ($LASTEXITCODE) { throw 'hand_tests' }
    }
    & $WasmTools component new $core -o $component
    if ($LASTEXITCODE) { throw 'component new' }
    # Top-level custom section. Both lengths fit in one byte (unsigned LEB128).
    $name = [Text.Encoding]::UTF8.GetBytes('cinnabar:grants')
    $json = [Text.Encoding]::UTF8.GetBytes('{"player_state":true,"settings":true,"clock":true}')
    $length = 1 + $name.Length + $json.Length
    if ($length -gt 127) { throw 'Custom section too long' }
    [byte[]]$bytes = [IO.File]::ReadAllBytes($component) + [byte[]]@(0, $length, $name.Length) + $name + $json
    [IO.File]::WriteAllBytes($component, $bytes)
    & $WasmTools validate $component
    if ($LASTEXITCODE) { throw 'invalid component' }
    [IO.File]::Copy($component, $out, $true)
} finally {
    [IO.File]::Delete($core)
    [IO.File]::Delete($component)
    [IO.Directory]::Delete($temp)
}
