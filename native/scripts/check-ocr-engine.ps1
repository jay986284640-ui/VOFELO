# Test only the pinned public OCR engine. The Standard package has a separate end-to-end test.
param([string]$Archive)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$work = (New-Item -ItemType Directory -Path "$root/out/ocr-check-$([guid]::NewGuid())").FullName
if (!$Archive) {
    $Archive = "$work/paddle.zip"
    $url = 'https://github.com/pot-app/pot-app-recognize-plugin-paddle/releases/download/2.0.0/plugin.com.pot-app.paddle.potext'
    & curl.exe --fail --silent --show-error --location --retry 2 --max-time 180 --output $Archive $url
    if ($LASTEXITCODE) { throw 'Cannot fetch the OCR engine fixture' }
}
if ((Get-FileHash -LiteralPath $Archive).Hash -ne 'D6A862F8E8C0267492607A25657D264A3E6472953813513269C76EE0CA823A13') {
    throw 'Paddle 2.0.0 fixture hash mismatch'
}
Add-Type -AssemblyName System.Drawing,System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path -LiteralPath $Archive).Path,"$work/engine")
$image = [Drawing.Bitmap]::new(640,130)
$graphics = [Drawing.Graphics]::FromImage($image)
$font = [Drawing.Font]::new('Arial',52,[Drawing.FontStyle]::Bold)
$stream = [IO.MemoryStream]::new()
try {
    $graphics.Clear([Drawing.Color]::White)
    $graphics.DrawString('HELLO 2026',$font,[Drawing.Brushes]::Black,20,15)
    $image.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
    $request = @{image_base64=[Convert]::ToBase64String($stream.ToArray())} | ConvertTo-Json -Compress
} finally {
    $stream.Dispose()
    $font.Dispose()
    $graphics.Dispose()
    $image.Dispose()
}

$start = [Diagnostics.ProcessStartInfo]::new("$work/engine/PaddleOCR-json.exe",'--use_angle_cls=true --cls=true --config_path=models/config_en.txt')
$start.WorkingDirectory = "$work/engine"
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardInput = $true
$start.RedirectStandardOutput = $true
$start.StandardOutputEncoding = [Text.Encoding]::UTF8
$process = [Diagnostics.Process]::Start($start)
try {
    $deadline = [datetime]::UtcNow.AddSeconds(60)
    $sent = $false
    do {
        $read = $process.StandardOutput.ReadLineAsync()
        $remaining = [int]($deadline - [datetime]::UtcNow).TotalMilliseconds
        if ($remaining -le 0 -or !$read.Wait($remaining)) { throw 'OCR fixture timed out' }
        $line = $read.Result
        if ($null -eq $line) { throw 'OCR exited before producing a result' }
        if ($sent) {
            $response = $line | ConvertFrom-Json
            if (($response.data.text -join ' ') -notmatch '2026') { throw 'Unexpected recognition result' }
            Write-Output 'PASS public Paddle engine recognized synthetic 2026 locally (engine only)'
            break
        }
        if ($line -like '*OCR init completed.*') {
            $process.StandardInput.WriteLine($request)
            $process.StandardInput.Flush()
            $sent = $true
        }
    } while ($true)
} finally {
    $process.StandardInput.Close()
    if (!$process.WaitForExit(2000)) { $process.Kill() }
    $process.Dispose()
}
