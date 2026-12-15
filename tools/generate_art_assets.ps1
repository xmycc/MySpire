$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$Root = Split-Path -Parent $PSScriptRoot
$BgDir = Join-Path $Root "Resources\images\bg"
$SpriteDir = Join-Path $Root "Resources\images\sprites"
$CardDir = Join-Path $Root "Resources\images\cards"

foreach ($d in @($BgDir, $SpriteDir, $CardDir)) {
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}

function C([int]$a, [int]$r, [int]$g, [int]$b) {
    return [System.Drawing.Color]::FromArgb($a, $r, $g, $b)
}

function New-Canvas([int]$w, [int]$h) {
    $bmp = New-Object System.Drawing.Bitmap($w, $h, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.Clear([System.Drawing.Color]::Transparent)
    return @{ Bmp = $bmp; G = $g }
}

function Save-Canvas($c, [string]$path) {
    $c.G.Dispose()
    $c.Bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $c.Bmp.Dispose()
}

function P([float]$x, [float]$y) {
    return [System.Drawing.PointF]::new($x, $y)
}

function RF([float]$x, [float]$y, [float]$w, [float]$h) {
    return [System.Drawing.RectangleF]::new($x, $y, $w, $h)
}

function Fill-GradRect($g, [float]$x, [float]$y, [float]$w, [float]$h, $c1, $c2, [float]$angle = 90) {
    $rect = RF $x $y $w $h
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush($rect, $c1, $c2, $angle)
    $g.FillRectangle($br, $rect)
    $br.Dispose()
}

function Fill-Glow($g, [float]$cx, [float]$cy, [float]$rx, [float]$ry, $centerCol, $edgeCol) {
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse($cx - $rx, $cy - $ry, $rx * 2, $ry * 2)
    $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp)
    $pgb.CenterColor = $centerCol
    $pgb.SurroundColors = @($edgeCol)
    $g.FillPath($pgb, $gp)
    $pgb.Dispose()
    $gp.Dispose()
}

function Fill-Poly($g, [System.Drawing.PointF[]]$pts, $col) {
    $br = New-Object System.Drawing.SolidBrush($col)
    $g.FillPolygon($br, $pts)
    $br.Dispose()
}

function Draw-PolyOutline($g, [System.Drawing.PointF[]]$pts, $col, [float]$w = 2.0) {
    $pen = New-Object System.Drawing.Pen($col, $w)
    $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPolygon($pen, $pts)
    $pen.Dispose()
}

function Fill-EllipseCol($g, [float]$x, [float]$y, [float]$w, [float]$h, $col) {
    $br = New-Object System.Drawing.SolidBrush($col)
    $g.FillEllipse($br, $x, $y, $w, $h)
    $br.Dispose()
}

function Draw-EllipseCol($g, [float]$x, [float]$y, [float]$w, [float]$h, $col, [float]$pw = 2.0) {
    $pen = New-Object System.Drawing.Pen($col, $pw)
    $g.DrawEllipse($pen, $x, $y, $w, $h)
    $pen.Dispose()
}

function Add-Vignette($g, [int]$w, [int]$h, [int]$alpha = 175) {
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse(-$w * 0.15, -$h * 0.15, $w * 1.3, $h * 1.3)
    $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp)
    $pgb.CenterColor = C 0 0 0 0
    $pgb.SurroundColors = @(C $alpha 5 6 10)
    $g.FillRectangle($pgb, 0, 0, $w, $h)
    $pgb.Dispose()
    $gp.Dispose()
}

# ==============================================================================
# 1. BACKGROUNDS (1280 x 720)
# ==============================================================================

# bg_title.png
& {
    $c = New-Canvas 1280 720; $g = $c.G
    Fill-GradRect $g 0 0 1280 720 (C 255 12 14 26) (C 255 42 20 26) 90
    Fill-Glow $g 640 240 420 280 (C 120 110 45 55) (C 0 12 14 26)
    # Moon
    Fill-Glow $g 880 155 130 130 (C 140 200 220 255) (C 0 200 220 255)
    Fill-EllipseCol $g 835 110 90 90 (C 230 225 235 245)
    # Stars
    $rng = New-Object System.Random(101)
    for ($i = 0; $i -lt 90; $i++) {
        $sx = [float]$rng.Next(20, 1260); $sy = [float]$rng.Next(15, 390); $sr = [float](1 + $rng.NextDouble() * 2.0)
        Fill-EllipseCol $g $sx $sy $sr $sr (C ($rng.Next(90, 210)) 220 225 255)
    }
    # Distant Mountains
    Fill-Poly $g @((P 0 720), (P 0 510), (P 190 420), (P 380 485), (P 560 405), (P 780 490), (P 980 415), (P 1160 465), (P 1280 430), (P 1280 720)) (C 255 20 20 34)
    # Gothic Spire
    $spirePts = @((P 540 720), (P 575 430), (P 560 415), (P 590 265), (P 615 160), (P 640 55), (P 665 160), (P 690 265), (P 720 415), (P 705 430), (P 740 720))
    $spBr = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 540 55 200 665), (C 255 34 32 48), (C 255 14 13 20), 0)
    $g.FillPolygon($spBr, $spirePts); $spBr.Dispose()
    Draw-PolyOutline $g $spirePts (C 180 95 85 115) 2
    # Glowing Spire windows
    foreach ($wy in @(190, 250, 320, 390, 470)) {
        Fill-Glow $g 640 $wy 28 24 (C 160 255 130 50) (C 0 255 100 30)
        Fill-EllipseCol $g 635 ($wy - 10) 10 20 (C 255 255 190 95)
    }
    # Foreground crags
    Fill-Poly $g @((P 0 720), (P 0 560), (P 220 595), (P 440 535), (P 640 610), (P 860 540), (P 1090 590), (P 1280 540), (P 1280 720)) (C 255 10 10 16)
    # Rising Embers
    for ($i = 0; $i -lt 55; $i++) {
        $ex = [float]$rng.Next(60, 1220); $ey = [float]$rng.Next(260, 700); $er = [float](2 + $rng.NextDouble() * 4.0)
        Fill-Glow $g $ex $ey ($er * 3) ($er * 3) (C 130 255 120 40) (C 0 255 90 20)
        Fill-EllipseCol $g ($ex - $er * 0.5) ($ey - $er * 0.5) $er $er (C 230 255 185 80)
    }
    Add-Vignette $g 1280 720 190
    Save-Canvas $c (Join-Path $BgDir "bg_title.png")
}

