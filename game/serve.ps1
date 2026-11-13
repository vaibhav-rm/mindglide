# MindGlide - tiny local web server for Web Serial
# ------------------------------------------------
# Web Serial needs a secure context. Opening index.html directly usually works
# in Chrome/Edge, but if the Connect button is disabled, run this and open the
# printed http://localhost URL.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File .\serve.ps1
#
# Press Ctrl+C to stop.

$port = 8000
$root = Split-Path -Parent $MyInvocation.MyCommand.Path

$listener = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, $port)
$listener.Start()

Write-Host ""
Write-Host "  MindGlide local server" -ForegroundColor Cyan
Write-Host "  Open: http://localhost:$port/" -ForegroundColor Green
Write-Host "  Press Ctrl+C to stop." -ForegroundColor DarkGray
Write-Host ""

try {
  while ($true) {
    $client = $listener.AcceptTcpClient()
    try {
      $stream = $client.GetStream()
      $reader = [System.IO.StreamReader]::new(
        $stream,
        [System.Text.Encoding]::ASCII,
        $false,
        1024,
        $true
      )

      $requestLine = $reader.ReadLine()
      if (-not $requestLine) { continue }

      $parts = $requestLine -split ' '
      $path = if ($parts.Length -ge 2) { $parts[1] } else { '/' }
      $path = $path.Split('?')[0]
      if ([string]::IsNullOrWhiteSpace($path) -or $path -eq '/') {
        $path = '/index.html'
      }

      $relative = $path.TrimStart('/') -replace '/', [System.IO.Path]::DirectorySeparatorChar
      $file = Join-Path $root $relative
      $fullRoot = [System.IO.Path]::GetFullPath($root)
      $fullFile = [System.IO.Path]::GetFullPath($file)

      $safe = $fullFile.StartsWith($fullRoot, [System.StringComparison]::OrdinalIgnoreCase)

      if (-not $safe -or -not (Test-Path $fullFile -PathType Leaf)) {
        $body = [System.Text.Encoding]::UTF8.GetBytes('404 Not Found')
        $headers = "HTTP/1.1 404 Not Found`r`nContent-Type: text/plain`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n"
        $headerBytes = [System.Text.Encoding]::ASCII.GetBytes($headers)
        $stream.Write($headerBytes, 0, $headerBytes.Length)
        $stream.Write($body, 0, $body.Length)
      }
      else {
        $body = [System.IO.File]::ReadAllBytes($fullFile)
        $ext = [System.IO.Path]::GetExtension($fullFile).ToLowerInvariant()
        $mime = switch ($ext) {
          '.html' { 'text/html; charset=utf-8' }
          '.js'   { 'text/javascript; charset=utf-8' }
          '.css'  { 'text/css; charset=utf-8' }
          '.svg'  { 'image/svg+xml' }
          '.png'  { 'image/png' }
          '.jpg'  { 'image/jpeg' }
          '.jpeg' { 'image/jpeg' }
          '.ico'  { 'image/x-icon' }
          default { 'application/octet-stream' }
        }
        $headers = "HTTP/1.1 200 OK`r`nContent-Type: $mime`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n"
        $headerBytes = [System.Text.Encoding]::ASCII.GetBytes($headers)
        $stream.Write($headerBytes, 0, $headerBytes.Length)
        $stream.Write($body, 0, $body.Length)
      }

      $stream.Flush()
    }
    catch {
      # Ignore a single bad request and keep serving.
    }
    finally {
      $client.Close()
    }
  }
}
finally {
  $listener.Stop()
}
