# Envia o vigia-conquistas.elf para o ELF loader do etaHEN (porta 9021).
param([string]$Ps5 = '192.168.1.50', [int]$Porta = 9021)
$elf = Join-Path $PSScriptRoot 'vigia-conquistas.elf'
$bytes = [IO.File]::ReadAllBytes($elf)
$c = [Net.Sockets.TcpClient]::new($Ps5, $Porta)
$s = $c.GetStream()
$s.Write($bytes, 0, $bytes.Length)
$s.Flush()
$c.Close()
"Enviado: $($bytes.Length) bytes para ${Ps5}:$Porta"