# bg_combat.png (Exordium stone hall)
& {
    $c = New-Canvas 1280 720; $g = $c.G
    Fill-GradRect $g 0 0 1280 520 (C 255 16 22 34) (C 255 28 36 52) 90
    # Stone wall blocks
    $rng = New-Object System.Random(202)
    for ($row = 0; $row -lt 8; $row++) {
        $by = $row * 65
        $offset = ($row % 2) * 55
        for ($col = -1; $col -lt 12; $col++) {
            $bx = $col * 120 + $offset
            $shade = $rng.Next(20, 34)
            $br = New-Object System.Drawing.SolidBrush((C 255 $shade ($shade + 5) ($shade + 13)))
            $g.FillRectangle($br, $bx + 2, $by + 2, 116, 61)
            $br.Dispose()
        }
    }
    # Gothic Arches
    $archCol = C 255 18 22 32
    foreach ($ax in @(180, 540, 900)) {
        $pen = New-Object System.Drawing.Pen((C 220 42 48 64), 14)
        $g.DrawArc($pen, $ax, 80, 200, 320, 180, 180)
        $pen.Dispose()
        Fill-GradRect $g ($ax - 12) 240 24 270 (C 255 34 38 52) (C 255 18 22 30) 0
        Fill-GradRect $g ($ax + 188) 240 24 270 (C 255 34 38 52) (C 255 18 22 30) 0
    }
    # Dual Torches
    foreach ($tx in @(240, 1040)) {
        Fill-Glow $g $tx 240 210 210 (C 120 255 140 45) (C 0 255 100 20)
        Fill-GradRect $g ($tx - 7) 250 14 70 (C 255 75 55 40) (C 255 40 30 22) 0
        Fill-Poly $g @((P $tx 202), (P ($tx - 16) 245), (P ($tx + 16) 245)) (C 240 255 130 30)
        Fill-Poly $g @((P $tx 215), (P ($tx - 9) 246), (P ($tx + 9) 246)) (C 255 255 220 110)
    }
    # Stone floor
    Fill-GradRect $g 0 495 1280 225 (C 255 36 40 48) (C 255 16 18 24) 90
    $fpen = New-Object System.Drawing.Pen((C 130 58 64 76), 2)
    $g.DrawLine($fpen, 0, 496, 1280, 496)
    for ($i = -4; $i -le 12; $i++) {
        $g.DrawLine($fpen, 640 + ($i - 4) * 90, 496, 640 + ($i - 4) * 210, 720)
    }
    $fpen.Dispose()
    Add-Vignette $g 1280 720 175
    Save-Canvas $c (Join-Path $BgDir "bg_combat.png")
}

# bg_campfire.png
& {
    $c = New-Canvas 1280 720; $g = $c.G
    Fill-GradRect $g 0 0 1280 720 (C 255 18 14 20) (C 255 38 22 18) 90
    Fill-Glow $g 640 450 480 340 (C 180 255 125 40) (C 0 255 80 20)
    Fill-GradRect $g 0 510 1280 210 (C 255 36 25 22) (C 255 14 10 12) 90
    # Logs
    Fill-Poly $g @((P 530 535), (P 745 505), (P 752 528), (P 535 558)) (C 255 70 42 26)
    Fill-Poly $g @((P 535 505), (P 750 535), (P 744 558), (P 528 528)) (C 255 58 34 20)
    # Campfire stones
    foreach ($sx in @(520, 560, 610, 665, 715, 750)) {
        Fill-EllipseCol $g $sx 540 48 26 (C 255 62 58 64)
    }
    # Multi-layer Fire
    Fill-Poly $g @((P 640 310), (P 575 495), (P 705 495)) (C 220 255 95 20)
    Fill-Poly $g @((P 610 355), (P 560 510), (P 670 510)) (C 220 255 135 30)
    Fill-Poly $g @((P 670 365), (P 615 510), (P 720 510)) (C 220 255 150 40)
    Fill-Poly $g @((P 640 390), (P 600 515), (P 680 515)) (C 250 255 225 110)
    $rng = New-Object System.Random(303)
    for ($i = 0; $i -lt 45; $i++) {
        $ex = [float]$rng.Next(480, 800); $ey = [float]$rng.Next(120, 480); $er = [float](2 + $rng.NextDouble() * 4)
        Fill-EllipseCol $g $ex $ey $er $er (C 220 255 200 90)
    }
    Add-Vignette $g 1280 720 190
    Save-Canvas $c (Join-Path $BgDir "bg_campfire.png")
}

