# SPDX-License-Identifier: GPL-3.0-or-later
# Renders one line of text in a TTF at a pixel size: black on white, anti-aliased,
# to a PNG; prints "width height baseline left" (left = where the pen started).
param([string]$Font, [int]$Size, [string]$Text, [string]$Out)
Add-Type -AssemblyName System.Drawing
$pfc = New-Object System.Drawing.Text.PrivateFontCollection
$pfc.AddFontFile($Font)
$fam = $pfc.Families[0]
$f = New-Object System.Drawing.Font($fam, [single]$Size, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$fmt = [System.Drawing.StringFormat]::GenericTypographic
$probe = New-Object System.Drawing.Bitmap(4, 4)
$g0 = [System.Drawing.Graphics]::FromImage($probe)
$sz = $g0.MeasureString($Text, $f, 4000, $fmt)
$g0.Dispose(); $probe.Dispose()
$asc = $Size * $fam.GetCellAscent([System.Drawing.FontStyle]::Regular) / $fam.GetEmHeight([System.Drawing.FontStyle]::Regular)
$pad = 4
$w = [int][math]::Ceiling($sz.Width) + 2 * $pad
$h = [int][math]::Ceiling($Size * 1.4) + 2 * $pad
$bmp = New-Object System.Drawing.Bitmap($w, $h, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.Clear([System.Drawing.Color]::White)
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAlias
$g.DrawString($Text, $f, [System.Drawing.Brushes]::Black, [single]$pad, [single]$pad, $fmt)
$g.Dispose()
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"{0} {1} {2} {3} {4}" -f $w, $h, ($pad + $asc), $pad, $sz.Width
