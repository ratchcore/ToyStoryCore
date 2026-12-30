# Baut den Launcher mit dem C#-Compiler, der in Windows enthalten ist.
param([string]$Out = "$PSScriptRoot\..\ToyStory2.exe")
$net = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319"; $a = "$PSScriptRoot\assets"
if (-not (Test-Path "$a\app.ico")) {
    # Programmsymbol aus assets\icon.jpg erzeugen: grosse Groessen mit Arm, kleine nur mit Kopf.
    Add-Type -AssemblyName System.Drawing
    $src = [Drawing.Image]::FromFile("$a\icon.png"); $sizes = 256,128,64,48,32,24,16; $png = @()
    foreach ($s in $sizes) {
        $b = New-Object Drawing.Bitmap $s,$s; $g = [Drawing.Graphics]::FromImage($b); $g.InterpolationMode = 'HighQualityBicubic'
        $h = [int]($s * $src.Height / $src.Width); $g.DrawImage($src, 0, [int](($s - $h) / 2), $s, $h); $m = New-Object IO.MemoryStream; $b.Save($m, 'Png'); $png += ,$m.ToArray()
    }
    $w = New-Object IO.BinaryWriter ([IO.File]::Create("$a\app.ico")); $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count); $off = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) { $d = [byte]($sizes[$i] % 256); $w.Write($d); $w.Write($d); $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$png[$i].Length); $w.Write([uint32]$off); $off += $png[$i].Length }
    foreach ($p in $png) { $w.Write([byte[]]$p) }; $w.Close()
}
& "$net\csc.exe" /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ /out:$Out /win32icon:"$a\app.ico" `
  /res:"$PSScriptRoot\Ui.xaml,Ui.xaml" /res:"$a\logo.png,logo.png" /res:"$a\app.ico,app.ico" /lib:"$net\WPF" `
  /r:System.Web.Extensions.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll /r:PresentationFramework.dll /r:PresentationCore.dll /r:WindowsBase.dll /r:System.Xaml.dll "$PSScriptRoot\Core.cs" "$PSScriptRoot\Ui.cs" "$PSScriptRoot\Toys.cs" "$PSScriptRoot\Screens.cs" "$PSScriptRoot\Update.cs"
exit $LASTEXITCODE