# bg_shop.png
& {
    $c = New-Canvas 1280 720; $g = $c.G
    Fill-GradRect $g 0 0 1280 720 (C 255 18 16 28) (C 255 30 24 40) 90
    # Wooden shelves
    foreach ($sy in @(140, 260)) {
        Fill-GradRect $g 80 $sy 320 22 (C 255 78 52 34) (C 255 48 30 20) 90
        Fill-GradRect $g 880 $sy 320 22 (C 255 78 52 34) (C 255 48 30 20) 90
    }
    # Hanging lanterns
    foreach ($lx in @(220, 1060)) {
        $p = New-Object System.Drawing.Pen((C 255 90 80 70), 3); $g.DrawLine($p, $lx, 0, $lx, 120); $p.Dispose()
        Fill-Glow $g $lx 150 180 180 (C 140 255 185 85) (C 0 255 150 40)
        Fill-GradRect $g ($lx - 18) 120 36 52 (C 255 255 205 90) (C 255 210 120 35) 90
        Draw-PolyOutline $g @((P ($lx - 18) 120), (P ($lx + 18) 120), (P ($lx + 18) 172), (P ($lx - 18) 172)) (C 255 90 70 45) 3
    }
    Fill-GradRect $g 0 520 1280 200 (C 255 34 26 38) (C 255 14 12 18) 90
    Add-Vignette $g 1280 720 185
    Save-Canvas $c (Join-Path $BgDir "bg_shop.png")
}

# bg_event.png
& {
    $c = New-Canvas 1280 720; $g = $c.G
    Fill-GradRect $g 0 0 1280 720 (C 255 12 20 30) (C 255 24 38 52) 90
    Fill-Glow $g 340 360 320 320 (C 130 85 215 235) (C 0 30 80 100)
    # Stone monolith shrine
    Fill-Poly $g @((P 270 590), (P 290 190), (P 340 130), (P 390 190), (P 410 590)) (C 255 46 54 68)
    Draw-PolyOutline $g @((P 270 590), (P 290 190), (P 340 130), (P 390 190), (P 410 590)) (C 200 110 180 210) 3
    Fill-Glow $g 340 290 70 70 (C 200 140 245 255) (C 0 80 180 220)
    Fill-EllipseCol $g 318 268 44 44 (C 240 175 245 255)
    Fill-GradRect $g 0 560 1280 160 (C 255 24 30 42) (C 255 10 12 18) 90
    Add-Vignette $g 1280 720 180
    Save-Canvas $c (Join-Path $BgDir "bg_event.png")
}

# bg_map.png (aged parchment)
& {
    $c = New-Canvas 1280 720; $g = $c.G
    Fill-GradRect $g 0 0 1280 720 (C 255 42 35 28) (C 255 26 21 18) 90
    Fill-Glow $g 640 360 620 380 (C 120 130 105 74) (C 0 30 24 18)
    # Parchment center strip
    Fill-GradRect $g 190 0 900 720 (C 220 176 146 106) (C 220 148 118 82) 0
    $pen = New-Object System.Drawing.Pen((C 180 92 68 42), 5)
    $g.DrawRectangle($pen, 198, 12, 884, 696)
    $pen.Dispose()
    $pen2 = New-Object System.Drawing.Pen((C 90 100 78 52), 1)
    for ($y = 40; $y -lt 700; $y += 45) { $g.DrawLine($pen2, 210, $y, 1070, $y) }
    $pen2.Dispose()
    Add-Vignette $g 1280 720 160
    Save-Canvas $c (Join-Path $BgDir "bg_map.png")
}

# ==============================================================================
# 2. CHARACTER & MONSTER SPRITES (Native RGBA Transparent)
# ==============================================================================

# hero_ironclad.png (facing right)
& {
    $c = New-Canvas 260 300; $g = $c.G
    # Crimson cape
    Fill-Poly $g @((P 95 105), (P 22 252), (P 98 265), (P 125 145)) (C 255 155 26 32)
    Draw-PolyOutline $g @((P 95 105), (P 22 252), (P 98 265), (P 125 145)) (C 255 85 12 18) 3
    # Legs
    Fill-GradRect $g 95 190 26 88 (C 255 75 82 95) (C 255 42 46 56) 0
    Fill-GradRect $g 135 190 26 88 (C 255 88 95 110) (C 255 48 52 64) 0
    # Torso armor
    Fill-Poly $g @((P 85 102), (P 175 102), (P 162 202), (P 96 202)) (C 255 112 118 134)
    Draw-PolyOutline $g @((P 85 102), (P 175 102), (P 162 202), (P 96 202)) (C 255 40 42 50) 3
    # Shoulder pauldrons
    Fill-EllipseCol $g 64 90 48 38 (C 255 145 45 48)
    Fill-EllipseCol $g 145 90 48 38 (C 255 165 55 58)
    # Horned Iron Mask
    Fill-Poly $g @((P 104 42), (P 158 42), (P 164 98), (P 131 112), (P 98 98)) (C 255 195 195 205)
    Draw-PolyOutline $g @((P 104 42), (P 158 42), (P 164 98), (P 131 112), (P 98 98)) (C 255 50 52 60) 3
    # Horns
    Fill-Poly $g @((P 108 48), (P 74 12), (P 96 62)) (C 255 215 200 175)
    Fill-Poly $g @((P 154 48), (P 190 12), (P 166 62)) (C 255 215 200 175)
    # Glowing crimson eyes
    Fill-EllipseCol $g 120 68 12 8 (C 255 255 75 55)
    Fill-EllipseCol $g 144 68 12 8 (C 255 255 75 55)
    # Greatsword held forward
    Fill-Poly $g @((P 166 155), (P 246 48), (P 250 66), (P 180 168)) (C 255 210 220 235)
    Draw-PolyOutline $g @((P 166 155), (P 246 48), (P 250 66), (P 180 168)) (C 255 75 82 95) 2
    Fill-Poly $g @((P 150 144), (P 194 176), (P 188 184), (P 144 152)) (C 255 205 162 68)
    Save-Canvas $c (Join-Path $SpriteDir "hero_ironclad.png")
}

