param([string]$WasmTools='wasm-tools')
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot)
$target=if($env:CARGO_TARGET_DIR){$env:CARGO_TARGET_DIR}else{Join-Path $PSScriptRoot 'target'}
& cargo build --manifest-path "$PSScriptRoot/Cargo.toml" --locked --target wasm32-unknown-unknown --release
if($LASTEXITCODE){throw 'Cargo build failed'}
$out=Join-Path $root 'CinnaClickHit.wasm'
& $WasmTools component new "$target/wasm32-unknown-unknown/release/cinnaclick_hit.wasm" -o $out
if($LASTEXITCODE){throw 'Component encoding failed'}
function Add-CinnaSection([string]$name,[string]$payload) {
    $id=[Text.Encoding]::UTF8.GetBytes($name)
    $content=[Text.Encoding]::UTF8.GetBytes($payload)
    $length=1+$id.Length+$content.Length
    if($length -gt 127){throw 'Section requires multi-byte size'}
    [byte[]]$bytes=[IO.File]::ReadAllBytes($out)+[byte[]]@(0,$length,$id.Length)+$id+$content
    [IO.File]::WriteAllBytes($out,$bytes)
}
Add-CinnaSection 'cinnabar:grants' '{"players":true,"entities":true,"player_state":true,"settings":true,"clock":true,"controls":true}'
Add-CinnaSection 'cinnabar:extension/mod-id@1' 'cinnaclick.hit'
& $WasmTools validate $out
if($LASTEXITCODE){throw 'Validation failed'}