# hero_silent.png (facing right: emerald-cloaked huntress with skull mask & dual daggers)
& {
    $c = New-Canvas 260 300; $g = $c.G
    # Tattered Emerald Cloak
    Fill-Poly $g @((P 102 96), (P 18 258), (P 106 270), (P 142 152)) (C 255 26 98 62)
    Draw-PolyOutline $g @((P 102 96), (P 18 258), (P 106 270), (P 142 152)) (C 255 14 54 34) 3
    # Agile boots / legs
    Fill-GradRect $g 98 188 22 92 (C 255 44 52 58) (C 255 24 28 34) 0
    Fill-GradRect $g 134 188 22 92 (C 255 54 64 72) (C 255 28 34 40) 0
    # Leather tunic & emerald sash
    Fill-Poly $g @((P 90 100), (P 166 100), (P 154 198), (P 96 198)) (C 255 34 128 84)
    Draw-PolyOutline $g @((P 90 100), (P 166 100), (P 154 198), (P 96 198)) (C 255 18 68 42) 3
    Fill-GradRect $g 92 156 68 18 (C 255 96 72 44) (C 255 64 46 28) 0
    # Deep Hood
    Fill-EllipseCol $g 86 38 78 72 (C 255 28 112 72)
    Draw-EllipseCol $g 86 38 78 72 (C 255 16 64 40) 3
    # Pale Horned Beast Skull Mask
    Fill-Poly $g @((P 108 48), (P 162 48), (P 166 94), (P 134 108), (P 104 94)) (C 255 232 226 212)
    Draw-PolyOutline $g @((P 108 48), (P 162 48), (P 166 94), (P 134 108), (P 104 94)) (C 255 82 78 72) 2
    Fill-Poly $g @((P 110 52), (P 82 20), (P 102 64)) (C 255 224 218 198)
    Fill-Poly $g @((P 156 52), (P 184 20), (P 164 64)) (C 255 224 218 198)
    # Glowing Emerald Eyes
    Fill-EllipseCol $g 120 68 12 9 (C 255 90 255 140)
    Fill-EllipseCol $g 144 68 12 9 (C 255 90 255 140)
    # Dual Curved Poison Daggers
    Fill-Poly $g @((P 158 148), (P 236 104), (P 240 116), (P 168 158)) (C 255 170 245 190)
    Draw-PolyOutline $g @((P 158 148), (P 236 104), (P 240 116), (P 168 158)) (C 255 40 130 70) 2
    Fill-Poly $g @((P 86 154), (P 26 196), (P 34 206), (P 94 166)) (C 255 170 245 190)
    Save-Canvas $c (Join-Path $SpriteDir "hero_silent.png")
}

# enemy_jawworm.png (facing left)
& {
    $c = New-Canvas 240 220; $g = $c.G
    # Segmented purple-slate body
    foreach ($seg in @(@(130,90,95,95), @(88,82,100,104), @(42,74,105,112))) {
        Fill-EllipseCol $g $seg[0] $seg[1] $seg[2] $seg[3] (C 255 92 78 120)
        Draw-EllipseCol $g $seg[0] $seg[1] $seg[2] $seg[3] (C 255 42 34 62) 3
    }
    # Horns & Crest
    Fill-Poly $g @((P 86 80), (P 116 28), (P 108 82)) (C 255 205 190 165)
    Fill-Poly $g @((P 126 84), (P 162 38), (P 146 92)) (C 255 185 170 145)
    # Open Jaw
    Fill-Poly $g @((P 18 118), (P 82 104), (P 82 162), (P 22 152)) (C 255 62 24 38)
    foreach ($tx in @(28, 46, 64)) {
        Fill-Poly $g @((P $tx 114), (P ($tx + 7) 134), (P ($tx + 14) 112)) (C 255 245 240 220)
        Fill-Poly $g @((P $tx 154), (P ($tx + 7) 136), (P ($tx + 14) 156)) (C 255 245 240 220)
    }
    # Fierce Eye
    Fill-EllipseCol $g 64 94 18 14 (C 255 255 215 65)
    Fill-EllipseCol $g 68 98 6 7 (C 255 20 15 15)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_jawworm.png")
}

# enemy_cultist.png (facing left)
& {
    $c = New-Canvas 220 280; $g = $c.G
    # Indigo robe
    Fill-Poly $g @((P 110 68), (P 165 255), (P 52 255)) (C 255 44 68 125)
    Draw-PolyOutline $g @((P 110 68), (P 165 255), (P 52 255)) (C 255 22 32 68) 3
    # Hood
    Fill-EllipseCol $g 78 36 68 74 (C 255 34 52 105)
    # Crow skull mask
    Fill-Poly $g @((P 116 46), (P 46 72), (P 108 92), (P 126 70)) (C 255 232 224 205)
    Draw-PolyOutline $g @((P 116 46), (P 46 72), (P 108 92), (P 126 70)) (C 255 80 75 68) 2
    Fill-EllipseCol $g 94 62 14 10 (C 255 255 180 40)
    # Ritual Dagger
    Fill-Poly $g @((P 76 144), (P 22 112), (P 68 162)) (C 255 190 205 225)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_cultist.png")
}

# enemy_louse.png (facing left)
& {
    $c = New-Canvas 200 180; $g = $c.G
    # Red armored pillbug segments
    Fill-EllipseCol $g 34 48 138 92 (C 255 178 48 48)
    Draw-EllipseCol $g 34 48 138 92 (C 255 82 22 24) 3
    $pen = New-Object System.Drawing.Pen((C 255 95 28 28), 3)
    foreach ($sx in @(72, 102, 132)) { $g.DrawArc($pen, $sx, 50, 26, 86, -65, 130) }
    $pen.Dispose()
    # Antennae & eyes
    $apen = New-Object System.Drawing.Pen((C 255 220 120 90), 3)
    $g.DrawLine($apen, 44, 72, 16, 46); $g.DrawLine($apen, 50, 80, 14, 68); $apen.Dispose()
    Fill-EllipseCol $g 48 82 14 14 (C 255 255 220 90)
    Fill-EllipseCol $g 51 86 6 6 (C 255 20 10 10)
    # Legs
    foreach ($lx in @(58, 86, 114, 142)) {
        Fill-Poly $g @((P $lx 134), (P ($lx - 10) 158), (P ($lx + 6) 158)) (C 255 120 36 36)
    }
    Save-Canvas $c (Join-Path $SpriteDir "enemy_louse.png")
}

# enemy_slime.png (facing left)
& {
    $c = New-Canvas 220 200; $g = $c.G
    $pts = @((P 22 158), (P 32 95), (P 66 50), (P 108 38), (P 154 55), (P 192 104), (P 196 158), (P 110 170))
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddClosedCurve($pts)
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 22 38 175 135), (C 235 125 235 95), (C 245 45 145 52), 90)
    $g.FillPath($br, $gp); $br.Dispose()
    $pen = New-Object System.Drawing.Pen((C 255 32 95 36), 3); $g.DrawPath($pen, $gp); $pen.Dispose(); $gp.Dispose()
    # Inner bubbles & eyes
    Fill-EllipseCol $g 128 84 22 22 (C 120 200 255 170)
    Fill-EllipseCol $g 148 118 14 14 (C 120 200 255 170)
    Fill-EllipseCol $g 56 102 18 18 (C 255 245 255 180)
    Fill-EllipseCol $g 88 100 18 18 (C 255 245 255 180)
    Fill-EllipseCol $g 60 107 8 8 (C 255 18 45 20)
    Fill-EllipseCol $g 92 105 8 8 (C 255 18 45 20)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_slime.png")
}

# enemy_fungibeast.png (facing left)
& {
    $c = New-Canvas 240 210; $g = $c.G
    Fill-EllipseCol $g 52 96 144 78 (C 255 82 96 72)
    Draw-EllipseCol $g 52 96 144 78 (C 255 38 48 34) 3
    # Mushroom caps on back
    Fill-Poly $g @((P 98 42), (P 174 42), (P 188 94), (P 82 94)) (C 255 178 62 72)
    Fill-EllipseCol $g 114 56 16 14 (C 255 235 225 190)
    Fill-EllipseCol $g 148 64 14 12 (C 255 235 225 190)
    # Eyes & legs
    Fill-EllipseCol $g 62 122 14 12 (C 255 240 165 255)
    foreach ($lx in @(68, 102, 146, 174)) { Fill-GradRect $g $lx 158 18 36 (C 255 70 84 62) (C 255 45 55 40) 90 }
    Save-Canvas $c (Join-Path $SpriteDir "enemy_fungibeast.png")
}

# enemy_looter.png (facing left)
& {
    $c = New-Canvas 220 270; $g = $c.G
    Fill-Poly $g @((P 110 60), (P 165 230), (P 58 230)) (C 255 68 62 76)
    Fill-EllipseCol $g 82 32 58 60 (C 255 54 48 62)
    # Bandit mask & glowing eyes
    Fill-GradRect $g 82 52 50 18 (C 255 28 24 32) (C 255 40 36 44) 0
    Fill-EllipseCol $g 90 56 10 8 (C 255 255 220 90)
    Fill-EllipseCol $g 108 56 10 8 (C 255 255 220 90)
    # Loot sack on back + dagger
    Fill-EllipseCol $g 138 112 58 68 (C 255 142 102 58)
    Fill-Poly $g @((P 68 136), (P 18 118), (P 64 152)) (C 255 205 215 225)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_looter.png")
}

# enemy_gremlin_nob.png (Elite, facing left)
& {
    $c = New-Canvas 300 320; $g = $c.G
    # Hulking muscular red torso
    Fill-Poly $g @((P 88 92), (P 228 84), (P 242 228), (P 82 228)) (C 255 182 44 46)
    Draw-PolyOutline $g @((P 88 92), (P 228 84), (P 242 228), (P 82 228)) (C 255 88 18 20) 4
    # Legs
    Fill-GradRect $g 96 220 42 82 (C 255 142 36 38) (C 255 96 24 26) 90
    Fill-GradRect $g 174 220 42 82 (C 255 142 36 38) (C 255 96 24 26) 90
    # Head & Giant Horns
    Fill-EllipseCol $g 102 44 82 72 (C 255 196 52 52)
    Fill-Poly $g @((P 116 54), (P 74 10), (P 100 66)) (C 255 226 205 165)
    Fill-Poly $g @((P 168 54), (P 212 10), (P 186 66)) (C 255 226 205 165)
    Fill-EllipseCol $g 114 72 14 10 (C 255 255 225 65)
    Fill-EllipseCol $g 144 72 14 10 (C 255 255 225 65)
    # Massive Spiked Warhammer
    Fill-GradRect $g 42 132 18 150 (C 255 95 62 36) (C 255 60 38 22) 0
    Fill-GradRect $g 12 88 78 52 (C 255 128 134 146) (C 255 72 76 84) 90
    Draw-PolyOutline $g @((P 12 88), (P 90 88), (P 90 140), (P 12 140)) (C 255 40 42 48) 3
    Save-Canvas $c (Join-Path $SpriteDir "enemy_gremlin_nob.png")
}

# enemy_lagavulin.png (Elite, facing left)
& {
    $c = New-Canvas 280 260; $g = $c.G
    # Layered crimson shell dome
    Fill-EllipseCol $g 52 44 196 156 (C 255 142 38 46)
    Draw-EllipseCol $g 52 44 196 156 (C 255 64 16 22) 4
    $pen = New-Object System.Drawing.Pen((C 255 78 22 28), 4)
    $g.DrawArc($pen, 78, 60, 145, 130, 195, 150)
    $g.DrawArc($pen, 106, 78, 105, 100, 195, 150)
    $pen.Dispose()
    # Glowing eyes inside dark cavity
    Fill-EllipseCol $g 62 128 52 46 (C 255 24 14 20)
    Fill-EllipseCol $g 70 144 12 10 (C 255 255 85 55)
    Fill-EllipseCol $g 90 144 12 10 (C 255 255 85 55)
    # Heavy Claws
    Fill-Poly $g @((P 58 176), (P 14 218), (P 68 230), (P 92 192)) (C 255 110 30 38)
    Fill-Poly $g @((P 124 186), (P 96 236), (P 142 238), (P 162 194)) (C 255 110 30 38)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_lagavulin.png")
}

# enemy_sentry.png (Elite, facing left)
& {
    $c = New-Canvas 200 280; $g = $c.G
    # Floating diamond bronze monolith
    $pts = @((P 100 18), (P 164 140), (P 100 262), (P 36 140))
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 36 18 128 244), (C 255 182 138 72), (C 255 84 60 32), 45)
    $g.FillPolygon($br, $pts); $br.Dispose()
    Draw-PolyOutline $g $pts (C 255 235 190 105) 3
    # Inner glowing cyan eye
    Fill-Glow $g 100 132 45 45 (C 180 80 235 255) (C 0 40 160 220)
    Fill-EllipseCol $g 78 110 44 44 (C 255 120 245 255)
    Fill-EllipseCol $g 90 122 20 20 (C 255 235 255 255)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_sentry.png")
}

# enemy_boss_slime.png
& {
    $c = New-Canvas 360 320; $g = $c.G
    $pts = @((P 34 272), (P 44 164), (P 100 94), (P 180 76), (P 264 96), (P 320 166), (P 330 272), (P 180 294))
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath; $gp.AddClosedCurve($pts)
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 34 76 296 218), (C 240 118 232 96), (C 250 38 138 52), 90)
    $g.FillPath($br, $gp); $br.Dispose()
    $pen = New-Object System.Drawing.Pen((C 255 24 85 30), 4); $g.DrawPath($pen, $gp); $pen.Dispose(); $gp.Dispose()
    # Bowler Hat
    Fill-EllipseCol $g 130 56 100 22 (C 255 32 32 40)
    Fill-EllipseCol $g 146 22 68 42 (C 255 44 44 54)
    Fill-GradRect $g 146 48 68 8 (C 255 180 45 45) (C 255 140 30 30) 0
    # Menacing eyes & grin
    Fill-EllipseCol $g 96 156 26 26 (C 255 255 245 140)
    Fill-EllipseCol $g 158 154 26 26 (C 255 255 245 140)
    Fill-EllipseCol $g 102 162 10 10 (C 255 20 25 20)
    Fill-EllipseCol $g 164 160 10 10 (C 255 20 25 20)
    $gpen = New-Object System.Drawing.Pen((C 255 18 55 20), 5)
    $g.DrawArc($gpen, 84, 184, 128, 56, 15, 150); $gpen.Dispose()
    Save-Canvas $c (Join-Path $SpriteDir "enemy_boss_slime.png")
}

# enemy_boss_guardian.png
& {
    $c = New-Canvas 340 340; $g = $c.G
    # Massive Bronze Octagon Body
    $pts = @((P 110 38), (P 230 38), (P 294 118), (P 274 262), (P 212 310), (P 128 310), (P 66 262), (P 46 118))
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 46 38 248 272), (C 255 168 124 62), (C 255 68 50 30), 90)
    $g.FillPolygon($br, $pts); $br.Dispose()
    Draw-PolyOutline $g $pts (C 255 225 180 100) 4
    # Spikes
    foreach ($sy in @(95, 165, 235)) {
        Fill-Poly $g @((P 54 $sy), (P 18 ($sy + 14)), (P 54 ($sy + 28))) (C 255 210 175 100)
        Fill-Poly $g @((P 286 $sy), (P 322 ($sy + 14)), (P 286 ($sy + 28))) (C 255 210 175 100)
    }
    # Glowing Molten Core
    Fill-Glow $g 170 172 68 68 (C 200 255 145 45) (C 0 255 80 20)
    Fill-EllipseCol $g 134 136 72 72 (C 255 255 190 65)
    Fill-EllipseCol $g 150 152 40 40 (C 255 255 240 185)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_boss_guardian.png")
}

# enemy_boss_hexaghost.png
& {
    $c = New-Canvas 340 340; $g = $c.G
    # Outer Ghostly Aura + 6 Flames
    Fill-Glow $g 170 170 155 155 (C 120 75 235 200) (C 0 20 80 90)
    for ($i = 0; $i -lt 6; $i++) {
        $ang = $i * [Math]::PI / 3.0 - [Math]::PI / 2.0
        $fx = [float](170 + [Math]::Cos($ang) * 112)
        $fy = [float](170 + [Math]::Sin($ang) * 112)
        Fill-Glow $g $fx $fy 42 48 (C 210 110 255 215) (C 0 40 160 120)
        Fill-Poly $g @((P $fx ($fy - 26)), (P ($fx - 18) ($fy + 16)), (P ($fx + 18) ($fy + 16))) (C 245 160 255 235)
    }
    # Central Spectral Skull Core
    Fill-EllipseCol $g 118 118 104 104 (C 235 64 195 175)
    Draw-EllipseCol $g 118 118 104 104 (C 255 170 255 235) 3
    Fill-EllipseCol $g 142 152 18 22 (C 255 16 42 42)
    Fill-EllipseCol $g 180 152 18 22 (C 255 16 42 42)
    Fill-EllipseCol $g 146 158 10 10 (C 255 210 255 255)
    Fill-EllipseCol $g 184 158 10 10 (C 255 210 255 255)
    Save-Canvas $c (Join-Path $SpriteDir "enemy_boss_hexaghost.png")
}

# ==============================================================================
# 3. CARD PORTRAIT ARTWORKS (200 x 140)
# ==============================================================================
$artSpecs = @(
    @{ Name = "art_strike.png";    Bg1 = @(45,16,20);  Bg2 = @(18,8,12);  Kind = "slash" },
    @{ Name = "art_defend.png";    Bg1 = @(24,42,68);  Bg2 = @(12,18,32); Kind = "shield" },
    @{ Name = "art_bash.png";      Bg1 = @(64,34,18);  Bg2 = @(22,12,10); Kind = "hammer" },
    @{ Name = "art_cleave.png";    Bg1 = @(72,20,24);  Bg2 = @(20,10,16); Kind = "cleave" },
    @{ Name = "art_flame.png";     Bg1 = @(84,32,14);  Bg2 = @(28,10,8);  Kind = "flame" },
    @{ Name = "art_armor.png";     Bg1 = @(32,58,82);  Bg2 = @(14,24,38); Kind = "armor" },
    @{ Name = "art_blood.png";     Bg1 = @(78,12,24);  Bg2 = @(20,6,10);  Kind = "blood" },
    @{ Name = "art_flex.png";      Bg1 = @(66,46,20);  Bg2 = @(24,16,10); Kind = "flex" },
    @{ Name = "art_whirlwind.png"; Bg1 = @(48,26,52);  Bg2 = @(18,12,24); Kind = "whirl" },
    @{ Name = "art_reaper.png";    Bg1 = @(52,16,32);  Bg2 = @(14,6,14);  Kind = "scythe" },
    @{ Name = "art_status.png";    Bg1 = @(38,44,38);  Bg2 = @(16,18,16); Kind = "status" },
    @{ Name = "art_curse.png";     Bg1 = @(38,16,54);  Bg2 = @(14,6,22);  Kind = "curse" },
    @{ Name = "art_shiv.png";      Bg1 = @(20,56,42);  Bg2 = @(10,22,18); Kind = "shiv" },
    @{ Name = "art_poison.png";    Bg1 = @(24,62,28);  Bg2 = @(10,24,12); Kind = "poison" },
    @{ Name = "art_dagger.png";    Bg1 = @(28,64,54);  Bg2 = @(12,26,22); Kind = "dagger" },
    @{ Name = "art_cloak.png";     Bg1 = @(22,52,58);  Bg2 = @(10,22,26); Kind = "cloak" },
    @{ Name = "art_flask.png";     Bg1 = @(28,66,34);  Bg2 = @(12,26,14); Kind = "flask" },
    @{ Name = "art_acrobatics.png";Bg1 = @(24,58,48);  Bg2 = @(10,24,20); Kind = "acro" }
)

foreach ($spec in $artSpecs) {
    $c = New-Canvas 200 140; $g = $c.G
    $b1 = C 255 $spec.Bg1[0] $spec.Bg1[1] $spec.Bg1[2]
    $b2 = C 255 $spec.Bg2[0] $spec.Bg2[1] $spec.Bg2[2]
    Fill-GradRect $g 0 0 200 140 $b1 $b2 135
    switch ($spec.Kind) {
        "slash" {
            Fill-Glow $g 100 70 70 50 (C 140 255 80 60) (C 0 255 50 40)
            Fill-Poly $g @((P 28 118), (P 166 18), (P 176 32), (P 44 126)) (C 255 235 240 250)
            Fill-Poly $g @((P 44 126), (P 176 32), (P 160 44), (P 58 128)) (C 220 255 95 75)
        }
        "shield" {
            Fill-Glow $g 100 70 65 55 (C 130 95 180 255) (C 0 40 90 160)
            $sh = @((P 100 18), (P 152 36), (P 144 90), (P 100 124), (P 56 90), (P 48 36))
            Fill-Poly $g $sh (C 255 88 128 175)
            Draw-PolyOutline $g $sh (C 255 185 215 245) 4
        }
        "hammer" {
            Fill-Glow $g 100 92 75 35 (C 160 255 170 65) (C 0 255 100 20)
            Fill-GradRect $g 94 40 12 85 (C 255 120 80 45) (C 255 80 50 28) 0
            Fill-GradRect $g 62 20 76 38 (C 255 185 190 205) (C 255 110 115 125) 90
        }
        "cleave" {
            Fill-Glow $g 100 70 80 50 (C 140 255 70 50) (C 0 255 40 20)
            $p = New-Object System.Drawing.Pen((C 255 255 130 95), 10)
            $g.DrawArc($p, 20, 26, 160, 100, 195, 150); $p.Dispose()
            $p2 = New-Object System.Drawing.Pen((C 255 255 245 235), 4)
            $g.DrawArc($p2, 24, 30, 152, 92, 195, 150); $p2.Dispose()
        }
        "flame" {
            Fill-Glow $g 100 84 72 58 (C 180 255 135 45) (C 0 255 80 15)
            Fill-Poly $g @((P 100 14), (P 54 120), (P 146 120)) (C 240 255 95 30)
            Fill-Poly $g @((P 100 36), (P 72 122), (P 128 122)) (C 255 255 205 85)
        }
        "armor" {
            Fill-Glow $g 100 70 68 55 (C 140 120 210 255) (C 0 50 110 180)
            Fill-Poly $g @((P 58 26), (P 142 26), (P 134 112), (P 66 112)) (C 255 135 162 190)
            Draw-PolyOutline $g @((P 58 26), (P 142 26), (P 134 112), (P 66 112)) (C 255 220 235 250) 3
        }
        "blood" {
            Fill-Glow $g 100 72 68 56 (C 170 220 30 45) (C 0 120 10 20)
            Fill-Poly $g @((P 100 18), (P 132 76), (P 100 116), (P 68 76)) (C 255 220 34 46)
            Fill-EllipseCol $g 74 62 52 52 (C 255 198 26 38)
        }
        "flex" {
            Fill-Glow $g 100 72 70 54 (C 150 255 180 60) (C 0 180 100 20)
            $p = New-Object System.Drawing.Pen((C 255 255 205 90), 12)
            $g.DrawArc($p, 52, 34, 96, 86, 160, 220); $p.Dispose()
        }
        "whirl" {
            $p = New-Object System.Drawing.Pen((C 255 210 175 245), 4)
            $g.DrawEllipse($p, 38, 22, 124, 96); $g.DrawEllipse($p, 62, 40, 76, 60); $p.Dispose()
        }
        "scythe" {
            Fill-Glow $g 100 72 75 55 (C 150 220 40 90) (C 0 100 10 30)
            $p = New-Object System.Drawing.Pen((C 255 220 225 235), 7)
            $g.DrawArc($p, 44, 18, 122, 92, 200, 140); $p.Dispose()
            $hp = New-Object System.Drawing.Pen((C 255 120 75 55), 5)
            $g.DrawLine($hp, 132, 32, 62, 124); $hp.Dispose()
        }
        "status" {
            Fill-Glow $g 100 70 65 50 (C 140 165 185 155) (C 0 60 70 60)
            $p = New-Object System.Drawing.Pen((C 255 190 205 185), 5)
            $g.DrawLine($p, 45, 35, 155, 105); $g.DrawLine($p, 155, 35, 45, 105); $p.Dispose()
        }
        "curse" {
            Fill-Glow $g 100 70 72 56 (C 170 165 60 220) (C 0 60 15 95)
            Fill-EllipseCol $g 74 36 52 56 (C 255 220 205 225)
            Fill-EllipseCol $g 84 56 10 12 (C 255 30 12 42)
            Fill-EllipseCol $g 106 56 10 12 (C 255 30 12 42)
        }
        "shiv" {
            Fill-Glow $g 100 70 70 50 (C 150 90 255 170) (C 0 30 100 60)
            Fill-Poly $g @((P 36 112), (P 158 22), (P 166 36), (P 50 118)) (C 255 215 245 235)
            Fill-Poly $g @((P 56 118), (P 170 50), (P 174 62), (P 68 124)) (C 255 150 235 190)
        }
        "poison" {
            Fill-Glow $g 100 72 72 56 (C 180 90 235 65) (C 0 30 90 20)
            Fill-EllipseCol $g 76 50 48 52 (C 255 88 215 64)
            Fill-EllipseCol $g 62 74 28 28 (C 255 110 235 78)
            Fill-EllipseCol $g 114 44 22 22 (C 255 140 255 95)
        }
        "dagger" {
            Fill-Glow $g 100 70 68 50 (C 140 80 235 190) (C 0 30 90 70)
            Fill-Poly $g @((P 44 108), (P 142 26), (P 152 38), (P 58 116)) (C 255 220 240 245)
            Fill-Poly $g @((P 142 108), (P 44 26), (P 34 38), (P 128 116)) (C 255 180 230 220)
        }
        "cloak" {
            Fill-Glow $g 100 70 70 55 (C 130 65 215 160) (C 0 20 80 60)
            Fill-Poly $g @((P 100 18), (P 154 118), (P 46 118)) (C 255 44 138 96)
            Draw-PolyOutline $g @((P 100 18), (P 154 118), (P 46 118)) (C 255 120 230 180) 3
        }
        "flask" {
            Fill-Glow $g 100 72 68 54 (C 160 110 245 85) (C 0 40 100 30)
            Fill-GradRect $g 90 24 20 26 (C 255 180 220 200) (C 255 120 180 150) 0
            Fill-EllipseCol $g 66 48 68 64 (C 255 92 224 78)
            Draw-EllipseCol $g 66 48 68 64 (C 255 210 250 220) 3
        }
        "acro" {
            Fill-Glow $g 100 70 74 54 (C 150 90 245 165) (C 0 30 100 70)
            $p = New-Object System.Drawing.Pen((C 255 130 245 185), 6)
            $g.DrawArc($p, 40, 26, 120, 88, 200, 260); $p.Dispose()
        }
    }
    Add-Vignette $g 200 140 120
    Save-Canvas $c (Join-Path $CardDir $spec.Name)
}

Write-Output "Art assets generated successfully."

